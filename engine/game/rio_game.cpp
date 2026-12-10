#include "rio_game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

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

struct ArenaDef {
    const char* id;
    const char* name;
    float radius;
};

constexpr ArenaDef kArenaDefs[] = {
    {"arena_luiz",     "GARAGEM DO LUIZ",    5.6f},
    {"arena_rio",      "PRACA DO RIO",       6.5f},
    {"arena_carnaval", "AVENIDA CARNAVAL",   6.5f},
};

const Color4 kPlayerColors[4] = {
    {0.18f, 0.62f, 1.00f, 1.0f},  // P1 Azul Blu
    {1.00f, 0.82f, 0.16f, 1.0f},  // P2 Amarelo Nico
    {0.22f, 0.88f, 0.42f, 1.0f},  // P3 Verde Brasil
    {1.00f, 0.30f, 0.30f, 1.0f},  // P4 Vermelho Pedro
};

const Vec3 kPlayerVec3[4] = {
    {0.18f, 0.62f, 1.00f},
    {1.00f, 0.82f, 0.16f},
    {0.22f, 0.88f, 0.42f},
    {1.00f, 0.30f, 0.30f},
};

const Color4 kLaneColors[4] = {
    {0.20f, 0.68f, 1.00f, 1.0f},
    {0.22f, 0.88f, 0.44f, 1.0f},
    {1.00f, 0.84f, 0.18f, 1.0f},
    {1.00f, 0.32f, 0.32f, 1.0f},
};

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

    // 1. Carrega os 8 personagens RMDL v2 + RTEX HD
    for (const auto& def : kCastDefs) {
        ModelData md;
        TextureData td;
        if (!load_rmdl(assets_dir + "/" + def.id + ".rmdl", md)) continue;
        CharacterAsset ca;
        ca.id = def.id;
        ca.name = def.name;
        ca.mesh = renderer_.upload_skinned_mesh(md);
        if (load_rtex(assets_dir + "/" + def.id + "_diffuse.rtex", td)) {
            ca.texture = renderer_.upload_texture(td);
        }
        ca.loaded = true;
        chars_.push_back(ca);
    }

    // 2. Carrega arte de titulo HD
    {
        TextureData td;
        if (load_rtex(assets_dir + "/title_blu.rtex", td)) {
            title_art_ = renderer_.upload_texture(td);
        }
    }

    // 3. Carrega as 3 arenas 3D multi-texturizadas
    for (const auto& adef : kArenaDefs) {
        SceneData sd;
        ArenaAsset aa;
        aa.id = adef.id;
        aa.name = adef.name;
        aa.play_radius = adef.radius;
        if (load_rsce(assets_dir + "/" + adef.id + ".rsce", sd)) {
            aa.scene = renderer_.upload_scene(sd);
            aa.center_x = 0.5f * (sd.bbox_min[0] + sd.bbox_max[0]);
            aa.center_z = 0.5f * (sd.bbox_min[2] + sd.bbox_max[2]);
            aa.floor_y = 0.02f;  // Piso jogavel alinhado exatamente acima do chao 0.0 da arena!
            std::printf("[ARENA OK] %s: %zu batches, %zu texturas, centro=(%.1f, %.1f), floor=%.2f\n",
                        adef.name, aa.scene.batches.size(), aa.scene.textures.size(),
                        aa.center_x, aa.center_z, aa.floor_y);
        }
        arenas_.push_back(std::move(aa));
    }

    // 4. Carrega beatmaps ritmicos reais (.tsv)
    for (int i = 0; i < 5; ++i) {
        std::vector<RhythmNote> notes;
        if (load_rhythm_tsv(assets_dir + "/rhythm/rhythm_" + std::to_string(i) + ".tsv", notes, 52.0f)) {
            rhythm_tracks_.push_back(std::move(notes));
        }
    }
    std::printf("[RIO GAME] Pronto: %zu chars, %zu arenas, %zu beatmaps TSV\n",
                chars_.size(), arenas_.size(), rhythm_tracks_.size());

    audio_.play_music("menu");
    state_ = GameState::Title;
    return !chars_.empty();
}

