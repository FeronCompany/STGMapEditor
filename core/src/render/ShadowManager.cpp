#include "ShadowManager.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

#include "render/MaterialLibrary.h"
#include "scene/World.h"

namespace cec {
namespace core {

unsigned long long nextRenderId() {
    static std::atomic<unsigned long long> id{1};
    return id.fetch_add(1, std::memory_order_relaxed);
}

namespace detail_shadow {

bool same(Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

// 包围盒与 D3D 裁剪空间六个半空间比较；保守判断，宁可多刷新一面也不漏旧投影。
bool intersects(const Mat4& vp, const Aabb& box) {
    unsigned outside = 63;
    for (int i = 0; i < 8; ++i) {
        const Vec4 p = vp * Vec4(i & 1 ? box.max.x : box.min.x, i & 2 ? box.max.y : box.min.y,
                                 i & 4 ? box.max.z : box.min.z, 1.0f);
        unsigned mask = (p.x < -p.w) | ((p.x > p.w) << 1) | ((p.y < -p.w) << 2) |
                        ((p.y > p.w) << 3) | ((p.z < 0) << 4) | ((p.z > p.w) << 5);
        outside &= mask;
        if (!outside) return true;
    }
    return false;
}

struct Candidate {
    int index, previous;
    unsigned long long id;
    float score;
};

}  // namespace detail_shadow

void ShadowManager::select(const OrbitCamera& camera, ShadeEnv& env) {
    using detail_shadow::Candidate;
    const Mat4 view = camera.view();
    const Mat4 proj = camera.projection();
    const int budget = env.graphics.local_shadow_limit;
    std::vector<Candidate> candidates;
    const int count = std::min(kMaxLights, static_cast<int>(env.lights.size()));
    candidates.reserve(count);
    for (int i = 0; i < count; ++i) {
        const Light& light = env.lights[i];
        const bool debug = i == env.debug_light;
        const float energy = light.intensity * maxComponent(light.color);
        if (!light.cast_shadows || !(energy > 0 && light.radius > 0)) {
            if (debug) stats_.debug_selection = ShadowSelection::Disabled;
            continue;
        }
        const Vec3 p = view.transformPoint(light.position);
        const float depth = -p.z;
        const float radius = light.radius;
        const float fx = std::fabs(proj.m[0][0]), fy = std::fabs(proj.m[1][1]);
        if (depth + radius < camera.near_plane || depth - radius > camera.far_plane ||
            std::fabs(p.x) * fx > depth + radius * std::sqrt(1 + fx * fx) ||
            std::fabs(p.y) * fy > depth + radius * std::sqrt(1 + fy * fy)) {
            if (debug) stats_.debug_selection = ShadowSelection::Invisible;
            continue;
        }
        const float distance = length(p);
        const float coverage = std::min(1.0f, radius * fy / std::max(0.01f, distance));
        const float cost = light.type == LightType::Point ? std::sqrt(6.0f) : 1.0f;
        const float score = energy * std::clamp(light.shadow_priority, 0.25f, 4.0f) * coverage * coverage /
                            (cost * (1.0f + distance / radius));
        if (!(score > 0) || !std::isfinite(score)) continue;
        if (debug) {
            stats_.debug_score = score;
            stats_.debug_selection = ShadowSelection::Budget;
        }
        int previous = -1;
        for (int s = 0; s < budget; ++s) {
            if (owners_[s] == light.runtime_id) previous = s;
        }
        candidates.push_back({i, previous, light.runtime_id, score * (previous >= 0 ? 1.15f : 1.0f)});
    }
    const int used = std::min(budget, static_cast<int>(candidates.size()));
    std::partial_sort(candidates.begin(), candidates.begin() + used, candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.id != b.id) return a.id < b.id;
        return a.index < b.index;
    });
    candidates.resize(used);
    std::fill_n(env.shadow_lights, kLocalShadowSlots, -1);
    for (const auto& c : candidates) {
        if (c.previous >= 0 && env.shadow_lights[c.previous] < 0) env.shadow_lights[c.previous] = c.index;
    }
    for (const auto& c : candidates) {
        if (env.shadowSlot(c.index) >= 0) continue;
        for (int slot = 0; slot < budget; ++slot) {
            if (env.shadow_lights[slot] >= 0) continue;
            env.shadow_lights[slot] = c.index;
            break;
        }
    }
    for (int s = 0; s < kLocalShadowSlots; ++s) {
        const int index = env.shadow_lights[s];
        owners_[s] = index < 0 ? 0 : env.lights[index].runtime_id;
    }
}

void ShadowManager::invalidate() {
    generation_ = 0;
    entries_ = {};
    owners_.fill(0);
    casters_.clear();
    heights_.clear();
    terrain_revision_ = terrain_version_ = -1;
    pending_ = -1;
    active_ = hit_ = false;
}

void ShadowManager::begin(const World& world, const OrbitCamera& camera, ShadeEnv& env, bool force) {
    if (generation_ != world.sceneGeneration()) invalidate();
    generation_ = world.sceneGeneration();
    stats_ = {};
    active_ = true;
    force_ = force;
    count_ = 0;
    select(camera, env);
    const auto* library = env.material_library ? env.material_library : &builtinMaterialLibrary();
    const bool materials_changed = library_ != library || library_revision_ != library->revision() ||
                                   asset_root_ != env.asset_root;
    library_ = library;
    library_revision_ = library->revision();
    asset_root_ = env.asset_root;
    const auto mask = maskKey(world.terrainMaterial());
    const bool terrain_changed = mask != terrain_mask_ || (materials_changed && !mask.empty());
    terrain_mask_ = mask;
    for (auto& entry : entries_) {
        entry.touched = false;
        entry.dirty = terrain_changed;
        entry.terrain_dirty = terrain_changed;
    }
    for (auto& item : casters_) {
        auto& caster = item.second;
        caster.touched = false;
        if (materials_changed && !caster.mask.empty()) dirty(caster.bounds);
    }
    const auto& terrain = world.terrain();
    terrain_mesh_ = &terrain.renderMesh();
    const auto& heights = terrain.heights();
    const bool same_grid = terrain.vertsX() == grid_width_ && terrain.cellSize() == cell_size_ &&
                           terrain.originX() == grid_origin_x_ && terrain.originZ() == grid_origin_z_ &&
                           heights_.size() == heights.size();
    if (same_grid && terrain.version() == terrain_version_ && terrain.renderMesh().revision == terrain_revision_) return;
    if (!same_grid || terrain.version() == terrain_version_) {
        for (auto& entry : entries_) entry.dirty = true;
    } else {
        const int nx = terrain.vertsX(), nz = terrain.vertsZ();
        int x0 = nx, x1 = -1, z0 = nz, z1 = -1;
        for (size_t i = 0; i < heights.size(); ++i) {
            if (heights_[i] == heights[i]) continue;
            const int x = static_cast<int>(i % nx), z = static_cast<int>(i / nx);
            x0 = std::min(x0, x); x1 = std::max(x1, x);
            z0 = std::min(z0, z); z1 = std::max(z1, z);
        }
        if (x1 >= x0) {
            // 改变一个顶点会同时改变周围四个网格的投影。
            x0 = std::max(0, x0 - 1); x1 = std::min(nx - 1, x1 + 1);
            z0 = std::max(0, z0 - 1); z1 = std::min(nz - 1, z1 + 1);
            const float step = terrain.cellSize();
            Aabb area{Vec3(terrain.originX() + x0 * step, 1e30f, terrain.originZ() + z0 * step),
                      Vec3(terrain.originX() + x1 * step, -1e30f, terrain.originZ() + z1 * step)};
            for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) {
                const size_t i = static_cast<size_t>(z) * nx + x;
                area.min.y = std::min(area.min.y, std::min(heights[i], heights_[i]));
                area.max.y = std::max(area.max.y, std::max(heights[i], heights_[i]));
            }
            dirty(area);
        }
    }
    for (auto& entry : entries_) entry.terrain_dirty = entry.dirty;
    grid_width_ = terrain.vertsX();
    grid_origin_x_ = terrain.originX();
    grid_origin_z_ = terrain.originZ();
    cell_size_ = terrain.cellSize();
    heights_ = heights;
    terrain_version_ = terrain.version();
    terrain_revision_ = terrain.renderMesh().revision;
}

