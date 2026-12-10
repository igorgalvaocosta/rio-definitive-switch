#!/usr/bin/env python3
"""
Rio Definitive Edition — Parser EngineXT GEOM v282 (Xbox 360 / Wii).

Decodifica:
  - Cabeçalho GEOM v282 e tabelas de blocos (com descompressão EDL2 automática).
  - Tabelas de assets (texturas 0x4020xxxx, materiais 0x4030xxxx, malhas 0x4040xxxx).
  - Blocos EXMaterial (0x08000000) com referências de texturas por slot.
  - Blocos EXMesh (0x08000009) estáticos (28 B) e skinned (48 B), incluindo
    malhas multi-submesh (múltiplos grupos de paleta de ossos + múltiplas draw calls
    com BaseVertexIndex, offset de índice alinhado a 4 bytes e material por submesh).
  - Leitura direta de qualquer .edb a partir de uma ISO XGD2 (sem duplicar arquivos no disco).
"""

from __future__ import annotations

import math
import struct
from importlib.machinery import SourceFileLoader
from pathlib import Path

from parsers.edl import decompress_edl


def decode_dec3n_x360(packed: int) -> tuple[float, float, float]:
    """Decodifica normal vetorial Xbox 360 DEC3N (3 x 10-bit signed)."""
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


def parse_geom_block_table(data: bytes) -> list[tuple[int, int, int, int]]:
    """Retorna lista de (offset, comp_size, uncomp_size, flags) de um GEOM v282."""
    if len(data) < 0x40 or data[:4] != b"GEOM":
        raise ValueError(f"Arquivo não é GEOM válido: {data[:4]!r}")
    hdr_sz = struct.unpack_from(">I", data, 0x18)[0]
    v3c = struct.unpack_from(">I", data, 0x3C)[0]
    blk_off = 0x3C + v3c
    blk_cnt = (hdr_sz - blk_off) // 16
    return [struct.unpack_from(">IIII", data, blk_off + i * 16) for i in range(blk_cnt)]


def decompress_geom_block(data: bytes, entry: tuple[int, int, int, int]) -> bytes:
    """Extrai e descomprime (se EDL) um único bloco de um buffer GEOM."""
    boff, bsz, buncomp, _ = entry
    raw = data[boff : boff + bsz]
    if buncomp > 0 and raw[:3] == b"EDL":
        return decompress_edl(raw)
    return raw


def detect_asset_block_base(data: bytes, blocks: list[tuple[int, int, int, int]]) -> int:
    """
    Detecta se há blocos de cabeçalho de cena (0x0800000F) no início da tabela de blocos.
    Quando existem K blocos 0x0800000F no início (como em arenas 3D), todos os índices
    das seções 0x58 (texturas), 0x60 (materiais), 0x68 (malhas) e 0x70 (esqueletos)
    são relativos a partir de `blk_base = K` (evitando erro off-by-one!).
    """
    base = 0
    for i in range(min(4, len(blocks))):
        blk = decompress_geom_block(data, blocks[i])
        if len(blk) >= 4 and struct.unpack_from(">I", blk, 0)[0] == 0x0800000F:
            base += 1
        else:
            break
    return base


