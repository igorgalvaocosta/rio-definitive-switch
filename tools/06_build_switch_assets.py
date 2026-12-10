#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 06 (v2): Construtor Completo de Assets (PC & Nintendo Switch).

Gera ativos binários Little-Endian otimizados para ARM64 (Switch) e x64 (Windows) a partir
da cópia legal da ISO de Xbox 360 (`Rio (USA, Europe).iso`):

  1. Personagens Jogáveis (`RMDL v2` com GPU skinning real + `RTEX v1` 1024x1024):
       Header (1192 bytes):
         magic[4]            = b"RMDL"
         version (u32)       = 2
         vert_cnt (u32)
         idx_cnt  (u32)
         bbox_min[3f], bbox_max[3f]
         bone_centroids[96][3f]  (centroide 3D médio de cada osso em T-pose para animação GPU)
       Vertex (`vert_cnt * 52 bytes`):
         pos (3f), normal (3f), uv (2f), bone_ids (4u8), bone_weights (4f)
       Index (`idx_cnt * 2 bytes`, u16 LE)

  2. Arenas 3D Reais Multi-Texturizadas (`RSCE v1`):
       Header: magic=b"RSCE", version=1, tex_cnt, mesh_cnt, bbox_min[3f], bbox_max[3f]
       Textures: [w(u16), h(u16), rgba8 bytes] * tex_cnt
       Submeshes (agrupados por textura difusa real):
         [tex_idx(i32), vert_cnt(u32), idx_cnt(u32), verts(32B: pos3,nrm3,uv2), indices(u32)]

  3. Arte HD da Tela de Título (`title_blu.rtex`, 1024x1024 de 0x40100076 blk20).
  4. Beatmaps rítmicos reais (`rhythm_0.tsv` .. `rhythm_4.tsv` de 0xFE000000..04).
  5. Trilhas sonoras e SFX reais decodificados de `DATA/File_COM.000` (`MUSX v10`) via vgmstream-cli.

Uso:
  python tools/06_build_switch_assets.py --iso "work/x360_image/Rio (USA, Europe).iso" --output "dist/switch/rio_definitive/assets"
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

# Arenas 3D reais selecionadas (id, nome, hashcode_edb, max_tex_dim)
ARENA_SPECS = [
    ("arena_luiz", "Garagem do Luiz", 0x4010027F, 256),
    ("arena_rio", "Praca do Rio", 0x40100283, 256),
    ("arena_carnaval", "Avenida do Carnaval", 0x40100233, 256),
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
    ("bgm_menu.wav", 0x5040061A, 70.0),   # Musica continua 2ch stereo
    ("bgm_game.wav", 0x504008B6, 85.0),   # Trilha energetica de minigame
    ("bgm_samba.wav", 0x504006A3, 85.0),  # Trilha ritmica de Carnaval
]


def downsample_rgba(rgba: bytes | bytearray, w: int, h: int, max_dim: int) -> tuple[int, int, bytearray]:
    """Redimensiona textura RGBA8 mantendo proporção (nearest/box rápido) até max_dim."""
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
    header = struct.pack("<4sIHHI", b"RTEX", 1, w, h, 1)
    path.write_bytes(header + bytes(rgba))


def write_rmdl_v2(path: Path, body_mesh: dict, head_mesh: dict | None) -> tuple[int, int]:
    """Exporta personagem com skinning GPU real (RMDL v2) + centroides dos 96 ossos."""
    verts: list[tuple[float, float, float, float, float, float, float, float, int, int, int, int, float, float, float, float]] = []
    indices: list[int] = []

    bmin = [1e9, 1e9, 1e9]
    bmax = [-1e9, -1e9, -1e9]

    # Acumuladores de centroide por osso
    bone_sum = [[0.0, 0.0, 0.0, 0.0] for _ in range(MAX_BONES)]

    def add_mesh(m: dict, force_bone: int | None) -> None:
        v_base = len(verts)
        sw_list = m.get("skin_weights") or []
        has_sw = len(sw_list) == m["vertex_count"]

        for vi in range(m["vertex_count"]):
            x, y, z = m["positions"][vi]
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

    add_mesh(body_mesh, force_bone=None)
    if head_mesh is not None:
        # Cabeça/bico morph usa slot dedicado 95 (acompanha suavemente o topo/pescoço!)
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

    path.write_bytes(out)
    return len(verts), len(indices) // 3


