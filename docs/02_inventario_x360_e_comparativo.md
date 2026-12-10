# Fase 1B — Inventário Real da Versão Xbox 360 e Comparativo Técnico Direto (Wii vs. Xbox 360)

- **Data:** 2026-12-10
- **Arquivo original preservado (somente leitura):** `originals/x360/Rio (USA, Europe).zip` (`7.203.529.209` bytes / 7,20 GB)
- **Cópia de trabalho:** `work/x360_image/Rio (USA, Europe).iso` (`7.838.695.424` bytes / 7,30 GiB — imagem XGD2 padrão)
- **Ferramentas executadas e validadas:** `tools/00_xiso_inspector.py` e `tools/02b_inspect_x360_packs.py`

---

## 1. Fatos Comprovados da Versão Xbox 360

### 1.1 Sistema de Arquivos do Disco (XDVDFS)
- **Offset da partição XDVDFS:** `0x0FD90000` (assinatura `"MICROSOFT*XBOX*MEDIA"` confirmada no início e fim do setor de descritor).
- **Arquivos no disco:** **20 arquivos** totalizando **1,82 GB** úteis:
  - `default.xex` (`8,17 MB`, magic `XEX2`) — executável principal PowerPC Xenon.
  - `DATA/FILELIST.BIN` (`23,09 KB`, versão `12`) + `DATA/FILELIST.000` (`855,95 MB`).
  - 7 pacotes de áudio (`File_COM`, `File_USA`, `FILE_FRE`, `FILE_SPA`, `FILE_GER`, `FILE_ITA`, `FILE_DUT`, cada um com `.BIN` + `.000`).
  - Arquivos de sistema/dashboard Xbox 360 (`$SystemUpdate/*`, `nxeart`), não necessários no Switch.

### 1.2 Decodificação Completa de `DATA/FILELIST.000` (`287/287` — `diff = +0 bytes`)
Validado em execução real via `tools/02b_inspect_x360_packs.py` lendo diretamente do `.iso` (sem duplicar gigabytes no disco):
- **287 entradas**, alinhamento de `0x800` bytes, **0 bytes de diferença** (`897.530.880` bytes exatos), **261/261 cabeçalhos `GEOM` validados** por hashcode, versão e `header_size`.
- **Composição exata:**
  - **261 bancos `GEOM` (`.edb`):** `245` v282 (`B57T`), `11` v270, `3` v252 (`0xC1000187`..`0xC1000189`, exclusivos do X360 — prováveis bundles de shaders), `1` v262 e `1` v256.
  - **17 vídeos HD Bink Video v1 (`.bik`, magic `BIKi`):** de `2,46 MB` até `90,48 MB` (`0x42B00006`).
  - **5 beatmaps de ritmo em texto puro TSV** (`0xFE000000`..`0xFE000004`).
  - **2 tabelas binárias v19** (`0x01D00000` e `0x01D00001`, esta última exclusiva do X360 com `190 KB`).
  - **2 arquivos de texto/configuração** (`0x66B00000` e `0x66B00003` — contendo build `"936"`, vs. `"937"` no Wii).
- **Observação sobre `DATA/FILELIST.BIN` (`23,09 KB`):** possui uma tabela de 287 offsets em texto claro (`0x2870..0x2CEB`) apontando para os comprimentos dos nomes de arquivo no final do `.BIN`, mas os caracteres dos nomes em si são ofuscados — assim como no Wii, **não precisamos quebrar nenhuma ofuscação**, pois 100% dos 287 arquivos de `DATA/FILELIST.000` estão em claro e perfeitamente indexados por hashcode.

### 1.3 Pacotes de Áudio (`MUSX` v10, tag `"XE__"`)
- `FILE_FRE.000`, `FILE_SPA.000`, `FILE_GER.000`, `FILE_ITA.000` e `FILE_DUT.000`: **783/783 bancos `MUSX` v10 validados (`diff = +0 bytes`)** cada (~65 MB por idioma no X360 vs. ~36 MB no Wii).
- `File_USA.000` (`103,21 MB`): 211 primeiros bancos `MUSX` validados antes de um salto de apenas `+4.096` bytes (`2` setores).
- `File_COM.000` (`562,35 MB`): mesmo comportamento estrutural observado no Wii (ordenação distinta do `.BIN` + entradas sentinela `0xFFFFFFFF`), a ser decodificado por varredura de cabeçalhos `MUSX` na Fase 2.

---

## 2. Comparativo Direto Comprovado: Wii (`SRIE78`) vs. Xbox 360

