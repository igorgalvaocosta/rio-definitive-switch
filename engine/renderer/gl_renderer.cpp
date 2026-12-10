#include "gl_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifdef __SWITCH__
#include <glad/glad.h>
#else
#include "../platform/windows/gl_loader_win.hpp"
#endif

namespace rio {

namespace {

const char* kSkinVertSrc = R"GLSL(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aUV;
layout (location = 3) in vec4 aBoneIds;
layout (location = 4) in vec4 aBoneWeights;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProj;
uniform mat4 uBones[96];

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;

void main() {
    int b0 = clamp(int(aBoneIds.x + 0.5), 0, 95);
    int b1 = clamp(int(aBoneIds.y + 0.5), 0, 95);
    int b2 = clamp(int(aBoneIds.z + 0.5), 0, 95);
    int b3 = clamp(int(aBoneIds.w + 0.5), 0, 95);

    mat4 skinMat =
        uBones[b0] * aBoneWeights.x +
        uBones[b1] * aBoneWeights.y +
        uBones[b2] * aBoneWeights.z +
        uBones[b3] * aBoneWeights.w;

    vec4 localPos = skinMat * vec4(aPos, 1.0);
    vec3 localNrm = mat3(skinMat) * aNormal;

    vec4 worldPos = uModel * localPos;
    vWorldPos = worldPos.xyz;
    vNormal = mat3(uModel) * localNrm;
    vUV = aUV;
    gl_Position = uProj * uView * worldPos;
}
)GLSL";

const char* kSceneVertSrc = R"GLSL(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aUV;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProj;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;

void main() {
    vec4 worldPos = uModel * vec4(aPos, 1.0);
    vWorldPos = worldPos.xyz;
    vNormal = mat3(uModel) * aNormal;
    vUV = aUV;
    gl_Position = uProj * uView * worldPos;
}
)GLSL";

const char* kLitFragSrc = R"GLSL(
#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;

uniform sampler2D uDiffuse;
uniform vec3 uCamPos;
uniform int uUseTex;
uniform vec3 uTint;
uniform float uAlpha;
uniform int uUnlit;

out vec4 FragColor;

void main() {
    vec3 albedo = uTint;
    if (uUseTex != 0) {
        vec4 texSample = texture(uDiffuse, vUV);
        if (texSample.a < 0.25) {
            discard;
        }
        albedo *= texSample.rgb;
    }

    if (uUnlit != 0) {
        FragColor = vec4(clamp(albedo, 0.0, 1.0), uAlpha);
        return;
    }

    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) {
        N = -N;
    }
    vec3 V = normalize(uCamPos - vWorldPos);

    // Iluminacao tropical quente fiel ao estilo Blue Sky / Xbox 360 de Rio
    vec3 L1 = normalize(vec3(0.45, 0.92, 0.55));
    vec3 L2 = normalize(vec3(-0.60, 0.45, -0.50));

    float ndl1 = max(dot(N, L1), 0.0);
    float ndl2 = max(dot(N, L2), 0.0);
    float hemi = 0.5 + 0.5 * N.y;

    vec3 ambient = mix(vec3(0.48, 0.44, 0.40), vec3(0.76, 0.74, 0.68), hemi);
    vec3 sunLight = vec3(0.86, 0.80, 0.68) * ndl1;
    vec3 fillLight = vec3(0.24, 0.30, 0.36) * ndl2;

    float rim = pow(1.0 - max(dot(N, V), 0.0), 3.5);
    vec3 rimLight = vec3(0.32, 0.42, 0.52) * rim * 0.14;

    vec3 color = albedo * (ambient + sunLight * 0.68 + fillLight * 0.32) + rimLight;

    // Neblina atmosferica distante super sutil para preservar cores quentes de interiores
    float dist = length(uCamPos - vWorldPos);
    float fog = clamp((dist - 42.0) / 140.0, 0.0, 0.28);
    vec3 skyCol = vec3(0.34, 0.56, 0.72);
    color = mix(color, skyCol, fog);

    FragColor = vec4(clamp(color, 0.0, 1.0), uAlpha);
}
)GLSL";

