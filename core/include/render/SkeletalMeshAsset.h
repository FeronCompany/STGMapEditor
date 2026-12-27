#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "render/MeshAsset.h"

namespace cec {
namespace core {

// 单个渲染顶点的蒙皮影响：最多四根骨骼，权重在发布时归一化。
struct SkinWeight {
    unsigned int joints[4] = {0, 0, 0, 0};
    float weights[4] = {0.0f, 0.0f, 0.0f, 0.0f};
};

// 骨架关节：局部静止姿态、父关节下标与蒙皮反绑定矩阵（网格局部空间）。
struct SkeletonJoint {
    std::string name;
    int parent = -1;
    Vec3 rest_translation = Vec3(0.0f);
    Quat rest_rotation;
    Vec3 rest_scale = Vec3(1.0f);
    Mat4 inverse_bind;
};

// 未发布/从文件读取的骨骼网格数据，交给 makeSkeletalMeshAsset 校验并发布。
struct SkeletalMeshData {
    MeshAsset geometry;
    std::vector<SkeletonJoint> joints;
    std::vector<SkinWeight> skin_weights;
};

// 发布后的只读骨骼网格资源：几何体复用静态网格资产，附加骨架与逐顶点权重。
struct SkeletalMeshAsset {
    std::shared_ptr<const MeshAsset> geometry;
    std::vector<SkeletonJoint> joints;
    std::vector<SkinWeight> skin_weights;
    Aabb bounds;
    unsigned long long version = 0;
    unsigned long long content_id = 0;
};

// .pdskel 文件头信息：用于浏览器列表与快速校验，不读取顶点和骨架数据。
struct SkeletalMeshAssetHeader {
    unsigned int vertex_count = 0;
    unsigned int index_count = 0;
    unsigned int joint_count = 0;
    unsigned int weight_count = 0;
    bool has_uv = false;
};

// 骨骼网格体资产统一后缀。
CEC_CORE_API const char* skeletalMeshAssetExtension();

// 校验并发布只读骨骼网格，失败时返回空指针。
CEC_CORE_API std::shared_ptr<const SkeletalMeshAsset> makeSkeletalMeshAsset(SkeletalMeshData input,
                                                                             std::string* error = nullptr);

// 写入/读取固定 .pdskel 骨骼网格资产：几何体、骨架、反绑定矩阵与逐顶点权重。
CEC_CORE_API bool saveSkeletalMeshAsset(const std::string& path, const SkeletalMeshAsset& data,
                                        std::string* error);
CEC_CORE_API bool loadSkeletalMeshAsset(const std::string& path, SkeletalMeshData* out, std::string* error);
CEC_CORE_API bool readSkeletalMeshAssetHeader(const std::string& path, SkeletalMeshAssetHeader* out,
                                              std::string* error);

}  // namespace core
}  // namespace cec
