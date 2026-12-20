#include "scene/Component.h"

#include <vector>

#include "scene/Actor.h"

namespace cec {
namespace core {

Component::Component() = default;

Component::~Component() = default;

void Component::setLocalOffset(const Vec3& offset) { local_offset_ = offset; }

void Component::setLocalRotation(const Vec3& euler_rad) { local_rotation_ = euler_rad; }

void Component::setLocalScale(const Vec3& scale) { local_scale_ = scale; }

Mat4 Component::localTransformMatrix() const {
    return Mat4::translation(local_offset_) * Mat4::rotationEuler(local_rotation_) * Mat4::scaling(local_scale_);
}

Mat4 Component::worldTransformMatrix(const Actor& actor) const {
    std::vector<const Component*> chain;
    for (const Component* node = this; node; node = node->parent()) chain.push_back(node);
    Mat4 matrix = Mat4::translation(actor.position()) * Mat4::rotationEuler(actor.rotation()) *
                  Mat4::scaling(actor.scale());
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        matrix = matrix * (*it)->localTransformMatrix();
    }
    return matrix;
}

void Component::copyBaseInto(Component& target) const {
    target.name_ = name_;
    target.local_offset_ = local_offset_;
    target.local_rotation_ = local_rotation_;
    target.local_scale_ = local_scale_;
}

void Component::inheritFromParent(const Component& parent) { (void)parent; }

void Component::syncChildrenSettings() {
    for (Component* child : children_) {
        if (!child) continue;
        child->inheritFromParent(*this);
        child->syncChildrenSettings();
    }
}

void Component::removeChildLink(Component* child) {
    for (size_t i = 0; i < children_.size(); ++i) {
        if (children_[i] == child) {
            children_.erase(children_.begin() + static_cast<long>(i));
            return;
        }
    }
}

}  // namespace core
}  // namespace cec
