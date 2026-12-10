# Fase 1 — Inventário Real e Análise Inicial da Versão Nintendo Wii (`SRIE78`)

- **Data:** 2026-12-10
- **Arquivo original preservado (somente leitura):** `originals/wii/Rio (USA) (EnFrEs).zip`
  - **Tamanho:** `1.244.063.692` bytes (1,16 GB)
  - **SHA-256:** `1A9C84F1470BD375417527C5B8B7BA67690FBC62229E7E78BC613EE9F814C7A6`
- **Cópia de trabalho:** `work/wii_image/Rio (USA) (En,Fr,Es).rvz` (`1.245.930.744` bytes)

---

## 1. Fatos Comprovados (Validados em Execução Real com Python 3.14.5)

### 1.1 Contêiner Dolphin RVZ e Partição do Jogo
Validado via `tools/00_rvz_inspector.py` usando `compression.zstd` nativo do Python 3.14 (sem implementar nem contornar criptografia/DRM, pois o formato aberto RVZ armazena os dados da partição já descriptografados e comprimidos em Zstandard):

- **Assinatura RVZ:** `RVZ\x01` (versão `0x01000000`, compressão Zstandard nível 19, chunk `0x20000`).
- **Verificação SHA-1 interna do RVZ:** `head_hash = True`, `disc_hash = True`, `part_hash = True`.
- **Game ID / Título interno:** `SRIE78` — `Rio™` (NTSC-U / USA, publicadora THQ `78`).
- **Executável principal (`sys/main.dol`):** `7.886.336` bytes (7,52 MB), extraído para `work/extracted/wii/sys/main.dol`.
- **Arquivos na tabela FST do disco:** apenas **17 arquivos** no total (1,11 GB), organizados em:
  - `opening.bnr` (206,93 KB — banner do canal Wii)
  - `data/FILELIST.BIN` (12,03 KB) + `data/filelist.000` (459,45 MB) — **banco principal de assets do jogo**
  - 7 pares de áudio (`FILE_COM`, `FILE_USA`, `FILE_FRE`, `FILE_SPA`, `FILE_GER`, `FILE_ITA`, `FILE_DUT`, cada um com `.BIN` + `.000`).

### 1.2 Engine Confirmada: **EngineXT**
A inspeção de strings de `work/extracted/wii/sys/main.dol` (16.037 strings ASCII encontradas) comprovou:

- A engine exata utilizada em *Rio* é **`EngineXT`** (`------------ EngineXT Info ------------`, `EngineXT For WII`), evolução posterior da EngineX clássica — o que confirma por que o `eurochef` atual não possui suporte pronto para `FILELIST.BIN` versão 12 nem para *Rio*.
- Caminhos internos de build encontrados em `main.dol`:
  - `/Rio/Binary/_Bin_WII/BuildData/FILELIST.BIN`
  - `/Rio/Binary/_bin_WII/Audio/FILE_COM.BIN` (e `USA`, `FRE`, `SPA`, `GER`, `ITA`, `DUT`)
- Classes e subsistemas confirmados: `EXFileManager`, `EXFileList`, `EXGeoFile`, `EXGeoFileManager`, `EXShaderManager`, `SgNode` (grafo de cena), além de código de suporte a Bink (`IPMovieBink2RGB`, `*** Endian swapping bink file` — forte indício de uso de `.bik` nas versões HD como Xbox 360, enquanto o Wii utiliza `.THP`).
- **Catálogo de Minigames em `main.dol`:** foram encontradas **38 entradas `SportType_*`** e **183 estados `XSportMode_*`**, além de parâmetros de ajuste (`GR/Cam Bounds`, `GR/Player Jump`, `GR/Player Hit`, `GR/Enemy Timings`). Exemplos confirmados:
  - `SportType_KeepyUppy`, `SportType_MarmosetAttack`, `SportType_MonkeyBusiness`, `SportType_MusicalStatues`, `SportType_RevealingWave`, `SportType_SmugglersRelease`, `SportType_LetItSlide`, `SportType_WhyFly`, `SportType_Survivor`, `SportType_Soccer`, `SportType_YoureIt`, `SportType_MusicalChairs`, `SportType_BounceDrop`, `SportType_TramTrials`, `SportType_StrikeAPose`, `SportType_WatermelonDash`, `SportType_TargetDrop`, `SportType_SoccerballDrop`, `SportType_MusicMayhem`, `SportType_DanceOff`, `SportType_StreetDancing`, `SportType_IceHockey`, `SportType_SlipperySlope`, `SportType_Dodgem`, `SportType_StreetDive`, `SportType_CarnivalCongaStandardMode`, `SportType_CarnivalCongaCrazyMode`, `SportType_BombingRun`, `SportType_FruitBomb`, `SportType_CarnivalWheel`, `SportType_ChainGang`, `SportType_FruitSplash`, `SportType_MarmosetBowling`, `SportType_PlayDead`, `SportType_SnowballFight`, `SportType_SuperMudball`, `SportType_Target`, `SportType_WaveChicken` (além de estados para `BongoBashers`, `SpotTheDiff`, `WashGame`, `CrateDrop`).

