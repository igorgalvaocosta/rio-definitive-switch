#pragma once

#include <array>
#include <cstdint>
#include <string>
#include "gl_renderer.hpp"

namespace rio {

struct Color4 {
    float r, g, b, a;
};

class UiRenderer {
public:
    bool init();
    void shutdown();

    bool set_rio_font(const RioFontData& font_data, uint32_t font_tex_id);
    bool has_rio_font() const { return font_loaded_; }

    void begin(int screen_w, int screen_h);
    void end();

    void draw_rect(float x, float y, float w, float h, Color4 col);
    void draw_panel(float x, float y, float w, float h, Color4 fill, Color4 border, float border_px = 3.0f);
    void draw_texture(uint32_t tex_id, float x, float y, float w, float h, Color4 tint = {1.0f, 1.0f, 1.0f, 1.0f});
    void draw_texture_uv(
        uint32_t tex_id,
        float x, float y, float w, float h,
        float u0, float v0, float u1, float v1,
        Color4 tint = {1.0f, 1.0f, 1.0f, 1.0f}
    );

    // Texto usando a fonte cartoon oficial do Rio (0x401001F6) com contorno desenhado e sombra!
    void draw_text_px(
        float x, float y, float height_px,
        Color4 fill, Color4 outline,
        const std::string& text,
        float letter_spacing = 0.04f
    );
    void draw_text_centered_px(
        float cx, float y, float height_px,
        Color4 fill, Color4 outline,
        const std::string& text,
        float letter_spacing = 0.04f
    );
    float measure_text_px(float height_px, const std::string& text, float letter_spacing = 0.04f) const;

    // Helpers de compatibilidade (mapeia scale -> height_px automaticamente)
    void draw_text(float x, float y, float scale, Color4 col, const std::string& text);
    void draw_text_centered(float cx, float y, float scale, Color4 col, const std::string& text);
    float measure_text(float scale, const std::string& text) const;

private:
    struct GlyphEntry {
        bool valid = false;
        float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
        float aspect = 0.7f;
    };

    void flush_quad(
        float x, float y, float w, float h,
        float u0, float v0, float u1, float v1,
        Color4 col, Color4 outline, uint32_t tex_id, int mode
    );

    uint32_t prog_ = 0;
    uint32_t vao_ = 0;
    uint32_t vbo_ = 0;
    int u_screen_ = -1;
    int u_color_ = -1;
    int u_outline_ = -1;
    int u_mode_ = -1;
    int screen_w_ = 1280;
    int screen_h_ = 720;

    bool font_loaded_ = false;
    uint32_t font_tex_ = 0;
    std::array<GlyphEntry, 128> glyphs_{};
};

}  // namespace rio
