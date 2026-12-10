#include "audio_engine.hpp"

#include <SDL2/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace rio {

namespace {
constexpr int kSampleRate = 22050;
}

bool AudioEngine::load_wav_22k_stereo(const std::string& path, std::vector<int16_t>& out) {
    SDL_AudioSpec wav_spec{};
    uint8_t* wav_buf = nullptr;
    uint32_t wav_len = 0;
    if (!SDL_LoadWAV(path.c_str(), &wav_spec, &wav_buf, &wav_len)) {
        return false;
    }

    SDL_AudioCVT cvt{};
    if (SDL_BuildAudioCVT(&cvt, wav_spec.format, wav_spec.channels, wav_spec.freq,
                          AUDIO_S16LSB, 2, kSampleRate) < 0) {
        SDL_FreeWAV(wav_buf);
        return false;
    }

    if (cvt.needed) {
        std::vector<uint8_t> tmp(static_cast<size_t>(wav_len) * static_cast<size_t>(cvt.len_mult));
        std::memcpy(tmp.data(), wav_buf, wav_len);
        cvt.buf = tmp.data();
        cvt.len = static_cast<int>(wav_len);
        SDL_ConvertAudio(&cvt);
        size_t n_samples = static_cast<size_t>(cvt.len_cvt) / sizeof(int16_t);
        out.resize(n_samples);
        std::memcpy(out.data(), tmp.data(), static_cast<size_t>(cvt.len_cvt));
    } else {
        size_t n_samples = static_cast<size_t>(wav_len) / sizeof(int16_t);
        out.resize(n_samples);
        std::memcpy(out.data(), wav_buf, wav_len);
    }

    SDL_FreeWAV(wav_buf);
    return !out.empty();
}

bool AudioEngine::init(const std::string& assets_dir) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        std::printf("[AUDIO WARN] SDL_INIT_AUDIO falhou: %s\n", SDL_GetError());
        return false;
    }

    const std::pair<const char*, const char*> files[] = {
        {"menu",  "bgm_menu.wav"},
        {"game",  "bgm_game.wav"},
        {"samba", "bgm_samba.wav"},
    };
    for (const auto& kv : files) {
        std::vector<int16_t> pcm;
        std::string full = assets_dir + "/audio/" + kv.second;
        if (load_wav_22k_stereo(full, pcm)) {
            tracks_.push_back({kv.first, std::move(pcm)});
            std::printf("[AUDIO OK] Carregada trilha real: %s (%zu amostras)\n", kv.second, tracks_.back().samples.size());
        }
    }

    SDL_AudioSpec want{};
    want.freq = kSampleRate;
    want.format = AUDIO_S16LSB;
    want.channels = 2;
    want.samples = 1024;
    want.callback = &AudioEngine::sdl_callback;
    want.userdata = this;

    SDL_AudioSpec have{};
    dev_id_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (dev_id_ == 0) {
        std::printf("[AUDIO WARN] SDL_OpenAudioDevice falhou: %s\n", SDL_GetError());
        return false;
    }

    ready_ = true;
    SDL_PauseAudioDevice(dev_id_, 0);
    return true;
}

void AudioEngine::shutdown() {
    if (dev_id_ != 0) {
        SDL_CloseAudioDevice(dev_id_);
        dev_id_ = 0;
    }
    tracks_.clear();
    tones_.clear();
    ready_ = false;
}

void AudioEngine::play_music(const std::string& track_id) {
    if (!ready_) return;
    SDL_LockAudioDevice(dev_id_);
    int found = -1;
    for (int i = 0; i < static_cast<int>(tracks_.size()); ++i) {
        if (tracks_[i].id == track_id) {
            found = i;
            break;
        }
    }
    if (found < 0 && !tracks_.empty()) found = 0;
    if (found != current_track_) {
        current_track_ = found;
        music_pos_ = 0;
    }
    SDL_UnlockAudioDevice(dev_id_);
}