def build_arena_rsce(iso_path: Path, hc: int, out_path: Path, max_tex_dim: int = 256) -> dict:
    """Extrai arena 3D completa com materiais e texturas reais do Xbox 360 para RSCE v1."""
    edb, _ = load_x360_edb_from_iso(iso_path, hc)
    blocks = parse_geom_block_table(edb)
    amap = parse_geom_asset_maps(edb, len(blocks))

    # 1. Mapeia cada EXMaterial -> melhor bloco de textura difusa (prioriza DXT1/DXT5/ARGB, evita DXN normal map)
    tex_hc_to_blk = amap["textures"]
    decoded_tex_cache: dict[int, tuple[int, int, bytearray] | None] = {}
    tex_blk_to_idx: dict[int, int] = {}
    packed_textures: list[tuple[int, int, bytearray]] = []

    def is_normal_or_mask_rgba(rgba: bytes | bytearray, w: int, h: int) -> bool:
        """Detecta normal maps (lilás/azulados) mesmo quando salvos em DXT1/DXT5."""
        step = max(1, (w * h) // 1024)
        rs = gs = bs = n = 0
        for i in range(0, w * h * 4, step * 4):
            rs += rgba[i]
            gs += rgba[i + 1]
            bs += rgba[i + 2]
            n += 1
        if n == 0:
            return False
        ar, ag, ab = rs / n, gs / n, bs / n
        # Normal map tangent-space clássico: R~128, G~128, B>185
        if ab > 180 and 85 < ar < 175 and 85 < ag < 175:
            return True
        # Máscara magenta/roxa pura (R alto, G baixo, B alto)
        if ar > 150 and ab > 150 and ag < 95:
            return True
        return False

    def get_tex_index(tex_blk: int) -> int:
        if tex_blk < 0 or tex_blk >= len(blocks):
            return -1
        if tex_blk in tex_blk_to_idx:
            return tex_blk_to_idx[tex_blk]
        if tex_blk not in decoded_tex_cache:
            raw_b = decompress_geom_block(edb, blocks[tex_blk])
            t = decode_extexture_x360(raw_b)
            if t is None or t["fmt_name"] == "DXN_BC5" or is_normal_or_mask_rgba(t["rgba"], t["width"], t["height"]):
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

    mat_hc_to_tex_idx: dict[int, int] = {}
    for mhc, mbidx in amap["materials"].items():
        mblk = decompress_geom_block(edb, blocks[mbidx])
        mat = parse_exmaterial(mblk)
        if not mat:
            continue
        chosen_tidx = -1
        # Testa slots do último para o primeiro quando há 3+ texturas (em EngineXT o difuso muitas vezes fica em s0 ou s2; evita normal maps!)
        candidates = list(mat["textures"])
        for thc, _sflg in candidates:
            tblk = tex_hc_to_blk.get(thc, -1)
            if tblk < 0:
                continue
            tidx = get_tex_index(tblk)
            if tidx >= 0:
                chosen_tidx = tidx
                break
        mat_hc_to_tex_idx[mhc] = chosen_tidx

    # 2. Agrupa todos os submeshes válidos das malhas da arena por tex_idx (batching de draw calls!)
    batches: dict[int, tuple[list[tuple[float, float, float, float, float, float, float, float]], list[int]]] = {}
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
        # Exige strides canônicos de geometria estática de cenário (rejeita malhas de sombra/colisão com stride < 28)
        if m["stride"] not in (28, 32, 36):
            continue
        # Filtra malhas degeneradas/colapsadas ou skyboxes gigantes (> 300m)
        xs = [p[0] for p in m["positions"]]
        ys = [p[1] for p in m["positions"]]
        zs = [p[2] for p in m["positions"]]
        span_x = max(xs) - min(xs)
        span_y = max(ys) - min(ys)
        span_z = max(zs) - min(zs)
        if max(span_x, span_y, span_z) > 300.0 or max(span_x, span_y, span_z) < 0.2:
            continue
        # Rejeita malhas colapsadas ou com muitos vértices zerados/estranhos
        zeros = sum(1 for x, y, z in m["positions"] if abs(x) < 1e-3 and abs(y) < 1e-3 and abs(z) < 1e-3)
        if zeros > len(m["positions"]) * 0.12:
            continue
        # Verifica coerência de arestas nos primeiros 200 triângulos (se >20% forem gigantes/rasgados, pula bloco!)
        sample_tris = m["triangles"][: min(300, len(m["triangles"]))]
        bad_edges = 0
        for a, b, c in sample_tris:
            pa, pb, pc = m["positions"][a], m["positions"][b], m["positions"][c]
            d1 = max(abs(pa[0] - pb[0]), abs(pa[1] - pb[1]), abs(pa[2] - pb[2]))
            d2 = max(abs(pb[0] - pc[0]), abs(pb[1] - pc[1]), abs(pb[2] - pc[2]))
            if d1 > 10.0 or d2 > 10.0:
                bad_edges += 1
        if sample_tris and bad_edges > len(sample_tris) * 0.22:
            continue

        used_meshes += 1
        pos = m["positions"]
        nrm = m["normals"]
        uvs = m["uvs"]

        for sub in m["submeshes"]:
            if not sub["triangles"]:
                continue
            tidx = mat_hc_to_tex_idx.get(sub["material_hc"], -1)
            if tidx not in batches:
                batches[tidx] = ([], [])
            b_verts, b_idxs = batches[tidx]
            local_remap: dict[int, int] = {}

            for a, b, c in sub["triangles"]:
                pa, pb, pc = pos[a], pos[b], pos[c]
                if (
                    abs(pa[0] - pb[0]) > 14.0 or abs(pa[2] - pb[2]) > 14.0 or abs(pa[1] - pb[1]) > 14.0
                    or abs(pb[0] - pc[0]) > 14.0 or abs(pb[2] - pc[2]) > 14.0 or abs(pb[1] - pc[1]) > 14.0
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
                        b_verts.append((x, y, z, nx, ny, nz, u, v))
                        if abs(x) < 200 and abs(y) < 100 and abs(z) < 200:
                            bmin[0] = min(bmin[0], x); bmax[0] = max(bmax[0], x)
                            bmin[1] = min(bmin[1], y); bmax[1] = max(bmax[1], y)
                            bmin[2] = min(bmin[2], z); bmax[2] = max(bmax[2], z)
                    b_idxs.append(nv)
                total_tris += 1

    # 3. Serializa RSCE v1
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
    """Reamostra/apara WAV para 22050 Hz Stereo 16-bit (leve para RAM do Switch e instantâneo no PC)."""
    with wave.open(str(src_wav), "rb") as w_in:
        nch = w_in.getnchannels()
        sw = w_in.getsampwidth()
        sr = w_in.getframerate()
        nframes = min(w_in.getnframes(), int(sr * max_seconds))
        raw = w_in.readframes(nframes)

    if sw != 2:
        dst_wav.write_bytes(src_wav.read_bytes())
        return

    # Downsample simples 2:1 se sr >= 44000 e garante 2 canais
    step = 2 if sr >= 40000 else 1
    out_sr = sr // step
    total_samples = len(raw) // 2
    samples = struct.unpack(f"<{total_samples}h", raw)

    out_s = []
    frame_stride = nch * step
    for i in range(0, total_samples - nch + 1, frame_stride):
        if nch == 1:
            s0 = samples[i]
            out_s.append(s0)
            out_s.append(s0)
        elif nch == 2:
            out_s.append(samples[i])
            out_s.append(samples[i + 1])
        else:
            # Mixa pares estéreo de canais múltiplos (ex.: 10ch / 14ch interativos -> stereo)
            l_acc = 0
            r_acc = 0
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
            ent = by_hc.get(hc)
            if not ent:
                continue
            raw = r.read_bytes(fe.partition_offset + ent["offset"], ent["size"])
            mp = tmp_dir / f"{hc:08X}.musx"
            full_wav = tmp_dir / f"{hc:08X}.wav"
            mp.write_bytes(raw)
            res = subprocess.run(
                [str(vgmstream_exe), "-i", "-l", "1", "-o", str(full_wav), str(mp)],
                capture_output=True,
                text=True,
                timeout=45,
            )
            if res.returncode == 0 and full_wav.exists():
                dst = audio_dir / wav_name
                trim_wav_to_stereo_22k(full_wav, dst, max_sec)
                full_wav.unlink(missing_ok=True)
                mp.unlink(missing_ok=True)
                built += 1
                print(f"  [OK AUDIO] {wav_name} ({dst.stat().st_size / 1048576:.2f} MB, de 0x{hc:08X})", flush=True)
    return built


def build_title_and_rhythm(iso_path: Path, out_dir: Path) -> None:
    # 1. Arte HD oficial do Blu (0x40100076 blk20, 1024x1024 ARGB8888)
    print("[BUILD] Arte HD da Tela de Título (0x40100076 blk20)...", flush=True)
    edb, _ = load_x360_edb_from_iso(iso_path, 0x40100076)
    blocks = parse_geom_block_table(edb)
    tblk = decompress_geom_block(edb, blocks[20])
    tex = decode_extexture_x360(tblk)
    if tex is not None:
        write_rtex(out_dir / "title_blu.rtex", tex["width"], tex["height"], tex["rgba"])
        print(f"  [OK] title_blu.rtex ({tex['width']}x{tex['height']} {tex['fmt_name']})", flush=True)

    # 2. Beatmaps TSV reais (0xFE000000..04)
    rhythm_dir = out_dir / "rhythm"
    rhythm_dir.mkdir(parents=True, exist_ok=True)
    for fname, hc in RHYTHM_HCS:
        data, _ = load_x360_edb_from_iso(iso_path, hc)
        (rhythm_dir / fname).write_bytes(data)
        print(f"  [OK] rhythm/{fname} ({len(data):,} B)", flush=True)


def main() -> int:
    parser = argparse.ArgumentParser(description="Construtor completo de assets Rio Definitive Edition (PC & Switch).")
    parser.add_argument("--iso", required=True, type=Path, help="ISO Xbox 360 legal de Rio (2011).")
    parser.add_argument("--output", required=True, type=Path, help="Pasta de saída (ex.: dist/switch/rio_definitive/assets).")
    parser.add_argument("--skip-arenas", action="store_true")
    parser.add_argument("--skip-audio", action="store_true")
    parser.add_argument("--only-arenas", action="store_true")
    parser.add_argument("--vgmstream", type=Path, default=Path("work/tools_bin/vgmstream/vgmstream-cli.exe"))
    args = parser.parse_args()

    args.output.mkdir(parents=True, exist_ok=True)

    if not args.only_arenas:
        print("=== [1/4] Personagens Jogáveis (RMDL v2 com Skinning GPU + RTEX 1024x1024) ===", flush=True)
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
            print(f"  [OK] {label:14s}: {vc:,} verts, {tc:,} tris (RMDL v2 skinned) | {tex['width']}x{tex['height']} {tex['fmt_name']}", flush=True)

        print("\n=== [2/4] Arte de Título HD & Beatmaps Rítmicos Reais ===", flush=True)
        build_title_and_rhythm(args.iso, args.output)

    if not args.skip_arenas:
        print("\n=== [3/4] Arenas 3D Reais Multi-Texturizadas (RSCE v1) ===", flush=True)
        for aid, aname, ahc, mdim in ARENA_SPECS:
            info = build_arena_rsce(args.iso, ahc, args.output / f"{aid}.rsce", max_tex_dim=mdim)
            print(
                f"  [OK] {aid}.rsce ({aname}): {info['triangles']:,} tris, {info['textures']} texturas HD, "
                f"{info['batches']} batches ({info['size_mb']:.2f} MB)",
                flush=True,
            )

    if not args.skip_audio and not args.only_arenas:
        print("\n=== [4/4] Trilhas Sonoras Reais (MUSX v10 -> WAV) ===", flush=True)
        build_audio_assets(args.iso, args.output, args.vgmstream)

    print(f"\n[DONE] Pacote completo de assets gerado em {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
