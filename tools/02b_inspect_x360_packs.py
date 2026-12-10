#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 02b: Inspetor, Extrator e Comparador EngineXT (Xbox 360 vs Wii).

Objetivo:
  Ler diretamente os 8 pacotes EngineXT v12 (.BIN / .000) da imagem Xbox 360 (via XISOReader,
  somente leitura, sem extrair o ISO de 7,8 GB), validar todos os cabeçalhos GEOM/MUSX/BIK,
  comparar hashcodes e tamanhos diretamente com o relatório da versão Wii e permitir extração
  seletiva de amostras HD (--extract-filelist).

Uso (Windows PowerShell):
  python tools/02b_inspect_x360_packs.py --iso "work/x360_image/Rio (USA, Europe).iso" --report-dir "work/reports"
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


def load_xiso_module() -> Any:
    xiso_script = Path(__file__).resolve().parent / "00_xiso_inspector.py"
    return SourceFileLoader("xiso_inspector", str(xiso_script)).load_module()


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
    if hdr.startswith(b"BIKi"):
        return ("Bink Video v1 (.bik)", ".bik")
    if hdr.startswith(b"KB2i"):
        return ("Bink Video v2 (.bk2)", ".bk2")
    if hdr.startswith(b"Track\tStart_Time"):
        return ("Rhythm / Timeline TSV", ".tsv")
    if hdr.startswith(b"DDS "):
        return ("DDS Texture", ".dds")
    if hdr.startswith(b"3\r\n") or hdr.startswith(b"937\r\n"):
        return ("Plaintext Config / Table", ".txt")
    # Verifica se parece texto ASCII
    if hdr and all((32 <= b <= 126) or b in (9, 10, 13) for b in hdr[:16]):
        return ("Plaintext / ASCII", ".txt")
    return (f"Binary/Unknown ({hdr[:4].hex()})", ".bin")


def parse_filelist_bin(data: bytes) -> dict[str, Any]:
    version, declared_size, count, flags, str_off = struct.unpack_from(">IIIII", data, 0)
    entries: list[dict[str, Any]] = []
    pos = 0x14
    for idx in range(count):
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
        "tail_bytes_len": len(data) - pos,
        "entries": entries,
    }


def inspect_pack(
    reader: Any,
    bin_entry: Any,
    dat_entry: Any,
    alignment: int = 0x800,
) -> dict[str, Any]:
    bin_bytes = reader.read_bytes(bin_entry.partition_offset, bin_entry.size)
    parsed = parse_filelist_bin(bin_bytes)

    cur_off = 0
    category_counts: collections.Counter[str] = collections.Counter()
    verified_count = 0
    geom_count = 0
    musx_count = 0
    other_count = 0

    for item in parsed["entries"]:
        item["offset"] = cur_off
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
        hdr = reader.read_bytes(dat_entry.partition_offset + cur_off, read_len)
        magic = hdr[:4]

        if magic == b"GEOM" and len(hdr) >= 0x30:
            geom_count += 1
            hdr_hc, hdr_ver = struct.unpack_from(">II", hdr, 0x04)
            timestamp, total_sz, hdr_sz = struct.unpack_from(">III", hdr, 0x10)
            build_tag = hdr[0x1C:0x20].decode("ascii", errors="replace")
            hdr_crc = struct.unpack_from(">I", hdr, 0x24)[0]
            ok = (
                (hdr_hc == item["hashcode"])
                and (hdr_ver == item["format_version"])
                and (hdr_sz == item["bin_size"])
            )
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
        "tail_bytes_len": parsed["tail_bytes_len"],
        "entry_count": parsed["entry_count"],
        "geom_count": geom_count,
        "musx_count": musx_count,
        "other_count": other_count,
        "verified_count": verified_count,
        "category_summary": dict(category_counts.most_common()),
        "entries": parsed["entries"],
    }


