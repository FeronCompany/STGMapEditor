#include "editor/AudioPlayer.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <xaudio2.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace cec {
namespace editor {

namespace detail_audio_player {

std::string hresultText(HRESULT code) {
    char buffer[48] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08lX", static_cast<unsigned long>(code));
    return buffer;
}

}  // namespace detail_audio_player
using namespace detail_audio_player;

AudioPlayer::~AudioPlayer() { close(); }

bool AudioPlayer::applyVolume(std::string* error) {
    if (!source_voice_) return true;
    const HRESULT hr = source_voice_->SetVolume(effectiveVolume(), XAUDIO2_COMMIT_NOW);
    if (SUCCEEDED(hr)) return true;
    if (error) *error = "XAudio2 volume failed (" + hresultText(hr) + ")";
    return false;
}

bool AudioPlayer::submitFromBase(std::string* error) {
    if (!source_voice_ || total_frames_ == 0) return false;
    if (base_frame_ >= total_frames_) base_frame_ = 0;
    source_voice_->FlushSourceBuffers();
    XAUDIO2_BUFFER buffer = {};
    buffer.Flags = XAUDIO2_END_OF_STREAM;
    buffer.AudioBytes = static_cast<UINT32>(samples_.size() * sizeof(std::int16_t));
    buffer.pAudioData = reinterpret_cast<const BYTE*>(samples_.data());
    buffer.PlayBegin = static_cast<UINT32>(base_frame_);
    buffer.PlayLength = static_cast<UINT32>(total_frames_ - base_frame_);
    const HRESULT hr = source_voice_->SubmitSourceBuffer(&buffer);
    if (SUCCEEDED(hr)) return true;
    if (error) *error = "XAudio2 submit failed (" + hresultText(hr) + ")";
    return false;
}

void AudioPlayer::capturePlayedBase() {
    played_base_ = 0;
    if (!source_voice_) return;
    XAUDIO2_VOICE_STATE state = {};
    source_voice_->GetState(&state, 0);
    played_base_ = static_cast<unsigned long long>(state.SamplesPlayed);
}

bool AudioPlayer::open(const core::AudioAssetData& data, std::string* error) {
    if (error) error->clear();
    close();
    if (data.channels <= 0 || data.channels > 32 || data.sample_rate <= 0 || data.samples.empty() ||
        data.samples.size() % static_cast<size_t>(data.channels) != 0) {
        if (error) *error = "Audio data is empty or invalid";
        return false;
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    com_initialized_ = SUCCEEDED(com);
    const HRESULT create = XAudio2Create(&xaudio2_, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(create) || !xaudio2_) {
        if (error) *error = "XAudio2 init failed (" + hresultText(create) + ")";
        close();
        return false;
    }
    const HRESULT master = xaudio2_->CreateMasteringVoice(&mastering_voice_, 0, 0, 0, nullptr, nullptr,
                                                          AudioCategory_GameEffects);
    if (FAILED(master) || !mastering_voice_) {
        if (error) *error = "XAudio2 output device failed (" + hresultText(master) + ")";
        close();
        return false;
    }
    WAVEFORMATEX format = {};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = static_cast<WORD>(data.channels);
    format.nSamplesPerSec = static_cast<DWORD>(data.sample_rate);
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(data.channels * sizeof(std::int16_t));
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    format.cbSize = 0;
    const HRESULT source = xaudio2_->CreateSourceVoice(&source_voice_, &format, 0, XAUDIO2_DEFAULT_FREQ_RATIO,
                                                       nullptr, nullptr, nullptr);
    if (FAILED(source) || !source_voice_) {
        if (error) *error = "XAudio2 source voice failed (" + hresultText(source) + ")";
        close();
        return false;
    }
    samples_ = data.samples;
    channels_ = data.channels;
    sample_rate_ = data.sample_rate;
    total_frames_ = static_cast<unsigned long long>(samples_.size()) / static_cast<unsigned long long>(channels_);
    base_frame_ = 0;
    played_base_ = 0;
    duration_ = data.durationSeconds();
    state_ = PlaybackState::Stopped;
    applyVolume(nullptr);
    return true;
}

void AudioPlayer::releaseDevice() {
    if (source_voice_) {
        source_voice_->Stop(0);
        source_voice_->FlushSourceBuffers();
        source_voice_->DestroyVoice();
        source_voice_ = nullptr;
    }
    if (mastering_voice_) {
        mastering_voice_->DestroyVoice();
        mastering_voice_ = nullptr;
    }
    if (xaudio2_) {
        xaudio2_->Release();
        xaudio2_ = nullptr;
    }
    samples_.clear();
    total_frames_ = 0;
    base_frame_ = 0;
    played_base_ = 0;
    channels_ = 0;
    sample_rate_ = 0;
    duration_ = 0.0;
    state_ = PlaybackState::Stopped;
    if (com_initialized_) {
        CoUninitialize();
        com_initialized_ = false;
    }
}

void AudioPlayer::close() { releaseDevice(); }

bool AudioPlayer::play(std::string* error) {
    if (error) error->clear();
    if (!source_voice_) {
        if (error) *error = "No audio is loaded";
        return false;
    }
    if (state_ == PlaybackState::Playing) return true;
    if (state_ == PlaybackState::Finished) base_frame_ = 0;
    source_voice_->Stop(0);
    source_voice_->FlushSourceBuffers();
    if (!submitFromBase(error)) return false;
    const HRESULT hr = source_voice_->Start(0);
    if (FAILED(hr)) {
        if (error) *error = "XAudio2 start failed (" + hresultText(hr) + ")";
        return false;
    }
    capturePlayedBase();
    state_ = PlaybackState::Playing;
    return true;
}

bool AudioPlayer::pause(std::string* error) {
    if (error) error->clear();
    if (!source_voice_ || state_ != PlaybackState::Playing) return true;
    const double position = positionSeconds();
    unsigned long long frame =
        static_cast<unsigned long long>(std::llround(position * static_cast<double>(sample_rate_)));
    frame = std::min(frame, total_frames_);
    const HRESULT hr = source_voice_->Stop(0);
    if (FAILED(hr)) {
        if (error) *error = "XAudio2 pause failed (" + hresultText(hr) + ")";
        return false;
    }
    source_voice_->FlushSourceBuffers();
    base_frame_ = frame;
    played_base_ = 0;
    state_ = PlaybackState::Paused;
    return true;
}

bool AudioPlayer::seek(double seconds, std::string* error) {
    if (error) error->clear();
    if (!source_voice_) {
        if (error) *error = "No audio is loaded";
        return false;
    }
    const double clamped = std::clamp(seconds, 0.0, std::max(0.0, duration_));
    unsigned long long frame = static_cast<unsigned long long>(std::llround(clamped * static_cast<double>(sample_rate_)));
    frame = std::min(frame, total_frames_);
    const bool was_playing = state_ == PlaybackState::Playing;
    const bool was_paused = state_ == PlaybackState::Paused;
    source_voice_->Stop(0);
    source_voice_->FlushSourceBuffers();
    base_frame_ = frame;
    played_base_ = 0;
    if (frame >= total_frames_) {
        state_ = PlaybackState::Finished;
        return true;
    }
    if (!was_playing && !was_paused) {
        state_ = PlaybackState::Stopped;
        return true;
    }
    if (!was_playing) {
        state_ = PlaybackState::Paused;
        return true;
    }
    if (!submitFromBase(error)) return false;
    const HRESULT hr = source_voice_->Start(0);
    if (FAILED(hr)) {
        if (error) *error = "XAudio2 seek start failed (" + hresultText(hr) + ")";
        return false;
    }
    capturePlayedBase();
    state_ = PlaybackState::Playing;
    return true;
}

bool AudioPlayer::isPlaying() {
    if (state_ != PlaybackState::Playing || !source_voice_) return false;
    XAUDIO2_VOICE_STATE state = {};
    source_voice_->GetState(&state, 0);
    if (state.BuffersQueued == 0) {
        state_ = PlaybackState::Finished;
        base_frame_ = total_frames_;
        return false;
    }
    return true;
}

double AudioPlayer::positionSeconds() {
    if (!source_voice_ || total_frames_ == 0 || sample_rate_ <= 0) return 0.0;
    if (state_ == PlaybackState::Finished) {
        return static_cast<double>(total_frames_) / static_cast<double>(sample_rate_);
    }
    if (state_ == PlaybackState::Stopped || state_ == PlaybackState::Paused) {
        return static_cast<double>(base_frame_) / static_cast<double>(sample_rate_);
    }
    XAUDIO2_VOICE_STATE state = {};
    source_voice_->GetState(&state, 0);
    if (state_ == PlaybackState::Playing && state.BuffersQueued == 0) {
        state_ = PlaybackState::Finished;
        base_frame_ = total_frames_;
        return static_cast<double>(total_frames_) / static_cast<double>(sample_rate_);
    }
    const unsigned long long samples_played = static_cast<unsigned long long>(state.SamplesPlayed);
    const unsigned long long relative = samples_played >= played_base_ ? samples_played - played_base_ : 0;
    const unsigned long long played = base_frame_ + relative;
    const unsigned long long clamped = std::min(played, total_frames_);
    return static_cast<double>(clamped) / static_cast<double>(sample_rate_);
}

bool AudioPlayer::setVolume(float volume, std::string* error) {
    if (error) error->clear();
    const float clamped = std::clamp(volume, 0.0f, 1.0f);
    if (std::fabs(clamped - volume_) < 0.0005f) return true;
    volume_ = clamped;
    return applyVolume(error);
}

bool AudioPlayer::setMuted(bool muted, std::string* error) {
    if (error) error->clear();
    if (muted_ == muted) return true;
    muted_ = muted;
    return applyVolume(error);
}

}  // namespace editor
}  // namespace cec
