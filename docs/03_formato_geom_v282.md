# Fase 2A — Especificação Binária Comprovada de `GEOM` v282, `EDL2`, Texturas HD e Malhas 3D (`EXMesh`)

- **Data:** 2026-12-10
- **Escopo validado:** descompressão `EDL2` (`EDL\x82`), decodificação de texturas Xbox 360 (`ARGB8888` e `DXT1/BC1` com untiling Xenos) e extração de malhas 3D estáticas e com skinning esqueletal (`EXMesh` `0x08000009`).

---

## 1. Contêiner `GEOM` v282 (`.edb`)

Todos os inteiros do cabeçalho estão em **Big-Endian** (tanto no Wii quanto no Xbox 360):

| Offset | Tipo | Campo | Exemplo Comprovado (`0x40100076` X360) |
| :--- | :--- | :--- | :--- |
| `+0x00` | `char[4]` | `magic` | `"GEOM"` |
| `+0x04` | `u32` | `hashcode` | `0x40100076` |
| `+0x08` | `u32` | `version` | `282` (`0x11A`) |
| `+0x10` | `u32` | `timestamp_unix` | `0x4D06206A` (2010-12-13) |
| `+0x14` | `u32` | `total_size` | `0x01262A44` (`19.278.404` bytes) |
| `+0x18` | `u32` | `header_size` | `0x00000BAC` (`2.988` bytes) |
| `+0x1C` | `char[4]` | `build_tag` | `"B57T"` |
| `+0x24` | `u32` | `crc` | Bate com `FILELIST.BIN` entrada `+0x18` |
| `+0x28` | `u32` | `data_end` | Fim dos blocos (seguido de rodapé/relocação até `total_size`) |
| `+0x3C` | `u32` | `block_table_rel` | Tabela de blocos inicia em `0x3C + block_table_rel` |
| `+0x40..+0xAF` | `14 × (u32, u32)` | `sections[14]` | Pares `(count, rel_offset)` — **idênticos** entre Wii e Xbox 360! |

### Tabela de Sub-Blocos (`0x3C + block_table_rel` até `header_size`)
Cada entrada tem **16 bytes**: `(offset: u32, stored_size: u32, uncompressed_size: u32, flags: u32)`.
- Se `uncompressed_size == 0`: o bloco está em binário puro.
- Se `uncompressed_size > 0` e inicia com `"EDL\x82"`: comprimido em **Eurocom EDL2 Big-Endian**.

---

## 2. Compressão Eurocom `EDL2` (`EDL\x82`) — 100% Verificada

Implementada em `tools/parsers/edl.py` após verificação instrução por instrução em `main.dol` (`0x8033CD90` para EDL1 e `0x8033D6E0` para EDL2):
- **Cabeçalho (12 bytes):** `b"EDL"`, `flag` (`0x82` = Big-Endian + modo 2), `compressed_size: u32`, `uncompressed_size: u32`.
- **Algoritmo EDL2:** bitstream LSB-first alimentado em palavras de 32 bits Big-Endian com tokens LZSS:
  - `0` + 8 bits → byte literal
  - `1 0` → match de tamanho `4..8` (ou `9` = bloco literal bruto de `(read(4) << 2) + 12` bytes) + distância variável
  - `1 1 0` → match curto de tamanho `2` + distância de 8 bits (`+1`)
  - `1 1 1 0` → match de tamanho `3` + distância variável
  - `1 1 1 1` + 8 bits `v` → se `v == 0`, **fim do stream**; senão `length = v + 8` + distância variável (`(hi << 8) + lo + 1`, com `hi` de `0..15` codificado em prefixo binário de 1 a 5 bits).
- **Validação real:** **39/39 blocos** descomprimidos com tamanho exato (`68,0 MB` descomprimidos entre `005_4010027B.edb`, `293_40100076.edb` e `279_40100076.edb`).

---

## 3. Tipos de Sub-Blocos EngineXT Identificados (`+0x00`)

| Asset Type ID | Papel Confirmado |
| :--- | :--- |
| `0x08000000` | **EXMaterial** — referência a shader/texturas |
| `0x08000008` | **EXTexture** — cabeçalho de textura + buffer de pixels/mipmaps |
| `0x08000009` | **EXMesh** — geometria 3D (bounding box, vertex buffer, index buffer, skinning) |
| `0x0800000A` | **EXSkeleton** — hierarquia de ossos (ex.: 32 ossos em `041_40100284.edb`) |
| `0x0800000B` | **EXAnimation** — clipes de animação esqueletal |
| `0x08000087` | **EXShader / Material Graph** — contém parâmetros nomeados (ex.: `"DiffuseTexture"`) |
| `0x080000AD` | **EXScript / Timeline** — eventos e gatilhos |
| `0x080000A5` / `0x08000127` / `0x080000B3` / `0x08000093` | Descritores de entidade/esquema/mapa (em investigação) |

