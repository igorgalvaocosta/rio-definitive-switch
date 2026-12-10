#include <switch.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <glad/glad.h>

#include <cstdio>
#include <string>
#include <sys/stat.h>

#include "../../game/rio_game.hpp"

namespace {

EGLDisplay s_display = EGL_NO_DISPLAY;
EGLContext s_context = EGL_NO_CONTEXT;
EGLSurface s_surface = EGL_NO_SURFACE;

bool init_egl(NWindow* win) {
    s_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!s_display || !eglInitialize(s_display, nullptr, nullptr)) return false;
    if (eglBindAPI(EGL_OPENGL_API) == EGL_FALSE) return false;

    static const EGLint fb_attrs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
        EGL_NONE
    };
    EGLConfig config = nullptr;
    EGLint num_cfg = 0;
    eglChooseConfig(s_display, fb_attrs, &config, 1, &num_cfg);
    if (num_cfg == 0) return false;

    s_surface = eglCreateWindowSurface(s_display, config, win, nullptr);
    if (!s_surface) return false;

    static const EGLint ctx_attrs[] = {
        EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,
        EGL_CONTEXT_MAJOR_VERSION_KHR, 3,
        EGL_CONTEXT_MINOR_VERSION_KHR, 3,
        EGL_NONE
    };
    s_context = eglCreateContext(s_display, config, EGL_NO_CONTEXT, ctx_attrs);
    if (!s_context || !eglMakeCurrent(s_display, s_surface, s_surface, s_context)) return false;
    eglSwapInterval(s_display, 1);
    return true;
}

void deinit_egl() {
    if (s_display != EGL_NO_DISPLAY) {
        eglMakeCurrent(s_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (s_context != EGL_NO_CONTEXT) { eglDestroyContext(s_display, s_context); s_context = EGL_NO_CONTEXT; }
        if (s_surface != EGL_NO_SURFACE) { eglDestroySurface(s_display, s_surface); s_surface = EGL_NO_SURFACE; }
        eglTerminate(s_display);
        s_display = EGL_NO_DISPLAY;
    }
}

bool dir_exists(const char* path) {
    struct stat st{};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

std::string resolve_assets_dir() {
    if (dir_exists("sdmc:/switch/rio_definitive/assets")) return "sdmc:/switch/rio_definitive/assets";
    if (dir_exists("assets")) return "assets";
    return "sdmc:/switch/rio_definitive/assets";
}

}  // namespace

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    NWindow* win = nwindowGetDefault();
    nwindowSetDimensions(win, 1920, 1080);

    if (!init_egl(win) || !gladLoadGL()) {
        deinit_egl();
        return 1;
    }

    // Suporte a ate 4 jogadores locais (Joy-Cons / Pro Controllers)
    padConfigureInput(4, HidNpadStyleSet_NpadStandard);
    PadState pads[4]{};
    padInitializeDefault(&pads[0]);
    padInitialize(&pads[1], HidNpadIdType_No2);
    padInitialize(&pads[2], HidNpadIdType_No3);
    padInitialize(&pads[3], HidNpadIdType_No4);

    rio::RioGame game;
    if (!game.init(resolve_assets_dir())) {
        deinit_egl();
        return 2;
    }

    u64 prev_tick = armGetSystemTick();
    const double tick_freq = static_cast<double>(armGetSystemTickFreq());

    while (appletMainLoop()) {
        u64 now_tick = armGetSystemTick();
        float dt = static_cast<float>((now_tick - prev_tick) / tick_freq);
        prev_tick = now_tick;
        if (dt > 0.08f) dt = 0.0167f;

        int width = 1280;
        int height = 720;
        if (appletGetOperationMode() == AppletOperationMode_Console) {
            width = 1920;
            height = 1080;
        }
        nwindowSetCrop(win, 0, 0, width, height);

        rio::FrameInput in{};
        for (int p = 0; p < 4; ++p) {
            padUpdate(&pads[p]);
            u64 kd = padGetButtonsDown(&pads[p]);
            u64 kh = padGetButtons(&pads[p]);
            HidAnalogStickState sl = padGetStickPos(&pads[p], 0);
            HidAnalogStickState sr = padGetStickPos(&pads[p], 1);

            float lx = static_cast<float>(sl.x) / 32767.0f;
            float ly = static_cast<float>(sl.y) / 32767.0f;
            if (lx > 0.15f || lx < -0.15f) in.players[p].move_x = lx;
            if (ly > 0.15f || ly < -0.15f) in.players[p].move_y = ly;
            in.players[p].jump_pressed = (kd & HidNpadButton_A) != 0;
            in.players[p].jump_held = (kh & HidNpadButton_A) != 0;
            in.players[p].dash_pressed = (kd & (HidNpadButton_B | HidNpadButton_ZR)) != 0;
            in.players[p].lane_pressed[0] = (kd & (HidNpadButton_Y | HidNpadButton_Left)) != 0;
            in.players[p].lane_pressed[1] = (kd & (HidNpadButton_B | HidNpadButton_Down)) != 0;
            in.players[p].lane_pressed[2] = (kd & (HidNpadButton_X | HidNpadButton_Up)) != 0;
            in.players[p].lane_pressed[3] = (kd & (HidNpadButton_A | HidNpadButton_Right)) != 0;

            if (p == 0) {
                in.ui_up = (kd & (HidNpadButton_Up | HidNpadButton_StickLUp)) != 0;
                in.ui_down = (kd & (HidNpadButton_Down | HidNpadButton_StickLDown)) != 0;
                in.ui_left = (kd & (HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_L)) != 0;
                in.ui_right = (kd & (HidNpadButton_Right | HidNpadButton_StickLRight | HidNpadButton_R)) != 0;
                in.ui_confirm = (kd & HidNpadButton_A) != 0;
                in.ui_back = (kd & (HidNpadButton_B | HidNpadButton_Minus)) != 0;
                in.toggle_wireframe = (kd & HidNpadButton_Y) != 0;
                in.toggle_anim = (kd & HidNpadButton_X) != 0;
                in.cam_lx = lx;
                in.cam_ly = ly;
                in.cam_zoom = static_cast<float>(sr.y) / 32767.0f;
                if (kd & HidNpadButton_Plus) in.quit = true;
            }
        }

        if (in.quit) break;
        game.update(in, dt);
        if (game.wants_quit()) break;

        game.render(width, height);
        eglSwapBuffers(s_display, s_surface);
    }

    game.shutdown();
    deinit_egl();
    return 0;
}
