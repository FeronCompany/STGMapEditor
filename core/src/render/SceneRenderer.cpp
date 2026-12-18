#include "render/SceneRenderer.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

#include "scene/World.h"

namespace cec {
namespace core {
namespace detail_scene_renderer {

struct RenderScene {
    std::array<std::vector<MeshInstance>, static_cast<size_t>(PrimitiveKind::Count)> batches;

    void collect(const World& world, const RenderSettings& settings, SceneRenderResult& result) {
        for (const auto& actor : world.actors()) {
            if (!actor) continue;
            const auto* component = actor->getComponent<StaticMeshComponent>();
            if (!component) continue;
            const size_t kind = static_cast<size_t>(component->mesh());
            if (kind >= batches.size()) continue;
            MeshInstance& instance = batches[kind].emplace_back();
            instance.position = actor->position();
            instance.rotation = actor->rotation();
            instance.scale = actor->scale();
            instance.albedo = decodeColor(actor->color());
            if (settings.style_instance) settings.style_instance(*actor, instance);
            ++result.instances;
        }
    }

    void drawBatches(const World& world, Rasterizer& rasterizer, bool shadow) const {
        for (size_t kind = 0; kind < batches.size(); ++kind) {
            if (batches[kind].empty()) continue;
            const Mesh& mesh = world.primitive(static_cast<PrimitiveKind>(kind));
            if (shadow) rasterizer.drawShadowInstancedMesh(mesh, batches[kind]);
            else rasterizer.drawInstancedMesh(mesh, batches[kind]);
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
                           tan_half, aspect);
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
    const auto start = std::chrono::steady_clock::now();
    auto finish = [&]() {
        rasterizer.end();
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
    world.regions().rebuildIfDirty(world.terrain());
    ShadeEnv env = world.makeShadeEnv(eye);
    env.mode = settings.mode;
    env.debug_light = settings.debug_light;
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
    scene.collect(world, settings, result);
    auto drawCasters = [&]() {
        rasterizer.drawShadowMesh(world.terrain().renderMesh());
        scene.drawBatches(world, rasterizer, true);
        rasterizer.endShadow();
    };
    rasterizer.beginProfile(settings.profile);
    if (env.sun.intensity > 1e-4f) {
        const float distance = std::max(camera.near_plane, length(view.terrain_focus - eye));
        const float visible = distance * tan_half * std::max(1.0f, aspect);
        env.shadow_near_center = view.terrain_focus;
        env.shadow_near_extent = clampf(std::min(distance * 0.55f + 30.0f, visible * 1.2f + 4.0f), 24.0f, 200.0f);
        result.near_extent = env.shadow_near_extent;
        result.ground_extent = clampf(visible * 1.4f, 1.0f, result.near_extent);
        result.global_shadow = rasterizer.beginShadow(env);
        if (result.global_shadow) {
            drawCasters();
            rasterizer.markPass(RenderPass::Global);
        }
        result.near_shadow = rasterizer.beginNearShadow(env);
        if (result.near_shadow) {
            drawCasters();
            rasterizer.markPass(RenderPass::Near);
        }
        result.ground_shadow = rasterizer.beginGroundShadow(env, view.terrain_focus, result.ground_extent);
        if (result.ground_shadow) {
            drawCasters();
            rasterizer.markPass(RenderPass::Ground);
        }
    }
    const int slots = std::min(kLocalShadowSlots, static_cast<int>(env.lights.size()));
    for (int slot = 0; slot < slots; ++slot) {
        const int faces = env.lights[slot].type == LightType::Point ? 6 : 1;
        for (int face = 0; face < faces; ++face) {
            if (!rasterizer.beginLocalShadow(env, slot, slot, face)) continue;
            drawCasters();
            ++result.local_shadow_faces;
        }
    }

    if (result.local_shadow_faces > 0) rasterizer.markPass(RenderPass::Local);
    const Mat4 camera_view = camera.view();
    rasterizer.begin(view.frame, env, camera_view, camera.projection());
    if (!rasterizer.usingGpu()) {
        detail_scene_renderer::fillSoftwareSky(world, view, env, camera_view, tan_half, aspect);
    }
    if (rasterizer.usingGpu() && settings.mode >= RenderMode::GlobalMap) return finish();
    Material terrain;
    terrain.use_vertex_color = true;
    terrain.ground_overlay = settings.regions;
    terrain.receive_ground_shadow = true;
    terrain.double_sided = false;
    rasterizer.drawMesh(world.terrain().renderMesh(), terrain);
    if (settings.draw_terrain_overlay) settings.draw_terrain_overlay();
    scene.drawBatches(world, rasterizer, false);
    if (settings.regions) {
        Material border;
        border.use_vertex_color = true;
        border.alpha = 0.95f;
        border.depth_bias = 1.2f;
        rasterizer.drawMesh(world.regions().borderMesh(), border);
    }
    if (settings.draw_overlay) settings.draw_overlay();
    return finish();
}

}  // namespace core
}  // namespace cec