### 1.3 Decodificação Completa de `data/filelist.000` (300/300 Entradas — `diff = +0 bytes`)
Validado via `tools/02_inspect_enginex_packs.py`:

- **Cabeçalho de `FILELIST.BIN` (versão 12 / `0x0C`):**
  - `+0x00`: `version` (`12`)
  - `+0x04`: `declared_size` (tamanho do próprio `.BIN`)
  - `+0x08`: `entry_count` (`300` em `FILELIST.BIN`)
  - `+0x0C`: `flags` (`0x00010000` em `FILELIST.BIN`, `0x00030000` nos pacotes de áudio)
  - `+0x10`: deslocamento auxiliar da tabela final
  - `+0x14`: vetor de entradas de **36 bytes (`0x24`)** cada (`+0x00`: tamanho de cabeçalho/arquivo; `+0x04`: hashcode/UID; `+0x08`: versão do formato; `+0x18`: CRC que bate com `GEOM[+0x24]`).
- **Layout físico de `data/filelist.000` (481.769.472 bytes = 459,45 MB):**
  - Completamente **sem criptografia** e sequencial com alinhamento de `0x800` bytes (1 setor DVD).
  - Para entradas `GEOM` (`.edb`), o campo `+0x00` do `.BIN` armazena apenas o tamanho do cabeçalho (`hdr_sz`), enquanto o **tamanho total real** do arquivo `.edb` fica em `GEOM[+0x14]`.
  - Seguindo essa regra para todas as versões `GEOM`, o caminhamento linear fechou com **259/259 cabeçalhos `GEOM` validados** (hashcode + versão + `hdr_sz` idênticos) e **`diff = +0 bytes`** no fim de `481.769.472` bytes!
- **Composição exata dos 300 arquivos internos de `data/filelist.000`:**
  - **259 bancos `GEOM` (`.edb`):** `246` da versão **282** (`0x11A`, tag `B57T`), `11` da versão **270** (`0x10E`), `1` da versão **262** (`0x106`) e `1` da versão **256** (`0x100`).
  - **16 vídeos Wii `.THP`** (`0x42B00000`..`0x42B00017`, magic `THP\x00`, entre 2 MB e 86,66 MB cada).
  - **5 beatmaps de ritmo em texto puro TSV** (`0xFE000000`..`0xFE000004`, colunas `Track`, `Start_Time`, `Pitch`, `Duration`, `Dynamic`).
  - **15 arquivos do menu Home Button do Wii** (`0x55500000`..`0x5550000E` — arquivos `U8 .arc`, `.brl`, UTF-16BE e `TPL`, dispensáveis no Switch).
  - **2 texturas `TPL` avulsas** (`0x401001C5`, `0x401001C6`).
  - **2 arquivos de texto/configuração** (`0x66B00000` tabela numérica e `0x66B00003` contendo `"937"`).
  - **1 arquivo binário versão 19** (`0x01D00000`, 8.004 bytes — extraído em `work/extracted/wii/samples/291_01D00000.bin`).