const char* kBgVertSrc = R"GLSL(
#version 330 core
out vec2 vScreenUV;
void main() {
    vec2 pos[3] = vec2[3](
        vec2(-1.0, -1.0),
        vec2( 3.0, -1.0),
        vec2(-1.0,  3.0)
    );
    vScreenUV = pos[gl_VertexID] * 0.5 + 0.5;
    gl_Position = vec4(pos[gl_VertexID], 0.9999, 1.0);
}
)GLSL";

const char* kBgFragSrc = R"GLSL(
#version 330 core
in vec2 vScreenUV;
out vec4 FragColor;
void main() {
    vec3 bottomCol = vec3(0.16, 0.20, 0.24);
    vec3 midCol    = vec3(0.24, 0.52, 0.76);
    vec3 topCol    = vec3(0.36, 0.72, 0.96);
    float t = clamp(vScreenUV.y, 0.0, 1.0);
    vec3 col = t < 0.42
        ? mix(bottomCol, midCol, t / 0.42)
        : mix(midCol, topCol, (t - 0.42) / 0.58);
    FragColor = vec4(col, 1.0);
}
)GLSL";

uint32_t compile_shader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        std::printf("[GL ERROR] Shader compile failed: %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

uint32_t link_program(const char* vs_src, const char* fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        std::printf("[GL ERROR] Program link failed: %s\n", log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

GpuMesh upload_static_prim(const std::vector<SceneVertex>& verts, const std::vector<uint16_t>& idxs) {
    GpuMesh m{};
    m.index_count = static_cast<uint32_t>(idxs.size());
    m.skinned = false;

    glGenVertexArrays(1, &m.vao);
    glGenBuffers(1, &m.vbo);
    glGenBuffers(1, &m.ebo);
    glBindVertexArray(m.vao);

    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(SceneVertex)), verts.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(idxs.size() * sizeof(uint16_t)), idxs.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), reinterpret_cast<void*>(12));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), reinterpret_cast<void*>(24));

    glBindVertexArray(0);
    return m;
}

GpuMesh make_disc_mesh(float inner_r, float outer_r, int segs = 40) {
    std::vector<SceneVertex> v;
    std::vector<uint16_t> idx;
    if (inner_r <= 0.001f) {
        v.push_back({0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f});
        for (int i = 0; i <= segs; ++i) {
            float a = (2.0f * 3.14159265f * i) / segs;
            v.push_back({std::cos(a) * outer_r, 0.0f, std::sin(a) * outer_r, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f});
        }
        for (int i = 1; i <= segs; ++i) {
            idx.push_back(0);
            idx.push_back(static_cast<uint16_t>(i));
            idx.push_back(static_cast<uint16_t>(i + 1));
        }
    } else {
        for (int i = 0; i <= segs; ++i) {
            float a = (2.0f * 3.14159265f * i) / segs;
            float ca = std::cos(a), sa = std::sin(a);
            v.push_back({ca * inner_r, 0.0f, sa * inner_r, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f});
            v.push_back({ca * outer_r, 0.0f, sa * outer_r, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f});
        }
        for (int i = 0; i < segs; ++i) {
            uint16_t b = static_cast<uint16_t>(i * 2);
            idx.push_back(b); idx.push_back(b + 1); idx.push_back(b + 3);
            idx.push_back(b); idx.push_back(b + 3); idx.push_back(b + 2);
        }
    }
    return upload_static_prim(v, idx);
}

Mat4 rotate_around_pivot(const Vec3& pivot, const Mat4& rot) {
    return Mat4::multiply(
        Mat4::translate(pivot.x, pivot.y, pivot.z),
        Mat4::multiply(rot, Mat4::translate(-pivot.x, -pivot.y, -pivot.z))
    );
}

}  // namespace

