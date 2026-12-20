#include "scene/ColliderComponent.h"

#include <cmath>
#include <string>

#include "diagnostics/Log.h"
#include "scene/Actor.h"

namespace cec {
namespace core {

const char* colliderGenerationModeKey(ColliderGenerationMode mode) {
    return (mode == ColliderGenerationMode::Override) ? "override" : "auto";
}

ColliderGenerationMode colliderGenerationModeFromKey(const std::string& key) {
    return (key == "override") ? ColliderGenerationMode::Override : ColliderGenerationMode::Auto;
}

ColliderComponent::ColliderComponent() = default;

ColliderComponent::ColliderComponent(PrimitiveKind source) : has_source_primitive_(true), source_primitive_(source) {}

const char* ColliderComponent::typeKey() const { return "collider"; }

std::shared_ptr<Component> ColliderComponent::clone() const {
    auto copy = std::make_shared<ColliderComponent>();
    copyBaseInto(*copy);
    copy->generation_mode_ = generation_mode_;
    copy->shape_kind_ = shape_kind_;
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
    } else {
        PrimitiveKind kind = PrimitiveKind::Cube;
        if (!resolveSourcePrimitive(&kind)) {
            LOG_FILE_WARN("collider on actor {} has no mesh source; using default box", owner() ? owner()->name() : std::string("<none>"));
            kind = PrimitiveKind::Cube;
        }
        built = buildPrimitiveColliderShape(kind, settings, actor_scale, localOffset(), localRotation(), localScale());
    }
    shape_ = std::move(built);
    shape_kind_ = shape_.kind;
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

}  // namespace core
}  // namespace cec