### 1.4 Pacotes de Áudio (`MUSX` v10, tag `"WII_"`)
- **5 pacotes 100% validados (`diff = +0 bytes`):** `FILE_FRE.000`, `FILE_SPA.000`, `FILE_GER.000`, `FILE_ITA.000` e `FILE_DUT.000` — cada um contém exatamente **783/783 bancos `MUSX` v10 validados** (alinhados a `0x800`).
- **2 pacotes com layout parcialmente aberto (a resolver na Fase 2):**
  - `FILE_USA.000` (785 entradas no `.BIN`, sendo 2 sentinelas `0xFFFFFFFF` no final): os primeiros **150/150** bancos batem perfeitamente até a entrada `#149` (`0x50400A48`), onde há `0x1000` bytes extras após `hdr_sz = 0x2800` (e `diff` total de `+10.240` bytes = 5 blocos de `0x800`).
  - `FILE_COM.000` (403,28 MB, `diff = +134.897.664` bytes): começa com bancos `MUSX` cujos hashcodes (ex.: `0x5040091D`) constam em `FILE_USA.BIN`, indicando ordenação não sequencial ou agrupamento compartilhado entre streams e soundbanks que exigirá leitura por varredura de cabeçalhos `MUSX` / tabela de offsets.

---

## 2. Descoberta Preliminar sobre o Formato `GEOM` v282 (`.edb`)

Na amostra `work/extracted/wii/samples/005_4010027B.edb` (41.440 bytes, `hdr_sz = 0x1AC`), observamos:
- `+0x00`: `"GEOM"` | `+0x04`: hashcode | `+0x08`: versão (`282`) | `+0x10`: Unix timestamp de compilação (dezembro/2010) | `+0x14`: `total_size` (`0xA1E0`) | `+0x18`: `header_size` (`0x1AC`) | `+0x1C`: tag `"B57T"` | `+0x24`: CRC | `+0x28`: fim dos dados de blocos (`0xA000`, seguido por `0x1E0` bytes de rodapé/relocação).
- Ao final do cabeçalho (`0x015C..0x01AB`), existe uma **tabela limpa de sub-blocos** (16 bytes por entrada: `offset`, `compressed_or_stored_size`, `uncompressed_size_if_compressed`, `flags`), onde blocos com campo 3 = `0` estão em binário puro (ex.: bloco 0 em `0x0800`) e blocos com campo 3 > `0` (ex.: bloco 2 em `0x34C0`, `0x5B2C` -> `0x6050`) indicam provável compressão de sub-bloco.

---

## 3. Informações Ainda Desconhecidas (Próximas Investigações)

1. **Estrutura interna dos sub-blocos de `GEOM` v282:** algoritmo de compressão (se houver) nos blocos onde `size_c != size_u`, layout de texturas GX, malhas 3D (vértices/índices/UVs), esqueletos e animações.
2. **Mapeamento completo de `FILE_COM.000` e `FILE_USA.000`:** por que certos bancos `MUSX` ocupam `+0x1000` bytes além de `MUSX[+0x0C]` e onde ficam os bancos `0x5050xxxx` em `FILE_COM.000`.
3. **Diferenças na versão Xbox 360 (quando disponibilizada):** confirmar se o Xbox 360 usa a mesma `EngineXT` (`FILELIST.BIN` v12 e `GEOM` v282), se os vídeos são Bink `.bik`, e qual o formato exato das texturas HD (Xenos DXT) e áudio (XMA2).

---

## 4. Registro de Ferramentas Criadas e Testadas

| Arquivo | Função | Status de Teste |
| :--- | :--- | :---: |
| `tools/00_rvz_inspector.py` | Leitura e extração seletiva de imagens Wii `.rvz` (Zstd nativo, SHA-1 verificado) | **Testado e aprovado** |
| `tools/01_inspect_rio_files.py` | Inspetor recursivo genérico de diretórios (Wii / Xbox 360 / PS3) | **Testado e aprovado** |
| `tools/02_inspect_enginex_packs.py` | Inspetor e extrator EngineXT `.BIN`/`.000` (`data/filelist.000` 300/300 `diff=0`) | **Testado e aprovado** |

## 5. Próxima Etapa Definida (Fase 2A)
Construir o **parser exploratório de `.edb` (`GEOM` v282)** em `tools/03_inspect_edb_geom.py` para mapear a tabela de seções, identificar o algoritmo de compressão dos sub-blocos (testando nas amostras já extraídas `005_4010027B.edb` e `002_4010019D.edb`) e extrair as primeiras **texturas** e **malhas 3D** reais de *Rio* — preparando o terreno para receber e comparar os assets HD assim que a versão Xbox 360 chegar.
