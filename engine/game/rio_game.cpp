#include "rio_game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef __SWITCH__
#include <glad/glad.h>
#else
#include "../platform/windows/gl_loader_win.hpp"
#endif

namespace rio {

namespace {

struct CastDef {
    const char* id;
    const char* name;
};

constexpr CastDef kCastDefs[] = {
    {"blu",    "BLU"},
    {"jade",   "JADE"},
    {"rafael", "RAFAEL"},
    {"eva",    "EVA"},
    {"nico",   "NICO"},
    {"pedro",  "PEDRO"},
    {"nigel",  "NIGEL"},
    {"luiz",   "LUIZ"},
};

struct FruitDef {
    const char* id;
    const char* name;
    float scale;
    float points;
};

constexpr FruitDef kFruitDefs[] = {
    {"prop_apple",  "MACA",      2.7f, 10.0f},
    {"prop_banana", "BANANA",    2.5f, 15.0f},
    {"prop_orange", "LARANJA",   2.9f, 15.0f},
    {"prop_tomato", "TOMATE",    2.0f, 20.0f},
    {"prop_slice",  "FATIA",     4.0f, 25.0f},
    {"prop_melon",  "MELANCIA",  2.0f, 40.0f},
};

struct ArenaDef {
    const char* id;
    const char* name;
    float radius;
};

constexpr ArenaDef kArenaDefs[] = {
    {"arena_luiz",     "GARAGEM DO LUIZ",    4.6f},
    {"arena_rio",      "PRACA DO RIO",       6.0f},
    {"arena_carnaval", "AVENIDA CARNAVAL",   6.0f},
};

// Cores alinhadas 1-a-1 com as 4 placas curvas oficiais do HUD de Xbox 360:
// P1 = Azul (topo-esq), P2 = Verde (topo-dir), P3 = Amarelo (base-esq), P4 = Vermelho (base-dir)
const Color4 kPlayerColors[4] = {
    {0.16f, 0.58f, 1.00f, 1.0f},  // P1 Azul
    {0.20f, 0.86f, 0.34f, 1.0f},  // P2 Verde
    {1.00f, 0.84f, 0.12f, 1.0f},  // P3 Amarelo
    {0.98f, 0.24f, 0.24f, 1.0f},  // P4 Vermelho
};

const Vec3 kPlayerVec3[4] = {
    {0.16f, 0.58f, 1.00f},
    {0.20f, 0.86f, 0.34f},
    {1.00f, 0.84f, 0.12f},
    {0.98f, 0.24f, 0.24f},
};

const Color4 kLaneColors[4] = {
    {0.18f, 0.64f, 1.00f, 1.0f},
    {0.22f, 0.88f, 0.42f, 1.0f},
    {1.00f, 0.84f, 0.16f, 1.0f},
    {0.98f, 0.28f, 0.28f, 1.0f},
};

const Color4 kOutlineDark{0.04f, 0.10f, 0.24f, 1.0f};
const Color4 kOutlineGreen{0.05f, 0.22f, 0.06f, 1.0f};
const Color4 kOutlineWarm{0.28f, 0.10f, 0.02f, 1.0f};

const char* kMinigameNames[3] = {
    "CHUVA DE FRUTAS",
    "REI DO CARNAVAL",
    "SAMBA RITMO"
};

float wrap_angle(float a) {
    while (a > 3.14159265f) a -= 6.28318530f;
    while (a < -3.14159265f) a += 6.28318530f;
    return a;
}

GpuTexture load_ui_tex(GlRenderer& renderer, const std::string& path, bool clamp_uv = true) {
    TextureData td;
    if (load_rtex(path, td)) {
        return renderer.upload_texture(td, clamp_uv);
    }
    return {};
}

}  // namespace

float RioGame::rand01() {
    rng_state_ ^= rng_state_ << 13;
    rng_state_ ^= rng_state_ >> 17;
    rng_state_ ^= rng_state_ << 5;
    return static_cast<float>(rng_state_ & 0xFFFFu) / 65535.0f;
}

bool RioGame::init(const std::string& assets_dir) {
    if (!renderer_.init() || !ui_.init()) return false;
    audio_.init(assets_dir);

    // 1. Fonte cartoon oficial de Rio (0x401001F6)
    tex_font_ = load_ui_tex(renderer_, assets_dir + "/ui/rio_font.rtex", true);
    RioFontData rfnt;
    if (tex_font_.id && load_rfnt(assets_dir + "/ui/rio_font.rfnt", rfnt)) {
        ui_.set_rio_font(rfnt, tex_font_.id);
        std::printf("[FONT OK] Fonte oficial Rio carregada (%zu glifos)\n", rfnt.glyphs.size());
    }

    // 2. Pacote oficial de UI, logo, botoes, retratos e HUD do Xbox 360
    tex_logo_rio_     = load_ui_tex(renderer_, assets_dir + "/ui/logo_rio.rtex", true);
    tex_bg_yellow_    = load_ui_tex(renderer_, assets_dir + "/ui/bg_yellow.rtex", false);  // Repetivel!
    tex_bg_confetti_  = load_ui_tex(renderer_, assets_dir + "/ui/bg_confetti.rtex", true);
    tex_banner_beach_ = load_ui_tex(renderer_, assets_dir + "/ui/banner_beach.rtex", true);
    tex_buttons_      = load_ui_tex(renderer_, assets_dir + "/ui/buttons.rtex", true);
    tex_scroll_panel_ = load_ui_tex(renderer_, assets_dir + "/ui/scroll_panel.rtex", true);
    tex_monkey_panel_ = load_ui_tex(renderer_, assets_dir + "/ui/monkey_panel.rtex", true);
    tex_feathers_     = load_ui_tex(renderer_, assets_dir + "/ui/feathers.rtex", true);
    tex_portraits_    = load_ui_tex(renderer_, assets_dir + "/ui/hud_portraits.rtex", true);
    tex_hud_bars_     = load_ui_tex(renderer_, assets_dir + "/ui/hud_bars.rtex", true);
    tex_hud_badges_[0] = load_ui_tex(renderer_, assets_dir + "/ui/hud_badge_blue.rtex", true);
    tex_hud_badges_[1] = load_ui_tex(renderer_, assets_dir + "/ui/hud_badge_green.rtex", true);
    tex_hud_badges_[2] = load_ui_tex(renderer_, assets_dir + "/ui/hud_badge_yellow.rtex", true);
    tex_hud_badges_[3] = load_ui_tex(renderer_, assets_dir + "/ui/hud_badge_red.rtex", true);
    tex_hud_timer_    = load_ui_tex(renderer_, assets_dir + "/ui/hud_timer.rtex", true);
    tex_hud_pill_     = load_ui_tex(renderer_, assets_dir + "/ui/hud_pill_blue.rtex", true);
    tex_thumbs_[0]    = load_ui_tex(renderer_, assets_dir + "/ui/thumb_luiz.rtex", true);
    tex_thumbs_[1]    = load_ui_tex(renderer_, assets_dir + "/ui/thumb_beach.rtex", true);
    tex_thumbs_[2]    = load_ui_tex(renderer_, assets_dir + "/ui/thumb_samba.rtex", true);

    // 3. Carrega os 8 personagens RMDL v2 + RTEX HD + arte HD transparente
    for (const auto& def : kCastDefs) {
        ModelData md;
        TextureData td;
        if (!load_rmdl(assets_dir + "/" + def.id + ".rmdl", md)) continue;
        CharacterAsset ca;
        ca.id = def.id;
        ca.name = def.name;
        ca.mesh = renderer_.upload_skinned_mesh(md);
        if (load_rtex(assets_dir + "/" + def.id + "_diffuse.rtex", td)) {
            ca.texture = renderer_.upload_texture(td, false);
        }
        ca.art_hd = load_ui_tex(renderer_, assets_dir + "/ui/art_" + std::string(def.id) + ".rtex", true);
        ca.loaded = true;
        chars_.push_back(ca);
    }

    // 4. Carrega os 6 modelos 3D reais de frutas tropicais (ZERO esferas!)
    for (const auto& fdef : kFruitDefs) {
        ModelData md;
        TextureData td;
        if (!load_rmdl(assets_dir + "/" + fdef.id + ".rmdl", md)) continue;
        FruitPropAsset fa;
        fa.id = fdef.id;
        fa.name = fdef.name;
        fa.render_scale = fdef.scale;
        fa.points = fdef.points;
        fa.mesh = renderer_.upload_prop_mesh(md);
        if (load_rtex(assets_dir + "/" + fdef.id + "_diffuse.rtex", td)) {
            fa.texture = renderer_.upload_texture(td, false);
        }
        fa.loaded = true;
        fruit_props_.push_back(fa);
    }

    // 5. Carrega as 3 arenas 3D reais multi-texturizadas HD
    for (const auto& adef : kArenaDefs) {
        SceneData sd;
        ArenaAsset aa;
        aa.id = adef.id;
        aa.name = adef.name;
        aa.play_radius = adef.radius;
        if (load_rsce(assets_dir + "/" + adef.id + ".rsce", sd)) {
            aa.scene = renderer_.upload_scene(sd);
            // Garagem do Luiz tem centro natural em (0, 0, 0) no espaco do mundo original!
            aa.center_x = (std::string(adef.id) == "arena_luiz") ? 0.0f : 0.5f * (sd.bbox_min[0] + sd.bbox_max[0]);
            aa.center_z = (std::string(adef.id) == "arena_luiz") ? 0.0f : 0.5f * (sd.bbox_min[2] + sd.bbox_max[2]);
            aa.floor_y = 0.02f;
            std::printf("[ARENA OK] %s: %zu batches, %zu texturas HD\n",
                        adef.name, aa.scene.batches.size(), aa.scene.textures.size());
        }
        arenas_.push_back(std::move(aa));
    }

    // 6. Carrega beatmaps ritmicos reais (.tsv)
    for (int i = 0; i < 5; ++i) {
        std::vector<RhythmNote> notes;
        if (load_rhythm_tsv(assets_dir + "/rhythm/rhythm_" + std::to_string(i) + ".tsv", notes, 52.0f)) {
            rhythm_tracks_.push_back(std::move(notes));
        }
    }

    std::printf("[RIO GAME V3] Pronto: %zu chars, %zu frutas 3D reais, %zu arenas HD, %zu beatmaps\n",
                chars_.size(), fruit_props_.size(), arenas_.size(), rhythm_tracks_.size());

    audio_.play_music("menu");
    state_ = GameState::Title;
    return !chars_.empty();
}

void RioGame::shutdown() {
    audio_.shutdown();
    renderer_.destroy_texture(tex_font_);
    renderer_.destroy_texture(tex_logo_rio_);
    renderer_.destroy_texture(tex_bg_yellow_);
    renderer_.destroy_texture(tex_bg_confetti_);
    renderer_.destroy_texture(tex_banner_beach_);
    renderer_.destroy_texture(tex_buttons_);
    renderer_.destroy_texture(tex_scroll_panel_);
    renderer_.destroy_texture(tex_monkey_panel_);
    renderer_.destroy_texture(tex_feathers_);
    renderer_.destroy_texture(tex_portraits_);
    renderer_.destroy_texture(tex_hud_bars_);
    for (auto& b : tex_hud_badges_) renderer_.destroy_texture(b);
    renderer_.destroy_texture(tex_hud_timer_);
    renderer_.destroy_texture(tex_hud_pill_);
    for (auto& t : tex_thumbs_) renderer_.destroy_texture(t);

    for (auto& c : chars_) {
        renderer_.destroy_mesh(c.mesh);
        renderer_.destroy_texture(c.texture);
        renderer_.destroy_texture(c.art_hd);
    }
    for (auto& fp : fruit_props_) {
        renderer_.destroy_mesh(fp.mesh);
        renderer_.destroy_texture(fp.texture);
    }
    for (auto& a : arenas_) {
        renderer_.destroy_scene(a.scene);
    }
    chars_.clear();
    fruit_props_.clear();
    arenas_.clear();
    ui_.shutdown();
    renderer_.shutdown();
}

void RioGame::force_state_for_test(GameState st) {
    if (st == GameState::PlayingFruits) {
        start_minigame(MinigameType::Fruits);
    } else if (st == GameState::PlayingCrown) {
        start_minigame(MinigameType::Crown);
    } else if (st == GameState::PlayingSamba) {
        start_minigame(MinigameType::Samba);
    } else {
        state_ = st;
    }
}

void RioGame::start_minigame(MinigameType type) {
    active_minigame_ = type;
    int nchars = static_cast<int>(chars_.size());
    if (nchars == 0) return;

    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.02f);
    const Vec3 spawns[4] = {
        {-2.0f, floor_y,  1.8f},
        { 2.0f, floor_y,  1.8f},
        {-2.0f, floor_y, -1.6f},
        { 2.0f, floor_y, -1.6f},
    };

