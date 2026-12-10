#pragma once

#include <string>
#include <vector>
#include "../renderer/gl_renderer.hpp"

namespace rio {

struct InputState {
    float stick_lx = 0.0f;  // Girar camera horizontal
    float stick_ly = 0.0f;  // Inclinar camera vertical
    float stick_ry = 0.0f;  // Zoom
    bool next_char = false;
    bool prev_char = false;
    bool toggle_wireframe = false;
    bool toggle_autorotate = false;
    bool reset_camera = false;
    bool quit = false;
};

struct CharacterSlot {
    std::string id;
    std::string display_name;
    GpuMesh mesh{};
    GpuTexture texture{};
    bool loaded = false;
};

class ViewerScene {
public:
    bool init(const std::string& assets_dir);
    void shutdown();
    void update(const InputState& in, float dt);
    void render(int width, int height);

    const char* current_character_name() const;
    int current_index() const { return current_idx_; }
    int loaded_count() const { return loaded_count_; }

private:
    void reset_camera_for_current();

    GlRenderer renderer_;
    std::vector<CharacterSlot> cast_;
    int current_idx_ = 0;
    int loaded_count_ = 0;

    float yaw_ = 0.35f;
    float pitch_ = 0.12f;
    float distance_ = 1.65f;
    bool wireframe_ = false;
    bool auto_rotate_ = true;
};

}  // namespace rio
