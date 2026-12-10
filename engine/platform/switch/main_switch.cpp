#include <switch.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <glad/glad.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>

#include "../../game/viewer_scene.hpp"

namespace {

EGLDisplay s_display = EGL_NO_DISPLAY;
EGLContext s_context = EGL_NO_CONTEXT;
EGLSurface s_surface = EGL_NO_SURFACE;

bool init_egl(NWindow* win) {
    s_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!s_display) return false;

    if (!eglInitialize(s_display, nullptr, nullptr)) return false;

    if (eglBindAPI(EGL_OPENGL_API) == EGL_FALSE) return false;

    static const EGLint framebuffer_attrs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE,        8,
        EGL_GREEN_SIZE,      8,
        EGL_BLUE_SIZE,       8,
        EGL_ALPHA_SIZE,      8,
        EGL_DEPTH_SIZE,      24,
        EGL_STENCIL_SIZE,    8,
        EGL_NONE
    };

    EGLConfig config = nullptr;
    EGLint num_configs = 0;
    eglChooseConfig(s_display, framebuffer_attrs, &config, 1, &num_configs);
    if (num_configs == 0) return false;

    s_surface = eglCreateWindowSurface(s_display, config, win, nullptr);
    if (!s_surface) return false;

    static const EGLint context_attrs[] = {
        EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,
        EGL_CONTEXT_MAJOR_VERSION_KHR, 3,
        EGL_CONTEXT_MINOR_VERSION_KHR, 3,
        EGL_NONE
    };

    s_context = eglCreateContext(s_display, config, EGL_NO_CONTEXT, context_attrs);
    if (!s_context) return false;

    if (!eglMakeCurrent(s_display, s_surface, s_surface, s_context)) return false;
    eglSwapInterval(s_display, 1);  // VSync 60 FPS
    return true;
}

void deinit_egl() {
    if (s_display != EGL_NO_DISPLAY) {
        eglMakeCurrent(s_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (s_context != EGL_NO_CONTEXT) {
            eglDestroyContext(s_display, s_context);
            s_context = EGL_NO_CONTEXT;
        }
        if (s_surface != EGL_NO_SURFACE) {
            eglDestroySurface(s_display, s_surface);
            s_surface = EGL_NO_SURFACE;
        }
        eglTerminate(s_display);
        s_display = EGL_NO_DISPLAY;
    }
}

bool dir_exists(const char* path) {
    struct stat st{};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

std::string resolve_assets_dir() {
    if (dir_exists("sdmc:/switch/rio_definitive/assets")) {
        return "sdmc:/switch/rio_definitive/assets";
    }
    if (dir_exists("assets")) {
        return "assets";
    }
    return "sdmc:/switch/rio_definitive/assets";
}

}  // namespace

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    NWindow* win = nwindowGetDefault();
    nwindowSetDimensions(win, 1920, 1080);

    if (!init_egl(win)) {
        deinit_egl();
        return 1;
    }

    if (!gladLoadGL()) {
        deinit_egl();
        return 2;
    }

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad{};
    padInitializeDefault(&pad);

    rio::ViewerScene scene;
    std::string assets_dir = resolve_assets_dir();
    if (!scene.init(assets_dir)) {
        deinit_egl();
        return 3;
    }

    u64 prev_tick = armGetSystemTick();
    const double tick_freq = static_cast<double>(armGetSystemTickFreq());

    while (appletMainLoop()) {
        u64 now_tick = armGetSystemTick();
        float dt = static_cast<float>((now_tick - prev_tick) / tick_freq);
        prev_tick = now_tick;
        if (dt > 0.1f) dt = 0.0167f;

        // Adapta resolucao automaticamente: 1080p no Dock, 720p no modo Portatil
        int width = 1280;
        int height = 720;
        if (appletGetOperationMode() == AppletOperationMode_Console) {
            width = 1920;
            height = 1080;
        }
        nwindowSetCrop(win, 0, 0, width, height);

        padUpdate(&pad);
        u64 k_down = padGetButtonsDown(&pad);
        u64 k_held = padGetButtons(&pad);
        HidAnalogStickState stick_l = padGetStickPos(&pad, 0);
        HidAnalogStickState stick_r = padGetStickPos(&pad, 1);

        rio::InputState in{};
        in.stick_lx = static_cast<float>(stick_l.x) / 32767.0f;
        in.stick_ly = static_cast<float>(stick_l.y) / 32767.0f;
        in.stick_ry = static_cast<float>(stick_r.y) / 32767.0f;
        if (k_held & HidNpadButton_ZR) in.stick_ry += 0.75f;
        if (k_held & HidNpadButton_ZL) in.stick_ry -= 0.75f;

        in.next_char = (k_down & (HidNpadButton_R | HidNpadButton_Right)) != 0;
        in.prev_char = (k_down & (HidNpadButton_L | HidNpadButton_Left)) != 0;
        in.toggle_wireframe = (k_down & HidNpadButton_Y) != 0;
        in.toggle_autorotate = (k_down & HidNpadButton_X) != 0;
        in.reset_camera = (k_down & HidNpadButton_B) != 0;
        in.quit = (k_down & HidNpadButton_Plus) != 0;

        if (in.quit) break;

        scene.update(in, dt);
        scene.render(width, height);
        eglSwapBuffers(s_display, s_surface);
    }

    scene.shutdown();
    deinit_egl();
    return 0;
}
