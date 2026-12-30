#pragma once

#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "physics/ColliderShape.h"
#include "render/Mesh.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace core {

struct MeshAsset;

// 碰撞体自动生成参数：lod 为 -1 表示自动（按预算决定抽象级别）。
struct CEC_CORE_API ColliderBuildSettings {
    int lod = -1;                  // -1 自动，0 精确，1 简化，2 粗化
    int hull_vertex_budget = 64;   // 单个凸包顶点预算
    int max_parts = 16;            // 复合体默认最大部件数（复杂多面体按网格最多 48 个局部簇）
};

// 由基础物体类型生成碰撞体：返回的部件已烘焙 Actor 缩放与碰撞体局部变换，位于 Actor 局部空间。
CEC_CORE_API ColliderShape buildPrimitiveColliderShape(PrimitiveKind kind, const ColliderBuildSettings& settings,
                                                       const Vec3& actor_scale, const Vec3& local_offset,
                                                       const Vec3& local_rotation_euler, const Vec3& local_scale);

// 由任意网格生成碰撞体（外部资源/手动覆写）：凸包抽象化，高面数时按预算裁剪顶点。
CEC_CORE_API ColliderShape buildMeshColliderShape(const Mesh& mesh, const ColliderBuildSettings& settings,
                                                  const Vec3& actor_scale, const Vec3& local_offset,
                                                  const Vec3& local_rotation_euler, const Vec3& local_scale);

// 由网格生成复杂多面体碰撞体：体素化后按连通壳和自适应凹度分割为多个凸部件，再简化外轮廓。
CEC_CORE_API ColliderShape buildComplexPolyhedronColliderShape(const Mesh& mesh, const ColliderBuildSettings& settings,
                                                               const Vec3& actor_scale, const Vec3& local_offset,
                                                               const Vec3& local_rotation_euler,
                                                               const Vec3& local_scale);

// 由网格体资产的默认碰撞体设置生成内置碰撞形状；不影响独立碰撞体组件。
CEC_CORE_API ColliderShape buildDefaultMeshColliderShape(const MeshAsset& asset, const ColliderBuildSettings& settings,
                                                         const Vec3& actor_scale, const Vec3& local_offset,
                                                         const Vec3& local_rotation_euler, const Vec3& local_scale);

// 由一组点提取凸包顶点（去重 + 超预算时按方向极值点裁剪，保证支持函数近似）。
CEC_CORE_API void extractHullVertices(const std::vector<Vec3>& points, int budget, std::vector<Vec3>* out);

// 由一组点构建凸包三角网格（去重后的顶点与三角形索引）；退化或非三维点集返回 false。
CEC_CORE_API bool buildConvexHullMesh(const std::vector<Vec3>& points, std::vector<Vec3>* out_vertices,
                                      std::vector<unsigned>* out_triangles);

}  // namespace core
}  // namespace cec