    for (int i = 0; i < 4; ++i) {
        BirdActor& a = actors_[i];
        a = BirdActor{};
        a.player_slot = i;
        a.is_human = (i < human_players_);
        a.char_idx = (selected_char_ + i) % nchars;
        a.pos = spawns[i];
        a.yaw = std::atan2(-a.pos.x, -a.pos.z);
        a.grounded = true;
    }

    fruits_.clear();
    fruit_spawn_timer_ = 0.0f;
    match_elapsed_ = 0.0f;
    crown_holder_ = -1;
    crown_steal_cd_ = 0.0f;
    crown_pos_ = {0.0f, floor_y + 0.65f, 0.0f};
    cam_focus_ = {0.0f, floor_y + 0.35f, 0.0f};

    if (type == MinigameType::Fruits) {
        state_ = GameState::PlayingFruits;
        match_timer_ = 60.0f;
        // Spawna 12 frutas reais ja pousadas e algumas caindo para acao imediata!
        for (int i = 0; i < 12; ++i) {
            spawn_fruit();
            if (i < 8 && !fruits_.empty()) {
                fruits_.back().pos.y = floor_y + 0.30f;
                fruits_.back().vel = {0.0f, 0.0f, 0.0f};
            }
        }
        audio_.play_music("game");
    } else if (type == MinigameType::Crown) {
        state_ = GameState::PlayingCrown;
        match_timer_ = 60.0f;
        audio_.play_music("game");
    } else {
        state_ = GameState::PlayingSamba;
        match_timer_ = 50.0f;
        samba_time_ = 0.0f;
        samba_hits_ = 0;
        samba_total_ = 0;
        samba_feedback_.clear();
        samba_feedback_timer_ = 0.0f;
        for (int i = 0; i < 4; ++i) {
            actors_[i].pos = {-2.2f + i * 1.15f, floor_y, 0.4f};
            actors_[i].yaw = 0.15f;
            lane_flash_[i] = 0.0f;
        }
        if (!rhythm_tracks_.empty()) {
            samba_notes_ = rhythm_tracks_[0];
            for (auto& n : samba_notes_) { n.hit = false; n.missed = false; }
        } else {
            samba_notes_.clear();
            for (int k = 0; k < 80; ++k) {
                samba_notes_.push_back({1.5f + k * 0.55f, k % 4, 60, false, false});
            }
        }
        audio_.play_music("samba");
    }
    audio_.play_sfx(SfxType::UiConfirm);
}

void RioGame::spawn_fruit() {
    float r_max = (!arenas_.empty() ? arenas_[selected_arena_].play_radius - 0.5f : 4.2f);
    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.02f);
    float ang = rand01() * 6.2831853f;
    float dist = std::sqrt(rand01()) * r_max;
    Collectible c;
    c.pos = {std::cos(ang) * dist, floor_y + 3.0f + rand01() * 2.2f, std::sin(ang) * dist};
    c.vel = {0.0f, -1.8f, 0.0f};
    c.spin = rand01() * 6.28f;
    float roll = rand01();
    int ntypes = std::max(1, static_cast<int>(fruit_props_.size()));
    if (roll > 0.88f) c.kind = std::min(5, ntypes - 1);      // Melancia inteira (+40 + turbo!)
    else if (roll > 0.72f) c.kind = std::min(4, ntypes - 1); // Fatia de melancia (+25)
    else if (roll > 0.54f) c.kind = std::min(3, ntypes - 1); // Tomate (+20)
    else if (roll > 0.36f) c.kind = std::min(2, ntypes - 1); // Laranja (+15)
    else if (roll > 0.18f) c.kind = std::min(1, ntypes - 1); // Banana (+15)
    else c.kind = 0;                                         // Maca (+10)
    fruits_.push_back(c);
}

void RioGame::update(const FrameInput& in, float dt) {
    global_time_ += dt;
    if (in.toggle_wireframe) wireframe_ = !wireframe_;

    switch (state_) {
        case GameState::Title:         update_title(in, dt); break;
        case GameState::Setup:         update_setup(in, dt); break;
        case GameState::PlayingFruits: update_arena_gameplay(in, dt, false); break;
        case GameState::PlayingCrown:  update_arena_gameplay(in, dt, true); break;
        case GameState::PlayingSamba:  update_samba(in, dt); break;
        case GameState::Results:       update_results(in, dt); break;
        case GameState::Gallery:       update_gallery(in, dt); break;
    }
}

void RioGame::update_title(const FrameInput& in, float dt) {
    (void)dt;
    constexpr int kItems = 6;
    if (in.ui_up) {
        title_cursor_ = (title_cursor_ + kItems - 1) % kItems;
        audio_.play_sfx(SfxType::UiMove);
    }
    if (in.ui_down) {
        title_cursor_ = (title_cursor_ + 1) % kItems;
        audio_.play_sfx(SfxType::UiMove);
    }
    if (in.ui_confirm) {
        audio_.play_sfx(SfxType::UiConfirm);
        switch (title_cursor_) {
            case 0: state_ = GameState::Setup; setup_row_ = 0; break;
            case 1: start_minigame(MinigameType::Fruits); break;
            case 2: start_minigame(MinigameType::Crown); break;
            case 3: start_minigame(MinigameType::Samba); break;
            case 4: state_ = GameState::Gallery; break;
            case 5: wants_quit_ = true; break;
        }
    }
}

