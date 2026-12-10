#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 06: Construtor de Pacote de Assets para Nintendo Switch (RMDL / RTEX).

Objetivo:
  Ler diretamente a cópia legal da ISO de Xbox 360 (`Rio (USA, Europe).iso`) e gerar
  ativos binários otimizados Little-Endian ARM64 prontos para carregamento instantâneo
  no Nintendo Switch (`sdmc:/switch/rio_definitive/assets/`) e no build Windows:

  - `.rmdl` (Rio Model v1):
      Header (32 bytes, Little-Endian):
        magic[4]      = b"RMDL"
        version (u32) = 1
        vert_cnt(u32) = número total de vértices
        idx_cnt (u32) = número total de índices (triângulos * 3)
        bbox_min[3f]  = xmin, ymin, zmin
        bbox_max[3f]  = xmax, ymax, zmax
        (Total header = 40 bytes!)
      Vertex Buffer (`vert_cnt * 32 bytes`, alinhado a 16B para ARM64/GPU):
        pos (3f), normal (3f), uv (2f)
      Index Buffer (`idx_cnt * 2 bytes`, u16 LE)

  - `.rtex` (Rio Texture v1):
      Header (16 bytes, Little-Endian):
        magic[4]      = b"RTEX"
        version (u32) = 1
        width   (u16)
        height  (u16)
        format  (u32) = 1 (RGBA8 linear pronto para glTexImage2D)
      Pixels (`width * height * 4 bytes` RGBA8)

Uso (Windows PowerShell):
  python tools/06_build_switch_assets.py --iso "work/x360_image/Rio (USA, Europe).iso" --output "dist/switch/rio_definitive/assets"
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
    parse_exmesh_x360,
    parse_geom_block_table,
)
from parsers.textures import decode_extexture_x360

# Catálogo verificado na Fase 2B: (id_curto, nome_exibicao, hashcode_edb, [mesh_blks], diffuse_tex_blk)
CAST_SPECS = [
    ("blu", "Blu", 0x4010019C, [12, 13], 4),
    ("jade", "Jade (Jewel)", 0x40100249, [14, 15], 8),
    ("rafael", "Rafael", 0x4010024B, [10, 12], 3),
    ("eva", "Eva", 0x40100252, [10, 11], 3),
    ("nico", "Nico", 0x4010025F, [9, 10], 3),
    ("pedro", "Pedro", 0x4010024A, [9, 11], 5),
    ("nigel", "Nigel", 0x401001B2, [7, 5], 0),
    ("luiz", "Luiz", 0x401001B5, [4, 5], 2),
]


def write_rmdl(path: Path, meshes: list[dict]) -> tuple[int, int]:
    positions: list[tuple[float, float, float]] = []
    normals: list[tuple[float, float, float]] = []
    uvs: list[tuple[float, float]] = []
    indices: list[int] = []

    bmin = [1e9, 1e9, 1e9]
    bmax = [-1e9, -1e9, -1e9]

    v_base = 0
    for m in meshes:
        for x, y, z in m["positions"]:
            positions.append((x, y, z))
            bmin[0] = min(bmin[0], x)
            bmin[1] = min(bmin[1], y)
            bmin[2] = min(bmin[2], z)
            bmax[0] = max(bmax[0], x)
            bmax[1] = max(bmax[1], y)
            bmax[2] = max(bmax[2], z)
        normals.extend(m["normals"])
        uvs.extend(m["uvs"])
        for a, b, c in m["triangles"]:
            indices.append(a + v_base)
            indices.append(b + v_base)
            indices.append(c + v_base)
        v_base += m["vertex_count"]

    if v_base > 65535:
        raise ValueError(f"Malha excede limite u16 de vértices ({v_base})")

    out = bytearray()
    out += struct.pack(
        "<4sIII6f",
        b"RMDL",
        1,
        len(positions),
        len(indices),
        bmin[0], bmin[1], bmin[2],
        bmax[0], bmax[1], bmax[2],
    )
    for (x, y, z), (nx, ny, nz), (u, v) in zip(positions, normals, uvs):
        out += struct.pack("<8f", x, y, z, nx, ny, nz, u, v)
    out += struct.pack(f"<{len(indices)}H", *indices)

    path.write_bytes(out)
    return len(positions), len(indices) // 3


def write_rtex(path: Path, tex: dict) -> tuple[int, int]:
    w, h = tex["width"], tex["height"]
    rgba = tex["rgba"]
    header = struct.pack("<4sIHHI", b"RTEX", 1, w, h, 1)
    path.write_bytes(header + bytes(rgba))
    return w, h


def main() -> int:
    parser = argparse.ArgumentParser(description="Gera pacote de assets RMDL/RTEX para Nintendo Switch a partir da ISO X360.")
    parser.add_argument("--iso", required=True, type=Path, help="Caminho da ISO Xbox 360 legal de Rio (2011).")
    parser.add_argument("--output", required=True, type=Path, help="Pasta de saída (ex.: dist/switch/rio_definitive/assets).")
    parser.add_argument("--only", type=str, default=None, help="Lista separada por vírgula de IDs (ex.: blu,jade,nico).")
    args = parser.parse_args()

    wanted = {x.strip().lower() for x in args.only.split(",") if x.strip()} if args.only else None
    args.output.mkdir(parents=True, exist_ok=True)

    built = 0
    for cid, label, hc, mesh_blks, tex_blk in CAST_SPECS:
        if wanted is not None and cid not in wanted:
            continue
        print(f"[BUILD] {label} (0x{hc:08X})...", flush=True)
        edb, _ = load_x360_edb_from_iso(args.iso, hc)
        blocks = parse_geom_block_table(edb)

        meshes = []
        for bi in mesh_blks:
            blk = decompress_geom_block(edb, blocks[bi])
            m = parse_exmesh_x360(blk)
            if m is None:
                raise RuntimeError(f"Falha ao decodificar EXMesh blk{bi} de {label}")
            meshes.append(m)

        tblk = decompress_geom_block(edb, blocks[tex_blk])
        tex = decode_extexture_x360(tblk)
        if tex is None:
            raise RuntimeError(f"Falha ao decodificar EXTexture blk{tex_blk} de {label}")

        rmdl_path = args.output / f"{cid}.rmdl"
        rtex_path = args.output / f"{cid}_diffuse.rtex"
        vc, tc = write_rmdl(rmdl_path, meshes)
        w, h = write_rtex(rtex_path, tex)
        built += 1
        print(
            f"  [OK] {rmdl_path.name}: {vc:,} verts, {tc:,} tris ({rmdl_path.stat().st_size // 1024} KB) | "
            f"{rtex_path.name}: {w}x{h} {tex['fmt_name']} ({rtex_path.stat().st_size // 1024} KB)",
            flush=True,
        )

    print(f"\n[DONE] {built} personagem(ns) compilado(s) para {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
