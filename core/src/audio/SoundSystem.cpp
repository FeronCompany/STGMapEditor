#include "audio/SoundSystem.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <xaudio2.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "audio/AudioAsset.h"
#include "diagnostics/Log.h"
#include "scene/SoundSourceComponent.h"

namespace cec {
namespace core {

namespace detail_sound_system {

constexpr UINT32 kStereoOutputChannels = 2;

std::string hresultText(HRESULT code) {
    char buffer[48] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08lX", static_cast<unsigned long>(code));
    return buffer;
}

WAVEFORMATEX makePcmFormat(int channels, int sample_rate) {
    WAVEFORMATEX format = {};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = static_cast<WORD>(channels);
    format.nSamplesPerSec = static_cast<DWORD>(sample_rate);
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(channels * sizeof(std::int16_t));
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    format.cbSize = 0;
    return format;
}

}  // namespace detail_sound_system
using namespace detail_sound_system;

struct SoundSystem::Impl {
    struct Voice {
        std::shared_ptr<const AudioAssetData> clip;
        IXAudio2SourceVoice* source = nullptr;
        bool loop = false;
        bool started = false;
        bool paused_by_system = false;
        double delay_remaining = 0.0;
        float last_gain = -1.0f;
        float last_pitch = -1.0f;
        UINT32 source_channels = 0;
        bool pan_applied = false;
        bool pan_error_logged = false;
        float last_left_gain = -1.0f;
        float last_right_gain = -1.0f;
    };

    mutable std::mutex mutex;
    bool enabled = false;
    bool paused = false;
    std::string asset_root;
    Vec3 listener = Vec3(0.0f);
    Vec3 listener_right = Vec3(1.0f, 0.0f, 0.0f);
    IXAudio2* xaudio2 = nullptr;
    IXAudio2MasteringVoice* mastering_voice = nullptr;
    bool com_initialized = false;
    std::unordered_map<std::string, std::shared_ptr<const AudioAssetData>> clips;
    std::unordered_map<const SoundSourceComponent*, Voice> voices;

    ~Impl() {
        stopAllLocked();
        shutdownEngineLocked();
    }

    bool ensureEngineLocked() {
        if (xaudio2) return true;
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        com_initialized = SUCCEEDED(com);
        const HRESULT create = XAudio2Create(&xaudio2, 0, XAUDIO2_DEFAULT_PROCESSOR);
        if (FAILED(create) || !xaudio2) {
            LOG_FILE_WARN("sound system: XAudio2 init failed ({})", hresultText(create));
            shutdownEngineLocked();
            return false;
        }
        const HRESULT master = xaudio2->CreateMasteringVoice(&mastering_voice, kStereoOutputChannels, 0, 0, nullptr,
                                                              nullptr, AudioCategory_GameEffects);
        if (FAILED(master) || !mastering_voice) {
            LOG_FILE_WARN("sound system: output device failed ({})", hresultText(master));
            shutdownEngineLocked();
            return false;
        }
        return true;
    }

    void destroyVoiceLocked(Voice& voice) {
        if (voice.source) {
            voice.source->Stop(0);
            voice.source->FlushSourceBuffers();
            voice.source->DestroyVoice();
            voice.source = nullptr;
        }
    }

    void stopAllLocked() {
        for (auto& entry : voices) destroyVoiceLocked(entry.second);
        voices.clear();
    }

    void shutdownEngineLocked() {
        if (mastering_voice) {
            mastering_voice->DestroyVoice();
            mastering_voice = nullptr;
        }
        if (xaudio2) {
            xaudio2->Release();
            xaudio2 = nullptr;
        }
        if (com_initialized) {
            CoUninitialize();
            com_initialized = false;
        }
    }

    bool setPanMatrixLocked(Voice& voice, float left_gain, float right_gain) {
        if (!voice.source || voice.source_channels == 0) return false;
        if (voice.pan_applied && std::fabs(left_gain - voice.last_left_gain) <= 1e-4f &&
            std::fabs(right_gain - voice.last_right_gain) <= 1e-4f) {
            return true;
        }
        std::vector<float> matrix;
        if (voice.source_channels == 1) {
            matrix = {left_gain, right_gain};
        } else if (voice.source_channels == 2) {
            matrix = {left_gain, 0.0f, 0.0f, right_gain};
        } else {
            // 多声道音源先等功率混合到双耳，再叠加左右声像增益。
            matrix.assign(static_cast<size_t>(voice.source_channels) * kStereoOutputChannels, 0.0f);
            const float downmix = 1.0f / std::sqrt(static_cast<float>(voice.source_channels));
            for (UINT32 channel = 0; channel < voice.source_channels; ++channel) {
                matrix[channel] = left_gain * downmix;
                matrix[static_cast<size_t>(voice.source_channels) + channel] = right_gain * downmix;
            }
        }
        const HRESULT result = voice.source->SetOutputMatrix(nullptr, voice.source_channels, kStereoOutputChannels,
                                                             matrix.data(), XAUDIO2_COMMIT_NOW);
        if (FAILED(result)) {
            if (!voice.pan_error_logged) {
                LOG_FILE_WARN("sound system: stereo pan failed ({})", hresultText(result));
                voice.pan_error_logged = true;
            }
            return false;
        }
        voice.pan_applied = true;
        voice.pan_error_logged = false;
        voice.last_left_gain = left_gain;
        voice.last_right_gain = right_gain;
        return true;
    }