void RioGame::update_setup(const FrameInput& in, float dt) {
    (void)dt;
    constexpr int kRows = 5;
    if (in.ui_up) {
        setup_row_ = (setup_row_ + kRows - 1) % kRows;
        audio_.play_sfx(SfxType::UiMove);
    }
    if (in.ui_down) {
        setup_row_ = (setup_row_ + 1) % kRows;
        audio_.play_sfx(SfxType::UiMove);
    }
    int dir = (in.ui_right ? 1 : 0) - (in.ui_left ? 1 : 0);
    if (dir != 0) {
        audio_.play_sfx(SfxType::UiMove);
        if (setup_row_ == 0 && !chars_.empty()) {
            selected_char_ = (selected_char_ + dir + static_cast<int>(chars_.size())) % static_cast<int>(chars_.size());
        } else if (setup_row_ == 1 && !arenas_.empty()) {
            selected_arena_ = (selected_arena_ + dir + static_cast<int>(arenas_.size())) % static_cast<int>(arenas_.size());
        } else if (setup_row_ == 2) {
            int m = (static_cast<int>(active_minigame_) + dir + 3) % 3;
            active_minigame_ = static_cast<MinigameType>(m);
        } else if (setup_row_ == 3) {
            human_players_ = std::clamp(human_players_ + dir, 1, 4);
        }
    }
    if (in.ui_back) {
        audio_.play_sfx(SfxType::UiMove);
        state_ = GameState::Title;
        return;
    }
    if (in.ui_confirm) {
        start_minigame(active_minigame_);
    }
}

void RioGame::compute_bot_input(BirdActor& bot, int idx, PlayerInput& out, float dt, bool crown_mode) {
    bot.ai_think -= dt;
    if (bot.ai_think <= 0.0f) {
        bot.ai_think = 0.20f + rand01() * 0.25f;
        if (crown_mode) {
            if (crown_holder_ == idx) {
                Vec3 flee{0.0f, 0.0f, 0.0f};
                for (int j = 0; j < 4; ++j) {
                    if (j == idx) continue;
                    Vec3 d = bot.pos - actors_[j].pos;
                    float len = std::sqrt(d.x * d.x + d.z * d.z) + 0.01f;
                    flee = flee + Vec3{d.x / (len * len), 0.0f, d.z / (len * len)};
                }
                bot.ai_target = bot.pos + Vec3{flee.x * 3.0f, 0.0f, flee.z * 3.0f};
            } else if (crown_holder_ >= 0) {
                bot.ai_target = actors_[crown_holder_].pos;
            } else {
                bot.ai_target = crown_pos_;
            }
        } else {
            float best_val = -1e9f;
            Vec3 best_p = {0.0f, bot.pos.y, 0.0f};
            for (const auto& f : fruits_) {
                if (!f.active) continue;
                float dx = f.pos.x - bot.pos.x;
                float dz = f.pos.z - bot.pos.z;
                float dist = std::sqrt(dx * dx + dz * dz);
                float pts = (f.kind < static_cast<int>(fruit_props_.size())) ? fruit_props_[f.kind].points : 10.0f;
                float val = pts - dist * 2.5f;
                if (val > best_val) {
                    best_val = val;
                    best_p = f.pos;
                }
            }
            bot.ai_target = best_p;
        }
    }

    float dx = bot.ai_target.x - bot.pos.x;
    float dz = bot.ai_target.z - bot.pos.z;
    float dist = std::sqrt(dx * dx + dz * dz);
    if (dist > 0.25f) {
        out.move_x = dx / dist;
        out.move_y = -dz / dist;
    }
    if (bot.grounded && dist < 2.0f && bot.ai_target.y > bot.pos.y + 0.55f) {
        out.jump_pressed = true;
    }
    if (!bot.grounded && bot.vel.y < 0.0f) {
        out.jump_held = true;
    }
    if (bot.dash_cooldown <= 0.0f && dist > 1.4f && dist < 3.5f && rand01() < 0.04f) {
        out.dash_pressed = true;
    }
}

void RioGame::step_actor_physics(BirdActor& a, const PlayerInput& pin, float dt, float radius, float floor_y) {
    if (a.dash_cooldown > 0.0f) a.dash_cooldown -= dt;
    if (a.dash_timer > 0.0f) a.dash_timer -= dt;
    if (a.stun_timer > 0.0f) a.stun_timer -= dt;
    if (a.speed_boost > 0.0f) a.speed_boost -= dt;
    if (a.flap_anim > 0.0f) a.flap_anim = std::max(0.0f, a.flap_anim - dt * 2.5f);
    if (a.combo_timer > 0.0f) {
        a.combo_timer -= dt;
        if (a.combo_timer <= 0.0f) a.combo = 0;
    }

    float mx = pin.move_x;
    float mz = -pin.move_y;
    float mag = std::sqrt(mx * mx + mz * mz);
    if (mag > 1.0f) { mx /= mag; mz /= mag; mag = 1.0f; }

    float max_speed = 4.9f + (a.speed_boost > 0.0f ? 2.1f : 0.0f);
    if (a.stun_timer <= 0.0f) {
        if (pin.dash_pressed && a.dash_cooldown <= 0.0f) {
            a.dash_timer = 0.22f;
            a.dash_cooldown = 1.05f;
            a.flap_anim = 1.0f;
            float dir_x = (mag > 0.15f) ? mx : std::sin(a.yaw);
            float dir_z = (mag > 0.15f) ? mz : std::cos(a.yaw);
            a.vel.x = dir_x * 11.2f;
            a.vel.z = dir_z * 11.2f;
            if (a.is_human) audio_.play_sfx(SfxType::Dash);
        }

        if (a.dash_timer <= 0.0f) {
            float accel = a.grounded ? 18.0f : 9.0f;
            a.vel.x += (mx * max_speed - a.vel.x) * std::min(1.0f, accel * dt);
            a.vel.z += (mz * max_speed - a.vel.z) * std::min(1.0f, accel * dt);
        }

        if (pin.jump_pressed && a.grounded) {
            a.vel.y = 6.2f;
            a.grounded = false;
            a.flap_anim = 1.0f;
            if (a.is_human) audio_.play_sfx(SfxType::Jump);
        }
    } else {
        a.vel.x *= std::max(0.0f, 1.0f - 5.0f * dt);
        a.vel.z *= std::max(0.0f, 1.0f - 5.0f * dt);
    }

    bool gliding = (!a.grounded && a.vel.y < 0.0f && pin.jump_held && a.stun_timer <= 0.0f);
    float gravity = gliding ? 4.2f : 16.5f;
    a.vel.y -= gravity * dt;
    if (gliding && a.vel.y < -1.6f) a.vel.y = -1.6f;

    a.pos.x += a.vel.x * dt;
    a.pos.y += a.vel.y * dt;
    a.pos.z += a.vel.z * dt;

    if (a.pos.y <= floor_y) {
        a.pos.y = floor_y;
        a.vel.y = 0.0f;
        a.grounded = true;
    }

    // Limite retangular suave dentro da area livre da garagem / arena
    a.pos.x = std::clamp(a.pos.x, -radius, radius);
    a.pos.z = std::clamp(a.pos.z, -radius * 0.88f, radius * 0.88f);

    float hspeed = std::sqrt(a.vel.x * a.vel.x + a.vel.z * a.vel.z);
    if (hspeed > 0.35f) {
        float target_yaw = std::atan2(a.vel.x, a.vel.z);
        float diff = wrap_angle(target_yaw - a.yaw);
        a.yaw += diff * std::min(1.0f, 12.0f * dt);
        a.turn_lean += (std::clamp(diff * 1.4f, -1.0f, 1.0f) - a.turn_lean) * std::min(1.0f, 10.0f * dt);
    } else {
        a.turn_lean *= std::max(0.0f, 1.0f - 8.0f * dt);
    }
}

