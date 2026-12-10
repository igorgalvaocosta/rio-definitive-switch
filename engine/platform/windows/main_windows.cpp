#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>

#include "gl_loader_win.hpp"
#include "../../game/rio_game.hpp"

namespace {

bool dir_exists(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::string resolve_assets_dir(const char* argv0) {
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

void save_gl_bmp(const std::string& path, int w, int h) {
    std::vector<uint8_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    std::vector<uint8_t> flipped(pixels.size());
    size_t row_bytes = static_cast<size_t>(w) * 4u;
    for (int y = 0; y < h; ++y) {
        std::memcpy(
            flipped.data() + static_cast<size_t>(y) * row_bytes,
            pixels.data() + static_cast<size_t>(h - 1 - y) * row_bytes,
            row_bytes
        );
    }
    SDL_Surface* surf = SDL_CreateRGBSurfaceFrom(
        flipped.data(), w, h, 32, static_cast<int>(row_bytes),
        0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u
    );
    if (surf) {
        SDL_SaveBMP(surf, path.c_str());
        SDL_FreeSurface(surf);
    }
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

    int win_w = 1280;
    int win_h = 720;
    SDL_Window* win = SDL_CreateWindow(
        "Rio Definitive Edition [PC — OpenGL 3.3]",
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
    if (!ctx || !rio_gl_win::load_all_gl33()) {
        std::printf("[ERR] Falha ao inicializar OpenGL 3.3 Core.\n");
        if (ctx) SDL_GL_DeleteContext(ctx);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 3;
    }
    SDL_GL_SetSwapInterval(1);

    SDL_GameController* pads[4] = {nullptr, nullptr, nullptr, nullptr};
    int pad_cnt = 0;
    for (int i = 0; i < SDL_NumJoysticks() && pad_cnt < 4; ++i) {
        if (SDL_IsGameController(i)) {
            pads[pad_cnt] = SDL_GameControllerOpen(i);
            if (pads[pad_cnt]) pad_cnt++;
        }
    }

    int smoke_limit = 0;
    std::string screenshot_path;
    std::string test_state;
    std::string assets_dir = resolve_assets_dir(argv[0]);
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--smoke-frames" && i + 1 < argc) {
            smoke_limit = std::atoi(argv[++i]);
        } else if (a == "--screenshot" && i + 1 < argc) {
            screenshot_path = argv[++i];
        } else if (a == "--state" && i + 1 < argc) {
            test_state = argv[++i];
        } else if (a.rfind("--", 0) != 0) {
            assets_dir = a;
        }
    }

    rio::RioGame game;
    if (!game.init(assets_dir)) {
        std::printf("[ERR] Falha ao inicializar RioGame (assets=%s)\n", assets_dir.c_str());
        for (auto* p : pads) if (p) SDL_GameControllerClose(p);
        SDL_GL_DeleteContext(ctx);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 4;
    }

    if (test_state == "fruits") game.force_state_for_test(rio::GameState::PlayingFruits);
    else if (test_state == "crown") game.force_state_for_test(rio::GameState::PlayingCrown);
    else if (test_state == "samba") game.force_state_for_test(rio::GameState::PlayingSamba);
    else if (test_state == "setup") game.force_state_for_test(rio::GameState::Setup);

    bool running = true;
    bool mouse_drag = false;
    uint64_t prev_counter = SDL_GetPerformanceCounter();
    const double perf_freq = static_cast<double>(SDL_GetPerformanceFrequency());

    int fps_frames = 0;
    double fps_accum = 0.0;
    int total_frames = 0;

    while (running) {
        uint64_t now_counter = SDL_GetPerformanceCounter();
        float dt = static_cast<float>((now_counter - prev_counter) / perf_freq);
        prev_counter = now_counter;
        if (dt > 0.08f) dt = 0.0167f;

        rio::FrameInput in{};
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                win_w = ev.window.data1;
                win_h = ev.window.data2;
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                switch (ev.key.keysym.sym) {
                    case SDLK_ESCAPE: in.ui_back = true; break;
                    case SDLK_RETURN:
                        in.ui_confirm = true;
                        in.players[1].jump_pressed = true;
                        break;
                    case SDLK_SPACE:
                        in.ui_confirm = true;
                        in.toggle_anim = true;
                        in.players[0].jump_pressed = true;
                        break;
                    case SDLK_LSHIFT:
                        in.players[0].dash_pressed = true;
                        break;
                    case SDLK_RCTRL:
                    case SDLK_RSHIFT:
                        in.players[1].dash_pressed = true;
                        break;
                    case SDLK_UP:
                        in.ui_up = true;
                        in.players[0].lane_pressed[2] = true;
                        break;
                    case SDLK_DOWN:
                        in.ui_down = true;
                        in.players[0].lane_pressed[1] = true;
                        break;
                    case SDLK_LEFT:
                        in.ui_left = true;
                        in.players[0].lane_pressed[0] = true;
                        break;
                    case SDLK_RIGHT:
                        in.ui_right = true;
                        in.players[0].lane_pressed[3] = true;
                        break;
                    case SDLK_w: in.ui_up = true; break;
                    case SDLK_s:
                        in.ui_down = true;
                        in.players[0].lane_pressed[1] = true;
                        break;
                    case SDLK_a:
                        in.ui_left = true;
                        in.players[0].lane_pressed[0] = true;
                        break;
                    case SDLK_d:
                        in.ui_right = true;
                        in.players[0].lane_pressed[2] = true;
                        break;
                    case SDLK_f:
                        in.toggle_wireframe = true;
                        in.players[0].lane_pressed[3] = true;
                        break;
                    case SDLK_r: in.reset_cam = true; break;
                    default: break;
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                mouse_drag = true;
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                mouse_drag = false;
            } else if (ev.type == SDL_MOUSEMOTION && mouse_drag) {
                in.cam_lx += static_cast<float>(ev.motion.xrel) * 0.18f;
                in.cam_ly += static_cast<float>(ev.motion.yrel) * 0.18f;
            } else if (ev.type == SDL_MOUSEWHEEL) {
                in.cam_zoom += static_cast<float>(ev.wheel.y) * 2.5f;
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                int slot = 0;
                for (int p = 0; p < pad_cnt; ++p) {
                    if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[p])) == ev.cbutton.which) {
                        slot = p;
                        break;
                    }
                }
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_A) {
                    in.players[slot].jump_pressed = true;
                    in.players[slot].lane_pressed[3] = true;
                    if (slot == 0) in.ui_confirm = true;
                }
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_B) {
                    in.players[slot].dash_pressed = true;
                    in.players[slot].lane_pressed[1] = true;
                    if (slot == 0) in.ui_back = true;
                }
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_X) in.players[slot].lane_pressed[2] = true;
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_Y) in.players[slot].lane_pressed[0] = true;
                if (slot == 0) {
                    if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP) in.ui_up = true;
                    if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) in.ui_down = true;
                    if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT) in.ui_left = true;
                    if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) in.ui_right = true;
                }
            }
        }

        // Teclado continuo P1 (WASD + Espaco) e P2 (Setas + Enter)
        const uint8_t* keys = SDL_GetKeyboardState(nullptr);
        if (keys[SDL_SCANCODE_A]) { in.players[0].move_x -= 1.0f; in.cam_lx -= 1.0f; }
        if (keys[SDL_SCANCODE_D]) { in.players[0].move_x += 1.0f; in.cam_lx += 1.0f; }
        if (keys[SDL_SCANCODE_W]) { in.players[0].move_y += 1.0f; in.cam_ly += 1.0f; }
        if (keys[SDL_SCANCODE_S]) { in.players[0].move_y -= 1.0f; in.cam_ly -= 1.0f; }
        in.players[0].jump_held = keys[SDL_SCANCODE_SPACE] != 0;

        if (keys[SDL_SCANCODE_LEFT])  in.players[1].move_x -= 1.0f;
        if (keys[SDL_SCANCODE_RIGHT]) in.players[1].move_x += 1.0f;
        if (keys[SDL_SCANCODE_UP])    in.players[1].move_y += 1.0f;
        if (keys[SDL_SCANCODE_DOWN])  in.players[1].move_y -= 1.0f;
        in.players[1].jump_held = keys[SDL_SCANCODE_RETURN] != 0;

        // Controles USB/Bluetooth (ate 4 jogadores!)
        for (int p = 0; p < pad_cnt; ++p) {
            float lx = SDL_GameControllerGetAxis(pads[p], SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
            float ly = -SDL_GameControllerGetAxis(pads[p], SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
            if (lx > 0.18f || lx < -0.18f) in.players[p].move_x += lx;
            if (ly > 0.18f || ly < -0.18f) in.players[p].move_y += ly;
            if (SDL_GameControllerGetButton(pads[p], SDL_CONTROLLER_BUTTON_A)) {
                in.players[p].jump_held = true;
            }
        }

        game.update(in, dt);
        if (game.wants_quit()) running = false;

        game.render(win_w, win_h);
        SDL_GL_SwapWindow(win);

        fps_frames++;
        fps_accum += dt;
        if (fps_accum >= 0.4) {
            double fps = fps_frames / fps_accum;
            fps_frames = 0;
            fps_accum = 0.0;
            SDL_SetWindowTitle(win, game.window_status_title(fps).c_str());
        }

        total_frames++;
        if (smoke_limit > 0 && total_frames >= smoke_limit) {
            if (!screenshot_path.empty()) {
                save_gl_bmp(screenshot_path, win_w, win_h);
                std::printf("[SMOKE OK] Screenshot salvo: %s\n", screenshot_path.c_str());
            }
            std::printf("[SMOKE OK] Renderizados %d frames no estado '%s'\n", total_frames, test_state.empty() ? "title" : test_state.c_str());
            std::fflush(stdout);
            break;
        }
    }

    game.shutdown();
    for (auto* p : pads) if (p) SDL_GameControllerClose(p);
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
