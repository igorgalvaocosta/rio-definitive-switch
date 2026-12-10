#!/usr/bin/env python3
"""
Rio Definitive Edition — Decodificador de Texturas EngineXT (Xbox 360 Xenos & PNG puro).

Inclui:
  - Untiling Xbox 360 Xenos (XGAddress2DTiledOffset) para formatos 32bpp (ARGB8888),
    64bpp/bloco (DXT1/BC1) e 128bpp/bloco (DXT3/DXT5/BC2/BC3).
  - Decodificadores DXT1/BC1 e DXT5/BC3 para RGBA8 (para pré-visualização e validação em PNG).
  - Escritor PNG 100% em biblioteca padrão Python (struct + zlib, zero dependências externas).
"""

from __future__ import annotations

import struct
import zlib


def write_png_rgba(path: str, width: int, height: int, rgba_bytes: bytes | bytearray) -> None:
    """Grava uma imagem RGBA8 em PNG usando apenas struct e zlib da biblioteca padrão."""
    if len(rgba_bytes) != width * height * 4:
        raise ValueError(
            f"Tamanho RGBA inválido: {len(rgba_bytes)} vs {width * height * 4} ({width}x{height})"
        )

    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    stride = width * 4
    raw_rows = bytearray((stride + 1) * height)
    for y in range(height):
        dst = y * (stride + 1)
        raw_rows[dst] = 0  # Filter type 0 (None)
        src = y * stride
        raw_rows[dst + 1 : dst + 1 + stride] = rgba_bytes[src : src + stride]

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)  # 8-bit RGBA
    idat = zlib.compress(bytes(raw_rows), level=6)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def xg_tiled_offset_2d(x: int, y: int, aligned_width: int, log_bpp: int) -> int:
    """
    Calcula o índice de texel/bloco no buffer Xenos 2D tiled (Xbox 360).
    Fórmula clássica XGAddress2DTiledOffset (XDK / Xenia).
    """
    macro = ((x >> 5) + (y >> 5) * (aligned_width >> 5)) << (log_bpp + 7)
    micro = (((x & 7) + ((y & 6) << 2)) << log_bpp)
    offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 8) << (3 + log_bpp))
    tiled_byte = (
        ((offset & ~0x1FF) << 3)
        + ((offset & 0x1C0) << 2)
        + (offset & 0x3F)
        + ((y & 16) << 7)
        + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)
    )
    return tiled_byte >> log_bpp


def untile_x360_2d(
    tiled: bytes, width_units: int, height_units: int, bytes_per_unit: int
) -> bytearray:
    """
    Desfaz o 2D tiling da GPU Xenos (Xbox 360).
    Para ARGB8888: width_units=width, height_units=height, bytes_per_unit=4.
    Para DXT1/BC1: width_units=width//4, height_units=height//4, bytes_per_unit=8.
    Para DXT5/BC3: width_units=width//4, height_units=height//4, bytes_per_unit=16.
    """
    log_bpp_map = {1: 0, 2: 1, 4: 2, 8: 3, 16: 4}
    if bytes_per_unit not in log_bpp_map:
        raise ValueError(f"bytes_per_unit não suportado: {bytes_per_unit}")
    log_bpp = log_bpp_map[bytes_per_unit]
    aligned_w = (width_units + 31) & ~31

    out = bytearray(width_units * height_units * bytes_per_unit)
    src_len = len(tiled)

    for y in range(height_units):
        row_dst = y * width_units * bytes_per_unit
        y_macro_part = (y >> 5) * (aligned_w >> 5)
        y_micro_part = (y & 6) << 2
        y_bit8 = (y & 8) << (3 + log_bpp)
        y_bit16 = (y & 16) << 7
        y_bank = (y & 8) >> 2

        for x in range(width_units):
            macro = ((x >> 5) + y_macro_part) << (log_bpp + 7)
            micro = ((x & 7) + y_micro_part) << log_bpp
            offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + y_bit8
            src_byte = (
                ((offset & ~0x1FF) << 3)
                + ((offset & 0x1C0) << 2)
                + (offset & 0x3F)
                + y_bit16
                + (((y_bank + (x >> 3)) & 3) << 6)
            )
            dst_byte = row_dst + x * bytes_per_unit
            if src_byte + bytes_per_unit <= src_len:
                out[dst_byte : dst_byte + bytes_per_unit] = tiled[
                    src_byte : src_byte + bytes_per_unit
                ]

    return out


def swap16_buffer(data: bytes | bytearray) -> bytearray:
    """Inverte endianness de cada palavra de 16 bits (necessário para DXT no Xbox 360)."""
    out = bytearray(data)
    out[0::2], out[1::2] = out[1::2], out[0::2]
    return out


