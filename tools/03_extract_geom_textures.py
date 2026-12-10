#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 03: Extrator e Decodificador de Texturas GEOM v282 (Xbox 360).

Suporta:
  - ARGB8888 (tiled Xenos e linear)
  - DXT1 / BC1 (tiled Xenos + swap16)
  - DXT5 / BC3 (fmt=0x01 flg=0x04 e fmt=0x05/0x06, tiled Xenos + swap16)
  - DXN  / BC5 Normal Maps (fmt=0x0C, reconstruindo canal Z)

Pode ler um .edb extraído (--input) OU diretamente da ISO Xbox 360 (--iso + --hashcode)
sem precisar duplicar arquivos grandes no disco.

Uso (Windows PowerShell):
  python tools/03_extract_geom_textures.py --iso "work/x360_image/Rio (USA, Europe).iso" --hashcode 0x4010019C --output "work/converted/x360/blu"
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from parsers.geom import (
    decompress_geom_block,
    load_x360_edb_from_iso,
    parse_geom_asset_maps,
    parse_geom_block_table,
)
from parsers.textures import decode_extexture_x360, write_png_rgba


def main() -> int:
    parser = argparse.ArgumentParser(description="Extrator de texturas HD de arquivos GEOM v282 (Xbox 360).")
    src = parser.add_mutually_exclusive_group(required=True)
    src.add_argument("--input", type=Path, help="Arquivo .edb (Xbox 360).")
    src.add_argument("--iso", type=Path, help="ISO Xbox 360 (use junto com --hashcode).")
    parser.add_argument("--hashcode", type=str, default=None, help="Hashcode hex do EDB (ex.: 0x4010019C).")
    parser.add_argument("--output", required=True, type=Path, help="Pasta de saída para PNGs.")
    parser.add_argument("--max-textures", type=int, default=0, help="Limite máximo de texturas (0 = todas).")
    parser.add_argument("--min-dim", type=int, default=16, help="Ignora texturas menores que esta dimensão.")
    args = parser.parse_args()

    if args.iso is not None:
        if not args.hashcode:
            parser.error("--hashcode é obrigatório ao usar --iso.")
        hc = int(args.hashcode, 16)
        edb_data, entry_idx = load_x360_edb_from_iso(args.iso, hc)
        stem = f"{entry_idx:03d}_{hc:08X}"
    else:
        edb_data = args.input.read_bytes()
        stem = args.input.stem

    blocks = parse_geom_block_table(edb_data)
    asset_maps = parse_geom_asset_maps(edb_data, len(blocks))
    blk_to_hc = {bidx: thc for thc, bidx in asset_maps["textures"].items()}

    args.output.mkdir(parents=True, exist_ok=True)
    exported = 0

    for idx, entry in enumerate(blocks):
        if args.max_textures and exported >= args.max_textures:
            break
        _boff, _bsz, buncomp, _bflg = entry
        if buncomp > 0 and buncomp < 128:
            continue
        blk = decompress_geom_block(edb_data, entry)
        if len(blk) < 0x70 or struct.unpack_from(">I", blk, 0)[0] != 0x08000008:
            continue

        w, h = struct.unpack_from(">HH", blk, 0x28)
        if w < args.min_dim and h < args.min_dim:
            continue

        tex = decode_extexture_x360(blk)
        if tex is None:
            print(
                f"  [WARN] blk{idx:03d}: formato não suportado "
                f"({w}x{h} flg=0x{blk[0x2E]:02X} fmt=0x{blk[0x2F]:02X} pix={struct.unpack_from('>I', blk, 0x60)[0]})"
            )
            continue

        thc_tag = f"_0x{blk_to_hc[idx]:08X}" if idx in blk_to_hc else ""
        out_png = args.output / f"{stem}_blk{idx:03d}{thc_tag}_{tex['width']}x{tex['height']}_{tex['fmt_name']}.png"
        write_png_rgba(str(out_png), tex["width"], tex["height"], tex["rgba"])
        exported += 1
        print(f"[OK] Exportada: {out_png.name} (mips={tex['mips']})")

    print(f"[DONE] Total de texturas HD exportadas: {exported}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
