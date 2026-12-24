#include "scene/StaticMeshComponent.h"

#include <unordered_map>

#include "render/MeshAsset.h"
#include "render/Rasterizer.h"

namespace cec {
namespace core {

namespace detail_meshcomponent {

const char* kKindNames[] = {"Cube", "Sphere", "Cylinder", "Cone", "Pyramid", "Torus", "Plane"};
const char* kKindKeys[] = {"cube", "sphere", "cylinder", "cone", "pyramid", "torus", "plane"};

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

StaticMeshComponent::StaticMeshComponent() : StaticMeshComponent(PrimitiveKind::Cube) {}

StaticMeshComponent::StaticMeshComponent(PrimitiveKind mesh) : mesh_(mesh), instance_id_(nextRenderId()) {}

MaterialSlot* StaticMeshComponent::materialSlot(int index) {
    if (index == 0) return &material;
    return index > 0 && index < materialSlotCount() ? &extra_slots_[index - 1] : nullptr;
}

const MaterialSlot* StaticMeshComponent::materialSlot(int index) const {
    if (index == 0) return &material;
    return index > 0 && index < materialSlotCount() ? &extra_slots_[index - 1] : nullptr;
}

void StaticMeshComponent::setMeshResource(std::shared_ptr<const MeshAsset> resource, const std::string& id) {
    const bool preserve = !id.empty() && id == asset_id_;
    const auto previous = asset_;
    asset_id_ = id;
    asset_ = std::move(resource);
    if (!preserve) {
        extra_slots_.clear();
        slot_ids_.clear();
        material = MaterialSlot();
    }
    reconcileSlots(preserve ? previous.get() : nullptr);
    syncChildrenSettings();
}

void StaticMeshComponent::reconcileSlots(const MeshAsset* previous) {
    if (!asset_ || asset_->materials.empty()) return;
    auto slots = asset_->materials;
    auto ids = asset_->slot_ids;
    std::unordered_map<std::string, size_t> target;
    for (size_t i = 0; i < ids.size(); ++i) target.emplace(ids[i], i);
    for (int i = 0; i < materialSlotCount(); ++i) {
        const auto& slot = *materialSlot(i);
        if (slot.material_id.empty()) continue;
        const size_t index = static_cast<size_t>(i);
        if (previous && index < previous->materials.size() &&
            materialSlotKey(slot) == materialSlotKey(previous->materials[index])) continue;
        if (index >= slot_ids_.size()) {
            if (index < slots.size()) slots[index] = slot;
            continue;
        }
        const auto found = target.find(slot_ids_[index]);
        if (found != target.end()) slots[found->second] = slot;
        else {
            // 暂时消失的原槽保存在末尾，不能错误应用到新材质上。
            slots.push_back(slot);
            ids.push_back(slot_ids_[index]);
        }
    }
    slot_ids_ = std::move(ids);
    material = std::move(slots.front());
    extra_slots_.assign(slots.begin() + 1, slots.end());
}

const char* StaticMeshComponent::typeKey() const { return "static_mesh"; }

std::shared_ptr<Component> StaticMeshComponent::clone() const {
    auto copy = std::make_shared<StaticMeshComponent>(mesh_);
    copyBaseInto(*copy);
    copy->inheritFromParent(*this);
    return copy;
}

void StaticMeshComponent::inheritFromParent(const Component& parent) {
    const StaticMeshComponent* parent_mesh = dynamic_cast<const StaticMeshComponent*>(&parent);
    if (!parent_mesh) return;
    mesh_ = parent_mesh->mesh();
    surface = parent_mesh->surface;
    material = parent_mesh->material;
    asset_ = parent_mesh->asset_;
    asset_id_ = parent_mesh->asset_id_;
    extra_slots_ = parent_mesh->extra_slots_;
    slot_ids_ = parent_mesh->slot_ids_;
}

void StaticMeshComponent::setMesh(PrimitiveKind mesh) {
    mesh_ = mesh;
    if ((asset_ || !asset_id_.empty()) && material.material_id == "builtin:mesh_pbr") material = MaterialSlot();
    asset_.reset();
    asset_id_.clear();
    extra_slots_.clear();
    slot_ids_.clear();
    syncChildrenSettings();
}

}  // namespace core
}  // namespace cec
