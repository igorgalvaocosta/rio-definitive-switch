#include "gl_renderer.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#ifdef __SWITCH__
#include <glad/glad.h>
#else
#include "../platform/windows/gl_loader_win.hpp"
#endif

namespace rio {

namespace {

const char* kCharVertSrc = R"GLSL(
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

const char* kCharFragSrc = R"GLSL(
#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;

uniform sampler2D uDiffuse;
uniform vec3 uCamPos;
uniform int uUseTex;
uniform vec3 uTint;

out vec4 FragColor;

void main() {
    vec3 albedo = uTint;
    if (uUseTex != 0) {
        vec4 texSample = texture(uDiffuse, vUV);
        if (texSample.a < 0.22) {
            discard;
        }
        albedo *= texSample.rgb;
    }

    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorldPos);

    // Iluminacao tropical estilo Rio de Janeiro (Key Sol quente + Fill ceu azul + Rim light)
    vec3 L1 = normalize(vec3(0.55, 0.85, 0.65));
    vec3 L2 = normalize(vec3(-0.70, 0.30, -0.50));

    float ndl1 = max(dot(N, L1), 0.0);
    float ndl2 = max(dot(N, L2), 0.0);
    float hemi = 0.5 + 0.5 * N.y;

    vec3 ambient = mix(vec3(0.22, 0.26, 0.34), vec3(0.45, 0.56, 0.68), hemi);
    vec3 sunLight = vec3(1.05, 0.98, 0.88) * ndl1;
    vec3 fillLight = vec3(0.28, 0.42, 0.58) * ndl2;

    float rim = pow(1.0 - max(dot(N, V), 0.0), 3.0);
    vec3 rimLight = vec3(0.42, 0.72, 1.0) * rim * 0.42;

    vec3 color = albedo * (ambient + sunLight * 0.85 + fillLight * 0.45) + rimLight;
    FragColor = vec4(clamp(color, 0.0, 1.0), 1.0);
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
    // Gradiente tropical (azul-marinho -> azul ceu -> horizonte turquesa)
    vec3 bottomCol = vec3(0.05, 0.12, 0.22);
    vec3 midCol    = vec3(0.09, 0.29, 0.48);
    vec3 topCol    = vec3(0.16, 0.50, 0.78);
    float t = clamp(vScreenUV.y, 0.0, 1.0);
    vec3 col = t < 0.45
        ? mix(bottomCol, midCol, t / 0.45)
        : mix(midCol, topCol, (t - 0.45) / 0.55);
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

ModelData make_pedestal_disc() {
    ModelData d;
    constexpr int kSegs = 40;
    d.vertices.push_back({0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f});
    for (int i = 0; i <= kSegs; ++i) {
        float ang = (2.0f * 3.14159265f * i) / kSegs;
        float x = std::cos(ang);
        float z = std::sin(ang);
        d.vertices.push_back({x, 0.0f, z, 0.0f, 1.0f, 0.0f, 0.5f + 0.5f * x, 0.5f + 0.5f * z});
    }
    for (int i = 1; i <= kSegs; ++i) {
        d.indices.push_back(0);
        d.indices.push_back(static_cast<uint16_t>(i));
        d.indices.push_back(static_cast<uint16_t>(i + 1));
    }
    return d;
}

}  // namespace

bool GlRenderer::init() {
    program_char_ = link_program(kCharVertSrc, kCharFragSrc);
    program_bg_ = link_program(kBgVertSrc, kBgFragSrc);
    if (!program_char_ || !program_bg_) return false;

    glGenVertexArrays(1, &bg_vao_);

    u_model_ = glGetUniformLocation(program_char_, "uModel");
    u_view_ = glGetUniformLocation(program_char_, "uView");
    u_proj_ = glGetUniformLocation(program_char_, "uProj");
    u_cam_pos_ = glGetUniformLocation(program_char_, "uCamPos");
    u_use_tex_ = glGetUniformLocation(program_char_, "uUseTex");
    u_tint_ = glGetUniformLocation(program_char_, "uTint");

    glUseProgram(program_char_);
    GLint u_diff = glGetUniformLocation(program_char_, "uDiffuse");
    if (u_diff >= 0) glUniform1i(u_diff, 0);

    pedestal_ = upload_mesh(make_pedestal_disc());

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);  // Penas de aves tem faces de dupla camada em varios submeshes
    return true;
}