void ShadowManager::dirty(const Aabb& bounds) {
    for (auto& entry : entries_) {
        if (entry.valid && !entry.dirty && detail_shadow::intersects(entry.vp, bounds)) entry.dirty = true;
    }
}

bool ShadowManager::usesCutout(const MaterialAsset* material, const MaterialSlot& slot) {
    if (!material || material->blend != MaterialBlend::Cutout) return false;
    if (material->id != "builtin:classic" && material->id != "builtin:pbr" && material->id != "builtin:mesh_pbr") return true;
    const auto* cutoff = slot.findParam("cutoff");
    return cutoff && cutoff->value.x > 0.0f;
}

std::string ShadowManager::maskKey(const MaterialSlot& slot) const {
    if (!usesCutout(library_->find(slot.material_id), slot)) return {};
    if (slot.material_id != "builtin:mesh_pbr") return materialSlotKey(slot);
    MaterialSlot mask;
    mask.material_id = slot.material_id;
    if (auto* cutoff = slot.findParam("cutoff")) mask.params.push_back(*cutoff);
    if (auto* base = slot.findParam("base_color")) mask.setParam("alpha", Vec4(base->value.w, 0, 0, 0));
    if (auto* image = slot.findTexture("color_map")) mask.textures.push_back(*image);
    return materialSlotKey(mask);
}