bool GlRenderer::init() {
    program_skin_ = link_program(kSkinVertSrc, kLitFragSrc);
    program_scene_ = link_program(kSceneVertSrc, kLitFragSrc);
    program_bg_ = link_program(kBgVertSrc, kBgFragSrc);
    if (!program_skin_ || !program_scene_ || !program_bg_) return false;

    glGenVertexArrays(1, &bg_vao_);

    su_model_ = glGetUniformLocation(program_skin_, "uModel");
    su_view_ = glGetUniformLocation(program_skin_, "uView");
    su_proj_ = glGetUniformLocation(program_skin_, "uProj");
    su_cam_pos_ = glGetUniformLocation(program_skin_, "uCamPos");
    su_use_tex_ = glGetUniformLocation(program_skin_, "uUseTex");
    su_tint_ = glGetUniformLocation(program_skin_, "uTint");
    su_alpha_ = glGetUniformLocation(program_skin_, "uAlpha");
    su_bones_ = glGetUniformLocation(program_skin_, "uBones[0]");
    glUseProgram(program_skin_);
    glUniform1i(glGetUniformLocation(program_skin_, "uDiffuse"), 0);
    glUniform1i(glGetUniformLocation(program_skin_, "uUnlit"), 0);
    glUniform1f(su_alpha_, 1.0f);

    cu_model_ = glGetUniformLocation(program_scene_, "uModel");
    cu_view_ = glGetUniformLocation(program_scene_, "uView");
    cu_proj_ = glGetUniformLocation(program_scene_, "uProj");
    cu_cam_pos_ = glGetUniformLocation(program_scene_, "uCamPos");
    cu_use_tex_ = glGetUniformLocation(program_scene_, "uUseTex");
    cu_tint_ = glGetUniformLocation(program_scene_, "uTint");
    cu_alpha_ = glGetUniformLocation(program_scene_, "uAlpha");
    cu_unlit_ = glGetUniformLocation(program_scene_, "uUnlit");
    glUseProgram(program_scene_);
    glUniform1i(glGetUniformLocation(program_scene_, "uDiffuse"), 0);
    glUniform1f(cu_alpha_, 1.0f);

    pedestal_ = make_disc_mesh(0.0f, 1.0f, 36);
    ring_ = make_disc_mesh(0.84f, 1.0f, 40);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    return true;
}

void GlRenderer::shutdown() {
    destroy_mesh(pedestal_);
    destroy_mesh(ring_);
    if (bg_vao_) { glDeleteVertexArrays(1, &bg_vao_); bg_vao_ = 0; }
    if (program_skin_) { glDeleteProgram(program_skin_); program_skin_ = 0; }
    if (program_scene_) { glDeleteProgram(program_scene_); program_scene_ = 0; }
    if (program_bg_) { glDeleteProgram(program_bg_); program_bg_ = 0; }
}

GpuMesh GlRenderer::upload_skinned_mesh(const ModelData& data) {
    GpuMesh m{};
    m.index_count = static_cast<uint32_t>(data.indices.size());
    m.skinned = true;
    std::memcpy(m.bbox_min, data.bbox_min, sizeof(m.bbox_min));
    std::memcpy(m.bbox_max, data.bbox_max, sizeof(m.bbox_max));
    std::memcpy(m.bone_centroids, data.bone_centroids, sizeof(m.bone_centroids));

    glGenVertexArrays(1, &m.vao);
    glGenBuffers(1, &m.vbo);
    glGenBuffers(1, &m.ebo);
    glBindVertexArray(m.vao);

    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.vertices.size() * sizeof(RmdlVertex)), data.vertices.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.indices.size() * sizeof(uint16_t)), data.indices.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(RmdlVertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(RmdlVertex), reinterpret_cast<void*>(12));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(RmdlVertex), reinterpret_cast<void*>(24));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(RmdlVertex), reinterpret_cast<void*>(32));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(RmdlVertex), reinterpret_cast<void*>(36));

    glBindVertexArray(0);
    return m;
}

GpuMesh GlRenderer::upload_prop_mesh(const ModelData& data) {
    std::vector<SceneVertex> sv;
    sv.reserve(data.vertices.size());
    for (const auto& v : data.vertices) {
        sv.push_back({v.px, v.py, v.pz, v.nx, v.ny, v.nz, v.u, v.v});
    }
    GpuMesh m = upload_static_prim(sv, data.indices);
    std::memcpy(m.bbox_min, data.bbox_min, sizeof(m.bbox_min));
    std::memcpy(m.bbox_max, data.bbox_max, sizeof(m.bbox_max));
    return m;
}

