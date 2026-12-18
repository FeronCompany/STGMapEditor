#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "scene/Component.h"

namespace cec {
namespace core {

// Actor：地图上所有放置物体的基类，提供基础属性与组件容器，可派生扩展。
// 组件由 Actor 以 shared_ptr 统一持有，父子组件之间只保存非拥有指针，避免循环引用与重复析构。
class CEC_CORE_API Actor {
public:
    Actor();
    explicit Actor(int id);
    virtual ~Actor();

    // 类型标识；派生类重写以在场景文件中区分类型。
    virtual const char* typeKey() const;
    // 深拷贝当前对象；派生类重写并调用 copyBaseInto 复制基类数据与组件层级。
    virtual std::shared_ptr<Actor> clone() const;

    int id() const { return id_; }
    void setId(int id) { id_ = id; }

    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    // 暂停标记：由 World 统一设置，暂停期间场景物体不推进动态状态。
    bool paused() const { return paused_; }
    void setPaused(bool paused) { paused_ = paused; }

    Vec3& position() { return position_; }
    const Vec3& position() const { return position_; }
    void setPosition(const Vec3& position) { position_ = position; }

    Vec3& rotation() { return rotation_; }
    const Vec3& rotation() const { return rotation_; }
    void setRotation(const Vec3& rotation) { rotation_ = rotation; }

    Vec3& scale() { return scale_; }
    const Vec3& scale() const { return scale_; }
    void setScale(const Vec3& scale) { scale_ = scale; }

    Vec3& color() { return color_; }
    const Vec3& color() const { return color_; }
    void setColor(const Vec3& color) { color_ = color; }

    // 挂载独立组件（无父组件）；组件为空或已属于其它 Actor 时返回 nullptr。
    Component* addComponent(std::shared_ptr<Component> component);
    // 新增子组件并挂到父组件下，子组件继承父组件设置参数。
    Component* addChildComponent(Component* parent, std::shared_ptr<Component> child);
    // 把已有组件挂到父组件下；inherit_settings 为 true 时子组件立即继承父组件设置。
    bool attachComponent(Component* child, Component* parent, bool inherit_settings = true);
    // 解除组件的父组件关系，组件仍保留在 Actor 中。
    bool detachComponent(Component* child);
    // 移除组件及其整棵子树，并清理父子链接与归属关系。
    bool removeComponent(Component* component);
    void clearComponents();
    const std::vector<std::shared_ptr<Component>>& components() const { return components_; }
    std::vector<std::shared_ptr<Component>>& components() { return components_; }

    // 按组件类型查找首个匹配的组件，没有则返回 nullptr。
    template <typename T>
    T* getComponent() {
        for (const std::shared_ptr<Component>& component : components_) {
            if (!component) continue;
            T* typed = dynamic_cast<T*>(component.get());
            if (typed) return typed;
        }
        return nullptr;
    }

    template <typename T>
    const T* getComponent() const {
        for (const std::shared_ptr<Component>& component : components_) {
            if (!component) continue;
            const T* typed = dynamic_cast<const T*>(component.get());
            if (typed) return typed;
        }
        return nullptr;
    }

protected:
    // 复制基类属性、深拷贝组件并重建组件父子层级，供派生类 clone() 复用。
    void copyBaseInto(Actor& target) const;

private:
    int id_ = 0;
    std::string name_;
    bool paused_ = false;
    Vec3 position_ = Vec3(0.0f);
    Vec3 rotation_ = Vec3(0.0f);
    Vec3 scale_ = Vec3(1.0f);
    Vec3 color_ = Vec3(0.85f, 0.85f, 0.88f);
    std::vector<std::shared_ptr<Component>> components_;
};

}  // namespace core
}  // namespace cec
