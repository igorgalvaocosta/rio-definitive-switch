#!/usr/bin/env python3
"""
Rio Definitive Edition — Ferramenta 01: Inspetor Somente-Leitura de Arquivos do Jogo.

Objetivo:
  Varrer recursivamente uma pasta contendo cópias legais dos arquivos extraídos de
  Rio (2011) (Wii, Xbox 360 ou PS3), sem alterar nenhum arquivo, e gerar:
    1. Relatório legível em Markdown (resumo por extensão, assinaturas/magic bytes e maiores arquivos).
    2. Inventário completo em JSON (caminho relativo, tamanho, magic bytes e SHA-256 opcional).

Uso (PowerShell no Windows):
  python tools/01_inspect_rio_files.py --platform wii --input "work/extracted/wii" --output "work/reports"
"""

from __future__ import annotations

import argparse
import collections
import datetime
import hashlib
import json
import os
from pathlib import Path
from typing import Any


KNOWN_SIGNATURES: list[tuple[bytes, str]] = [
    (b"GEOM", "Eurocom EngineX Geometry / EDB (Little-Endian)"),
    (b"MOEG", "Eurocom EngineX Geometry / EDB (Big-Endian)"),
    (b"MUSX", "Eurocom Audio Container (MUSX)"),
    (b"XSUM", "Eurocom Audio Container (MUSX Invertido)"),
    (b"RVZ\x01", "Dolphin RVZ Disc Image v1"),
    (b"WIA\x01", "WIA Disc Image v1"),
    (b"BIKi", "RAD Video Tools — Bink Video v1 (.bik)"),
    (b"KB2i", "RAD Video Tools — Bink Video v2 (.bk2)"),
    (b"THP\x00", "Nintendo GameCube/Wii THP Video (.thp)"),
    (b"XEX2", "Xbox 360 Executable (XEX2)"),
    (b"SCE\x00", "PlayStation 3 Signed ELF (SELF)"),
    (b"\x7fELF", "ELF Executable"),
    (b"RIFF", "RIFF Container (WAV / AVI / XMA)"),
    (b"OggS", "Ogg Container (Vorbis / Opus)"),
    (b"DDS ", "DirectDraw Surface Texture (DDS)"),
    (b"\x89PNG", "PNG Image"),
    (b"PK\x03\x04", "ZIP Archive"),
    (b"\x28\xb5\x2f\xfd", "Zstandard Compressed Frame (.zst)"),
    (b"\x78\x9c", "Zlib Compressed Stream (default)"),
    (b"\x78\xda", "Zlib Compressed Stream (best)"),
    (b"\x1f\x8b", "Gzip Compressed Stream"),
]


def identify_signature(header: bytes) -> str:
    """Compara os primeiros bytes do arquivo com assinaturas conhecidas."""
    if not header:
        return "Arquivo vazio"
    for sig, label in KNOWN_SIGNATURES:
        if header.startswith(sig):
            return label
    first4 = header[:4]
    if len(first4) == 4 and all(32 <= b <= 126 for b in first4):
        return f"FourCC desconhecido: '{first4.decode('ascii')}'"
    return f"Desconhecido (hex: {header[:8].hex(' ')})"


def compute_sha256(path: Path, chunk_size: int = 1024 * 1024) -> str:
    """Calcula o SHA-256 de um arquivo em modo somente leitura."""
    digest = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(chunk_size)
            if not chunk:
                break
            digest.update(chunk)
    return digest.hexdigest()


def format_size(num_bytes: int) -> str:
    """Formata tamanhos em bytes de forma legível."""
    value = float(num_bytes)
    for unit in ("B", "KB", "MB", "GB"):
        if value < 1024.0 or unit == "GB":
            return f"{value:.2f} {unit}"
        value /= 1024.0
    return f"{num_bytes} B"