void RioGame::shutdown() {
    audio_.shutdown();
    renderer_.destroy_texture(title_art_);
    for (auto& c : chars_) {
        renderer_.destroy_mesh(c.mesh);
        renderer_.destroy_texture(c.texture);
    }
    for (auto& a : arenas_) {
        renderer_.destroy_scene(a.scene);
    }
    chars_.clear();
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

    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.0f);
    const Vec3 spawns[4] = {
        {-2.2f, floor_y,  2.2f},
        { 2.2f, floor_y,  2.2f},
        {-2.2f, floor_y, -2.2f},
        { 2.2f, floor_y, -2.2f},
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
    crown_holder_ = -1;
    crown_steal_cd_ = 0.0f;
    crown_pos_ = {0.0f, floor_y + 0.65f, 0.0f};
    cam_focus_ = {0.0f, floor_y + 0.4f, 0.0f};

    if (type == MinigameType::Fruits) {
        state_ = GameState::PlayingFruits;
        match_timer_ = 60.0f;
        for (int i = 0; i < 12; ++i) spawn_fruit(true);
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
            actors_[i].pos = {-2.6f + i * 1.15f, floor_y, 0.2f};
            actors_[i].yaw = 0.22f;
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

void RioGame::spawn_fruit(bool golden_chance) {
    float r_max = (!arenas_.empty() ? arenas_[selected_arena_].play_radius - 0.8f : 5.0f);
    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.0f);
    float ang = rand01() * 6.2831853f;
    float dist = std::sqrt(rand01()) * r_max;
    Collectible c;
    c.pos = {std::cos(ang) * dist, floor_y + 3.2f + rand01() * 2.0f, std::sin(ang) * dist};
    c.vel = {0.0f, -1.8f, 0.0f};
    float roll = rand01();
    if (golden_chance && roll > 0.90f) c.kind = 3;       // Pena Turbo +50
    else if (golden_chance && roll > 0.72f) c.kind = 2;  // Fruta Dourada +35
    else if (roll > 0.42f) c.kind = 1;                   // Melancia +15
    else c.kind = 0;                                     // Manga +10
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
                // Foge do rival mais proximo!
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
            // Busca fruta de maior valor/proximidade
            float best_val = -1e9f;
            Vec3 best_p = {0.0f, bot.pos.y, 0.0f};
            for (const auto& f : fruits_) {
                if (!f.active) continue;
                float dx = f.pos.x - bot.pos.x;
                float dz = f.pos.z - bot.pos.z;
                float dist = std::sqrt(dx * dx + dz * dz);
                float val = (10.0f + f.kind * 14.0f) - dist * 2.3f;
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
        out.move_y = -dz / dist;  // move_y positivo = -Z (frente)
    }
    if (bot.grounded && dist < 2.2f && bot.ai_target.y > bot.pos.y + 0.55f) {
        out.jump_pressed = true;
    }
    if (!bot.grounded && bot.vel.y < 0.0f) {
        out.jump_held = true;
    }
    if (bot.dash_cooldown <= 0.0f && dist > 1.4f && dist < 3.6f && rand01() < 0.04f) {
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

    // Gravidade com planar de asas ao segurar Pulo no ar!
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

    // Mantem dentro da arena circular
    float d2 = a.pos.x * a.pos.x + a.pos.z * a.pos.z;
    if (d2 > radius * radius) {
        float d = std::sqrt(d2);
        a.pos.x = (a.pos.x / d) * radius;
        a.pos.z = (a.pos.z / d) * radius;
    }

    // Rotacao suave + inclinacao de curva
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

    float radius = (!arenas_.empty() ? arenas_[selected_arena_].play_radius : 5.6f);
    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.0f);

    match_timer_ -= dt;
    if (match_timer_ <= 0.0f) {
        match_timer_ = 0.0f;
        results_cursor_ = 0;
        state_ = GameState::Results;
        audio_.play_sfx(SfxType::Victory);
        return;
    }

    if (crown_steal_cd_ > 0.0f) crown_steal_cd_ -= dt;

    // 1. Atualiza fisica dos 4 personagens
    for (int i = 0; i < 4; ++i) {
        PlayerInput pin{};
        if (actors_[i].is_human) {
            pin = in.players[i];
        } else {
            compute_bot_input(actors_[i], i, pin, dt, crown_mode);
        }
        step_actor_physics(actors_[i], pin, dt, radius, floor_y);
    }

    // 2. Colisao entre personagens + Dash para roubar coroa / derrubar frutas!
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
                            drop.kind = 1;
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

    // 3. Logica especifica do minigame
    if (crown_mode) {
        if (crown_holder_ < 0) {
            for (int i = 0; i < 4; ++i) {
                Vec3 d = actors_[i].pos - crown_pos_;
                if (d.x * d.x + d.z * d.z < 0.75f * 0.75f && std::fabs(d.y) < 1.2f) {
                    crown_holder_ = i;
                    crown_steal_cd_ = 1.0f;
                    audio_.play_sfx(SfxType::CrownSteal);
                    break;
                }
            }
        } else {
            actors_[crown_holder_].score += 14.0f * dt;
            crown_pos_ = actors_[crown_holder_].pos + Vec3{0.0f, 1.05f, 0.0f};
        }
    } else {
        // Chuva de frutas e penas
        fruit_spawn_timer_ -= dt;
        if (fruit_spawn_timer_ <= 0.0f && fruits_.size() < 18) {
            fruit_spawn_timer_ = 0.65f;
            spawn_fruit(true);
        }
        for (auto& f : fruits_) {
            if (!f.active) continue;
            f.age += dt;
            if (f.pos.y > floor_y + 0.34f || f.vel.y > 0.0f) {
                f.vel.y -= 9.5f * dt;
                f.pos = f.pos + f.vel * dt;
                if (f.pos.y <= floor_y + 0.34f) {
                    f.pos.y = floor_y + 0.34f;
                    f.vel = {0.0f, 0.0f, 0.0f};
                }
            }
            for (int i = 0; i < 4; ++i) {
                Vec3 d = actors_[i].pos - f.pos;
                if (d.x * d.x + d.z * d.z < 0.72f * 0.72f && std::fabs(d.y) < 0.95f) {
                    f.active = false;
                    actors_[i].combo++;
                    actors_[i].combo_timer = 3.0f;
                    float base_pts = (f.kind == 3) ? 50.0f : (f.kind == 2 ? 35.0f : (f.kind == 1 ? 15.0f : 10.0f));
                    float mult = 1.0f + std::min(1.0f, (actors_[i].combo - 1) * 0.15f);
                    actors_[i].score += base_pts * mult;
                    if (f.kind == 3) actors_[i].speed_boost = 4.0f;
                    if (actors_[i].is_human) {
                        audio_.play_sfx(f.kind >= 2 ? SfxType::PickupGold : SfxType::Pickup,
                                        1.0f + std::min(0.6f, actors_[i].combo * 0.07f));
                    }
                    break;
                }
            }
        }
        fruits_.erase(
            std::remove_if(fruits_.begin(), fruits_.end(), [](const Collectible& c) { return !c.active || c.age > 16.0f; }),
            fruits_.end()
        );
    }

    // 4. Camera suave focada no P1 + centro da arena
    Vec3 target_focus = actors_[0].pos * 0.65f + Vec3{0.0f, floor_y + 0.35f, 0.0f} * 0.35f;
    cam_focus_ = cam_focus_ + (target_focus - cam_focus_) * std::min(1.0f, 5.0f * dt);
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

    // Checa aperto nas 4 pistas do P1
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
            samba_feedback_ = "FORA DO RITMO";
            samba_feedback_timer_ = 0.5f;
            audio_.play_sfx(SfxType::NoteMiss);
        }
    }

    // Notas que passaram da janela -> erro do P1 + simulacao dos 3 rivais no ritmo!
    for (auto& n : samba_notes_) {
        if (!n.hit && !n.missed && samba_time_ > n.time_sec + 0.22f) {
            n.missed = true;
            samba_total_++;
            actors_[0].combo = 0;
            samba_feedback_ = "ERROU!";
            samba_feedback_timer_ = 0.45f;
            // Rivais IA pontuam com precisao ~70-85%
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
    float char_scale = 1.35f;
    Mat4 model = Mat4::multiply(
        Mat4::translate(a.pos.x, a.pos.y - min_y * char_scale, a.pos.z),
        Mat4::multiply(Mat4::rotate_y(a.yaw), Mat4::scale(char_scale))
    );
    Vec3 tint = (a.stun_timer > 0.0f && static_cast<int>(global_time_ * 20.0f) % 2 == 0)
        ? Vec3{1.0f, 0.55f, 0.55f}
        : (has_crown ? Vec3{1.15f, 1.08f, 0.85f} : Vec3{1.0f, 1.0f, 1.0f});

    renderer_.draw_skinned_mesh(ca.mesh, ca.texture, model, view, proj, cam_pos, bones, wireframe_, tint);

    // Anel colorido identificador no chao abaixo do personagem
    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.0f);
    renderer_.draw_ring(view, proj, {a.pos.x, floor_y + 0.03f, a.pos.z}, has_crown ? 0.58f : 0.40f,
                        has_crown ? Vec3{1.0f, 0.86f, 0.15f} : kPlayerVec3[a.player_slot]);
}

