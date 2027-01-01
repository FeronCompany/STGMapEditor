#include "render/SceneRenderer.h"

#include <algorithm>
#include <map>
#include <memory>
#include <tuple>
#include <chrono>
#include <cmath>

#include "render/MeshAsset.h"
#include "scene/World.h"
#include "scene/SkeletalMeshComponent.h"
#include "render/MaterialLibrary.h"
#include "scene/MaterialSlot.h"
#include "ShadowManager.h"

namespace cec {
namespace core {
namespace detail_scene_renderer {

struct RenderScene {
    struct Batch {
        const Mesh* mesh = nullptr;
        std::shared_ptr<const MeshAsset> resource;
        std::vector<MeshInstance> instances;
    };
    using BatchKey = std::tuple<const Mesh*, unsigned, unsigned, int, MeshShadowMode, std::string>;
    std::vector<Batch> batches;
    std::vector<std::unique_ptr<Mesh>> owned_meshes;
    std::map<BatchKey, size_t> lookup;

    void addSkeletal(const Actor& actor, const SkeletalMeshComponent& component, const RenderSettings& settings,
                     SceneRenderResult& result, std::map<BatchKey, size_t>& lookup) {
        const auto asset = component.skeletalAsset();
        if (!asset || !asset->geometry) return;
        auto deformed = std::make_unique<Mesh>();
        if (!component.buildDeformedMesh(deformed.get())) return;
        const Mesh* mesh = deformed.get();
        const auto base = component.meshAsset();
        MeshInstance instance;
        instance.position = actor.position();
        instance.rotation = actor.rotation();
        instance.scale = actor.scale();
        instance.model_matrix = component.worldTransformMatrix(actor);
        instance.use_model_matrix = true;
        instance.albedo = decodeColor(actor.color());
        instance.actor_id = actor.id();
        instance.instance_id = component.instanceId();
        instance.mesh_version = nextRenderId();
        instance.resource = base.get();
        instance.topology = nullptr;
        instance.shadow_mode = settings.mesh_shadows;
        instance.cast_shadow = true;
        instance.surface = component.surface;
        const size_t count = asset->geometry->parts.size();
        for (size_t i = 0; i < count; ++i) {
            const SubMesh& part = asset->geometry->parts[i];
            MeshInstance item = instance;
            item.part_id = static_cast<unsigned>(i);
            item.first_index = part.first_index;
            item.index_count = part.index_count;
            const auto* slot = component.materialSlot(static_cast<int>(part.material_slot));
            if (!slot) slot = &asset->geometry->materials[part.material_slot];
            item.material = effectiveMaterialSlot(*slot, item.surface);
            if (settings.style_instance) settings.style_instance(actor, item);
            if (item.material.material_id == "builtin:mesh_pbr") {
                if (const auto* base_color = item.material.findParam("base_color"))
                    item.albedo = base_color->value.xyz();
                const auto* sides = item.material.findParam("two_sided");
                if (sides && sides->value.x < 0.5f) {
                    Mat4 normal;
                    item.front_winding = static_cast<int>(Mesh::normalMatrix(item.model_matrix, normal));
                }
            }
            BatchKey key{mesh, part.first_index, part.index_count, item.front_winding, item.shadow_mode,
                         materialSlotKey(item.material)};
            const auto found = lookup.emplace(std::move(key), batches.size());
            if (found.second) batches.push_back({mesh, base, {}});
            batches[found.first->second].instances.push_back(std::move(item));
        }
        owned_meshes.push_back(std::move(deformed));
        ++result.instances;
    }