| Aspecto | Nintendo Wii (`SRIE78`) | Xbox 360 (`USA, Europe`) | Implicação para o Port Switch |
| :--- | :--- | :--- | :--- |
| **Engine** | `EngineXT` (`FILELIST` v12, `GEOM` v282) | `EngineXT` (`FILELIST` v12, `GEOM` v282) | **Arquitetura de dados praticamente idêntica!** Um único parser de estrutura `.edb` atende ambas as versões. |
| **Build tag `.edb` / Número de build** | `B57T` / build `937` | `B57T` / build `936` | Compilados na mesma data (ex.: `0x40100076` compilado com apenas **2 segundos** de diferença entre X360 e Wii!). |
| **Total em `FILELIST.000`** | 300 arquivos (`459,45 MB`) | 287 arquivos (`855,95 MB`) | **282 hashcodes compartilhados** (258 bancos `GEOM` em comum). |
| **Tamanho dos 258 `GEOM` em comum** | `263,09 MB` | `582,69 MB` (**2,21× maior**) | Confirmado ganho massivo de dados HD no Xbox 360 (chegando a **7,97×** em `0x40100076` e **7,59×** em `0x40100070`). |
| **Estrutura interna dos `.edb`** | Amostra `0x4010027B`: **idêntica byte a byte (`0` diffs)** ao X360! Em `0x40100076`: tabela de seções `0x40..0xAF` **100% idêntica** ao X360! | Mesma estrutura de seções/entidades, mudando apenas buffers de GPU (texturas HD e geometria) | **Enorme vantagem:** podemos usar o Xbox 360 como fonte principal de assets HD e o Wii como referência cruzada de validação! |
| **Vídeos** | 16 vídeos `.THP` (SD) | 17 vídeos `.bik` (`BIKi`, HD) | Usaremos os vídeos **`.bik` HD do Xbox 360** (convertidos offline para formato amigável ao Switch). |
| **Áudio (`MUSX` v10)** | Tag `"WII_"` (~36 MB/idioma, `403 MB` `COM`) | Tag `"XE__"` (~65 MB/idioma, `562 MB` `COM`) | Priorizar áudio HD do Xbox 360 (decodificado offline via `vgmstream`/FFmpeg para Ogg Opus/WAV), com Wii como fallback caso algum stream XMA dê trabalho. |
| **Exclusivos de cada versão** | 15 arquivos do Home Button Wii + 2 TPLs + 1 `GEOM` (`0x401002B3`) | 3 `GEOM` v252 (`0xC1000187..89` — prováveis shaders), 1 `.bik` extra (`0x42B00018`), 1 tabela `0x01D00001` | Os 17 arquivos de sistema Wii são dispensáveis; os 5 exclusivos do X360 serão analisados para preservar conteúdo e shaders HD. |
| **Executável para análise (Ghidra)** | `main.dol` (`7,52 MB`, PowerPC 32-bit, **não comprimido/aberto**, 16.037 strings legíveis já extraídas!) | `default.xex` (`8,17 MB`, PowerPC 64-bit XEX2) | `main.dol` do Wii continua sendo uma **mina de ouro** para engenharia reversa rápida da lógica dos 38 minigames! |

---

## 3. Estratégia Oficial Definida para o Port e Publicação no GitHub

1. **Fonte Primária de Assets (Switch):** **Xbox 360** (`DATA/FILELIST.000` + `DATA/File_*.000`) para garantir qualidade visual HD, modelos/texturas/vídeos HD e layout de controles tradicional (gamepad/Joy-Con).
2. **Fonte Complementar de Engenharia Reversa:** **Nintendo Wii** (`main.dol` para leitura rápida de lógica/minigames e `.edb` menores para validação cruzada de parsers).
3. **Política do Repositório Público no GitHub (100% Legal e Limpo):**
   - O repositório no GitHub conterá **exclusivamente código original open-source** (`engine/` em C++17/20, `tools/` em Python, `docs/`).
   - **Nenhum arquivo protegido por direitos autorais** (`.iso`, `.rvz`, `.edb`, `.bik`, `.musx`, `.xex`, `.dol`) será enviado ao GitHub — já bloqueado no `.gitignore`.
   - Para jogar no Nintendo Switch, qualquer usuário (inclusive você) executará nosso pipeline Python sobre sua própria cópia legal de *Rio (Xbox 360)* para gerar a pasta `sdmc:/switch/rio_definitive/assets/` e copiará junto com o executável homebrew `rio_definitive.nro`.

---

## 4. Próxima Etapa Definida (Fase 2A)
Construir **`tools/03_inspect_edb_geom.py`** para decodificar completamente o cabeçalho de seções e os sub-blocos de um `.edb` real comparando lado a lado **`0x40100076` (Wii 2,31 MB vs. Xbox 360 18,39 MB)** e **`0x4010027B` (40 KB idêntico)** — com o objetivo verificável de:
1. Decodificar a tabela de seções (`0x40..0xAF`) e descompressão de sub-blocos.
2. Identificar e extrair as **primeiras texturas HD reais do Xbox 360** (convertendo para `.png` para inspeção visual) e a **primeira malha 3D real** (exportando para `.obj`/`.glb` para abrir no Blender).