void GlRenderer::shutdown() {
    destroy_mesh(pedestal_);
    if (bg_vao_) {
        glDeleteVertexArrays(1, &bg_vao_);
        bg_vao_ = 0;
    }
    if (program_char_) {
        glDeleteProgram(program_char_);
        program_char_ = 0;
    }
    if (program_bg_) {
        glDeleteProgram(program_bg_);
        program_bg_ = 0;
    }
}

GpuMesh GlRenderer::upload_mesh(const ModelData& data) {
    GpuMesh m{};
    m.index_count = static_cast<uint32_t>(data.indices.size());
    std::memcpy(m.bbox_min, data.bbox_min, sizeof(m.bbox_min));
    std::memcpy(m.bbox_max, data.bbox_max, sizeof(m.bbox_max));

    glGenVertexArrays(1, &m.vao);
    glGenBuffers(1, &m.vbo);
    glGenBuffers(1, &m.ebo);

    glBindVertexArray(m.vao);

    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(data.vertices.size() * sizeof(RmdlVertex)),
        data.vertices.data(),
        GL_STATIC_DRAW
    );

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    glBufferData(
        GL_ELEMENT_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(data.indices.size() * sizeof(uint16_t)),
        data.indices.data(),
        GL_STATIC_DRAW
    );

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(RmdlVertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(RmdlVertex), reinterpret_cast<void*>(12));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(RmdlVertex), reinterpret_cast<void*>(24));

    glBindVertexArray(0);
    return m;
}

void GlRenderer::destroy_mesh(GpuMesh& mesh) {
    if (mesh.ebo) glDeleteBuffers(1, &mesh.ebo);
    if (mesh.vbo) glDeleteBuffers(1, &mesh.vbo);
    if (mesh.vao) glDeleteVertexArrays(1, &mesh.vao);
    mesh = {};
}

GpuTexture GlRenderer::upload_texture(const TextureData& data) {
    GpuTexture t{};
    t.width = data.width;
    t.height = data.height;

    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glTexImage2D(
        GL_TEXTURE_2D,
        0,
        GL_RGBA8,
        data.width,
        data.height,
        0,
        GL_RGBA,
        GL_UNSIGNED_BYTE,
        data.rgba.data()
    );
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    return t;
}

void GlRenderer::destroy_texture(GpuTexture& tex) {
    if (tex.id) glDeleteTextures(1, &tex.id);
    tex = {};
}

void GlRenderer::begin_frame(int width, int height) {
    glViewport(0, 0, width, height);
    glClearColor(0.06f, 0.14f, 0.24f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Fundo com gradiente tropical (sem gravar no Z-buffer)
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

void GlRenderer::draw_pedestal(const Mat4& view, const Mat4& proj, float y_floor, float radius) {
    if (!pedestal_.vao) return;
    Mat4 model = Mat4::multiply(Mat4::translate(0.0f, y_floor, 0.0f), Mat4::scale(radius));

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glUseProgram(program_char_);
    glUniformMatrix4fv(u_model_, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(u_view_, 1, GL_FALSE, view.m);
    glUniformMatrix4fv(u_proj_, 1, GL_FALSE, proj.m);
    glUniform3f(u_cam_pos_, 0.0f, 2.0f, 3.0f);
    glUniform1i(u_use_tex_, 0);
    glUniform3f(u_tint_, 0.85f, 0.76f, 0.56f);  // Areia clara de Copacabana

    glBindVertexArray(pedestal_.vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(pedestal_.index_count), GL_UNSIGNED_SHORT, nullptr);
    glBindVertexArray(0);
}

void GlRenderer::draw_mesh(
    const GpuMesh& mesh,
    const GpuTexture& tex,
    const Mat4& model,
    const Mat4& view,
    const Mat4& proj,
    const Vec3& cam_pos,
    bool wireframe
) {
    if (!mesh.vao) return;

    glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);
    glUseProgram(program_char_);
    glUniformMatrix4fv(u_model_, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(u_view_, 1, GL_FALSE, view.m);
    glUniformMatrix4fv(u_proj_, 1, GL_FALSE, proj.m);
    glUniform3f(u_cam_pos_, cam_pos.x, cam_pos.y, cam_pos.z);
    glUniform1i(u_use_tex_, tex.id ? 1 : 0);
    glUniform3f(u_tint_, 1.0f, 1.0f, 1.0f);

    if (tex.id) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex.id);
    }

    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(mesh.index_count), GL_UNSIGNED_SHORT, nullptr);
    glBindVertexArray(0);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

}  // namespace rio
