#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"

namespace cec {
namespace core {

class Actor;

// 组件基类：挂载到 Actor 上的可扩展能力单元，支持父子层级（非 C++ 类继承）。
class CEC_CORE_API Component {
public:
    Component();
    virtual ~Component();

    // 组件类型标识，用于查询与序列化。
    virtual const char* typeKey() const = 0;
    // 深拷贝组件自身设置，不复制父子链接（由 Actor 统一重建）。
    virtual std::shared_ptr<Component> clone() const = 0;

    // 组件在类/脚本中的命名（如脚本字段名 static_mesh_1）。
    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    // 组件局部变换（相对父组件或 Actor 局部空间）；用于类编辑器可视化变换与组合预览。
    const Vec3& localOffset() const { return local_offset_; }
    virtual void setLocalOffset(const Vec3& offset);
    const Vec3& localRotation() const { return local_rotation_; }
    virtual void setLocalRotation(const Vec3& euler_rad);
    // 角度制局部欧拉角（双精度）：整数角度精确保存，内部弧度值由其派生。
    const Vec3d& localRotationDegrees() const;
    void setLocalRotationDegrees(const Vec3d& euler_deg);
    const Vec3& localScale() const { return local_scale_; }
    virtual void setLocalScale(const Vec3& scale);
    // 相对父组件/Actor 的局部变换矩阵与包含父链、Actor 变换的世界矩阵。
    Mat4 localTransformMatrix() const;
    Mat4 worldTransformMatrix(const Actor& actor) const;

    // 所属 Actor；未挂载或已移除时为 nullptr。
    Actor* owner() const { return owner_; }
    // 父组件；没有父组件时为 nullptr。
    Component* parent() const { return parent_; }
    // 直接子组件列表。
    const std::vector<Component*>& children() const { return children_; }

    // 继承父组件的设置参数；默认无设置项，子类按自身参数重写。
    virtual void inheritFromParent(const Component& parent);
    // 将自身当前设置参数递归同步给所有子组件。
    void syncChildrenSettings();

protected:
    friend class Actor;
    // 复制基类字段（名称与局部变换），供派生类 clone() 调用。
    void copyBaseInto(Component& target) const;

private:
    void removeChildLink(Component* child);

    std::string name_;
    Vec3 local_offset_ = Vec3(0.0f);
    Vec3 local_rotation_ = Vec3(0.0f);
    Vec3 local_scale_ = Vec3(1.0f);
    mutable Vec3d local_rotation_deg_ = Vec3d(0.0, 0.0, 0.0);
    mutable Vec3 local_rotation_deg_synced_rad_ = Vec3(0.0f);
    Actor* owner_ = nullptr;
    Component* parent_ = nullptr;
    std::vector<Component*> children_;
};

}  // namespace core
}  // namespace cec
