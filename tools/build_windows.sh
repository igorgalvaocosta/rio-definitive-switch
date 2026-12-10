#!/usr/bin/env bash
set -euo pipefail

# Rio Definitive Edition — Script de build nativo Windows x64 (UCRT64 GCC + SDL2 + OpenGL 3.3)
# Gera dist/windows/rio_definitive.exe + DLLs necessarias (pronto para duplo-clique no Windows!).

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
OUT_DIR="$REPO_ROOT/dist/windows"

export PATH="/ucrt64/bin:$PATH"

echo "=== [1/2] Compilando rio_definitive.exe (Windows x64 / OpenGL 3.3 Core) ==="
mkdir -p "$OUT_DIR"

g++ -std=c++17 -O2 -Wall \
    -I"$REPO_ROOT/engine/core" \
    -I"$REPO_ROOT/engine/renderer" \
    -I"$REPO_ROOT/engine/game" \
    -I/ucrt64/include \
    "$REPO_ROOT/engine/renderer/gl_renderer.cpp" \
    "$REPO_ROOT/engine/game/viewer_scene.cpp" \
    "$REPO_ROOT/engine/platform/windows/main_windows.cpp" \
    -L/ucrt64/lib -lSDL2 -lopengl32 \
    -static-libgcc -static-libstdc++ \
    -o "$OUT_DIR/rio_definitive.exe"

echo "=== [2/2] Copiando DLLs runtime (SDL2/SDL3/iconv/winpthread) para execucao standalone ==="
for dll in SDL2.dll SDL3.dll libiconv-2.dll libwinpthread-1.dll; do
    if [ -f "/ucrt64/bin/$dll" ]; then
        cp -f "/ucrt64/bin/$dll" "$OUT_DIR/$dll"
    fi
done

echo "--- DLLs importadas por rio_definitive.exe ---"
objdump -p "$OUT_DIR/rio_definitive.exe" | grep "DLL Name:" || true
echo "--- DLLs importadas por SDL3.dll ---"
objdump -p "$OUT_DIR/SDL3.dll" | grep "DLL Name:" || true

ls -lh "$OUT_DIR"
echo "=== BUILD WINDOWS x64 CONCLUIDO COM SUCESSO ==="