    void collect(const World& world, const RenderSettings& settings, SceneRenderResult& result,
                 const Vec3& eye, float tan_half) {
        for (const auto& actor : world.actors()) {
            if (!actor) continue;
            for (const auto& ptr : actor->components()) {
                const auto* skeletal = dynamic_cast<const SkeletalMeshComponent*>(ptr.get());
                if (skeletal) {
                    addSkeletal(*actor, *skeletal, settings, result, lookup);
                    continue;
                }
                const auto* component = dynamic_cast<const StaticMeshComponent*>(ptr.get());
                if (!component) continue;
                const auto asset = component->meshAsset();
                int lod_index = 0;
                const Mesh* lod_mesh = &world.resolveMesh(*component);
                if (asset && !asset->lods.empty()) {
                    const Aabb local_bounds = asset->bounds;
                    const Vec3 center = (local_bounds.min + local_bounds.max) * 0.5f;
                    const Vec3 world_center = component->worldTransformMatrix(*actor).transformPoint(center);
                    const float distance = length(world_center - eye);
                    const Mat4 model = component->worldTransformMatrix(*actor);
                    const float model_scale =
                        std::max({length(Vec3(model.m[0][0], model.m[1][0], model.m[2][0])),
                                  length(Vec3(model.m[0][1], model.m[1][1], model.m[2][1])),
                                  length(Vec3(model.m[0][2], model.m[1][2], model.m[2][2]))});
                    const float radius = 0.5f * length(local_bounds.max - local_bounds.min) * model_scale;
                    const float screen_radius =
                        distance > 1e-4f ? radius / (distance * tan_half) : 1.0f;
                    lod_index = selectMeshLod(*asset, screen_radius);
                    if (lod_index > 0) lod_mesh = &asset->lods[static_cast<size_t>(lod_index - 1)].mesh;
                }
                const Mesh& mesh = *lod_mesh;
                if (mesh.empty()) continue;
                MeshInstance instance;
                instance.position = actor->position();
                instance.rotation = actor->rotation();
                instance.scale = actor->scale();
                instance.model_matrix = component->worldTransformMatrix(*actor);
                instance.use_model_matrix = true;
                instance.albedo = decodeColor(actor->color());
                instance.actor_id = actor->id();
                instance.instance_id = component->instanceId();
                instance.mesh_version = asset ? asset->version : 0;
                instance.resource = asset.get();
                instance.topology = lod_index > 0 ? &asset->lods[static_cast<size_t>(lod_index - 1)].topology
                                                  : world.resolveTopology(*component);
                instance.shadow_mode = settings.mesh_shadows;
                instance.cast_shadow = asset || component->meshAssetId().empty();
                instance.surface = component->surface;
                const std::vector<SubMesh>* parts =
                    lod_index > 0 ? &asset->lods[static_cast<size_t>(lod_index - 1)].parts
                                  : (asset ? &asset->parts : nullptr);
                const size_t count = parts ? parts->size() : 1;
                for (size_t i = 0; i < count; ++i) {
                    const SubMesh part = parts ? (*parts)[i] : SubMesh{};
                    MeshInstance item = instance;
                    item.part_id = static_cast<unsigned>(i);
                    item.first_index = part.first_index;
                    item.index_count = part.index_count;
                    const auto* slot = component->materialSlot(static_cast<int>(part.material_slot));
                    if (!slot && asset) slot = &asset->materials[part.material_slot];
                    item.material = effectiveMaterialSlot(*slot, item.surface);
                    if (settings.style_instance) settings.style_instance(*actor, item);
                    if (item.material.material_id == "builtin:mesh_pbr") {
                        if (const auto* base = item.material.findParam("base_color")) item.albedo = base->value.xyz();
                        const auto* sides = item.material.findParam("two_sided");
                        if (sides && sides->value.x < 0.5f) {
                            Mat4 normal;
                            item.front_winding = static_cast<int>(Mesh::normalMatrix(item.model_matrix, normal));
                        }
                    }
                    BatchKey key{&mesh, part.first_index, part.index_count, item.front_winding, item.shadow_mode,
                                 materialSlotKey(item.material)};
                    const auto found = lookup.emplace(std::move(key), batches.size());
                    if (found.second) batches.push_back({&mesh, asset, {}});
                    batches[found.first->second].instances.push_back(std::move(item));
                }
                ++result.instances;
            }
        }
    }