void RioGame::render_arena_world(int width, int height, bool crown_mode, bool samba_mode) {
    float aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1));
    Mat4 proj = Mat4::perspective(48.0f * 3.14159265f / 180.0f, aspect, 0.1f, 180.0f);

    float floor_y = (!arenas_.empty() ? arenas_[selected_arena_].floor_y : 0.02f);
    Vec3 cam_pos = samba_mode
        ? Vec3{-0.2f, floor_y + 1.55f, 4.9f}
        : Vec3{cam_focus_.x, floor_y + 6.2f, cam_focus_.z + 7.2f};
    Vec3 look_at = samba_mode
        ? Vec3{-0.4f, floor_y + 0.65f, 0.0f}
        : Vec3{cam_focus_.x, floor_y + 0.35f, cam_focus_.z - 0.5f};

    Mat4 view = Mat4::look_at(cam_pos, look_at, {0.0f, 1.0f, 0.0f});

    // Base circular sutil de piso sob a pista para garantir chao continuo em todas as arenas
    renderer_.draw_pedestal(view, proj, floor_y - 0.03f, (!arenas_.empty() ? arenas_[selected_arena_].play_radius + 0.45f : 6.0f));

    // Desenha a ARENA 3D REAL centralizada na origem
    if (!arenas_.empty() && arenas_[selected_arena_].scene.loaded) {
        const auto& ar = arenas_[selected_arena_];
        Mat4 scene_model = Mat4::translate(-ar.center_x, 0.0f, -ar.center_z);
        renderer_.draw_scene(ar.scene, scene_model, view, proj, cam_pos, wireframe_);
    }

    // Limite visual sutil da pista de minigame (anel tropical)
    if (!samba_mode) {
        float r = (!arenas_.empty() ? arenas_[selected_arena_].play_radius : 5.6f);
        renderer_.draw_ring(view, proj, {0.0f, floor_y + 0.02f, 0.0f}, r + 0.15f, {0.95f, 0.85f, 0.28f});
    }

    // Desenha itens (frutas tropicais ou coroa dourada)
    if (crown_mode) {
        float bob = std::sin(global_time_ * 4.5f) * 0.12f;
        Mat4 cm = Mat4::multiply(
            Mat4::translate(crown_pos_.x, crown_pos_.y + bob, crown_pos_.z),
            Mat4::multiply(Mat4::rotate_y(global_time_ * 2.5f), Mat4::scale3(0.32f, 0.24f, 0.32f))
        );
        renderer_.draw_prop_sphere(cm, view, proj, cam_pos, {1.0f, 0.84f, 0.10f});
        if (crown_holder_ < 0) {
            renderer_.draw_ring(view, proj, {crown_pos_.x, floor_y + 0.04f, crown_pos_.z}, 0.75f, {1.0f, 0.88f, 0.20f});
        }
    } else if (!samba_mode) {
        const Vec3 fruit_cols[4] = {
            {1.00f, 0.55f, 0.10f},  // Manga
            {0.25f, 0.90f, 0.32f},  // Melancia
            {1.00f, 0.88f, 0.12f},  // Fruta Dourada
            {0.22f, 0.78f, 1.00f},  // Pena Azul Turbo
        };
        for (const auto& f : fruits_) {
            if (!f.active) continue;
            float bob = std::sin(global_time_ * 4.0f + f.pos.x) * 0.08f;
            float s = (f.kind >= 2) ? 0.26f : 0.20f;
            Mat4 fm = Mat4::multiply(
                Mat4::translate(f.pos.x, f.pos.y + bob, f.pos.z),
                Mat4::scale3(s, f.kind == 3 ? s * 1.5f : s, s)
            );
            renderer_.draw_prop_sphere(fm, view, proj, cam_pos, fruit_cols[f.kind % 4]);
        }
    }

    // Desenha os 4 personagens com GPU skinning real!
    for (int i = 0; i < 4; ++i) {
        float dance = samba_mode ? (0.45f + std::min(0.55f, actors_[i].combo * 0.08f)) : 0.0f;
        draw_actor_3d(actors_[i], view, proj, cam_pos, crown_mode && crown_holder_ == i, dance);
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
    } else {
        // Fundo 3D vivo para Title, Setup, Results e Gallery!
        float aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1));
        Mat4 proj = Mat4::perspective(45.0f * 3.14159265f / 180.0f, aspect, 0.05f, 150.0f);

        int show_char = selected_char_;
        if (state_ == GameState::Results) {
            int best = 0;
            for (int i = 1; i < 4; ++i) if (actors_[i].score > actors_[best].score) best = i;
            show_char = actors_[best].char_idx;
        }
        if (show_char < 0 || show_char >= static_cast<int>(chars_.size())) show_char = 0;
        const auto& ca = chars_[show_char];

        float yaw = (state_ == GameState::Gallery) ? gal_yaw_ : (0.35f + global_time_ * 0.45f);
        float pitch = (state_ == GameState::Gallery) ? gal_pitch_ : 0.14f;
        float dist = (state_ == GameState::Gallery) ? gal_dist_ : 1.75f;
        float x_shift = (state_ == GameState::Title || state_ == GameState::Setup) ? -0.35f : 0.0f;

        Vec3 cam_pos{
            dist * std::cos(pitch) * std::sin(yaw) + x_shift,
            dist * std::sin(pitch) + 0.06f,
            dist * std::cos(pitch) * std::cos(yaw)
        };
        Mat4 view = Mat4::look_at(cam_pos, {x_shift, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});

        // Mostra a arena 3D real ao fundo nas telas de Title/Setup/Results!
        if (state_ != GameState::Gallery && !arenas_.empty() && arenas_[selected_arena_].scene.loaded) {
            const auto& ar = arenas_[selected_arena_];
            Mat4 sm = Mat4::translate(-ar.center_x, -0.35f, -ar.center_z);
            renderer_.draw_scene(ar.scene, sm, view, proj, cam_pos, wireframe_);
        }

        float cx = 0.5f * (ca.mesh.bbox_min[0] + ca.mesh.bbox_max[0]);
        float cy = 0.5f * (ca.mesh.bbox_min[1] + ca.mesh.bbox_max[1]);
        float cz = 0.5f * (ca.mesh.bbox_min[2] + ca.mesh.bbox_max[2]);
        renderer_.draw_pedestal(view, proj, ca.mesh.bbox_min[1] - cy - 0.01f, 0.56f);

        AnimPoseParams ap{};
        ap.time = global_time_;
        ap.dance_energy = (state_ == GameState::Results) ? 1.0f : (gallery_anim_ ? 0.35f : 0.0f);
        ap.airborne = (state_ == GameState::Results) ? 0.4f : 0.0f;
        std::array<Mat4, kMaxBones> bones{};
        if (state_ == GameState::Gallery && !gallery_anim_) {
            for (auto& m : bones) m = Mat4::identity();
        } else {
            renderer_.build_bird_bones(ca.mesh, ap, bones);
        }

        Mat4 model = Mat4::translate(-cx, -cy, -cz);
        renderer_.draw_skinned_mesh(ca.mesh, ca.texture, model, view, proj, cam_pos, bones, wireframe_);

        if (state_ == GameState::Title) render_title_ui(width, height);
        else if (state_ == GameState::Setup) render_setup_ui(width, height);
        else if (state_ == GameState::Results) render_results_ui(width, height);
        else if (state_ == GameState::Gallery) render_gallery_ui(width, height);
    }
}