void AudioEngine::stop_music() {
    if (!ready_) return;
    SDL_LockAudioDevice(dev_id_);
    current_track_ = -1;
    music_pos_ = 0;
    SDL_UnlockAudioDevice(dev_id_);
}

void AudioEngine::play_sfx(SfxType sfx, float pitch_mul) {
    if (!ready_) return;
    SDL_LockAudioDevice(dev_id_);
    auto push = [&](float f0, float f1, float dur, float vol, bool sq = false) {
        if (tones_.size() < 24) {
            tones_.push_back({f0 * pitch_mul, f1 * pitch_mul, 0.0f, 0.0f, dur, vol, sq});
        }
    };
    switch (sfx) {
        case SfxType::UiMove:      push(520.0f, 640.0f, 0.055f, 0.16f); break;
        case SfxType::UiConfirm:   push(587.0f, 880.0f, 0.12f, 0.22f); break;
        case SfxType::Jump:        push(260.0f, 520.0f, 0.13f, 0.20f); break;
        case SfxType::Flap:        push(190.0f, 340.0f, 0.09f, 0.16f); break;
        case SfxType::Dash:        push(420.0f, 160.0f, 0.14f, 0.22f, true); break;
        case SfxType::Pickup:      push(660.0f, 990.0f, 0.11f, 0.24f); break;
        case SfxType::PickupGold:  push(880.0f, 1320.0f, 0.20f, 0.28f); break;
        case SfxType::CrownSteal:  push(523.0f, 1046.0f, 0.25f, 0.30f); break;
        case SfxType::NotePerfect: push(784.0f, 1175.0f, 0.12f, 0.26f); break;
        case SfxType::NoteMiss:    push(180.0f, 110.0f, 0.18f, 0.22f, true); break;
        case SfxType::Victory:
            push(523.25f, 523.25f, 0.16f, 0.24f);
            push(659.25f, 659.25f, 0.24f, 0.24f);
            push(783.99f, 1046.5f, 0.42f, 0.28f);
            break;
    }
    SDL_UnlockAudioDevice(dev_id_);
}

void AudioEngine::sdl_callback(void* userdata, uint8_t* stream, int len) {
    auto* self = static_cast<AudioEngine*>(userdata);
    std::memset(stream, 0, static_cast<size_t>(len));
    self->mix(reinterpret_cast<int16_t*>(stream), len / 4);
}

void AudioEngine::mix(int16_t* out, int stereo_frames) {
    const float dt = 1.0f / static_cast<float>(kSampleRate);

    for (int f = 0; f < stereo_frames; ++f) {
        float l = 0.0f;
        float r = 0.0f;

        if (current_track_ >= 0 && current_track_ < static_cast<int>(tracks_.size())) {
            const auto& pcm = tracks_[current_track_].samples;
            if (pcm.size() >= 2) {
                l += (pcm[music_pos_] / 32768.0f) * music_volume_;
                r += (pcm[music_pos_ + 1] / 32768.0f) * music_volume_;
                music_pos_ += 2;
                if (music_pos_ + 1 >= pcm.size()) music_pos_ = 0;
            }
        }

        for (size_t i = 0; i < tones_.size(); ) {
            auto& t = tones_[i];
            t.elapsed += dt;
            if (t.elapsed >= t.duration) {
                tones_.erase(tones_.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            float u = t.elapsed / t.duration;
            float freq = t.freq + (t.freq_end - t.freq) * u;
            t.phase += 2.0f * 3.14159265f * freq * dt;
            float env = (1.0f - u) * (1.0f - u);
            float s = t.square ? (std::sin(t.phase) >= 0.0f ? 0.5f : -0.5f) : std::sin(t.phase);
            float v = s * t.volume * env;
            l += v;
            r += v;
            ++i;
        }

        l = std::clamp(l, -0.98f, 0.98f);
        r = std::clamp(r, -0.98f, 0.98f);
        out[f * 2] = static_cast<int16_t>(l * 32767.0f);
        out[f * 2 + 1] = static_cast<int16_t>(r * 32767.0f);
    }
}

}  // namespace rio
