# Rio Definitive Edition — Port Nativo para Nintendo Switch (ARM64)

Projeto open-source de engenharia reversa, preservação técnica e desenvolvimento de um port nativo em C/C++ (ARM64) de **Rio: The Video Game (2011)** (Eurocom / **EngineXT**) para **Nintendo Switch** (homebrew), com suporte a compilação dual (**Windows x64** para desenvolvimento/testes e **Nintendo Switch ARM64 `.nro`**).

> **Aviso Legal e Política GitHub:** Este repositório contém **apenas código-fonte original e ferramentas de engenharia reversa/conversão**. Nenhum arquivo, asset, textura, áudio, vídeo ou executável do jogo original é distribuído aqui. Para executar o port no Nintendo Switch, o usuário deve fornecer sua própria cópia legal do jogo (prioritariamente **Xbox 360** para recursos HD) e rodar o conversor em `tools/` para gerar `sdmc:/switch/rio_definitive/assets/`.

## Status Atual

- **Fase 0 (Viabilidade e Arquitetura):** Concluída.
- **Fase 1A (Inventário Real — Wii `SRIE78`):** Concluída — [docs/01_inventario_wii.md](docs/01_inventario_wii.md).
- **Fase 1B (Inventário Real — Xbox 360 + Comparativo):** Concluída — [docs/02_inventario_x360_e_comparativo.md](docs/02_inventario_x360_e_comparativo.md).
- **Fase 2A (`GEOM` v282 / `EDL2` / Texturas HD / Malhas 3D Base):** Concluída — [docs/03_formato_geom_v282.md](docs/03_formato_geom_v282.md).
- **Fase 2B (Multi-Submesh, Elenco Principal, DXT5/BC5, Cenários 3D e Áudio MUSX v10):** **Concluída** — [docs/04_catalogo_personagens_cenarios_audio.md](docs/04_catalogo_personagens_cenarios_audio.md).
  - **Todo o elenco principal 100% identificado e validado visualmente:** **Blu** (`0x4010019C`), **Jade/Jewel** (`0x40100249`), **Rafael** (`0x4010024B`), **Eva** (`0x40100252`), **Nico** (`0x4010025F`), **Pedro** (`0x4010024A`), **Nigel** (`0x401001B2`), **Luiz** (`0x401001B5`), **Mauro** (`0x401002A4`) e **Saguis/Marmosets** (`0x401001B8`/`0x401002A5`).
  - **4 formatos de textura Xbox 360 decodificados e validados visualmente:** `ARGB8888`, `DXT1/BC1`, `DXT5/BC3` (`fmt=0x01 flg=0x04`) e `DXN/BC5` Normal Maps (`fmt=0x0C`).
  - **Extrator 3D multi-submesh (`EXMesh`):** Blu completo (`3.668` verts / `4.956` tris, 90 ossos + cabeça morph) e Jade completa (`3.823` verts / `5.180` tris) renderizados com textura HD 1024×1024; arenas 3D gigantes mapeadas (até `100.052` triângulos em `0x4010027F`).
  - **Catálogo de áudio `MUSX v10` (Little-Endian):** **14/14 pacotes fechados com `end_diff = 0 B`** (`5.612` blocos / `988,8 MB` no Xbox 360; `5.577` blocos / `673,5 MB` no Wii).
  - **Testes unitários sintéticos:** `10/10` passando via `python -m unittest discover -s tools/tests -v`.
- **Fase 3A/3B (Toolchain `devkitPro` + Engine Nativa C++17 Dual Switch ARM64 / Windows x64):** Concluída — [docs/05_build_nintendo_switch.md](docs/05_build_nintendo_switch.md).
- **Fase 4 & 5 (Vertical Slice Jogável — Arenas 3D, GPU Skinning, Áudio MUSX Real e 3 Minigames):** **Concluída** — [docs/06_vertical_slice_jogavel.md](docs/06_vertical_slice_jogavel.md).
  - **GPU Linear Blend Skinning (`RMDL v2`, 96 ossos)** animando asas, pernas, cauda e cabeça dos 8 personagens principais.
  - **3 Arenas 3D reais multi-texturizadas (`RSCE v1`)**: *Garagem do Luiz* (`50.432` tris, 56 texturas HD), *Praça do Rio* e *Avenida Carnaval*.
  - **Áudio real do jogo (`MUSX v10` → `.wav` via `vgmstream`)** tocando no mixer `SDL2 Audio` (Windows e Switch).
  - **Menu Principal com arte HD do Blu + Lobby de Seleção + 3 Minigames Jogáveis** (*Chuva de Frutas*, *Rei do Carnaval* e *Samba Ritmo* com beatmaps `.tsv` reais do disco) + Bots IA / Multiplayer Local 1–4P + Pódio 3D + Galeria 3D.
  - **Ambos os alvos compilando com 0 warnings / 0 erros:** `rio_definitive.exe` (Windows x64) e `rio_definitive.nro` (`6,4 MB`, Nintendo Switch ARM64).