void RioGame::render_title_ui(int width, int height) {
    ui_.begin(width, height);
    float h = static_cast<float>(height);

    // Painel esquerdo com menu principal
    float px = 48.0f, py = 46.0f, pw = 520.0f, ph = h - 92.0f;
    ui_.draw_panel(px, py, pw, ph, {0.04f, 0.11f, 0.22f, 0.84f}, {1.0f, 0.84f, 0.16f, 0.95f}, 3.0f);

    // Arte HD oficial do Blu no topo do painel
    if (title_art_.id) {
        ui_.draw_texture(title_art_.id, px + 18.0f, py + 16.0f, 150.0f, 150.0f);
    }
    ui_.draw_text(px + 184.0f, py + 34.0f, 5.0f, {1.0f, 0.88f, 0.18f, 1.0f}, "RIO");
    ui_.draw_text(px + 184.0f, py + 82.0f, 2.7f, {0.35f, 0.85f, 1.0f, 1.0f}, "DEFINITIVE EDITION");
    ui_.draw_text(px + 184.0f, py + 114.0f, 2.0f, {0.75f, 0.92f, 0.80f, 1.0f}, "PORT NATIVO SWITCH / PC");

    const char* items[6] = {
        "JOGAR FESTA (CONFIGURAR)",
        "RAPIDO: CHUVA DE FRUTAS",
        "RAPIDO: REI DO CARNAVAL",
        "RAPIDO: SAMBA RITMO",
        "GALERIA 3D (8 PERSONAGENS)",
        "SAIR"
    };
    float iy = py + 196.0f;
    for (int i = 0; i < 6; ++i) {
        bool sel = (i == title_cursor_);
        Color4 bg = sel ? Color4{0.12f, 0.46f, 0.78f, 0.95f} : Color4{0.07f, 0.16f, 0.28f, 0.72f};
        Color4 bd = sel ? Color4{1.0f, 0.88f, 0.18f, 1.0f} : Color4{0.25f, 0.42f, 0.62f, 0.55f};
        ui_.draw_panel(px + 22.0f, iy, pw - 44.0f, 48.0f, bg, bd, sel ? 3.0f : 1.5f);
        std::string lbl = (sel ? "> " : "  ") + std::string(items[i]);
        ui_.draw_text(px + 38.0f, iy + 15.0f, 2.5f, sel ? Color4{1, 1, 0.6f, 1} : Color4{0.92f, 0.96f, 1, 1}, lbl);
        iy += 60.0f;
    }

    ui_.draw_text(px + 24.0f, py + ph - 36.0f, 2.0f, {0.78f, 0.90f, 1.0f, 0.95f},
                  "SETAS/WASD: MOVER  |  ENTER/ESPACO: OK");
    ui_.end();
}