void GlRenderer::destroy_mesh(GpuMesh& mesh) {
    if (mesh.ebo) glDeleteBuffers(1, &mesh.ebo);
    if (mesh.vbo) glDeleteBuffers(1, &mesh.vbo);
    if (mesh.vao) glDeleteVertexArrays(1, &mesh.vao);
    mesh = {};
}

GpuTexture GlRenderer::upload_texture(const TextureData& data, bool clamp_uv) {
    GpuTexture t{};
    t.width = data.width;
    t.height = data.height;
    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, clamp_uv ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, clamp_uv ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, clamp_uv ? GL_LINEAR : GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, data.width, data.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.rgba.data());
    if (!clamp_uv) {
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    return t;
}

void GlRenderer::destroy_texture(GpuTexture& tex) {
    if (tex.id) glDeleteTextures(1, &tex.id);
    tex = {};
}

GpuScene GlRenderer::upload_scene(const SceneData& data) {
    GpuScene sc{};
    std::memcpy(sc.bbox_min, data.bbox_min, sizeof(sc.bbox_min));
    std::memcpy(sc.bbox_max, data.bbox_max, sizeof(sc.bbox_max));

    sc.textures.reserve(data.textures.size());
    for (const auto& td : data.textures) {
        sc.textures.push_back(upload_texture(td, false));
    }

    sc.batches.reserve(data.batches.size());
    for (const auto& bd : data.batches) {
        if (bd.indices.empty()) continue;
        GpuSceneBatch gb{};
        gb.tex_index = bd.tex_index;
        gb.index_count = static_cast<uint32_t>(bd.indices.size());

        glGenVertexArrays(1, &gb.vao);
        glGenBuffers(1, &gb.vbo);
        glGenBuffers(1, &gb.ebo);
        glBindVertexArray(gb.vao);

        glBindBuffer(GL_ARRAY_BUFFER, gb.vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(bd.vertices.size() * sizeof(SceneVertex)), bd.vertices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gb.ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(bd.indices.size() * sizeof(uint32_t)), bd.indices.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), reinterpret_cast<void*>(0));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), reinterpret_cast<void*>(12));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), reinterpret_cast<void*>(24));

        glBindVertexArray(0);
        sc.batches.push_back(gb);
    }

    sc.loaded = !sc.batches.empty();
    return sc;
}

void GlRenderer::destroy_scene(GpuScene& scene) {
    for (auto& b : scene.batches) {
        if (b.ebo) glDeleteBuffers(1, &b.ebo);
        if (b.vbo) glDeleteBuffers(1, &b.vbo);
        if (b.vao) glDeleteVertexArrays(1, &b.vao);
    }
    for (auto& t : scene.textures) {
        destroy_texture(t);
    }
    scene.batches.clear();
    scene.textures.clear();
    scene.loaded = false;
}