- **Fase 6 (Expansão dos Minigames, Animações Originais `EXSkeleton` e Polimento/Benchmarks no Switch):** Próxima etapa.

## Estrutura de Pastas

- `docs/` — Documentação técnica viva (inventários, especificações binárias, catálogo de personagens/cenários/áudio).
- `originals/` — **Somente leitura / fora do Git.** Cópias legais originais preservadas intactas.
- `work/` — **Fora do Git.** Imagens de trabalho, relatórios, amostras extraídas e previews convertidos.
- `tools/` — Ferramentas open-source em Python 3.14 (zero dependências externas obrigatórias) + `tools/tests/`.
- `engine/` — Código-fonte nativo C++17/20 do port (Windows x64 + Switch ARM64) — *início na Fase 3*.
- `build/` e `dist/` — **Fora do Git.** Artefatos compilados e pacote final `.nro` + `assets/`.

## Ferramentas Criadas e Validadas (`tools/`)

- `tools/00_rvz_inspector.py` — Leitor/extrator somente-leitura para imagens Wii `.rvz` (Zstd nativo, SHA-1 verificado).
- `tools/00_xiso_inspector.py` — Leitor/extrator somente-leitura para imagens Xbox 360 `.iso` (XDVDFS / XGD2).
- `tools/01_inspect_rio_files.py` — Inspetor recursivo genérico de diretórios (Wii / Xbox 360 / PS3).
- `tools/02_inspect_enginex_packs.py` — Inspetor/extrator EngineXT `.BIN`/`.000` (Wii — `300/300` `diff=0`).
- `tools/02b_inspect_x360_packs.py` — Inspetor/extrator/comparador EngineXT `.BIN`/`.000` (Xbox 360 — `287/287` `diff=0`).
- `tools/parsers/edl.py` — Descompressor puro Python para Eurocom `EDL0` / `EDL1` / `EDL2` (`EDL\x82`).
- `tools/parsers/textures.py` — Untiling Xenos Xbox 360 (`XGAddress2DTiledOffset`), decodificadores `ARGB8888`/`DXT1`/`DXT5`/`DXN_BC5` e escritor PNG puro.
- `tools/parsers/geom.py` — Parser completo `GEOM v282` (`EXMaterial`, `EXMesh` single e multi-submesh com `BaseVertexIndex`, leitura direta da ISO X360).
- `tools/03_extract_geom_textures.py` — Extrator de texturas HD de bancos `GEOM` v282 (via `.edb` ou `--iso --hashcode`).
- `tools/04_extract_geom_meshes.py` — Extrator de malhas 3D `EXMesh` multi-submesh (`.obj`/`.mtl`, `--merge-scene`, `--preview` texturizado).
- `tools/05_inspect_musx_audio.py` — Catalogador e extrator de bancos de áudio `MUSX v10` (Xbox 360 e Wii).
- `tools/06_build_switch_assets.py` — Construtor de pacote binário ARM64 `.rmdl`/`.rtex` para Nintendo Switch a partir da ISO Xbox 360.
- `tools/build_switch_nro.sh` — Script automatizado de compilação ARM64 (`rio_definitive.nro`) via MSYS2 + `devkitPro`.
- `tools/build_windows.sh` — Script automatizado de compilação Windows x64 (`rio_definitive.exe`) via MSYS2 UCRT64 + `SDL2`.
- `tools/tests/test_parsers.py` — Suíte de testes unitários sintéticos (sem depender de arquivos do jogo).

## Como Rodar os Testes

```powershell
python -m unittest discover -s tools/tests -v
```
