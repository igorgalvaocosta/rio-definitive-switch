#!/usr/bin/env python3
"""
Rio Definitive Edition — Descompressor Eurocom EDL (EDL0 / EDL1 / EDL2 — "EDL\\x82").

Verificado instrução por instrução diretamente contra o binário original de Rio (EngineXT):
  - Cabeçalho de 12 bytes:
      +0x00: magic "EDL" + flags (bit 7 = 0x80 -> Big-Endian; bits 0..3 = 0 Store, 1 EDL1, 2 EDL2)
      +0x04: compressed_size (inclui cabeçalho de 12 bytes)
      +0x08: uncompressed_size
  - EDL0 (0x00 / 0x80): cópia direta sem compressão.
  - EDL1 (0x01 / 0x81): Huffman canônico + LZSS (função 0x8033CD90 em main.dol).
  - EDL2 (0x02 / 0x82): LZSS rápido em bitstream LSB-first de palavras de 32 bits
    (função 0x8033D6E0 em main.dol — usado nos blocos .edb de Wii e Xbox 360).
"""

from __future__ import annotations

import struct


LENGTH_BASE = (
    0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 20, 24, 28,
    32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 255,
)
LENGTH_EXTRA = (
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
)
DIST_BASE = (
    0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192,
    256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096, 6144, 8192, 12288, 16384, 24576,
)
DIST_EXTRA = (
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
)


class _WordBitReader:
    """Leitor LSB-first alimentado em palavras de 32 bits (Big-Endian ou Little-Endian)."""

    __slots__ = ("_words", "_idx", "_nwords", "buf", "nbits")

    def __init__(self, payload: bytes, big_endian: bool) -> None:
        pad = (-len(payload)) & 3
        if pad:
            payload = payload + (b"\x00" * pad)
        fmt = f">{len(payload) // 4}I" if big_endian else f"<{len(payload) // 4}I"
        self._words = struct.unpack(fmt, payload)
        self._nwords = len(self._words)
        self._idx = 0
        self.buf = 0
        self.nbits = 0

    def ensure(self, n: int) -> None:
        while self.nbits < n and self._idx < self._nwords:
            self.buf |= self._words[self._idx] << self.nbits
            self.nbits += 32
            self._idx += 1

    def read(self, n: int) -> int:
        if n == 0:
            return 0
        if self.nbits < n:
            self.ensure(n)
        val = self.buf & ((1 << n) - 1)
        self.buf >>= n
        self.nbits -= n
        return val


def _reverse_bits(value: int, width: int) -> int:
    rev = 0
    for _ in range(width):
        rev = (rev << 1) | (value & 1)
        value >>= 1
    return rev


def _build_huffman_lut(lengths: list[int]) -> tuple[list[int], int]:
    max_len = max(lengths, default=0)
    if max_len == 0:
        return ([], 0)
    if max_len > 15:
        raise ValueError(f"Comprimento Huffman EDL1 inválido: {max_len}")

    by_len: list[list[int]] = [[] for _ in range(max_len + 1)]
    for sym, blen in enumerate(lengths):
        if blen > 0:
            by_len[blen].append(sym)

    table_size = 1 << max_len
    lut = [0] * table_size
    code = 0
    prev_len = 0

    for blen in range(1, max_len + 1):
        syms = by_len[blen]
        if not syms:
            continue
        if prev_len:
            code <<= blen - prev_len
        prev_len = blen
        step = 1 << blen
        for sym in syms:
            rev = _reverse_bits(code, blen)
            entry = (sym << 5) | blen
            for slot in range(rev, table_size, step):
                lut[slot] = entry
            code += 1

    return (lut, max_len)


