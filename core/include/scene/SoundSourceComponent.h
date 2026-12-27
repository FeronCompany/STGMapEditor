#pragma once

#include <memory>
#include <string>

#include "Export.h"
#include "math/Math.h"
#include "scene/Component.h"

namespace cec {
namespace core {

// 音源播放模式：全局播放不随距离衰减；范围播放按监听距离衰减。
enum class SoundPlaybackMode { Global = 0, Range = 1 };

CEC_CORE_API const char* soundPlaybackModeKey(SoundPlaybackMode mode);
CEC_CORE_API SoundPlaybackMode soundPlaybackModeFromKey(const std::string& key);

// 音源组件：描述音频资产、播放模式、音量、起始时间/延迟、播放频率（音高）、
// 范围播放的内外距离与衰减指数；提供脚本可调用的单次播放、循环播放与停止函数。
class CEC_CORE_API SoundSourceComponent : public Component {
public:
    SoundSourceComponent();
    ~SoundSourceComponent() override;

    const char* typeKey() const override;
    std::shared_ptr<Component> clone() const override;

    // 音频资产相对工程根目录的路径（固定 .pdaudio）。
    const std::string& audioAsset() const { return audio_asset_; }
    void setAudioAsset(const std::string& path) { audio_asset_ = path; }
    SoundPlaybackMode playbackMode() const { return playback_mode_; }
    void setPlaybackMode(SoundPlaybackMode mode) { playback_mode_ = mode; }
    // 组件基础音量（0~1）；范围模式还会乘以距离衰减系数。
    float volume() const { return volume_; }
    void setVolume(float volume);
    // 播放起点偏移与启动延迟（秒）。
    float startOffset() const { return start_offset_; }
    void setStartOffset(float seconds);
    float startDelay() const { return start_delay_; }
    void setStartDelay(float seconds);
    // 播放频率倍率（音高），1 为原始频率。
    float pitch() const { return pitch_; }
    void setPitch(float pitch);
    // 范围播放：内距离内满音量，超过外距离静音，中间按衰减指数平滑衰减。
    float minDistance() const { return min_distance_; }
    void setMinDistance(float distance);
    float maxDistance() const { return max_distance_; }
    void setMaxDistance(float distance);
    float attenuationExponent() const { return attenuation_exponent_; }
    void setAttenuationExponent(float exponent);
    // 进入游玩/调试模式时自动开始播放，以及自动播放时是否循环。
    bool autoPlay() const { return auto_play_; }
    void setAutoPlay(bool auto_play) { auto_play_ = auto_play; }
    bool loop() const { return loop_; }
    void setLoop(bool loop) { loop_ = loop; }

    // 按监听者位置计算当前实际增益；全局模式返回基础音量，范围模式叠加距离衰减。
    float effectiveGain(const Vec3& listener_position) const;
    // 计算范围音源的左右耳增益（等功率声像，正前方时保持原音量）；全局模式返回左右各 1。
    void stereoGains(const Vec3& listener_position, const Vec3& listener_right, float* left_gain,
                     float* right_gain) const;

    // 播放控制：仅在游玩/调试模式生效，返回是否成功开始。
    bool playOnce();
    bool playLoop();
    void stop();
    bool isPlaying() const;

private:
    std::string audio_asset_;
    SoundPlaybackMode playback_mode_ = SoundPlaybackMode::Range;
    float volume_ = 0.8f;
    float start_offset_ = 0.0f;
    float start_delay_ = 0.0f;
    float pitch_ = 1.0f;
    float min_distance_ = 2.0f;
    float max_distance_ = 30.0f;
    float attenuation_exponent_ = 2.0f;
    bool auto_play_ = false;
    bool loop_ = true;
};

}  // namespace core
}  // namespace cec
