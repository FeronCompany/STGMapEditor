#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "physics/ColliderBuilder.h"
#include "physics/ColliderShape.h"
#include "scene/Component.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace core {

class Actor;

// 碰撞体生成模式：Auto 跟随网格体自动生成；Override 使用手动顶点。
enum class ColliderGenerationMode { Auto = 0, Override };

// 碰撞体基础形状：Auto 由源网格或图元推导；其余为显式形状，不受网格默认碰撞设置影响。
enum class ColliderShapePreset { Auto = 0, Box, Capsule, Sphere, Cylinder };

CEC_CORE_API const char* colliderGenerationModeKey(ColliderGenerationMode mode);
CEC_CORE_API ColliderGenerationMode colliderGenerationModeFromKey(const std::string& key);
CEC_CORE_API const char* colliderShapePresetKey(ColliderShapePreset preset);
CEC_CORE_API ColliderShapePreset colliderShapePresetFromKey(const std::string& key);
// 判断 Actor 上的独立碰撞体是否已覆盖该静态网格体的内置碰撞体。
CEC_CORE_API bool hasColliderCoveringMesh(const Actor& actor, const StaticMeshComponent& mesh_component);

// 碰撞体组件：挂在 Actor 上描述形状与表面参数。拖动生成基础物体时它作为静态网格体的子组件创建，
// 也可以独立挂到 Actor 上（无网格体 Actor 的触发区/障碍、多碰撞体叠加、面板/脚本手动添加）。
class CEC_CORE_API ColliderComponent : public Component {
public:
    ColliderComponent();
    explicit ColliderComponent(PrimitiveKind source);

    const char* typeKey() const override;
    std::shared_ptr<Component> clone() const override;
    // 父组件是静态网格体且处于 Auto 模式时，标记缓存失效并在下次同步时按新网格体重建形状。
    void inheritFromParent(const Component& parent) override;

    // 生成与几何参数
    ColliderGenerationMode generationMode() const { return generation_mode_; }
    void setGenerationMode(ColliderGenerationMode mode);
    ColliderShapeKind shapeKind() const { return shape_kind_; }
    ColliderShapePreset shapePreset() const { return shape_preset_; }
    void setShapePreset(ColliderShapePreset preset);
    // 显式指定基础物体来源（独立挂载且没有可推断的静态网格体时使用）。
    bool hasSourcePrimitive() const { return has_source_primitive_; }
    PrimitiveKind sourcePrimitive() const { return source_primitive_; }
    void setSourcePrimitive(PrimitiveKind kind);
    int lodLevel() const { return lod_level_; }
    void setLodLevel(int lod);
    int hullVertexBudget() const { return hull_vertex_budget_; }
    void setHullVertexBudget(int budget);
    int maxParts() const { return max_parts_; }
    void setMaxParts(int parts);
    void setLocalOffset(const Vec3& offset) override;
    void setLocalRotation(const Vec3& euler_rad) override;
    void setLocalScale(const Vec3& scale) override;
    const std::vector<Vec3>& overrideVertices() const { return override_vertices_; }
    void setOverrideVertices(const std::vector<Vec3>& verts);

    // 表面与过滤参数（逐碰撞体）
    bool trigger() const { return trigger_; }
    void setTrigger(bool trigger);
    float density() const { return density_; }
    void setDensity(float density);
    float frictionStatic() const { return friction_static_; }
    void setFrictionStatic(float value);
    float frictionDynamic() const { return friction_dynamic_; }
    void setFrictionDynamic(float value);
    float restitution() const { return restitution_; }
    void setRestitution(float value);
    unsigned int layer() const { return layer_; }
    void setLayer(unsigned int layer);
    unsigned int mask() const { return mask_; }
    void setMask(unsigned int mask);

    // 生成并缓存形状（Actor 局部空间）。Actor 缩放或参数变化后自动重建；不修改参数 revision。
    const ColliderShape& ensureShape(const Vec3& actor_scale);
    // 凸包碰撞体的线框棱边（线段端点按顺序两两成对，Actor 局部空间）。
    const std::vector<Vec3>& convexHullWireSegments() const { return convex_hull_segments_; }
    // 当前形状的完整线框（盒体/凸包为棱边，球体/胶囊体为曲面轮廓，Actor 局部空间）。
    const std::vector<Vec3>& wireSegments() const { return wire_segments_; }
    // 网格体资产默认设置变化后，使引用该资产的自动碰撞体缓存失效。
    void notifyMeshAssetChanged(const std::string& mesh_asset_id);
    const ColliderShape& shape() const { return shape_; }
    bool shapeDirty() const { return shape_dirty_; }
    // 参数变化计数：物理世界据此判断是否需要重建刚体。
    int revision() const { return revision_; }
    int generatedLod() const { return generated_lod_; }

private:
    void markDirty();
    bool resolveSourcePrimitive(PrimitiveKind* out_kind) const;
    const StaticMeshComponent* resolveSourceMesh() const;

    ColliderGenerationMode generation_mode_ = ColliderGenerationMode::Auto;
    ColliderShapeKind shape_kind_ = ColliderShapeKind::Box;
    ColliderShapePreset shape_preset_ = ColliderShapePreset::Auto;
    bool has_source_primitive_ = false;
    PrimitiveKind source_primitive_ = PrimitiveKind::Cube;
    int lod_level_ = -1;
    int hull_vertex_budget_ = 64;
    int max_parts_ = 16;
    std::vector<Vec3> override_vertices_;
    bool trigger_ = false;
    float density_ = 1000.0f;
    float friction_static_ = 0.6f;
    float friction_dynamic_ = 0.5f;
    float restitution_ = 0.1f;
    unsigned int layer_ = 1u;
    unsigned int mask_ = 0xffffffffu;

    ColliderShape shape_;
    std::vector<Vec3> convex_hull_segments_;
    std::vector<Vec3> wire_segments_;
    bool shape_dirty_ = true;
    Vec3 built_scale_ = Vec3(1.0f);
    int generated_lod_ = 0;
    int revision_ = 0;
};

}  // namespace core
}  // namespace cec
