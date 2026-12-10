#include "ui_renderer.hpp"

#include <algorithm>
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
uniform vec4 uOutline;
uniform int uMode;   // 0 = solid rect, 1 = RGBA texture, 2 = Rio 2-channel cartoon font (G=fill, R=outline, A=alpha)
uniform sampler2D uTex;
out vec4 FragColor;

void main() {
    if (uMode == 0) {
        if (uColor.a < 0.01) discard;
        FragColor = uColor;
        return;
    }
    vec4 s = texture(uTex, vUV);
    if (uMode == 2) {
        // Fonte oficial Rio (0x401001F6): G = preenchimento interno, R = contorno cartoon espesso, A = alfa suave!
        float alpha = s.a * uColor.a;
        if (alpha < 0.04) discard;
        float fill_t = smoothstep(0.18, 0.72, s.g);
        vec3 rgb = mix(uOutline.rgb, uColor.rgb, fill_t);
        FragColor = vec4(rgb, alpha);
        return;
    }
    vec4 c = uColor * s;
    if (c.a < 0.01) discard;
    FragColor = c;
}
)GLSL";

char normalize_rio_char(char raw_ch) {
    unsigned char ch = static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(raw_ch)));
    if (ch == '/' || ch == '|') return '-';
    if (ch == ',' || ch == ';') return '.';
    if (ch == '(' || ch == ')' || ch == '<' || ch == '>') return ' ';
    return static_cast<char>(ch);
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
    u_outline_ = glGetUniformLocation(prog_, "uOutline");
    u_mode_ = glGetUniformLocation(prog_, "uMode");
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

bool UiRenderer::set_rio_font(const RioFontData& font_data, uint32_t font_tex_id) {
    if (!font_tex_id || font_data.glyphs.empty()) return false;
    font_tex_ = font_tex_id;
    for (auto& g : glyphs_) g.valid = false;
    for (const auto& rec : font_data.glyphs) {
        if (rec.code < 128) {
            glyphs_[rec.code] = {true, rec.u0, rec.v0, rec.u1, rec.v1, rec.aspect};
        }
    }
    font_loaded_ = true;
    return true;
}

void UiRenderer::shutdown() {
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (prog_) { glDeleteProgram(prog_); prog_ = 0; }
    font_loaded_ = false;
    font_tex_ = 0;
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

void UiRenderer::flush_quad(
    float x, float y, float w, float h,
    float u0, float v0, float u1, float v1,
    Color4 col, Color4 outline, uint32_t tex_id, int mode
) {
    const float verts[24] = {
        x,     y,     u0, v0,
        x + w, y,     u1, v0,
        x + w, y + h, u1, v1,
        x,     y,     u0, v0,
        x + w, y + h, u1, v1,
        x,     y + h, u0, v1,
    };
    glUniform4f(u_color_, col.r, col.g, col.b, col.a);
    glUniform4f(u_outline_, outline.r, outline.g, outline.b, outline.a);
    glUniform1i(u_mode_, mode);
    if (tex_id != 0 && mode != 0) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex_id);
    }
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(verts), verts);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void UiRenderer::draw_rect(float x, float y, float w, float h, Color4 col) {
    flush_quad(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, col, {0, 0, 0, 0}, 0, 0);
}

void UiRenderer::draw_panel(float x, float y, float w, float h, Color4 fill, Color4 border, float border_px) {
    draw_rect(x - border_px, y - border_px, w + border_px * 2.0f, h + border_px * 2.0f, border);
    draw_rect(x, y, w, h, fill);
}

void UiRenderer::draw_texture(uint32_t tex_id, float x, float y, float w, float h, Color4 tint) {
    if (!tex_id) return;
    flush_quad(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, tint, {0, 0, 0, 0}, tex_id, 1);
}

