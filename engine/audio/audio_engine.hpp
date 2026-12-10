#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rio {

enum class SfxType {
    UiMove = 0,
    UiConfirm,
    Jump,
    Flap,
    Dash,
    Pickup,
    PickupGold,
    CrownSteal,
    NotePerfect,
    NoteMiss,
    Victory,
    Count
};

class AudioEngine {
public:
    bool init(const std::string& assets_dir);
    void shutdown();

    void play_music(const std::string& track_id);  // "menu", "game", "samba"
    void stop_music();
    void play_sfx(SfxType sfx, float pitch_mul = 1.0f);

private:
    struct AudioClip {
        std::string id;
        std::vector<int16_t> samples;  // 22050 Hz stereo intercalado
    };

    struct ActiveVoice {
        int clip_idx = -1;
        float pos_frames = 0.0f;  // em frames estereo (1 frame = 2 int16)
        float rate = 1.0f;
        float gain = 1.0f;
    };

    static void sdl_callback(void* userdata, uint8_t* stream, int len);
    void mix(int16_t* out, int stereo_frames);
    bool load_wav_22k_stereo(const std::string& path, std::vector<int16_t>& out);

    uint32_t dev_id_ = 0;
    std::vector<AudioClip> tracks_;
    std::vector<AudioClip> sfx_clips_;  // indexado por SfxType
    std::vector<ActiveVoice> voices_;
    int current_track_ = -1;
    size_t music_pos_ = 0;
    float music_volume_ = 0.86f;
    float sfx_volume_ = 0.48f;
    bool ready_ = false;
};

}  // namespace rio