    void updateStereoPanLocked(Voice& voice, const SoundSourceComponent& source) {
        float left_gain = 1.0f;
        float right_gain = 1.0f;
        source.stereoGains(listener, listener_right, &left_gain, &right_gain);
        setPanMatrixLocked(voice, left_gain, right_gain);
    }

    std::shared_ptr<const AudioAssetData> loadClipLocked(const std::string& relative_path) {
        namespace fs = std::filesystem;
        if (isBuiltinAudioReference(relative_path)) {
            const auto cached = clips.find(relative_path);
            if (cached != clips.end()) return cached->second;
            const std::string builtin_path = resolveBuiltinAudioPath(relative_path);
            if (builtin_path.empty()) {
                LOG_FILE_WARN("sound system: built-in audio not found: {}", relative_path);
                return nullptr;
            }
            auto data = std::make_shared<AudioAssetData>();
            std::string error;
            if (!decodeAudioFile(builtin_path, data.get(), &error)) {
                LOG_FILE_WARN("sound system: cannot decode built-in audio '{}': {}", relative_path, error);
                return nullptr;
            }
            clips[relative_path] = data;
            return data;
        }
        const fs::path relative = fs::u8path(relative_path);
        fs::path absolute = asset_root.empty() ? relative : fs::u8path(asset_root) / relative;
        std::error_code ec;
        if (!asset_root.empty() && !fs::is_regular_file(absolute, ec)) {
            const fs::path parent_candidate = fs::u8path(asset_root).parent_path() / relative;
            if (fs::is_regular_file(parent_candidate, ec)) absolute = parent_candidate;
        }
        const std::string key = absolute.lexically_normal().u8string();
        const auto found = clips.find(key);
        if (found != clips.end()) return found->second;
        auto data = std::make_shared<AudioAssetData>();
        std::string error;
        if (!loadAudioAsset(key, data.get(), &error)) {
            LOG_FILE_WARN("sound system: cannot load audio '{}': {}", key, error);
            return nullptr;
        }
        clips[key] = data;
        return data;
    }
};

SoundSystem::SoundSystem() : impl_(std::make_unique<Impl>()) {}

SoundSystem::~SoundSystem() = default;

SoundSystem& SoundSystem::instance() {
    static SoundSystem system;
    return system;
}

void SoundSystem::setEnabled(bool enabled) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->enabled == enabled) return;
    impl_->enabled = enabled;
    if (!enabled) {
        impl_->stopAllLocked();
        impl_->clips.clear();
        impl_->shutdownEngineLocked();
        impl_->paused = false;
    }
}

bool SoundSystem::enabled() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->enabled;
}

void SoundSystem::setPaused(bool paused) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->paused == paused) return;
    impl_->paused = paused;
    for (auto& entry : impl_->voices) {
        Impl::Voice& voice = entry.second;
        if (!voice.source || !voice.started) continue;
        if (paused) {
            voice.source->Stop(0);
            voice.paused_by_system = true;
        } else if (voice.paused_by_system) {
            voice.source->Start(0);
            voice.paused_by_system = false;
        }
    }
}

void SoundSystem::setAssetRoot(const std::string& root) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->asset_root == root) return;
    impl_->asset_root = root;
    impl_->stopAllLocked();
    impl_->clips.clear();
}

void SoundSystem::setListener(const Vec3& position) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->listener = position;
}

void SoundSystem::setListener(const Vec3& position, const Vec3& right) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->listener = position;
    const float right_length_squared = dot(right, right);
    if (right_length_squared > 1e-10f) {
        impl_->listener_right = right * (1.0f / std::sqrt(right_length_squared));
    }
}

void SoundSystem::update(float dt) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->enabled || impl_->paused || dt <= 0.0f) return;
    for (auto it = impl_->voices.begin(); it != impl_->voices.end();) {
        const SoundSourceComponent* component = it->first;
        Impl::Voice& voice = it->second;
        if (!voice.source || !component) {
            impl_->destroyVoiceLocked(voice);
            it = impl_->voices.erase(it);
            continue;
        }
        if (!voice.started) {
            voice.delay_remaining -= static_cast<double>(dt);
            if (voice.delay_remaining > 0.0) {
                ++it;
                continue;
            }
            const HRESULT start = voice.source->Start(0);
            if (FAILED(start)) {
                impl_->destroyVoiceLocked(voice);
                it = impl_->voices.erase(it);
                continue;
            }
            voice.started = true;
        }
        XAUDIO2_VOICE_STATE state = {};
        voice.source->GetState(&state, 0);
        if (!voice.loop && state.BuffersQueued == 0) {
            impl_->destroyVoiceLocked(voice);
            it = impl_->voices.erase(it);
            continue;
        }
        const float gain = component->effectiveGain(impl_->listener);
        if (std::fabs(gain - voice.last_gain) > 1e-4f) {
            voice.source->SetVolume(gain, XAUDIO2_COMMIT_NOW);
            voice.last_gain = gain;
        }
        const float pitch = std::clamp(component->pitch(), 0.25f, 4.0f);
        if (std::fabs(pitch - voice.last_pitch) > 1e-4f) {
            voice.source->SetFrequencyRatio(pitch, XAUDIO2_COMMIT_NOW);
            voice.last_pitch = pitch;
        }
        impl_->updateStereoPanLocked(voice, *component);
        ++it;
    }
}