void UiRenderer::draw_texture_uv(
    uint32_t tex_id,
    float x, float y, float w, float h,
    float u0, float v0, float u1, float v1,
    Color4 tint
) {
    if (!tex_id) return;
    flush_quad(x, y, w, h, u0, v0, u1, v1, tint, {0, 0, 0, 0}, tex_id, 1);
}

float UiRenderer::measure_text_px(float height_px, const std::string& text, float letter_spacing) const {
    if (text.empty()) return 0.0f;
    float total = 0.0f;
    float sp_w = height_px * 0.36f;
    float gap = height_px * letter_spacing;
    for (size_t i = 0; i < text.size(); ++i) {
        char c = normalize_rio_char(text[i]);
        unsigned char uc = static_cast<unsigned char>(c);
        if (c == ' ') {
            total += sp_w;
        } else if (font_loaded_ && uc < 128 && glyphs_[uc].valid) {
            total += height_px * glyphs_[uc].aspect;
        } else {
            total += height_px * 0.55f;
        }
        if (i + 1 < text.size()) total += gap;
    }
    return total;
}

void UiRenderer::draw_text_px(
    float x, float y, float height_px,
    Color4 fill, Color4 outline,
    const std::string& text,
    float letter_spacing
) {
    if (!font_loaded_ || !font_tex_ || text.empty()) return;

    float sp_w = height_px * 0.36f;
    float gap = height_px * letter_spacing;
    float sh_dx = std::max(1.5f, height_px * 0.07f);
    float sh_dy = std::max(2.0f, height_px * 0.09f);
    Color4 shadow_col{0.02f, 0.05f, 0.12f, fill.a * 0.55f};

    // Pass 1: sombra projetada sutil (estilo oficial Xbox 360)
    float cx = x;
    for (char raw : text) {
        char c = normalize_rio_char(raw);
        unsigned char uc = static_cast<unsigned char>(c);
        if (c == ' ') { cx += sp_w + gap; continue; }
        if (uc < 128 && glyphs_[uc].valid) {
            const auto& g = glyphs_[uc];
            float gw = height_px * g.aspect;
            flush_quad(cx + sh_dx, y + sh_dy, gw, height_px, g.u0, g.v0, g.u1, g.v1, shadow_col, shadow_col, font_tex_, 2);
            cx += gw + gap;
        } else {
            cx += sp_w + gap;
        }
    }

    // Pass 2: texto cartoon oficial com preenchimento e contorno nitido
    cx = x;
    for (char raw : text) {
        char c = normalize_rio_char(raw);
        unsigned char uc = static_cast<unsigned char>(c);
        if (c == ' ') { cx += sp_w + gap; continue; }
        if (uc < 128 && glyphs_[uc].valid) {
            const auto& g = glyphs_[uc];
            float gw = height_px * g.aspect;
            flush_quad(cx, y, gw, height_px, g.u0, g.v0, g.u1, g.v1, fill, outline, font_tex_, 2);
            cx += gw + gap;
        } else {
            cx += sp_w + gap;
        }
    }
}

void UiRenderer::draw_text_centered_px(
    float cx, float y, float height_px,
    Color4 fill, Color4 outline,
    const std::string& text,
    float letter_spacing
) {
    float w = measure_text_px(height_px, text, letter_spacing);
    draw_text_px(cx - w * 0.5f, y, height_px, fill, outline, text, letter_spacing);
}

float UiRenderer::measure_text(float scale, const std::string& text) const {
    return measure_text_px(scale * 11.5f, text);
}

void UiRenderer::draw_text(float x, float y, float scale, Color4 col, const std::string& text) {
    draw_text_px(x, y, scale * 11.5f, col, {0.03f, 0.08f, 0.18f, 1.0f}, text);
}

void UiRenderer::draw_text_centered(float cx, float y, float scale, Color4 col, const std::string& text) {
    draw_text_centered_px(cx, y, scale * 11.5f, col, {0.03f, 0.08f, 0.18f, 1.0f}, text);
}

}  // namespace rio
