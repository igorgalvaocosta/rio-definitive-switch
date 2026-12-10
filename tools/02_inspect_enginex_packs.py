#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 02: Inspetor e Extrator de Pacotes EngineXT (.BIN / .000) no Wii.

Objetivo:
  Ler os índices EngineXT v12 (FILELIST.BIN, FILE_COM.BIN, FILE_USA.BIN, etc.) usando apenas
  os campos em texto claro + cabeçalhos auto-descritivos (GEOM / MUSX / THP / U8 / TPL),
  sem alterar nenhum arquivo original e sem contornar proteções:
    - Para data/filelist.000: usa GEOM[+0x14] (tamanho total real do .edb) quando o magic é 'GEOM'
      (validado com diff = 0 bytes nas 300 entradas — 481.769.472 bytes exatos).
    - Para pacotes de áudio localizados (FILE_FRE/SPA/GER/ITA/DUT.000): valida 783/783 MUSX (diff = 0).
    - Permite extração seletiva por hashcode ou tipo (--extract-filelist) direto do .rvz.

Uso (Windows PowerShell):
  python tools/02_inspect_enginex_packs.py --rvz "work/wii_image/Rio (USA) (En,Fr,Es).rvz" --report-dir "work/reports"
  python tools/02_inspect_enginex_packs.py --rvz "work/wii_image/Rio (USA) (En,Fr,Es).rvz" --extract-filelist "work/extracted/wii/filelist_entries" --hashcode 0x4010027B
