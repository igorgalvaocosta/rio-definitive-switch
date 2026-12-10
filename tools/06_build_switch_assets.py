#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 06 (v3): Construtor Completo de Assets Autênticos (PC & Nintendo Switch).

Extrai e converte 100% de recursos reais da ISO de Xbox 360 (`Rio (USA, Europe).iso`),
sem placeholders sintéticos:
  1. 8 Personagens Jogáveis (`RMDL v2` com GPU skinning real + `RTEX v1` 1024x1024 HD).
  2. 6 Modelos 3D Reais de Frutas Tropicais (`prop_*.rmdl` + `prop_*_diffuse.rtex`):
       Maçã, Banana, Laranja, Melancia Inteira, Fatia de Melancia e Tomate.
  3. Fonte Cartoon Oficial do Rio (`rio_font.rtex` 256x512 + `rio_font.rfnt` 44 glifos com contorno).
  4. Pacote Completo de UI/HUD Oficial do Xbox 360 (`ui/*.rtex`):
       Logo Rio HD, fundos tropicais/confete, botões verde/azul desenhados à mão,
       6 retratos ovais, 4 placas curvas de pontuação por jogador, placa festiva do timer,
       penas coloridas, miniaturas das fases e artes HD de corpo inteiro dos personagens.
  5. Arenas 3D Reais Multi-Texturizadas em Full HD (`RSCE v1`, até 1024x1024,
       com ponteiros `ptr_flags >> 8` exatos, piso de concreto 1024x1024 recuperado
       e filtros contra overlays aditivos `0x40F00051`).
  6. Beatmaps rítmicos reais (`rhythm_0..4.tsv`) e trilhas sonoras reais (`MUSX v10` -> WAV).
