#pragma once

#include <memory>
#include <vector>

#include "cec/core/Export.h"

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

private:
    void removeChildLink(Component* child);

    Actor* owner_ = nullptr;
    Component* parent_ = nullptr;
    std::vector<Component*> children_;
};

}  // namespace core
}  // namespace cec
