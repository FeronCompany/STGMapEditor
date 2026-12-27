#pragma once

#include <memory>
#include <string>

#include "Export.h"
#include "math/Math.h"

namespace cec {
namespace core {

class SoundSourceComponent;

// 运行时音源发声系统：只在游玩/调试模式启用，统一管理音频缓存、发声实例、监听位置与距离衰减。
class CEC_CORE_API SoundSystem {
public:
    static SoundSystem& instance();

    // 启用/禁用发声系统；禁用时停止全部声音并释放音频设备。
    void setEnabled(bool enabled);
    bool enabled() const;
    // 暂停/恢复所有已开始的声音。
    void setPaused(bool paused);
    // 设置工程根目录（用于解析 .pdaudio 相对路径），切换后会停止当前声音并清空缓存。
    void setAssetRoot(const std::string& root);
    // 设置当前监听者世界坐标；单参数接口保留原有右方向不变。
    void setListener(const Vec3& position);
    // 设置当前监听者世界坐标与右方向（用于范围音源的左右声像定位）。
    void setListener(const Vec3& position, const Vec3& right);
    // 每帧推进：启动延迟中的音源、按当前监听位置更新音量/音高并回收已结束的声音。
    void update(float dt);
    // 为指定音源组件开始单次/循环播放；组件描述读取自身参数。
    bool play(const SoundSourceComponent& source, bool loop);
    void stop(const SoundSourceComponent* source);
    bool isPlaying(const SoundSourceComponent* source) const;
    void stopAll();

private:
    SoundSystem();
    ~SoundSystem();
    SoundSystem(const SoundSystem&) = delete;
    SoundSystem& operator=(const SoundSystem&) = delete;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace core
}  // namespace cec
