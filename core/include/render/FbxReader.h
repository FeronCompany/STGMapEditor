#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "render/MeshAsset.h"
#include "render/SkeletalAnimationAsset.h"
#include "render/SkeletalMeshAsset.h"

namespace cec {
namespace core {

// FBX 提取出的静态网格体（模型变换已烘焙）。
struct FbxStaticMeshData {
    std::string name;
    MeshAsset mesh;
};

// FBX 提取出的骨骼网格体与骨架。
struct FbxSkeletalMeshData {
    std::string name;
    SkeletalMeshData mesh;
};

// FBX 提取出的骨骼动作集合（一个资产可包含多个 AnimationStack）。
struct FbxAnimationData {
    std::string name;
    SkeletalAnimationAsset animation;
};

// FBX 导入提取结果：静态网格体、骨骼网格体、骨骼动作与可忽略警告。
struct FbxImportResult {
    std::vector<FbxStaticMeshData> static_meshes;
    std::vector<FbxSkeletalMeshData> skeletal_meshes;
    std::vector<FbxAnimationData> animations;
    std::vector<std::string> warnings;
};

// 读取二进制或 ASCII FBX（7.x），不写出项目资产，不发布未校验资源版本。
CEC_CORE_API bool readFbx(const std::string& path, FbxImportResult* out, std::string* error);

}  // namespace core
}  // namespace cec
