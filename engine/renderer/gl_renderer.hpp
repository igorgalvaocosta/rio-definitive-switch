#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include "../core/asset_formats.hpp"
#include "../core/math3d.hpp"

namespace rio {

struct GpuMesh {
    uint32_t vao = 0;
    uint32_t vbo = 0;
    uint32_t ebo = 0;
    uint32_t index_count = 0;
    bool skinned = false;
    float bbox_min[3] = {0.0f, 0.0f, 0.0f};
    float bbox_max[3] = {0.0f, 0.0f, 0.0f};
    float bone_centroids[kMaxBones][3] = {};
};

struct GpuTexture {
    uint32_t id = 0;
    uint16_t width = 0;
    uint16_t height = 0;
};

struct GpuSceneBatch {
    uint32_t vao = 0;
    uint32_t vbo = 0;
    uint32_t ebo = 0;
    uint32_t index_count = 0;
    int32_t tex_index = -1;
};

struct GpuScene {
    std::vector<GpuTexture> textures;
    std::vector<GpuSceneBatch> batches;
    float bbox_min[3] = {0.0f, 0.0f, 0.0f};
    float bbox_max[3] = {0.0f, 0.0f, 0.0f};
    bool loaded = false;
};

struct AnimPoseParams {
    float time = 0.0f;
    float walk_phase = 0.0f;    // fase acumulada pela distancia percorrida (zero deslizamento!)
    float move_speed = 0.0f;    // 0..1
    float airborne = 0.0f;      // 0..1 suavizado (0 = chao asas fechadas, 1 = voando asas abertas!)
    float vel_y = 0.0f;         // velocidade vertical para arco de pulo/planar
    float flap_boost = 0.0f;    // 0..1 batida forte
    float dash_blend = 0.0f;    // 0..1 mergulho aerodinamico de dash
    float squash = 0.0f;        // -1..+1 compressao de aterrissagem / esticamento de pulo
    float dance_energy = 0.0f;  // 0..1 danca de carnaval
    float turn_lean = 0.0f;     // -1..1 inclinacao de curva
    bool showcase = false;      // pose heroica semi-aberta para galeria/selecao
};

class GlRenderer {
public:
    bool init();
    void shutdown();

    GpuMesh upload_skinned_mesh(const ModelData& data);
    GpuMesh upload_prop_mesh(const ModelData& data);
    void destroy_mesh(GpuMesh& mesh);

    GpuTexture upload_texture(const TextureData& data, bool clamp_uv = false);
    void destroy_texture(GpuTexture& tex);

    GpuScene upload_scene(const SceneData& data);
    void destroy_scene(GpuScene& scene);

    void begin_frame(int width, int height);

    void build_bird_bones(
        const GpuMesh& mesh,
        const AnimPoseParams& anim,
        std::array<Mat4, kMaxBones>& out_bones
    ) const;

    void draw_skinned_mesh(
        const GpuMesh& mesh,
        const GpuTexture& tex,
        const Mat4& model,
        const Mat4& view,
        const Mat4& proj,
        const Vec3& cam_pos,
        const std::array<Mat4, kMaxBones>& bones,
        bool wireframe,
        Vec3 tint = {1.0f, 1.0f, 1.0f}
    );

    void draw_static_mesh(
        const GpuMesh& mesh,
        const GpuTexture& tex,
        const Mat4& model,
        const Mat4& view,
        const Mat4& proj,
        const Vec3& cam_pos,
        bool wireframe,
        Vec3 tint = {1.0f, 1.0f, 1.0f}
    );

    void draw_scene(
        const GpuScene& scene,
        const Mat4& model,
        const Mat4& view,
        const Mat4& proj,
        const Vec3& cam_pos,
        bool wireframe
    );

    void draw_pedestal(const Mat4& view, const Mat4& proj, float y_floor, float radius);
    void draw_shadow_blob(const Mat4& view, const Mat4& proj, Vec3 pos, float radius, float alpha = 0.42f);
    void draw_ring(const Mat4& view, const Mat4& proj, Vec3 pos, float radius, Vec3 color);

private:
    uint32_t program_skin_ = 0;
    uint32_t program_scene_ = 0;
    uint32_t program_bg_ = 0;
    uint32_t bg_vao_ = 0;

    GpuMesh pedestal_{};
    GpuMesh ring_{};

    // Uniforms skinned
    int su_model_ = -1;
    int su_view_ = -1;
    int su_proj_ = -1;
    int su_cam_pos_ = -1;
    int su_use_tex_ = -1;
    int su_tint_ = -1;
    int su_alpha_ = -1;
    int su_bones_ = -1;

    // Uniforms scene/static
    int cu_model_ = -1;
    int cu_view_ = -1;
    int cu_proj_ = -1;
    int cu_cam_pos_ = -1;
    int cu_use_tex_ = -1;
    int cu_tint_ = -1;
    int cu_alpha_ = -1;
    int cu_unlit_ = -1;
};

}  // namespace rio