---

## 4. Texturas HD (`0x08000008` — Xbox 360)

Validado em `tools/parsers/textures.py` + `tools/03_extract_geom_textures.py`:
- `+0x28`: `width: u16`, `+0x2A`: `height: u16`, `+0x2C`: `depth: u16`
- `+0x2E`: `flags: u8` (`0x10` = 2D Tiled Xenos), `+0x2F`: `format: u8` (`0x01` = `ARGB8888` 32bpp, `0x04` = `DXT1/BC1`, `0x05/0x06` = `DXT5/BC3` a confirmar em amostra com alfa DXT5)
- `+0x33`: `mip_count: u8`
- `+0x50`: `data_rel_offset: u32` → buffer de pixels inicia em `0x50 + data_rel_offset` (`0x1000` no Xbox 360; `0xC0` no Wii)
- `+0x60`: `pixel_data_size: u32`
- **Validação visual real:**
  - `279_40100076_blk020` (`1024×1024` `ARGB8888`, `tiled=True`): arte HD oficial do **Blu** decodificada com nitidez perfeita e zero artefatos.
  - `279_40100076_blk005` (`128×128` `ARGB8888`): ícone de carregamento de penas azuis com transparência alfa intacta.
  - `041_40100284_blk000..026` (8 texturas `1024×1024` `DXT1/BC1`): folhas UV de personagens da praia de Copacabana decodificadas após `untile_x360_2d` + `swap16`, sem nenhum bloco corrompido.

---

## 5. Malhas 3D (`0x08000009` `EXMesh` — Xbox 360)

Validado em `tools/04_extract_geom_meshes.py`:
- `+0x24`: `data_size: u32` → tabela de relocação inicia em `0x28 + data_size - 4` (`00 0F 00 03`)
- `+0x54`: `submesh_count: u32`, `+0x5C`: `vertex_count: u32`, `+0x60`: `index_count: u32`
- `+0x80..+0x9B`: Bounding Box (`min[3]`, `max[3]` em `f32` Big-Endian)
- **Index Buffer:** `index_count × u16` Big-Endian imediatamente antes de `reloc_start` (`idx_off = reloc_start - index_count * 2`)
- **Layouts de Vértice Comprovados (Xbox 360):**
  - **Estático (`28` bytes, início em `0x164`):** `pos (3×f32)` + `normal (DEC3N u32)` + `tangent (u32)` + `binormal (u32)` + `uv0 (2×f16)`
  - **Com Skinning (`48` bytes, início em `0x198 + bone_count * 8`):** `pos (3×f32)` + `normal (u32)` + `tangent (u32)` + `binormal (u32)` + `uv0 (2×f16)` + `color (4×f16)` + `bone_indices (4×u8)` + `bone_weights (4×f16, soma = 1.0)`
- **Validação visual real (renderização ortográfica frente + lateral):**
  - `041_40100284_blk002.obj` (`1.453` vértices, `2.082` triângulos, `32` ossos) — personagem feminino de praia em A-pose perfeita + `.mtl` vinculado à textura `1024×1024` DXT1.
  - `042_401002A7_blk002.obj` (`1.210` vértices, `1.834` triângulos, `32` ossos) — personagem masculino de praia em A-pose perfeita.

---

## 6. Próxima Etapa Definida (Fase 2B)

1. Expandir `tools/04_extract_geom_meshes.py` para suportar **malhas multi-submesh** (cenários/arenas e personagens principais como **Blu** e **Jade**), além de exportar em **glTF 2.0 (`.glb`)** preservando texturas e pesos de esqueleto.
2. Localizar os hashcodes exatos dos `.edb` do **Blu**, **Jade**, demais personagens jogáveis e do **1º cenário/minigame alvo** (nosso *Vertical Slice*).
3. Mapear os formatos de textura restantes (ex.: `DXT5/BC3`) e extrair/converter os primeiros **áudios reais** (`MUSX` v10 `"XE__"` / `"WII_"`).
