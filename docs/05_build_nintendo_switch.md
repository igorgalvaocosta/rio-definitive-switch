# Fase 3A — Build Nativo ARM64 para Nintendo Switch (`rio_definitive.nro`)

> **Marco alcançado:** Primeiro executável nativo ARM64 (`.nro`) de **Rio Definitive Edition** compilado com **devkitPro (`devkitA64` GCC 16.1.0 + `libnx 4.12.0` + `switch-mesa 20.1.0` + `switch-glad`)**, carregando em tempo real os **8 personagens principais 3D HD** extraídos da versão Xbox 360.

---

## 1. Arquitetura do Engine Nativo (`engine/`)

| Módulo | Caminho | Responsabilidade |
|---|---|---|
| Matemática 3D | `engine/core/math3d.hpp` | `Vec3`, `Mat4` (column-major OpenGL, `perspective`, `look_at`, `translate`, `scale`, `rotate_y`) |
| Formatos Binários | `engine/core/asset_formats.hpp` | Loader ARM64 Little-Endian de `.rmdl` (Rio Model v1, 32 B/vértice) e `.rtex` (Rio Texture v1, RGBA8) |
| Renderizador OpenGL | `engine/renderer/gl_renderer.{hpp,cpp}` | Shaders GLSL `#version 330 core` (iluminação tropical key + fill + rim light, alpha cutout para penas, gradiente de céu, pedestal) |
| Cena / Câmera | `engine/game/viewer_scene.{hpp,cpp}` | Gerenciamento do elenco carregado, câmera orbital, zoom, wireframe e auto-rotação |
| Plataforma Switch | `engine/platform/switch/main_switch.cpp` | `libnx` + `EGL` + `gladLoadGL()`, detecção automática **720p Portátil / 1080p Dock**, Joy-Con / Pro Controller |
| Build Switch | `engine/Makefile.switch` + `tools/build_switch_nro.sh` | Compilação ARM64 (`-march=armv8-a+crc+crypto -mtune=cortex-a57`) gerando `rio_definitive.nro` |

---

## 2. Como Compilar no Windows (MSYS2 + devkitPro)

### Passo 1 — Gerar os assets binários `.rmdl` / `.rtex` da sua cópia legal (Xbox 360)

```powershell
python tools/06_build_switch_assets.py `
  --iso "work/x360_image/Rio (USA, Europe).iso" `
  --output "dist/switch/rio_definitive/assets"
```

Isso gera os modelos completos (corpo + cabeça morph) e texturas `1024×1024` de **Blu, Jade (Jewel), Rafael, Eva, Nico, Pedro, Nigel e Luiz** em `dist/switch/rio_definitive/assets/`.

### Passo 2 — Compilar o executável ARM64 `.nro`

```powershell
C:\msys64\usr\bin\bash.exe -l "/c/caminho/para/o/repo/tools/build_switch_nro.sh"
```

O executável final é gerado em:
`dist/switch/rio_definitive/rio_definitive.nro`

---

## 3. Como Instalar e Rodar no Nintendo Switch Desbloqueado

1. Copie a pasta completa `dist/switch/rio_definitive/` para o cartão microSD do Switch em:
   ```text
   sdmc:/switch/rio_definitive/
   ├── rio_definitive.nro
   └── assets/
       ├── blu.rmdl
       ├── blu_diffuse.rtex
       ├── jade.rmdl
       ├── jade_diffuse.rtex
       ├── rafael.rmdl / rafael_diffuse.rtex
       ├── eva.rmdl / eva_diffuse.rtex
       ├── nico.rmdl / nico_diffuse.rtex
       ├── pedro.rmdl / pedro_diffuse.rtex
       ├── nigel.rmdl / nigel_diffuse.rtex
       └── luiz.rmdl / luiz_diffuse.rtex
   ```
2. **Importante:** Abra o **Homebrew Menu em modo Full RAM (Title Override)** — segure **`R`** ao abrir qualquer jogo instalado na tela inicial do Switch — pois o Mesa OpenGL + 8 texturas `1024×1024` usam mais memória do que o modo Applet do álbum permite com folga.
3. Execute **Rio Definitive Edition** (`rio_definitive.nro`).

---

## 4. Controles no Nintendo Switch (Joy-Con / Pro Controller)

| Botão / Analógico | Ação |
|---|---|
| **Analógico Esquerdo** | Girar a câmera 360° e ajustar inclinação |
| **Analógico Direito (ou `ZL` / `ZR`)** | Aproximar / afastar o zoom |
| **`L` / `R` (ou D-Pad Esq / Dir)** | Trocar entre os 8 personagens 3D HD (*Blu, Jade, Rafael, Eva, Nico, Pedro, Nigel, Luiz*) |
| **`Y`** | Alternar modo Wireframe / Texturizado |
| **`X`** | Pausar / retomar rotação automática |
| **`B`** | Resetar posição da câmera |
| **`+` (Plus)** | Sair com segurança para o Homebrew Menu |

---

## 5. Build Nativo Windows x64 (Testes Rápidos no PC)

O mesmo código-fonte de `engine/core`, `engine/renderer` e `engine/game` compila nativamente para **Windows x64** (`UCRT64 GCC` + `SDL2` + OpenGL 3.3 Core) sem emulador:

```powershell
C:\msys64\usr\bin\bash.exe -l "/c/caminho/para/o/repo/tools/build_windows.sh"
```

Isso gera `dist/windows/rio_definitive.exe` junto com as DLLs necessárias (`SDL2.dll` / `SDL3.dll`), pronto para executar diretamente no Windows:
- **Setas Esq/Dir ou `Q`/`E`:** trocar entre os 8 personagens HD
- **Mouse arrastar ou `WASD`:** girar e inclinar a câmera 360°
- **Scroll do mouse ou Setas Cima/Baixo:** zoom
- **`F`:** alternar wireframe | **`Espaço`:** pausar rotação | **`R`:** resetar câmera | **`ESC`:** sair
- **Controle USB/Bluetooth (Xbox / Switch Pro):** suportado automaticamente via `SDL_GameController`

---

## 6. Próximos Passos (Fase 4)

- **Fase 4:** Carregar arenas 3D completas (ex.: Garagem do Luiz `0x4010027F`), decodificar esqueleto/animações (`EXSkeleton` `0x0800000A`), áudio convertido via `vgmstream` e multiplayer local (1–4 Joy-Cons) rumo ao primeiro minigame jogável fiel!