void RioGame::update_arena_gameplay(const FrameInput& in, float dt, bool crown_mode) {
    if (in.ui_back) {
        audio_.play_sfx(SfxType::UiMove);
        audio_.play_music("menu");
        state_ = GameState::Title;
        return;
    }

    float radius = (!arenas_.empty() ? arenas_[selected_arena_].play_radius : 4.6f);
    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.02f);

    match_elapsed_ += dt;
    match_timer_ -= dt;
    if (match_timer_ <= 0.0f) {
        match_timer_ = 0.0f;
        results_cursor_ = 0;
        state_ = GameState::Results;
        audio_.play_sfx(SfxType::Victory);
        return;
    }

    if (crown_steal_cd_ > 0.0f) crown_steal_cd_ -= dt;

    for (int i = 0; i < 4; ++i) {
        PlayerInput pin{};
        if (actors_[i].is_human) {
            pin = in.players[i];
        } else {
            compute_bot_input(actors_[i], i, pin, dt, crown_mode);
        }
        step_actor_physics(actors_[i], pin, dt, radius, floor_y);
    }

    // Colisao entre personagens + Dash
    for (int i = 0; i < 4; ++i) {
        for (int j = i + 1; j < 4; ++j) {
            Vec3 d = actors_[j].pos - actors_[i].pos;
            float dist = std::sqrt(d.x * d.x + d.z * d.z);
            if (dist < 0.72f && dist > 1e-4f && std::fabs(d.y) < 0.8f) {
                float nx = d.x / dist, nz = d.z / dist;
                float push = (0.72f - dist) * 0.5f;
                actors_[i].pos.x -= nx * push;
                actors_[i].pos.z -= nz * push;
                actors_[j].pos.x += nx * push;
                actors_[j].pos.z += nz * push;

                auto handle_hit = [&](int attacker, int victim, float sign) {
                    if (actors_[attacker].dash_timer > 0.0f && actors_[victim].stun_timer <= 0.0f) {
                        actors_[victim].vel.x = sign * nx * 8.5f;
                        actors_[victim].vel.z = sign * nz * 8.5f;
                        actors_[victim].vel.y = 3.2f;
                        actors_[victim].grounded = false;
                        actors_[victim].stun_timer = 0.45f;
                        if (crown_mode && crown_holder_ == victim && crown_steal_cd_ <= 0.0f) {
                            crown_holder_ = attacker;
                            crown_steal_cd_ = 1.25f;
                            actors_[attacker].score += 15.0f;
                            audio_.play_sfx(SfxType::CrownSteal);
                        } else if (!crown_mode && actors_[victim].score >= 15.0f) {
                            actors_[victim].score -= 15.0f;
                            Collectible drop;
                            drop.pos = actors_[victim].pos + Vec3{0.0f, 0.8f, 0.0f};
                            drop.vel = {-sign * nx * 2.5f, 4.0f, -sign * nz * 2.5f};
                            drop.kind = 0;
                            fruits_.push_back(drop);
                            audio_.play_sfx(SfxType::Pickup, 0.8f);
                        }
                    }
                };
                handle_hit(i, j, 1.0f);
                handle_hit(j, i, -1.0f);
            }
        }
    }

    if (crown_mode) {
        if (crown_holder_ < 0) {
            for (int i = 0; i < 4; ++i) {
                Vec3 d = actors_[i].pos - crown_pos_;
                if (d.x * d.x + d.z * d.z < 0.78f * 0.78f && std::fabs(d.y) < 1.2f) {
                    crown_holder_ = i;
                    crown_steal_cd_ = 1.0f;
                    audio_.play_sfx(SfxType::CrownSteal);
                    break;
                }
            }
        } else {
            actors_[crown_holder_].score += 14.0f * dt;
            crown_pos_ = actors_[crown_holder_].pos + Vec3{0.0f, 1.15f, 0.0f};
        }
    } else {
        fruit_spawn_timer_ -= dt;
        if (fruit_spawn_timer_ <= 0.0f && fruits_.size() < 16) {
            fruit_spawn_timer_ = 0.70f;
            spawn_fruit();
        }
        for (auto& f : fruits_) {
            if (!f.active) continue;
            f.age += dt;
            f.spin += dt * 1.9f;
            if (f.pos.y > floor_y + 0.30f || f.vel.y > 0.0f) {
                f.vel.y -= 9.5f * dt;
                f.pos = f.pos + f.vel * dt;
                if (f.pos.y <= floor_y + 0.30f) {
                    f.pos.y = floor_y + 0.30f;
                    if (std::fabs(f.vel.y) > 1.8f) {
                        f.vel.y = -f.vel.y * 0.38f;  // Quique elastico suave da fruta!
                    } else {
                        f.vel = {0.0f, 0.0f, 0.0f};
                    }
                }
            }
            for (int i = 0; i < 4; ++i) {
                Vec3 d = actors_[i].pos - f.pos;
                if (d.x * d.x + d.z * d.z < 0.76f * 0.76f && std::fabs(d.y) < 1.0f) {
                    f.active = false;
                    actors_[i].combo++;
                    actors_[i].combo_timer = 3.0f;
                    float base_pts = (f.kind < static_cast<int>(fruit_props_.size())) ? fruit_props_[f.kind].points : 10.0f;
                    float mult = 1.0f + std::min(1.0f, (actors_[i].combo - 1) * 0.15f);
                    actors_[i].score += base_pts * mult;
                    if (f.kind == 5) actors_[i].speed_boost = 4.0f;
                    if (actors_[i].is_human) {
                        audio_.play_sfx(f.kind >= 4 ? SfxType::PickupGold : SfxType::Pickup,
                                        1.0f + std::min(0.6f, actors_[i].combo * 0.07f));
                    }
                    break;
                }
            }
        }
        fruits_.erase(
            std::remove_if(fruits_.begin(), fruits_.end(), [](const Collectible& c) { return !c.active || c.age > 18.0f; }),
            fruits_.end()
        );
    }

    // Camera estilo party game oficial (mostra a garagem inteira e acompanha suavemente o P1)
    Vec3 target_focus = actors_[0].pos * 0.38f + Vec3{0.0f, floor_y + 0.35f, 0.0f} * 0.62f;
    cam_focus_ = cam_focus_ + (target_focus - cam_focus_) * std::min(1.0f, 4.5f * dt);
}

void RioGame::update_samba(const FrameInput& in, float dt) {
    if (in.ui_back) {
        audio_.play_sfx(SfxType::UiMove);
        audio_.play_music("menu");
        state_ = GameState::Title;
        return;
    }

    samba_time_ += dt;
    match_timer_ = std::max(0.0f, 50.0f - samba_time_);
    if (samba_feedback_timer_ > 0.0f) samba_feedback_timer_ -= dt;
    for (int l = 0; l < 4; ++l) {
        lane_flash_[l] = std::max(0.0f, lane_flash_[l] - dt * 5.0f);
    }

    for (int lane = 0; lane < 4; ++lane) {
        if (!in.players[0].lane_pressed[lane]) continue;
        lane_flash_[lane] = 1.0f;
        int best_i = -1;
        float best_err = 0.22f;
        for (int i = 0; i < static_cast<int>(samba_notes_.size()); ++i) {
            const auto& n = samba_notes_[i];
            if (n.hit || n.missed || n.lane != lane) continue;
            float err = std::fabs(n.time_sec - samba_time_);
            if (err < best_err) {
                best_err = err;
                best_i = i;
            }
        }
        if (best_i >= 0) {
            samba_notes_[best_i].hit = true;
            samba_hits_++;
            samba_total_++;
            actors_[0].combo++;
            actors_[0].flap_anim = 1.0f;
            if (best_err < 0.085f) {
                actors_[0].score += 50.0f + actors_[0].combo * 4.0f;
                samba_feedback_ = "PERFEITO!";
                audio_.play_sfx(SfxType::NotePerfect, 1.0f + lane * 0.08f);
            } else {
                actors_[0].score += 25.0f + actors_[0].combo * 2.0f;
                samba_feedback_ = "BOM!";
                audio_.play_sfx(SfxType::Pickup, 1.0f + lane * 0.06f);
            }
            samba_feedback_timer_ = 0.65f;
        } else {
            actors_[0].combo = 0;
            samba_feedback_ = "FORA DO RITMO!";
            samba_feedback_timer_ = 0.5f;
            audio_.play_sfx(SfxType::NoteMiss);
        }
    }

    for (auto& n : samba_notes_) {
        if (!n.hit && !n.missed && samba_time_ > n.time_sec + 0.22f) {
            n.missed = true;
            samba_total_++;
            actors_[0].combo = 0;
            samba_feedback_ = "ERROU!";
            samba_feedback_timer_ = 0.45f;
            for (int r = 1; r < 4; ++r) {
                if (rand01() < (0.68f + r * 0.05f)) {
                    actors_[r].score += 38.0f;
                    actors_[r].flap_anim = 0.8f;
                }
            }
        }
    }

    for (int i = 0; i < 4; ++i) {
        actors_[i].flap_anim = std::max(0.0f, actors_[i].flap_anim - dt * 2.5f);
    }

    if (samba_time_ >= 50.0f) {
        results_cursor_ = 0;
        state_ = GameState::Results;
        audio_.play_sfx(SfxType::Victory);
    }
}

