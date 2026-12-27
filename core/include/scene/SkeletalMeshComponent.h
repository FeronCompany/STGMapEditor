#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "render/SkeletalAnimationAsset.h"
#include "render/SkeletalMeshAsset.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace core {

// 骨骼网格体组件：在静态网格体材质槽能力之上持有骨骼网格资源与骨骼动作播放状态。
class CEC_CORE_API SkeletalMeshComponent : public StaticMeshComponent {
public:
    SkeletalMeshComponent();

    const char* typeKey() const override;
    std::shared_ptr<Component> clone() const override;
    // 继承父组件的网格体/骨骼设置；父组件不是骨骼网格体时清空骨骼资源。
    void inheritFromParent(const Component& parent) override;

    const std::shared_ptr<const SkeletalMeshAsset>& skeletalAsset() const { return skeletal_asset_; }
    // 设置骨骼网格资源；材质槽按同一资源标识尽量保留。
    void setSkeletalResource(std::shared_ptr<const SkeletalMeshAsset> resource,
                             const std::string& id = {});

    const std::string& animationAssetId() const { return animation_asset_id_; }
    const std::shared_ptr<const SkeletalAnimationAsset>& animationAsset() const { return animation_; }
    // 设置骨骼动作资源；同一标识保留当前片段与时间，不同标识重置到开头。
    void setAnimationResource(std::shared_ptr<const SkeletalAnimationAsset> animation,
                              const std::string& id = {});
    void clearAnimationResource();

    int animationClipIndex() const { return animation_clip_; }
    std::string animationClipName() const;
    // 选择动作片段，越界时夹到有效范围并重置播放时间。
    void setAnimationClip(int index);
    float animationTime() const { return animation_time_; }
    // 设置当前播放时间，按片段时长夹取。
    void setAnimationTime(float time);
    float animationSpeed() const { return animation_speed_; }
    void setAnimationSpeed(float speed) { animation_speed_ = speed; }
    bool animationLoop() const { return animation_loop_; }
    void setAnimationLoop(bool loop) { animation_loop_ = loop; }
    bool animationPlaying() const { return animation_playing_; }
    void setAnimationPlaying(bool playing) { animation_playing_ = playing; }
    float animationDuration() const;
    // 推进当前动作时间；循环动作按片段时长回绕。
    void advanceAnimation(float dt);

    // 计算当前姿势的蒙皮矩阵（关节世界矩阵 × 反绑定矩阵，网格局部空间）。
    bool sampleSkinMatrices(std::vector<Mat4>* out) const;
    // 在静止姿态上应用当前蒙皮矩阵生成用于本帧渲染的 CPU 变形网格。
    bool buildDeformedMesh(Mesh* out) const;

private:
    void rebuildAnimationJointMap();

    std::shared_ptr<const SkeletalMeshAsset> skeletal_asset_;
    std::shared_ptr<const SkeletalAnimationAsset> animation_;
    std::string animation_asset_id_;
    std::vector<int> animation_joint_map_;
    int animation_clip_ = 0;
    float animation_time_ = 0.0f;
    float animation_speed_ = 1.0f;
    bool animation_loop_ = true;
    bool animation_playing_ = true;
};

}  // namespace core
}  // namespace cec
