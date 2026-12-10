#include "viewer_scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rio {

namespace {
struct CastDef {
    const char* id;
    const char* name;
};

constexpr CastDef kDefaultCast[] = {
    {"blu", "Blu"},
    {"jade", "Jade (Jewel)"},
    {"rafael", "Rafael"},
    {"eva", "Eva"},
    {"nico", "Nico"},
    {"pedro", "Pedro"},
    {"nigel", "Nigel"},
    {"luiz", "Luiz"},
};
}  // namespace

bool ViewerScene::init(const std::string& assets_dir) {
    if (!renderer_.init()) return false;

    for (const auto& def : kDefaultCast) {
        std::string rmdl_path = assets_dir + "/" + def.id + ".rmdl";
        std::string rtex_path = assets_dir + "/" + def.id + "_diffuse.rtex";

        ModelData md;
        TextureData td;
        if (!load_rmdl(rmdl_path, md)) {
            continue;
        }
        CharacterSlot slot;
        slot.id = def.id;
        slot.display_name = def.name;
        slot.mesh = renderer_.upload_mesh(md);
        if (load_rtex(rtex_path, td)) {
            slot.texture = renderer_.upload_texture(td);
        }
        slot.loaded = true;
        cast_.push_back(slot);
        loaded_count_++;
    }

    if (loaded_count_ > 0) {
        current_idx_ = 0;
        reset_camera_for_current();
    }
    return true;
}

void ViewerScene::shutdown() {
    for (auto& slot : cast_) {
        renderer_.destroy_mesh(slot.mesh);
        renderer_.destroy_texture(slot.texture);
    }
    cast_.clear();
    renderer_.shutdown();
}

void ViewerScene::reset_camera_for_current() {
    yaw_ = 0.28f;
    pitch_ = 0.14f;
    if (current_idx_ >= 0 && current_idx_ < static_cast<int>(cast_.size())) {
        const auto& m = cast_[current_idx_].mesh;
        float dx = m.bbox_max[0] - m.bbox_min[0];
        float dy = m.bbox_max[1] - m.bbox_min[1];
        float dz = m.bbox_max[2] - m.bbox_min[2];
        float span = std::max({dx, dy, dz, 0.5f});
        distance_ = span * 1.55f;
    } else {
        distance_ = 1.6f;
    }
}

void ViewerScene::update(const InputState& in, float dt) {
    if (in.toggle_wireframe) wireframe_ = !wireframe_;
    if (in.toggle_autorotate) auto_rotate_ = !auto_rotate_;

    if (loaded_count_ > 0) {
        if (in.next_char) {
            current_idx_ = (current_idx_ + 1) % loaded_count_;
            reset_camera_for_current();
        }
        if (in.prev_char) {
            current_idx_ = (current_idx_ - 1 + loaded_count_) % loaded_count_;
            reset_camera_for_current();
        }
    }
    if (in.reset_camera) {
        reset_camera_for_current();
    }

    if (std::fabs(in.stick_lx) > 0.08f) {
        auto_rotate_ = false;
        yaw_ += in.stick_lx * 2.2f * dt;
    } else if (auto_rotate_) {
        yaw_ += 0.45f * dt;
    }

    if (std::fabs(in.stick_ly) > 0.08f) {
        pitch_ = std::clamp(pitch_ + in.stick_ly * 1.6f * dt, -1.1f, 1.15f);
    }

    if (std::fabs(in.stick_ry) > 0.08f) {
        distance_ = std::clamp(distance_ - in.stick_ry * 1.8f * dt, 0.45f, 5.0f);
    }
}

void ViewerScene::render(int width, int height) {
    renderer_.begin_frame(width, height);
    if (loaded_count_ == 0 || current_idx_ < 0 || current_idx_ >= loaded_count_) {
        return;
    }

    const auto& slot = cast_[current_idx_];
    const auto& m = slot.mesh;
    float cx = 0.5f * (m.bbox_min[0] + m.bbox_max[0]);
    float cy = 0.5f * (m.bbox_min[1] + m.bbox_max[1]);
    float cz = 0.5f * (m.bbox_min[2] + m.bbox_max[2]);
    float floor_y = m.bbox_min[1] - cy;

    float aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1));
    Mat4 proj = Mat4::perspective(45.0f * 3.14159265f / 180.0f, aspect, 0.05f, 50.0f);

    Vec3 cam_pos{
        distance_ * std::cos(pitch_) * std::sin(yaw_),
        distance_ * std::sin(pitch_) + 0.04f,
        distance_ * std::cos(pitch_) * std::cos(yaw_)
    };
    Mat4 view = Mat4::look_at(cam_pos, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});

    // Chão de areia estilizado logo abaixo das patas do personagem
    renderer_.draw_pedestal(view, proj, floor_y - 0.005f, 0.52f);

    // Centraliza o personagem na origem do mundo
    Mat4 model = Mat4::translate(-cx, -cy, -cz);
    renderer_.draw_mesh(slot.mesh, slot.texture, model, view, proj, cam_pos, wireframe_);
}

const char* ViewerScene::current_character_name() const {
    if (current_idx_ >= 0 && current_idx_ < loaded_count_) {
        return cast_[current_idx_].display_name.c_str();
    }
    return "Nenhum asset encontrado";
}

}  // namespace rio