void RioGame::render_setup_ui(int width, int height) {
    ui_.begin(width, height);
    float h = static_cast<float>(height);
    float px = 48.0f, py = 48.0f, pw = 560.0f, ph = h - 96.0f;
    ui_.draw_panel(px, py, pw, ph, {0.04f, 0.11f, 0.22f, 0.86f}, {0.22f, 0.86f, 0.48f, 0.95f}, 3.0f);
    ui_.draw_text(px + 28.0f, py + 24.0f, 3.5f, {1.0f, 0.88f, 0.18f, 1.0f}, "CONFIGURAR PARTIDA");

    std::string vals[5] = {
        "PERSONAGEM: < " + (chars_.empty() ? std::string("-") : chars_[selected_char_].name) + " >",
        "ARENA 3D:   < " + (arenas_.empty() ? std::string("-") : arenas_[selected_arena_].name) + " >",
        "MINIGAME:   < " + std::string(kMinigameNames[static_cast<int>(active_minigame_)]) + " >",
        "JOGADORES:  < " + std::to_string(human_players_) + " HUMANO(S) + " + std::to_string(4 - human_players_) + " IA >",
        ">>> COMECAR PARTIDA! <<<"
    };

    float ry = py + 98.0f;
    for (int i = 0; i < 5; ++i) {
        bool sel = (i == setup_row_);
        Color4 bg = (i == 4 && sel) ? Color4{0.15f, 0.65f, 0.30f, 0.96f}
                   : (sel ? Color4{0.12f, 0.44f, 0.76f, 0.94f} : Color4{0.07f, 0.16f, 0.28f, 0.72f});
        Color4 bd = sel ? Color4{1.0f, 0.88f, 0.18f, 1.0f} : Color4{0.25f, 0.42f, 0.62f, 0.55f};
        ui_.draw_panel(px + 22.0f, ry, pw - 44.0f, 58.0f, bg, bd, sel ? 3.0f : 1.5f);
        ui_.draw_text(px + 38.0f, ry + 19.0f, 2.4f, {1, 1, 1, 1}, vals[i]);
        ry += 78.0f;
    }

    ui_.draw_text(px + 24.0f, py + ph - 58.0f, 1.9f, {0.82f, 0.92f, 1.0f, 0.95f},
                  "P1: WASD + ESPACO (PULO/PLANAR) + SHIFT (DASH)");
    ui_.draw_text(px + 24.0f, py + ph - 32.0f, 1.9f, {0.82f, 0.92f, 1.0f, 0.95f},
                  "P2: SETAS + ENTER + CTRL | ESC: VOLTAR");
    ui_.end();
}

