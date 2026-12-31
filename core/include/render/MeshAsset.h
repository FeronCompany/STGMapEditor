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

// 自动生成或手动保存的高级别 LOD（LOD0 始终是 MeshAsset::mesh）。
struct MeshLod {
    Mesh mesh;
    std::vector<SubMesh> parts;
    Aabb bounds = {};
    MeshTopology topology;
    // 屏幕投影半径占比低于该值时切换到本 LOD；LOD0 隐式为 1.0。
    float screen_size = 0.5f;
    // 生成该级时使用的目标三角形精简比例（相对源网格）；0 表示旧数据，按实际三角面占比推导。
    float triangle_ratio = 0.0f;
};

// 静态网格体的默认碰撞体：None 不生成内置碰撞体，Box 使用包围盒，ComplexPolyhedron 按自适应凸分解生成可凹可凸的复合碰撞体；
// 组件上的手动覆写（Override）仍然优先。
enum class MeshDefaultCollision { None = 0, Box, ComplexPolyhedron, Count };

struct MeshAsset {
    Mesh mesh;
    std::vector<SubMesh> parts;
    // 高级别 LOD，按 screen_size 从大到小排列；空表示仅渲染 LOD0。
    std::vector<MeshLod> lods;
    std::vector<MaterialSlot> materials;
    std::vector<std::string> slot_ids;  // 文件内唯一的材质槽标识，优先采用源材质名。
    std::vector<std::vector<unsigned char>> images;  // GLB 内嵌 PNG/JPEG，供材质引用。
    bool has_uv = false;
    MeshTopology topology;
    Aabb bounds;
    unsigned long long version = 0;
    unsigned long long content_id = 0;
    MeshDefaultCollision default_collision = MeshDefaultCollision::None;
    bool auto_lod_enabled = false;
};

// 校验并发布只读静态网格，失败时返回空指针。
CEC_CORE_API std::shared_ptr<const MeshAsset> makeMeshAsset(MeshAsset input, std::string* error = nullptr);

// 按屏幕投影半径占比选择 LOD：返回 0 或 lods 下标，out_mesh 指向对应几何。
CEC_CORE_API int selectMeshLod(const MeshAsset& asset, float screen_radius);

}  // namespace core
}  // namespace cec