def _decompress_edl1(payload: bytes, big_endian: bool, uncomp_size: int) -> bytes:
    """Descompressor EDL1 (Huffman canônico + LZSS — 0x8033CD90)."""
    br = _WordBitReader(payload, big_endian=big_endian)
    out = bytearray()
    prev_bitlen = 0
    lit_lut: list[int] = []
    lit_max = 0
    dist_lut: list[int] = []
    dist_max = 0

    while True:
        block_mode = br.read(1)
        if block_mode == 0:
            num = br.read(15)
            for _ in range(num):
                out.append(br.read(8))
        else:
            for tree_idx in range(2):
                n_syms = br.read(9)
                if n_syms > 0:
                    lengths = [0] * n_syms
                    for sym in range(n_syms):
                        if br.read(1):
                            prev_bitlen = br.read(4)
                        lengths[sym] = prev_bitlen
                    lut, mlen = _build_huffman_lut(lengths)
                    if tree_idx == 0:
                        lit_lut, lit_max = lut, mlen
                    else:
                        dist_lut, dist_max = lut, mlen

            lit_mask = (1 << lit_max) - 1
            dist_mask = (1 << dist_max) - 1 if dist_max else 0

            while True:
                if br.nbits < lit_max:
                    br.ensure(lit_max)
                entry = lit_lut[br.buf & lit_mask]
                blen = entry & 31
                if blen == 0:
                    raise ValueError(f"Código Huffman inválido (EDL1 lit/len) em {len(out)}")
                br.buf >>= blen
                br.nbits -= blen
                sym = entry >> 5

                if sym < 0x100:
                    out.append(sym)
                elif sym == 0x100:
                    break
                else:
                    idx = sym - 0x101
                    length = LENGTH_BASE[idx] + br.read(LENGTH_EXTRA[idx]) + 3
                    if br.nbits < dist_max:
                        br.ensure(dist_max)
                    d_entry = dist_lut[br.buf & dist_mask]
                    d_blen = d_entry & 31
                    if d_blen == 0:
                        raise ValueError(f"Código Huffman inválido (EDL1 dist) em {len(out)}")
                    br.buf >>= d_blen
                    br.nbits -= d_blen
                    d_sym = d_entry >> 5
                    dist = DIST_BASE[d_sym] + br.read(DIST_EXTRA[d_sym]) + 1
                    start = len(out) - dist
                    if dist == 1:
                        out.extend(bytes([out[start]]) * length)
                    elif dist >= length:
                        out.extend(out[start : start + length])
                    else:
                        for i in range(length):
                            out.append(out[start + i])

        if br.read(1):
            break

    if len(out) != uncomp_size:
        raise ValueError(f"Tamanho EDL1 divergente: obtido {len(out)}, esperado {uncomp_size}")
    return bytes(out)


def _decompress_edl2(payload: bytes, big_endian: bool, uncomp_size: int) -> bytes:
    """Descompressor EDL2 (LZSS em bitstream LSB-first de 32 bits — 0x8033D6E0)."""
    br = _WordBitReader(payload, big_endian=big_endian)
    out = bytearray()
    read = br.read

    def read_var_dist() -> int:
        hi = 0
        if read(1):
            hi = read(1)
            if read(1):
                b = read(1)
                hi = (hi << 1) + b + 4
                if not read(1):
                    hi = (hi << 1) + read(1)
            elif hi == 0:
                hi = read(1) + 2
        return (hi << 8) + read(8) + 1

    while True:
        if not read(1):
            out.append(read(8))
            continue

        if not read(1):
            length = read(1) + 4
            if read(1):
                length = ((length - 1) << 1) + read(1)
            if length == 9:
                run_len = (read(4) << 2) + 12
                for _ in range(run_len):
                    out.append(read(8))
                continue
            dist = read_var_dist()
        else:
            if not read(1):
                length = 2
                dist = read(8) + 1
            else:
                if not read(1):
                    length = 3
                    dist = read_var_dist()
                else:
                    v = read(8)
                    if v == 0:
                        break
                    length = v + 8
                    dist = read_var_dist()

        start = len(out) - dist
        if start < 0:
            raise ValueError(f"Distância EDL2 inválida ({dist}) em out_pos={len(out)}")
        if dist == 1:
            out.extend(bytes([out[start]]) * length)
        elif dist >= length:
            out.extend(out[start : start + length])
        else:
            for i in range(length):
                out.append(out[start + i])

    if len(out) != uncomp_size:
        raise ValueError(f"Tamanho EDL2 divergente: obtido {len(out)}, esperado {uncomp_size}")
    return bytes(out)


def decompress_edl(data: bytes) -> bytes:
    """Descomprime um bloco com cabeçalho Eurocom EDL (EDL0 / EDL1 / EDL2)."""
    if len(data) < 12 or data[:3] != b"EDL":
        raise ValueError(f"Cabeçalho EDL inválido: {data[:4]!r}")

    flag = data[3]
    big_endian = bool(flag & 0x80)
    mode_type = flag & 0x0F
    endian_prefix = ">" if big_endian else "<"
    comp_size, uncomp_size = struct.unpack_from(f"{endian_prefix}II", data, 4)

    if mode_type == 0:
        return data[12 : 12 + uncomp_size]
    payload = data[12 : max(12, comp_size)]
    if mode_type == 1:
        return _decompress_edl1(payload, big_endian, uncomp_size)
    if mode_type == 2:
        return _decompress_edl2(payload, big_endian, uncomp_size)
    raise NotImplementedError(f"Tipo EDL não suportado: 0x{flag:02X}")
