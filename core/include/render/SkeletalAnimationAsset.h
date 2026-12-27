#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"

namespace cec {
namespace core {

// 骨骼局部变换关键帧值：动画文件按统一时间序列保存每个关节的局部 TRS。
struct BoneTransform {
    Vec3 translation = Vec3(0.0f);
    Quat rotation;
    Vec3 scale = Vec3(1.0f);
};

// 一个骨骼动作片段：times 为秒，poses 按 [time_index * joint_count + joint_index] 排列。
struct SkeletalAnimationClip {
    std::string name;
    float duration = 0.0f;
    std::vector<float> times;
    std::vector<BoneTransform> poses;
};

// 骨骼动画资产：关节名表与一个或多个动作片段，可被任意匹配关节名的骨骼网格体组件使用。
struct SkeletalAnimationAsset {
    std::vector<std::string> joint_names;
    std::vector<SkeletalAnimationClip> clips;
    unsigned long long version = 0;
    unsigned long long content_id = 0;
};

struct SkeletalAnimationAssetHeader {
    unsigned int joint_count = 0;
    unsigned int clip_count = 0;
    float total_duration = 0.0f;
};

// 骨骼动画资产统一后缀。
CEC_CORE_API const char* skeletalAnimationAssetExtension();

// 校验并发布只读骨骼动画资产，失败时返回空指针。
CEC_CORE_API bool makeSkeletalAnimationAsset(SkeletalAnimationAsset input,
                                             std::shared_ptr<const SkeletalAnimationAsset>* out,
                                             std::string* error = nullptr);

// 写入/读取固定 .pdanim 动画资产。
CEC_CORE_API bool saveSkeletalAnimationAsset(const std::string& path, const SkeletalAnimationAsset& data,
                                             std::string* error);
CEC_CORE_API bool loadSkeletalAnimationAsset(const std::string& path, SkeletalAnimationAsset* out,
                                             std::string* error);
CEC_CORE_API bool readSkeletalAnimationAssetHeader(const std::string& path, SkeletalAnimationAssetHeader* out,
                                                   std::string* error);

// 在指定时间采样动作片段的全部关节局部变换；time 越界时夹到片段范围。
CEC_CORE_API void sampleSkeletalAnimation(const SkeletalAnimationAsset& asset, int clip_index, float time,
                                          std::vector<BoneTransform>* out);

}  // namespace core
}  // namespace cec