void RioGame::render_arena_hud(int width, int height, bool crown_mode) {
    ui_.begin(width, height);
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);

    // 4 cards de placar no topo
    float card_w = 215.0f;
    float gap = 14.0f;
    float total_w = card_w * 4.0f + gap * 3.0f;
    float start_x = (w - total_w) * 0.5f;
    for (int i = 0; i < 4; ++i) {
        float cx = start_x + i * (card_w + gap);
        bool has_c = (crown_mode && crown_holder_ == i);
        ui_.draw_panel(cx, 14.0f, card_w, 64.0f, {0.04f, 0.10f, 0.20f, 0.82f},
                       has_c ? Color4{1.0f, 0.88f, 0.15f, 1.0f} : kPlayerColors[i], has_c ? 3.5f : 2.5f);
        std::string tag = (actors_[i].is_human ? ("P" + std::to_string(i + 1) + " ") : "IA ") +
                          (actors_[i].char_idx < static_cast<int>(chars_.size()) ? chars_[actors_[i].char_idx].name : "?");
        ui_.draw_text(cx + 12.0f, 22.0f, 2.0f, kPlayerColors[i], tag);
        char sc[32];
        std::snprintf(sc, sizeof(sc), "%d PTS", static_cast<int>(actors_[i].score));
        ui_.draw_text(cx + 12.0f, 46.0f, 2.5f, {1.0f, 1.0f, 1.0f, 1.0f}, sc);
        if (has_c) {
            ui_.draw_text(cx + 132.0f, 22.0f, 1.8f, {1.0f, 0.90f, 0.18f, 1.0f}, "REI!");
        }
    }

    // Relogio central + modo
    char tm[32];
    std::snprintf(tm, sizeof(tm), "%02d", static_cast<int>(std::ceil(match_timer_)));
    ui_.draw_panel(w * 0.5f - 130.0f, 88.0f, 260.0f, 44.0f, {0.05f, 0.12f, 0.24f, 0.78f}, {1.0f, 0.85f, 0.18f, 0.9f}, 2.0f);
    ui_.draw_text_centered(w * 0.5f, 100.0f, 2.5f, {1.0f, 0.94f, 0.35f, 1.0f},
                           std::string(crown_mode ? "COROA  " : "FRUTAS  ") + tm + "S");

    if (actors_[0].combo >= 2 && !crown_mode) {
        ui_.draw_text_centered(w * 0.5f, 144.0f, 2.8f, {0.35f, 1.0f, 0.65f, 1.0f},
                               "COMBO X" + std::to_string(actors_[0].combo) + "!");
    }

    // Barra inferior de controles
    ui_.draw_rect(0.0f, h - 34.0f, w, 34.0f, {0.02f, 0.06f, 0.14f, 0.76f});
    ui_.draw_text_centered(w * 0.5f, h - 24.0f, 1.9f, {0.86f, 0.94f, 1.0f, 0.95f},
                           "WASD: CORRER | ESPACO: PULAR E PLANAR | SHIFT: DASH/EMPURRAR | F: WIREFRAME | ESC: MENU");
    ui_.end();
}

