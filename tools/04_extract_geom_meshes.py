#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 04: Extrator de Malhas 3D EXMesh (0x08000009) de GEOM v282 (Xbox 360).

Recursos (Fase 2B):
  - Suporta malhas estáticas (28 B) e com skinning esqueletal (48 B), tanto single-submesh
    quanto multi-submesh (múltiplos grupos de paleta de ossos + BaseVertexIndex + materiais).
  - Lê de um arquivo .edb (--input) OU diretamente da ISO Xbox 360 (--iso + --hashcode).
  - Exporta .obj + .mtl (com grupos por submesh) prontos para Blender / engine C++.
  - Suporta --merge-scene para combinar todas as malhas de uma arena 3D em um único .obj.
  - Suporta --preview para gerar PNG ortográfico (Vista Frontal + 3/4 Lateral) com Z-buffer,
    sombreamento Lambertiano e amostragem UV real de textura HD quando disponível (--diffuse-blk).

Uso (Windows PowerShell):
  python tools/04_extract_geom_meshes.py --iso "work/x360_image/Rio (USA, Europe).iso" --hashcode 0x4010019C --output "work/converted/x360/blu" --diffuse-blk 4 --preview
"""

from __future__ import annotations

import argparse
import math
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
from parsers.textures import decode_extexture_x360, write_png_rgba


def export_obj(mesh: dict, obj_path: Path, mtl_name: str | None = None) -> None:
    lines: list[str] = [
        "# Exportado por Rio Definitive Edition — tools/04_extract_geom_meshes.py",
        f"# Tipo: {mesh['kind']} | Stride: {mesh['stride']} B | Ossos: {mesh['bone_count']} | Submeshes: {len(mesh['submeshes'])}",
        f"# Vertices: {mesh['vertex_count']} | Triangulos: {mesh['triangle_count']}",
    ]
    if mtl_name:
        lines.append(f"mtllib {mtl_name}")

    for x, y, z in mesh["positions"]:
        lines.append(f"v {x:.6f} {y:.6f} {z:.6f}")
    for u, v in mesh["uvs"]:
        lines.append(f"vt {u:.6f} {1.0 - v:.6f}")
    for nx, ny, nz in mesh["normals"]:
        lines.append(f"vn {nx:.5f} {ny:.5f} {nz:.5f}")

    for si, sub in enumerate(mesh["submeshes"]):
        mname = f"mat_{sub['material_hc']:08X}"
        lines.append(f"g submesh_{si:02d}_{mname}")
        if mtl_name:
            lines.append(f"usemtl {mname}")
        for a, b, c in sub["triangles"]:
            ia, ib, ic = a + 1, b + 1, c + 1
            lines.append(f"f {ia}/{ia}/{ia} {ib}/{ib}/{ib} {ic}/{ic}/{ic}")

    obj_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def export_merged_scene_obj(meshes: list[tuple[int, dict]], obj_path: Path) -> None:
    """Combina todas as malhas de uma arena/cenário em um único .obj para inspeção global."""
    lines: list[str] = [
        "# Cena combinada — Rio Definitive Edition (tools/04_extract_geom_meshes.py)",
        f"# Total de blocos EXMesh combinados: {len(meshes)}",
    ]
    v_offset = 0
    for blk_idx, mesh in meshes:
        lines.append(f"o mesh_blk{blk_idx:03d}")
        for x, y, z in mesh["positions"]:
            lines.append(f"v {x:.5f} {y:.5f} {z:.5f}")
        for u, v in mesh["uvs"]:
            lines.append(f"vt {u:.5f} {1.0 - v:.5f}")
        for nx, ny, nz in mesh["normals"]:
            lines.append(f"vn {nx:.4f} {ny:.4f} {nz:.4f}")
        for si, sub in enumerate(mesh["submeshes"]):
            lines.append(f"g blk{blk_idx:03d}_sub{si:02d}_mat{sub['material_hc']:08X}")
            for a, b, c in sub["triangles"]:
                ia = a + 1 + v_offset
                ib = b + 1 + v_offset
                ic = c + 1 + v_offset
                lines.append(f"f {ia}/{ia}/{ia} {ib}/{ib}/{ib} {ic}/{ic}/{ic}")
        v_offset += mesh["vertex_count"]

    obj_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def render_mesh_preview_png(
    mesh: dict,
    out_png: Path,
    texture: dict | None = None,
    width: int = 900,
    height: int = 480,
    angles: tuple[float, float] = (0.0, 55.0),
    pitch_deg: float = 0.0,
) -> None:
    """
    Rasterizador software em Python puro (Z-buffer + sombreamento Lambertiano + UV texture mapping)
    mostrando duas vistas ortográficas (ex.: Frontal + 3/4 Lateral).
    """
    rgba = bytearray(width * height * 4)
    for i in range(0, len(rgba), 4):
        rgba[i] = 22
        rgba[i + 1] = 28
        rgba[i + 2] = 40
        rgba[i + 3] = 255

    zbuf = [-1e9] * (width * height)
    bmin = mesh["bbox_min"]
    bmax = mesh["bbox_max"]
    cx = (bmin[0] + bmax[0]) * 0.5
    cy = (bmin[1] + bmax[1]) * 0.5
    cz = (bmin[2] + bmax[2]) * 0.5
    span = max(bmax[0] - bmin[0], bmax[1] - bmin[1], bmax[2] - bmin[2], 1e-4)
    scale = (min(width // 2, height) * 0.84) / span

    pos = mesh["positions"]
    uvs = mesh["uvs"]
    tris = mesh["triangles"]

    tex_rgba = texture["rgba"] if texture is not None else None
    tw = texture["width"] if texture is not None else 0
    th = texture["height"] if texture is not None else 0

    cp = math.cos(math.radians(pitch_deg))
    sp = math.sin(math.radians(pitch_deg))

    def draw_view(x_center: float, yaw_deg: float) -> None:
        rad = math.radians(yaw_deg)
        ca, sa = math.cos(rad), math.sin(rad)

        proj: list[tuple[float, float, float]] = []
        for x, y, z in pos:
            dx, dy, dz = x - cx, y - cy, z - cz
            rx = dx * ca + dz * sa
            rz0 = -dx * sa + dz * ca
            ry = dy * cp - rz0 * sp
            rz = dy * sp + rz0 * cp
            sx = x_center + rx * scale
            sy = (height * 0.5) - ry * scale
            proj.append((sx, sy, rz))

        for a, b, c in tris:
            x0, y0, z0 = proj[a]
            x1, y1, z1 = proj[b]
            x2, y2, z2 = proj[c]

            ux, uy, uz = x1 - x0, y1 - y0, z1 - z0
            vx, vy, vz = x2 - x0, y2 - y0, z2 - z0
            nx = uy * vz - uz * vy
            ny = uz * vx - ux * vz
            nz = ux * vy - uy * vx
            nl = math.sqrt(nx * nx + ny * ny + nz * nz)
            if nl < 1e-6:
                continue
            ndotl = abs((nx * 0.25 - ny * 0.35 + nz * 0.90) / nl)
            light = 0.38 + 0.62 * min(1.0, ndotl)

            min_x = max(0, int(math.floor(min(x0, x1, x2))))
            max_x = min(width - 1, int(math.ceil(max(x0, x1, x2))))
            min_y = max(0, int(math.floor(min(y0, y1, y2))))
            max_y = min(height - 1, int(math.ceil(max(y0, y1, y2))))

            area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0)
            if abs(area) < 1e-5:
                continue
            inv_area = 1.0 / area

            u0, v0 = uvs[a]
            u1, v1 = uvs[b]
            u2, v2 = uvs[c]

            base_r = int(215 * light)
            base_g = int(230 * light)
            base_b = int(248 * light)

            for py in range(min_y, max_y + 1):
                row_off = py * width
                for px in range(min_x, max_x + 1):
                    w0 = ((x1 - px) * (y2 - py) - (y1 - py) * (x2 - px)) * inv_area
                    w1 = ((x2 - px) * (y0 - py) - (y2 - py) * (x0 - px)) * inv_area
                    w2 = 1.0 - w0 - w1
                    if w0 >= 0.0 and w1 >= 0.0 and w2 >= 0.0:
                        pz = w0 * z0 + w1 * z1 + w2 * z2
                        idx = row_off + px
                        if pz > zbuf[idx]:
                            if tex_rgba is not None:
                                tu = w0 * u0 + w1 * u1 + w2 * u2
                                tv = w0 * v0 + w1 * v1 + w2 * v2
                                tx = int((tu - math.floor(tu)) * (tw - 1))
                                ty = int((tv - math.floor(tv)) * (th - 1))
                                tp = (ty * tw + tx) * 4
                                ta = tex_rgba[tp + 3]
                                if ta < 32:
                                    continue
                                r_col = min(255, int(tex_rgba[tp] * light))
                                g_col = min(255, int(tex_rgba[tp + 1] * light))
                                b_col = min(255, int(tex_rgba[tp + 2] * light))
                            else:
                                r_col, g_col, b_col = base_r, base_g, base_b
                            zbuf[idx] = pz
                            p4 = idx * 4
                            rgba[p4] = r_col
                            rgba[p4 + 1] = g_col
                            rgba[p4 + 2] = b_col

    draw_view(width * 0.25, angles[0])
    draw_view(width * 0.75, angles[1])
    write_png_rgba(str(out_png), width, height, rgba)


def main() -> int:
    parser = argparse.ArgumentParser(description="Extrator de malhas 3D EXMesh de GEOM v282 (Xbox 360).")
    src = parser.add_mutually_exclusive_group(required=True)
    src.add_argument("--input", type=Path, help="Arquivo .edb (Xbox 360).")
    src.add_argument("--iso", type=Path, help="ISO Xbox 360 (use junto com --hashcode).")
    parser.add_argument("--hashcode", type=str, default=None, help="Hashcode hex do EDB (ex.: 0x4010019C).")
    parser.add_argument("--output", required=True, type=Path, help="Pasta de saída para .obj/.mtl.")
    parser.add_argument("--texture", type=str, default=None, help="Caminho relativo da textura PNG para o .mtl.")
    parser.add_argument("--diffuse-blk", type=int, default=-1, help="Índice do bloco EXTexture para preview 3D texturizado.")
    parser.add_argument("--only-blks", type=str, default=None, help="Lista de blocos EXMesh separados por vírgula (ex.: 12,13).")
    parser.add_argument("--merge-scene", action="store_true", help="Gera também um .obj combinado com todas as malhas da cena.")
    parser.add_argument("--preview", action="store_true", help="Gera PNG de pré-visualização 3D da malha.")
    args = parser.parse_args()

    only_blk_set: set[int] | None = None
    if args.only_blks:
        only_blk_set = {int(x.strip()) for x in args.only_blks.split(",") if x.strip()}

    if args.iso is not None:
        if not args.hashcode:
            parser.error("--hashcode é obrigatório ao usar --iso.")
        hc = int(args.hashcode, 16)
        edb_data, entry_idx = load_x360_edb_from_iso(args.iso, hc)
        stem_base = f"{entry_idx:03d}_{hc:08X}"
    else:
        edb_data = args.input.read_bytes()
        stem_base = args.input.stem

    blocks = parse_geom_block_table(edb_data)
    args.output.mkdir(parents=True, exist_ok=True)

    # Decodifica textura difusa para preview texturizado (se solicitada)
    preview_tex: dict | None = None
    diffuse_png_name: str | None = args.texture
    if args.diffuse_blk >= 0 and args.diffuse_blk < len(blocks):
        tblk = decompress_geom_block(edb_data, blocks[args.diffuse_blk])
        preview_tex = decode_extexture_x360(tblk)
        if preview_tex is not None:
            diffuse_png_name = f"{stem_base}_tex_blk{args.diffuse_blk:03d}_{preview_tex['fmt_name']}.png"
            write_png_rgba(
                str(args.output / diffuse_png_name),
                preview_tex["width"],
                preview_tex["height"],
                preview_tex["rgba"],
            )
            print(f"[OK] Textura difusa exportada: {diffuse_png_name}")

    exported = 0
    skipped = 0
    scene_meshes: list[tuple[int, dict]] = []

    for idx, entry in enumerate(blocks):
        if only_blk_set is not None and idx not in only_blk_set:
            continue
        blk = decompress_geom_block(edb_data, entry)
        if len(blk) < 0x100 or struct.unpack_from(">I", blk, 0)[0] != 0x08000009:
            continue

        mesh = parse_exmesh_x360(blk)
        if mesh is None:
            skipped += 1
            print(f"  [SKIP] Blk[{idx:03d}] EXMesh (layout não reconhecido)")
            continue

        scene_meshes.append((idx, mesh))
        stem = f"{stem_base}_blk{idx:03d}"
        mtl_name = None
        if diffuse_png_name:
            mtl_name = f"{stem}.mtl"
            seen_mats = sorted({s["material_hc"] for s in mesh["submeshes"]})
            mtl_lines = []
            for mhc in seen_mats:
                mtl_lines.append(f"newmtl mat_{mhc:08X}")
                mtl_lines.append("Kd 1.0 1.0 1.0")
                mtl_lines.append(f"map_Kd {diffuse_png_name}")
                mtl_lines.append("")
            (args.output / mtl_name).write_text("\n".join(mtl_lines), encoding="utf-8")

        obj_path = args.output / f"{stem}.obj"
        export_obj(mesh, obj_path, mtl_name=mtl_name)
        exported += 1
        print(
            f"[OK] Malha 3D exportada: {obj_path.name} "
            f"({mesh['kind']}, stride={mesh['stride']}B, grp={mesh['num_groups']}, "
            f"sub={len(mesh['submeshes'])}, {mesh['vertex_count']} verts, "
            f"{mesh['triangle_count']} tris, ossos={mesh['bone_count']})"
        )

        if args.preview and not args.merge_scene:
            png_path = args.output / f"{stem}_preview.png"
            render_mesh_preview_png(mesh, png_path, texture=preview_tex)
            print(f"[OK] Preview 3D salvo: {png_path.name}")

    if args.merge_scene and scene_meshes:
        merged_obj = args.output / f"{stem_base}_scene_merged.obj"
        export_merged_scene_obj(scene_meshes, merged_obj)
        tot_v = sum(m["vertex_count"] for _, m in scene_meshes)
        tot_t = sum(m["triangle_count"] for _, m in scene_meshes)
        print(f"[OK] Cena 3D combinada: {merged_obj.name} ({len(scene_meshes)} malhas, {tot_v:,} verts, {tot_t:,} tris)")

        if args.preview:
            # Combina para um preview ortográfico isométrico (vista aérea + 3/4) da arena!
            all_pos = []
            all_uvs = []
            all_tris = []
            gmin = [1e9, 1e9, 1e9]
            gmax = [-1e9, -1e9, -1e9]
            voff = 0
            for _, m in scene_meshes:
                # Ignora skybox / billboards gigantes (> 400m) para manter escala legível da arena
                sz = [m["bbox_max"][k] - m["bbox_min"][k] for k in range(3)]
                if max(sz) > 400.0:
                    continue
                for x, y, z in m["positions"]:
                    all_pos.append((x, y, z))
                    gmin[0] = min(gmin[0], x); gmax[0] = max(gmax[0], x)
                    gmin[1] = min(gmin[1], y); gmax[1] = max(gmax[1], y)
                    gmin[2] = min(gmin[2], z); gmax[2] = max(gmax[2], z)
                all_uvs.extend(m["uvs"])
                for a, b, c in m["triangles"]:
                    all_tris.append((a + voff, b + voff, c + voff))
                voff += m["vertex_count"]
            if all_pos:
                merged_mesh = {
                    "bbox_min": tuple(gmin),
                    "bbox_max": tuple(gmax),
                    "positions": all_pos,
                    "uvs": all_uvs,
                    "triangles": all_tris,
                }
                png_path = args.output / f"{stem_base}_scene_preview.png"
                if preview_tex is not None:
                    render_mesh_preview_png(
                        merged_mesh, png_path, texture=preview_tex, width=900, height=480, angles=(0.0, 55.0), pitch_deg=0.0
                    )
                else:
                    render_mesh_preview_png(
                        merged_mesh, png_path, texture=None, width=960, height=520, angles=(35.0, 125.0), pitch_deg=30.0
                    )
                print(f"[OK] Preview 3D da cena salvo: {png_path.name}")

    print(f"[DONE] Total exportadas: {exported} | Ignoradas: {skipped}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