bool SoundSystem::play(const SoundSourceComponent& source, bool loop) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->enabled) return false;
    if (source.audioAsset().empty()) {
        LOG_FILE_WARN("sound system: sound source has no audio asset");
        return false;
    }
    if (!impl_->ensureEngineLocked()) return false;
    const auto existing = impl_->voices.find(&source);
    if (existing != impl_->voices.end()) {
        impl_->destroyVoiceLocked(existing->second);
        impl_->voices.erase(existing);
    }
    std::shared_ptr<const AudioAssetData> clip = impl_->loadClipLocked(source.audioAsset());
    if (!clip || clip->samples.empty() || clip->channels <= 0 || clip->sample_rate <= 0) return false;
    const WAVEFORMATEX format = makePcmFormat(clip->channels, clip->sample_rate);
    IXAudio2SourceVoice* voice = nullptr;
    const HRESULT create = impl_->xaudio2->CreateSourceVoice(&voice, &format, 0, XAUDIO2_DEFAULT_FREQ_RATIO,
                                                              nullptr, nullptr, nullptr);
    if (FAILED(create) || !voice) {
        LOG_FILE_WARN("sound system: source voice failed ({})", hresultText(create));
        return false;
    }
    const unsigned long long total_frames =
        static_cast<unsigned long long>(clip->samples.size()) / static_cast<unsigned long long>(clip->channels);
    if (total_frames == 0) {
        voice->DestroyVoice();
        return false;
    }
    unsigned long long start_frame = static_cast<unsigned long long>(
        std::llround(std::max(0.0, static_cast<double>(source.startOffset())) * static_cast<double>(clip->sample_rate)));
    if (start_frame >= total_frames) start_frame = total_frames - 1;
    XAUDIO2_BUFFER buffer = {};
    buffer.Flags = XAUDIO2_END_OF_STREAM;
    buffer.AudioBytes = static_cast<UINT32>(clip->samples.size() * sizeof(std::int16_t));
    buffer.pAudioData = reinterpret_cast<const BYTE*>(clip->samples.data());
    buffer.PlayBegin = static_cast<UINT32>(start_frame);
    buffer.PlayLength = static_cast<UINT32>(total_frames - start_frame);
    buffer.LoopCount = loop ? XAUDIO2_LOOP_INFINITE : 0;
    const HRESULT submit = voice->SubmitSourceBuffer(&buffer);
    if (FAILED(submit)) {
        LOG_FILE_WARN("sound system: submit failed ({})", hresultText(submit));
        voice->DestroyVoice();
        return false;
    }
    voice->SetFrequencyRatio(std::clamp(source.pitch(), 0.25f, 4.0f), XAUDIO2_COMMIT_NOW);
    voice->SetVolume(source.effectiveGain(impl_->listener), XAUDIO2_COMMIT_NOW);
    Impl::Voice entry;
    entry.clip = clip;
    entry.source = voice;
    entry.loop = loop;
    entry.delay_remaining = static_cast<double>(std::max(0.0f, source.startDelay()));
    entry.last_gain = source.effectiveGain(impl_->listener);
    entry.last_pitch = source.pitch();
    entry.source_channels = static_cast<UINT32>(clip->channels);
    impl_->updateStereoPanLocked(entry, source);
    if (entry.delay_remaining <= 0.0) {
        const HRESULT start = voice->Start(0);
        if (FAILED(start)) {
            LOG_FILE_WARN("sound system: start failed ({})", hresultText(start));
            voice->DestroyVoice();
            return false;
        }
        entry.started = true;
    }
    impl_->voices.emplace(&source, std::move(entry));
    return true;
}

void SoundSystem::stop(const SoundSourceComponent* source) {
    if (!source) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const auto found = impl_->voices.find(source);
    if (found == impl_->voices.end()) return;
    impl_->destroyVoiceLocked(found->second);
    impl_->voices.erase(found);
}

bool SoundSystem::isPlaying(const SoundSourceComponent* source) const {
    if (!source) return false;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const auto found = impl_->voices.find(source);
    if (found == impl_->voices.end() || !found->second.started || !found->second.source) return false;
    XAUDIO2_VOICE_STATE state = {};
    found->second.source->GetState(&state, 0);
    if (!found->second.loop && state.BuffersQueued == 0) return false;
    return true;
}

void SoundSystem::stopAll() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->stopAllLocked();
}

}  // namespace core
}  // namespace cec
