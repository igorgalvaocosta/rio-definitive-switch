# Rio Definitive Edition — Port Nativo para Nintendo Switch (ARM64)

Projeto open-source de engenharia reversa, preservação técnica e desenvolvimento de um port nativo em C/C++ (ARM64) de **Rio: The Video Game (2011)** (Eurocom / **EngineXT**) para **Nintendo Switch** (homebrew), com suporte a compilação dual (**Windows x64** para desenvolvimento/testes e **Nintendo Switch ARM64 `.nro`**).

> **Aviso Legal e Política GitHub:** Este repositório contém **apenas código-fonte original e ferramentas de engenharia reversa/conversão**. Nenhum arquivo, asset, textura, áudio, vídeo ou executável do jogo original é distribuído aqui. Para executar o port no Nintendo Switch, o usuário deve fornecer sua própria cópia legal do jogo (prioritariamente **Xbox 360** para recursos HD) e rodar o conversor em `tools/` para gerar `sdmc:/switch/rio_definitive/assets/`.

## Status Atual

- **Fase 0 (Viabilidade e Arquitetura):** Concluída.
- **Fase 1A (Inventário Real — Wii `SRIE78`):** Concluída — ver [docs/01_inventario_wii.md](docs/01_inventario_wii.md).
  - `data/filelist.000` (`459,45 MB`): **300/300 arquivos validados (`diff = +0 B`)** — `259` `GEOM/.edb`, `16` vídeos `.THP`, `5` beatmaps TSV.
  - `sys/main.dol` (`7,52 MB`): confirmada engine **`EngineXT`** e catalogados **38 `SportType_*`** e **183 estados `XSportMode_*`**.
- **Fase 1B (Inventário Real — Xbox 360 + Comparativo):** Concluída — ver [docs/02_inventario_x360_e_comparativo.md](docs/02_inventario_x360_e_comparativo.md).
  - `DATA/FILELIST.000` (`855,95 MB`): **287/287 arquivos e 261/261 `GEOM/.edb` validados (`diff = +0 B`)** + **17 vídeos HD Bink `.bik`**.
  - **282 hashcodes em comum** com o Wii (`258` `GEOM` compartilhados, **2,21× maiores em HD** no Xbox 360, chegando a `7,97×`, com tabela de seções idêntica!).
- **Fase 2A (Engenharia Reversa de `GEOM` v282 — Texturas HD e Modelos 3D):** Próxima etapa.

## Estrutura de Pastas

- `docs/` — Documentação técnica viva (inventários, especificações de formatos EngineXT, minigames e benchmarks).
- `originals/` — **Somente leitura / fora do Git.** Cópias legais originais preservadas intactas.
- `work/` — **Fora do Git.** Imagens de trabalho, relatórios gerados, amostras extraídas e assets convertidos.
- `tools/` — Ferramentas open-source em Python 3.14 para leitura de `.rvz`/`.iso`, inspeção EngineXT e conversão para Switch.
- `engine/` — Código-fonte nativo C++17/20 do port (Windows x64 + Switch ARM64) — *início previsto na Fase 3*.
- `build/` e `dist/` — **Fora do Git.** Artefatos compilados e pacote final `.nro` + `assets/`.

## Ferramentas Criadas e Validadas (`tools/`)

- `tools/00_rvz_inspector.py` — Leitor e extrator somente-leitura para imagens Wii `.rvz` (Zstd nativo Python 3.14, SHA-1 verificado).
- `tools/00_xiso_inspector.py` — Leitor e extrator somente-leitura para imagens Xbox 360 `.iso` (XDVDFS / XGD2).
- `tools/01_inspect_rio_files.py` — Inspetor recursivo genérico de diretórios (Wii / Xbox 360 / PS3).
- `tools/02_inspect_enginex_packs.py` — Inspetor e extrator de pacotes EngineXT `.BIN`/`.000` (Wii).
- `tools/02b_inspect_x360_packs.py` — Inspetor, extrator e comparador de pacotes EngineXT `.BIN`/`.000` (Xbox 360 vs. Wii).
