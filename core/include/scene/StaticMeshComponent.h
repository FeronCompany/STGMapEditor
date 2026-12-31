#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "physics/ColliderShape.h"
#include "scene/Component.h"
#include "scene/MaterialSlot.h"
#include "render/GraphicsSettings.h"

namespace cec {
namespace core {

// 基础物体的网格体类型。
enum class PrimitiveKind { Cube = 0, Sphere, Cylinder, Cone, Pyramid, Torus, Plane, Count };

CEC_CORE_API int primitiveKindCount();
CEC_CORE_API const char* primitiveKindName(PrimitiveKind kind);
CEC_CORE_API const char* primitiveKindKey(PrimitiveKind kind);
CEC_CORE_API PrimitiveKind primitiveKindFromKey(const std::string& key);

// 静态网格体组件：指定 Actor 渲染所用的网格体。
class CEC_CORE_API StaticMeshComponent : public Component, public MaterialBindable {
public:
    StaticMeshComponent();
    explicit StaticMeshComponent(PrimitiveKind mesh);

    const char* typeKey() const override;
    std::shared_ptr<Component> clone() const override;
    // 继承父组件的网格体设置；父组件不是静态网格体组件时忽略。
    void inheritFromParent(const Component& parent) override;

    int materialSlotCount() const override { return 1 + static_cast<int>(extra_slots_.size()); }
    MaterialSlot* materialSlot(int index) override;
    const MaterialSlot* materialSlot(int index) const override;
    unsigned long long instanceId() const { return instance_id_; }
    const std::string& meshAssetId() const { return asset_id_; }
    const std::shared_ptr<const struct MeshAsset>& meshAsset() const { return asset_; }
    void setMeshResource(std::shared_ptr<const MeshAsset> resource, const std::string& id = {});
    // 网格体资产默认碰撞体生成的内置碰撞形状，不创建或修改碰撞体组件。
    bool hasBuiltinCollider() const;
    const ColliderShape& builtinColliderShape(const Vec3& actor_scale);
    const std::vector<Vec3>& builtinColliderWireSegments() const { return builtin_collider_segments_; }
    void setLocalOffset(const Vec3& offset) override;
    void setLocalRotation(const Vec3& euler_rad) override;
    void setLocalScale(const Vec3& scale) override;

    // 材质槽（新材质系统入口）；surface 为旧档兼容镜像，槽为空时按 surface 解析内置材质。
    MaterialSlot material;
    Surface surface;
    PrimitiveKind mesh() const { return mesh_; }
    // 修改网格体参数，并把新设置同步给子组件。
    void setMesh(PrimitiveKind mesh);

private:
    friend class World;
    PrimitiveKind mesh_ = PrimitiveKind::Cube;
    unsigned long long instance_id_;
    std::string asset_id_;
    std::shared_ptr<const MeshAsset> asset_;
    std::vector<MaterialSlot> extra_slots_;
    std::vector<std::string> slot_ids_;
    ColliderShape builtin_collider_;
    std::vector<Vec3> builtin_collider_segments_;
    Vec3 builtin_collider_scale_ = Vec3(1.0f);
    bool builtin_collider_valid_ = false;
    void invalidateBuiltinCollider();
    void reconcileSlots(const MeshAsset* previous);
};

}  // namespace core
}  // namespace cec
