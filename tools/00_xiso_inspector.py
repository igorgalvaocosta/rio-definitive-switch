#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 00b: Inspetor e Extrator Somente-Leitura de Xbox 360 ISO (XDVDFS).

Objetivo:
  Ler diretamente o sistema de arquivos aberto XDVDFS ("MICROSOFT*XBOX*MEDIA") dentro de uma
  imagem legal de Xbox 360 (.iso / XISO) sem precisar duplicar os ~7,8 GB no disco e sem
  modificar o arquivo original:
    1. Detecta automaticamente o deslocamento da partição XDVDFS (XISO=0x0, XGD2=0x0FD90000, etc.).
    2. Percorre a árvore binária completa de diretórios e arquivos.
    3. Identifica assinaturas binárias (magic bytes) de TODOS os arquivos internos.
    4. Gera relatórios em Markdown e JSON e permite extração seletiva (--extract --filter).

Uso (Windows PowerShell):
  python tools/00_xiso_inspector.py --input "work/x360_image/Rio (USA, Europe).iso" --report-dir "work/reports"
  python tools/00_xiso_inspector.py --input "work/x360_image/Rio (USA, Europe).iso" --extract "work/extracted/x360" --filter "*.bin"
"""

from __future__ import annotations

import argparse
import collections
import datetime
import fnmatch
import json
import struct
from dataclasses import dataclass
from pathlib import Path
from typing import Any, BinaryIO


SECTOR_SIZE = 0x800
XDVDFS_MAGIC = b"MICROSOFT*XBOX*MEDIA"
CANDIDATE_PART_OFFSETS = [
    0x00000000,  # XISO padrão (sem partição de vídeo)
    0x0FD90000,  # Xbox 360 Redump XGD2 padrão
    0x02080000,  # Xbox 360 XGD3
    0x18300000,  # Xbox OG Redump
]

KNOWN_SIGNATURES: list[tuple[bytes, str]] = [
    (b"GEOM", "Eurocom EngineXT Geometry / EDB (Big-Endian/Tag)"),
    (b"MOEG", "Eurocom EngineXT Geometry / EDB (Invertido)"),
    (b"MUSX", "Eurocom Audio Container (MUSX)"),
    (b"XEX2", "Xbox 360 Executable (XEX2)"),
    (b"XEX1", "Xbox 360 Executable (XEX1)"),
    (b"BIKi", "RAD Video Tools — Bink Video v1 (.bik)"),
    (b"KB2i", "RAD Video Tools — Bink Video v2 (.bk2)"),
    (b"RIFF", "RIFF Container (WAV / XMA / AVI)"),
    (b"DDS ", "DirectDraw Surface Texture (DDS)"),
    (b"CON ", "Xbox 360 LIVE/CON Package"),
    (b"LIVE", "Xbox 360 LIVE Package"),
    (b"PIRS", "Xbox 360 PIRS Package"),
    (b"\x89PNG", "PNG Image"),
    (b"PK\x03\x04", "ZIP Archive"),
    (b"\x78\x9c", "Zlib Compressed Stream"),
]


def identify_signature(header: bytes) -> str:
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


@dataclass(frozen=True)
class XDVDFSEntry:
    relative_path: str
    sector: int
    partition_offset: int
    size: int
    attributes: int


class XISOReader:
    """Leitor somente-leitura para imagens Xbox 360 XDVDFS / XGD2 / XISO."""

    def __init__(self, path: Path) -> None:
        self.path = path
        self.file_size = path.stat().st_size
        self._fp: BinaryIO = path.open("rb")
        self.base_offset = self._detect_base_offset()
        self._parse_volume_descriptor()

    def close(self) -> None:
        self._fp.close()

    def __enter__(self) -> XISOReader:
        return self

    def __exit__(self, *args: object) -> None:
        self.close()

    def _detect_base_offset(self) -> int:
        for base in CANDIDATE_PART_OFFSETS:
            if base + 0x10800 > self.file_size:
                continue
            self._fp.seek(base + 0x10000)
            magic = self._fp.read(20)
            if magic == XDVDFS_MAGIC:
                return base
        raise ValueError("Assinatura 'MICROSOFT*XBOX*MEDIA' (XDVDFS) não encontrada na imagem.")

    def _parse_volume_descriptor(self) -> None:
        self._fp.seek(self.base_offset + 0x10000)
        vd = self._fp.read(SECTOR_SIZE)
        if vd[:20] != XDVDFS_MAGIC or vd[0x7EC:0x800] != XDVDFS_MAGIC:
            raise ValueError("Descritor de volume XDVDFS inválido (magic de início/fim não bate).")
        self.root_sector, self.root_size = struct.unpack_from("<II", vd, 0x14)
        self.creation_filetime = struct.unpack_from("<Q", vd, 0x1C)[0]

    def read_bytes(self, partition_offset: int, length: int) -> bytes:
        if length <= 0:
            return b""
        self._fp.seek(self.base_offset + partition_offset)
        return self._fp.read(length)

    def list_files(self) -> list[XDVDFSEntry]:
        files: list[XDVDFSEntry] = []
        self._walk_dir(self.root_sector, self.root_size, "", files)
        files.sort(key=lambda e: e.relative_path.lower())
        return files

    def _walk_dir(
        self,
        dir_sector: int,
        dir_size: int,
        prefix: str,
        out_files: list[XDVDFSEntry],
    ) -> None:
        if dir_size == 0 or dir_sector == 0:
            return
        table = self.read_bytes(dir_sector * SECTOR_SIZE, dir_size)
        visited: set[int] = set()
        stack: list[int] = [0]

        while stack:
            off = stack.pop()
            if off in visited or off + 14 > len(table):
                continue
            visited.add(off)

            left_u16, right_u16, sector, size, attrs, name_len = struct.unpack_from(
                "<HHIIBB", table, off
            )
            if left_u16 == 0xFFFF and right_u16 == 0xFFFF:
                continue

            name_bytes = table[off + 14 : off + 14 + name_len]
            name = name_bytes.decode("cp1252", errors="replace")
            rel_path = f"{prefix}/{name}" if prefix else name

            if right_u16 != 0 and right_u16 != 0xFFFF:
                stack.append(right_u16 * 4)
            if left_u16 != 0 and left_u16 != 0xFFFF:
                stack.append(left_u16 * 4)

            is_dir = bool(attrs & 0x10)
            if is_dir:
                self._walk_dir(sector, size, rel_path, out_files)
            else:
                out_files.append(
                    XDVDFSEntry(
                        relative_path=rel_path,
                        sector=sector,
                        partition_offset=sector * SECTOR_SIZE,
                        size=size,
                        attributes=attrs,
                    )
                )


def build_markdown_report(report: dict[str, Any]) -> str:
    meta = report["iso_header"]
    lines: list[str] = [
        "# Inventário Real da Imagem Xbox 360 (XDVDFS) — Rio (USA, Europe)",
        "",
        f"- **Data da análise:** {report['generated_at']}",
        f"- **Arquivo ISO:** `{meta['file']}` ({format_size(meta['file_size'])})",
        f"- **Offset da partição XDVDFS:** `{meta['base_offset_hex']}` (XGD2 padrão)",
        f"- **Setor raiz:** `{meta['root_sector']}` (tamanho `{meta['root_size']}` bytes)",
        f"- **Total de arquivos:** {report['total_files']} ({format_size(report['total_bytes'])})",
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
    for sig, cnt in report["summary_by_signature"].items():
        lines.append(f"| {sig} | {cnt} |")

    lines.extend(
        [
            "",
            "## 3. Lista Completa de Arquivos (Ordenados por Tamanho Decrescente)",
            "",
            "| Arquivo | Tamanho | Offset Partição | Assinatura | Primeiros 16 Bytes (Hex) |",
            "| :--- | ---: | :--- | :--- | :--- |",
        ]
    )
    for item in sorted(report["files"], key=lambda x: x["size_bytes"], reverse=True):
        lines.append(
            f"| `{item['relative_path']}` | {format_size(item['size_bytes'])} | "
            f"`0x{item['partition_offset']:08X}` | {item['signature']} | `{item['header_hex_16']}` |"
        )
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Inspetor e extrator somente-leitura para imagens Xbox 360 XDVDFS."
    )
    parser.add_argument("--input", required=True, type=Path, help="Caminho para o arquivo .iso.")
    parser.add_argument("--report-dir", type=Path, default=None, help="Pasta para salvar relatórios.")
    parser.add_argument("--extract", type=Path, default=None, help="Pasta para extração seletiva.")
    parser.add_argument(
        "--filter",
        type=str,
        default="*",
        help="Filtro glob (ex.: '*.bin', 'default.xex') quando --extract for usado.",
    )
    args = parser.parse_args()

    iso_path = args.input.resolve()
    if not iso_path.exists():
        print(f"[ERRO] Arquivo ISO não encontrado: {iso_path}")
        return 1

    with XISOReader(iso_path) as reader:
        entries = reader.list_files()
        ext_stats: dict[str, dict[str, int]] = collections.defaultdict(
            lambda: {"count": 0, "bytes": 0}
        )
        sig_stats: collections.Counter[str] = collections.Counter()
        file_items: list[dict[str, Any]] = []
        total_bytes = 0

        for e in entries:
            hdr = reader.read_bytes(e.partition_offset, min(32, e.size))
            sig = identify_signature(hdr)
            ext = Path(e.relative_path).suffix.lower() or "(sem extensão)"
            ext_stats[ext]["count"] += 1
            ext_stats[ext]["bytes"] += e.size
            sig_stats[sig] += 1
            total_bytes += e.size
            file_items.append(
                {
                    "relative_path": e.relative_path,
                    "sector": e.sector,
                    "partition_offset": e.partition_offset,
                    "size_bytes": e.size,
                    "extension": ext,
                    "header_hex_16": hdr[:16].hex(" "),
                    "header_ascii_16": "".join(
                        chr(b) if 32 <= b <= 126 else "." for b in hdr[:16]
                    ),
                    "signature": sig,
                }
            )

        print(
            f"[OK] XDVDFS válido (base=0x{reader.base_offset:X}): "
            f"{len(file_items)} arquivo(s), total={format_size(total_bytes)}"
        )

        report = {
            "generated_at": datetime.datetime.now().isoformat(timespec="seconds"),
            "iso_header": {
                "file": str(iso_path),
                "file_size": reader.file_size,
                "base_offset": reader.base_offset,
                "base_offset_hex": f"0x{reader.base_offset:08X}",
                "root_sector": reader.root_sector,
                "root_size": reader.root_size,
            },
            "total_files": len(file_items),
            "total_bytes": total_bytes,
            "summary_by_extension": dict(
                sorted(ext_stats.items(), key=lambda kv: kv[1]["bytes"], reverse=True)
            ),
            "summary_by_signature": dict(sig_stats.most_common()),
            "files": file_items,
        }

        if args.report_dir is not None:
            args.report_dir.mkdir(parents=True, exist_ok=True)
            (args.report_dir / "inventory_x360_iso.json").write_text(
                json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8"
            )
            (args.report_dir / "inventory_x360_iso.md").write_text(
                build_markdown_report(report), encoding="utf-8"
            )
            print(f"[OK] Relatórios salvos em: {args.report_dir / 'inventory_x360_iso.md'}")

        if args.extract is not None:
            out_root = args.extract.resolve()
            extracted = 0
            ext_bytes = 0
            for e in entries:
                if not fnmatch.fnmatch(e.relative_path.lower(), args.filter.lower()):
                    continue
                dest = out_root / e.relative_path
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(reader.read_bytes(e.partition_offset, e.size))
                extracted += 1
                ext_bytes += e.size
            print(
                f"[OK] Extraídos {extracted} arquivo(s) ({format_size(ext_bytes)}) "
                f"com filtro '{args.filter}' em: {out_root}"
            )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