void RioGame::update_results(const FrameInput& in, float dt) {
    (void)dt;
    if (in.ui_up) { results_cursor_ = (results_cursor_ + 2) % 3; audio_.play_sfx(SfxType::UiMove); }
    if (in.ui_down) { results_cursor_ = (results_cursor_ + 1) % 3; audio_.play_sfx(SfxType::UiMove); }
    if (in.ui_confirm) {
        if (results_cursor_ == 0) {
            start_minigame(static_cast<MinigameType>((static_cast<int>(active_minigame_) + 1) % 3));
        } else if (results_cursor_ == 1) {
            start_minigame(active_minigame_);
        } else {
            audio_.play_music("menu");
            state_ = GameState::Title;
        }
    }
    if (in.ui_back) {
        audio_.play_music("menu");
        state_ = GameState::Title;
    }
}

void RioGame::update_gallery(const FrameInput& in, float dt) {
    if (in.ui_back) {
        audio_.play_sfx(SfxType::UiMove);
        state_ = GameState::Title;
        return;
    }
    if (in.toggle_anim) gallery_anim_ = !gallery_anim_;
    if (in.reset_cam) { gal_yaw_ = 0.35f; gal_pitch_ = 0.14f; gal_dist_ = 1.55f; }
    if (in.ui_right && !chars_.empty()) {
        selected_char_ = (selected_char_ + 1) % static_cast<int>(chars_.size());
        audio_.play_sfx(SfxType::UiMove);
    }
    if (in.ui_left && !chars_.empty()) {
        selected_char_ = (selected_char_ + static_cast<int>(chars_.size()) - 1) % static_cast<int>(chars_.size());
        audio_.play_sfx(SfxType::UiMove);
    }
    if (std::fabs(in.cam_lx) > 0.08f) gal_yaw_ += in.cam_lx * 2.2f * dt;
    else if (gallery_anim_) gal_yaw_ += 0.45f * dt;
    if (std::fabs(in.cam_ly) > 0.08f) gal_pitch_ = std::clamp(gal_pitch_ + in.cam_ly * 1.5f * dt, -1.0f, 1.1f);
    if (std::fabs(in.cam_zoom) > 0.05f) gal_dist_ = std::clamp(gal_dist_ - in.cam_zoom * 1.6f * dt, 0.5f, 4.5f);
}

void RioGame::draw_actor_3d(
    const BirdActor& a,
    const Mat4& view,
    const Mat4& proj,
    const Vec3& cam_pos,
    bool has_crown,
    float dance_energy
) {
    if (a.char_idx < 0 || a.char_idx >= static_cast<int>(chars_.size())) return;
    const auto& ca = chars_[a.char_idx];
    float hspeed = std::sqrt(a.vel.x * a.vel.x + a.vel.z * a.vel.z);

    AnimPoseParams ap{};
    ap.time = global_time_ + a.player_slot * 0.7f;
    ap.move_speed = std::clamp(hspeed / 5.0f, 0.0f, 1.0f);
    ap.airborne = a.grounded ? 0.0f : 1.0f;
    ap.flap_boost = a.flap_anim;
    ap.dance_energy = dance_energy;
    ap.turn_lean = a.turn_lean;

    std::array<Mat4, kMaxBones> bones{};
    renderer_.build_bird_bones(ca.mesh, ap, bones);

    float min_y = ca.mesh.bbox_min[1];
    float char_scale = 1.45f;
    Mat4 model = Mat4::multiply(
        Mat4::translate(a.pos.x, a.pos.y - min_y * char_scale, a.pos.z),
        Mat4::multiply(Mat4::rotate_y(a.yaw), Mat4::scale(char_scale))
    );
    Vec3 tint = (a.stun_timer > 0.0f && static_cast<int>(global_time_ * 20.0f) % 2 == 0)
        ? Vec3{1.0f, 0.55f, 0.55f}
        : (has_crown ? Vec3{1.15f, 1.08f, 0.85f} : Vec3{1.0f, 1.0f, 1.0f});

    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.02f);
    // Sombra suave no piso real + anel fino oficial do Xbox 360 sob o personagem!
    renderer_.draw_shadow_blob(view, proj, {a.pos.x, floor_y + 0.015f, a.pos.z}, 0.36f, 0.38f);
    renderer_.draw_ring(view, proj, {a.pos.x, floor_y + 0.022f, a.pos.z}, has_crown ? 0.62f : 0.44f,
                        has_crown ? Vec3{1.0f, 0.88f, 0.14f} : kPlayerVec3[a.player_slot]);

    renderer_.draw_skinned_mesh(ca.mesh, ca.texture, model, view, proj, cam_pos, bones, wireframe_, tint);
}

void RioGame::render_arena_world(int width, int height, bool crown_mode, bool samba_mode) {
    float aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1));
    Mat4 proj = Mat4::perspective(54.0f * 3.14159265f / 180.0f, aspect, 0.1f, 180.0f);

    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.02f);
    // Camera posicionada DENTRO da garagem (abaixo das vigas do teto!) igual a captura oficial de Xbox 360
    Vec3 cam_pos = samba_mode
        ? Vec3{-0.2f, floor_y + 1.55f, 4.9f}
        : Vec3{cam_focus_.x * 0.65f, floor_y + 3.85f, cam_focus_.z * 0.45f + 5.45f};
    Vec3 look_at = samba_mode
        ? Vec3{-0.4f, floor_y + 0.65f, 0.0f}
        : Vec3{cam_focus_.x * 0.55f, floor_y + 0.50f, cam_focus_.z * 0.40f - 1.35f};

    Mat4 view = Mat4::look_at(cam_pos, look_at, {0.0f, 1.0f, 0.0f});

    // Desenha a ARENA 3D REAL HD (SEM disco amarelo artificial! O piso real de concreto 1024x1024 esta na cena!)
    if (!arenas_.empty() && arenas_[selected_arena_].scene.loaded) {
        const auto& ar = arenas_[selected_arena_];
        Mat4 scene_model = Mat4::translate(-ar.center_x, 0.0f, -ar.center_z);
        renderer_.draw_scene(ar.scene, scene_model, view, proj, cam_pos, wireframe_);
    }

    // Desenha itens REAIS 3D (6 modelos originais de frutas tropicais — ZERO esferas!)
    if (crown_mode && !fruit_props_.empty()) {
        // Usa a Melancia Dourada / Trofeu real em 3D
        const auto& trophy = fruit_props_.back();
        float bob = std::sin(global_time_ * 4.5f) * 0.12f;
        Mat4 cm = Mat4::multiply(
            Mat4::translate(crown_pos_.x, crown_pos_.y + bob, crown_pos_.z),
            Mat4::multiply(Mat4::rotate_y(global_time_ * 2.5f), Mat4::scale(trophy.render_scale * 1.15f))
        );
        renderer_.draw_static_mesh(trophy.mesh, trophy.texture, cm, view, proj, cam_pos, wireframe_, {1.25f, 1.05f, 0.35f});
        if (crown_holder_ < 0) {
            renderer_.draw_ring(view, proj, {crown_pos_.x, floor_y + 0.03f, crown_pos_.z}, 0.72f, {1.0f, 0.88f, 0.16f});
        }
    } else if (!samba_mode && !fruit_props_.empty()) {
        for (const auto& f : fruits_) {
            if (!f.active) continue;
            int idx = f.kind % static_cast<int>(fruit_props_.size());
            const auto& fp = fruit_props_[idx];
            if (!fp.loaded) continue;

            float bob = std::sin(global_time_ * 3.8f + f.pos.x * 1.7f) * 0.06f;
            float s = fp.render_scale;
            // Sombra de contato da fruta no piso de concreto real
            float h_above = std::max(0.0f, f.pos.y - floor_y);
            float sh_r = std::max(0.14f, 0.30f - h_above * 0.04f);
            renderer_.draw_shadow_blob(view, proj, {f.pos.x, floor_y + 0.015f, f.pos.z}, sh_r, 0.34f);

            Mat4 fm = Mat4::multiply(
                Mat4::translate(f.pos.x, f.pos.y + bob, f.pos.z),
                Mat4::multiply(Mat4::rotate_y(f.spin), Mat4::scale(s))
            );
            renderer_.draw_static_mesh(fp.mesh, fp.texture, fm, view, proj, cam_pos, wireframe_);
        }
    }

    // Desenha os 4 personagens com GPU skinning real!
    for (int i = 0; i < 4; ++i) {
        float dance = samba_mode ? (0.45f + std::min(0.55f, actors_[i].combo * 0.08f)) : 0.0f;
        draw_actor_3d(actors_[i], view, proj, cam_pos, crown_mode && crown_holder_ == i, dance);
    }
}

void RioGame::draw_bg_floral(int width, int height) {
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);
    if (tex_bg_yellow_.id) {
        float rep_x = w / 460.0f;
        float rep_y = h / 460.0f;
        float scroll = global_time_ * 0.015f;
        ui_.draw_texture_uv(tex_bg_yellow_.id, 0.0f, 0.0f, w, h, scroll, scroll * 0.5f, scroll + rep_x, scroll * 0.5f + rep_y);
    } else {
        ui_.draw_rect(0.0f, 0.0f, w, h, {0.98f, 0.78f, 0.12f, 1.0f});
    }
}