    void addVegetation(World& world, const RenderSettings& settings, SceneRenderResult& result, const Vec3& eye) {
        VegetationSystem& vegetation = world.vegetation();
        vegetation.rebuildInstancesIfNeeded(world.terrain());
        if (vegetation.instances().empty()) return;
        struct MeshRuntime {
            std::shared_ptr<const MeshAsset> mesh_asset;
            std::shared_ptr<const MeshAsset> static_asset;
            std::unique_ptr<SkeletalMeshComponent> skeletal;
            bool usable = false;
        };
        std::map<std::pair<int, int>, MeshRuntime> runtimes;
        auto resolve = [&](MeshRuntime& runtime, const VegetationType& type, const VegetationMeshEntry& entry) {
            runtime.usable = false;
            if (entry.mesh_asset_id.empty()) return;
            if (entry.skeletal) {
                runtime.skeletal = std::make_unique<SkeletalMeshComponent>();
                std::string error;
                if (!world.setSkeletalMeshAsset(*runtime.skeletal, entry.mesh_asset_id, &error)) return;
                runtime.mesh_asset = runtime.skeletal->meshAsset();
                if (!runtime.mesh_asset || runtime.mesh_asset->mesh.empty()) return;
                if (!type.animation_asset_id.empty()) {
                    world.setAnimationAsset(*runtime.skeletal, type.animation_asset_id, &error);
                }
                runtime.skeletal->setAnimationClip(type.animation_clip);
                runtime.skeletal->setAnimationLoop(true);
                runtime.skeletal->setAnimationPlaying(type.animation_enabled);
                runtime.usable = true;
                return;
            }
            if (findVegetationBuiltinMesh(entry.mesh_asset_id) != nullptr) {
                runtime.static_asset = vegetation.builtinMeshAsset(entry.mesh_asset_id);
            } else {
                StaticMeshComponent loader;
                std::string error;
                if (world.setMeshAsset(loader, entry.mesh_asset_id, &error)) {
                    runtime.static_asset = loader.meshAsset();
                }
            }
            runtime.mesh_asset = runtime.static_asset;
            runtime.usable = runtime.mesh_asset && !runtime.mesh_asset->mesh.empty();
        };

        const float time = vegetation.elapsedTime();
        int animation_budget = 160;
        unsigned long long instance_sequence = 0;
        for (const VegetationInstance& instance : vegetation.instances()) {
            const VegetationType* type = vegetation.findTypeByIndex(instance.type_index);
            if (!type || instance.mesh_index < 0 ||
                instance.mesh_index >= static_cast<int>(type->meshes.size())) {
                continue;
            }
            if (!vegetationInstanceVisible(*type, instance, eye)) continue;
            const std::pair<int, int> runtime_key{instance.type_index, instance.mesh_index};
            auto found_runtime = runtimes.find(runtime_key);
            if (found_runtime == runtimes.end()) {
                MeshRuntime runtime;
                resolve(runtime, *type, type->meshes[static_cast<size_t>(instance.mesh_index)]);
                found_runtime = runtimes.emplace(runtime_key, std::move(runtime)).first;
            }
            MeshRuntime& runtime = found_runtime->second;
            if (!runtime.usable || !runtime.mesh_asset) continue;
            const VegetationMeshEntry& entry = type->meshes[static_cast<size_t>(instance.mesh_index)];
            const bool animate = entry.skeletal && type->animation_enabled && animation_budget > 0 &&
                                 vegetationAnimationActive(*type, instance, eye, time);
            const Mesh* render_mesh = &runtime.mesh_asset->mesh;
            Vec3 render_position = instance.position;
            Mat4 render_matrix = instance.model_matrix;
            const float base_offset = -runtime.mesh_asset->bounds.min.y * instance.scale;
            if (std::fabs(base_offset) > 1e-5f) {
                render_position += normalize(instance.normal) * base_offset;
                render_matrix.m[0][3] = render_position.x;
                render_matrix.m[1][3] = render_position.y;
                render_matrix.m[2][3] = render_position.z;
            }
            std::unique_ptr<Mesh> deformed;
            if (animate && runtime.skeletal) {
                const float duration = runtime.skeletal->animationDuration();
                float animation_time = 0.0f;
                if (duration > 1e-4f) {
                    animation_time = std::fmod(time * std::max(0.05f, type->animation_speed) +
                                                   instance.phase * duration,
                                               duration);
                    if (animation_time < 0.0f) animation_time += duration;
                }
                runtime.skeletal->setAnimationTime(animation_time);
                auto built = std::make_unique<Mesh>();
                if (runtime.skeletal->buildDeformedMesh(built.get())) {
                    deformed = std::move(built);
                    render_mesh = deformed.get();
                    --animation_budget;
                }
            }
            const std::vector<SubMesh>& parts = runtime.mesh_asset->parts;
            const size_t part_count = parts.empty() ? 1u : parts.size();
            for (size_t part_index = 0; part_index < part_count; ++part_index) {
                SubMesh part;
                if (!parts.empty()) {
                    part = parts[part_index];
                } else {
                    part.first_index = 0;
                    part.index_count = static_cast<unsigned int>(runtime.mesh_asset->mesh.indices.size());
                    part.material_slot = 0;
                }
                MeshInstance item;
                item.position = render_position;
                item.rotation = Vec3(0.0f, instance.yaw, 0.0f);
                item.scale = Vec3(instance.scale);
                item.model_matrix = render_matrix;
                item.use_model_matrix = true;
                item.instance_id = instance_sequence++;
                item.mesh_version = runtime.mesh_asset->version;
                item.resource = runtime.mesh_asset.get();
                item.topology = &runtime.mesh_asset->topology;
                item.part_id = static_cast<unsigned>(part_index);
                item.first_index = part.first_index;
                item.index_count = part.index_count;
                item.cast_shadow = type->cast_shadow;
                item.shadow_mode = settings.mesh_shadows;
                item.actor_id = 0;
                MaterialSlot fallback;
                const MaterialSlot* slot = &fallback;
                if (!runtime.mesh_asset->materials.empty()) {
                    const size_t material_index =
                        std::min<size_t>(part.material_slot, runtime.mesh_asset->materials.size() - 1);
                    slot = &runtime.mesh_asset->materials[material_index];
                }
                if (runtime.skeletal) {
                    if (const MaterialSlot* skeletal_slot =
                            runtime.skeletal->materialSlot(static_cast<int>(part.material_slot))) {
                        slot = skeletal_slot;
                    }
                }
                item.material = effectiveMaterialSlot(*slot, item.surface);
                item.albedo = Vec3(0.72f, 0.78f, 0.68f);
                if (item.material.material_id == "builtin:mesh_pbr") {
                    if (const auto* base_color = item.material.findParam("base_color")) {
                        item.albedo = base_color->value.xyz();
                    }
                    const auto* sides = item.material.findParam("two_sided");
                    if (sides && sides->value.x < 0.5f) {
                        Mat4 normal;
                        item.front_winding = static_cast<int>(Mesh::normalMatrix(item.model_matrix, normal));
                    }
                } else if (item.material.material_id == "builtin:natural_grass") {
                    item.albedo = Vec3(0.30f, 0.52f, 0.20f);
                } else if (item.material.material_id == "builtin:natural_leaves") {
                    item.albedo = Vec3(0.23f, 0.46f, 0.18f);
                } else if (item.material.material_id == "builtin:natural_bark") {
                    item.albedo = Vec3(0.34f, 0.25f, 0.16f);
                } else if (item.material.material_id == "builtin:natural_rock") {
                    item.albedo = Vec3(0.42f, 0.40f, 0.36f);
                }
                BatchKey batch_key{render_mesh, part.first_index, part.index_count, item.front_winding,
                                   item.shadow_mode, materialSlotKey(item.material)};
                const auto inserted = lookup.emplace(batch_key, batches.size());
                if (inserted.second) {
                    batches.push_back({render_mesh, runtime.mesh_asset, {}});
                }
                batches[inserted.first->second].instances.push_back(std::move(item));
            }
            if (deformed) owned_meshes.push_back(std::move(deformed));
            ++result.instances;
        }
    }

