#!/usr/bin/env python3
"""
Testes unitários sintéticos (sem dependência de arquivos protegidos por direitos autorais)
para os parsers de EngineXT do projeto Rio Definitive Edition.

Execução:
  python -m unittest discover -s tools/tests -v
"""

from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS_DIR))

from parsers.edl import decompress_edl
from parsers.geom import decode_dec3n_x360, parse_exmesh_x360
from parsers.textures import (
    argb8888_be_to_rgba8,
    decode_dxt1_to_rgba8,
    decode_dxt5_to_rgba8,
    decode_dxn_bc5_to_rgba8,
    swap16_buffer,
    untile_x360_2d,
    write_png_rgba,
)


class TestEDLParser(unittest.TestCase):
    def test_edl0_uncompressed_roundtrip(self) -> None:
        payload = b"RioDefinitiveEngineXTTestPayload1234"
        # EDL0: magic + flags(0) + comp_size + uncomp_size (big-endian)
        comp_size = 12 + len(payload)
        blob = b"EDL\x00" + struct.pack(">II", comp_size, len(payload)) + payload
        self.assertEqual(decompress_edl(blob), payload)

    def test_invalid_magic_raises(self) -> None:
        with self.assertRaises(ValueError):
            decompress_edl(b"NOPE000011112222")


class TestTextureDecoders(unittest.TestCase):
    def test_argb8888_be_to_rgba8(self) -> None:
        # A=0x80, R=0x11, G=0x22, B=0x33 -> R, G, B, A
        res = argb8888_be_to_rgba8(bytes([0x80, 0x11, 0x22, 0x33]))
        self.assertEqual(bytes(res), bytes([0x11, 0x22, 0x33, 0x80]))

    def test_swap16_buffer(self) -> None:
        self.assertEqual(bytes(swap16_buffer(b"\x12\x34\x56\x78")), b"\x34\x12\x78\x56")

    def test_dxt1_solid_white_block(self) -> None:
        # c0=0xFFFF (white), c1=0x0000 (black), all indices=0 -> 16 white pixels
        block = struct.pack("<HHI", 0xFFFF, 0x0000, 0x00000000)
        rgba = decode_dxt1_to_rgba8(block, 4, 4)
        self.assertEqual(len(rgba), 4 * 4 * 4)
        self.assertEqual(tuple(rgba[:4]), (255, 255, 255, 255))

    def test_dxt5_alpha_and_color_block(self) -> None:
        # a0=200, a1=100, abits=0 (all a0), c0=0xF800 (red), c1=0x0000, cbits=0
        block = bytes([200, 100]) + bytes(6) + struct.pack("<HHI", 0xF800, 0x0000, 0x00000000)
        rgba = decode_dxt5_to_rgba8(block, 4, 4)
        self.assertEqual(tuple(rgba[:4]), (255, 0, 0, 200))

    def test_dxn_bc5_flat_normal_map(self) -> None:
        # X=128 (~0.0), Y=128 (~0.0) -> Z ~= 255 (1.0)
        ch = bytes([128, 128]) + bytes(6)
        rgba = decode_dxn_bc5_to_rgba8(ch + ch, 4, 4)
        r, g, b, a = rgba[:4]
        self.assertEqual((r, g, a), (128, 128, 255))
        self.assertGreaterEqual(b, 254)

    def test_untile_x360_2d_dimensions(self) -> None:
        buf = bytes(32 * 32 * 4)
        lin = untile_x360_2d(buf, 32, 32, 4)
        self.assertEqual(len(lin), 32 * 32 * 4)


class TestGeometryParser(unittest.TestCase):
    def test_dec3n_unit_normals(self) -> None:
        # X=+511 (0x1FF), Y=0, Z=0 -> (1.0, 0.0, 0.0)
        nx, ny, nz = decode_dec3n_x360(0x000001FF)
        self.assertAlmostEqual(nx, 1.0, places=3)
        self.assertAlmostEqual(ny, 0.0, places=3)
        self.assertAlmostEqual(nz, 0.0, places=3)

    def test_synthetic_multi_submesh_exmesh(self) -> None:
        # Constrói um bloco EXMesh sintético válido com 2 grupos, 2 draw calls e 6 vértices (stride 28B)
        num_groups = 2
        vc = 6
        ic = 6  # 2 triângulos (1 por draw call)
        stride = 28

        # Cabeçalho + 2 grupos (0x80..0xFF) + 2 draw calls (0x100..0x13F) + VB (6*28=168B -> 0x140..0x1E7) + IB (12B -> 0x1E8..0x1F3)
        vb_off = 0x140
        idx_off = vb_off + vc * stride  # 0x1E8
        reloc_start = idx_off + ((ic * 2 + 3) & ~3)  # 0x1F4
        data_sz = reloc_start - 0x28 + 4

        buf = bytearray(reloc_start + 16)
        struct.pack_into(">I", buf, 0x00, 0x08000009)
        struct.pack_into(">I", buf, 0x24, data_sz)
        struct.pack_into(">H", buf, 0x34, num_groups)
        struct.pack_into(">I", buf, 0x3C, 0x10000002)  # static
        struct.pack_into(">I", buf, 0x54, 2)  # num_materials
        struct.pack_into(">II", buf, 0x5C, vc, ic)

        # BBox dos 2 grupos: [-1, -1, -1] .. [1, 1, 1]
        for gi in range(num_groups):
            struct.pack_into(">3f", buf, 0x80 + gi * 0x40, -1.0, -1.0, -1.0)
            struct.pack_into(">3f", buf, 0x90 + gi * 0x40, 1.0, 1.0, 1.0)

        # Draw 0: v_base=0, 1 tri (idx 0..2), mat 0x40300001
        struct.pack_into(">BBH6I", buf, 0x100, 3, 0, 0, 1, 0, 0, 3, 0, 0x40300001)
        # Draw 1: v_base=3, 1 tri (idx 3..5), mat 0x40300002
        struct.pack_into(">BBH6I", buf, 0x120, 3, 0, 1, 1, 3, 0, 3, 3, 0x40300002)

        # 6 vértices (stride 28B)
        verts = [(0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1), (-1, 0, 0), (0, -1, 0)]
        for vi, (x, y, z) in enumerate(verts):
            base = vb_off + vi * stride
            struct.pack_into(">3f", buf, base, float(x), float(y), float(z))
            struct.pack_into(">I", buf, base + 0x0C, 0x000001FF)
            struct.pack_into(">2e", buf, base + 0x18, 0.5, 0.5)

        # Índices locais (0,1,2) para ambos os draws; Draw 1 soma v_base=3 -> (3,4,5)
        struct.pack_into(">6H", buf, idx_off, 0, 1, 2, 0, 1, 2)

        mesh = parse_exmesh_x360(bytes(buf))
        self.assertIsNotNone(mesh)
        assert mesh is not None
        self.assertEqual(mesh["kind"], "static")
        self.assertEqual(mesh["stride"], 28)
        self.assertEqual(len(mesh["submeshes"]), 2)
        self.assertEqual(mesh["submeshes"][0]["triangles"], [(0, 1, 2)])
        self.assertEqual(mesh["submeshes"][1]["triangles"], [(3, 4, 5)])
        self.assertEqual(mesh["submeshes"][1]["material_hc"], 0x40300002)


if __name__ == "__main__":
    unittest.main()
