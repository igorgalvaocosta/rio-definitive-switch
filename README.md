# Rio Definitive Edition — Port Nativo para Nintendo Switch (ARM64)

Projeto open-source de engenharia reversa, preservação técnica e desenvolvimento de um port nativo em C/C++ (ARM64) de **Rio: The Video Game (2011)** (Eurocom / **EngineXT**) para **Nintendo Switch** (homebrew), com suporte a compilação dual (**Windows x64** para desenvolvimento/testes e **Nintendo Switch ARM64 `.nro`**).

> **Aviso Legal e Política GitHub:** Este repositório contém **apenas código-fonte original e ferramentas de engenharia reversa/conversão**. Nenhum arquivo, asset, textura, áudio, vídeo ou executável do jogo original é distribuído aqui. Para executar o port no Nintendo Switch, o usuário deve fornecer sua própria cópia legal do jogo (prioritariamente **Xbox 360** para recursos HD) e rodar o conversor em `tools/` para gerar `sdmc:/switch/rio_definitive/assets/`.

## Status Atual

- **Fase 0 (Viabilidade e Arquitetura):** Concluída.
- **Fase 1A (Inventário Real — Wii `SRIE78`):** Concluída — [docs/01_inventario_wii.md](docs/01_inventario_wii.md).
- **Fase 1B (Inventário Real — Xbox 360 + Comparativo):** Concluída — [docs/02_inventario_x360_e_comparativo.md](docs/02_inventario_x360_e_comparativo.md).
- **Fase 2A (Engenharia Reversa de `GEOM` v282 / `EDL2` / Texturas HD / Malhas 3D):** **Concluída** — [docs/03_formato_geom_v282.md](docs/03_formato_geom_v282.md).
  - Descompressor puro em Python para **Eurocom `EDL2` (`EDL\x82`)** validado em **39/39 blocos** (`68,0 MB` descomprimidos com 100% precisão).
  - Decodificação visualmente validada de **texturas HD Xbox 360** (`1024×1024` `ARGB8888` e `DXT1/BC1` com untiling Xenos).
  - Extração visualmente validada de **malhas 3D com skinning de 32 ossos** (`.obj` + `.mtl` + preview 3D).
- **Fase 2B (Multi-submesh, Blu/Jade, Cenários, Áudio MUSX e Catálogo de Hashcodes):** Próxima etapa.

## Estrutura de Pastas

- `docs/` — Documentação técnica viva (inventários, especificações binárias, minigames e benchmarks).
- `originals/` — **Somente leitura / fora do Git.** Cópias legais originais preservadas intactas.
- `work/` — **Fora do Git.** Imagens de trabalho, relatórios, amostras extraídas e previews convertidos.
- `tools/` — Ferramentas open-source em Python 3.14 (sem dependências externas obrigatórias).
- `engine/` — Código-fonte nativo C++17/20 do port (Windows x64 + Switch ARM64) — *início previsto na Fase 3*.
- `build/` e `dist/` — **Fora do Git.** Artefatos compilados e pacote final `.nro` + `assets/`.

## Ferramentas Criadas e Validadas (`tools/`)

- `tools/00_rvz_inspector.py` — Leitor/extrator somente-leitura para imagens Wii `.rvz` (Zstd nativo, SHA-1 verificado).
- `tools/00_xiso_inspector.py` — Leitor/extrator somente-leitura para imagens Xbox 360 `.iso` (XDVDFS / XGD2).
- `tools/01_inspect_rio_files.py` — Inspetor recursivo genérico de diretórios (Wii / Xbox 360 / PS3).
- `tools/02_inspect_enginex_packs.py` — Inspetor/extrator EngineXT `.BIN`/`.000` (Wii — `300/300` `diff=0`).
- `tools/02b_inspect_x360_packs.py` — Inspetor/extrator/comparador EngineXT `.BIN`/`.000` (Xbox 360 — `287/287` `diff=0`).
- `tools/parsers/edl.py` — Descompressor puro Python para Eurocom `EDL0` / `EDL1` / `EDL2` (`EDL\x82`).
- `tools/parsers/textures.py` — Untiling Xenos Xbox 360 (`XGAddress2DTiledOffset`), decodificadores `ARGB8888`/`DXT1`/`DXT5` e escritor PNG puro.
- `tools/03_extract_geom_textures.py` — Extrator de texturas HD de bancos `GEOM` v282 (Xbox 360).
- `tools/04_extract_geom_meshes.py` — Extrator de malhas 3D `EXMesh` (`.obj`/`.mtl`) com gerador de preview 3D.
