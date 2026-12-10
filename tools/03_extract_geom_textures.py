#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 03: Extrator e Decodificador de Texturas GEOM v282 (Xbox 360).

Objetivo:
  Ler um arquivo .edb (GEOM v282) extraído da versão Xbox 360 de Rio (2011), descomprimir
  automaticamente os blocos EDL2 (EDL\\x82), identificar todos os blocos de textura (0x08000008),
  desfazer o tiling Xenos quando ativo e exportar PNGs reais para validação visual.

Uso:
  python tools/03_extract_geom_textures.py --input "work/extracted/x360/samples/279_40100076.edb" --output "work/converted/x360/textures_40100076" --max-textures 5
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from parsers.edl import decompress_edl
from parsers.textures import (
    argb8888_be_to_rgba8,
    decode_dxt1_to_rgba8,
    decode_dxt5_to_rgba8,
    swap16_buffer,
    untile_x360_2d,
    write_png_rgba,
)


def parse_geom_blocks(data: bytes) -> list[tuple[int, int, int, int]]:
    magic, hc, ver = struct.unpack_from(">4sII", data, 0)
    if magic != b"GEOM":
        raise ValueError(f"Arquivo não é GEOM: {magic!r}")
    hdr_sz = struct.unpack_from(">I", data, 0x18)[0]
    v3c = struct.unpack_from(">I", data, 0x3C)[0]
    blk_off = 0x3C + v3c
    blk_cnt = (hdr_sz - blk_off) // 16
    return [struct.unpack_from(">IIII", data, blk_off + i * 16) for i in range(blk_cnt)]


def decode_x360_texture_block(blk: bytes) -> tuple[int, int, str, bytearray] | None:
    """Decodifica um bloco 0x08000008 (EXTexture Xbox 360) para RGBA8."""
    if len(blk) < 0x70:
        return None
    asset_type = struct.unpack_from(">I", blk, 0)[0]
    if asset_type != 0x08000008:
        return None

    width, height, depth = struct.unpack_from(">HHH", blk, 0x28)
    tex_flags = blk[0x2E]
    tex_fmt = blk[0x2F]
    mip_count = blk[0x33]
    data_rel = struct.unpack_from(">I", blk, 0x50)[0]
    data_off = 0x50 + data_rel
    pixel_size = struct.unpack_from(">I", blk, 0x60)[0]

    payload = blk[data_off : data_off + pixel_size]
    # Bit 4 (0x10) ou bit 2 (0x04) no campo tex_flags / formato Xenos:
    # Vamos inferir tiling também pelo tamanho e testar formatos conhecidos!
    if tex_fmt == 0x01:
        # 32-bit ARGB8888 (4 bytes/pixel)
        expected = width * height * 4
        if len(payload) < expected:
            return None
        is_tiled = bool(tex_flags & 0x10)
        linear = untile_x360_2d(payload, width, height, 4) if is_tiled else payload[:expected]
        rgba = argb8888_be_to_rgba8(linear)
        return (width, height, f"ARGB8888_tiled={is_tiled}_mips={mip_count}", rgba)

    if tex_fmt == 0x04:
        # DXT1 / BC1 (8 bytes por bloco 4x4)
        bw, bh = max(1, width // 4), max(1, height // 4)
        linear = untile_x360_2d(payload, bw, bh, 8)
        linear_le = swap16_buffer(linear)
        rgba = decode_dxt1_to_rgba8(linear_le, width, height)
        return (width, height, f"DXT1_mips={mip_count}", rgba)

    if tex_fmt in (0x05, 0x06):
        # DXT5 / BC3 (16 bytes por bloco 4x4)
        bw, bh = max(1, width // 4), max(1, height // 4)
        linear = untile_x360_2d(payload, bw, bh, 16)
        linear_le = swap16_buffer(linear)
        rgba = decode_dxt5_to_rgba8(linear_le, width, height)
        return (width, height, f"DXT5_fmt{tex_fmt}_mips={mip_count}", rgba)

    print(
        f"  [WARN] Formato de textura ainda não mapeado: {width}x{height} "
        f"flags=0x{tex_flags:02X} fmt=0x{tex_fmt:02X} mips={mip_count} size={pixel_size}"
    )
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description="Extrator de texturas HD de arquivos GEOM v282 (Xbox 360).")
    parser.add_argument("--input", required=True, type=Path, help="Arquivo .edb (Xbox 360).")
    parser.add_argument("--output", required=True, type=Path, help="Pasta de saída para PNGs.")
    parser.add_argument(
        "--max-textures",
        type=int,
        default=0,
        help="Limite máximo de texturas a exportar (0 = todas).",
    )
    parser.add_argument(
        "--min-dim",
        type=int,
        default=16,
        help="Ignora texturas menores que esta dimensão (padrão: 16px).",
    )
    args = parser.parse_args()

    edb_data = args.input.read_bytes()
    blocks = parse_geom_blocks(edb_data)
    args.output.mkdir(parents=True, exist_ok=True)

    exported = 0
    for idx, (boff, bsz, buncomp, bflg) in enumerate(blocks):
        if args.max_textures and exported >= args.max_textures:
            break
        raw = edb_data[boff : boff + bsz]
        if buncomp > 0 and raw[:3] == b"EDL":
            # Checagem rápida: só descomprime se cabeçalho indicar tamanho relevante
            if buncomp < 128:
                continue
            blk = decompress_edl(raw)
        else:
            blk = raw

        if len(blk) < 0x70 or struct.unpack_from(">I", blk, 0)[0] != 0x08000008:
            continue

        w, h = struct.unpack_from(">HH", blk, 0x28)
        if w < args.min_dim and h < args.min_dim:
            continue

        res = decode_x360_texture_block(blk)
        if res is None:
            continue
        width, height, desc, rgba = res
        out_png = args.output / f"{args.input.stem}_blk{idx:03d}_{width}x{height}_{desc}.png"
        write_png_rgba(str(out_png), width, height, rgba)
        exported += 1
        print(f"[OK] Exportada: {out_png.name}")

    print(f"[DONE] Total de texturas HD exportadas: {exported}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
