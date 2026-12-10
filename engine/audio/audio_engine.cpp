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

    // 1. Trilhas musicais reais normalizadas
    const std::pair<const char*, const char*> music_files[] = {
        {"menu",  "bgm_menu.wav"},
        {"game",  "bgm_game.wav"},
        {"samba", "bgm_samba.wav"},
    };
    for (const auto& kv : music_files) {
        std::vector<int16_t> pcm;
        std::string full = assets_dir + "/audio/" + kv.second;
        if (load_wav_22k_stereo(full, pcm)) {
            tracks_.push_back({kv.first, std::move(pcm)});
            std::printf("[AUDIO OK] Musica real carregada: %s (%zu amostras)\n", kv.second, tracks_.back().samples.size());
        }
    }

    // 2. 11 Efeitos sonoros reais extraidos dos bancos SBNK do Xbox 360 (zero bipes sintetizados!)
    const char* sfx_files[static_cast<int>(SfxType::Count)] = {
        "sfx_ui_move.wav",
        "sfx_ui_confirm.wav",
        "sfx_jump.wav",
        "sfx_flap.wav",
        "sfx_dash.wav",
        "sfx_pickup.wav",
        "sfx_pickup_gold.wav",
        "sfx_crown_steal.wav",
        "sfx_note_perfect.wav",
        "sfx_note_miss.wav",
        "sfx_victory.wav",
    };
    sfx_clips_.resize(static_cast<size_t>(SfxType::Count));
    int loaded_sfx = 0;
    for (int i = 0; i < static_cast<int>(SfxType::Count); ++i) {
        sfx_clips_[i].id = sfx_files[i];
        if (load_wav_22k_stereo(assets_dir + "/audio/" + sfx_files[i], sfx_clips_[i].samples)) {
            loaded_sfx++;
        }
    }
    std::printf("[AUDIO OK] %d/%d efeitos sonoros reais SBNK carregados (Musica %.0f%% / SFX %.0f%%)\n",
                loaded_sfx, static_cast<int>(SfxType::Count), music_volume_ * 100.0f, sfx_volume_ * 100.0f);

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
    sfx_clips_.clear();
    voices_.clear();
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
    int idx = static_cast<int>(sfx);
    if (idx < 0 || idx >= static_cast<int>(sfx_clips_.size())) return;
    if (sfx_clips_[idx].samples.size() < 4) return;

    float per_gain = 1.0f;
    switch (sfx) {
        case SfxType::UiMove:      per_gain = 0.65f; break;
        case SfxType::UiConfirm:   per_gain = 0.80f; break;
        case SfxType::Jump:        per_gain = 0.72f; break;
        case SfxType::Flap:        per_gain = 0.55f; break;
        case SfxType::Dash:        per_gain = 0.78f; break;
        case SfxType::Pickup:      per_gain = 0.85f; break;
        case SfxType::PickupGold:  per_gain = 0.95f; break;
        case SfxType::CrownSteal:  per_gain = 0.95f; break;
        case SfxType::NotePerfect: per_gain = 0.85f; break;
        case SfxType::NoteMiss:    per_gain = 0.65f; break;
        case SfxType::Victory:     per_gain = 1.00f; break;
        default: break;
    }

    SDL_LockAudioDevice(dev_id_);
    if (voices_.size() >= 16) {
        voices_.erase(voices_.begin());
    }
    voices_.push_back({idx, 0.0f, std::clamp(pitch_mul, 0.65f, 1.55f), per_gain});
    SDL_UnlockAudioDevice(dev_id_);
}

void AudioEngine::sdl_callback(void* userdata, uint8_t* stream, int len) {
    auto* self = static_cast<AudioEngine*>(userdata);
    std::memset(stream, 0, static_cast<size_t>(len));
    self->mix(reinterpret_cast<int16_t*>(stream), len / 4);
}

void AudioEngine::mix(int16_t* out, int stereo_frames) {
    for (int f = 0; f < stereo_frames; ++f) {
        float l = 0.0f;
        float r = 0.0f;

        // 1. Musica de fundo real (alta, nitida e presente!)
        if (current_track_ >= 0 && current_track_ < static_cast<int>(tracks_.size())) {
            const auto& pcm = tracks_[current_track_].samples;
            if (pcm.size() >= 2) {
                l += (pcm[music_pos_] / 32768.0f) * music_volume_;
                r += (pcm[music_pos_ + 1] / 32768.0f) * music_volume_;
                music_pos_ += 2;
                if (music_pos_ + 1 >= pcm.size()) music_pos_ = 0;
            }
        }

        // 2. Vozes PCM reais de SFX com interpolacao linear de pitch
        for (size_t i = 0; i < voices_.size(); ) {
            auto& v = voices_[i];
            const auto& pcm = sfx_clips_[v.clip_idx].samples;
            size_t total_frames = pcm.size() / 2;
            size_t i0 = static_cast<size_t>(v.pos_frames);
            if (i0 + 1 >= total_frames) {
                voices_.erase(voices_.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            float frac = v.pos_frames - static_cast<float>(i0);
            float sl = (pcm[i0 * 2] * (1.0f - frac) + pcm[(i0 + 1) * 2] * frac) / 32768.0f;
            float sr = (pcm[i0 * 2 + 1] * (1.0f - frac) + pcm[(i0 + 1) * 2 + 1] * frac) / 32768.0f;
            float g = sfx_volume_ * v.gain;
            l += sl * g;
            r += sr * g;
            v.pos_frames += v.rate;
            ++i;
        }

        // Soft limiter suave para evitar distorcao em picos
        if (std::fabs(l) > 0.90f) l = std::tanh(l);
        if (std::fabs(r) > 0.90f) r = std::tanh(r);
        out[f * 2]     = static_cast<int16_t>(std::clamp(l, -0.99f, 0.99f) * 32767.0f);
        out[f * 2 + 1] = static_cast<int16_t>(std::clamp(r, -0.99f, 0.99f) * 32767.0f);
    }
}

}  // namespace rio
