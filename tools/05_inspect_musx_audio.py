#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 05: Catalogador e Extrator de Áudio MUSX v10 (Xbox 360 & Wii).

Objetivo:
  Inspecionar os pacotes de áudio EngineXT (`DATA/File_COM.000`, `DATA/File_USA.000`,
  `DATA/FILE_FRE/SPA/GER/ITA/DUT.000`) diretamente da ISO Xbox 360 ou imagem RVZ Wii,
  escaneando e validando todos os contêineres `MUSX` v10 (Little-Endian, alinhados em 0x800):
    - 0x5040xxxx (`DAT8`): bancos de SFX, vozes e trilhas sonoras de minigames
    - 0x5050xxxx         : streams/metadados de música e diálogos
    - 0x5030xxxx         : bancos auxiliares

  Gera relatórios completos em JSON e Markdown (`work/reports/musx_audio_catalog.{json,md}`)
  e permite extrair qualquer banco `.musx` individual por hashcode (`--extract-hashcode`)
  para reprodução ou conversão em lote (ex.: via `vgmstream-cli` -> `.ogg`/`.opus` para Switch).

Uso (Windows PowerShell):
  python tools/05_inspect_musx_audio.py --x360-iso "work/x360_image/Rio (USA, Europe).iso" --wii-rvz "work/wii_image/Rio (USA) (En,Fr,Es).rvz" --report-dir "work/reports"