def parse_geom_asset_maps(
    data: bytes, block_count: int, blocks: list[tuple[int, int, int, int]] | None = None
) -> dict[str, dict[int, int]]:
    """
    Lê as tabelas de assets (20 bytes/entrada) do cabeçalho GEOM v282:
      - 0x58: texturas (0x4020xxxx -> block_index)
      - 0x60: materiais (0x4030xxxx -> block_index)
      - 0x68: malhas (0x4040xxxx -> block_index)
      - 0x70: esqueletos (0x4050xxxx -> block_index)

    Cada entrada de 20 bytes em `pos` contém:
      +0x00 local_id, +0x04 asset_hc, +0x08 pad, +0x0C seq_idx, +0x10 ptr_flags.
    O campo `ptr_flags >> 8` é um ponteiro relativo a partir de `pos + 16` direto
    para a entrada correspondente de 16 bytes na tabela de blocos (`blk_off + idx * 16`),
    resolvendo permutações e blocos auxiliares (0x0800000F / 0x08000093) com 100% de exatidão.
    """
    v3c = struct.unpack_from(">I", data, 0x3C)[0]
    blk_off = 0x3C + v3c
    blk_base = detect_asset_block_base(data, blocks) if blocks is not None else 0

    def read_sec(sec_off: int) -> dict[int, int]:
        if sec_off + 8 > len(data):
            return {}
        cnt, rel = struct.unpack_from(">II", data, sec_off)
        out: dict[int, int] = {}
        if cnt == 0 or cnt > 4096:
            return out
        ptr = sec_off + 4 + rel
        for i in range(cnt):
            pos = ptr + i * 20
            if pos + 20 > len(data):
                break
            _local_id, asset_hc, _pad, seq_idx, ptr_flags = struct.unpack_from(">5I", data, pos)
            target = (pos + 16) + (ptr_flags >> 8)
            diff = target - blk_off
            if diff >= 0 and (diff % 16) == 0 and (diff // 16) < block_count:
                real_idx = diff // 16
            else:
                real_idx = seq_idx + blk_base
            if 0 <= real_idx < block_count:
                out[asset_hc] = real_idx
        return out

    return {
        "textures": read_sec(0x58),
        "materials": read_sec(0x60),
        "meshes": read_sec(0x68),
        "skeletons": read_sec(0x70),
    }


def parse_exmaterial(blk: bytes) -> dict | None:
    """Decodifica um bloco EXMaterial (0x08000000) extraindo shader e texturas referenciadas."""
    if len(blk) < 0x60 or struct.unpack_from(">I", blk, 0)[0] != 0x08000000:
        return None
    shader_hc, num_params, num_tex = struct.unpack_from(">3I", blk, 0x28)
    if num_tex > 32:
        return None
    tex_rel = struct.unpack_from(">I", blk, 0x50)[0]
    tex_off = 0x50 + tex_rel
    textures: list[tuple[int, int]] = []  # (tex_hashcode, slot_flags)
    for s in range(num_tex):
        pos = tex_off + s * 8
        if pos + 8 <= len(blk):
            thc, sflg = struct.unpack_from(">II", blk, pos)
            textures.append((thc, sflg))
    return {
        "shader_hc": shader_hc,
        "num_params": num_params,
        "textures": textures,
    }


def parse_exmesh_x360(blk: bytes) -> dict | None:
    """
    Extrai vértices, normais, UVs, pesos de skinning e submeshes (draw calls)
    de um bloco EXMesh (0x08000009) de Xbox 360 — suporta single e multi-submesh!
    """
    if len(blk) < 0x100 or struct.unpack_from(">I", blk, 0)[0] != 0x08000009:
        return None

    data_sz = struct.unpack_from(">I", blk, 0x24)[0]
    num_groups = struct.unpack_from(">H", blk, 0x34)[0]
    flags38 = struct.unpack_from(">I", blk, 0x38)[0]
    flags3c = struct.unpack_from(">I", blk, 0x3C)[0]
    total_bones = blk[0x44]
    num_materials = struct.unpack_from(">I", blk, 0x54)[0]
    vertex_count = struct.unpack_from(">I", blk, 0x5C)[0]
    index_count = struct.unpack_from(">I", blk, 0x60)[0]

    if vertex_count == 0 or index_count < 3 or num_groups == 0 or num_groups > 128:
        return None

    reloc_start = 0x28 + data_sz - 4
    idx_bytes_padded = ((index_count * 2) + 3) & ~3
    idx_off = reloc_start - idx_bytes_padded
    if idx_off <= 0x80 or reloc_start > len(blk):
        return None

    # Calcula Bounding Box global unindo todos os grupos (cada grupo ocupa 0x40 bytes a partir de 0x80)
    bmin = list(struct.unpack_from(">3f", blk, 0x80))
    bmax = list(struct.unpack_from(">3f", blk, 0x90))
    for gi in range(1, num_groups):
        go = 0x80 + gi * 0x40
        if go + 0x20 <= len(blk):
            mn = struct.unpack_from(">3f", blk, go)
            mx = struct.unpack_from(">3f", blk, go + 0x10)
            for k in range(3):
                bmin[k] = min(bmin[k], mn[k])
                bmax[k] = max(bmax[k], mx[k])

    # Lê tabela de draw calls (submeshes) de 0x20 bytes começando em 0x80 + num_groups * 0x40
    dc_off = 0x80 + num_groups * 0x40
    draw_calls: list[dict] = []
    acc_idx = 0
    pos = dc_off
    while acc_idx < index_count and pos + 0x20 <= idx_off:
        prim_type = blk[pos]
        draw_flags = blk[pos + 1]
        mat_idx = struct.unpack_from(">H", blk, pos + 2)[0]
        tri_cnt, v_base, v_off, v_cnt, idx_start, mat_hc = struct.unpack_from(">6I", blk, pos + 4)
        if prim_type != 3 or tri_cnt == 0 or idx_start != acc_idx:
            break
        draw_calls.append(
            {
                "mat_idx": mat_idx,
                "flags": draw_flags,
                "tri_count": tri_cnt,
                "v_base": v_base,
                "v_local_offset": v_off,
                "v_count": v_cnt,
                "idx_start": idx_start,
                "material_hc": mat_hc,
            }
        )
        acc_idx += tri_cnt * 3
        pos += 0x20

    if not draw_calls or acc_idx != index_count:
        return None

    # Localiza Vertex Buffer testando strides canônicos a partir de idx_off - vertex_count * stride
    # Preferência por 48 B para skinned (flags3c & 0x20000000) e 28 B para estática (0x10000002)
    is_skinned_flag = bool(flags3c & 0x20000000)
    stride_order = (48, 44, 52, 56, 36, 32, 40, 28) if is_skinned_flag else (28, 36, 32, 40, 48, 24, 44, 52)
    eps = 0.25 + max(abs(bmax[k] - bmin[k]) for k in range(3)) * 0.1

    chosen: tuple[int, int] | None = None
    best_score = -1.0
    for stride in stride_order:
        uv_off_try = 0x18 if stride >= 28 else 0x10
        # No Xbox 360 o Index Buffer pode ter padding de alinhamento (0 ou 16 B) após o VB
        for pad in (0, 16, 8, 4, 12):
            vb_start = idx_off - pad - vertex_count * stride
            if vb_start < pos:
                continue
            test_n = min(64, vertex_count)
            step_v = max(1, vertex_count // test_n)
            valid = 0
            nonzero = 0
            good_uv = 0
            checked = 0
            for vi in range(0, vertex_count, step_v):
                if checked >= test_n:
                    break
                checked += 1
                voff = vb_start + vi * stride
                x, y, z = struct.unpack_from(">3f", blk, voff)
                if (
                    math.isfinite(x)
                    and math.isfinite(y)
                    and math.isfinite(z)
                    and bmin[0] - eps <= x <= bmax[0] + eps
                    and bmin[1] - eps <= y <= bmax[1] + eps
                    and bmin[2] - eps <= z <= bmax[2] + eps
                ):
                    valid += 1
                    if abs(x) > 1e-4 or abs(y) > 1e-4 or abs(z) > 1e-4:
                        nonzero += 1
                    u, v = struct.unpack_from(">2e", blk, voff + uv_off_try)
                    if math.isfinite(u) and math.isfinite(v) and abs(u) <= 32.0 and abs(v) <= 32.0:
                        good_uv += 1
            if valid == checked and checked > 0 and nonzero >= max(1, checked // 2):
                # Preferência por padding 0/16, UVs sãos, encaixe justo no espaço pos..idx_off e stride canônico
                head_rem = vb_start - pos
                tight_bonus = 4.0 if (0 <= head_rem <= max(4096, vertex_count * 2)) else 0.0
                score = (
                    nonzero
                    + good_uv * 1.5
                    + tight_bonus
                    + (3.0 if pad == 0 else (1.5 if pad == 16 else 0.0))
                    + (2.5 if (is_skinned_flag and stride == 48) or (not is_skinned_flag and stride in (28, 32, 36, 40)) else 0.0)
                )
                if score > best_score:
                    best_score = score
                    chosen = (vb_start, stride)
        if chosen is not None and ((is_skinned_flag and chosen[1] == 48) or (not is_skinned_flag and chosen[1] == 28)):
            if best_score >= min(64, vertex_count) * 2.0 + 4.0:
                break

    if chosen is None:
        return None

    vb_start, stride = chosen
    # Se houve bloco extra apos o Index Buffer (ex.: footer de 16 B em blk182 f38=0xC0008004),
    # o Index Buffer real comeca imediatamente apos o Vertex Buffer (vb_start + vertex_count * stride)!
    idx_after_vb = vb_start + vertex_count * stride
    if idx_after_vb != idx_off and idx_after_vb + index_count * 2 <= len(blk):
        raw_cur = struct.unpack_from(f">{index_count}H", blk, idx_off)
        raw_alt = struct.unpack_from(f">{index_count}H", blk, idx_after_vb)
        bad_cur = sum(1 for x in raw_cur if x >= vertex_count)
        bad_alt = sum(1 for x in raw_alt if x >= vertex_count)
        if bad_alt < bad_cur:
            idx_off = idx_after_vb

    kind = "skinned_morph" if (flags3c & 0x80000000) else ("skinned" if is_skinned_flag or stride >= 48 else "static")
    uv_off = 0x18 if stride >= 28 else 0x10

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
        uvs.append((float(u) if math.isfinite(u) else 0.0, float(v) if math.isfinite(v) else 0.0))
        if stride == 48 and is_skinned_flag:
            b_idx = struct.unpack_from("4B", blk, base + 0x24)
            b_w = tuple(float(w) for w in struct.unpack_from(">4e", blk, base + 0x28))
            skin_weights.append((b_idx, b_w))

    raw_indices = struct.unpack_from(f">{index_count}H", blk, idx_off)
    submeshes: list[dict] = []
    all_triangles: list[tuple[int, int, int]] = []

    for dc in draw_calls:
        i0 = dc["idx_start"]
        i1 = i0 + dc["tri_count"] * 3
        vb = dc["v_base"]
        tris: list[tuple[int, int, int]] = []
        for t in range(i0, i1 - 2, 3):
            a = raw_indices[t] + vb
            b = raw_indices[t + 1] + vb
            c = raw_indices[t + 2] + vb
            if a < vertex_count and b < vertex_count and c < vertex_count:
                tris.append((a, b, c))
        all_triangles.extend(tris)
        submeshes.append(
            {
                "mat_idx": dc["mat_idx"],
                "material_hc": dc["material_hc"],
                "flags": dc["flags"],
                "v_base": vb,
                "triangles": tris,
            }
        )

    return {
        "kind": kind,
        "flags": flags3c,
        "flags38": flags38,
        "stride": stride,
        "num_groups": num_groups,
        "num_materials": num_materials,
        "bone_count": total_bones if is_skinned_flag else 0,
        "vertex_count": vertex_count,
        "triangle_count": len(all_triangles),
        "bbox_min": tuple(bmin),
        "bbox_max": tuple(bmax),
        "positions": positions,
        "normals": normals,
        "uvs": uvs,
        "triangles": all_triangles,
        "submeshes": submeshes,
        "skin_weights": skin_weights,
        "skin_weights_count": len(skin_weights),
    }


def load_x360_edb_from_iso(iso_path: Path, hashcode: int) -> tuple[bytes, int]:
    """
    Lê um arquivo .edb específico diretamente de DATA/FILELIST.000 dentro de uma ISO XGD2
    de Xbox 360 (sem extrair a ISO inteira para o disco).
    Retorna (edb_bytes, entry_index).
    """
    tools_dir = Path(__file__).resolve().parent.parent
    xiso_mod = SourceFileLoader("xiso_inspector", str(tools_dir / "00_xiso_inspector.py")).load_module()

    with xiso_mod.XISOReader(iso_path) as r:
        files = {e.relative_path.lower(): e for e in r.list_files()}
        be = files.get("data/filelist.bin")
        de = files.get("data/filelist.000")
        if be is None or de is None:
            raise FileNotFoundError("DATA/FILELIST.BIN ou DATA/FILELIST.000 não encontrados na ISO.")

        bdata = r.read_bytes(be.partition_offset, be.size)
        _ver, _bsz, cnt, _flg, _tail = struct.unpack_from(">5I", bdata, 0)

        cur_off = 0
        for i in range(cnt):
            rec_sz, hc, _fver = struct.unpack_from(">III", bdata, 0x14 + i * 36)
            hdr = r.read_bytes(de.partition_offset + cur_off, 0x20)
            if hdr[:4] == b"GEOM":
                total_sz = struct.unpack_from(">I", hdr, 0x14)[0]
            else:
                total_sz = rec_sz
            if hc == hashcode:
                edb = r.read_bytes(de.partition_offset + cur_off, total_sz)
                return edb, i
            cur_off += (total_sz + 0x7FF) & ~0x7FF

    raise KeyError(f"Hashcode 0x{hashcode:08X} não encontrado em DATA/FILELIST.BIN.")