void RioGame::render_samba_hud(int width, int height) {
    ui_.begin(width, height);
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);

    // Pista de notas musicais a direita (estilo Carnaval Rhythm)
    float track_w = 340.0f;
    float tx = w - track_w - 36.0f;
    float ty = 88.0f;
    float th = h - 148.0f;
    float hit_y = ty + th - 64.0f;

    ui_.draw_panel(tx, ty, track_w, th, {0.04f, 0.08f, 0.18f, 0.82f}, {1.0f, 0.84f, 0.16f, 0.95f}, 3.0f);

    float lw = track_w / 4.0f;
    const char* keys_lbl[4] = {"A", "S", "D", "F"};
    for (int l = 0; l < 4; ++l) {
        float lx = tx + l * lw;
        ui_.draw_rect(lx + 2.0f, ty + 2.0f, lw - 4.0f, th - 4.0f,
                      {kLaneColors[l].r, kLaneColors[l].g, kLaneColors[l].b, 0.08f + lane_flash_[l] * 0.30f});
        // Zona de acerto
        ui_.draw_panel(lx + 10.0f, hit_y - 16.0f, lw - 20.0f, 34.0f,
                       {kLaneColors[l].r, kLaneColors[l].g, kLaneColors[l].b, 0.30f + lane_flash_[l] * 0.55f},
                       kLaneColors[l], 2.5f);
        ui_.draw_text_centered(lx + lw * 0.5f, hit_y - 7.0f, 2.4f, {1, 1, 1, 1}, keys_lbl[l]);
    }

    // Notas reais do arquivo .tsv descendo!
    const float lookahead = 2.0f;
    for (const auto& n : samba_notes_) {
        if (n.hit || n.missed) continue;
        float dt_note = n.time_sec - samba_time_;
        if (dt_note < -0.25f || dt_note > lookahead) continue;
        float prog = 1.0f - (dt_note / lookahead);
        float ny = ty + 14.0f + prog * (hit_y - (ty + 14.0f));
        float lx = tx + n.lane * lw;
        ui_.draw_panel(lx + 14.0f, ny - 11.0f, lw - 28.0f, 22.0f, kLaneColors[n.lane], {1, 1, 1, 0.95f}, 2.0f);
    }

    // Placar esquerda
    ui_.draw_panel(28.0f, 88.0f, 320.0f, 185.0f, {0.04f, 0.10f, 0.20f, 0.82f}, {0.22f, 0.88f, 0.45f, 0.95f}, 3.0f);
    ui_.draw_text(46.0f, 104.0f, 2.8f, {1.0f, 0.88f, 0.18f, 1.0f}, "SAMBA RITMO");
    char buf[64];
    std::snprintf(buf, sizeof(buf), "PONTOS: %d", static_cast<int>(actors_[0].score));
    ui_.draw_text(46.0f, 142.0f, 2.5f, {1, 1, 1, 1}, buf);
    std::snprintf(buf, sizeof(buf), "COMBO:  X%d", actors_[0].combo);
    ui_.draw_text(46.0f, 174.0f, 2.5f, {0.35f, 0.95f, 1.0f, 1.0f}, buf);
    std::snprintf(buf, sizeof(buf), "TEMPO:  %02dS", static_cast<int>(std::ceil(match_timer_)));
    ui_.draw_text(46.0f, 206.0f, 2.5f, {1.0f, 0.92f, 0.35f, 1.0f}, buf);

    if (samba_feedback_timer_ > 0.0f && !samba_feedback_.empty()) {
        ui_.draw_text_centered(tx + track_w * 0.5f, ty - 42.0f, 3.2f, {1.0f, 0.92f, 0.25f, 1.0f}, samba_feedback_);
    }

    ui_.draw_rect(0.0f, h - 34.0f, w, 34.0f, {0.02f, 0.06f, 0.14f, 0.78f});
    ui_.draw_text_centered(w * 0.5f, h - 24.0f, 1.9f, {0.86f, 0.94f, 1.0f, 0.95f},
                           "APERTE A / S / D / F (OU SETAS / Y B X A) NO RITMO DO CARNAVAL! | ESC: MENU");
    ui_.end();
}