void RioGame::draw_bg_confetti(int width, int height) {
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);
    if (tex_bg_confetti_.id) {
        ui_.draw_texture(tex_bg_confetti_.id, 0.0f, 0.0f, w, h);
    } else {
        ui_.draw_rect(0.0f, 0.0f, w, h, {0.16f, 0.56f, 0.90f, 1.0f});
    }
}

void RioGame::draw_rio_button(float x, float y, float w, float h, bool selected, const std::string& label, float font_px) {
    float pop = selected ? 6.0f : 0.0f;
    float bx = x + (selected ? 8.0f : 0.0f);
    float by = y - pop * 0.3f;
    float bw = w + pop;
    float bh = h + pop * 0.6f;

    // Botao oficial desenhado a mao de Rio (0x4010006D blk001): verde (topo) = selecionado, azul (base) = normal!
    if (tex_buttons_.id) {
        float v0 = selected ? 0.015f : 0.515f;
        float v1 = selected ? 0.480f : 0.980f;
        ui_.draw_texture_uv(tex_buttons_.id, bx, by, bw, bh, 0.01f, v0, 0.99f, v1);
    } else {
        ui_.draw_panel(bx, by, bw, bh,
                       selected ? Color4{0.35f, 0.82f, 0.12f, 0.96f} : Color4{0.10f, 0.56f, 0.88f, 0.92f},
                       {1.0f, 1.0f, 1.0f, 0.95f}, 2.5f);
    }

    // Pena oficial de Rio apontando para a opcao selecionada!
    if (selected && tex_feathers_.id) {
        float bob = std::sin(global_time_ * 7.5f) * 5.0f;
        ui_.draw_texture_uv(tex_feathers_.id, bx - 54.0f + bob, by + (bh - 34.0f) * 0.5f, 52.0f, 34.0f,
                            0.02f, 0.015f, 0.97f, 0.228f);
    }

    Color4 fill = selected ? Color4{1.0f, 0.99f, 0.72f, 1.0f} : Color4{1.0f, 1.0f, 1.0f, 1.0f};
    Color4 outl = selected ? kOutlineGreen : kOutlineDark;
    ui_.draw_text_centered_px(bx + bw * 0.5f, by + (bh - font_px) * 0.5f - 2.0f, font_px, fill, outl, label, 0.03f);
}

void RioGame::draw_portrait_oval(int char_idx, float x, float y, float size) {
    // 0x4010006C blk008 (512x256):
    // Linha 0: Blu (0), Jade (1), Nico (4)
    // Linha 1: Rafael (2), Eva (3), Pedro (5)
    struct UvRect { float u0, v0, u1, v1; };
    static const UvRect kPortraits[6] = {
        {0.002f, 0.031f, 0.244f, 0.492f},  // 0: Blu
        {0.254f, 0.031f, 0.494f, 0.492f},  // 1: Jade
        {0.002f, 0.516f, 0.244f, 0.984f},  // 2: Rafael
        {0.254f, 0.516f, 0.494f, 0.984f},  // 3: Eva
        {0.516f, 0.031f, 0.732f, 0.492f},  // 4: Nico
        {0.516f, 0.516f, 0.732f, 0.984f},  // 5: Pedro
    };
    if (char_idx >= 0 && char_idx < 6 && tex_portraits_.id) {
        const auto& r = kPortraits[char_idx];
        ui_.draw_texture_uv(tex_portraits_.id, x, y, size, size, r.u0, r.v0, r.u1, r.v1);
    } else if (char_idx >= 0 && char_idx < static_cast<int>(chars_.size()) && chars_[char_idx].art_hd.id) {
        ui_.draw_texture(chars_[char_idx].art_hd.id, x, y, size, size);
    }
}

void RioGame::render(int width, int height) {
    renderer_.begin_frame(width, height);

    if (state_ == GameState::PlayingFruits) {
        render_arena_world(width, height, false, false);
        render_arena_hud(width, height, false);
    } else if (state_ == GameState::PlayingCrown) {
        render_arena_world(width, height, true, false);
        render_arena_hud(width, height, true);
    } else if (state_ == GameState::PlayingSamba) {
        render_arena_world(width, height, false, true);
        render_samba_hud(width, height);
    } else if (state_ == GameState::Title) {
        render_title_ui(width, height);
    } else {
        // Fundo oficial azul confete / tropical 2D ATRAS do personagem 3D vivo!
        ui_.begin(width, height);
        if (state_ == GameState::Gallery) {
            draw_bg_confetti(width, height);
        } else {
            draw_bg_confetti(width, height);
        }
        ui_.end();
        glClear(GL_DEPTH_BUFFER_BIT);

        float aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1));
        Mat4 proj = Mat4::perspective(42.0f * 3.14159265f / 180.0f, aspect, 0.05f, 150.0f);

        int show_char = selected_char_;
        if (state_ == GameState::Results) {
            int best = 0;
            for (int i = 1; i < 4; ++i) if (actors_[i].score > actors_[best].score) best = i;
            show_char = actors_[best].char_idx;
        }
        if (show_char < 0 || show_char >= static_cast<int>(chars_.size())) show_char = 0;
        const auto& ca = chars_[show_char];

        float yaw = (state_ == GameState::Gallery) ? gal_yaw_ : (0.35f + global_time_ * 0.55f);
        float pitch = (state_ == GameState::Gallery) ? gal_pitch_ : 0.10f;
        float dist = (state_ == GameState::Gallery) ? gal_dist_ : 2.15f;
        float x_shift = (state_ == GameState::Setup) ? -0.58f : ((state_ == GameState::Results) ? -0.55f : 0.0f);

        Vec3 cam_pos{
            dist * std::cos(pitch) * std::sin(yaw) + x_shift,
            dist * std::sin(pitch) + 0.04f,
            dist * std::cos(pitch) * std::cos(yaw)
        };
        Mat4 view = Mat4::look_at(cam_pos, {x_shift, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});

        float cx = 0.5f * (ca.mesh.bbox_min[0] + ca.mesh.bbox_max[0]);
        float cy = 0.5f * (ca.mesh.bbox_min[1] + ca.mesh.bbox_max[1]);
        float cz = 0.5f * (ca.mesh.bbox_min[2] + ca.mesh.bbox_max[2]);
        renderer_.draw_shadow_blob(view, proj, {0.0f, ca.mesh.bbox_min[1] - cy - 0.02f, 0.0f}, 0.48f, 0.35f);

        AnimPoseParams ap{};
        ap.time = global_time_;
        ap.dance_energy = (state_ == GameState::Results) ? 1.0f : (gallery_anim_ ? 0.38f : 0.0f);
        ap.airborne = (state_ == GameState::Results) ? 0.35f : 0.0f;
        std::array<Mat4, kMaxBones> bones{};
        if (state_ == GameState::Gallery && !gallery_anim_) {
            for (auto& m : bones) m = Mat4::identity();
        } else {
            renderer_.build_bird_bones(ca.mesh, ap, bones);
        }

        Mat4 model = Mat4::translate(-cx, -cy, -cz);
        renderer_.draw_skinned_mesh(ca.mesh, ca.texture, model, view, proj, cam_pos, bones, wireframe_);

        if (state_ == GameState::Setup) render_setup_ui(width, height);
        else if (state_ == GameState::Results) render_results_ui(width, height);
        else if (state_ == GameState::Gallery) render_gallery_ui(width, height);
    }
}

