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

// 静态网格体的默认碰撞体：None 不生成内置碰撞体，Box 使用包围盒，ComplexPolyhedron 按网格形状生成可凹可凸的复杂多面体；
// 组件上的手动覆写（Override）仍然优先。
enum class MeshDefaultCollision { None = 0, Box, ComplexPolyhedron, Count };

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
    MeshDefaultCollision default_collision = MeshDefaultCollision::None;
};

// 校验并发布只读静态网格，失败时返回空指针。
CEC_CORE_API std::shared_ptr<const MeshAsset> makeMeshAsset(MeshAsset input, std::string* error = nullptr);

}  // namespace core
}  // namespace cec