void ShadowManager::track(const Mesh& mesh, const std::vector<MeshInstance>& instances) {
    Aabb local;
    bool have_bounds = false;
    auto sameMatrix = [](const Mat4& a, const Mat4& b) {
        return std::memcmp(a.m, b.m, sizeof(a.m)) == 0;
    };
    for (const auto& inst : instances) {
        if (inst.unlit || !inst.cast_shadow) continue;
        const CasterKey key{inst.instance_id, inst.instance_id ? inst.part_id : count_++};
        const Mat4 model =
            inst.use_model_matrix
                ? inst.model_matrix
                : (Mat4::translation(inst.position) * Mat4::rotationEuler(inst.rotation) *
                   Mat4::scaling(inst.scale));
        const std::string mask = maskKey(inst.material);
        auto [it, inserted] = casters_.try_emplace(key);
        auto& old = it->second;
        if (!inserted) {
            old.touched = true;
            if (old.mesh == &mesh && old.revision == mesh.revision && old.mesh_version == inst.mesh_version &&
                old.first_index == inst.first_index && old.index_count == inst.index_count && sameMatrix(old.model, model) &&
                old.front_winding == inst.front_winding && old.mask == mask &&
                (mask.empty() || inst.material.material_id == "builtin:mesh_pbr" || detail_shadow::same(old.color, inst.albedo))) {
                continue;
            }
            dirty(old.bounds);
        }
        if (!have_bounds) {
            local = inst.resource && inst.part_id < inst.resource->parts.size()
                        ? inst.resource->parts[inst.part_id].bounds : mesh.bounds();
            have_bounds = true;
        }
        const Vec3 first = model.transformPoint(local.min);
        Aabb box{first, first};
        for (int k = 1; k < 8; ++k) {
            box.grow(model.transformPoint(Vec3(k & 1 ? local.max.x : local.min.x, k & 2 ? local.max.y : local.min.y,
                                              k & 4 ? local.max.z : local.min.z)));
        }
        old = {&mesh, mesh.revision, model, box, mask, inst.albedo,
               inst.mesh_version, inst.first_index, inst.index_count, inst.front_winding, true};
        dirty(box);
    }
}

void ShadowManager::finishCasters() {
    for (auto it = casters_.begin(); it != casters_.end();) {
        if (it->second.touched) {
            ++it;
        } else {
            dirty(it->second.bounds);
            it = casters_.erase(it);
        }
    }
}

bool ShadowManager::reuse(int layer, const Mat4& vp, int size) {
    hit_ = false;
    pending_ = -1;
    auto& entry = entries_[layer];
    if (!active_) {
        entry.valid = false;
        return false;
    }
    const auto owner = layer < kSunMaps ? generation_ : owners_[(layer - kSunMaps) / kLayersPerLight];
    entry.touched = true;
    if (force_) ++stats_.forced;
    else if (!entry.valid || entry.size != size) ++stats_.cold;
    else if (owner != entry.owner) ++stats_.reassigned;
    else if (std::memcmp(vp.m, entry.vp.m, sizeof(vp.m))) ++stats_.projection;
    else if (entry.terrain_dirty) ++stats_.terrain;
    else if (entry.dirty) ++stats_.geometry;
    else {
        ++stats_.reused;
        hit_ = true;
        return true;
    }
    entry.valid = false;
    entry.owner = owner;
    entry.vp = vp;
    entry.size = size;
    pending_ = layer;
    return false;
}

void ShadowManager::commit(bool success) {
    if (pending_ >= 0) {
        entries_[pending_].valid = success;
        if (success) ++stats_.redrawn;
        pending_ = -1;
    }
}

ShadowStats ShadowManager::finish(const ShadeEnv& env) {
    for (auto& entry : entries_) if (!entry.touched) entry.valid = false;
    std::copy_n(env.shadow_lights, kLocalShadowSlots, stats_.lights);
    stats_.debug_slot = env.shadowSlot(env.debug_light);
    if (stats_.debug_slot >= 0) stats_.debug_selection = ShadowSelection::Assigned;
    active_ = false;
    pending_ = -1;
    return stats_;
}

}  // namespace core
}  // namespace cec
