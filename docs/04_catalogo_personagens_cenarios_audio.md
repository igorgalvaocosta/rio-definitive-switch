# Fase 2B — Catálogo do Elenco Principal, Formatos HD (DXT5/BC5), Multi-Submesh, Cenários 3D e Áudio MUSX v10

> **Status:** Concluído e verificado sobre a ISO real de Xbox 360 (`Rio (USA, Europe).iso`) e RVZ de Wii (`Rio (USA) (En,Fr,Es).rvz`).  
> **Política de preservação:** Nenhuma textura, malha, amostra de áudio ou dump do jogo é incluída no repositório Git. Todos os ativos abaixo podem ser extraídos localmente a partir de uma cópia legal usando `tools/`.

---

## 1. Descobertas Binárias Comprovadas na Fase 2B

### 1.1. Formatos de Textura Xbox 360 (`EXTexture`, bloco `0x08000008`)

Todos os **4 formatos principais** de textura encontrados em *Rio (Xbox 360)* foram decodificados em Python puro (`tools/parsers/textures.py`) e validados visualmente em PNG:

| `fmt` (`+0x2F`) | `flags` (`+0x2E`) | Relação `pix_sz / (W×H)` | Formato Real (GPU Xenos) | Tiling / Endianness | Exemplos Validados Visualmente |
|---:|---:|---:|---|---|---|
| `0x01` | `0x10` | `≥ 3.5` (~4.0 B/px) | **ARGB8888** (32 bpp) | Xenos 2D tiled (se `flg & 0x10`), Big-Endian | Splash HD do Blu (`0x40100076`), spinner de penas |
| `0x04` | `0x04` | `~0.69–1.0` B/px (c/ mips) | **DXT1 / BC1** (8 B/bloco 4×4) | Xenos 2D tiled + `swap16` | NPCs da praia, Nico, Pedro, Nigel, Luiz, máscaras |
| `0x01` | `0x04` | `~1.38–1.50` B/px (c/ mips) | **DXT5 / BC3** (16 B/bloco 4×4) | Xenos 2D tiled + `swap16` | Difusos HD `1024×1024` de Blu, Jade, Rafael, Eva, Mauro, Saguis |
| `0x0C` | `0x00` | `~1.38–1.50` B/px (c/ mips) | **DXN / BC5 Normal Map** (2 canais RG, 16 B/bloco 4×4) | Xenos 2D tiled + `swap16` (`Z = √(1-x²-y²)`) | Normal Map `1024×1024` das penas do Blu (`0x402038E0`) |

> **Observação crítica:** A diferenciação entre `ARGB8888` e `DXT5/BC3` quando `fmt == 0x01` depende tanto de `flags` (`0x10` vs `0x04`) quanto da razão `pixel_size / (width * height)`. Na Fase 2A apenas `ARGB8888` e `DXT1` estavam ativos; a descoberta de `fmt=0x01, flg=0x04 == DXT5` desbloqueou todos os difusos HD dos protagonistas.

### 1.2. Layout Completo de Malhas Multi-Submesh (`EXMesh`, bloco `0x08000009`)

Implementado em `tools/parsers/geom.py` e validado em **100% dos blocos** de personagens (Nico, Blu, Jade, Nigel, Eva) e na arena de 100k triângulos (`0x4010027F`, 11/11 malhas):

- `+0x24` (`u32`): `data_sz` → início da tabela de relocação em `reloc_start = 0x28 + data_sz - 4`.
- `+0x34` (`u16`): `num_groups` (batches de paleta de ossos / grupos espaciais).
- `+0x3C` (`u32`): flags de tipo de malha:
  - `0x10000002`: **estática** (strides comprovados: `28 B`, `32 B`, `36 B`).
  - `0x20000002`: **skinned** (stride `48 B`, até 90 ossos no esqueleto).
  - `0xA0000002`: **skinned + morph targets faciais** (cabeça/bico separados para expressões e lip-sync!).
