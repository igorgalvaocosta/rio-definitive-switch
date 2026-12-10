#pragma once

#include <array>
#include <string>
#include <vector>

#include "../audio/audio_engine.hpp"
#include "../renderer/gl_renderer.hpp"
#include "../renderer/ui_renderer.hpp"

namespace rio {

enum class GameState {
    Title,
    Setup,
    PlayingFruits,
    PlayingCrown,
    PlayingSamba,
    Results,
    Gallery
};

enum class MinigameType {
    Fruits = 0,
    Crown = 1,
    Samba = 2
};

struct PlayerInput {
    float move_x = 0.0f;
    float move_y = 0.0f;
    bool jump_pressed = false;
    bool jump_held = false;
    bool dash_pressed = false;
    bool lane_pressed[4] = {false, false, false, false};
};

struct FrameInput {
    PlayerInput players[4]{};
    bool ui_up = false;
    bool ui_down = false;
    bool ui_left = false;
    bool ui_right = false;
    bool ui_confirm = false;
    bool ui_back = false;
    bool toggle_wireframe = false;
    bool toggle_anim = false;
    bool reset_cam = false;
    float cam_lx = 0.0f;
    float cam_ly = 0.0f;
    float cam_zoom = 0.0f;
    bool quit = false;
};

struct CharacterAsset {
    std::string id;
    std::string name;
    GpuMesh mesh{};
    GpuTexture texture{};
    GpuTexture art_hd{};  // Arte 2D oficial HD transparente (0x40100078)
    bool loaded = false;
};

struct FruitPropAsset {
    std::string id;
    std::string name;
    GpuMesh mesh{};
    GpuTexture texture{};
    float render_scale = 2.4f;
    float points = 10.0f;
    bool loaded = false;
};

struct ArenaAsset {
    std::string id;
    std::string name;
    GpuScene scene{};
    float play_radius = 5.4f;
    float floor_y = 0.0f;
    float center_x = 0.0f;
    float center_z = 0.0f;
};

struct BirdActor {
    int char_idx = 0;
    bool is_human = false;
    int player_slot = 0;  // 0..3
    Vec3 pos{0.0f, 0.0f, 0.0f};
    Vec3 vel{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
    float turn_lean = 0.0f;
    bool grounded = true;
    float walk_phase = 0.0f;   // fase de passada ligada a distancia real (zero deslizamento)
    float air_blend = 0.0f;    // transicao suave 0..1 chao <-> voo para abrir/fechar asas
    float squash = 0.0f;       // elastico de pulo (+) e aterrissagem (-)
    float flap_sfx_cd = 0.0f;  // controle de ritmo do som de bater asas
    float dash_timer = 0.0f;
    float dash_cooldown = 0.0f;
    float stun_timer = 0.0f;
    float speed_boost = 0.0f;
    float flap_anim = 0.0f;
    float score = 0.0f;
    int combo = 0;
    float combo_timer = 0.0f;
    float ai_think = 0.0f;
    float bot_pause = 0.0f;    // pausa humana no inicio e apos pegar fruta
    Vec3 ai_target{0.0f, 0.0f, 0.0f};
};

struct Collectible {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    Vec3 vel{0.0f, 0.0f, 0.0f};
    int kind = 0;   // 0..5 = Apple, Banana, Orange, Tomato, WatermelonSlice, WholeWatermelon
    float spin = 0.0f;
    float age = 0.0f;
    bool active = true;
};

class RioGame {
public:
    bool init(const std::string& assets_dir);
    void shutdown();

    void update(const FrameInput& in, float dt);
    void render(int width, int height);

    bool wants_quit() const { return wants_quit_; }
    std::string window_status_title(double fps) const;

    void force_state_for_test(GameState st);

private:
    void start_minigame(MinigameType type);
    void update_title(const FrameInput& in, float dt);
    void update_setup(const FrameInput& in, float dt);
    void update_arena_gameplay(const FrameInput& in, float dt, bool crown_mode);
    void update_samba(const FrameInput& in, float dt);
    void update_results(const FrameInput& in, float dt);
    void update_gallery(const FrameInput& in, float dt);

