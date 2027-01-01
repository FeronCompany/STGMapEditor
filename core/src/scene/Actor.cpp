#include "scene/Actor.h"

#include <algorithm>

#include "scene/StaticMeshComponent.h"

namespace cec {
namespace core {

namespace detail_actor {

void collectSubtree(Component* component, std::vector<Component*>* out) {
    if (!component || !out) return;
    out->push_back(component);
    for (Component* child : component->children()) collectSubtree(child, out);
}

}  // namespace detail_actor
using namespace detail_actor;

Actor::Actor() = default;

Actor::Actor(int id) : id_(id) {}

Actor::~Actor() { clearComponents(); }

const char* Actor::typeKey() const { return "actor"; }

const char* Actor::effectiveTypeKey() const {
    if (!runtime_type_key_.empty()) return runtime_type_key_.c_str();
    return typeKey();
}

void Actor::setRotation(const Vec3& rotation) {
    rotation_ = rotation;
    rotation_deg_ = radiansToDegreesVec3d(rotation_);
    rotation_deg_synced_rad_ = rotation_;
}

const Vec3d& Actor::rotationDegrees() const {
    if (rotation_deg_synced_rad_.x != rotation_.x || rotation_deg_synced_rad_.y != rotation_.y ||
        rotation_deg_synced_rad_.z != rotation_.z) {
        rotation_deg_ = radiansToDegreesVec3d(rotation_);
        rotation_deg_synced_rad_ = rotation_;
    }
    return rotation_deg_;
}

void Actor::setRotationDegrees(const Vec3d& degrees) {
    rotation_deg_ = Vec3d(snapNearWholeDegree(degrees.x), snapNearWholeDegree(degrees.y),
                          snapNearWholeDegree(degrees.z));
    rotation_ = degreesToRadiansVec3(rotation_deg_);
    rotation_deg_synced_rad_ = rotation_;
}

std::shared_ptr<Actor> Actor::clone() const {
    std::shared_ptr<Actor> copy = std::make_shared<Actor>();
    copyBaseInto(*copy);
    return copy;
}

void Actor::copyBaseInto(Actor& target) const {
    target.id_ = id_;
    target.name_ = name_;
    target.runtime_type_key_ = runtime_type_key_;
    target.script_class_name_ = script_class_name_;
    target.group_id_ = group_id_;
    target.paused_ = paused_;
    target.position_ = position_;
    target.rotation_ = rotation_;
    target.rotation_deg_ = rotation_deg_;
    target.rotation_deg_synced_rad_ = rotation_deg_synced_rad_;
    target.scale_ = scale_;
    target.color_ = color_;
    target.physics_ = physics_;
    target.clearComponents();
    std::vector<std::shared_ptr<Component>> cloned;
    cloned.reserve(components_.size());
    for (const std::shared_ptr<Component>& component : components_) {
        if (!component) {
            cloned.push_back(nullptr);
            continue;
        }
        std::shared_ptr<Component> copy = component->clone();
        if (copy) copy->owner_ = &target;
        cloned.push_back(std::move(copy));
    }
    for (size_t i = 0; i < components_.size(); ++i) {
        const std::shared_ptr<Component>& source = components_[i];
        if (!source || !cloned[i] || !source->parent_) continue;
        for (size_t p = 0; p < components_.size(); ++p) {
            if (components_[p].get() == source->parent_ && cloned[p]) {
                cloned[i]->parent_ = cloned[p].get();
                cloned[p]->children_.push_back(cloned[i].get());
                break;
            }
        }
    }
    target.components_ = std::move(cloned);
}

Component* Actor::addComponent(std::shared_ptr<Component> component) {
    if (!component || component->owner_ != nullptr) return nullptr;
    Component* raw = component.get();
    raw->owner_ = this;
    raw->parent_ = nullptr;
    raw->children_.clear();
    components_.push_back(std::move(component));
    return raw;
}

Component* Actor::addChildComponent(Component* parent, std::shared_ptr<Component> child) {
    Component* added = addComponent(std::move(child));
    if (!added) return nullptr;
    if (parent && !attachComponent(added, parent)) {
        removeComponent(added);
        return nullptr;
    }
    return added;
}

bool Actor::attachComponent(Component* child, Component* parent, bool inherit_settings) {
    if (!child || !parent || child == parent) return false;
    if (child->owner_ != this || parent->owner_ != this) return false;
    for (Component* node = parent; node; node = node->parent_) {
        if (node == child) return false;
    }
    if (child->parent_ == parent) {
        if (inherit_settings) {
            child->inheritFromParent(*parent);
            child->syncChildrenSettings();
        }
        return true;
    }
    if (child->parent_) child->parent_->removeChildLink(child);
    child->parent_ = parent;
    parent->children_.push_back(child);
    if (inherit_settings) {
        child->inheritFromParent(*parent);
        child->syncChildrenSettings();
    }
    return true;
}

bool Actor::detachComponent(Component* child) {
    if (!child || child->owner_ != this || !child->parent_) return false;
    child->parent_->removeChildLink(child);
    child->parent_ = nullptr;
    return true;
}

bool Actor::removeComponent(Component* component) {
    if (!component || component->owner_ != this) return false;
    std::vector<Component*> subtree;
    collectSubtree(component, &subtree);
    if (component->parent_) component->parent_->removeChildLink(component);
    for (Component* node : subtree) {
        node->owner_ = nullptr;
        node->parent_ = nullptr;
        node->children_.clear();
    }
    components_.erase(std::remove_if(components_.begin(), components_.end(),
                                     [&subtree](const std::shared_ptr<Component>& entry) {
                                         if (!entry) return false;
                                         return std::find(subtree.begin(), subtree.end(), entry.get()) != subtree.end();
                                     }),
                      components_.end());
    return true;
}

Component* Actor::rootComponent() {
    for (const std::shared_ptr<Component>& component : components_) {
        if (component && component->parent() == nullptr) return component.get();
    }
    return nullptr;
}

const Component* Actor::rootComponent() const {
    for (const std::shared_ptr<Component>& component : components_) {
        if (component && component->parent() == nullptr) return component.get();
    }
    return nullptr;
}

void Actor::clearComponents() {
    for (const std::shared_ptr<Component>& component : components_) {
        if (!component) continue;
        component->owner_ = nullptr;
        component->parent_ = nullptr;
        component->children_.clear();
    }
    components_.clear();
}

}  // namespace core
}  // namespace cec
