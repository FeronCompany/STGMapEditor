#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "audio/AudioAsset.h"

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

namespace cec {
namespace editor {

// 编辑器音频预览播放器：直接使用 XAudio2 播放统一 .pdaudio 的 PCM16 数据，支持播放、暂停、跳转、音量与静音。
class AudioPlayer {
public:
    AudioPlayer() = default;
    ~AudioPlayer();

    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    // 打开音频数据并准备播放，返回是否成功；失败时写 error。
    bool open(const core::AudioAssetData& data, std::string* error);
    // 停止播放并释放音频设备。
    void close();
    bool isOpen() const { return source_voice_ != nullptr; }
    // 从当前位置开始播放；播放结束后再次调用会从头开始。
    bool play(std::string* error = nullptr);
    // 暂停当前播放。
    bool pause(std::string* error = nullptr);
    // 跳转到指定秒数，暂停状态保持暂停。
    bool seek(double seconds, std::string* error = nullptr);
    // 当前是否正在播放。
    bool isPlaying();
    // 当前播放位置（秒）与总时长（秒）。
    double positionSeconds();
    double durationSeconds() const { return duration_; }
    // 设置音量（0~1）与静音状态；默认音量 40%。
    bool setVolume(float volume, std::string* error = nullptr);
    bool setMuted(bool muted, std::string* error = nullptr);
    float volume() const { return volume_; }
    bool muted() const { return muted_; }
    float effectiveVolume() const { return muted_ ? 0.0f : volume_; }

private:
    enum class PlaybackState { Stopped, Playing, Paused, Finished };
    bool submitFromBase(std::string* error);
    bool applyVolume(std::string* error);
    void capturePlayedBase();
    void releaseDevice();

    IXAudio2* xaudio2_ = nullptr;
    IXAudio2MasteringVoice* mastering_voice_ = nullptr;
    IXAudio2SourceVoice* source_voice_ = nullptr;
    std::vector<std::int16_t> samples_;
    unsigned long long total_frames_ = 0;
    unsigned long long base_frame_ = 0;
    unsigned long long played_base_ = 0;
    int channels_ = 0;
    int sample_rate_ = 0;
    double duration_ = 0.0;
    PlaybackState state_ = PlaybackState::Stopped;
    float volume_ = 0.4f;
    bool muted_ = false;
    bool com_initialized_ = false;
};

}  // namespace editor
}  // namespace cec