void RioGame::render_title_ui(int width, int height) {
    ui_.begin(width, height);
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);

    // 1. Fundo floral amarelo oficial do Rio (Xbox 360)
    draw_bg_floral(width, height);

    // 2. Painel azul tropical translucido (oficial 0x4010006D blk009) enquadrando o menu esquerdo
    if (tex_monkey_panel_.id) {
        ui_.draw_texture(tex_monkey_panel_.id, 38.0f, 190.0f, 496.0f, h - 222.0f, {1.0f, 1.0f, 1.0f, 0.94f});
    }

    // 3. Logo Oficial HD "Rio" (0x40100078 blk083) no topo esquerdo
    float logo_bob = std::sin(global_time_ * 2.4f) * 4.0f;
    if (tex_logo_rio_.id) {
        ui_.draw_texture(tex_logo_rio_.id, 84.0f, 10.0f + logo_bob, 404.0f, 202.0f);
    }

    // 4. Artes HD oficiais de Blu, Jade e Nico voando a direita (estilo capa/menu oficial!)
    if (!chars_.empty() && chars_[0].art_hd.id) {
        float b_bob = std::sin(global_time_ * 2.8f) * 10.0f;
        ui_.draw_texture(chars_[0].art_hd.id, w - 710.0f, 24.0f + b_bob, 670.0f, 335.0f);
    }
    if (chars_.size() > 1 && chars_[1].art_hd.id) {
        float j_bob = std::cos(global_time_ * 2.5f) * 8.0f;
        ui_.draw_texture(chars_[1].art_hd.id, w - 410.0f, 270.0f + j_bob, 370.0f, 370.0f);
    }
    if (chars_.size() > 4 && chars_[4].art_hd.id) {
        float n_bob = std::sin(global_time_ * 3.4f + 1.2f) * 7.0f;
        ui_.draw_texture(chars_[4].art_hd.id, w - 700.0f, 320.0f + n_bob, 230.0f, 230.0f);
    }

    // 5. Miniatura oficial Xbox 360 da fase correspondente ao item focado (canto inferior direito)
    int thumb_idx = (title_cursor_ == 3) ? 2 : ((title_cursor_ == 2) ? 1 : 0);
    if (tex_thumbs_[thumb_idx].id) {
        ui_.draw_texture(tex_thumbs_[thumb_idx].id, w - 392.0f, h - 228.0f, 356.0f, 200.0f);
    }

    // 6. 6 Botoes oficiais desenhados a mao (verde/azul) com fonte cartoon oficial!
    const char* items[6] = {
        "JOGAR FESTA",
        "CHUVA DE FRUTAS",
        "REI DO CARNAVAL",
        "SAMBA RITMO",
        "GALERIA 3D",
        "SAIR"
    };
    float bx = 86.0f;
    float by = 228.0f;
    float bw = 400.0f;
    float bh = 62.0f;
    for (int i = 0; i < 6; ++i) {
        draw_rio_button(bx, by + i * 70.0f, bw, bh, i == title_cursor_, items[i], 25.0f);
    }

    // Dica discreta na base com fonte oficial
    ui_.draw_text_px(58.0f, h - 38.0f, 20.0f, {1.0f, 0.98f, 0.85f, 1.0f}, kOutlineWarm,
                     "SETAS MOVER   ENTER CONFIRMAR");
    ui_.end();
}

void RioGame::render_setup_ui(int width, int height) {
    ui_.begin(width, height);
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);

    // Painel azul tropical oficial a esquerda
    if (tex_monkey_panel_.id) {
        ui_.draw_texture(tex_monkey_panel_.id, 38.0f, 34.0f, 610.0f, h - 68.0f, {1.0f, 1.0f, 1.0f, 0.95f});
    }

    ui_.draw_text_centered_px(343.0f, 64.0f, 38.0f, {1.0f, 0.92f, 0.22f, 1.0f}, kOutlineDark, "MODO FESTA");

    std::string vals[5] = {
        "PERSONAGEM: " + (chars_.empty() ? std::string("-") : chars_[selected_char_].name),
        "ARENA: " + (arenas_.empty() ? std::string("-") : arenas_[selected_arena_].name),
        "JOGO: " + std::string(kMinigameNames[static_cast<int>(active_minigame_)]),
        "JOGADORES: " + std::to_string(human_players_) + "P + " + std::to_string(4 - human_players_) + " IA",
        "COMECAR PARTIDA!"
    };

    float ry = 136.0f;
    for (int i = 0; i < 5; ++i) {
        draw_rio_button(78.0f, ry, 526.0f, 70.0f, i == setup_row_, vals[i], i == 4 ? 29.0f : 23.0f);
        ry += 88.0f;
    }

    // Miniatura oficial da fase selecionada no canto inferior direito
    int tidx = (active_minigame_ == MinigameType::Samba) ? 2 : (selected_arena_ % 3);
    if (tex_thumbs_[tidx].id) {
        ui_.draw_texture(tex_thumbs_[tidx].id, w - 344.0f, h - 208.0f, 308.0f, 174.0f);
    }

    ui_.draw_text_centered_px(343.0f, h - 98.0f, 18.0f, {1.0f, 1.0f, 1.0f, 1.0f}, kOutlineDark,
                              "WASD CORRER   ESPACO PULAR   SHIFT DASH");
    ui_.draw_text_centered_px(343.0f, h - 70.0f, 18.0f, {1.0f, 0.95f, 0.65f, 1.0f}, kOutlineDark,
                              "SETAS TROCAR   ENTER JOGAR   ESC VOLTAR");
    ui_.end();
}

void RioGame::render_arena_hud(int width, int height, bool crown_mode) {
    ui_.begin(width, height);
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);

    // 4 PLACAS CURVAS OFICIAIS DE PONTUACAO NOS 4 CANTOS DA TELA (EXATAMENTE COMO NO XBOX 360!)
    // P1 Azul (topo-esq, retrato a esquerda), P2 Verde (topo-dir, retrato a direita),
    // P3 Amarelo (base-esq, retrato a esquerda), P4 Vermelho (base-dir, retrato a direita)
    const float bw = 270.0f;
    const float bh = 135.0f;
    struct CornerSpec { float x, y; bool portrait_left; };
    const CornerSpec corners[4] = {
        {16.0f,          8.0f,          true},   // P1 Azul (Topo Esq)
        {w - bw - 16.0f, 8.0f,          false},  // P2 Verde (Topo Dir)
        {16.0f,          h - bh - 8.0f, true},   // P3 Amarelo (Base Esq)
        {w - bw - 16.0f, h - bh - 8.0f, false},  // P4 Vermelho (Base Dir)
    };

    for (int i = 0; i < 4; ++i) {
        const auto& c = corners[i];
        if (tex_hud_badges_[i].id) {
            ui_.draw_texture(tex_hud_badges_[i].id, c.x, c.y, bw, bh);
        }

        // Retrato oval oficial encaixado perfeitamente no circulo da placa!
        float psize = 78.0f;
        float px = c.portrait_left ? (c.x + 12.0f) : (c.x + bw - psize - 16.0f);
        float py = c.y + 22.0f;
        draw_portrait_oval(actors_[i].char_idx, px, py, psize);

        // Pontuacao grande na fonte cartoon oficial do Rio dentro da barra curva
        char sc_buf[24];
        std::snprintf(sc_buf, sizeof(sc_buf), "%d", static_cast<int>(actors_[i].score));
        float text_cx = c.portrait_left ? (c.x + 174.0f) : (c.x + 96.0f);
        ui_.draw_text_centered_px(text_cx, c.y + 26.0f, 34.0f, {1.0f, 1.0f, 1.0f, 1.0f}, kOutlineDark, sc_buf, 0.02f);

        // Nome do personagem / tag P1..IA em destaque
        std::string nm = (actors_[i].char_idx < static_cast<int>(chars_.size())) ? chars_[actors_[i].char_idx].name : "?";
        if (crown_mode && crown_holder_ == i) nm = "REI " + nm + "!";
        ui_.draw_text_centered_px(text_cx, c.y + 72.0f, 19.0f, {1.0f, 0.96f, 0.65f, 1.0f}, kOutlineDark, nm, 0.02f);
    }

    // PLACA FESTIVA OFICIAL DO TIMER NO TOPO CENTRAL (0x4010006C blk046: caixa azul com estrelas e serpentinas!)
    float tw = 152.0f, th = 152.0f;
    float tx = w * 0.5f - tw * 0.5f;
    float ty = -8.0f;
    if (tex_hud_timer_.id) {
        ui_.draw_texture(tex_hud_timer_.id, tx, ty, tw, th);
    }
    char tm_buf[16];
    std::snprintf(tm_buf, sizeof(tm_buf), "%02d", static_cast<int>(std::ceil(match_timer_)));
    Color4 tcol = (match_timer_ <= 10.0f) ? Color4{1.0f, 0.36f, 0.25f, 1.0f} : Color4{1.0f, 0.96f, 0.42f, 1.0f};
    ui_.draw_text_centered_px(w * 0.5f, ty + 62.0f, 44.0f, tcol, kOutlineDark, tm_buf, 0.02f);

    // Feedback de Combo do P1
    if (actors_[0].combo >= 2 && !crown_mode) {
        float pop = 1.0f + std::sin(global_time_ * 12.0f) * 0.06f;
        ui_.draw_text_centered_px(w * 0.5f, 142.0f, 30.0f * pop, {1.0f, 0.92f, 0.20f, 1.0f}, kOutlineWarm,
                                  "COMBO X" + std::to_string(actors_[0].combo) + "!");
    }

    // Aviso de controles discreto apenas nos primeiros 5 segundos (sem poluir a arena!)
    if (match_elapsed_ < 5.0f) {
        float a = std::clamp((5.0f - match_elapsed_) * 0.8f, 0.0f, 1.0f);
        ui_.draw_text_centered_px(w * 0.5f, h - 42.0f, 20.0f, {1.0f, 1.0f, 1.0f, a}, {0.04f, 0.10f, 0.24f, a},
                                  "WASD CORRER   ESPACO PULAR   SHIFT DASH");
    }
    ui_.end();
}

