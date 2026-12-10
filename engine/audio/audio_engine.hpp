#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rio {

enum class SfxType {
    UiMove,
    UiConfirm,
    Jump,
    Flap,
    Dash,
    Pickup,
    PickupGold,
    CrownSteal,
    NotePerfect,
    NoteMiss,
    Victory
};

class AudioEngine {
public:
    bool init(const std::string& assets_dir);
    void shutdown();

    void play_music(const std::string& track_id);  // "menu", "game", "samba"
    void stop_music();
    void play_sfx(SfxType sfx, float pitch_mul = 1.0f);

private:
    struct MusicTrack {
        std::string id;
        std::vector<int16_t> samples;  // 22050 Hz stereo intercalado
    };

    struct ActiveTone {
        float freq = 440.0f;
        float freq_end = 440.0f;
        float phase = 0.0f;
        float elapsed = 0.0f;
        float duration = 0.12f;
        float volume = 0.25f;
        bool square = false;
    };

    static void sdl_callback(void* userdata, uint8_t* stream, int len);
    void mix(int16_t* out, int stereo_frames);
    bool load_wav_22k_stereo(const std::string& path, std::vector<int16_t>& out);

    uint32_t dev_id_ = 0;
    std::vector<MusicTrack> tracks_;
    int current_track_ = -1;
    size_t music_pos_ = 0;
    float music_volume_ = 0.42f;
    std::vector<ActiveTone> tones_;
    bool ready_ = false;
};

}  // namespace rio