    void spawn_fruit(bool center_ring = false);
    void step_actor_physics(BirdActor& a, const PlayerInput& pin, float dt, float radius, float floor_y, bool crown_carrier = false);
    void compute_bot_input(BirdActor& bot, int idx, PlayerInput& out, float dt, bool crown_mode);

    void render_arena_world(int width, int height, bool crown_mode, bool samba_mode);
    void render_title_ui(int width, int height);
    void render_setup_ui(int width, int height);
    void render_arena_hud(int width, int height, bool crown_mode);
    void render_samba_hud(int width, int height);
    void render_results_ui(int width, int height);
    void render_gallery_ui(int width, int height);

    void draw_actor_3d(const BirdActor& a, const Mat4& view, const Mat4& proj, const Vec3& cam_pos, bool has_crown, float dance_energy);
    void draw_rio_button(float x, float y, float w, float h, bool selected, const std::string& label, float font_px = 26.0f);
    void draw_portrait_oval(int char_idx, float x, float y, float size);
    void draw_bg_floral(int width, int height);
    void draw_bg_confetti(int width, int height);

    GlRenderer renderer_;
    UiRenderer ui_;
    AudioEngine audio_;

    std::vector<CharacterAsset> chars_;
    std::vector<FruitPropAsset> fruit_props_;
    std::vector<ArenaAsset> arenas_;
    std::vector<std::vector<RhythmNote>> rhythm_tracks_;

    // Texturas oficiais da interface Xbox 360
    GpuTexture tex_font_{};
    GpuTexture tex_logo_rio_{};
    GpuTexture tex_logo_outline_{};
    GpuTexture tex_bg_skyline_{};    // Menu oficial Pao de Acucar + moldura floral dourada (0x40100078 blk026)
    GpuTexture tex_map_rio_{};       // Mapa oficial dobrado do Rio com pegadas + logo (0x40100078 blk028)
    GpuTexture tex_scroll_macaw_{};  // Pergaminho azul com silhueta do Blu (0x40100078 blk040)
    GpuTexture tex_bg_yellow_{};
    GpuTexture tex_bg_confetti_{};
    GpuTexture tex_banner_beach_{};
    GpuTexture tex_buttons_{};
    GpuTexture tex_scroll_panel_{};
    GpuTexture tex_monkey_panel_{};
    GpuTexture tex_feathers_{};
    GpuTexture tex_portraits_{};
    GpuTexture tex_hud_bars_{};
    GpuTexture tex_hud_badges_[4]{};  // 0=Blue, 1=Green, 2=Yellow, 3=Red
    GpuTexture tex_hud_timer_{};
    GpuTexture tex_hud_pill_{};
    GpuTexture tex_thumbs_[3]{};      // 0=Luiz, 1=Beach, 2=Samba
    GpuTexture tex_stage_icons_[3]{}; // 0=Luiz Autos, 1=Barraca Frutas, 2=Carnaval Poster

    GameState state_ = GameState::Title;
    MinigameType active_minigame_ = MinigameType::Fruits;
    int selected_char_ = 0;
    int selected_arena_ = 0;
    int human_players_ = 1;
    int title_cursor_ = 0;
    int setup_row_ = 0;
    int results_cursor_ = 0;

    float global_time_ = 0.0f;
    float match_timer_ = 60.0f;
    float match_elapsed_ = 0.0f;
    bool wireframe_ = false;
    bool gallery_anim_ = true;
    bool wants_quit_ = false;

    BirdActor actors_[4]{};
    std::vector<Collectible> fruits_;
    float fruit_spawn_timer_ = 0.0f;
    Vec3 crown_pos_{0.0f, 0.7f, 0.0f};
    int crown_holder_ = -1;
    float crown_steal_cd_ = 0.0f;
    Vec3 cam_focus_{0.0f, 0.5f, 0.0f};

    std::vector<RhythmNote> samba_notes_;
    float samba_time_ = 0.0f;
    int samba_hits_ = 0;
    int samba_total_ = 0;
    std::string samba_feedback_;
    float samba_feedback_timer_ = 0.0f;
    float lane_flash_[4] = {0, 0, 0, 0};

    float gal_yaw_ = 0.35f;
    float gal_pitch_ = 0.14f;
    float gal_dist_ = 1.55f;

    uint32_t rng_state_ = 0x13579BDFu;
    float rand01();
};

}  // namespace rio
