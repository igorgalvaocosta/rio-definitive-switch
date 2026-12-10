#pragma once

#include <cstdint>
#include "../core/asset_formats.hpp"
#include "../core/math3d.hpp"

namespace rio {

struct GpuMesh {
    uint32_t vao = 0;
    uint32_t vbo = 0;
    uint32_t ebo = 0;
    uint32_t index_count = 0;
    float bbox_min[3] = {0.0f, 0.0f, 0.0f};
    float bbox_max[3] = {0.0f, 0.0f, 0.0f};
};

struct GpuTexture {
    uint32_t id = 0;
    uint16_t width = 0;
    uint16_t height = 0;
};

class GlRenderer {
public:
    bool init();
    void shutdown();

    GpuMesh upload_mesh(const ModelData& data);
    void destroy_mesh(GpuMesh& mesh);

    GpuTexture upload_texture(const TextureData& data);
    void destroy_texture(GpuTexture& tex);

    void begin_frame(int width, int height);
    void draw_mesh(
        const GpuMesh& mesh,
        const GpuTexture& tex,
        const Mat4& model,
        const Mat4& view,
        const Mat4& proj,
        const Vec3& cam_pos,
        bool wireframe
    );
    void draw_pedestal(const Mat4& view, const Mat4& proj, float y_floor, float radius);

private:
    uint32_t program_char_ = 0;
    uint32_t program_bg_ = 0;
    uint32_t bg_vao_ = 0;
    GpuMesh pedestal_{};

    int u_model_ = -1;
    int u_view_ = -1;
    int u_proj_ = -1;
    int u_cam_pos_ = -1;
    int u_use_tex_ = -1;
    int u_tint_ = -1;
};

}  // namespace rio
