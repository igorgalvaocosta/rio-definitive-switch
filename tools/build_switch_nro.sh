#!/usr/bin/env bash
set -euo pipefail

# Rio Definitive Edition — Script de build ARM64 (.nro) para Nintendo Switch
# Executa dentro do MSYS2 com devkitPro instalado (/opt/devkitpro).
# Copia engine/ para /tmp/rio_switch_build para evitar problemas do GNU Make com espacos no caminho.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
STAGE_DIR="/tmp/rio_switch_build"
OUT_DIR="$REPO_ROOT/dist/switch/rio_definitive"

export DEVKITPRO=/opt/devkitpro
export DEVKITA64=/opt/devkitpro/devkitA64
export PATH="$DEVKITPRO/tools/bin:$DEVKITA64/bin:$PATH"

echo "=== [1/3] Preparando staging sem espacos em $STAGE_DIR ==="
rm -rf "$STAGE_DIR"
mkdir -p "$STAGE_DIR"
cp -r "$REPO_ROOT/engine/." "$STAGE_DIR/"

echo "=== [2/3] Compilando rio_definitive.nro (ARM64 Cortex-A57 / libnx + Mesa OpenGL 3.3) ==="
cd "$STAGE_DIR"
make -f Makefile.switch -j"$(nproc)"

echo "=== [3/3] Copiando executavel .nro para dist/switch/rio_definitive/ ==="
mkdir -p "$OUT_DIR"
cp "$STAGE_DIR/rio_definitive.nro" "$OUT_DIR/rio_definitive.nro"
ls -lh "$OUT_DIR/rio_definitive.nro"
echo "=== BUILD NINTENDO SWITCH (.nro) CONCLUIDO COM SUCESSO ==="
