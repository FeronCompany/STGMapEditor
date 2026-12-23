#pragma once

#include <memory>
#include <string>
#include <vector>

#include "render/MeshTopology.h"
#include "scene/MaterialSlot.h"

namespace cec {
namespace core {

struct SubMesh {
    unsigned first_index = 0;
    unsigned index_count = 0;
    unsigned material_slot = 0;
    Aabb bounds = {};
};

struct MeshAsset {
    Mesh mesh;
    std::vector<SubMesh> parts;
    std::vector<MaterialSlot> materials;
    std::vector<std::string> slot_ids;  // 文件内唯一的材质槽标识，优先采用源材质名。
    std::vector<std::vector<unsigned char>> images;  // GLB 内嵌 PNG/JPEG，供材质引用。
    bool has_uv = false;
    MeshTopology topology;
    Aabb bounds;
    unsigned long long version = 0;
    unsigned long long content_id = 0;
};

// 校验并发布只读静态网格，失败时返回空指针。
CEC_CORE_API std::shared_ptr<const MeshAsset> makeMeshAsset(MeshAsset input, std::string* error = nullptr);

}  // namespace core
}  // namespace cec
