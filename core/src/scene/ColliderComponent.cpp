#include "scene/ColliderComponent.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "diagnostics/Log.h"
#include "render/MeshAsset.h"
#include "scene/Actor.h"
#include "scene/SkeletalMeshComponent.h"

namespace cec {
namespace core {

const char* colliderGenerationModeKey(ColliderGenerationMode mode) {
    return (mode == ColliderGenerationMode::Override) ? "override" : "auto";
}

ColliderGenerationMode colliderGenerationModeFromKey(const std::string& key) {
    return (key == "override") ? ColliderGenerationMode::Override : ColliderGenerationMode::Auto;
}

const char* colliderShapePresetKey(ColliderShapePreset preset) {
    switch (preset) {
        case ColliderShapePreset::Box: return "box";
        case ColliderShapePreset::Capsule: return "capsule";
        case ColliderShapePreset::Sphere: return "sphere";
        case ColliderShapePreset::Cylinder: return "cylinder";
        case ColliderShapePreset::Auto: break;
    }
    return "auto";
}

ColliderShapePreset colliderShapePresetFromKey(const std::string& key) {
    if (key == "box") return ColliderShapePreset::Box;
    if (key == "capsule") return ColliderShapePreset::Capsule;
    if (key == "sphere") return ColliderShapePreset::Sphere;
    if (key == "cylinder") return ColliderShapePreset::Cylinder;
    return ColliderShapePreset::Auto;
}

ColliderComponent::ColliderComponent() = default;

ColliderComponent::ColliderComponent(PrimitiveKind source) : has_source_primitive_(true), source_primitive_(source) {}

const char* ColliderComponent::typeKey() const { return "collider"; }

std::shared_ptr<Component> ColliderComponent::clone() const {
    auto copy = std::make_shared<ColliderComponent>();
    copyBaseInto(*copy);
    copy->generation_mode_ = generation_mode_;
    copy->shape_kind_ = shape_kind_;
    copy->shape_preset_ = shape_preset_;
    copy->has_source_primitive_ = has_source_primitive_;
    copy->source_primitive_ = source_primitive_;
    copy->lod_level_ = lod_level_;
    copy->hull_vertex_budget_ = hull_vertex_budget_;
    copy->max_parts_ = max_parts_;
    copy->override_vertices_ = override_vertices_;
    copy->trigger_ = trigger_;
    copy->density_ = density_;
    copy->friction_static_ = friction_static_;
    copy->friction_dynamic_ = friction_dynamic_;
    copy->restitution_ = restitution_;
    copy->layer_ = layer_;
    copy->mask_ = mask_;
    copy->shape_dirty_ = true;
    return copy;
}

void ColliderComponent::inheritFromParent(const Component& parent) {
    const StaticMeshComponent* parent_mesh = dynamic_cast<const StaticMeshComponent*>(&parent);
    if (!parent_mesh) return;
    if (generation_mode_ != ColliderGenerationMode::Auto) return;
    markDirty();
    ++revision_;
}

void ColliderComponent::markDirty() { shape_dirty_ = true; }

void ColliderComponent::setGenerationMode(ColliderGenerationMode mode) {
    if (generation_mode_ == mode) return;
    generation_mode_ = mode;
    markDirty();
    ++revision_;
}

void ColliderComponent::setShapePreset(ColliderShapePreset preset) {
    if (shape_preset_ == preset) return;
    shape_preset_ = preset;
    if (preset == ColliderShapePreset::Box) shape_kind_ = ColliderShapeKind::Box;
    else if (preset == ColliderShapePreset::Capsule) shape_kind_ = ColliderShapeKind::Capsule;
    else if (preset == ColliderShapePreset::Sphere) shape_kind_ = ColliderShapeKind::Sphere;
    else if (preset == ColliderShapePreset::Cylinder) shape_kind_ = ColliderShapeKind::Cylinder;
    markDirty();
    ++revision_;
}

void ColliderComponent::setSourcePrimitive(PrimitiveKind kind) {
    has_source_primitive_ = true;
    source_primitive_ = kind;
    markDirty();
    ++revision_;
}

void ColliderComponent::setLodLevel(int lod) {
    const int clamped = (lod < -1) ? -1 : (lod > 2 ? 2 : lod);
    if (lod_level_ == clamped) return;
    lod_level_ = clamped;
    markDirty();
    ++revision_;
}

void ColliderComponent::setHullVertexBudget(int budget) {
    const int clamped = (budget < 4) ? 4 : budget;
    if (hull_vertex_budget_ == clamped) return;
    hull_vertex_budget_ = clamped;
    markDirty();
    ++revision_;
}

void ColliderComponent::setMaxParts(int parts) {
    const int clamped = (parts < 1) ? 1 : parts;
    if (max_parts_ == clamped) return;
    max_parts_ = clamped;
    markDirty();
    ++revision_;
}

void ColliderComponent::setLocalOffset(const Vec3& offset) {
    Component::setLocalOffset(offset);
    markDirty();
    ++revision_;
}

void ColliderComponent::setLocalRotation(const Vec3& euler_rad) {
    Component::setLocalRotation(euler_rad);
    markDirty();
    ++revision_;
}

void ColliderComponent::setLocalScale(const Vec3& scale) {
    Component::setLocalScale(scale);
    markDirty();
    ++revision_;
}

void ColliderComponent::setOverrideVertices(const std::vector<Vec3>& verts) {
    override_vertices_ = verts;
    markDirty();
    ++revision_;
}

void ColliderComponent::setTrigger(bool trigger) {
    if (trigger_ == trigger) return;
    trigger_ = trigger;
    ++revision_;
}

void ColliderComponent::setDensity(float density) {
    if (std::fabs(density_ - density) < 1e-6f) return;
    density_ = density;
    ++revision_;
}

void ColliderComponent::setFrictionStatic(float value) {
    if (std::fabs(friction_static_ - value) < 1e-6f) return;
    friction_static_ = value;
    ++revision_;
}

void ColliderComponent::setFrictionDynamic(float value) {
    if (std::fabs(friction_dynamic_ - value) < 1e-6f) return;
    friction_dynamic_ = value;
    ++revision_;
}

void ColliderComponent::setRestitution(float value) {
    if (std::fabs(restitution_ - value) < 1e-6f) return;
    restitution_ = value;
    ++revision_;
}

void ColliderComponent::setLayer(unsigned int layer) {
    if (layer_ == layer) return;
    layer_ = layer;
    ++revision_;
}

void ColliderComponent::setMask(unsigned int mask) {
    if (mask_ == mask) return;
    mask_ = mask;
    ++revision_;
}

bool ColliderComponent::resolveSourcePrimitive(PrimitiveKind* out_kind) const {
    if (!out_kind) return false;
    if (has_source_primitive_) {
        *out_kind = source_primitive_;
        return true;
    }
    if (parent()) {
        const StaticMeshComponent* parent_mesh = dynamic_cast<const StaticMeshComponent*>(parent());
        if (parent_mesh) {
            *out_kind = parent_mesh->mesh();
            return true;
        }
    }
    const Actor* actor = owner();
    if (!actor) return false;
    const StaticMeshComponent* only_mesh = nullptr;
    int mesh_count = 0;
    for (const std::shared_ptr<Component>& component : actor->components()) {
        if (!component) continue;
        const StaticMeshComponent* mesh = dynamic_cast<const StaticMeshComponent*>(component.get());
        if (!mesh) continue;
        if (!only_mesh) only_mesh = mesh;
        ++mesh_count;
    }
    if (mesh_count == 1 && only_mesh) {
        *out_kind = only_mesh->mesh();
        return true;
    }
    return false;
}

const StaticMeshComponent* ColliderComponent::resolveSourceMesh() const {
    if (parent()) {
        if (const auto* parent_mesh = dynamic_cast<const StaticMeshComponent*>(parent())) return parent_mesh;
    }
    const Actor* actor = owner();
    if (!actor) return nullptr;
    const StaticMeshComponent* only_mesh = nullptr;
    int mesh_count = 0;
    for (const std::shared_ptr<Component>& component : actor->components()) {
        if (!component) continue;
        const auto* mesh = dynamic_cast<const StaticMeshComponent*>(component.get());
        if (!mesh || dynamic_cast<const SkeletalMeshComponent*>(mesh) != nullptr) continue;
        if (!only_mesh) only_mesh = mesh;
        ++mesh_count;
    }
    return mesh_count == 1 ? only_mesh : nullptr;
}

bool hasColliderCoveringMesh(const Actor& actor, const StaticMeshComponent& mesh_component) {
    int mesh_count = 0;
    for (const std::shared_ptr<Component>& component : actor.components()) {
        if (!component) continue;
        const StaticMeshComponent* mesh = dynamic_cast<const StaticMeshComponent*>(component.get());
        if (mesh && dynamic_cast<const SkeletalMeshComponent*>(mesh) == nullptr) ++mesh_count;
    }
    for (const std::shared_ptr<Component>& component : actor.components()) {
        if (!component) continue;
        const ColliderComponent* collider = dynamic_cast<const ColliderComponent*>(component.get());
        if (!collider) continue;
        if (collider->parent() == &mesh_component || collider->parent() == nullptr) return true;
        const StaticMeshComponent* parent_mesh = dynamic_cast<const StaticMeshComponent*>(collider->parent());
        if (!parent_mesh) {
            if (collider->generationMode() != ColliderGenerationMode::Auto || mesh_count == 1) return true;
        }
    }
    return false;
}

const ColliderShape& ColliderComponent::ensureShape(const Vec3& actor_scale) {
    const bool scale_same = std::fabs(built_scale_.x - actor_scale.x) < 1e-5f &&
                            std::fabs(built_scale_.y - actor_scale.y) < 1e-5f &&
                            std::fabs(built_scale_.z - actor_scale.z) < 1e-5f;
    if (!shape_dirty_ && scale_same) return shape_;

    ColliderBuildSettings settings;
    settings.lod = lod_level_;
    settings.hull_vertex_budget = hull_vertex_budget_;
    settings.max_parts = max_parts_;

    ColliderShape built;
    if (generation_mode_ == ColliderGenerationMode::Override && !override_vertices_.empty()) {
        Mesh mesh;
        mesh.vertices.reserve(override_vertices_.size());
        for (const Vec3& p : override_vertices_) mesh.vertices.push_back(Vertex(p, Vec3(0.0f, 1.0f, 0.0f)));
        built = buildMeshColliderShape(mesh, settings, actor_scale, localOffset(), localRotation(), localScale());
    } else if (shape_preset_ != ColliderShapePreset::Auto) {
        if (shape_preset_ == ColliderShapePreset::Box) {
            built = buildPrimitiveColliderShape(PrimitiveKind::Cube, settings, actor_scale, localOffset(), localRotation(),
                                                localScale());
        } else if (shape_preset_ == ColliderShapePreset::Sphere) {
            built = buildPrimitiveColliderShape(PrimitiveKind::Sphere, settings, actor_scale, localOffset(),
                                                localRotation(), localScale());
        } else if (shape_preset_ == ColliderShapePreset::Capsule) {
            const Vec3 scale(actor_scale.x * localScale().x, actor_scale.y * localScale().y,
                             actor_scale.z * localScale().z);
            ConvexPart part;
            part.kind = ColliderShapeKind::Capsule;
            part.radius = std::max(1e-3f, 0.5f * std::min(std::fabs(scale.x), std::fabs(scale.z)));
            part.half_height = std::max(0.0f, 0.5f * std::fabs(scale.y));
            part.offset = localOffset();
            part.rotation = quatFromEuler(localRotation());
            built.kind = ColliderShapeKind::Capsule;
            built.parts.push_back(part);
            built.recomputeBounds();
        } else {
            const Vec3 scale(actor_scale.x * localScale().x, actor_scale.y * localScale().y,
                             actor_scale.z * localScale().z);
            ConvexPart part;
            part.kind = ColliderShapeKind::Cylinder;
            part.radius = std::max(1e-3f, 0.5f * std::min(std::fabs(scale.x), std::fabs(scale.z)));
            part.half_height = std::max(1e-3f, 0.5f * std::fabs(scale.y));
            part.offset = localOffset();
            part.rotation = quatFromEuler(localRotation());
            built.kind = ColliderShapeKind::Cylinder;
            built.parts.push_back(part);
            built.recomputeBounds();
        }
    } else {
        bool built_from_asset = false;
        const StaticMeshComponent* source_mesh = resolveSourceMesh();
        const std::shared_ptr<const MeshAsset> source_asset =
            source_mesh ? source_mesh->meshAsset() : std::shared_ptr<const MeshAsset>();
        if (source_asset) {
            const MeshDefaultCollision collision = source_asset->default_collision;
            if (collision == MeshDefaultCollision::None) {
                built = ColliderShape();
                built.recomputeBounds();
                built_from_asset = true;
            } else if (collision == MeshDefaultCollision::Box ||
                       !source_asset->mesh.vertices.empty()) {
                built = buildDefaultMeshColliderShape(*source_asset, settings, actor_scale, localOffset(), localRotation(),
                                                      localScale());
                built_from_asset = true;
            }
        }
        if (!built_from_asset) {
            PrimitiveKind kind = PrimitiveKind::Cube;
            if (!resolveSourcePrimitive(&kind)) {
                LOG_FILE_WARN("collider on actor {} has no mesh source; using default box",
                              owner() ? owner()->name() : std::string("<none>"));
                kind = PrimitiveKind::Cube;
            }
            built = buildPrimitiveColliderShape(kind, settings, actor_scale, localOffset(), localRotation(), localScale());
        }
    }
    shape_ = std::move(built);
    shape_kind_ = shape_.kind;
    convex_hull_segments_.clear();
    wire_segments_.clear();
    for (const ConvexPart& part : shape_.parts) {
        if (part.kind != ColliderShapeKind::ConvexHull) continue;
        std::vector<Vec3> part_segments;
        buildConvexHullWireSegments(part.verts, &part_segments);
        convex_hull_segments_.insert(convex_hull_segments_.end(), part_segments.begin(), part_segments.end());
    }
    buildColliderShapeWireSegments(shape_, &wire_segments_);
    if (lod_level_ >= 0) {
        generated_lod_ = lod_level_;
    } else if (shape_.kind == ColliderShapeKind::Compound) {
        generated_lod_ = 1;
    } else if (shape_.kind == ColliderShapeKind::ConvexHull) {
        generated_lod_ = 1;
    } else {
        generated_lod_ = 0;
    }
    built_scale_ = actor_scale;
    shape_dirty_ = false;
    return shape_;
}

void ColliderComponent::notifyMeshAssetChanged(const std::string& mesh_asset_id) {
    if (generation_mode_ != ColliderGenerationMode::Auto || mesh_asset_id.empty()) return;
    const StaticMeshComponent* source = resolveSourceMesh();
    if (source && source->meshAssetId() == mesh_asset_id) {
        markDirty();
        ++revision_;
    }
}

}  // namespace core
}  // namespace cec
