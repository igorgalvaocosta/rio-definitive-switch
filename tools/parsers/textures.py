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

import math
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
    Fórmula exata XGAddress2DTiledOffset (XDK / Xenia), incluindo micro-tile (y & 1) << 4.
    """
    macro = ((x >> 5) + (y >> 5) * (aligned_width >> 5)) << (log_bpp + 7)
    micro = (((x & 7) + ((y & 6) << 2)) << log_bpp)
    offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4) + ((y & 8) << (3 + log_bpp))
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
        y_bit1 = (y & 1) << 4
        y_bit8 = (y & 8) << (3 + log_bpp)
        y_bit16 = (y & 16) << 7
        y_bank = (y & 8) >> 2

        for x in range(width_units):
            macro = ((x >> 5) + y_macro_part) << (log_bpp + 7)
            micro = ((x & 7) + y_micro_part) << log_bpp
            offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + y_bit1 + y_bit8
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


def _decode_bc4_channel(block8: bytes | bytearray, pos: int) -> list[int]:
    """Decodifica 1 bloco BC4 (8 bytes = 2 endpoints + 16 índices de 3 bits) em 16 valores 0..255."""
    c0 = block8[pos]
    c1 = block8[pos + 1]
    bits = int.from_bytes(block8[pos + 2 : pos + 8], "little")
    if c0 > c1:
        pal = (
            c0,
            c1,
            (6 * c0 + 1 * c1) // 7,
            (5 * c0 + 2 * c1) // 7,
            (4 * c0 + 3 * c1) // 7,
            (3 * c0 + 4 * c1) // 7,
            (2 * c0 + 5 * c1) // 7,
            (1 * c0 + 6 * c1) // 7,
        )
    else:
        pal = (
            c0,
            c1,
            (4 * c0 + 1 * c1) // 5,
            (3 * c0 + 2 * c1) // 5,
            (2 * c0 + 3 * c1) // 5,
            (1 * c0 + 4 * c1) // 5,
            0,
            255,
        )
    return [pal[(bits >> (i * 3)) & 7] for i in range(16)]


def decode_dxn_bc5_to_rgba8(dxn_linear: bytes | bytearray, width: int, height: int) -> bytearray:
    """
    Decodifica buffer linear DXN / BC5 (2 canais RG comprimidos, 16 bytes/bloco 4x4)
    para Normal Map RGBA8 reconstruindo Z = sqrt(max(0, 1 - nx^2 - ny^2)).
    """
    bw = max(1, width // 4)
    bh = max(1, height // 4)
    out = bytearray(width * height * 4)
    pos = 0
    for by in range(bh):
        for bx in range(bw):
            # Xbox 360 DXN (GPUTEXTUREFORMAT_DXN): bloco 0 = X (R), bloco 1 = Y (G)
            ch_x = _decode_bc4_channel(dxn_linear, pos)
            ch_y = _decode_bc4_channel(dxn_linear, pos + 8)
            pos += 16
            for py in range(4):
                y = by * 4 + py
                if y >= height:
                    continue
                for px in range(4):
                    x = bx * 4 + px
                    if x >= width:
                        continue
                    idx = py * 4 + px
                    rx = ch_x[idx]
                    ry = ch_y[idx]
                    nx = (rx / 127.5) - 1.0
                    ny = (ry / 127.5) - 1.0
                    nz2 = max(0.0, 1.0 - nx * nx - ny * ny)
                    rz = int(round((math.sqrt(nz2) * 0.5 + 0.5) * 255.0))
                    dst = (y * width + x) * 4
                    out[dst] = rx
                    out[dst + 1] = ry
                    out[dst + 2] = max(0, min(255, rz))
                    out[dst + 3] = 255
    return out


def decode_extexture_x360(blk: bytes) -> dict | None:
    """
    Decodifica um bloco EXTexture (0x08000008) de GEOM v282 (Xbox 360) para RGBA8.

    Formatos comprovados em Rio (X360):
      - fmt=0x01, ratio >= 3.5 (ex. flg=0x10): ARGB8888 (tiled se flg & 0x10)
      - fmt=0x01, ratio < 3.5  (ex. flg=0x04): DXT5 / BC3 (16 B/bloco 4x4, Xenos tiled + swap16)
      - fmt=0x04               (ex. flg=0x04): DXT1 / BC1 (8 B/bloco 4x4, Xenos tiled + swap16)
      - fmt=0x05 / 0x06                      : DXT5 / BC3 (16 B/bloco 4x4, Xenos tiled + swap16)
      - fmt=0x0C               (ex. flg=0x00): DXN  / BC5 Normal Map (16 B/bloco 4x4, Xenos tiled + swap16)
    """
    if len(blk) < 0x70 or struct.unpack_from(">I", blk, 0)[0] != 0x08000008:
        return None

    w, h = struct.unpack_from(">HH", blk, 0x28)
    mips = blk[0x33]
    tflg = blk[0x2E]
    tfmt = blk[0x2F]
    data_off = 0x50 + struct.unpack_from(">I", blk, 0x50)[0]
    pix_sz = struct.unpack_from(">I", blk, 0x60)[0]

    if w == 0 or h == 0 or data_off + pix_sz > len(blk):
        return None

    payload = blk[data_off : data_off + pix_sz]
    ratio = pix_sz / max(1, w * h)
    bw = max(1, w // 4)
    bh = max(1, h // 4)

    if tfmt == 0x01 and (tflg & 0x10) and len(payload) >= w * h * 4:
        lin = untile_x360_2d(payload, w, h, 4)
        rgba = argb8888_be_to_rgba8(lin)
        fmt_name = "ARGB8888"
    elif tfmt == 0x04 and len(payload) >= bw * bh * 8:
        lin = swap16_buffer(untile_x360_2d(payload, bw, bh, 8))
        rgba = decode_dxt1_to_rgba8(lin, w, h)
        fmt_name = "DXT1"
    elif tfmt in (0x01, 0x05, 0x06) and len(payload) >= bw * bh * 16:
        lin = swap16_buffer(untile_x360_2d(payload, bw, bh, 16))
        rgba = decode_dxt5_to_rgba8(lin, w, h)
        fmt_name = "DXT5"
    elif tfmt == 0x0C and len(payload) >= bw * bh * 16:
        lin = swap16_buffer(untile_x360_2d(payload, bw, bh, 16))
        rgba = decode_dxn_bc5_to_rgba8(lin, w, h)
        fmt_name = "DXN_BC5"
    else:
        return None

    return {
        "width": w,
        "height": h,
        "mips": mips,
        "flags": tflg,
        "fmt_code": tfmt,
        "fmt_name": fmt_name,
        "pixel_size": pix_sz,
        "rgba": rgba,
    }