void RioGame::render_results_ui(int width, int height) {
    ui_.begin(width, height);
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);

    int order[4] = {0, 1, 2, 3};
    std::sort(order, order + 4, [&](int a, int b) { return actors_[a].score > actors_[b].score; });

    float pw = 540.0f, ph = 460.0f;
    float px = w * 0.5f - pw * 0.5f;
    float py = h * 0.5f - ph * 0.5f;
    ui_.draw_panel(px, py, pw, ph, {0.04f, 0.10f, 0.22f, 0.88f}, {1.0f, 0.86f, 0.18f, 1.0f}, 3.5f);
    ui_.draw_text_centered(w * 0.5f, py + 24.0f, 3.6f, {1.0f, 0.90f, 0.20f, 1.0f}, "FIM DA PARTIDA!");

    float ry = py + 84.0f;
    for (int rank = 0; rank < 4; ++rank) {
        int idx = order[rank];
        char line[96];
        std::string cname = (actors_[idx].char_idx < static_cast<int>(chars_.size())) ? chars_[actors_[idx].char_idx].name : "?";
        std::snprintf(line, sizeof(line), "%dO  %s %-8s  %4d PTS",
                      rank + 1, actors_[idx].is_human ? ("P" + std::to_string(idx + 1)).c_str() : "IA",
                      cname.c_str(), static_cast<int>(actors_[idx].score));
        ui_.draw_panel(px + 28.0f, ry, pw - 56.0f, 44.0f,
                       rank == 0 ? Color4{0.25f, 0.22f, 0.05f, 0.92f} : Color4{0.07f, 0.15f, 0.26f, 0.82f},
                       rank == 0 ? Color4{1.0f, 0.88f, 0.18f, 1.0f} : kPlayerColors[idx], 2.0f);
        ui_.draw_text(px + 44.0f, ry + 13.0f, 2.4f, {1, 1, 1, 1}, line);
        ry += 56.0f;
    }

    const char* opts[3] = {"PROXIMO MINIGAME", "JOGAR NOVAMENTE", "VOLTAR AO MENU"};
    ry += 14.0f;
    for (int i = 0; i < 3; ++i) {
        bool sel = (i == results_cursor_);
        ui_.draw_panel(px + 70.0f, ry, pw - 140.0f, 40.0f,
                       sel ? Color4{0.14f, 0.52f, 0.82f, 0.96f} : Color4{0.07f, 0.15f, 0.26f, 0.75f},
                       sel ? Color4{1.0f, 0.88f, 0.18f, 1.0f} : Color4{0.3f, 0.45f, 0.65f, 0.6f}, 2.0f);
        ui_.draw_text_centered(w * 0.5f, ry + 11.0f, 2.2f, {1, 1, 1, 1}, opts[i]);
        ry += 50.0f;
    }
    ui_.end();
}

void RioGame::render_gallery_ui(int width, int height) {
    ui_.begin(width, height);
    float w = static_cast<float>(width);
    float h = static_cast<float>(height);
    std::string cname = chars_.empty() ? "-" : chars_[selected_char_].name;
    ui_.draw_panel(28.0f, 22.0f, 460.0f, 58.0f, {0.04f, 0.10f, 0.20f, 0.82f}, {1.0f, 0.85f, 0.18f, 0.95f}, 2.5f);
    ui_.draw_text(44.0f, 38.0f, 3.0f, {1.0f, 0.90f, 0.20f, 1.0f},
                  "GALERIA 3D: " + cname + " (" + std::to_string(selected_char_ + 1) + "/" + std::to_string(chars_.size()) + ")");

    ui_.draw_rect(0.0f, h - 34.0f, w, 34.0f, {0.02f, 0.06f, 0.14f, 0.78f});
    ui_.draw_text_centered(w * 0.5f, h - 24.0f, 1.9f, {0.86f, 0.94f, 1.0f, 0.95f},
                           "SETAS: TROCAR | MOUSE/WASD: CAMERA | ESPACO: ANIMAR ASAS | F: WIREFRAME | ESC: MENU");
    ui_.end();
}

std::string RioGame::window_status_title(double fps) const {
    const char* st = "MENU";
    if (state_ == GameState::Setup) st = "SELECAO";
    else if (state_ == GameState::PlayingFruits) st = "CHUVA DE FRUTAS";
    else if (state_ == GameState::PlayingCrown) st = "REI DO CARNAVAL";
    else if (state_ == GameState::PlayingSamba) st = "SAMBA RITMO";
    else if (state_ == GameState::Results) st = "PODIO";
    else if (state_ == GameState::Gallery) st = "GALERIA 3D";

    char buf[160];
    std::snprintf(buf, sizeof(buf), "Rio Definitive Edition [PC] — %s | %.0f FPS", st, fps);
    return std::string(buf);
}

}  // namespace rio