def argb8888_be_to_rgba8(data: bytes | bytearray) -> bytearray:
    """Converte buffer ARGB8888 Big-Endian (A, R, G, B) para RGBA8 (R, G, B, A)."""
    out = bytearray(len(data))
    out[0::4] = data[1::4]  # R
    out[1::4] = data[2::4]  # G
    out[2::4] = data[3::4]  # B
    out[3::4] = data[0::4]  # A
    return out


def _rgb565_to_rgb888(c: int) -> tuple[int, int, int]:
    r = ((c >> 11) & 31) * 255 // 31
    g = ((c >> 5) & 63) * 255 // 63
    b = (c & 31) * 255 // 31
    return (r, g, b)


def decode_dxt1_to_rgba8(dxt_linear: bytes | bytearray, width: int, height: int) -> bytearray:
    """Decodifica buffer linear DXT1/BC1 (Little-Endian) para RGBA8."""
    bw = max(1, width // 4)
    bh = max(1, height // 4)
    out = bytearray(width * height * 4)
    pos = 0
    for by in range(bh):
        for bx in range(bw):
            c0, c1, bits = struct.unpack_from("<HHI", dxt_linear, pos)
            pos += 8
            r0, g0, b0 = _rgb565_to_rgb888(c0)
            r1, g1, b1 = _rgb565_to_rgb888(c1)
            if c0 > c1:
                pal = (
                    (r0, g0, b0, 255),
                    (r1, g1, b1, 255),
                    ((2 * r0 + r1) // 3, (2 * g0 + g1) // 3, (2 * b0 + b1) // 3, 255),
                    ((r0 + 2 * r1) // 3, (g0 + 2 * g1) // 3, (b0 + 2 * b1) // 3, 255),
                )
            else:
                pal = (
                    (r0, g0, b0, 255),
                    (r1, g1, b1, 255),
                    ((r0 + r1) // 2, (g0 + g1) // 2, (b0 + b1) // 2, 255),
                    (0, 0, 0, 0),
                )
            for py in range(4):
                y = by * 4 + py
                if y >= height:
                    continue
                for px in range(4):
                    x = bx * 4 + px
                    if x >= width:
                        continue
                    code = (bits >> ((py * 4 + px) * 2)) & 3
                    r, g, b, a = pal[code]
                    dst = (y * width + x) * 4
                    out[dst] = r
                    out[dst + 1] = g
                    out[dst + 2] = b
                    out[dst + 3] = a
    return out


def decode_dxt5_to_rgba8(dxt_linear: bytes | bytearray, width: int, height: int) -> bytearray:
    """Decodifica buffer linear DXT5/BC3 (Little-Endian) para RGBA8."""
    bw = max(1, width // 4)
    bh = max(1, height // 4)
    out = bytearray(width * height * 4)
    pos = 0
    for by in range(bh):
        for bx in range(bw):
            a0 = dxt_linear[pos]
            a1 = dxt_linear[pos + 1]
            abits = int.from_bytes(dxt_linear[pos + 2 : pos + 8], "little")
            c0, c1, cbits = struct.unpack_from("<HHI", dxt_linear, pos + 8)
            pos += 16

            if a0 > a1:
                apal = (
                    a0,
                    a1,
                    (6 * a0 + 1 * a1) // 7,
                    (5 * a0 + 2 * a1) // 7,
                    (4 * a0 + 3 * a1) // 7,
                    (3 * a0 + 4 * a1) // 7,
                    (2 * a0 + 5 * a1) // 7,
                    (1 * a0 + 6 * a1) // 7,
                )
            else:
                apal = (
                    a0,
                    a1,
                    (4 * a0 + 1 * a1) // 5,
                    (3 * a0 + 2 * a1) // 5,
                    (2 * a0 + 3 * a1) // 5,
                    (1 * a0 + 4 * a1) // 5,
                    0,
                    255,
                )

            r0, g0, b0 = _rgb565_to_rgb888(c0)
            r1, g1, b1 = _rgb565_to_rgb888(c1)
            cpal = (
                (r0, g0, b0),
                (r1, g1, b1),
                ((2 * r0 + r1) // 3, (2 * g0 + g1) // 3, (2 * b0 + b1) // 3),
                ((r0 + 2 * r1) // 3, (g0 + 2 * g1) // 3, (b0 + 2 * b1) // 3),
            )
            for py in range(4):
                y = by * 4 + py
                if y >= height:
                    continue
                for px in range(4):
                    x = bx * 4 + px
                    if x >= width:
                        continue
                    idx = py * 4 + px
                    a = apal[(abits >> (idx * 3)) & 7]
                    r, g, b = cpal[(cbits >> (idx * 2)) & 3]
                    dst = (y * width + x) * 4
                    out[dst] = r
                    out[dst + 1] = g
                    out[dst + 2] = b
                    out[dst + 3] = a
    return out