- `+0x44` (`u8`): `total_skeleton_bones` (ex.: `90` em Blu/Jade, `57` em Mauro, `32` em NPCs).
- `+0x54` (`u32`): `num_materials`.
- `+0x5C` (`u32`): `vertex_count` | `+0x60` (`u32`): `index_count`.
- `+0x80`: array de `num_groups` estruturas de `0x40` bytes cada (Bounding Box `min`/`max` + esfera + ID do grupo).
- `0x80 + num_groups * 0x40`: array de **Draw Calls (Submeshes)** de `0x20` bytes cada:
  - `+0x00` (`u8`): `prim_type` (`0x03` = triangle list)
  - `+0x01` (`u8`): `flags`
  - `+0x02` (`u16`): `mat_idx`
  - `+0x04` (`u32`): `tri_count`
  - `+0x08` (`u32`): **`v_base` (`BaseVertexIndex`)** — somado a cada índice `u16` local da draw call!
  - `+0x0C` (`u32`): `v_local_offset` | `+0x10` (`u32`): `v_count`
  - `+0x14` (`u32`): `idx_start` | `+0x18` (`u32`): `material_hashcode` (`0x4030xxxx`)
- **Index Buffer (`u16 BE`)**: termina alinhado a 4 bytes exatamente em `reloc_start`:
  `idx_off = reloc_start - (((index_count * 2) + 3) & ~3)`
- **Vertex Buffer**: localizado contiguamente antes do Index Buffer (`vb_start = idx_off - vertex_count * stride`).

### 1.3. Tabelas de Assets e Blocos `EXMaterial` (`0x08000000`)

No cabeçalho `GEOM v282`, as seções `0x58` (Texturas `0x4020xxxx`), `0x60` (Materiais `0x4030xxxx`), `0x68` (Malhas `0x4040xxxx`) e `0x70` (Esqueletos `0x4050xxxx`) armazenam entradas de **20 bytes** contendo `(local_id, asset_hashcode, pad, block_index, flags)`. Dentro de cada bloco `EXMaterial` (`0x08000000`):
- `+0x28`: `shader_hc`, `num_params`, `num_textures`.
- `0x50 + u32[0x50]`: tabela de `num_textures` entradas de 8 bytes `(tex_hashcode, slot_flags)`, ligando diretamente cada material às suas texturas difusa, specular, máscara e normal map.

---

## 2. Catálogo Verificado do Elenco Principal (`DATA/FILELIST.000` — Xbox 360)

Todos os personagens abaixo foram **identificados e comprovados visualmente** via decodificação de suas texturas HD e/ou renderização 3D:

| Índice | Hashcode | Personagem | Tamanho EDB | Textura Difusa HD | Normal Map (BC5) | Malhas Principais (`EXMesh`) |
|---:|---|---|---:|---|---|---|
| `#256` | **`0x4010019C`** | **Blu** (ararinha-azul) | 2,59 MB | `blk04` (`1024×1024` DXT5) | `blk05` (`1024×1024`) | `blk12` corpo (3.155 v / 4.036 t, 90 ossos) + `blk13` cabeça morph (513 v / 920 t) + `blk11` LOD |
| `#262` | **`0x40100249`** | **Jade / Jewel** (ararinha-azul) | 2,67 MB | `blk08` (`1024×1024` DXT5) | `blk03` (`1024×1024`) | `blk14` corpo (3.214 v / 4.154 t, 90 ossos) + `blk15` cabeça morph (609 v / 1.026 t) + `blk16` LOD |
| `#270` | **`0x4010024B`** | **Rafael** (tucano) | 2,83 MB | `blk03` (`1024×1024` DXT5) | `blk05` (`1024×1024`) | `blk10` corpo (2.974 v / 3.828 t) + `blk12` cabeça morph (512 v / 914 t) + `blk11` LOD |
| `#261` | **`0x40100252`** | **Eva** (tucano fêmea) | 2,58 MB | `blk03` (`1024×1024` DXT5) | `blk04` (`1024×1024`) | `blk10` corpo (2.618 v / 3.478 t) + `blk11` cabeça morph (499 v / 900 t) + `blk12` LOD |
| `#267` | **`0x4010025F`** | **Nico** (canário com tampinha) | 2,43 MB | `blk03` (`1024×1024` DXT1) | `blk04` (`1024×1024`) | `blk09` corpo (2.908 v / 3.630 t) + `blk10` cabeça morph (407 v / 644 t) + `blk11` LOD |
| `#269` | **`0x4010024A`** | **Pedro** (cardeal) | 2,67 MB | `blk05` (`1024×1024` DXT1) | `blk04` (`1024×1024`) | `blk09` corpo (3.270 v / 4.234 t) + `blk11` cabeça morph (495 v / 904 t) + `blk10` LOD |
| `#268` | **`0x401001B2`** | **Nigel** (cacatua vilã) | 2,34 MB | `blk00` (`1024×1024` DXT1) | `blk02` (`1024×1024`) | `blk07` corpo (3.539 v / 4.532 t) + `blk05` cabeça morph (576 v / 1.000 t) + `blk06` LOD |
| `#264` | **`0x401001B5`** | **Luiz** (buldogue) | 2,66 MB | `blk02` (`1024×1024` DXT1) | `blk01` (`1024×1024`) | `blk04` corpo (1.864 v / 2.908 t) + `blk05` cabeça morph (764 v / 1.380 t) |
| `#263` | **`0x401002A4`** | **Mauro** (Rei dos Saguis + relógio de ouro) | 3,08 MB | `blk03` (`1024×1024` DXT5) | `blk01` (`1024×1024`) | `blk12` corpo (2.606 v / 3.431 t, sub=4) + `blk11` cabeça morph (428 v / 750 t) + `blk10` LOD |
| `#265` | **`0x401001B8`** | **Saguis / Marmosets** (4 cores MP) | 4,99 MB | `blk00`/`06..09` (`1024×1024` DXT5) | — | `blk14` (1.975 v / 2.710 t) + `blk15` cabeça + `blk03` LOD |
| `#266` | **`0x401002A5`** | **Saguis / Marmosets** (variante) | 3,61 MB | `blk01`/`07..10` (`1024×1024` DXT5) | — | `blk04` (766 v / 1.066 t) |
| `#258–260` | `0x40100279/78/77` | **Aves NPC de cenário** (tucanos, araras, pássaros — 3 paletas cada) | ~0,7 MB | `512×512` DXT1 | `512×512` BC5 | ~450–584 verts / ~650–774 tris cada |
| `#041–042` | `0x40100284/A7` | **Humanos NPC da praia** (feminino e masculino) | ~5,5 MB | 8× `1024×1024` DXT1 | — | 1.453 / 1.210 verts, 32 ossos |

---

## 3. Top Cenários / Arenas 3D por Complexidade Geométrica (Xbox 360)

Mapeados varrendo os blocos `EXMesh` de todos os 111 EDBs `≥ 300 KB` em `DATA/FILELIST.000`:

| Índice | Hashcode | Tamanho | Triângulos | Vértices | Malhas | Texturas | Extensão (`span`) |
|---:|---|---:|---:|---:|---:|---:|---:|
| `#222` | `0x4010027F` | 14,69 MB | **100.052** | 107.076 | 11 | 102 | 20,0 m |
| `#200` | `0x40100233` | 9,67 MB | **63.820** | 68.397 | 10 | 125 | 135,2 m |
| `#198` | `0x401001C8` | 9,10 MB | **59.666** | 68.175 | 8 | 130 | 367,1 m |
| `#223` | `0x401001D2` | 12,69 MB | **56.917** | 58.834 | 11 | 93 | 23,0 m |
| `#135` | `0x40100283` | 10,83 MB | **56.557** | 75.723 | 12 | 114 | 275,6 m |
| `#157` | `0x401001C4` | 7,42 MB | **54.060** | 53.472 | 8 | 67 | 275,6 m |
| `#160` | `0x40100225` | 9,26 MB | **53.812** | 73.482 | 11 | 77 | 275,6 m |
| `#167` | `0x401001C3` | 7,51 MB | **51.231** | 70.693 | 7 | 75 | 135,2 m |
| `#219` | `0x401001D1` | 12,43 MB | **50.638** | 51.974 | 10 | 94 | 20,0 m |
| `#192` | `0x4010022D` | 8,65 MB | **50.537** | 67.654 | 6 | 35 | 35,3 m |
| `#148` | `0x4010023E` | 5,67 MB | **36.655** | 38.268 | 4 | 61 | 32,8 m |