def build_markdown(results: list[dict[str, Any]], comparison: dict[str, Any] | None) -> str:
    lines: list[str] = [
        "# Inspeção dos Pacotes Internos EngineXT (`.BIN` / `.000`) — Rio (Xbox 360)",
        "",
        f"- **Data:** {datetime.datetime.now().isoformat(timespec='seconds')}",
        "- **Alinhamento verificado:** `0x800` bytes (2.048 bytes)",
        "",
        "## 1. Resumo Geral dos 8 Pacotes (Xbox 360)",
        "",
        "| Pacote | Entradas | Tamanho `.000` | Fim Calculado | Match Exato? | GEOM (EDB) | MUSX (Áudio) | Outros | Validados |",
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
            lines.append("#### Top 15 Maiores Arquivos em `DATA/FILELIST.000` (Xbox 360)")
            lines.append("")
            lines.append("| # | Offset | Tamanho Total | Hashcode | Tipo | Validado? |")
            lines.append("| ---: | :--- | ---: | :--- | :--- | :---: |")
            for e in sorted(r["entries"], key=lambda x: x["total_size"], reverse=True)[:15]:
                lines.append(
                    f"| {e['index']} | `0x{e['offset']:08X}` | {format_size(e['total_size'])} | "
                    f"`{e['hashcode_hex']}` | {e['kind']} | `{e['header_verified']}` |"
                )
        lines.append("")

    if comparison is not None:
        lines.extend(
            [
                "## 3. Comparativo Direto de `FILELIST.000`: Wii vs. Xbox 360",
                "",
                f"- **Hashcodes em comum:** `{comparison['common_hashcodes']}`",
                f"- **Exclusivos do Wii:** `{comparison['wii_only_count']}`",
                f"- **Exclusivos do Xbox 360:** `{comparison['x360_only_count']}`",
                f"- **Total GEOM em comum:** `{comparison['common_geom_count']}`",
                f"- **Tamanho agregado dos GEOM comuns (Wii):** {format_size(comparison['common_geom_wii_bytes'])}",
                f"- **Tamanho agregado dos GEOM comuns (Xbox 360):** {format_size(comparison['common_geom_x360_bytes'])} ({comparison['geom_size_ratio']:.2f}x maior no Xbox 360)",
                "",
                "### Maiores Diferenças de Tamanho em Bancos `GEOM` Compartilhados",
                "",
                "| Hashcode | Wii | Xbox 360 | Razão (X360/Wii) | Build Tag X360 |",
                "| :--- | ---: | ---: | ---: | :--- |",
            ]
        )
        for row in comparison["top_geom_diffs"][:15]:
            lines.append(
                f"| `{row['hashcode']}` | {format_size(row['wii_size'])} | "
                f"{format_size(row['x360_size'])} | {row['ratio']:.2f}x | `{row['x360_tag']}` |"
            )

    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Inspetor e extrator EngineXT .BIN/.000 para Rio (Xbox 360)."
    )
    parser.add_argument("--iso", required=True, type=Path, help="Caminho para o ISO de Xbox 360.")
    parser.add_argument("--report-dir", type=Path, default=None, help="Pasta para salvar relatórios.")
    parser.add_argument(
        "--compare-wii-json",
        type=Path,
        default=None,
        help="Opcional: caminho para work/reports/enginex_packs_wii.json para comparar hashcodes.",
    )
    parser.add_argument(
        "--extract-filelist",
        type=Path,
        default=None,
        help="Pasta para extrair entradas selecionadas de DATA/FILELIST.000.",
    )
    parser.add_argument(
        "--hashcode",
        action="append",
        default=[],
        help="Hashcode em hex (ex.: 0x4010027B) para extração seletiva.",
    )
    args = parser.parse_args()

    xiso_mod = load_xiso_module()
    with xiso_mod.XISOReader(args.iso.resolve()) as reader:
        entries = reader.list_files()
        iso_map = {e.relative_path.lower(): e for e in entries}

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
            if bin_key in iso_map and dat_key in iso_map:
                res = inspect_pack(reader, iso_map[bin_key], iso_map[dat_key])
                results.append(res)
                print(
                    f"[OK] {res['dat_path']}: {res['entry_count']} entradas | "
                    f"match={res['size_match_exact']} (diff={res['size_diff_bytes']:+,d} B) | "
                    f"GEOM={res['geom_count']} MUSX={res['musx_count']} outros={res['other_count']} | "
                    f"validados={res['verified_count']}/{res['geom_count'] + res['musx_count']}"
                )

        comparison: dict[str, Any] | None = None
        if args.compare_wii_json and args.compare_wii_json.exists():
            wii_packs = json.loads(args.compare_wii_json.read_text(encoding="utf-8"))
            wii_fl = next(p for p in wii_packs if p["dat_path"].lower() == "data/filelist.000")
            x360_fl = next(p for p in results if p["dat_path"].lower() == "data/filelist.000")

            wii_by_hc = {e["hashcode"]: e for e in wii_fl["entries"]}
            x360_by_hc = {e["hashcode"]: e for e in x360_fl["entries"]}

            common_hcs = sorted(set(wii_by_hc) & set(x360_by_hc))
            wii_only = sorted(set(wii_by_hc) - set(x360_by_hc))
            x360_only = sorted(set(x360_by_hc) - set(wii_by_hc))

            geom_diffs = []
            sum_wii = 0
            sum_x360 = 0
            for hc in common_hcs:
                we = wii_by_hc[hc]
                xe = x360_by_hc[hc]
                if we["kind"].startswith("GEOM") and xe["kind"].startswith("GEOM"):
                    sum_wii += we["total_size"]
                    sum_x360 += xe["total_size"]
                    ratio = xe["total_size"] / max(1, we["total_size"])
                    geom_diffs.append(
                        {
                            "hashcode": f"0x{hc:08X}",
                            "wii_size": we["total_size"],
                            "x360_size": xe["total_size"],
                            "ratio": ratio,
                            "x360_tag": xe.get("build_tag", ""),
                        }
                    )
            geom_diffs.sort(key=lambda x: x["x360_size"], reverse=True)
            comparison = {
                "common_hashcodes": len(common_hcs),
                "wii_only_count": len(wii_only),
                "x360_only_count": len(x360_only),
                "wii_only_samples": [
                    (f"0x{hc:08X}", wii_by_hc[hc]["kind"], wii_by_hc[hc]["total_size"])
                    for hc in wii_only
                ],
                "x360_only_samples": [
                    (f"0x{hc:08X}", x360_by_hc[hc]["kind"], x360_by_hc[hc]["total_size"])
                    for hc in x360_only
                ],
                "common_geom_count": len(geom_diffs),
                "common_geom_wii_bytes": sum_wii,
                "common_geom_x360_bytes": sum_x360,
                "geom_size_ratio": sum_x360 / max(1, sum_wii),
                "top_geom_diffs": geom_diffs[:25],
            }
            print(
                f"[COMPARE] Hashcodes comuns={len(common_hcs)} | Só Wii={len(wii_only)} | "
                f"Só X360={len(x360_only)} | GEOM comuns={len(geom_diffs)} "
                f"(X360 {comparison['geom_size_ratio']:.2f}x maior)"
            )

        if args.report_dir is not None:
            args.report_dir.mkdir(parents=True, exist_ok=True)
            (args.report_dir / "enginex_packs_x360.json").write_text(
                json.dumps({"packs": results, "comparison": comparison}, indent=2, ensure_ascii=False),
                encoding="utf-8",
            )
            (args.report_dir / "enginex_packs_x360.md").write_text(
                build_markdown(results, comparison), encoding="utf-8"
            )
            print(f"[OK] Relatório salvo em: {args.report_dir / 'enginex_packs_x360.md'}")

        if args.extract_filelist is not None:
            fl_res = next(r for r in results if r["dat_path"].lower() == "data/filelist.000")
            fl_dat = iso_map["data/filelist.000"]
            wanted_hcs = {int(h, 16) for h in args.hashcode}
            out_dir = args.extract_filelist.resolve()
            out_dir.mkdir(parents=True, exist_ok=True)
            extracted = 0
            for e in fl_res["entries"]:
                if wanted_hcs and e["hashcode"] not in wanted_hcs:
                    continue
                if e["total_size"] <= 0:
                    continue
                fname = f"{e['index']:03d}_{e['hashcode_hex'][2:]}{e['suggested_ext']}"
                data = reader.read_bytes(fl_dat.partition_offset + e["offset"], e["total_size"])
                (out_dir / fname).write_bytes(data)
                extracted += 1
                print(f"  [EXTR] {fname} ({format_size(e['total_size'])}) — {e['kind']}")
            print(f"[OK] Extraídos {extracted} arquivo(s) HD em {out_dir}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
