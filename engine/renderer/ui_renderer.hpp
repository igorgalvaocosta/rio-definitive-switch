#pragma once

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

    void begin(int screen_w, int screen_h);
    void end();

    void draw_rect(float x, float y, float w, float h, Color4 col);
    void draw_panel(float x, float y, float w, float h, Color4 fill, Color4 border, float border_px = 3.0f);
    void draw_texture(uint32_t tex_id, float x, float y, float w, float h, Color4 tint = {1.0f, 1.0f, 1.0f, 1.0f});
    void draw_text(float x, float y, float scale, Color4 col, const std::string& text);
    void draw_text_centered(float cx, float y, float scale, Color4 col, const std::string& text);
    float measure_text(float scale, const std::string& text) const;

private:
    void flush_quad(float x, float y, float w, float h, float u0, float v0, float u1, float v1, Color4 col, uint32_t tex_id);

    uint32_t prog_ = 0;
    uint32_t vao_ = 0;
    uint32_t vbo_ = 0;
    int u_screen_ = -1;
    int u_color_ = -1;
    int u_use_tex_ = -1;
    int screen_w_ = 1280;
    int screen_h_ = 720;
};

}  // namespace rio