"""

from __future__ import annotations

import argparse
import json
import math
import struct
import subprocess
import sys
import wave
from importlib.machinery import SourceFileLoader
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from parsers.geom import (
    decompress_geom_block,
    load_x360_edb_from_iso,
    parse_exmaterial,
    parse_exmesh_x360,
    parse_geom_asset_maps,
    parse_geom_block_table,
)
from parsers.textures import decode_extexture_x360

MAX_BONES = 96

# (id, nome, hashcode_edb, [body_blk, head_morph_blk], diffuse_tex_blk)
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

# 6 Modelos 3D reais de frutas tropicais (id, nome, hashcode_edb, mesh_blk, tex_blk)
FRUIT_PROP_SPECS = [
    ("prop_apple", "Maca", 0x401001EF, 3, 0),
    ("prop_banana", "Banana", 0x401001AB, 5, 1),
    ("prop_orange", "Laranja", 0x401001AB, 6, 1),
    ("prop_melon", "Melancia", 0x401001AB, 7, 0),
    ("prop_slice", "Fatia de Melancia", 0x4010024D, 35, 13),
    ("prop_tomato", "Tomate", 0x4010024D, 28, 10),
]

# Texturas oficiais de UI, Logo, Menus, Retratos e HUD (out_rel_path, edb_hc, blk_idx)
UI_TEXTURE_SPECS = [
    ("ui/logo_rio.rtex", 0x40100078, 83),         # Logo oficial Rio transparente (512x256 ARGB)
    ("ui/bg_yellow.rtex", 0x4010006D, 0),         # Fundo amarelo floral tropical oficial (512x512 DXT1)
    ("ui/bg_confetti.rtex", 0x40100078, 47),      # Fundo azul radial com confetes (1024x512 ARGB)
    ("ui/banner_beach.rtex", 0x40100078, 28),     # Banner Copacabana com logo Rio (1024x512 ARGB)
    ("ui/buttons.rtex", 0x4010006D, 1),           # Botao verde (topo) e azul (base) oficiais (256x128 ARGB)
    ("ui/scroll_panel.rtex", 0x4010006D, 2),      # Pergaminho azul tropical oficial (512x512 ARGB)
    ("ui/monkey_panel.rtex", 0x4010006D, 9),      # Painel azul translucido com sagui (512x512 DXT5)
    ("ui/feathers.rtex", 0x4010006D, 10),         # 4 penas coloridas (vermelho/azul/amarelo/verde)
    ("ui/hud_portraits.rtex", 0x4010006C, 8),     # 6 retratos ovais (Blu, Jade, Nico, Rafael, Eva, Pedro)
    ("ui/hud_bars.rtex", 0x4010006C, 27),         # 4 barras de pontuacao coloridas com relevo
    ("ui/hud_badge_blue.rtex", 0x4010006C, 49),   # Placa curva HUD P1 Azul
    ("ui/hud_badge_green.rtex", 0x4010006C, 53),  # Placa curva HUD P2 Verde
    ("ui/hud_badge_red.rtex", 0x4010006C, 45),    # Placa curva HUD P3 Vermelho
    ("ui/hud_badge_yellow.rtex", 0x4010006C, 52), # Placa curva HUD P4 Amarelo
    ("ui/hud_timer.rtex", 0x4010006C, 46),        # Placa festiva azul com estrelas e serpentinas
    ("ui/hud_pill_blue.rtex", 0x4010006C, 22),    # Faixa azul estrelada
    ("ui/thumb_luiz.rtex", 0x4010006D, 63),       # Miniatura oficial Garagem do Luiz
    ("ui/thumb_beach.rtex", 0x4010006D, 66),      # Miniatura oficial Praia de Copacabana
    ("ui/thumb_samba.rtex", 0x4010006D, 69),      # Miniatura oficial Clube do Samba
    ("ui/art_blu.rtex", 0x40100078, 85),          # Arte HD transparente Blu voando
    ("ui/art_jade.rtex", 0x40100078, 93),         # Arte HD transparente Jade voando
    ("ui/art_rafael.rtex", 0x40100078, 75),       # Arte HD transparente Rafael
    ("ui/art_eva.rtex", 0x40100078, 89),          # Arte HD transparente Eva voando
    ("ui/art_nico.rtex", 0x40100078, 87),         # Arte HD transparente Nico voando
    ("ui/art_pedro.rtex", 0x40100078, 81),        # Arte HD transparente Pedro
    ("ui/art_nigel.rtex", 0x40100078, 56),        # Arte HD transparente Nigel
    ("ui/art_luiz.rtex", 0x40100078, 57),         # Arte HD transparente Luiz
]

# Arenas 3D reais selecionadas (id, nome, hashcode_edb, max_tex_dim)
ARENA_SPECS = [
    ("arena_luiz", "Garagem do Luiz", 0x4010027F, 1024),
    ("arena_rio", "Praca do Rio", 0x40100283, 512),
    ("arena_carnaval", "Avenida do Carnaval", 0x40100233, 512),
]

# Beatmaps TSV originais em DATA/FILELIST.000
RHYTHM_HCS = [
    ("rhythm_0.tsv", 0xFE000000),
    ("rhythm_1.tsv", 0xFE000001),
    ("rhythm_2.tsv", 0xFE000002),
    ("rhythm_3.tsv", 0xFE000003),
    ("rhythm_4.tsv", 0xFE000004),
]

# Trilhas musicais reais em DATA/File_COM.000 (MUSX v10 DAT8)
MUSIC_HCS = [
    ("bgm_menu.wav", 0x5040061A, 70.0),
    ("bgm_game.wav", 0x504008B6, 85.0),
    ("bgm_samba.wav", 0x504006A3, 85.0),
]


def downsample_rgba(rgba: bytes | bytearray, w: int, h: int, max_dim: int) -> tuple[int, int, bytearray]:
    """Redimensiona textura RGBA8 mantendo proporção até max_dim."""
    if w <= max_dim and h <= max_dim:
        return w, h, bytearray(rgba)
    scale = max(w, h) / max_dim
    nw = max(4, int(round(w / scale)))
    nh = max(4, int(round(h / scale)))
    out = bytearray(nw * nh * 4)
    for y in range(nh):
        sy = min(h - 1, (y * h) // nh)
        for x in range(nw):
            sx = min(w - 1, (x * w) // nw)
            si = (sy * w + sx) * 4
            di = (y * nw + x) * 4
            out[di : di + 4] = rgba[si : si + 4]
    return nw, nh, out


def write_rtex(path: Path, w: int, h: int, rgba: bytes | bytearray) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    header = struct.pack("<4sIHHI", b"RTEX", 1, w, h, 1)
    path.write_bytes(header + bytes(rgba))


def write_rmdl_v2(
    path: Path, body_mesh: dict, head_mesh: dict | None, recenter_prop: bool = False
) -> tuple[int, int]:
    """Exporta malha em RMDL v2 (personagem skinned ou prop 3D estático)."""
    verts: list[tuple] = []
    indices: list[int] = []

    bmin = [1e9, 1e9, 1e9]
    bmax = [-1e9, -1e9, -1e9]
    bone_sum = [[0.0, 0.0, 0.0, 0.0] for _ in range(MAX_BONES)]

    # Se for prop (fruta), centraliza X/Z e normaliza altura para [0 .. 1] ou escala natural centrada
    off_x = off_y = off_z = 0.0
    if recenter_prop:
        xs = [p[0] for p in body_mesh["positions"]]
        ys = [p[1] for p in body_mesh["positions"]]
        zs = [p[2] for p in body_mesh["positions"]]
        off_x = 0.5 * (min(xs) + max(xs))
        off_y = 0.5 * (min(ys) + max(ys))
        off_z = 0.5 * (min(zs) + max(zs))

    def add_mesh(m: dict, force_bone: int | None) -> None:
        v_base = len(verts)
        sw_list = m.get("skin_weights") or []
        has_sw = (not recenter_prop) and (len(sw_list) == m["vertex_count"])

        for vi in range(m["vertex_count"]):
            x, y, z = m["positions"][vi]
            if recenter_prop:
                x -= off_x
                y -= off_y
                z -= off_z
            nx, ny, nz = m["normals"][vi]
            u, v = m["uvs"][vi]
            bmin[0] = min(bmin[0], x); bmax[0] = max(bmax[0], x)
            bmin[1] = min(bmin[1], y); bmax[1] = max(bmax[1], y)
            bmin[2] = min(bmin[2], z); bmax[2] = max(bmax[2], z)

            if force_bone is not None:
                b0, b1, b2, b3 = force_bone, 0, 0, 0
                w0, w1, w2, w3 = 1.0, 0.0, 0.0, 0.0
            elif has_sw:
                bi_t, bw_t = sw_list[vi]
                b0, b1, b2, b3 = (min(MAX_BONES - 2, int(bi_t[k])) for k in range(4))
                ws = [max(0.0, float(bw_t[k])) if math.isfinite(bw_t[k]) else 0.0 for k in range(4)]
                s = sum(ws)
                if s > 1e-4:
                    w0, w1, w2, w3 = ws[0] / s, ws[1] / s, ws[2] / s, ws[3] / s
                else:
                    b0, b1, b2, b3 = 0, 0, 0, 0
                    w0, w1, w2, w3 = 1.0, 0.0, 0.0, 0.0
            else:
                b0, b1, b2, b3 = 0, 0, 0, 0
                w0, w1, w2, w3 = 1.0, 0.0, 0.0, 0.0

            for bk, wk in ((b0, w0), (b1, w1), (b2, w2), (b3, w3)):
                if wk > 0.01:
                    bone_sum[bk][0] += x * wk
                    bone_sum[bk][1] += y * wk
                    bone_sum[bk][2] += z * wk
                    bone_sum[bk][3] += wk

            verts.append((x, y, z, nx, ny, nz, u, v, b0, b1, b2, b3, w0, w1, w2, w3))

        for a, b, c in m["triangles"]:
            indices.append(a + v_base)
            indices.append(b + v_base)
            indices.append(c + v_base)

    add_mesh(body_mesh, force_bone=0 if recenter_prop else None)
    if head_mesh is not None:
        add_mesh(head_mesh, force_bone=MAX_BONES - 1)

    if len(verts) > 65535:
        raise ValueError(f"Malha excede limite u16 ({len(verts)})")

    cx = 0.5 * (bmin[0] + bmax[0])
    cy = 0.5 * (bmin[1] + bmax[1])
    cz = 0.5 * (bmin[2] + bmax[2])

    out = bytearray()
    out += struct.pack(
        "<4sIII6f",
        b"RMDL",
        2,
        len(verts),
        len(indices),
        bmin[0], bmin[1], bmin[2],
        bmax[0], bmax[1], bmax[2],
    )
    for bi in range(MAX_BONES):
        acc = bone_sum[bi]
        if acc[3] > 1e-4:
            out += struct.pack("<3f", acc[0] / acc[3], acc[1] / acc[3], acc[2] / acc[3])
        else:
            out += struct.pack("<3f", cx, cy, cz)

    for v in verts:
        out += struct.pack("<8f4B4f", *v)
    out += struct.pack(f"<{len(indices)}H", *indices)

    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(out)
    return len(verts), len(indices) // 3


def build_rio_font(iso_path: Path, out_dir: Path) -> None:
    """Exporta a fonte cartoon oficial de Rio (0x401001F6 blk00) como rio_font.rtex + rio_font.rfnt."""
    edb, _ = load_x360_edb_from_iso(iso_path, 0x401001F6)
    blocks = parse_geom_block_table(edb)
    tex = decode_extexture_x360(decompress_geom_block(edb, blocks[0]))
    assert tex is not None
    w, h, rgba = tex["width"], tex["height"], tex["rgba"]
    write_rtex(out_dir / "ui" / "rio_font.rtex", w, h, rgba)

    # Segmentação exata de linhas e glifos via canal alfa (> 25)
    def alpha_rows() -> list[tuple[int, int]]:
        spans = []
        in_s = False
        s0 = 0
        for y in range(h):
            row = y * w * 4
            has = any(rgba[row + x * 4 + 3] > 25 for x in range(w))
            if has and not in_s:
                s0 = y; in_s = True
            elif not has and in_s:
                spans.append((s0, y - 1)); in_s = False
        if in_s:
            spans.append((s0, h - 1))
        return spans

    def alpha_cols(y0: int, y1: int) -> list[tuple[int, int]]:
        spans = []
        in_s = False
        s0 = 0
        for x in range(w):
            has = any(rgba[(y * w + x) * 4 + 3] > 25 for y in range(y0, y1 + 1))
            if has and not in_s:
                s0 = x; in_s = True
            elif not has and in_s:
                spans.append((s0, x - 1)); in_s = False
        if in_s:
            spans.append((s0, w - 1))
        return spans

    row_chars = ["+-01234", "56789A", "BCDEF", "GHIJKL", "MNOPQ", "RSTUV", "WXYZ!", "#?:=."]
    rows = alpha_rows()
    glyphs: list[tuple[int, float, float, float, float, float]] = []
    for ri, (y0, y1) in enumerate(rows):
        if ri >= len(row_chars):
            break
        cols = alpha_cols(y0, y1)
        chars = row_chars[ri]
        assert len(cols) == len(chars), f"Font row {ri}: {len(cols)} != {len(chars)}"
        for ci, ch in enumerate(chars):
            x0, x1 = cols[ci]
            # Pequena margem de 1px para suavização bilinear sem sangrar glifo vizinho
            px0 = max(0, x0 - 1)
            px1 = min(w - 1, x1 + 1)
            py0 = max(0, y0 - 1)
            py1 = min(h - 1, y1 + 1)
            u0 = px0 / float(w)
            v0 = py0 / float(h)
            u1 = (px1 + 1) / float(w)
            v1 = (py1 + 1) / float(h)
            aspect = (px1 - px0 + 1) / float(max(1, py1 - py0 + 1))
            glyphs.append((ord(ch), u0, v0, u1, v1, aspect))

    rfnt = bytearray(struct.pack("<4sII", b"RFNT", 1, len(glyphs)))
    for code, u0, v0, u1, v1, aspect in glyphs:
        rfnt += struct.pack("<B3x5f", code, u0, v0, u1, v1, aspect)
    (out_dir / "ui" / "rio_font.rfnt").write_bytes(rfnt)
    print(f"  [OK] ui/rio_font.rtex ({w}x{h} {tex['fmt_name']}) + rio_font.rfnt ({len(glyphs)} glifos)", flush=True)


def build_ui_pack(iso_path: Path, out_dir: Path) -> None:
    """Extrai todas as texturas reais de UI/HUD/Menus/Artes agrupando leitura por EDB."""
    by_edb: dict[int, list[tuple[str, int]]] = {}
    for rel_path, hc, bidx in UI_TEXTURE_SPECS:
        by_edb.setdefault(hc, []).append((rel_path, bidx))

    for hc, items in by_edb.items():
        edb, _ = load_x360_edb_from_iso(iso_path, hc)
        blocks = parse_geom_block_table(edb)
        for rel_path, bidx in items:
            t = decode_extexture_x360(decompress_geom_block(edb, blocks[bidx]))
            assert t is not None, f"Falha ao decodificar 0x{hc:08X} blk{bidx}"
            write_rtex(out_dir / rel_path, t["width"], t["height"], t["rgba"])
            print(f"  [OK] {rel_path:28s} ({t['width']:4d}x{t['height']:<4d} {t['fmt_name']})", flush=True)


def build_fruit_props(iso_path: Path, out_dir: Path) -> None:
    """Extrai os 6 modelos 3D reais de frutas tropicais (sem esferas!)."""
    by_edb: dict[int, list[tuple[str, str, int, int]]] = {}
    for pid, label, hc, mbi, tbi in FRUIT_PROP_SPECS:
        by_edb.setdefault(hc, []).append((pid, label, mbi, tbi))

    for hc, items in by_edb.items():
        edb, _ = load_x360_edb_from_iso(iso_path, hc)
        blocks = parse_geom_block_table(edb)
        for pid, label, mbi, tbi in items:
            m = parse_exmesh_x360(decompress_geom_block(edb, blocks[mbi]))
            t = decode_extexture_x360(decompress_geom_block(edb, blocks[tbi]))
            assert m is not None and t is not None, f"Falha fruta {pid} (0x{hc:08X} m={mbi} t={tbi})"
            vc, tc = write_rmdl_v2(out_dir / f"{pid}.rmdl", m, None, recenter_prop=True)
            write_rtex(out_dir / f"{pid}_diffuse.rtex", t["width"], t["height"], t["rgba"])
            print(f"  [OK] {pid:14s} ({label:18s}): {vc:3d} verts, {tc:3d} tris | {t['width']}x{t['height']} {t['fmt_name']}", flush=True)


def build_arena_rsce(iso_path: Path, hc: int, out_path: Path, max_tex_dim: int = 1024) -> dict:
    """Extrai arena 3D completa com materiais e texturas reais do Xbox 360 para RSCE v1."""
    edb, _ = load_x360_edb_from_iso(iso_path, hc)
    blocks = parse_geom_block_table(edb)
    amap = parse_geom_asset_maps(edb, len(blocks), blocks=blocks)

    tex_hc_to_blk = amap["textures"]
    decoded_tex_cache: dict[int, tuple[int, int, bytearray] | None] = {}
    tex_blk_to_idx: dict[int, int] = {}
    packed_textures: list[tuple[int, int, bytearray]] = []

    def get_tex_index(tex_blk: int) -> int:
        if tex_blk < 0 or tex_blk >= len(blocks):
            return -1
        if tex_blk in tex_blk_to_idx:
            return tex_blk_to_idx[tex_blk]
        if tex_blk not in decoded_tex_cache:
            raw_b = decompress_geom_block(edb, blocks[tex_blk])
            t = decode_extexture_x360(raw_b)
            if t is None or t["fmt_name"] == "DXN_BC5":
                decoded_tex_cache[tex_blk] = None
            else:
                decoded_tex_cache[tex_blk] = downsample_rgba(t["rgba"], t["width"], t["height"], max_tex_dim)
        res = decoded_tex_cache[tex_blk]
        if res is None:
            tex_blk_to_idx[tex_blk] = -1
            return -1
        idx = len(packed_textures)
        packed_textures.append(res)
        tex_blk_to_idx[tex_blk] = idx
        return idx

    # Mapeia cada EXMaterial -> (tex_idx, shader_hc)
    # Com ponteiro ptr_flags >> 8 exato, slot 0 (s0) é SEMPRE a textura difusa real!
    mat_hc_info: dict[int, tuple[int, int]] = {}
    for mhc, mbidx in amap["materials"].items():
        mblk = decompress_geom_block(edb, blocks[mbidx])
        mat = parse_exmaterial(mblk)
        if not mat:
            continue
        sh_hc = mat["shader_hc"]
        chosen_tidx = -1
        for thc, _sflg in mat["textures"]:
            tblk = tex_hc_to_blk.get(thc, -1)
            if tblk < 0:
                continue
            tidx = get_tex_index(tblk)
            if tidx >= 0:
                chosen_tidx = tidx
                break
        mat_hc_info[mhc] = (chosen_tidx, sh_hc)

    batches: dict[int, tuple[list[tuple], list[int]]] = {}
    bmin = [1e9, 1e9, 1e9]
    bmax = [-1e9, -1e9, -1e9]
    mesh_blks = sorted(set(amap["meshes"].values()))
    used_meshes = 0
    total_tris = 0

    for mbi in mesh_blks:
        blk = decompress_geom_block(edb, blocks[mbi])
        m = parse_exmesh_x360(blk)
        if m is None:
            continue
        if m["stride"] not in (28, 32, 36, 40):
            continue
        # Pula malhas dinamicas/strip com bit 0 em flags38 (ex.: obstaculos destrutiveis blk181/183/185)
        if m.get("flags38", 0) & 0x01:
            continue
        xs = [p[0] for p in m["positions"]]
        ys = [p[1] for p in m["positions"]]
        zs = [p[2] for p in m["positions"]]
        span_x = max(xs) - min(xs)
        span_y = max(ys) - min(ys)
        span_z = max(zs) - min(zs)
        if max(span_x, span_y, span_z) > 300.0 or max(span_x, span_y, span_z) < 0.2:
            continue

        # Rejeita malhas com UVs corrompidos/multi-stream (ex.: obstáculos sobrepostos de outros minigames blk181/183/185)
        bad_uvs = sum(1 for u, v in m["uvs"] if abs(u) > 64.0 or abs(v) > 64.0)
        if bad_uvs > max(32, len(m["uvs"]) * 0.08):
            continue

        # Verifica coerência de arestas (permite pisos grandes de até 24m como blk182!)
        sample_tris = m["triangles"][: min(300, len(m["triangles"]))]
        bad_edges = 0
        for a, b, c in sample_tris:
            pa, pb, pc = m["positions"][a], m["positions"][b], m["positions"][c]
            d1 = max(abs(pa[0] - pb[0]), abs(pa[1] - pb[1]), abs(pa[2] - pb[2]))
            d2 = max(abs(pb[0] - pc[0]), abs(pb[1] - pc[1]), abs(pb[2] - pc[2]))
            if d1 > 24.0 or d2 > 24.0:
                bad_edges += 1
        if sample_tris and bad_edges > len(sample_tris) * 0.25:
            continue

        used_meshes += 1
        pos = m["positions"]
        nrm = m["normals"]
        uvs = m["uvs"]

        for sub in m["submeshes"]:
            if not sub["triangles"]:
                continue
            tidx, sh_hc = mat_hc_info.get(sub["material_hc"], (-1, 0))
            # Pula shaders de decalque aditivo/glow (0x40F00051) no passe opaco para evitar retângulos pretos sobre o chão!
            if sh_hc == 0x40F00051:
                continue
            if tidx not in batches:
                batches[tidx] = ([], [])
            b_verts, b_idxs = batches[tidx]
            local_remap: dict[int, int] = {}

            for a, b, c in sub["triangles"]:
                pa, pb, pc = pos[a], pos[b], pos[c]
                if (
                    abs(pa[0] - pb[0]) > 24.0 or abs(pa[2] - pb[2]) > 24.0 or abs(pa[1] - pb[1]) > 24.0
                    or abs(pb[0] - pc[0]) > 24.0 or abs(pb[2] - pc[2]) > 24.0 or abs(pb[1] - pc[1]) > 24.0
                ):
                    continue
                for vi in (a, b, c):
                    nv = local_remap.get(vi)
                    if nv is None:
                        nv = len(b_verts)
                        local_remap[vi] = nv
                        x, y, z = pos[vi]
                        nx, ny, nz = nrm[vi]
                        u, v = uvs[vi]
                        # Clampa eventuais vértices isolados com UV infinito/absurdo
                        if not math.isfinite(u) or abs(u) > 64.0:
                            u = 0.0
                        if not math.isfinite(v) or abs(v) > 64.0:
                            v = 0.0
                        b_verts.append((x, y, z, nx, ny, nz, u, v))
                        if abs(x) < 200 and abs(y) < 100 and abs(z) < 200:
                            bmin[0] = min(bmin[0], x); bmax[0] = max(bmax[0], x)
                            bmin[1] = min(bmin[1], y); bmax[1] = max(bmax[1], y)
                            bmin[2] = min(bmin[2], z); bmax[2] = max(bmax[2], z)
                    b_idxs.append(nv)
                total_tris += 1

    valid_batches = [(tidx, v, i) for tidx, (v, i) in sorted(batches.items()) if i]
    out = bytearray()
    out += struct.pack(
        "<4sIII6f",
        b"RSCE",
        1,
        len(packed_textures),
        len(valid_batches),
        bmin[0], bmin[1], bmin[2],
        bmax[0], bmax[1], bmax[2],
    )
    for tw, th, trgba in packed_textures:
        out += struct.pack("<HH", tw, th)
        out += trgba
    for tidx, b_verts, b_idxs in valid_batches:
        out += struct.pack("<iII", tidx, len(b_verts), len(b_idxs))
        for vt in b_verts:
            out += struct.pack("<8f", *vt)
        out += struct.pack(f"<{len(b_idxs)}I", *b_idxs)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(out)
    return {
        "meshes_used": used_meshes,
        "textures": len(packed_textures),
        "batches": len(valid_batches),
        "triangles": total_tris,
        "size_mb": len(out) / 1048576.0,
        "bbox": (bmin, bmax),
    }


def trim_wav_to_stereo_22k(src_wav: Path, dst_wav: Path, max_seconds: float) -> None:
    """Reamostra/apara WAV para 22050 Hz Stereo 16-bit."""
    with wave.open(str(src_wav), "rb") as w_in:
        nch = w_in.getnchannels()
        sw = w_in.getsampwidth()
        sr = w_in.getframerate()
        nframes = min(w_in.getnframes(), int(sr * max_seconds))
        raw = w_in.readframes(nframes)

    if sw != 2:
        dst_wav.write_bytes(src_wav.read_bytes())
        return

    step = 2 if sr >= 40000 else 1
    out_sr = sr // step
    total_samples = len(raw) // 2
    samples = struct.unpack(f"<{total_samples}h", raw)

    out_s = []
    frame_stride = nch * step
    for i in range(0, total_samples - nch + 1, frame_stride):
        if nch == 1:
            s0 = samples[i]
            out_s.append(s0); out_s.append(s0)
        elif nch == 2:
            out_s.append(samples[i]); out_s.append(samples[i + 1])
        else:
            l_acc = r_acc = 0
            pairs = nch // 2
            for p in range(pairs):
                l_acc += samples[i + p * 2]
                r_acc += samples[i + p * 2 + 1]
            out_s.append(max(-32768, min(32767, l_acc // max(1, pairs // 2 + 1))))
            out_s.append(max(-32768, min(32767, r_acc // max(1, pairs // 2 + 1))))

    with wave.open(str(dst_wav), "wb") as w_out:
        w_out.setnchannels(2)
        w_out.setsampwidth(2)
        w_out.setframerate(out_sr)
        w_out.writeframes(struct.pack(f"<{len(out_s)}h", *out_s))


def build_audio_assets(iso_path: Path, out_dir: Path, vgmstream_exe: Path) -> int:
    if not vgmstream_exe.exists():
        print(f"[SKIP AUDIO] vgmstream-cli não encontrado em {vgmstream_exe}")
        return 0
    cat_path = Path("work/reports/musx_audio_catalog.json")
    if not cat_path.exists():
        print("[SKIP AUDIO] Rode tools/05_inspect_musx_audio.py primeiro.")
        return 0

    cat = json.loads(cat_path.read_text(encoding="utf-8"))
    xcom = next(p for p in cat["packs"] if p["platform_source"] == "Xbox 360" and "file_com" in p["pack_path"].lower())
    by_hc = {e["hashcode"]: e for e in xcom["entries"]}

    xiso_mod = SourceFileLoader("xiso", str(Path(__file__).resolve().parent / "00_xiso_inspector.py")).load_module()
    audio_dir = out_dir / "audio"
    audio_dir.mkdir(parents=True, exist_ok=True)
    tmp_dir = Path("work/extracted/x360/audio_tmp")
    tmp_dir.mkdir(parents=True, exist_ok=True)

    built = 0
    with xiso_mod.XISOReader(iso_path) as r:
        fe = next(e for e in r.list_files() if e.relative_path.lower() == "data/file_com.000")
        for wav_name, hc, max_sec in MUSIC_HCS:
            dst = audio_dir / wav_name
            if dst.exists() and dst.stat().st_size > 100000:
                built += 1
                print(f"  [KEEP AUDIO] {wav_name} ({dst.stat().st_size / 1048576:.2f} MB)", flush=True)
                continue
            ent = by_hc.get(hc)
            if not ent:
                continue
            raw = r.read_bytes(fe.partition_offset + ent["offset"], ent["size"])
            mp = tmp_dir / f"{hc:08X}.musx"
            full_wav = tmp_dir / f"{hc:08X}.wav"
            mp.write_bytes(raw)
            res = subprocess.run(
                [str(vgmstream_exe), "-i", "-l", "1", "-o", str(full_wav), str(mp)],
                capture_output=True, text=True, timeout=45,
            )
            if res.returncode == 0 and full_wav.exists():
                trim_wav_to_stereo_22k(full_wav, dst, max_sec)
                full_wav.unlink(missing_ok=True)
                mp.unlink(missing_ok=True)
                built += 1
                print(f"  [OK AUDIO] {wav_name} ({dst.stat().st_size / 1048576:.2f} MB, de 0x{hc:08X})", flush=True)
    return built


def build_rhythm_files(iso_path: Path, out_dir: Path) -> None:
    rhythm_dir = out_dir / "rhythm"
    rhythm_dir.mkdir(parents=True, exist_ok=True)
    for fname, hc in RHYTHM_HCS:
        data, _ = load_x360_edb_from_iso(iso_path, hc)
        (rhythm_dir / fname).write_bytes(data)
        print(f"  [OK] rhythm/{fname} ({len(data):,} B)", flush=True)


def main() -> int:
    parser = argparse.ArgumentParser(description="Construtor completo de assets V3 Rio Definitive Edition (PC & Switch).")
    parser.add_argument("--iso", required=True, type=Path, help="ISO Xbox 360 legal de Rio (2011).")
    parser.add_argument("--output", required=True, type=Path, help="Pasta de saída (ex.: dist/switch/rio_definitive/assets).")
    parser.add_argument("--skip-arenas", action="store_true")
    parser.add_argument("--skip-audio", action="store_true")
    parser.add_argument("--only-arenas", action="store_true")
    parser.add_argument("--vgmstream", type=Path, default=Path("work/tools_bin/vgmstream/vgmstream-cli.exe"))
    args = parser.parse_args()

    args.output.mkdir(parents=True, exist_ok=True)

    if not args.only_arenas:
        print("=== [1/6] Personagens Jogáveis HD (RMDL v2 Skinned + RTEX 1024x1024 Corrigido) ===", flush=True)
        for cid, label, hc, mesh_blks, tex_blk in CAST_SPECS:
            edb, _ = load_x360_edb_from_iso(args.iso, hc)
            blocks = parse_geom_block_table(edb)
            body_m = parse_exmesh_x360(decompress_geom_block(edb, blocks[mesh_blks[0]]))
            head_m = parse_exmesh_x360(decompress_geom_block(edb, blocks[mesh_blks[1]])) if len(mesh_blks) > 1 else None
            assert body_m is not None
            vc, tc = write_rmdl_v2(args.output / f"{cid}.rmdl", body_m, head_m)
            tex = decode_extexture_x360(decompress_geom_block(edb, blocks[tex_blk]))
            assert tex is not None
            write_rtex(args.output / f"{cid}_diffuse.rtex", tex["width"], tex["height"], tex["rgba"])
            print(f"  [OK] {label:14s}: {vc:,} verts, {tc:,} tris | {tex['width']}x{tex['height']} {tex['fmt_name']}", flush=True)

        print("\n=== [2/6] 6 Modelos 3D Reais de Frutas Tropicais (Zero Esferas!) ===", flush=True)
        build_fruit_props(args.iso, args.output)

        print("\n=== [3/6] Fonte Cartoon Oficial de Rio (0x401001F6 -> RFNT + RTEX) ===", flush=True)
        build_rio_font(args.iso, args.output)

        print("\n=== [4/6] Pacote Oficial de UI, Logo, Menus, Retratos e HUD (Xbox 360) ===", flush=True)
        build_ui_pack(args.iso, args.output)
        build_rhythm_files(args.iso, args.output)

    if not args.skip_arenas:
        print("\n=== [5/6] Arenas 3D Reais Multi-Texturizadas HD (RSCE v1 com ptr_flags>>8) ===", flush=True)
        for aid, aname, ahc, mdim in ARENA_SPECS:
            info = build_arena_rsce(args.iso, ahc, args.output / f"{aid}.rsce", max_tex_dim=mdim)
            print(
                f"  [OK] {aid}.rsce ({aname}): {info['meshes_used']} malhas, {info['triangles']:,} tris, "
                f"{info['textures']} texturas HD, {info['batches']} batches ({info['size_mb']:.2f} MB)",
                flush=True,
            )

    if not args.skip_audio and not args.only_arenas:
        print("\n=== [6/6] Trilhas Sonoras Reais (MUSX v10 -> WAV) ===", flush=True)
        build_audio_assets(args.iso, args.output, args.vgmstream)

    print(f"\n[DONE] Pacote V3 completo de assets autênticos gerado em {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
