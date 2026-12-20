#pragma once

#include <memory>
#include <string>

#include "Export.h"
#include "scene/Component.h"
#include "scene/MaterialSlot.h"
#include "render/GraphicsSettings.h"

namespace cec {
namespace core {

// 基础物体的网格体类型。
enum class PrimitiveKind { Cube = 0, Sphere, Cylinder, Cone, Pyramid, Torus, Count };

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

    int materialSlotCount() const override { return 1; }
    MaterialSlot* materialSlot(int index) override { return index == 0 ? &material : nullptr; }
    const MaterialSlot* materialSlot(int index) const override { return index == 0 ? &material : nullptr; }

    // 材质槽（新材质系统入口）；surface 为旧档兼容镜像，槽为空时按 surface 解析内置材质。
    MaterialSlot material;
    Surface surface;
    PrimitiveKind mesh() const { return mesh_; }
    // 修改网格体参数，并把新设置同步给子组件。
    void setMesh(PrimitiveKind mesh);

private:
    PrimitiveKind mesh_ = PrimitiveKind::Cube;
};

}  // namespace core
}  // namespace cec
