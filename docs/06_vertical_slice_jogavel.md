# Fase 4 & 5 — Vertical Slice Jogável (Arenas 3D, GPU Skinning, Áudio MUSX Real e 3 Minigames)

> **Status:** Compilado com **0 warnings / 0 erros** para **Windows x64** (`rio_definitive.exe`) e **Nintendo Switch ARM64** (`rio_definitive.nro`, 6,4 MB), e validado visualmente em GPU OpenGL 3.3 Core.

---

## 1. Sistemas Implementados nesta Etapa

### 1.1. GPU Linear Blend Skinning Real (`RMDL v2`, 96 Ossos)
- `tools/06_build_switch_assets.py` agora exporta vértices de **52 bytes** contendo `bone_ids[4]` e `bone_weights[4]` reais extraídos do vertex buffer `48 B` do Xbox 360 + centroides 3D de todos os 96 ossos.
- `engine/renderer/gl_renderer.cpp` aplica skinning em GPU (`uniform mat4 uBones[96]`) animando **asas esquerda/direita com flexão progressiva**, **pernas alternando na corrida**, **cauda balançando** e **pescoço/cabeça** (incluindo o bloco facial `skinned_morph` acoplado ao slot de osso 95) em todos os **8 personagens** (*Blu, Jade, Rafael, Eva, Nico, Pedro, Nigel e Luiz*).

### 1.2. Arenas 3D Reais Multi-Texturizadas (`RSCE v1`)
- Ligação automática `EXMesh submesh -> material_hc -> EXMaterial -> textura difusa HD` com filtro de normal maps e descarte de blocos com stride não-canônico.
- **3 arenas reais** convertidas diretamente da ISO Xbox 360:
  - `arena_luiz.rsce` — **Garagem do Luiz (`0x4010027F`)**: 50.432 triângulos, 56 texturas HD, 49 batches (`12,50 MB`)
  - `arena_rio.rsce` — **Praça do Rio (`0x40100283`)**: 76 texturas HD, 24 batches
  - `arena_carnaval.rsce` — **Avenida Carnaval (`0x40100233`)**: 71 texturas HD, 8 batches

### 1.3. Áudio Original do Jogo (`MUSX v10` → `SDL2 Audio`)
- Validada decodificação 100% funcional dos bancos `DAT8` (`Eurocom DAT4 4-bit IMA ADPCM` 44,1 kHz) via `vgmstream-cli`:
  - `bgm_menu.wav` (de `0x5040061A`), `bgm_game.wav` (de `0x504008B6`), `bgm_samba.wav` (de `0x504006A3`).
- Mixer em tempo real em `engine/audio/audio_engine.{hpp,cpp}` tocando as trilhas originais em loop + efeitos sonoros instantâneos de pulo, dash, coleta com pitch crescente de combo, roubo de coroa, acerto de ritmo e fanfarra de vitória.

### 1.4. Interface 2D OpenGL + Menus + 3 Minigames Jogáveis (1–4P + Bots IA)
- **Tela de Título (`TITLE`):** Arte HD oficial do Blu (`title_blu.rtex`, `1024×1024` de `0x40100076`), Blu 3D animado sobre a Garagem do Luiz real, música tema original e menu completo.
- **Lobby de Configuração (`SETUP`):** Escolha de personagem (8 modelos 3D ao vivo), arena 3D real, minigame e quantidade de jogadores humanos (1–4P + preenchimento automático por Bots IA).
- **Minigame 1 — Chuva de Frutas (`PlayingFruits`):** Corrida, pulo + planar batendo asas, dash para derrubar frutas dos rivais, 4 tipos de itens (Manga, Melancia, Fruta Dourada, Pena Turbo), combos e placar 4P em 60s.
- **Minigame 2 — Rei do Carnaval (`PlayingCrown`):** Disputa pela Coroa Dourada flutuante com roubo por investida (`Dash`), aura dourada e pontuação contínua em 60s.
- **Minigame 3 — Samba Ritmo (`PlayingSamba`):** Carrega os **beatmaps rítmicos reais `.tsv`** (`0xFE000000..04`) extraídos do disco do jogo sincronizados com a trilha real `bgm_samba.wav`, pista de 4 notas coloridas, julgamento *Perfeito / Bom / Erro* e pássaros dançando em 3D!
- **Pódio 3D (`RESULTS`)** e **Galeria 3D (`GALLERY`)** integrados.

---

## 2. Controles (PC e Nintendo Switch)

| Ação | PC (Teclado / Mouse) | Nintendo Switch (Joy-Con / Pro) |
|---|---|---|
| Mover P1 | `W A S D` (ou Controle 1) | Analógico Esquerdo (P1..P4) |
| Mover P2 | Setas `↑ ↓ ← →` (ou Controle 2) | Analógico Esquerdo (P2) |
| Pular / Segurar p/ Planar | `Espaço` (P1) / `Enter` (P2) | `A` |
| Dash / Investida | `Shift Esq` (P1) / `Ctrl Dir` (P2) | `B` ou `ZR` |
| Notas do Samba Ritmo | `A S D F` ou `← ↓ ↑ →` | `Y B X A` ou D-Pad |
| Wireframe | `F` | `Y` (Galeria) |
| Voltar ao Menu | `ESC` | `B` / `-` (`+` sai) |