void GlRenderer::begin_frame(int width, int height) {
    glViewport(0, 0, width, height);
    glClearColor(0.16f, 0.24f, 0.34f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glDepthMask(GL_FALSE);
    glDisable(GL_DEPTH_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glUseProgram(program_bg_);
    glBindVertexArray(bg_vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void GlRenderer::build_bird_bones(
    const GpuMesh& mesh,
    const AnimPoseParams& anim,
    std::array<Mat4, kMaxBones>& out_bones
) const {
    for (auto& m : out_bones) m = Mat4::identity();

    // Pivôs exatos dos 16 ossos gravados em RMDL v2 pelo exportador V4
    auto piv = [&](int idx) -> Vec3 {
        return {mesh.bone_centroids[idx][0], mesh.bone_centroids[idx][1], mesh.bone_centroids[idx][2]};
    };
    const bool has_wings = (mesh.bone_centroids[kMaxBones - 1][0] > 0.5f);
    const bool has_long_tail = (mesh.bone_centroids[kMaxBones - 1][2] > 0.5f);
    const float h = std::max(0.25f, mesh.bbox_max[1] - mesh.bbox_min[1]);

    const float spd = std::clamp(anim.move_speed, 0.0f, 1.0f);
    const float air = std::clamp(anim.airborne, 0.0f, 1.0f);
    const float ground = 1.0f - air;
    const float dash = std::clamp(anim.dash_blend, 0.0f, 1.0f);
    const float dance = std::clamp(anim.dance_energy, 0.0f, 1.0f);

    // 1. Raiz / Pelvis (bone 0): pulo elastico, corrida saltitante, inclinacao de curva e squash/stretch!
    float stride_sin = std::sin(anim.walk_phase);
    float stride_cos = std::cos(anim.walk_phase);
    float run_bob = std::fabs(stride_sin) * 0.042f * spd * ground;
    float idle_breath = std::sin(anim.time * 2.8f) * 0.008f * (1.0f - spd);
    float dance_bob = std::fabs(std::sin(anim.time * 6.5f)) * 0.045f * dance;

    float root_pitch = spd * ground * 0.18f + dash * 0.34f - std::clamp(anim.vel_y * 0.04f, -0.22f, 0.25f) * air;
    float root_roll = -anim.turn_lean * 0.20f + stride_sin * 0.075f * spd * ground + std::sin(anim.time * 6.5f) * 0.12f * dance;
    float sy = 1.0f + anim.squash * 0.16f;
    float sxz = 1.0f - anim.squash * 0.08f;

    Vec3 p_pelvis = piv(0);
    Mat4 m_pelvis = Mat4::multiply(
        Mat4::translate(0.0f, run_bob + idle_breath + dance_bob, 0.0f),
        rotate_around_pivot(
            p_pelvis,
            Mat4::multiply(
                Mat4::rotate_x(root_pitch),
                Mat4::multiply(Mat4::rotate_z(root_roll), Mat4::scale3(sxz, sy, sxz))
            )
        )
    );
    out_bones[0] = m_pelvis;

    // 2. Peito / Coluna (bone 1, filho de Pelvis 0)
    float chest_pitch = std::sin(anim.time * 2.8f) * 0.03f + spd * ground * 0.08f + std::sin(anim.time * 13.0f) * 0.06f * dance;
    float chest_yaw = -stride_sin * 0.10f * spd * ground + std::sin(anim.time * 6.5f) * 0.16f * dance;
    Mat4 m_chest = Mat4::multiply(
        m_pelvis,
        rotate_around_pivot(piv(1), Mat4::multiply(Mat4::rotate_y(chest_yaw), Mat4::rotate_x(chest_pitch)))
    );
    out_bones[1] = m_chest;

    // 3. Pescoco (bone 2 -> filho de Chest 1) e Cabeca/Bico (bone 3 -> filho de Neck 2)
    float head_nod = -root_pitch * 0.45f + std::sin(anim.walk_phase * 2.0f) * 0.07f * spd * ground
                     + std::sin(anim.time * 7.5f) * 0.15f * dance + std::sin(anim.time * 2.3f) * 0.04f;
    float head_yaw = anim.turn_lean * 0.30f + std::sin(anim.time * 1.9f) * 0.11f * (1.0f - spd * 0.6f);
    Mat4 m_neck = Mat4::multiply(
        m_chest,
        rotate_around_pivot(piv(2), Mat4::multiply(Mat4::rotate_y(head_yaw * 0.45f), Mat4::rotate_x(head_nod * 0.45f)))
    );
    Mat4 m_head = Mat4::multiply(
        m_neck,
        rotate_around_pivot(piv(3), Mat4::multiply(Mat4::rotate_y(head_yaw * 0.55f), Mat4::rotate_x(head_nod * 0.55f)))
    );
    out_bones[2] = m_neck;
    out_bones[3] = m_head;

    // 4. Cauda Base (bone 4 -> filho de Pelvis 0) e Ponta (bone 5 -> filho de TailBase 4)
    // Para araras de cauda longa (Blu/Jade), ergue a cauda suavemente acima do piso (+rotate_x ergue -Z)!
    float tail_lift = has_long_tail ? (0.58f * ground + 0.34f * air) : 0.0f;
    float tail_pitch = tail_lift + std::sin(anim.time * 4.5f) * 0.07f + stride_cos * 0.11f * spd * ground + air * 0.14f;
    float tail_yaw = stride_sin * 0.16f * spd * ground + std::sin(anim.time * 6.5f) * 0.22f * dance;
    Mat4 m_tail0 = Mat4::multiply(
        m_pelvis,
        rotate_around_pivot(piv(4), Mat4::multiply(Mat4::rotate_y(tail_yaw * 0.5f), Mat4::rotate_x(tail_pitch)))
    );
    Mat4 m_tail1 = Mat4::multiply(
        m_tail0,
        rotate_around_pivot(piv(5), Mat4::multiply(Mat4::rotate_y(tail_yaw * 0.6f), Mat4::rotate_x((tail_pitch - tail_lift) * 0.7f + (has_long_tail ? 0.12f * ground : 0.0f))))
    );
    out_bones[4] = m_tail0;
    out_bones[5] = m_tail1;

    // 5. Asas articuladas em 3 segmentos (Shoulder -> Elbow -> WingTip) com dobra elegante no chao!
    if (has_wings) {
        // No chao: asas dobradas PARA TRAS ao longo dos flancos (sem arrastar no chao e sem T-pose!)
        // No ar / pulo / planar / showcase: asas abrem suavemente e batem com defasagem realista nas pontas!
        float open_amt = anim.showcase ? 0.76f : std::clamp(air * 1.15f + anim.flap_boost * 0.70f + dance * 0.36f + spd * 0.14f, 0.0f, 1.0f);
        float fold_amt = 1.0f - open_amt;

        float flap_freq = 5.5f + air * 10.5f + anim.flap_boost * 6.0f + dance * 4.5f;
        float flap_amp = (0.06f + spd * 0.12f) * ground + (0.46f + anim.flap_boost * 0.26f) * air + dance * 0.22f;
        if (anim.showcase) {
            flap_freq = 3.6f;
            flap_amp = 0.18f;
        }
        bool gliding_pose = (air > 0.5f && anim.vel_y < -0.6f && anim.flap_boost < 0.2f);
        if (gliding_pose) flap_amp *= 0.45f;

        float ph = anim.time * flap_freq;
        float sh_flap  = std::sin(ph) * flap_amp;
        float el_flap  = std::sin(ph - 0.65f) * flap_amp * 0.62f;
        float tip_flap = std::sin(ph - 1.25f) * flap_amp * 0.42f;

        // Para L (+X): sweep_y positivo recolhe a asa para tras (-Z) rente ao corpo; fold_z suave (-0.34) evita arrastar no chao!
        for (int side = 0; side < 2; ++side) {
            float s = (side == 0) ? 1.0f : -1.0f;  // +1 = Esq (+X), -1 = Dir (-X)
            int b_sh  = (side == 0) ? 6 : 9;
            int b_el  = (side == 0) ? 7 : 10;
            int b_tip = (side == 0) ? 8 : 11;

            float sh_z = s * (-0.34f * fold_amt + sh_flap + (gliding_pose ? 0.14f : 0.0f));
            float sh_y = s * ( 1.06f * fold_amt + dash * 0.65f - 0.06f * open_amt);
            float sh_x = 0.08f * fold_amt;

            float el_z = s * ( 0.20f * fold_amt + el_flap);
            float el_y = s * ( 0.18f * fold_amt + dash * 0.22f);

            float tip_z = s * ( 0.10f * fold_amt + tip_flap);
            float tip_y = s * ( 0.08f * fold_amt);

            Mat4 m_sh = Mat4::multiply(
                m_chest,
                rotate_around_pivot(piv(b_sh), Mat4::multiply(Mat4::rotate_y(sh_y), Mat4::multiply(Mat4::rotate_z(sh_z), Mat4::rotate_x(sh_x))))
            );
            Mat4 m_el = Mat4::multiply(
                m_sh,
                rotate_around_pivot(piv(b_el), Mat4::multiply(Mat4::rotate_y(el_y), Mat4::rotate_z(el_z)))
            );
            Mat4 m_tip = Mat4::multiply(
                m_el,
                rotate_around_pivot(piv(b_tip), Mat4::multiply(Mat4::rotate_y(tip_y), Mat4::rotate_z(tip_z)))
            );
            out_bones[b_sh]  = m_sh;
            out_bones[b_el]  = m_el;
            out_bones[b_tip] = m_tip;
        }
    }

    // 6. Pernas articuladas (Hip -> Knee/Foot) com passada natural no chao e recolhimento no ar!
    // Em coordenadas +Y cima / +Z frente: rotate_x negativo avanca o pe (+Z), positivo dobra para tras (-Z).
    for (int side = 0; side < 2; ++side) {
        int b_hip  = (side == 0) ? 12 : 14;
        int b_knee = (side == 0) ? 13 : 15;
        float leg_ph = anim.walk_phase + (side == 1 ? 3.14159265f : 0.0f);
        float swing = std::sin(leg_ph);
        float lift = std::max(0.0f, std::cos(leg_ph));  // levanta o joelho apenas quando o pe avanca!

        float hip_x_ground  = -swing * 0.58f * spd - 0.14f * lift * spd;
        float knee_x_ground =  lift * 0.72f * spd;

        // No ar: recolhe as patinhas suavemente para tras sob o corpo
        float hip_x_air  = 0.36f + std::sin(anim.time * 6.0f + side * 1.5f) * 0.08f;
        float knee_x_air = 0.58f;

        float hip_x  = hip_x_ground * ground + hip_x_air * air;
        float knee_x = knee_x_ground * ground + knee_x_air * air;

        Mat4 m_hip = Mat4::multiply(m_pelvis, rotate_around_pivot(piv(b_hip), Mat4::rotate_x(hip_x)));
        Mat4 m_knee = Mat4::multiply(m_hip, rotate_around_pivot(piv(b_knee), Mat4::rotate_x(knee_x)));
        out_bones[b_hip]  = m_hip;
        out_bones[b_knee] = m_knee;
    }
    (void)h;
}

void GlRenderer::draw_skinned_mesh(
    const GpuMesh& mesh,
    const GpuTexture& tex,
    const Mat4& model,
    const Mat4& view,
    const Mat4& proj,
    const Vec3& cam_pos,
    const std::array<Mat4, kMaxBones>& bones,
    bool wireframe,
    Vec3 tint
) {
    if (!mesh.vao) return;
    glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);
    glUseProgram(program_skin_);
    glUniformMatrix4fv(su_model_, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(su_view_, 1, GL_FALSE, view.m);
    glUniformMatrix4fv(su_proj_, 1, GL_FALSE, proj.m);
    glUniform3f(su_cam_pos_, cam_pos.x, cam_pos.y, cam_pos.z);
    glUniform1i(su_use_tex_, tex.id ? 1 : 0);
    glUniform3f(su_tint_, tint.x, tint.y, tint.z);
    glUniform1f(su_alpha_, 1.0f);
    glUniformMatrix4fv(su_bones_, kMaxBones, GL_FALSE, bones[0].m);

    if (tex.id) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex.id);
    }

    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(mesh.index_count), GL_UNSIGNED_SHORT, nullptr);
    glBindVertexArray(0);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void GlRenderer::draw_static_mesh(
    const GpuMesh& mesh,
    const GpuTexture& tex,
    const Mat4& model,
    const Mat4& view,
    const Mat4& proj,
    const Vec3& cam_pos,
    bool wireframe,
    Vec3 tint
) {
    if (!mesh.vao) return;
    glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);
    glUseProgram(program_scene_);
    glUniformMatrix4fv(cu_model_, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(cu_view_, 1, GL_FALSE, view.m);
    glUniformMatrix4fv(cu_proj_, 1, GL_FALSE, proj.m);
    glUniform3f(cu_cam_pos_, cam_pos.x, cam_pos.y, cam_pos.z);
    glUniform1i(cu_use_tex_, tex.id ? 1 : 0);
    glUniform1i(cu_unlit_, 0);
    glUniform3f(cu_tint_, tint.x, tint.y, tint.z);
    glUniform1f(cu_alpha_, 1.0f);

    if (tex.id) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex.id);
    }

    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(mesh.index_count), GL_UNSIGNED_SHORT, nullptr);
    glBindVertexArray(0);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void GlRenderer::draw_scene(
    const GpuScene& scene,
    const Mat4& model,
    const Mat4& view,
    const Mat4& proj,
    const Vec3& cam_pos,
    bool wireframe
) {
    if (!scene.loaded) return;
    glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);
    glUseProgram(program_scene_);
    glUniformMatrix4fv(cu_model_, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(cu_view_, 1, GL_FALSE, view.m);
    glUniformMatrix4fv(cu_proj_, 1, GL_FALSE, proj.m);
    glUniform3f(cu_cam_pos_, cam_pos.x, cam_pos.y, cam_pos.z);
    glUniform1i(cu_unlit_, 0);
    glUniform1f(cu_alpha_, 1.0f);
    glUniform3f(cu_tint_, 1.0f, 1.0f, 1.0f);

    for (const auto& b : scene.batches) {
        bool has_tex = (b.tex_index >= 0 && b.tex_index < static_cast<int32_t>(scene.textures.size()) && scene.textures[b.tex_index].id != 0);
        glUniform1i(cu_use_tex_, has_tex ? 1 : 0);
        if (has_tex) {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, scene.textures[b.tex_index].id);
            glUniform3f(cu_tint_, 1.0f, 1.0f, 1.0f);
        } else {
            glUniform3f(cu_tint_, 0.68f, 0.64f, 0.58f);
        }
        glBindVertexArray(b.vao);
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(b.index_count), GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void GlRenderer::draw_pedestal(const Mat4& view, const Mat4& proj, float y_floor, float radius) {
    if (!pedestal_.vao) return;
    Mat4 model = Mat4::multiply(Mat4::translate(0.0f, y_floor, 0.0f), Mat4::scale(radius));
    glUseProgram(program_scene_);
    glUniformMatrix4fv(cu_model_, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(cu_view_, 1, GL_FALSE, view.m);
    glUniformMatrix4fv(cu_proj_, 1, GL_FALSE, proj.m);
    glUniform3f(cu_cam_pos_, 0.0f, 3.0f, 4.0f);
    glUniform1i(cu_use_tex_, 0);
    glUniform1i(cu_unlit_, 0);
    glUniform1f(cu_alpha_, 1.0f);
    glUniform3f(cu_tint_, 0.42f, 0.62f, 0.78f);
    glBindVertexArray(pedestal_.vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(pedestal_.index_count), GL_UNSIGNED_SHORT, nullptr);
    glBindVertexArray(0);
}

void GlRenderer::draw_shadow_blob(const Mat4& view, const Mat4& proj, Vec3 pos, float radius, float alpha) {
    if (!pedestal_.vao) return;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    Mat4 model = Mat4::multiply(Mat4::translate(pos.x, pos.y, pos.z), Mat4::scale(radius));
    glUseProgram(program_scene_);
    glUniformMatrix4fv(cu_model_, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(cu_view_, 1, GL_FALSE, view.m);
    glUniformMatrix4fv(cu_proj_, 1, GL_FALSE, proj.m);
    glUniform3f(cu_cam_pos_, pos.x, pos.y + 4.0f, pos.z + 4.0f);
    glUniform1i(cu_use_tex_, 0);
    glUniform1i(cu_unlit_, 1);
    glUniform3f(cu_tint_, 0.04f, 0.04f, 0.05f);
    glUniform1f(cu_alpha_, alpha);
    glBindVertexArray(pedestal_.vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(pedestal_.index_count), GL_UNSIGNED_SHORT, nullptr);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void GlRenderer::draw_ring(const Mat4& view, const Mat4& proj, Vec3 pos, float radius, Vec3 color) {
    if (!ring_.vao) return;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    Mat4 model = Mat4::multiply(Mat4::translate(pos.x, pos.y, pos.z), Mat4::scale(radius));
    glUseProgram(program_scene_);
    glUniformMatrix4fv(cu_model_, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(cu_view_, 1, GL_FALSE, view.m);
    glUniformMatrix4fv(cu_proj_, 1, GL_FALSE, proj.m);
    glUniform3f(cu_cam_pos_, pos.x, pos.y + 4.0f, pos.z + 4.0f);
    glUniform1i(cu_use_tex_, 0);
    glUniform1i(cu_unlit_, 1);
    glUniform3f(cu_tint_, color.x, color.y, color.z);
    glUniform1f(cu_alpha_, 0.90f);
    glBindVertexArray(ring_.vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(ring_.index_count), GL_UNSIGNED_SHORT, nullptr);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

}  // namespace rio
