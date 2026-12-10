#include "ui_renderer.hpp"

#include <cctype>
#include <cstdio>

#ifdef __SWITCH__
#include <glad/glad.h>
#else
#include "../platform/windows/gl_loader_win.hpp"
#endif

namespace rio {

namespace {

const char* kUiVertSrc = R"GLSL(
#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aUV;

uniform vec2 uScreen;
out vec2 vUV;

void main() {
    vec2 ndc = (aPos / uScreen) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    vUV = aUV;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)GLSL";

const char* kUiFragSrc = R"GLSL(
#version 330 core
in vec2 vUV;
uniform vec4 uColor;
uniform int uUseTex;
uniform sampler2D uTex;
out vec4 FragColor;

void main() {
    vec4 c = uColor;
    if (uUseTex != 0) {
        c *= texture(uTex, vUV);
    }
    if (c.a < 0.01) discard;
    FragColor = c;
}
)GLSL";

// Fonte bitmap 5x7 compacta (ASCII 32..95 — cada linha usa 5 bits: bit 4 = esquerda, bit 0 = direita)
const uint8_t* glyph_5x7(char raw_ch) {
    unsigned char ch = static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(raw_ch)));
    static const uint8_t kBlank[7] = {0, 0, 0, 0, 0, 0, 0};
    static const uint8_t kTable[][7] = {
        // 0..9
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, // 0
        {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, // 1
        {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, // 2
        {0x1F,0x02,0x04,0x06,0x01,0x11,0x0E}, // 3
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, // 4
        {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, // 5
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, // 6
        {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, // 7
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, // 8
        {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, // 9
        // A..Z
        {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, // A
        {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, // B
        {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, // C
        {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, // D
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, // E
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, // F
        {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, // G
        {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, // H
        {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, // I
        {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, // J
        {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, // K
        {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, // L
        {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, // M
        {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, // N
        {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, // O
        {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, // P
        {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, // Q
        {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, // R
        {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, // S
        {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, // T
        {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, // U
        {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, // V
        {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, // W
        {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, // X
        {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, // Y
        {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, // Z
    };
    static const uint8_t kColon[7]  = {0x00,0x04,0x04,0x00,0x04,0x04,0x00};
    static const uint8_t kDash[7]   = {0x00,0x00,0x00,0x1F,0x00,0x00,0x00};
    static const uint8_t kPlus[7]   = {0x00,0x04,0x04,0x1F,0x04,0x04,0x00};
    static const uint8_t kSlash[7]  = {0x01,0x01,0x02,0x04,0x08,0x10,0x10};
    static const uint8_t kDot[7]    = {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C};
    static const uint8_t kBang[7]   = {0x04,0x04,0x04,0x04,0x04,0x00,0x04};
    static const uint8_t kLParen[7] = {0x02,0x04,0x08,0x08,0x08,0x04,0x02};
    static const uint8_t kRParen[7] = {0x08,0x04,0x02,0x02,0x02,0x04,0x08};
    static const uint8_t kPipe[7]   = {0x04,0x04,0x04,0x04,0x04,0x04,0x04};
    static const uint8_t kGt[7]     = {0x10,0x08,0x04,0x02,0x04,0x08,0x10};
    static const uint8_t kLt[7]     = {0x02,0x04,0x08,0x10,0x08,0x04,0x02};
    static const uint8_t kPct[7]    = {0x19,0x19,0x02,0x04,0x08,0x13,0x13};
    static const uint8_t kAmp[7]    = {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D};

    if (ch >= '0' && ch <= '9') return kTable[ch - '0'];
    if (ch >= 'A' && ch <= 'Z') return kTable[10 + (ch - 'A')];
    switch (ch) {
        case ':': return kColon;
        case '-': return kDash;
        case '+': return kPlus;
        case '/': return kSlash;
        case '.': return kDot;
        case '!': return kBang;
        case '(': return kLParen;
        case ')': return kRParen;
        case '|': return kPipe;
        case '>': return kGt;
        case '<': return kLt;
        case '%': return kPct;
        case '&': return kAmp;
        default:  return kBlank;
    }
}

uint32_t compile_ui_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::printf("[UI GL ERROR] %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

}  // namespace

bool UiRenderer::init() {
    GLuint vs = compile_ui_shader(GL_VERTEX_SHADER, kUiVertSrc);
    GLuint fs = compile_ui_shader(GL_FRAGMENT_SHADER, kUiFragSrc);
    if (!vs || !fs) return false;
    prog_ = glCreateProgram();
    glAttachShader(prog_, vs);
    glAttachShader(prog_, fs);
    glLinkProgram(prog_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    u_screen_ = glGetUniformLocation(prog_, "uScreen");
    u_color_ = glGetUniformLocation(prog_, "uColor");
    u_use_tex_ = glGetUniformLocation(prog_, "uUseTex");
    glUseProgram(prog_);
    glUniform1i(glGetUniformLocation(prog_, "uTex"), 0);

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, 6 * 4 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(8));
    glBindVertexArray(0);
    return true;
}

void UiRenderer::shutdown() {
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (prog_) { glDeleteProgram(prog_); prog_ = 0; }
}

void UiRenderer::begin(int screen_w, int screen_h) {
    screen_w_ = screen_w;
    screen_h_ = screen_h;
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glUseProgram(prog_);
    glUniform2f(u_screen_, static_cast<float>(screen_w), static_cast<float>(screen_h));
    glBindVertexArray(vao_);
}

void UiRenderer::end() {
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

void UiRenderer::flush_quad(float x, float y, float w, float h, float u0, float v0, float u1, float v1, Color4 col, uint32_t tex_id) {
    const float verts[24] = {
        x,     y,     u0, v0,
        x + w, y,     u1, v0,
        x + w, y + h, u1, v1,
        x,     y,     u0, v0,
        x + w, y + h, u1, v1,
        x,     y + h, u0, v1,
    };
    glUniform4f(u_color_, col.r, col.g, col.b, col.a);
    glUniform1i(u_use_tex_, tex_id != 0 ? 1 : 0);
    if (tex_id != 0) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex_id);
    }
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(verts), verts);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void UiRenderer::draw_rect(float x, float y, float w, float h, Color4 col) {
    flush_quad(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, col, 0);
}

void UiRenderer::draw_panel(float x, float y, float w, float h, Color4 fill, Color4 border, float border_px) {
    draw_rect(x - border_px, y - border_px, w + border_px * 2.0f, h + border_px * 2.0f, border);
    draw_rect(x, y, w, h, fill);
}

void UiRenderer::draw_texture(uint32_t tex_id, float x, float y, float w, float h, Color4 tint) {
    if (!tex_id) return;
    flush_quad(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, tint, tex_id);
}

float UiRenderer::measure_text(float scale, const std::string& text) const {
    if (text.empty()) return 0.0f;
    return static_cast<float>(text.size()) * 6.0f * scale - scale;
}

void UiRenderer::draw_text(float x, float y, float scale, Color4 col, const std::string& text) {
    // Sombra suave para contraste maximo sobre cenarios 3D coloridos
    Color4 shadow{0.02f, 0.04f, 0.08f, col.a * 0.78f};
    float cx = x;
    for (char ch : text) {
        const uint8_t* rows = glyph_5x7(ch);
        for (int r = 0; r < 7; ++r) {
            uint8_t bits = rows[r];
            if (!bits) continue;
            for (int c = 0; c < 5; ++c) {
                if (bits & (1u << (4 - c))) {
                    float px = cx + c * scale;
                    float py = y + r * scale;
                    draw_rect(px + scale * 0.45f, py + scale * 0.45f, scale, scale, shadow);
                    draw_rect(px, py, scale, scale, col);
                }
            }
        }
        cx += 6.0f * scale;
    }
}

void UiRenderer::draw_text_centered(float cx, float y, float scale, Color4 col, const std::string& text) {
    float w = measure_text(scale, text);
    draw_text(cx - w * 0.5f, y, scale, col, text);
}

}  // namespace rio
