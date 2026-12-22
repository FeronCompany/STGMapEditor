#include "scene/StaticMeshComponent.h"

namespace cec {
namespace core {

namespace detail_meshcomponent {

const char* kKindNames[] = {"Cube", "Sphere", "Cylinder", "Cone", "Pyramid", "Torus"};
const char* kKindKeys[] = {"cube", "sphere", "cylinder", "cone", "pyramid", "torus"};

}  // namespace detail_meshcomponent
using namespace detail_meshcomponent;

int primitiveKindCount() { return static_cast<int>(PrimitiveKind::Count); }

const char* primitiveKindName(PrimitiveKind kind) {
    int index = static_cast<int>(kind);
    if (index < 0 || index >= primitiveKindCount()) return "Unknown";
    return kKindNames[index];
}

const char* primitiveKindKey(PrimitiveKind kind) {
    int index = static_cast<int>(kind);
    if (index < 0 || index >= primitiveKindCount()) return "cube";
    return kKindKeys[index];
}

PrimitiveKind primitiveKindFromKey(const std::string& key) {
    for (int i = 0; i < primitiveKindCount(); ++i) {
        if (key == kKindKeys[i]) return static_cast<PrimitiveKind>(i);
    }
    return PrimitiveKind::Cube;
}

StaticMeshComponent::StaticMeshComponent() = default;

StaticMeshComponent::StaticMeshComponent(PrimitiveKind mesh) : mesh_(mesh) {}

const char* StaticMeshComponent::typeKey() const { return "static_mesh"; }

std::shared_ptr<Component> StaticMeshComponent::clone() const {
    auto copy = std::make_shared<StaticMeshComponent>(mesh_);
    copyBaseInto(*copy);
    copy->surface = surface;
    copy->material = material;
    return copy;
}

void StaticMeshComponent::inheritFromParent(const Component& parent) {
    const StaticMeshComponent* parent_mesh = dynamic_cast<const StaticMeshComponent*>(&parent);
    if (!parent_mesh) return;
    mesh_ = parent_mesh->mesh();
    surface = parent_mesh->surface;
    material = parent_mesh->material;
}

void StaticMeshComponent::setMesh(PrimitiveKind mesh) {
    mesh_ = mesh;
    syncChildrenSettings();
}

}  // namespace core
}  // namespace cec
