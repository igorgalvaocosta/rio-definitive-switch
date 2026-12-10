#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <sys/stat.h>

#include "gl_loader_win.hpp"
#include "../../game/viewer_scene.hpp"

namespace {

bool dir_exists(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::string resolve_assets_dir(const char* argv0) {
    // 1. Tenta pasta relativa ao proprio executavel (ex.: dist/windows/assets ou ../switch/rio_definitive/assets)
    std::string exe_dir = ".";
    if (argv0) {
        std::string s(argv0);
        size_t p = s.find_last_of("/\\");
        if (p != std::string::npos) exe_dir = s.substr(0, p);
    }

    const std::string candidates[] = {
        exe_dir + "/assets",
        exe_dir + "/../switch/rio_definitive/assets",
        "dist/switch/rio_definitive/assets",
        "assets",
    };
    for (const auto& c : candidates) {
        if (dir_exists(c)) return c;
    }
    return "dist/switch/rio_definitive/assets";
}

}  // namespace

int main(int argc, char* argv[]) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) != 0) {
        std::printf("[ERR] SDL_Init falhou: %s\n", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    // Resolucao padrao 1280x720 (equivalente ao Nintendo Switch modo Portatil; redimensionavel ate 1080p+)
    int win_w = 1280;
    int win_h = 720;
    SDL_Window* win = SDL_CreateWindow(
        "Rio Definitive Edition (PC Preview — OpenGL 3.3)",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        win_w,
        win_h,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN
    );
    if (!win) {
        std::printf("[ERR] SDL_CreateWindow falhou: %s\n", SDL_GetError());
        SDL_Quit();
        return 2;
    }

    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    if (!ctx) {
        std::printf("[ERR] SDL_GL_CreateContext falhou: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 3;
    }

    if (!rio_gl_win::load_all_gl33()) {
        std::printf("[ERR] Falha ao carregar funcoes OpenGL 3.3 Core.\n");
        SDL_GL_DeleteContext(ctx);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 4;
    }

    SDL_GL_SetSwapInterval(1);  // VSync

    // Abre primeiro controle conectado (Xbox / Switch Pro / DualSense), se houver
    SDL_GameController* pad = nullptr;
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_IsGameController(i)) {
            pad = SDL_GameControllerOpen(i);
            if (pad) break;
        }
    }

    // Modo smoke-test opcional (--smoke-frames N [--screenshot arquivo.bmp])
    int smoke_limit = 0;
    std::string screenshot_path;
    std::string assets_dir = resolve_assets_dir(argv[0]);
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--smoke-frames" && i + 1 < argc) {
            smoke_limit = std::atoi(argv[++i]);
        } else if (a == "--screenshot" && i + 1 < argc) {
            screenshot_path = argv[++i];
        } else if (a.rfind("--", 0) != 0) {
            assets_dir = a;
        }
    }

    rio::ViewerScene scene;
    if (!scene.init(assets_dir)) {
        std::printf("[ERR] Falha ao inicializar ViewerScene (assets_dir=%s)\n", assets_dir.c_str());
        if (pad) SDL_GameControllerClose(pad);
        SDL_GL_DeleteContext(ctx);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 5;
    }

    std::printf(
        "=== Rio Definitive Edition (PC Build) ===\n"
        "Assets carregados: %d personagem(ns) de %s\n"
        "Controles:\n"
        "  - Setas Esq/Dir ou Q/E ou L/R : Trocar personagem (Blu, Jade, Rafael, Eva, Nico, Pedro, Nigel, Luiz)\n"
        "  - WASD ou Mouse Arrastar      : Girar e inclinar camera\n"
        "  - Scroll do Mouse ou +/-      : Zoom\n"
        "  - F ou Y                      : Alternar Wireframe\n"
        "  - Espaco ou X                 : Pausar/retomar auto-rotacao\n"
        "  - R ou B                      : Resetar camera\n"
        "  - ESC                         : Sair\n",
        scene.loaded_count(),
        assets_dir.c_str()
    );
    std::fflush(stdout);

    bool running = true;
    bool mouse_drag = false;
    uint64_t prev_counter = SDL_GetPerformanceCounter();
    const double perf_freq = static_cast<double>(SDL_GetPerformanceFrequency());

    int fps_frames = 0;
    double fps_accum = 0.0;
    double current_fps = 0.0;
    int total_frames = 0;

    while (running) {
        uint64_t now_counter = SDL_GetPerformanceCounter();
        float dt = static_cast<float>((now_counter - prev_counter) / perf_freq);
        prev_counter = now_counter;
        if (dt > 0.1f) dt = 0.0167f;

        rio::InputState in{};
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                win_w = ev.window.data1;
                win_h = ev.window.data2;
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                switch (ev.key.keysym.sym) {
                    case SDLK_ESCAPE: running = false; break;
                    case SDLK_RIGHT:
                    case SDLK_e: in.next_char = true; break;
                    case SDLK_LEFT:
                    case SDLK_q: in.prev_char = true; break;
                    case SDLK_f:
                    case SDLK_y: in.toggle_wireframe = true; break;
                    case SDLK_SPACE:
                    case SDLK_x: in.toggle_autorotate = true; break;
                    case SDLK_r:
                    case SDLK_b: in.reset_camera = true; break;
                    default: break;
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                mouse_drag = true;
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                mouse_drag = false;
            } else if (ev.type == SDL_MOUSEMOTION && mouse_drag) {
                in.stick_lx += static_cast<float>(ev.motion.xrel) * 0.18f;
                in.stick_ly += static_cast<float>(ev.motion.yrel) * 0.18f;
            } else if (ev.type == SDL_MOUSEWHEEL) {
                in.stick_ry += static_cast<float>(ev.wheel.y) * 2.5f;
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) in.next_char = true;
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) in.prev_char = true;
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_Y) in.toggle_wireframe = true;
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_X) in.toggle_autorotate = true;
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_B) in.reset_camera = true;
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) running = false;
            }
        }

        const uint8_t* keys = SDL_GetKeyboardState(nullptr);
        if (keys[SDL_SCANCODE_A]) in.stick_lx -= 1.0f;
        if (keys[SDL_SCANCODE_D]) in.stick_lx += 1.0f;
        if (keys[SDL_SCANCODE_W]) in.stick_ly += 1.0f;
        if (keys[SDL_SCANCODE_S]) in.stick_ly -= 1.0f;
        if (keys[SDL_SCANCODE_EQUALS] || keys[SDL_SCANCODE_UP]) in.stick_ry += 1.0f;
        if (keys[SDL_SCANCODE_MINUS] || keys[SDL_SCANCODE_DOWN]) in.stick_ry -= 1.0f;

        if (pad) {
            float lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
            float ly = -SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
            float ry = -SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
            if (lx > 0.15f || lx < -0.15f) in.stick_lx += lx;
            if (ly > 0.15f || ly < -0.15f) in.stick_ly += ly;
            if (ry > 0.15f || ry < -0.15f) in.stick_ry += ry;
        }

        scene.update(in, dt);
        scene.render(win_w, win_h);
        SDL_GL_SwapWindow(win);

        fps_frames++;
        fps_accum += dt;
        if (fps_accum >= 0.4) {
            current_fps = fps_frames / fps_accum;
            fps_frames = 0;
            fps_accum = 0.0;
            char title[256];
            std::snprintf(
                title,
                sizeof(title),
                "Rio Definitive Edition [PC] — %s (%d/%d) | %.0f FPS | Setas: Trocar | Mouse/WASD: Camera | F: Wireframe",
                scene.current_character_name(),
                scene.loaded_count() > 0 ? (scene.current_index() + 1) : 0,
                scene.loaded_count(),
                current_fps
            );
            SDL_SetWindowTitle(win, title);
        }

        total_frames++;
        if (smoke_limit > 0 && total_frames >= smoke_limit) {
            if (!screenshot_path.empty()) {
                std::vector<uint8_t> pixels(static_cast<size_t>(win_w) * static_cast<size_t>(win_h) * 4u);
                glReadPixels(0, 0, win_w, win_h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                // Inverte Y (OpenGL origem inferior esquerda -> BMP superior esquerda)
                std::vector<uint8_t> flipped(pixels.size());
                size_t row_bytes = static_cast<size_t>(win_w) * 4u;
                for (int y = 0; y < win_h; ++y) {
                    std::memcpy(
                        flipped.data() + static_cast<size_t>(y) * row_bytes,
                        pixels.data() + static_cast<size_t>(win_h - 1 - y) * row_bytes,
                        row_bytes
                    );
                }
                SDL_Surface* surf = SDL_CreateRGBSurfaceFrom(
                    flipped.data(), win_w, win_h, 32, static_cast<int>(row_bytes),
                    0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u
                );
                if (surf) {
                    SDL_SaveBMP(surf, screenshot_path.c_str());
                    SDL_FreeSurface(surf);
                    std::printf("[SMOKE OK] Screenshot salvo em: %s\n", screenshot_path.c_str());
                }
            }
            std::printf("[SMOKE OK] Renderizados %d frames com sucesso (%s).\n", total_frames, scene.current_character_name());
            std::fflush(stdout);
            break;
        }
    }

    scene.shutdown();
    if (pad) SDL_GameControllerClose(pad);
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