    void drawBatches(Rasterizer& rasterizer, bool shadow) const {
        for (const auto& batch : batches) {
            if (shadow) rasterizer.drawShadowInstancedMesh(*batch.mesh, batch.instances);
            else rasterizer.drawInstancedMesh(*batch.mesh, batch.instances);
        }
    }
};

void fillSoftwareSky(const World& world, const RenderView& view, const ShadeEnv& env, const Mat4& camera_view,
                     float tan_half, float aspect) {
    const auto& m = camera_view.m;
    const Vec3 right(m[0][0], m[0][1], m[0][2]);
    const Vec3 up(m[1][0], m[1][1], m[1][2]);
    const Vec3 forward(-m[2][0], -m[2][1], -m[2][2]);
    view.frame.fillSkyDome(world.skyZenith(), world.skyHorizon(), world.skyGround(), forward, right, up,
                           tan_half, aspect, env.sky_night);
    view.frame.drawSkySun(forward, right, up, tan_half, aspect, -env.sun.direction, env.sun_disc_color,
                          env.sun_halo_color, env.sun_brightness, env.sun_disc_scale, env.sun_halo_scale,
                          env.sun_halo_alpha, env.sun_rays, env.sun_ray_length, env.sun_ray_density);
    view.frame.drawSkyClouds(env, forward, right, up, tan_half, aspect);
}

}  // namespace detail_scene_renderer

SceneRenderResult SceneRenderer::render(World& world, const RenderView& view, const RenderSettings& settings) {
    SceneRenderResult result;
    if (view.frame.width <= 0 || view.frame.height <= 0) return result;
    Rasterizer& rasterizer = view.rasterizer;
    result.effective = settings.graphics;
    result.effective.normalize();
    rasterizer.prepareOutput(view.output, world.sceneGeneration());
    const auto start = std::chrono::steady_clock::now();
    auto finish = [&]() {
        rasterizer.end();
        rasterizer.outputInfo(result.effective, result.direct, result.render_width, result.render_height);
        if (settings.profile) {
            RenderProfile info;
            info.cpu_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            info.mode = settings.mode;
            info.width = view.frame.width;
            info.height = view.frame.height;
            info.instances = result.instances;
            info.lights = static_cast<int>(world.lights().size());
            info.sun_maps = result.global_shadow + result.near_shadow + result.ground_shadow;
            info.local_faces = result.local_shadow_faces;
            info.shadows = result.shadows;
            result.profile = rasterizer.finishProfile(info);
        }
        return result;
    };
    const OrbitCamera& camera = view.camera;
    const Vec3 eye = camera.position();
    const float aspect = static_cast<float>(camera.viewport_width) / std::max(1, camera.viewport_height);
    const float tan_half = std::tan(camera.fov_y_deg * 0.5f * kDegToRad);
    world.terrain().rebuildIfDirty();
    world.regions().setHighlightRegion(settings.regions ? settings.highlight_region : 0);
    world.regions().rebuildIfDirty(world.terrain(), &world.groups());
    world.probes.validate(world);
    ShadeEnv env = world.makeShadeEnv(eye);
    env.material_library = settings.materials;
    env.mode = settings.mode;
    env.graphics = result.effective;
    env.effect_view = settings.mode == RenderMode::Lit ? std::clamp(settings.effect_view, 0, 5) : 0;
    if (env.effect_view) {
        env.graphics.hdr = true;
        if (env.effect_view == 1 && env.graphics.ao == Occlusion::Off) env.graphics.ao = Occlusion::Gtao;
        if (env.effect_view == 2) env.graphics.contact_shadows = true;
        if (env.effect_view == 5) env.graphics.aa = AntiAliasing::Taa;
    }
    if (settings.mode != RenderMode::Lit) {
        env.graphics.ao = Occlusion::Off;
        env.graphics.bloom = env.graphics.hdr = env.graphics.contact_shadows = false;
        env.graphics.white_balance = 6500;
        if (env.graphics.aa == AntiAliasing::Taa) env.graphics.aa = AntiAliasing::Off;
    }
    if (!env.graphics.clouds) env.cloud_density = 0.0f;
    if (!env.graphics.fog) env.fog_density = 0.0f;
    env.debug_light = settings.debug_light;
    // 动态地形材质：仅 Lit 模式且未处于缩放贴图等调试模式时启用多槽混合。
    env.terrain_world = settings.mode == RenderMode::Lit ? &world : nullptr;
    if (settings.regions) {
        const float altitude = std::max(1.0f, eye.y - world.terrain().worldHeight(eye.x, eye.z));
        const float dist = lerpf(camera.distance, std::min(camera.distance, altitude),
                                 clampf((200.0f - altitude) / 10.0f, 0.0f, 1.0f));
        const float zoom = smoothstepf((dist - 170.0f) / 300.0f);
        env.overlay.band_width = lerpf(clampf(dist * 0.20f, 8.0f, 90.0f), 340.0f, zoom);
        result.region_band_width = env.overlay.band_width;
        env.overlay.far_blend = 0.0f;
        env.overlay.strength = 0.92f;
    } else {
        env.overlay.strength = 0.0f;
    }

    detail_scene_renderer::RenderScene scene;
    scene.collect(world, settings, result, eye, tan_half);
    scene.addVegetation(world, settings, result, eye);
    auto& shadows = rasterizer.shadowManager();
    shadows.begin(world, camera, env, settings.force_shadow_redraw);
    for (const auto& batch : scene.batches) shadows.track(*batch.mesh, batch.instances);
    shadows.finishCasters();
    auto drawCasters = [&]() {
        if (shadows.reused()) return;
        rasterizer.drawShadowMesh(world.terrain().renderMesh(), world.terrainMaterial());
        scene.drawBatches(rasterizer, true);
        rasterizer.endShadow();
    };
    rasterizer.beginProfile(settings.profile);
    const float focus_distance = std::max(camera.near_plane, length(view.terrain_focus - eye));
    const float focus_visible = focus_distance * tan_half * std::max(1.0f, aspect);
    env.shadow_near_center = view.terrain_focus;
    env.shadow_near_extent = clampf(std::min(focus_distance * 0.55f + 30.0f, focus_visible * 1.2f + 4.0f), 24.0f, 200.0f);
    if (env.sun.intensity > 1e-4f && env.graphics.sun != SunShadows::Off) {
        const float distance = focus_distance;
        const float visible = focus_visible;
        result.near_extent = env.shadow_near_extent;
        result.ground_extent = clampf(visible * 1.4f, 1.0f, result.near_extent);
        result.global_shadow = rasterizer.beginShadow(env);
        if (result.global_shadow) {
            drawCasters();
            rasterizer.markPass(RenderPass::Global);
        }
        result.near_shadow = env.graphics.sun >= SunShadows::Near && rasterizer.beginNearShadow(env);
        if (result.near_shadow) {
            drawCasters();
            rasterizer.markPass(RenderPass::Near);
        }
        result.ground_shadow = env.graphics.sun == SunShadows::Ground &&
            rasterizer.beginGroundShadow(env, view.terrain_focus, result.ground_extent);
        if (result.ground_shadow) {
            drawCasters();
            rasterizer.markPass(RenderPass::Ground);
        }
    }
    for (int slot = 0; slot < env.graphics.local_shadow_limit; ++slot) {
        const int index = env.shadow_lights[slot];
        if (index < 0) continue;
        const int faces = env.lights[index].type == LightType::Point ? 6 : 1;
        int complete = 0;
        for (int face = 0; face < faces; ++face) {
            if (!rasterizer.beginLocalShadow(env, index, slot, face)) break;
            drawCasters();
            ++complete;
        }
        if (complete == faces) result.local_shadow_faces += faces;
        else env.shadow_lights[slot] = -1;
    }
    result.shadows = shadows.finish(env);
    if (result.local_shadow_faces > 0) rasterizer.markPass(RenderPass::Local);
    const Mat4 camera_view = camera.view();
    rasterizer.begin(view.frame, env, camera_view, camera.projection());
    if (!rasterizer.usingGpu()) {
        result.render_width = view.frame.width;
        result.render_height = view.frame.height;
        view.frame.exposure = 1.15f * std::exp2(env.graphics.exposure_quarters * 0.25f);
        detail_scene_renderer::fillSoftwareSky(world, view, env, camera_view, tan_half, aspect);
    }
    if (rasterizer.usingGpu() && settings.mode >= RenderMode::GlobalMap) return finish();
    Material terrain;
    terrain.use_vertex_color = true;
    terrain.ground_overlay = settings.regions;
    terrain.receive_ground_shadow = true;
    terrain.terrain_verts_x = world.terrain().vertsX();
    terrain.double_sided = false;
    terrain.slot = world.terrainMaterial();
    if (terrain.slot.material_id.empty()) terrain.slot.material_id = "builtin:terrain_default";
    terrain.terrain_blend = true;
    rasterizer.drawMesh(world.terrain().renderMesh(), terrain);
    if (settings.draw_terrain_overlay) settings.draw_terrain_overlay();
    scene.drawBatches(rasterizer, false);
    if (settings.regions) {
        Material border;
        border.use_vertex_color = true;
        border.alpha = 0.95f;
        border.depth_bias = 1.2f;
        rasterizer.drawMesh(world.regions().borderMesh(), border);
        if (world.regions().edgeMode() == RegionEdgeMode::Group) {
            Material inner;
            inner.use_vertex_color = true;
            inner.alpha = 0.88f;
            inner.depth_bias = 1.45f;
            rasterizer.drawMesh(world.regions().groupInternalBorderMesh(), inner);
        }
    }
    if (settings.draw_overlay) settings.draw_overlay();
    return finish();
}

}  // namespace core
}  // namespace cec