"""

from __future__ import annotations

import argparse
import collections
import datetime
import json
import struct
from importlib.machinery import SourceFileLoader
from pathlib import Path
from typing import Any


def load_rvz_module() -> Any:
    rvz_script = Path(__file__).resolve().parent / "00_rvz_inspector.py"
    return SourceFileLoader("rvz_inspector", str(rvz_script)).load_module()


def format_size(num_bytes: int) -> str:
    value = float(num_bytes)
    for unit in ("B", "KB", "MB", "GB"):
        if value < 1024.0 or unit == "GB":
            return f"{value:.2f} {unit}"
        value /= 1024.0
    return f"{num_bytes} B"


def align_up(value: int, alignment: int = 0x800) -> int:
    return ((value + alignment - 1) // alignment) * alignment


def classify_non_geom(hdr: bytes) -> tuple[str, str]:
    """Retorna (categoria, extensão sugerida) para entradas não-GEOM/não-MUSX."""
    if hdr.startswith(b"THP\x00"):
        return ("Wii THP Video", ".thp")
    if hdr.startswith(b"U\xaa8-"):
        return ("Wii U8 Archive", ".arc")
    if hdr.startswith(b"\x00 \xaf0"):
        return ("Wii TPL Texture", ".tpl")
    if hdr.startswith(b"Track\tStart_Time"):
        return ("Rhythm / Timeline TSV", ".tsv")
    if hdr.startswith(b"\xfe\xff"):
        return ("UTF-16BE Text", ".txt")
    if hdr.startswith(b"3\r\n") or hdr.startswith(b"937\r\n") or hdr.startswith(b"th_HomeBtn"):
        return ("Plaintext Config / Table", ".txt")
    return (f"Binary/Unknown ({hdr[:4].hex()})", ".bin")


def parse_filelist_bin(data: bytes) -> dict[str, Any]:
    """Lê cabeçalho e campos estruturais abertos de um índice EngineXT v12 (.BIN)."""
    version, declared_size, count, flags, str_off = struct.unpack_from(">IIIII", data, 0)
    entries: list[dict[str, Any]] = []
    pos = 0x14
    for idx in range(count):
        # Entrada de 36 bytes (0x24):
        #   +0x00: bin_size (para GEOM = header_size; para outros = file_size)
        #   +0x04: hashcode/UID (u32 Big-Endian)
        #   +0x08: format_version (u32 Big-Endian)
        #   +0x0C: extra0 (u32)
        #   +0x10..0x23: metadados adicionais (inclui CRC em +0x18)
        bin_size, hashcode, fmt_ver, extra0 = struct.unpack_from(">IIII", data, pos)
        crc_u32 = struct.unpack_from(">I", data, pos + 0x18)[0]
        entries.append(
            {
                "index": idx,
                "bin_size": bin_size,
                "hashcode": hashcode,
                "hashcode_hex": f"0x{hashcode:08X}",
                "format_version": fmt_ver,
                "extra0": extra0,
                "crc_hex": f"0x{crc_u32:08X}",
            }
        )
        pos += 36
    return {
        "bin_version": version,
        "declared_size": declared_size,
        "actual_bin_size": len(data),
        "entry_count": count,
        "flags_hex": f"0x{flags:08X}",
        "string_table_offset_field": str_off,
        "entries": entries,
    }


def inspect_pack(
    reader: Any,
    part: Any,
    bin_entry: Any,
    dat_entry: Any,
    alignment: int = 0x800,
) -> dict[str, Any]:
    bin_bytes = reader.read_partition_bytes(part, bin_entry.partition_offset, bin_entry.size)
    parsed = parse_filelist_bin(bin_bytes)

    cur_off = 0
    category_counts: collections.Counter[str] = collections.Counter()
    version_counts: collections.Counter[int] = collections.Counter()
    verified_count = 0
    geom_count = 0
    musx_count = 0
    other_count = 0

    for item in parsed["entries"]:
        item["offset"] = cur_off
        version_counts[item["format_version"]] += 1

        if item["hashcode"] == 0xFFFFFFFF and item["bin_size"] == 0:
            item["total_size"] = 0
            item["kind"] = "Sentinel (0xFFFFFFFF)"
            item["suggested_ext"] = ".empty"
            item["header_verified"] = None
            item["header_hex_16"] = ""
            category_counts["Sentinel (0xFFFFFFFF)"] += 1
            other_count += 1
            continue

        read_len = min(0x30, max(16, item["bin_size"]))
        hdr = reader.read_partition_bytes(part, dat_entry.partition_offset + cur_off, read_len)
        magic = hdr[:4]

        if magic == b"GEOM" and len(hdr) >= 0x30:
            geom_count += 1
            hdr_hc, hdr_ver = struct.unpack_from(">II", hdr, 0x04)
            timestamp, total_sz, hdr_sz = struct.unpack_from(">III", hdr, 0x10)
            build_tag = hdr[0x1C:0x20].decode("ascii", errors="replace")
            hdr_crc = struct.unpack_from(">I", hdr, 0x24)[0]
            ok = (hdr_hc == item["hashcode"]) and (hdr_ver == item["format_version"]) and (hdr_sz == item["bin_size"])
            if ok:
                verified_count += 1
            item["total_size"] = total_sz
            item["header_size"] = hdr_sz
            item["build_tag"] = build_tag
            item["timestamp_unix"] = timestamp
            item["header_crc_match"] = f"0x{hdr_crc:08X}" == item["crc_hex"]
            item["kind"] = f"GEOM (EDB v{hdr_ver})"
            item["suggested_ext"] = ".edb"
            item["header_verified"] = ok
            category_counts[item["kind"]] += 1
            advance = align_up(total_sz, alignment)
        elif magic == b"MUSX" and len(hdr) >= 0x14:
            musx_count += 1
            hdr_hc_le, hdr_ver_le, hdr_sz_le = struct.unpack_from("<III", hdr, 0x04)
            ok = hdr_hc_le == item["hashcode"]
            if ok:
                verified_count += 1
            item["total_size"] = item["bin_size"]
            item["musx_header_size"] = hdr_sz_le
            item["platform_tag"] = hdr[0x10:0x14].decode("ascii", errors="replace")
            item["kind"] = f"MUSX (Audio v{hdr_ver_le})"
            item["suggested_ext"] = ".musx"
            item["header_verified"] = ok
            category_counts[item["kind"]] += 1
            advance = align_up(item["bin_size"], alignment)
        else:
            other_count += 1
            cat, ext = classify_non_geom(hdr)
            item["total_size"] = item["bin_size"]
            item["kind"] = cat
            item["suggested_ext"] = ext
            item["header_verified"] = None
            category_counts[cat] += 1
            advance = align_up(item["bin_size"], alignment)

        item["header_hex_16"] = hdr[:16].hex(" ")
        cur_off += advance

    return {
        "bin_path": bin_entry.relative_path,
        "dat_path": dat_entry.relative_path,
        "dat_actual_size": dat_entry.size,
        "dat_calculated_end": cur_off,
        "size_match_exact": cur_off == dat_entry.size,
        "size_diff_bytes": dat_entry.size - cur_off,
        "bin_version": parsed["bin_version"],
        "flags_hex": parsed["flags_hex"],
        "entry_count": parsed["entry_count"],
        "geom_count": geom_count,
        "musx_count": musx_count,
        "other_count": other_count,
        "verified_count": verified_count,
        "category_summary": dict(category_counts.most_common()),
        "version_summary": dict(sorted(version_counts.items())),
        "entries": parsed["entries"],
    }


def build_markdown(results: list[dict[str, Any]]) -> str:
    lines: list[str] = [
        "# Inspeção dos Pacotes Internos EngineXT (`.BIN` / `.000`) — Rio (Wii)",
        "",
        f"- **Data:** {datetime.datetime.now().isoformat(timespec='seconds')}",
        "- **Alinhamento verificado:** `0x800` bytes (2.048 bytes / setor DVD)",
        "- **Regra GEOM comprovada:** para entradas `GEOM`, o campo `+0x00` do `.BIN` é o tamanho do cabeçalho (`hdr_sz`), enquanto o tamanho total do `.edb` está em `GEOM[+0x14]`.",
        "",
        "## 1. Resumo Geral dos 8 Pacotes",
        "",
        "| Pacote | Entradas | Tamanho `.000` | Fim Calculado | Match Exato? | GEOM (EDB) | MUSX (Áudio) | Outros | Cabeçalhos Validados |",
        "| :--- | ---: | ---: | ---: | :---: | ---: | ---: | ---: | ---: |",
    ]
    for r in results:
        lines.append(
            f"| `{r['dat_path']}` | {r['entry_count']} | {format_size(r['dat_actual_size'])} | "
            f"{format_size(r['dat_calculated_end'])} | `{r['size_match_exact']}` ({r['size_diff_bytes']:+,d} B) | "
            f"{r['geom_count']} | {r['musx_count']} | {r['other_count']} | "
            f"{r['verified_count']}/{r['geom_count'] + r['musx_count']} |"
        )

    lines.extend(["", "## 2. Categorias Encontradas por Pacote", ""])
    for r in results:
        lines.append(f"### `{r['dat_path']}` (`{r['bin_path']}` — {r['entry_count']} entradas)")
        for cat, cnt in r["category_summary"].items():
            lines.append(f"- **{cat}:** {cnt} arquivo(s)")
        if r["dat_path"].lower() == "data/filelist.000":
            lines.append("")
            lines.append("#### Top 15 Maiores Arquivos em `data/filelist.000`")
            lines.append("")
            lines.append("| # | Offset | Tamanho Total | Hashcode | Tipo | Validado? |")
            lines.append("| ---: | :--- | ---: | :--- | :--- | :---: |")
            for e in sorted(r["entries"], key=lambda x: x["total_size"], reverse=True)[:15]:
                lines.append(
                    f"| {e['index']} | `0x{e['offset']:08X}` | {format_size(e['total_size'])} | "
                    f"`{e['hashcode_hex']}` | {e['kind']} | `{e['header_verified']}` |"
                )
        lines.append("")

    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Inspetor e extrator de pacotes EngineXT .BIN/.000 para Rio (Wii)."
    )
    parser.add_argument("--rvz", required=True, type=Path, help="Caminho para o arquivo .rvz.")
    parser.add_argument(
        "--report-dir",
        type=Path,
        default=None,
        help="Pasta de saída dos relatórios enginex_packs_wii.json e .md.",
    )
    parser.add_argument(
        "--extract-filelist",
        type=Path,
        default=None,
        help="Extrai entradas selecionadas de data/filelist.000 para esta pasta.",
    )
    parser.add_argument(
        "--hashcode",
        action="append",
        default=[],
        help="Hashcode em hex (ex.: 0x4010027B) para extração seletiva. Pode repetir.",
    )
    parser.add_argument(
        "--kind",
        type=str,
        default=None,
        help="Filtra extração por substring da categoria (ex.: 'TSV', 'GEOM', 'THP').",
    )
    args = parser.parse_args()

    rvz_mod = load_rvz_module()
    with rvz_mod.RVZReader(args.rvz.resolve()) as reader:
        part = reader.find_game_partition()
        _, fst_files = reader.parse_partition_filesystem(part)
        fst_map = {f.relative_path.lower(): f for f in fst_files}

        pairs = [
            ("data/filelist.bin", "data/filelist.000"),
            ("data/file_com.bin", "data/file_com.000"),
            ("data/file_usa.bin", "data/file_usa.000"),
            ("data/file_fre.bin", "data/file_fre.000"),
            ("data/file_spa.bin", "data/file_spa.000"),
            ("data/file_ger.bin", "data/file_ger.000"),
            ("data/file_ita.bin", "data/file_ita.000"),
            ("data/file_dut.bin", "data/file_dut.000"),
        ]

        results: list[dict[str, Any]] = []
        for bin_key, dat_key in pairs:
            if bin_key in fst_map and dat_key in fst_map:
                res = inspect_pack(reader, part, fst_map[bin_key], fst_map[dat_key])
                results.append(res)
                print(
                    f"[OK] {res['dat_path']}: {res['entry_count']} entradas | "
                    f"match={res['size_match_exact']} (diff={res['size_diff_bytes']:+,d} B) | "
                    f"GEOM={res['geom_count']} MUSX={res['musx_count']} outros={res['other_count']} | "
                    f"validados={res['verified_count']}/{res['geom_count'] + res['musx_count']}"
                )

        if args.report_dir is not None:
            args.report_dir.mkdir(parents=True, exist_ok=True)
            json_path = args.report_dir / "enginex_packs_wii.json"
            md_path = args.report_dir / "enginex_packs_wii.md"
            json_path.write_text(
                json.dumps(results, indent=2, ensure_ascii=False), encoding="utf-8"
            )
            md_path.write_text(build_markdown(results), encoding="utf-8")
            print(f"[OK] Relatório salvo em: {md_path}")

        if args.extract_filelist is not None:
            fl_res = next(r for r in results if r["dat_path"].lower() == "data/filelist.000")
            fl_dat = fst_map["data/filelist.000"]
            wanted_hcs = {int(h, 16) for h in args.hashcode}
            out_dir = args.extract_filelist.resolve()
            out_dir.mkdir(parents=True, exist_ok=True)
            extracted = 0
            for e in fl_res["entries"]:
                if wanted_hcs and e["hashcode"] not in wanted_hcs:
                    continue
                if args.kind and args.kind.lower() not in e["kind"].lower():
                    continue
                if e["total_size"] <= 0:
                    continue
                fname = f"{e['index']:03d}_{e['hashcode_hex'][2:]}{e['suggested_ext']}"
                data = reader.read_partition_bytes(
                    part, fl_dat.partition_offset + e["offset"], e["total_size"]
                )
                (out_dir / fname).write_bytes(data)
                extracted += 1
                print(f"  [EXTR] {fname} ({format_size(e['total_size'])}) — {e['kind']}")
            print(f"[OK] Total extraído de data/filelist.000: {extracted} arquivo(s) em {out_dir}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
