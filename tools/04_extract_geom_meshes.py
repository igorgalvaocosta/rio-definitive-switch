#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 04: Extrator de Malhas 3D EXMesh (0x08000009) de GEOM v282 (Xbox 360).

Objetivo:
  Ler blocos EXMesh (0x08000009) de arquivos .edb (Xbox 360), decodificar vértices estáticos
  (28 bytes) e com skinning esqueletal (48 bytes: posição f32, normal/tangente/binormal DEC3N,
  UV0 f16, cor f16, 4 índices de ossos u8 e 4 pesos f16), exportar .obj/.mtl prontos para o
  Blender e gerar uma pré-visualização ortográfica PNG (frente + lateral) para validação imediata.

Uso (Windows PowerShell):
  python tools/04_extract_geom_meshes.py --input "work/extracted/x360/samples/041_40100284.edb" --output "work/converted/x360/meshes_40100284" --texture "../textures_40100284/041_40100284_blk000_1024x1024_DXT1_mips=11.png" --preview
"""

from __future__ import annotations

import argparse
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from parsers.edl import decompress_edl
from parsers.textures import write_png_rgba


def decode_dec3n_x360(packed: int) -> tuple[float, float, float]:
    """Decodifica vetor normal Xbox 360 D3DDECLTYPE_HENDEC3N / DEC3N (11-11-10 ou 10-10-10 signed)."""
    # No Xbox 360 (DEC3N: bits 0..9 X, 10..19 Y, 20..29 Z, signed 10-bit cada)
    def s10(v: int) -> float:
        if v & 0x200:
            v -= 0x400
        return v / 511.0

    nx = s10(packed & 0x3FF)
    ny = s10((packed >> 10) & 0x3FF)
    nz = s10((packed >> 20) & 0x3FF)
    length = math.sqrt(nx * nx + ny * ny + nz * nz)
    if length > 1e-6:
        return (nx / length, ny / length, nz / length)
    return (0.0, 1.0, 0.0)


def parse_geom_blocks(data: bytes) -> list[tuple[int, int, int, int]]:
    if data[:4] != b"GEOM":
        raise ValueError(f"Arquivo não é GEOM: {data[:4]!r}")
    hdr_sz = struct.unpack_from(">I", data, 0x18)[0]
    v3c = struct.unpack_from(">I", data, 0x3C)[0]
    blk_off = 0x3C + v3c
    blk_cnt = (hdr_sz - blk_off) // 16
    return [struct.unpack_from(">IIII", data, blk_off + i * 16) for i in range(blk_cnt)]


def parse_exmesh_x360(blk: bytes) -> dict | None:
    """Extrai vértices, normais, UVs e triângulos de um bloco 0x08000009 (Xbox 360)."""
    if len(blk) < 0x180 or struct.unpack_from(">I", blk, 0)[0] != 0x08000009:
        return None

    data_sz = struct.unpack_from(">I", blk, 0x24)[0]
    submesh_cnt = struct.unpack_from(">I", blk, 0x54)[0]
    vertex_count = struct.unpack_from(">I", blk, 0x5C)[0]
    index_count = struct.unpack_from(">I", blk, 0x60)[0]
    bmin = struct.unpack_from(">3f", blk, 0x80)
    bmax = struct.unpack_from(">3f", blk, 0x90)

    if vertex_count == 0 or index_count < 3 or submesh_cnt != 1:
        # Suporte inicial focado em malhas de 1 submesh; multi-submesh será expandido na Fase 2B
        return None

    reloc_start = 0x28 + data_sz - 4
    idx_off = reloc_start - index_count * 2
    if idx_off <= 0x160 or reloc_start > len(blk):
        return None

    # Detecta se há tabela de ossos (skinned mesh) ou malha estática procurando o stride exato
    # Candidatos de início de vertex buffer:
    #   - Estática: 0x164 (sem tabela de ossos)
    #   - Skinned: 0x198 + bone_count * 8 (onde bone_count está em 0xE0)
    bone_count = blk[0xE0]
    candidates: list[tuple[int, int, int, str]] = []  # (vb_off, stride, uv_off, kind)

    # Verifica estática (28 B ou 36 B)
    for vb_start, kind in [
        (0x164, "static"),
        (0x198 + bone_count * 8, "skinned"),
    ]:
        vb_bytes = idx_off - vb_start
        if vb_bytes > 0 and vb_bytes % vertex_count == 0:
            stride = vb_bytes // vertex_count
            if stride in (28, 32, 36, 40, 44, 48, 52, 56):
                uv_off = 0x18 if stride in (28, 48) else 0x18
                candidates.append((vb_start, stride, uv_off, kind))

    if not candidates:
        return None

    # Valida candidato conferindo se os primeiros vértices caem dentro da Bounding Box!
    chosen = None
    eps = 0.05 + max(abs(bmax[i] - bmin[i]) for i in range(3)) * 0.05
    for vb_start, stride, uv_off, kind in candidates:
        ok = True
        for vi in range(min(16, vertex_count)):
            x, y, z = struct.unpack_from(">3f", blk, vb_start + vi * stride)
            if not (
                bmin[0] - eps <= x <= bmax[0] + eps
                and bmin[1] - eps <= y <= bmax[1] + eps
                and bmin[2] - eps <= z <= bmax[2] + eps
            ):
                ok = False
                break
        if ok:
            chosen = (vb_start, stride, uv_off, kind)
            break

    if chosen is None:
        return None

    vb_start, stride, uv_off, kind = chosen
    positions: list[tuple[float, float, float]] = []
    normals: list[tuple[float, float, float]] = []
    uvs: list[tuple[float, float]] = []
    skin_weights: list[tuple[tuple[int, int, int, int], tuple[float, float, float, float]]] = []

    for vi in range(vertex_count):
        base = vb_start + vi * stride
        x, y, z = struct.unpack_from(">3f", blk, base)
        n_packed = struct.unpack_from(">I", blk, base + 0x0C)[0]
        u, v = struct.unpack_from(">2e", blk, base + uv_off)
        positions.append((x, y, z))
        normals.append(decode_dec3n_x360(n_packed))
        uvs.append((float(u), float(v)))
        if kind == "skinned" and stride == 48:
            b_idx = struct.unpack_from("4B", blk, base + 0x24)
            b_w = tuple(float(w) for w in struct.unpack_from(">4e", blk, base + 0x28))
            skin_weights.append((b_idx, b_w))

    indices = struct.unpack_from(f">{index_count}H", blk, idx_off)
    triangles = [
        (indices[t], indices[t + 1], indices[t + 2])
        for t in range(0, len(indices) - 2, 3)
        if indices[t] < vertex_count and indices[t + 1] < vertex_count and indices[t + 2] < vertex_count
    ]

    return {
        "kind": kind,
        "stride": stride,
        "bone_count": bone_count if kind == "skinned" else 0,
        "vertex_count": vertex_count,
        "triangle_count": len(triangles),
        "bbox_min": bmin,
        "bbox_max": bmax,
        "positions": positions,
        "normals": normals,
        "uvs": uvs,
        "triangles": triangles,
        "skin_weights_count": len(skin_weights),
    }


def export_obj(mesh: dict, obj_path: Path, mtl_name: str | None = None) -> None:
    lines: list[str] = [
        "# Exportado por Rio Definitive Edition — tools/04_extract_geom_meshes.py",
        f"# Tipo: {mesh['kind']} | Stride: {mesh['stride']} B | Ossos: {mesh['bone_count']}",
        f"# Vertices: {mesh['vertex_count']} | Triangulos: {mesh['triangle_count']}",
    ]
    if mtl_name:
        lines.append(f"mtllib {mtl_name}")
        lines.append("usemtl mat0")

    for x, y, z in mesh["positions"]:
        lines.append(f"v {x:.6f} {y:.6f} {z:.6f}")
    for u, v in mesh["uvs"]:
        # OBJ usa origem UV no canto inferior esquerdo (1.0 - v)
        lines.append(f"vt {u:.6f} {1.0 - v:.6f}")
    for nx, ny, nz in mesh["normals"]:
        lines.append(f"vn {nx:.5f} {ny:.5f} {nz:.5f}")
    for a, b, c in mesh["triangles"]:
        ia, ib, ic = a + 1, b + 1, c + 1
        lines.append(f"f {ia}/{ia}/{ia} {ib}/{ib}/{ib} {ic}/{ic}/{ic}")

    obj_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def render_mesh_preview_png(mesh: dict, out_png: Path, width: int = 800, height: int = 440) -> None:
    """
    Rasterizador software leve em Python puro (Z-buffer + sombreamento Lambertiano)
    mostrando Vista Frontal (esquerda) e Vista Lateral (direita) para validação visual.
    """
    rgba = bytearray(width * height * 4)
    # Fundo cinza-azulado escuro
    for i in range(0, len(rgba), 4):
        rgba[i] = 24
        rgba[i + 1] = 30
        rgba[i + 2] = 42
        rgba[i + 3] = 255

    zbuf = [-1e9] * (width * height)
    bmin = mesh["bbox_min"]
    bmax = mesh["bbox_max"]
    cx = (bmin[0] + bmax[0]) * 0.5
    cy = (bmin[1] + bmax[1]) * 0.5
    cz = (bmin[2] + bmax[2]) * 0.5
    span = max(bmax[0] - bmin[0], bmax[1] - bmin[1], bmax[2] - bmin[2], 1e-4)
    scale = (min(width // 2, height) * 0.85) / span

    pos = mesh["positions"]
    tris = mesh["triangles"]

    def draw_view(x_center: float, angle_deg: float) -> None:
        rad = math.radians(angle_deg)
        ca, sa = math.cos(rad), math.sin(rad)

        proj: list[tuple[float, float, float]] = []
        for x, y, z in pos:
            dx, dy, dz = x - cx, y - cy, z - cz
            rx = dx * ca + dz * sa
            rz = -dx * sa + dz * ca
            sx = x_center + rx * scale
            sy = (height * 0.5) - dy * scale
            proj.append((sx, sy, rz))

        for a, b, c in tris:
            x0, y0, z0 = proj[a]
            x1, y1, z1 = proj[b]
            x2, y2, z2 = proj[c]

            # Normal de face no espaço projetado para sombreamento simples
            ux, uy, uz = x1 - x0, y1 - y0, z1 - z0
            vx, vy, vz = x2 - x0, y2 - y0, z2 - z0
            nx = uy * vz - uz * vy
            ny = uz * vx - ux * vz
            nz = ux * vy - uy * vx
            nl = math.sqrt(nx * nx + ny * ny + nz * nz)
            if nl < 1e-6:
                continue
            # Luz vinda de frente-cima-direita
            ndotl = abs((nx * 0.3 - ny * 0.4 + nz * 0.85) / nl)
            shade = int(55 + 190 * min(1.0, ndotl))
            r_col = min(255, int(shade * 0.85))
            g_col = min(255, int(shade * 0.92))
            b_col = min(255, shade)

            min_x = max(0, int(math.floor(min(x0, x1, x2))))
            max_x = min(width - 1, int(math.ceil(max(x0, x1, x2))))
            min_y = max(0, int(math.floor(min(y0, y1, y2))))
            max_y = min(height - 1, int(math.ceil(max(y0, y1, y2))))

            area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0)
            if abs(area) < 1e-5:
                continue
            inv_area = 1.0 / area

            for py in range(min_y, max_y + 1):
                for px in range(min_x, max_x + 1):
                    w0 = ((x1 - px) * (y2 - py) - (y1 - py) * (x2 - px)) * inv_area
                    w1 = ((x2 - px) * (y0 - py) - (y2 - py) * (x0 - px)) * inv_area
                    w2 = 1.0 - w0 - w1
                    if w0 >= 0.0 and w1 >= 0.0 and w2 >= 0.0:
                        pz = w0 * z0 + w1 * z1 + w2 * z2
                        idx = py * width + px
                        if pz > zbuf[idx]:
                            zbuf[idx] = pz
                            p4 = idx * 4
                            rgba[p4] = r_col
                            rgba[p4 + 1] = g_col
                            rgba[p4 + 2] = b_col

    draw_view(width * 0.25, 0.0)    # Frente
    draw_view(width * 0.75, 70.0)   # 3/4 lateral
    write_png_rgba(str(out_png), width, height, rgba)


def main() -> int:
    parser = argparse.ArgumentParser(description="Extrator de malhas 3D EXMesh de GEOM v282 (Xbox 360).")
    parser.add_argument("--input", required=True, type=Path, help="Arquivo .edb (Xbox 360).")
    parser.add_argument("--output", required=True, type=Path, help="Pasta de saída para .obj/.mtl.")
    parser.add_argument("--texture", type=str, default=None, help="Caminho relativo da textura PNG para o .mtl.")
    parser.add_argument("--preview", action="store_true", help="Gera PNG de pré-visualização 3D da malha.")
    args = parser.parse_args()

    edb_data = args.input.read_bytes()
    blocks = parse_geom_blocks(edb_data)
    args.output.mkdir(parents=True, exist_ok=True)

    exported = 0
    for idx, (boff, bsz, buncomp, _) in enumerate(blocks):
        raw = edb_data[boff : boff + bsz]
        blk = decompress_edl(raw) if (buncomp > 0 and raw[:3] == b"EDL") else raw
        if len(blk) < 0x180 or struct.unpack_from(">I", blk, 0)[0] != 0x08000009:
            continue

        mesh = parse_exmesh_x360(blk)
        if mesh is None:
            print(f"  [SKIP] Blk[{idx:03d}] EXMesh (formato/multi-submesh ainda não suportado)")
            continue

        stem = f"{args.input.stem}_blk{idx:03d}"
        mtl_name = None
        if args.texture:
            mtl_name = f"{stem}.mtl"
            (args.output / mtl_name).write_text(
                f"newmtl mat0\nKd 1.0 1.0 1.0\nmap_Kd {args.texture}\n", encoding="utf-8"
            )

        obj_path = args.output / f"{stem}.obj"
        export_obj(mesh, obj_path, mtl_name=mtl_name)
        exported += 1
        print(
            f"[OK] Malha 3D exportada: {obj_path.name} "
            f"({mesh['kind']}, stride={mesh['stride']}B, {mesh['vertex_count']} verts, "
            f"{mesh['triangle_count']} tris, ossos={mesh['bone_count']})"
        )

        if args.preview:
            png_path = args.output / f"{stem}_preview.png"
            render_mesh_preview_png(mesh, png_path)
            print(f"[OK] Preview 3D salvo: {png_path.name}")

    print(f"[DONE] Total de malhas 3D exportadas: {exported}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