void RioGame::render_samba_hud(int width, int height) {
    ui_.begin(width, height);
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);

    // Pista de notas musicais a direita usando painel oficial azul tropical
    float track_w = 348.0f;
    float tx = w - track_w - 34.0f;
    float ty = 86.0f;
    float th = h - 140.0f;
    float hit_y = ty + th - 68.0f;

    if (tex_monkey_panel_.id) {
        ui_.draw_texture(tex_monkey_panel_.id, tx - 10.0f, ty - 10.0f, track_w + 20.0f, th + 20.0f, {0.85f, 0.92f, 1.0f, 0.92f});
    } else {
        ui_.draw_panel(tx, ty, track_w, th, {0.04f, 0.12f, 0.28f, 0.85f}, {1.0f, 0.88f, 0.18f, 0.95f}, 3.0f);
    }

    float lw = track_w / 4.0f;
    const char* keys_lbl[4] = {"A", "S", "D", "F"};
    for (int l = 0; l < 4; ++l) {
        float lx = tx + l * lw;
        ui_.draw_rect(lx + 3.0f, ty + 6.0f, lw - 6.0f, th - 12.0f,
                      {kLaneColors[l].r, kLaneColors[l].g, kLaneColors[l].b, 0.12f + lane_flash_[l] * 0.32f});
        ui_.draw_panel(lx + 10.0f, hit_y - 18.0f, lw - 20.0f, 38.0f,
                       {kLaneColors[l].r, kLaneColors[l].g, kLaneColors[l].b, 0.42f + lane_flash_[l] * 0.55f},
                       {1.0f, 1.0f, 1.0f, 0.95f}, 2.5f);
        ui_.draw_text_centered_px(lx + lw * 0.5f, hit_y - 12.0f, 24.0f, {1, 1, 1, 1}, kOutlineDark, keys_lbl[l]);
    }

    const float lookahead = 2.0f;
    for (const auto& n : samba_notes_) {
        if (n.hit || n.missed) continue;
        float dt_note = n.time_sec - samba_time_;
        if (dt_note < -0.25f || dt_note > lookahead) continue;
        float prog = 1.0f - (dt_note / lookahead);
        float ny = ty + 16.0f + prog * (hit_y - (ty + 16.0f));
        float lx = tx + n.lane * lw;
        // Usa penas coloridas oficiais do Rio como notas musicais!
        if (tex_feathers_.id) {
            int fidx = (n.lane == 0) ? 1 : (n.lane == 1 ? 3 : (n.lane == 2 ? 2 : 0));
            float fv0 = fidx * 0.25f + 0.015f;
            float fv1 = fidx * 0.25f + 0.230f;
            ui_.draw_texture_uv(tex_feathers_.id, lx + 8.0f, ny - 18.0f, lw - 16.0f, 36.0f, 0.02f, fv0, 0.97f, fv1);
        } else {
            ui_.draw_panel(lx + 14.0f, ny - 11.0f, lw - 28.0f, 22.0f, kLaneColors[n.lane], {1, 1, 1, 0.95f}, 2.0f);
        }
    }

    // Placar oficial a esquerda (placa curva P1 + caixa festiva do timer)
    if (tex_hud_badges_[0].id) {
        ui_.draw_texture(tex_hud_badges_[0].id, 22.0f, 18.0f, 300.0f, 150.0f);
    }
    draw_portrait_oval(actors_[0].char_idx, 36.0f, 44.0f, 84.0f);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(actors_[0].score));
    ui_.draw_text_centered_px(214.0f, 48.0f, 38.0f, {1, 1, 1, 1}, kOutlineDark, buf);
    ui_.draw_text_centered_px(214.0f, 96.0f, 22.0f, {1.0f, 0.94f, 0.40f, 1.0f}, kOutlineDark,
                              "COMBO X" + std::to_string(actors_[0].combo));

    // Timer festivo central
    if (tex_hud_timer_.id) {
        ui_.draw_texture(tex_hud_timer_.id, w * 0.5f - 76.0f, -6.0f, 152.0f, 152.0f);
    }
    std::snprintf(buf, sizeof(buf), "%02d", static_cast<int>(std::ceil(match_timer_)));
    ui_.draw_text_centered_px(w * 0.5f, 56.0f, 44.0f, {1.0f, 0.96f, 0.42f, 1.0f}, kOutlineDark, buf);

    if (samba_feedback_timer_ > 0.0f && !samba_feedback_.empty()) {
        ui_.draw_text_centered_px(tx + track_w * 0.5f, ty - 48.0f, 34.0f, {1.0f, 0.94f, 0.22f, 1.0f}, kOutlineWarm, samba_feedback_);
    }

    ui_.draw_text_centered_px(w * 0.5f, h - 38.0f, 20.0f, {1.0f, 1.0f, 1.0f, 1.0f}, kOutlineDark,
                              "APERTE A S D F NO RITMO DO CARNAVAL!");
    ui_.end();
}

void RioGame::render_results_ui(int width, int height) {
    ui_.begin(width, height);
    float h = static_cast<float>(height);

    int order[4] = {0, 1, 2, 3};
    std::sort(order, order + 4, [&](int a, int b) { return actors_[a].score > actors_[b].score; });

    if (tex_monkey_panel_.id) {
        ui_.draw_texture(tex_monkey_panel_.id, 42.0f, 34.0f, 620.0f, h - 68.0f, {1.0f, 1.0f, 1.0f, 0.96f});
    }
    ui_.draw_text_centered_px(352.0f, 60.0f, 40.0f, {1.0f, 0.92f, 0.18f, 1.0f}, kOutlineWarm, "PODIO FINAL!");

    // 4 barras oficiais de placar (0x4010006C blk027: amarelo, verde, vermelho, azul)
    float ry = 128.0f;
    for (int rank = 0; rank < 4; ++rank) {
        int idx = order[rank];
        if (tex_hud_bars_.id) {
            float bv0 = (rank * 0.25f) + 0.025f;
            float bv1 = (rank * 0.25f) + 0.242f;
            ui_.draw_texture_uv(tex_hud_bars_.id, 78.0f, ry, 548.0f, 68.0f, 0.005f, bv0, 0.992f, bv1);
        }
        draw_portrait_oval(actors_[idx].char_idx, 90.0f, ry + 5.0f, 58.0f);
        std::string cname = (actors_[idx].char_idx < static_cast<int>(chars_.size())) ? chars_[actors_[idx].char_idx].name : "?";
        char line[96];
        std::snprintf(line, sizeof(line), "#%d %s", rank + 1, cname.c_str());
        ui_.draw_text_px(162.0f, ry + 18.0f, 28.0f, {1, 1, 1, 1}, kOutlineDark, line);

        std::snprintf(line, sizeof(line), "%d PTS", static_cast<int>(actors_[idx].score));
        float sw = ui_.measure_text_px(28.0f, line);
        ui_.draw_text_px(604.0f - sw, ry + 18.0f, 28.0f, {1.0f, 0.98f, 0.72f, 1.0f}, kOutlineDark, line);
        ry += 78.0f;
    }

    const char* opts[3] = {"PROXIMO MINIGAME", "JOGAR NOVAMENTE", "MENU PRINCIPAL"};
    ry += 16.0f;
    for (int i = 0; i < 3; ++i) {
        draw_rio_button(124.0f, ry, 456.0f, 56.0f, i == results_cursor_, opts[i], 23.0f);
        ry += 66.0f;
    }
    ui_.end();
}

void RioGame::render_gallery_ui(int width, int height) {
    ui_.begin(width, height);
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);
    std::string cname = chars_.empty() ? "-" : chars_[selected_char_].name;

    if (tex_hud_pill_.id) {
        ui_.draw_texture_uv(tex_hud_pill_.id, 28.0f, 18.0f, 440.0f, 74.0f, 0.0f, 0.0f, 1.0f, 0.50f);
    }
    ui_.draw_text_centered_px(248.0f, 34.0f, 34.0f, {1.0f, 0.95f, 0.35f, 1.0f}, kOutlineDark,
                              cname + "  " + std::to_string(selected_char_ + 1) + "-" + std::to_string(chars_.size()));

    ui_.draw_text_centered_px(w * 0.5f, h - 42.0f, 20.0f, {1.0f, 1.0f, 1.0f, 1.0f}, kOutlineDark,
                              "SETAS TROCAR   WASD CAMERA   ESPACO ASAS   ESC MENU");
    ui_.end();
}

std::string RioGame::window_status_title(double fps) const {
    const char* st = "MENU";
    if (state_ == GameState::Setup) st = "MODO FESTA";
    else if (state_ == GameState::PlayingFruits) st = "CHUVA DE FRUTAS";
    else if (state_ == GameState::PlayingCrown) st = "REI DO CARNAVAL";
    else if (state_ == GameState::PlayingSamba) st = "SAMBA RITMO";
    else if (state_ == GameState::Results) st = "PODIO";
    else if (state_ == GameState::Gallery) st = "GALERIA 3D";

    char buf[160];
    std::snprintf(buf, sizeof(buf), "Rio: The Video Game — Definitive Edition [PC] | %s | %.0f FPS", st, fps);
    return std::string(buf);
}

}  // namespace rio
