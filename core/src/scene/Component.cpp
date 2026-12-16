#include "cec/core/scene/Component.h"

namespace cec {
namespace core {

Component::Component() = default;

Component::~Component() = default;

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