> **Nota técnica e validação visual:** O extrator `tools/04_extract_geom_meshes.py` exportou **11/11 malhas (`100.052` triângulos)** da maior arena `#222` (`0x4010027F`), validada visualmente como a **Garagem / Oficina do Luiz** (caminhonete, porta de enrolar, latões, bancadas e paredes com até **30 grupos e 54 submeshes** em `blk180`, 45.775 triângulos), e a arena `#148` (`0x4010023E`, praça/pista circular com barracas).  
> **Limitação conhecida em cenários (a refinar na Fase 4):** Alguns blocos específicos de cenário (ex.: `blk181`/`blk185` em `0x4010027F` e `blk117` em `0x4010023E`) possuem vértices que colapsam em `[0..2]` ou outliers ao usar o heurístico de stride único, indicando variação de formato de vértice (ex.: posições quantizadas ou atributos extras de lightmap/folhagem) que será decodificada via tabela de declaração D3D/Xenos antes da importação final das arenas no engine C++.

---

## 4. Catálogo Completo de Áudio `MUSX v10` (Xbox 360 vs Nintendo Wii)

O mistério da Fase 1 em `File_COM.000` e `File_USA.000` foi resolvido pela ferramenta `tools/05_inspect_musx_audio.py`:
- Os cabeçalhos `MUSX` v10 são armazenados em **Little-Endian (`<I`)** em ambas as plataformas (mesmo em consoles Big-Endian), alinhados em setores de `0x800` bytes.
- Todos os **14 pacotes de áudio** (7 no Xbox 360 + 7 no Wii) fecham exatamente no último byte (**`end_diff = 0 B`**):

| Plataforma | Pacote | Tamanho (MB) | Blocos `MUSX v10` | `end_diff` | Prefixos |
|---|---|---:|---:|---:|---|
| Xbox 360 | `DATA/File_COM.000` (SFX + Músicas) | 562,35 | **914** | `0 B` | `0x5040`: 845 (`DAT8`), `0x5050`: 67, `0x5030`: 2 |
| Xbox 360 | `DATA/File_USA.000` (Vozes EN) | 103,21 | **783** | `0 B` | `0x5040`: 775 (`DAT8`), `0x5050`: 8 |
| Xbox 360 | `DATA/FILE_{FRE,SPA,GER,ITA,DUT}.000` | ~64,6 cada | **783 cada** | `0 B` | `0x5040`: 775 (`DAT8`), `0x5050`: 8 |
| Nintendo Wii | `data/FILE_COM.000` (SFX + Músicas) | 403,28 | **879** | `0 B` | `0x5040`: 814 (`DAT8`), `0x5050`: 63, `0x5030`: 2 |
| Nintendo Wii | `data/FILE_USA.000` (Vozes EN) | 91,09 | **783** | `0 B` | `0x5040`: 775 (`DAT8`), `0x5050`: 8 |
| Nintendo Wii | `data/FILE_{FRE,SPA,GER,ITA,DUT}.000` | ~35,8 cada | **783 cada** | `0 B` | `0x5040`: 775 (`DAT8`), `0x5050`: 8 |

- **Decisão para o port Switch:** Os pacotes de áudio do **Xbox 360** são **1,39× a 1,80× maiores** (maior taxa de bits e 35 bancos comuns extras em `File_COM.000`). O pipeline de conversão da Fase 3–4 extrairá os blocos `.musx` do Xbox 360 e os converterá para **OGG Vorbis / Opus** (músicas em streaming) e **PCM/ADPCM** (SFX de baixa latência) para o Switch.

---

## 5. O Que Ainda Está em Aberto (Próxima Etapa — Fase 3)

- **Esqueletos e Animações (`EXSkeleton` `0x0800000A` / clipes de animação):** Ainda não decodificados; serão priorizados na Fase 4 após o primeiro `.nro` renderizar o Blu 3D estático no Switch.
- **Instâncias / Grafo de Cena (`0x08000066` / `0x080000AD` / `0x080000DC`):** Posicionamento exato de props/objetos e zonas de colisão dentro das arenas (Fase 4).
- **Decodificação direta de XMA2 em `DAT8`:** Será feita via `vgmstream-cli` no pipeline de conversão do usuário (open-source, já suporta Eurocom `MUSX v10 XE__`).