def inspect_directory(
    input_dir: Path,
    platform: str,
    hash_limit_mb: float,
    compute_all_hashes: bool,
) -> dict[str, Any]:
    """Percorre o diretório de entrada em modo somente leitura e coleta metadados."""
    entries: list[dict[str, Any]] = []
    ext_stats: dict[str, dict[str, int]] = collections.defaultdict(
        lambda: {"count": 0, "bytes": 0}
    )
    sig_stats: collections.Counter[str] = collections.Counter()
    hash_limit_bytes = int(hash_limit_mb * 1024 * 1024)

    total_bytes = 0
    errors: list[dict[str, str]] = []

    for root, _, files in os.walk(input_dir):
        for filename in sorted(files):
            full_path = Path(root) / filename
            rel_path = full_path.relative_to(input_dir).as_posix()
            ext = full_path.suffix.lower() if full_path.suffix else "(sem extensão)"

            try:
                stat = full_path.stat()
                size = stat.st_size
                total_bytes += size

                with full_path.open("rb") as f:
                    header = f.read(32)

                signature = identify_signature(header)
                sha256 = None
                if compute_all_hashes or size <= hash_limit_bytes:
                    sha256 = compute_sha256(full_path)

                ext_stats[ext]["count"] += 1
                ext_stats[ext]["bytes"] += size
                sig_stats[signature] += 1

                entries.append(
                    {
                        "relative_path": rel_path,
                        "extension": ext,
                        "size_bytes": size,
                        "header_hex_16": header[:16].hex(" "),
                        "header_ascii_16": "".join(
                            chr(b) if 32 <= b <= 126 else "." for b in header[:16]
                        ),
                        "signature": signature,
                        "sha256": sha256,
                    }
                )
            except OSError as exc:
                errors.append({"relative_path": rel_path, "error": str(exc)})

    entries.sort(key=lambda item: item["relative_path"])

    return {
        "metadata": {
            "platform": platform,
            "input_dir": str(input_dir),
            "generated_at": datetime.datetime.now().isoformat(timespec="seconds"),
            "total_files": len(entries),
            "total_bytes": total_bytes,
            "errors_count": len(errors),
        },
        "summary_by_extension": dict(
            sorted(ext_stats.items(), key=lambda kv: kv[1]["bytes"], reverse=True)
        ),
        "summary_by_signature": dict(sig_stats.most_common()),
        "errors": errors,
        "files": entries,
    }


def build_markdown_report(report: dict[str, Any]) -> str:
    """Gera um relatório Markdown legível a partir dos dados coletados."""
    meta = report["metadata"]
    lines: list[str] = [
        f"# Inventário Técnico — Rio (2011) [{meta['platform'].upper()}]",
        "",
        f"- **Data da análise:** {meta['generated_at']}",
        f"- **Diretório analisado:** `{meta['input_dir']}`",
        f"- **Total de arquivos:** {meta['total_files']}",
        f"- **Tamanho total:** {format_size(meta['total_bytes'])} ({meta['total_bytes']:,} bytes)",
        f"- **Erros de leitura:** {meta['errors_count']}",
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
            "| Assinatura Detectada | Quantidade de Arquivos |",
            "| :--- | ---: |",
        ]
    )

    for sig, count in report["summary_by_signature"].items():
        lines.append(f"| {sig} | {count} |")

    lines.extend(
        [
            "",
            "## 3. Top 25 Maiores Arquivos",
            "",
            "| Arquivo | Tamanho | Assinatura | Primeiros 16 Bytes (Hex) |",
            "| :--- | ---: | :--- | :--- |",
        ]
    )

    largest = sorted(report["files"], key=lambda x: x["size_bytes"], reverse=True)[:25]
    for item in largest:
        lines.append(
            f"| `{item['relative_path']}` | {format_size(item['size_bytes'])} | "
            f"{item['signature']} | `{item['header_hex_16']}` |"
        )

    if report["errors"]:
        lines.extend(["", "## 4. Erros de Leitura", ""])
        for err in report["errors"]:
            lines.append(f"- `{err['relative_path']}`: {err['error']}")

    return "\n".join(lines) + "\n"


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Inspetor somente-leitura para inventário inicial de arquivos de Rio (2011)."
    )
    parser.add_argument(
        "--platform",
        required=True,
        choices=["wii", "x360", "ps3"],
        help="Plataforma de origem dos arquivos analisados.",
    )
    parser.add_argument(
        "--input",
        required=True,
        type=Path,
        help="Caminho da pasta contendo a cópia dos arquivos do jogo.",
    )
    parser.add_argument(
        "--output",
        required=True,
        type=Path,
        help="Pasta onde os relatórios (.json e .md) serão salvos.",
    )
    parser.add_argument(
        "--hash-limit-mb",
        type=float,
        default=64.0,
        help="Calcula SHA-256 automaticamente para arquivos até este limite em MB (padrão: 64 MB).",
    )
    parser.add_argument(
        "--all-hashes",
        action="store_true",
        help="Calcula SHA-256 para todos os arquivos, independente do tamanho.",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    input_dir = args.input.resolve()
    output_dir = args.output.resolve()

    if not input_dir.exists() or not input_dir.is_dir():
        print(f"[ERRO] Diretório de entrada inválido ou inexistente: {input_dir}")
        return 1

    output_dir.mkdir(parents=True, exist_ok=True)

    print(f"[INFO] Iniciando inspeção somente-leitura ({args.platform.upper()}): {input_dir}")
    report = inspect_directory(
        input_dir=input_dir,
        platform=args.platform,
        hash_limit_mb=args.hash_limit_mb,
        compute_all_hashes=args.all_hashes,
    )

    json_path = output_dir / f"inventory_{args.platform}.json"
    md_path = output_dir / f"inventory_{args.platform}.md"

    json_path.write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")
    md_path.write_text(build_markdown_report(report), encoding="utf-8")

    meta = report["metadata"]
    print(f"[OK] Arquivos analisados: {meta['total_files']} ({format_size(meta['total_bytes'])})")
    print(f"[OK] Relatório JSON salvo em: {json_path}")
    print(f"[OK] Relatório Markdown salvo em: {md_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
