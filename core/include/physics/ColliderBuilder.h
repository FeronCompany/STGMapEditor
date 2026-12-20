#pragma once

#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "physics/ColliderShape.h"
#include "render/Mesh.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace core {

// 碰撞体自动生成参数：lod 为 -1 表示自动（按预算决定抽象级别）。
struct CEC_CORE_API ColliderBuildSettings {
    int lod = -1;                  // -1 自动，0 精确，1 简化，2 粗化
    int hull_vertex_budget = 64;   // 单个凸包顶点预算
    int max_parts = 16;            // 复合体最大部件数
};

// 由基础物体类型生成碰撞体：返回的部件已烘焙 Actor 缩放与碰撞体局部变换，位于 Actor 局部空间。
CEC_CORE_API ColliderShape buildPrimitiveColliderShape(PrimitiveKind kind, const ColliderBuildSettings& settings,
                                                       const Vec3& actor_scale, const Vec3& local_offset,
                                                       const Vec3& local_rotation_euler, const Vec3& local_scale);

// 由任意网格生成碰撞体（外部资源/手动覆写）：凸包抽象化，高面数时按预算裁剪顶点。
CEC_CORE_API ColliderShape buildMeshColliderShape(const Mesh& mesh, const ColliderBuildSettings& settings,
                                                  const Vec3& actor_scale, const Vec3& local_offset,
                                                  const Vec3& local_rotation_euler, const Vec3& local_scale);

// 由一组点提取凸包顶点（去重 + 超预算时按方向极值点裁剪，保证支持函数近似）。
CEC_CORE_API void extractHullVertices(const std::vector<Vec3>& points, int budget, std::vector<Vec3>* out);

}  // namespace core
}  // namespace cec
