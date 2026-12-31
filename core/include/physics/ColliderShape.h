#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"

namespace cec {
namespace core {

// 碰撞体形状类型：解析形状优先，复杂拓扑用复合凸体表达。
enum class ColliderShapeKind { Box = 0, Sphere, Capsule, Cylinder, ConvexHull, Compound, Trimesh, HeightField, Count };

CEC_CORE_API int colliderShapeKindCount();
CEC_CORE_API const char* colliderShapeName(ColliderShapeKind kind);
CEC_CORE_API const char* colliderShapeKey(ColliderShapeKind kind);
CEC_CORE_API ColliderShapeKind colliderShapeFromKey(const std::string& key);

// 单个凸部件：物理窄相与质量属性计算的最小单元，坐标位于所属 Actor 的局部空间（已烘焙 Actor 缩放与碰撞体局部变换）。
struct CEC_CORE_API ConvexPart {
    ColliderShapeKind kind = ColliderShapeKind::Box;
    Vec3 half = Vec3(0.5f, 0.5f, 0.5f);  // Box 半长
    float radius = 0.5f;                 // Sphere / Capsule / Cylinder 半径
    float half_height = 0.5f;            // Capsule / Cylinder 半高
    std::vector<Vec3> verts;             // ConvexHull：局部顶点（这里已烘焙旋转/缩放/偏移）
    Vec3 offset = Vec3(0.0f);            // 解析形状的局部偏移
    Quat rotation;                       // 解析形状的局部朝向

    // 表面与过滤属性（由 ColliderComponent 写入，物理世界按部件参与碰撞）。
    bool trigger = false;
    float density = 1000.0f;
    float friction_static = 0.6f;
    float friction_dynamic = 0.5f;
    float restitution = 0.1f;
    unsigned int layer = 1u;
    unsigned int mask = 0xffffffffu;

    // 沿世界方向（部件所在局部空间的 dir）求支持点，返回局部空间坐标。
    Vec3 support(const Vec3& dir) const;
    // 部件局部 AABB。
    Aabb localBounds() const;
    // 体积与惯性（按形状近似，惯性返回质心处对角分量 Ixx/Iyy/Izz，不含质量）。
    float volume() const;
    Vec3 unitInertia() const;
    // 生成用于地形接触采样的特征顶点（局部空间）。
    void featureVertices(std::vector<Vec3>* out) const;
};

// 碰撞体形状：由解析形状/凸包（1 个部件）或复合体（多个凸部件）组成。
struct CEC_CORE_API ColliderShape {
    ColliderShapeKind kind = ColliderShapeKind::Box;
    std::vector<ConvexPart> parts;
    Aabb local_bounds;

    bool empty() const { return parts.empty(); }
    void recomputeBounds();
    int totalVertexCount() const;
};

// 计算凸包顶点的线框棱边，按线段端点成对追加（编辑器碰撞体可视化用）。
CEC_CORE_API void buildConvexHullWireSegments(const std::vector<Vec3>& points, std::vector<Vec3>* out_segments);

// 计算碰撞形状的线框线段，按线段端点成对追加（编辑器内置碰撞体可视化用）。
CEC_CORE_API void buildColliderShapeWireSegments(const ColliderShape& shape, std::vector<Vec3>* out_segments);

// 计算从观察点可见的碰撞形状线框：多部件形状隐藏背面、被其他部件包住以及切面重叠的棱边（编辑器预览用）。
CEC_CORE_API void buildColliderShapeVisibleWireSegments(const ColliderShape& shape, const Vec3& eye,
                                                        std::vector<Vec3>* out_segments);

}  // namespace core
}  // namespace cec
