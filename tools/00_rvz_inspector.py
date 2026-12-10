#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 00: Inspetor e Extrator Somente-Leitura de RVZ (Wii).

Objetivo:
  Ler diretamente os dados já descriptografados armazenados em um contêiner Dolphin RVZ v1
  (conforme especificação aberta docs/WiaAndRvz.md do Dolphin Emulator, usando compression.zstd
  nativo do Python 3.14 — sem implementar nem contornar criptografia/DRM):
    1. Valida integridade via SHA-1 de cabeçalho, disco e tabela de partições.
    2. Lê boot.bin, cabeçalho de main.dol e a tabela completa de arquivos (FST) da partição do jogo.
    3. Identifica assinaturas binárias (magic bytes) de TODOS os arquivos internos sem precisar
       extrair gigabytes para o disco.
    4. Gera relatórios em Markdown e JSON, e permite extração seletiva ou completa para análise.

Uso (Windows PowerShell com Python 3.14):
  python tools/00_rvz_inspector.py --input "work/wii_image/Rio (USA) (En,Fr,Es).rvz" --report-dir "work/reports"
  python tools/00_rvz_inspector.py --input "work/wii_image/Rio (USA) (En,Fr,Es).rvz" --extract "work/extracted/wii" --filter "Filelist"
"""

from __future__ import annotations

import argparse
import collections
import datetime
import fnmatch
import hashlib
import json
import struct
from compression import zstd
from dataclasses import dataclass
from pathlib import Path
from typing import Any, BinaryIO


SECTOR_PAYLOAD_SIZE = 0x7C00  # 31 KiB de dados úteis por setor de partição Wii no WIA/RVZ
SECTOR_RAW_SIZE = 0x8000      # 32 KiB por setor bruto de disco Wii

KNOWN_SIGNATURES: list[tuple[bytes, str]] = [
    (b"GEOM", "Eurocom EngineX Geometry / EDB (Little-Endian)"),
    (b"MOEG", "Eurocom EngineX Geometry / EDB (Big-Endian)"),
    (b"MUSX", "Eurocom Audio Container (MUSX)"),
    (b"XSUM", "Eurocom Audio Container (MUSX Invertido)"),
    (b"BIKi", "RAD Video Tools — Bink Video v1 (.bik)"),
    (b"KB2i", "RAD Video Tools — Bink Video v2 (.bk2)"),
    (b"THP\x00", "Nintendo GameCube/Wii THP Video (.thp)"),
    (b"RSTM", "Nintendo Wii Audio Stream (BRSTM)"),
    (b"RSAR", "Nintendo Wii Sound Archive (BRSAR)"),
    (b"U\xaa8-", "Nintendo U8 Archive (.arc / .szs)"),
    (b"Yaz0", "Nintendo Yaz0 Compressed Archive"),
    (b"RFNT", "Nintendo Wii Font (BRFNT)"),
    (b"RLYT", "Nintendo Wii Layout (BRLYT)"),
    (b"RIFF", "RIFF Container (WAV / AVI)"),
    (b"OggS", "Ogg Container"),
    (b"DDS ", "DirectDraw Surface Texture (DDS)"),
    (b"\x89PNG", "PNG Image"),
    (b"PK\x03\x04", "ZIP Archive"),
    (b"\x78\x9c", "Zlib Compressed Stream (default)"),
    (b"\x78\xda", "Zlib Compressed Stream (best)"),
    (b"\x1f\x8b", "Gzip Compressed Stream"),
]


def identify_signature(header: bytes) -> str:
    """Identifica assinatura binária nos primeiros bytes de um arquivo."""
    if not header:
        return "Arquivo vazio"
    for sig, label in KNOWN_SIGNATURES:
        if header.startswith(sig):
            return label
    first4 = header[:4]
    if len(first4) == 4 and all(32 <= b <= 126 for b in first4):
        return f"FourCC desconhecido: '{first4.decode('ascii')}'"
    return f"Desconhecido (hex: {header[:8].hex(' ')})"


def format_size(num_bytes: int) -> str:
    value = float(num_bytes)
    for unit in ("B", "KB", "MB", "GB"):
        if value < 1024.0 or unit == "GB":
            return f"{value:.2f} {unit}"
        value /= 1024.0
    return f"{num_bytes} B"


def _lfg_generate(seed_bytes: bytes, num_bytes: int, data_offset_in_sector: int) -> bytes:
    """
    Reproduz bytes de padding pseudo-aleatório do formato RVZ (Lagged Fibonacci Generator,
    j=32, k=521) conforme especificação Dolphin docs/WiaAndRvz.md.
    """
    if len(seed_bytes) != 68:
        raise ValueError(f"Seed LFG inválida: esperado 68 bytes, obtido {len(seed_bytes)}")

    buf = [0] * 521
    words = struct.unpack(">17I", seed_bytes)
    for i in range(17):
        buf[i] = words[i]

    def forward_init() -> None:
        for i in range(17, 521):
            buf[i] = ((buf[i - 17] << 23) ^ (buf[i - 16] >> 9) ^ buf[i - 1]) & 0xFFFFFFFF

    def forward() -> None:
        for i in range(32):
            buf[i] ^= buf[i + 489]
        for i in range(32, 521):
            buf[i] ^= buf[i - 32]

    forward_init()
    for _ in range(4):
        forward()

    # Avança o estado inicial alinhado ao deslocamento dentro do bloco de 0x8000 bytes
    out = bytearray()
    word_pos = 0
    # Na especificação Dolphin, a seed já é gravada no ponto exato do início do run,
    # mas aplicamos byte-swap para little-endian na saída de palavras conforme LFG do Wii.
    byte_buf = bytearray()
    remaining = num_bytes
    while remaining > 0:
        if word_pos >= 521:
            forward()
            word_pos = 0
        w = buf[word_pos]
        word_pos += 1
        # Cada palavra gerada é emitida em big-endian com byteswap específico do LFG
        byte_buf.extend(struct.pack("<I", ((w & 0xFF000000) >> 24) | ((w & 0x00FF0000) >> 8) | ((w & 0x0000FF00) << 8) | ((w & 0x000000FF) << 24)))
        if len(byte_buf) >= remaining:
            out.extend(byte_buf[:remaining])
            break
    return bytes(out)


def unpack_rvz_packed(packed_data: bytes, expected_size: int) -> bytes:
    """Desempacota um stream rvz_packed (blocos literais + runs PRNG de padding)."""
    pos = 0
    total_len = len(packed_data)
    out = bytearray()

    while pos < total_len and len(out) < expected_size:
        if pos + 4 > total_len:
            raise ValueError("Stream rvz_packed truncado ao ler tamanho do bloco.")
        size_raw = struct.unpack_from(">I", packed_data, pos)[0]
        pos += 4
        is_prng = bool(size_raw & 0x80000000)
        run_size = size_raw & 0x7FFFFFFF

        if not is_prng:
            chunk = packed_data[pos : pos + run_size]
            if len(chunk) != run_size:
                raise ValueError(
                    f"Bloco literal rvz_packed truncado: esperado {run_size}, obtido {len(chunk)}"
                )
            pos += run_size
            out.extend(chunk)
        else:
            if pos + 68 > total_len:
                raise ValueError("Stream rvz_packed truncado ao ler seed PRNG (68 bytes).")
            seed = packed_data[pos : pos + 68]
            pos += 68
            # Para inspeção de arquivos do jogo, dados reais nunca são PRNG junk;
            # ainda assim preenchemos o tamanho exato para preservar todos os offsets.
            out.extend(_lfg_generate(seed, run_size, len(out) % SECTOR_RAW_SIZE))

    if len(out) < expected_size:
        out.extend(b"\x00" * (expected_size - len(out)))
    return bytes(out[:expected_size])


@dataclass(frozen=True)
class PartDataSegment:
    first_sector: int
    n_sectors: int
    group_index: int
    n_groups: int


@dataclass(frozen=True)
class RVZPartition:
    index: int
    pd0: PartDataSegment
    pd1: PartDataSegment


@dataclass(frozen=True)
class WiiFSTEntry:
    relative_path: str
    partition_offset: int
    size: int


class RVZReader:
    """Leitor somente-leitura de contêineres Dolphin RVZ v1 (compressão Zstd / None)."""

    def __init__(self, path: Path) -> None:
        self.path = path
        self._fp: BinaryIO = path.open("rb")
        self._group_cache: dict[tuple[int, int], bytes] = {}
        self._parse_headers()

    def close(self) -> None:
        self._fp.close()

    def __enter__(self) -> RVZReader:
        return self

    def __exit__(self, *args: object) -> None:
        self.close()

    def _parse_headers(self) -> None:
        self._fp.seek(0)
        head = self._fp.read(0x48)
        if len(head) != 0x48:
            raise ValueError("Arquivo muito pequeno para ser RVZ.")

        magic, version, ver_compat, disc_size = struct.unpack(">4sIII", head[:16])
        if magic != b"RVZ\x01":
            raise ValueError(f"Assinatura inválida: {magic!r} (esperado b'RVZ\\x01').")

        disc_hash = head[16:36]
        iso_file_size, wia_file_size = struct.unpack(">QQ", head[36:52])
        head_hash = head[52:72]

        self.version = version
        self.version_compatible = ver_compat
        self.iso_file_size = iso_file_size
        self.wia_file_size = wia_file_size
        self.head_hash_ok = hashlib.sha1(head[:52]).digest() == head_hash

        disc = self._fp.read(disc_size)
        self.disc_hash_ok = hashlib.sha1(disc).digest() == disc_hash

        self.disc_type, self.compression, self.compr_level, self.chunk_size = struct.unpack(
            ">IIII", disc[:16]
        )
        self.dhead = disc[16:144]
        self.game_id = self.dhead[:6].decode("ascii", errors="replace")
        self.disc_title = self.dhead[0x20:0x60].split(b"\x00", 1)[0].decode(
            "cp1252", errors="replace"
        )

        n_part, part_t_size, part_off = struct.unpack(">IIQ", disc[144:160])
        part_hash = disc[160:180]
        n_raw, raw_off, raw_size, n_groups, group_off, group_size = struct.unpack(
            ">IQIIQI", disc[180:212]
        )

        self.n_part = n_part
        self.n_raw_data = n_raw
        self.n_groups = n_groups
        self.sectors_per_group = self.chunk_size // SECTOR_RAW_SIZE
        if self.chunk_size % SECTOR_RAW_SIZE != 0 or self.sectors_per_group <= 0:
            raise ValueError(f"chunk_size inesperado para partição Wii: {hex(self.chunk_size)}")

        # Lê partições
        self._fp.seek(part_off)
        parts_raw = self._fp.read(n_part * part_t_size)
        self.part_hash_ok = hashlib.sha1(parts_raw).digest() == part_hash
        self.partitions: list[RVZPartition] = []
        for i in range(n_part):
            p = parts_raw[i * part_t_size : (i + 1) * part_t_size]
            pd0 = PartDataSegment(*struct.unpack(">IIII", p[16:32]))
            pd1 = PartDataSegment(*struct.unpack(">IIII", p[32:48]))
            self.partitions.append(RVZPartition(index=i, pd0=pd0, pd1=pd1))

        # Lê e descomprime tabela rvz_group_t (12 bytes por entrada)
        self._fp.seek(group_off)
        groups_compressed = self._fp.read(group_size)
        groups_raw = self._decompress(groups_compressed)
        if len(groups_raw) != n_groups * 12:
            raise ValueError(
                f"Tamanho inesperado da tabela de grupos: {len(groups_raw)} vs {n_groups * 12}"
            )
        self._groups_raw = groups_raw

    def _decompress(self, data: bytes) -> bytes:
        if self.compression == 0:  # NONE
            return data
        if self.compression == 5:  # ZSTD
            return zstd.decompress(data)
        raise NotImplementedError(f"Método de compressão RVZ não suportado: {self.compression}")

    def _read_part_group(self, group_index: int, n_sectors_in_group: int) -> bytes:
        """Lê e decodifica um grupo de dados já descriptografado de uma partição Wii."""
        cache_key = (group_index, n_sectors_in_group)
        cached = self._group_cache.get(cache_key)
        if cached is not None:
            return cached

        expected_payload = n_sectors_in_group * SECTOR_PAYLOAD_SIZE
        data_off_div4, data_size_raw, rvz_packed_size = struct.unpack_from(
            ">III", self._groups_raw, group_index * 12
        )
        is_compressed = bool(data_size_raw & 0x80000000)
        data_size = data_size_raw & 0x7FFFFFFF

        if data_size == 0:
            result = b"\x00" * expected_payload
        else:
            self._fp.seek(data_off_div4 * 4)
            raw = self._fp.read(data_size)
            dec = self._decompress(raw) if is_compressed else raw

            # Pula listas de exceção de hash no início do grupo de partição Wii.
            # Há uma lista por bloco de 64 setores (2 MiB); para chunk_size <= 2 MiB, há exatamente 1.
            n_exc_lists = max(1, (n_sectors_in_group + 63) // 64)
            pos = 0
            for _ in range(n_exc_lists):
                n_exc = struct.unpack_from(">H", dec, pos)[0]
                pos += 2 + n_exc * 22
            # Em WIA/RVZ, quando há exceções ou alinhamento, rvz_packed_size indica
            # exatamente o tamanho do stream rvz_packed no final do buffer descomprimido.
            if rvz_packed_size > 0:
                if len(dec) - pos != rvz_packed_size:
                    # Verifica alinhamento a 4 bytes da lista de exceções
                    aligned_pos = (pos + 3) & ~3
                    if len(dec) - aligned_pos == rvz_packed_size:
                        pos = aligned_pos
                    else:
                        raise ValueError(
                            f"Desalinhamento no grupo {group_index}: len(dec)={len(dec)}, "
                            f"pos={pos}, rvz_packed_size={rvz_packed_size}"
                        )
                result = unpack_rvz_packed(dec[pos:], expected_payload)
            else:
                if len(dec) - pos != expected_payload:
                    aligned_pos = (pos + 3) & ~3
                    if len(dec) - aligned_pos == expected_payload:
                        pos = aligned_pos
                result = dec[pos : pos + expected_payload]

        # Mantém cache enxuto (máx. 16 grupos = ~2 MB em RAM)
        if len(self._group_cache) >= 16:
            self._group_cache.clear()
        self._group_cache[cache_key] = result
        return result

    def read_partition_bytes(self, part: RVZPartition, offset: int, length: int) -> bytes:
        """Lê `length` bytes a partir do deslocamento lógico `offset` dentro da partição Wii."""
        if length <= 0:
            return b""

        # O início lógico (offset 0) da partição corresponde a pd0.first_sector.
        base_sector = part.pd0.first_sector
        out = bytearray()
        remaining = length
        cur_off = offset

        segments = [part.pd0, part.pd1]
        while remaining > 0:
            rel_sector = cur_off // SECTOR_PAYLOAD_SIZE
            in_sector_off = cur_off % SECTOR_PAYLOAD_SIZE
            abs_sector = base_sector + rel_sector

            # Localiza qual segmento (pd0 ou pd1) contém abs_sector
            seg: PartDataSegment | None = None
            for candidate in segments:
                if candidate.first_sector <= abs_sector < candidate.first_sector + candidate.n_sectors:
                    seg = candidate
                    break

            if seg is None:
                # Região fora dos segmentos mapeados (padding zero)
                step = min(remaining, SECTOR_PAYLOAD_SIZE - in_sector_off)
                out.extend(b"\x00" * step)
                cur_off += step
                remaining -= step
                continue

            seg_sector_idx = abs_sector - seg.first_sector
            grp_rel = seg_sector_idx // self.sectors_per_group
            sector_in_grp = seg_sector_idx % self.sectors_per_group
            sectors_this_grp = min(
                self.sectors_per_group,
                seg.n_sectors - grp_rel * self.sectors_per_group,
            )

            grp_bytes = self._read_part_group(seg.group_index + grp_rel, sectors_this_grp)
            grp_byte_off = sector_in_grp * SECTOR_PAYLOAD_SIZE + in_sector_off
            avail = len(grp_bytes) - grp_byte_off
            take = min(remaining, avail)
            out.extend(grp_bytes[grp_byte_off : grp_byte_off + take])
            cur_off += take
            remaining -= take

        return bytes(out)

    def find_game_partition(self) -> RVZPartition:
        """Localiza a partição de dados do jogo (contendo boot.bin com magic Wii 0x5D1C9EA3)."""
        # Preferimos a partição maior (Partição 1 em discos padrão Wii: 0=Update, 1=Data)
        for part in reversed(self.partitions):
            boot = self.read_partition_bytes(part, 0, 0x440)
            wii_magic = struct.unpack_from(">I", boot, 0x18)[0]
            if wii_magic == 0x5D1C9EA3:
                return part
        raise ValueError("Nenhuma partição de dados Wii válida encontrada no RVZ.")

    def parse_partition_filesystem(
        self, part: RVZPartition
    ) -> tuple[dict[str, Any], list[WiiFSTEntry]]:
        """Lê boot.bin, calcula o tamanho de main.dol e analisa toda a árvore FST do Wii."""
        boot = self.read_partition_bytes(part, 0, 0x440)
        game_id = boot[:6].decode("ascii", errors="replace")
        title = boot[0x20:0x60].split(b"\x00", 1)[0].decode("cp1252", errors="replace")
        # No Wii, os offsets de DOL e FST em boot.bin (0x420 e 0x424) são multiplicados por 4!
        dol_offset = struct.unpack_from(">I", boot, 0x420)[0] << 2
        fst_offset = struct.unpack_from(">I", boot, 0x424)[0] << 2
        fst_size = struct.unpack_from(">I", boot, 0x428)[0] << 2

        # Calcula tamanho exato de main.dol lendo seu cabeçalho de 0x100 bytes
        dol_hdr = self.read_partition_bytes(part, dol_offset, 0x100)
        sec_offsets = struct.unpack_from(">18I", dol_hdr, 0x00)
        sec_sizes = struct.unpack_from(">18I", dol_hdr, 0x90)
        dol_size = 0x100
        for off, sz in zip(sec_offsets, sec_sizes):
            if sz > 0 and off + sz > dol_size:
                dol_size = off + sz

        # Lê e analisa FST (File System Table)
        fst = self.read_partition_bytes(part, fst_offset, fst_size)
        root_flags = fst[0]
        if root_flags != 1:
            raise ValueError(f"Raiz FST inesperada: flags={root_flags}")
        total_entries = struct.unpack_from(">I", fst, 8)[0]
        str_table_off = total_entries * 12

        def read_cstr(name_off: int) -> str:
            start = str_table_off + name_off
            end = fst.find(b"\x00", start)
            if end == -1:
                end = len(fst)
            return fst[start:end].decode("cp1252", errors="replace")

        files: list[WiiFSTEntry] = []
        # Pilha de diretórios: (nome_dir, next_index_exclusivo)
        dir_stack: list[tuple[str, int]] = []

        for idx in range(1, total_entries):
            while dir_stack and idx >= dir_stack[-1][1]:
                dir_stack.pop()

            e_off = idx * 12
            flags = fst[e_off]
            name_off = (fst[e_off + 1] << 16) | (fst[e_off + 2] << 8) | fst[e_off + 3]
            val1, val2 = struct.unpack_from(">II", fst, e_off + 4)
            name = read_cstr(name_off)

            if flags == 1:
                dir_stack.append((name, val2))
            elif flags == 0:
                prefix = "/".join(d[0] for d in dir_stack)
                rel_path = f"{prefix}/{name}" if prefix else name
                # No Wii, offset de arquivo na FST também é armazenado deslocado >> 2 (multiplicar por 4)
                files.append(
                    WiiFSTEntry(
                        relative_path=rel_path,
                        partition_offset=val1 << 2,
                        size=val2,
                    )
                )

        sys_info = {
            "partition_index": part.index,
            "game_id": game_id,
            "disc_title": title,
            "dol_offset": dol_offset,
            "dol_size": dol_size,
            "fst_offset": fst_offset,
            "fst_size": fst_size,
            "fst_total_entries": total_entries,
        }
        return sys_info, files


def build_markdown_report(report: dict[str, Any]) -> str:
    rvz = report["rvz_header"]
    sys_info = report["game_partition"]
    lines: list[str] = [
        f"# Inventário Real da Imagem Wii (RVZ) — {sys_info['disc_title']} (`{sys_info['game_id']}`)",
        "",
        f"- **Data da análise:** {report['generated_at']}",
        f"- **Arquivo RVZ:** `{rvz['file']}` ({format_size(rvz['wia_file_size'])})",
        f"- **Tamanho lógico ISO:** {format_size(rvz['iso_file_size'])}",
        f"- **Integridade SHA-1 RVZ:** Cabeçalho=`{rvz['head_hash_ok']}`, Disco=`{rvz['disc_hash_ok']}`, Partições=`{rvz['part_hash_ok']}`",
        f"- **Compressão:** Método `{rvz['compression']}` (Zstandard), nível `{rvz['compr_level']}`, chunk `{hex(rvz['chunk_size'])}`",
        f"- **Executável principal (`sys/main.dol`):** offset `{hex(sys_info['dol_offset'])}`, tamanho `{format_size(sys_info['dol_size'])}` ({sys_info['dol_size']:,} bytes)",
        f"- **Tabela FST (`sys/fst.bin`):** offset `{hex(sys_info['fst_offset'])}`, tamanho `{format_size(sys_info['fst_size'])}`, `{sys_info['fst_total_entries']}` entradas",
        f"- **Total de arquivos de jogo:** {report['total_files']} ({format_size(report['total_bytes'])})",
        "",
        "## 1. Resumo por Extensão",
        "",
        "| Extensão | Quantidade | Tamanho Total |",
        "| :--- | ---: | ---: |",
    ]
    for ext, info in report["summary_by_extension"].items():
        lines.append(f"| `{ext}` | {info['count']} | {format_size(info['bytes'])} |")

    lines.extend(
        [
            "",
            "## 2. Assinaturas Binárias (Magic Bytes) Encontradas",
            "",
            "| Assinatura Detectada | Quantidade |",
            "| :--- | ---: |",
        ]
    )
    for sig, count in report["summary_by_signature"].items():
        lines.append(f"| {sig} | {count} |")

    lines.extend(
        [
            "",
            "## 3. Estrutura de Pastas de Topo",
            "",
            "| Diretório | Arquivos | Tamanho Total |",
            "| :--- | ---: | ---: |",
        ]
    )
    for folder, info in report["summary_by_top_dir"].items():
        lines.append(f"| `{folder}` | {info['count']} | {format_size(info['bytes'])} |")

    lines.extend(
        [
            "",
            "## 4. Top 30 Maiores Arquivos do Jogo",
            "",
            "| Arquivo | Tamanho | Assinatura | Primeiros 16 Bytes (Hex) |",
            "| :--- | ---: | :--- | :--- |",
        ]
    )
    largest = sorted(report["files"], key=lambda x: x["size_bytes"], reverse=True)[:30]
    for item in largest:
        lines.append(
            f"| `{item['relative_path']}` | {format_size(item['size_bytes'])} | "
            f"{item['signature']} | `{item['header_hex_16']}` |"
        )

    lines.extend(
        [
            "",
            "## 5. Lista Completa dos Primeiros 60 Arquivos (Ordem Alfabética)",
            "",
            "| Arquivo | Tamanho | Assinatura |",
            "| :--- | ---: | :--- |",
        ]
    )
    for item in report["files"][:60]:
        lines.append(f"| `{item['relative_path']}` | {format_size(item['size_bytes'])} | {item['signature']} |")

    return "\n".join(lines) + "\n"


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Inspetor e extrator somente-leitura para imagens Wii RVZ (Rio 2011)."
    )
    parser.add_argument("--input", required=True, type=Path, help="Caminho para o arquivo .rvz.")
    parser.add_argument(
        "--report-dir",
        type=Path,
        default=None,
        help="Pasta onde salvar os relatórios inventory_wii_rvz.json e .md.",
    )
    parser.add_argument(
        "--extract",
        type=Path,
        default=None,
        help="Se informado, extrai arquivos selecionados da partição do jogo para esta pasta.",
    )
    parser.add_argument(
        "--extract-sys",
        action="store_true",
        help="Inclui sys/boot.bin, sys/main.dol e sys/fst.bin na extração.",
    )
    parser.add_argument(
        "--filter",
        type=str,
        default="*",
        help="Filtro glob (ex.: '*Filelist*', '*.edb', '*.sfx') aplicado quando --extract é usado.",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    rvz_path = args.input.resolve()
    if not rvz_path.exists():
        print(f"[ERRO] Arquivo RVZ não encontrado: {rvz_path}")
        return 1

    with RVZReader(rvz_path) as reader:
        part = reader.find_game_partition()
        sys_info, fst_files = reader.parse_partition_filesystem(part)

        print(
            f"[OK] RVZ válido: {sys_info['disc_title']} ({sys_info['game_id']}) | "
            f"SHA-1 OK={reader.head_hash_ok and reader.disc_hash_ok and reader.part_hash_ok}"
        )
        print(
            f"[OK] Partição {part.index}: main.dol={format_size(sys_info['dol_size'])}, "
            f"arquivos FST={len(fst_files)}"
        )

        ext_stats: dict[str, dict[str, int]] = collections.defaultdict(
            lambda: {"count": 0, "bytes": 0}
        )
        top_dir_stats: dict[str, dict[str, int]] = collections.defaultdict(
            lambda: {"count": 0, "bytes": 0}
        )
        sig_stats: collections.Counter[str] = collections.Counter()
        file_entries: list[dict[str, Any]] = []
        total_bytes = 0

        for entry in fst_files:
            header = reader.read_partition_bytes(part, entry.partition_offset, min(32, entry.size))
            sig = identify_signature(header)
            ext = Path(entry.relative_path).suffix.lower() or "(sem extensão)"
            top_dir = entry.relative_path.split("/", 1)[0] if "/" in entry.relative_path else "(raiz)"

            ext_stats[ext]["count"] += 1
            ext_stats[ext]["bytes"] += entry.size
            top_dir_stats[top_dir]["count"] += 1
            top_dir_stats[top_dir]["bytes"] += entry.size
            sig_stats[sig] += 1
            total_bytes += entry.size

            file_entries.append(
                {
                    "relative_path": entry.relative_path,
                    "partition_offset": entry.partition_offset,
                    "size_bytes": entry.size,
                    "extension": ext,
                    "header_hex_16": header[:16].hex(" "),
                    "header_ascii_16": "".join(
                        chr(b) if 32 <= b <= 126 else "." for b in header[:16]
                    ),
                    "signature": sig,
                }
            )

        file_entries.sort(key=lambda x: x["relative_path"])

        report: dict[str, Any] = {
            "generated_at": datetime.datetime.now().isoformat(timespec="seconds"),
            "rvz_header": {
                "file": str(rvz_path),
                "version": hex(reader.version),
                "iso_file_size": reader.iso_file_size,
                "wia_file_size": reader.wia_file_size,
                "compression": reader.compression,
                "compr_level": reader.compr_level,
                "chunk_size": reader.chunk_size,
                "n_part": reader.n_part,
                "n_groups": reader.n_groups,
                "head_hash_ok": reader.head_hash_ok,
                "disc_hash_ok": reader.disc_hash_ok,
                "part_hash_ok": reader.part_hash_ok,
            },
            "game_partition": sys_info,
            "total_files": len(file_entries),
            "total_bytes": total_bytes,
            "summary_by_extension": dict(
                sorted(ext_stats.items(), key=lambda kv: kv[1]["bytes"], reverse=True)
            ),
            "summary_by_top_dir": dict(
                sorted(top_dir_stats.items(), key=lambda kv: kv[1]["bytes"], reverse=True)
            ),
            "summary_by_signature": dict(sig_stats.most_common()),
            "files": file_entries,
        }

        if args.report_dir is not None:
            args.report_dir.mkdir(parents=True, exist_ok=True)
            json_path = args.report_dir / "inventory_wii_rvz.json"
            md_path = args.report_dir / "inventory_wii_rvz.md"
            json_path.write_text(
                json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8"
            )
            md_path.write_text(build_markdown_report(report), encoding="utf-8")
            print(f"[OK] Relatório JSON salvo em: {json_path}")
            print(f"[OK] Relatório Markdown salvo em: {md_path}")

        if args.extract is not None:
            out_root = args.extract.resolve()
            if args.extract_sys:
                sys_dir = out_root / "sys"
                sys_dir.mkdir(parents=True, exist_ok=True)
                (sys_dir / "boot.bin").write_bytes(reader.read_partition_bytes(part, 0, 0x440))
                (sys_dir / "main.dol").write_bytes(
                    reader.read_partition_bytes(part, sys_info["dol_offset"], sys_info["dol_size"])
                )
                (sys_dir / "fst.bin").write_bytes(
                    reader.read_partition_bytes(part, sys_info["fst_offset"], sys_info["fst_size"])
                )
                print(f"[OK] Arquivos de sistema extraídos em: {sys_dir}")

            extracted_count = 0
            extracted_bytes = 0
            files_root = out_root / "files"
            for entry in fst_files:
                if not fnmatch.fnmatch(entry.relative_path.lower(), args.filter.lower()):
                    continue
                dest = files_root / entry.relative_path
                dest.parent.mkdir(parents=True, exist_ok=True)
                data = reader.read_partition_bytes(part, entry.partition_offset, entry.size)
                dest.write_bytes(data)
                extracted_count += 1
                extracted_bytes += entry.size
            print(
                f"[OK] Extraídos {extracted_count} arquivos ({format_size(extracted_bytes)}) "
                f"com filtro '{args.filter}' em: {files_root}"
            )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