"""

from __future__ import annotations

import argparse
import json
import struct
from importlib.machinery import SourceFileLoader
from pathlib import Path


def scan_musx_stream(read_fn, total_size: int) -> dict:
    """Escaneia um pacote .000 inteiro localizando todos os blocos MUSX v10 (Little-Endian)."""
    entries: list[dict] = []
    off = 0
    step = 8 * 1024 * 1024

    while off < total_size:
        buf = read_fn(off, min(step, total_size - off))
        p = 0
        while True:
            idx = buf.find(b"MUSX", p)
            if idx == -1:
                break
            abs_off = off + idx
            if (abs_off & 0x7FF) == 0 and idx + 0x48 <= len(buf):
                hc, ver, sz = struct.unpack_from("<III", buf, idx + 4)
                plat = buf[idx + 16 : idx + 20]
                sub_raw = buf[idx + 0x40 : idx + 0x44]
                if ver == 10 and plat in (b"XE__", b"WII_", b"PS3_", b"PC__", b"GC__"):
                    is_dat8 = sub_raw == b"DAT8"
                    dat8_sub_cnt = struct.unpack_from("<I", buf, idx + 0x48)[0] if is_dat8 else 0
                    entries.append(
                        {
                            "offset": abs_off,
                            "hashcode": hc,
                            "hashcode_hex": f"0x{hc:08X}",
                            "prefix": f"0x{hc >> 16:04X}",
                            "version": ver,
                            "size": sz,
                            "platform": plat.decode("ascii"),
                            "kind": "DAT8_BANK" if is_dat8 else "STREAM_OR_META",
                            "dat8_field": dat8_sub_cnt,
                        }
                    )
            p = idx + 4
        off += step

    # Calcula cobertura e eventuais gaps entre blocos MUSX
    gap_count = 0
    gap_bytes = 0
    for i in range(len(entries) - 1):
        end_2k = (entries[i]["offset"] + entries[i]["size"] + 0x7FF) & ~0x7FF
        nxt = entries[i + 1]["offset"]
        if nxt > end_2k:
            gap_count += 1
            gap_bytes += nxt - end_2k

    last_end = (entries[-1]["offset"] + entries[-1]["size"] + 0x7FF) & ~0x7FF if entries else 0
    prefixes: dict[str, int] = {}
    kinds: dict[str, int] = {}
    for e in entries:
        prefixes[e["prefix"]] = prefixes.get(e["prefix"], 0) + 1
        kinds[e["kind"]] = kinds.get(e["kind"], 0) + 1

    return {
        "total_size": total_size,
        "musx_count": len(entries),
        "last_end": last_end,
        "end_diff_bytes": total_size - last_end,
        "gap_count": gap_count,
        "gap_bytes": gap_bytes,
        "prefixes": prefixes,
        "kinds": kinds,
        "top_largest": sorted(entries, key=lambda x: -x["size"])[:10],
        "entries": entries,
    }


def inspect_x360(iso_path: Path, extract_hc: int | None, extract_out: Path | None) -> list[dict]:
    tools_dir = Path(__file__).resolve().parent
    xiso_mod = SourceFileLoader("xiso_inspector", str(tools_dir / "00_xiso_inspector.py")).load_module()
    results = []

    with xiso_mod.XISOReader(iso_path) as r:
        files = {e.relative_path.lower(): e for e in r.list_files()}
        targets = [
            "data/file_com.000",
            "data/file_usa.000",
            "data/file_fre.000",
            "data/file_spa.000",
            "data/file_ger.000",
            "data/file_ita.000",
            "data/file_dut.000",
        ]
        for rel in targets:
            fe = files.get(rel)
            if fe is None:
                continue
            print(f"[X360] Escaneando {fe.relative_path} ({fe.size / 1048576:.2f} MB)...")
            info = scan_musx_stream(lambda o, n, base=fe.partition_offset: r.read_bytes(base + o, n), fe.size)
            info["platform_source"] = "Xbox 360"
            info["pack_path"] = fe.relative_path
            results.append(info)
            print(
                f"  -> {info['musx_count']} MUSX v10 | end_diff={info['end_diff_bytes']} B | "
                f"gaps={info['gap_count']} ({info['gap_bytes']:,} B) | {info['prefixes']}"
            )
            if extract_hc is not None and extract_out is not None:
                for e in info["entries"]:
                    if e["hashcode"] == extract_hc:
                        extract_out.mkdir(parents=True, exist_ok=True)
                        raw = r.read_bytes(fe.partition_offset + e["offset"], e["size"])
                        out_f = extract_out / f"x360_{Path(fe.relative_path).stem}_{e['hashcode_hex']}.musx"
                        out_f.write_bytes(raw)
                        print(f"  [EXTRACT] Salvo: {out_f} ({len(raw):,} B)")

    return results


def inspect_wii(rvz_path: Path) -> list[dict]:
    tools_dir = Path(__file__).resolve().parent
    rvz_mod = SourceFileLoader("rvz_inspector", str(tools_dir / "00_rvz_inspector.py")).load_module()
    results = []

    with rvz_mod.RVZReader(rvz_path) as r:
        part = r.find_game_partition()
        _, fst_files = r.parse_partition_filesystem(part)
        files = {e.relative_path.lower(): e for e in fst_files}
        targets = [
            "data/file_com.000",
            "data/file_usa.000",
            "data/file_fre.000",
            "data/file_spa.000",
            "data/file_ger.000",
            "data/file_ita.000",
            "data/file_dut.000",
        ]
        for rel in targets:
            fe = files.get(rel)
            if fe is None:
                continue
            print(f"[WII ] Escaneando {fe.relative_path} ({fe.size / 1048576:.2f} MB)...")
            info = scan_musx_stream(lambda o, n, f=fe: r.read_partition_bytes(part, f.partition_offset + o, n), fe.size)
            info["platform_source"] = "Nintendo Wii"
            info["pack_path"] = fe.relative_path
            results.append(info)
            print(
                f"  -> {info['musx_count']} MUSX v10 | end_diff={info['end_diff_bytes']} B | "
                f"gaps={info['gap_count']} ({info['gap_bytes']:,} B) | {info['prefixes']}"
            )

    return results


def write_markdown_report(packs: list[dict], md_path: Path) -> None:
    lines = [
        "# Catálogo de Áudio MUSX v10 — Rio: The Video Game (Xbox 360 & Wii)",
        "",
        "| Plataforma | Pacote | Tamanho (MB) | Blocos MUSX v10 | Diff Final | Gaps | Prefixos |",
        "|---|---|---:|---:|---:|---:|---|",
    ]
    for p in packs:
        pf_str = ", ".join(f"`{k}`: {v}" for k, v in sorted(p["prefixes"].items()))
        lines.append(
            f"| {p['platform_source']} | `{p['pack_path']}` | {p['total_size']/1048576:.2f} | "
            f"{p['musx_count']} | `{p['end_diff_bytes']} B` | {p['gap_count']} ({p['gap_bytes']//1024} KB) | {pf_str} |"
        )

    lines.append("")
    lines.append("## Maiores Bancos / Trilhas (`File_COM.000` — Xbox 360)")
    lines.append("")
    x_com = next((p for p in packs if p["platform_source"] == "Xbox 360" and "file_com" in p["pack_path"].lower()), None)
    if x_com:
        lines.append("| Hashcode | Offset | Tamanho (MB) | Tipo |")
        lines.append("|---|---:|---:|---|")
        for e in x_com["top_largest"]:
            lines.append(
                f"| `{e['hashcode_hex']}` | `0x{e['offset']:08X}` | {e['size']/1048576:.2f} | {e['kind']} |"
            )

    md_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description="Catalogador e extrator de áudio MUSX v10 (X360 & Wii).")
    parser.add_argument("--x360-iso", type=Path, default=None, help="ISO Xbox 360 de Rio.")
    parser.add_argument("--wii-rvz", type=Path, default=None, help="Imagem RVZ Wii de Rio.")
    parser.add_argument("--report-dir", type=Path, default=Path("work/reports"), help="Pasta dos relatórios.")
    parser.add_argument("--extract-hashcode", type=str, default=None, help="Extrai um banco MUSX específico (hex).")
    parser.add_argument("--extract-dir", type=Path, default=Path("work/extracted/x360/audio"), help="Pasta de extração.")
    args = parser.parse_args()

    extract_hc = int(args.extract_hashcode, 16) if args.extract_hashcode else None
    packs: list[dict] = []

    if args.x360_iso:
        packs.extend(inspect_x360(args.x360_iso, extract_hc, args.extract_dir))
    if args.wii_rvz:
        packs.extend(inspect_wii(args.wii_rvz))

    args.report_dir.mkdir(parents=True, exist_ok=True)
    json_path = args.report_dir / "musx_audio_catalog.json"
    md_path = args.report_dir / "musx_audio_catalog.md"

    # Salva resumo completo em JSON
    json_path.write_text(json.dumps({"packs": packs}, indent=2), encoding="utf-8")
    write_markdown_report(packs, md_path)
    print(f"\n[DONE] Relatórios salvos em:\n  - {json_path}\n  - {md_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
