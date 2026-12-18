#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

#include "editor/EditorCamera.h"
#include "render/Image.h"
#include "render/SceneRenderer.h"
#include "scene/World.h"

namespace render_check {
using namespace cec::core;
using cec::editor::EditorCamera;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Viewport {
    EditorCamera camera;
    Rasterizer rasterizer;
    FrameBuffer frame;
    RenderSettings settings;
    std::vector<unsigned char> pixels;

    void resize(int width, int height) {
        camera.setViewport(width, height);
        frame.resize(width, height);
        pixels.resize(static_cast<size_t>(width) * height * 4);
    }

    SceneRenderResult render(World& world, RenderMode mode) {
        settings.mode = mode;
        const RenderView view{camera, rasterizer, frame, camera.terrainFocus(world.terrain())};
        const auto result = SceneRenderer::render(world, view, settings);
        require(rasterizer.usingGpu(), "D3D11 unavailable or shader initialization failed");
        require(rasterizer.copyGpuCanvasTo(pixels.data(), frame.width, frame.height, 0, 0), "GPU readback failed");
        return result;
    }

    int red(int x, int y) const { return pixels[(static_cast<size_t>(y) * frame.width + x) * 4 + 2]; }

    void save(const std::string& path) const {
        require(writePngBgra(path, pixels.data(), frame.width, frame.height) == 0, "PNG write failed");
    }
};

struct Edge {
    double rms;
    double width;
};

Edge measureEdge(const Viewport& view) {
    const int cx = view.frame.width / 2;
    const int cy = view.frame.height / 2;
    const int span = view.frame.height / 24;
    constexpr int half = 110;
    constexpr int count = 2 * half + 1;
    double sy = 0, syy = 0, sxy = 0, sxx = 0, width = 0;
    for (int x = -half; x <= half; ++x) {
        auto value = [&](int y) { return view.red(cx + x, cy + y); };
        require(value(-span) > 220 && value(span) < 35, "T01: no continuous lit/shadow pair");
        auto crossing = [&](double threshold) {
            for (int y = -span; y < span; ++y) {
                const int a = value(y), b = value(y + 1);
                if (a >= threshold && b < threshold) return y + (a - threshold) / (a - b);
            }
            throw std::runtime_error("T01: missing edge crossing");
        };
        const double y = crossing(127.5);
        width += crossing(25.5) - crossing(229.5);
        sy += y;
        syy += y * y;
        sxy += x * y;
        sxx += x * x;
    }
    const double slope = sxy / sxx;
    const double variance = (syy - sy * sy / count - sxy * slope) / count;
    require(std::isfinite(variance) && std::isfinite(width), "T01: invalid samples");
    return {std::sqrt(std::max(0.0, variance) / (1.0 + slope * slope)), width / count};
}

void checkZoom(World& world, Viewport& view) {
    world.sun().direction = normalize(Vec3(0.4f, -0.32f, -1.0f));
    Actor& box = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0, 8, 0));
    box.scale() = Vec3(16);
    box.rotation().y = 0.17f;
    const Vec3 cast = world.sun().direction * (-16.0f / world.sun().direction.y);
    const Vec3 target = Vec3(cast.x, 0, cast.z) + Mat4::rotationY(box.rotation().y).transformVector(Vec3(0, 0, -8));
    view.settings.regions = false;
    double peak = 0, widest = 0;
    for (int scale : {1, 2}) {
        view.resize(960 * scale, 540 * scale);
        for (float pitch : {0.10f, 0.34f, 0.80f, 1.30f}) {
            view.camera.pitch = pitch;
            view.camera.yaw = 0.31f;
            view.camera.focus(target, 305.0f);
            float previous = 305.0f;
            float extent = 1000.0f;
            for (float range : {26.0f, 12.0f, 6.0f, 3.0f, 1.5f}) {
                view.camera.advance((previous - range) / (305.0f * 0.08f));
                previous = range;
                const auto result = view.render(world, RenderMode::SunVisibility);
                require(result.global_shadow && result.near_shadow && result.ground_shadow, "T01: missing cascade");
                require(result.ground_extent < extent, "T01: ground cascade did not follow wheel zoom");
                extent = result.ground_extent;
                const auto edge = measureEdge(view);
                peak = std::max(peak, edge.rms);
                widest = std::max(widest, edge.width);
                if (edge.rms > 0.25 || edge.width > 6.0) {
                    std::printf("T01: %dx%d pitch=%.2f distance=%.2f rms=%.3f width=%.2f\n",
                                view.frame.width, view.frame.height, pitch, range, edge.rms, edge.width);
                    throw std::runtime_error("T01: aliasing or excessive blur");
                }
            }
        }
    }
    std::printf("T01: 40 wheel views, max RMS %.3f px, max transition %.2f px\n", peak, widest);
    world.removeActor(box.id());
}

void checkReceivers(World& world, Viewport& view) {
    view.resize(960, 540);
    view.camera.yaw = 0;
    view.camera.pitch = 0.16f;
    view.camera.focus(Vec3(0, 2.4f, 0), 10.0f);
    world.sun().direction = normalize(Vec3(1, -0.30f, -0.09f));
    auto& wall = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0, 2.5f, -0.5f));
    wall.scale() = Vec3(14, 5, 1);
    auto& front = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(-3, 2, 0.33f));
    front.scale() = Vec3(0.8f, 4, 0.66f);
    view.render(world, RenderMode::SunVisibility);
    for (int x = 360; x < 535; ++x) require(view.red(x, 300) < 20, "T02: gap in wall shadow");
    front.position().y += 7;
    view.render(world, RenderMode::SunVisibility);
    require(view.red(480, 300) > 220, "T02: stale wall shadow");
    world.removeActor(front.id());
    world.removeActor(wall.id());
    world.sun().direction = normalize(Vec3(0.78f, -0.52f, -0.46f));
    view.camera.focus(Vec3(0, 3, 0), 9.0f);
    view.camera.pitch = 0.055f;
    auto& cylinder = world.spawnPrimitive(PrimitiveKind::Cylinder, Vec3(0, 3, 0));
    cylinder.scale() = Vec3(5, 6, 5);
    cylinder.color() = Vec3(0.65f);
    for (int i = 0; i < 8; ++i) {
        cylinder.rotation().y = i * (2.0f * kPi / (64 * 8));
        view.render(world, RenderMode::Lit);
        require(view.red(500, 270) > view.red(615, 270) + 25, "T02: no cylinder terminator");
        for (int x = 515; x < 625; ++x) {
            const int diff = view.red(x, 270) - view.red(x - 1, 270);
            require(diff >= -10 && diff <= 3, "T02: discontinuous cylinder lighting");
        }
    }
    std::puts("T02: wall occlusion, moved caster and cylinder rotations passed");
}

void checkCascades(World& world, Viewport& view) {
    auto& terrain = world.terrain();
    for (int z = 0; z < terrain.vertsZ(); ++z) {
        for (int x = 0; x < terrain.vertsX(); ++x) {
            const float offset = x * terrain.cellSize() - terrain.sizeX() * 0.5f;
            terrain.setHeightAt(x, z, 0.08f * std::max(0.0f, offset));
        }
    }
    view.camera.pitch = 0.8f;
    view.camera.focus(Vec3(10, 0.8f, 0), 6);
    view.render(world, RenderMode::Cascades);
    const size_t center = (270 * 960 + 480) * 4;
    require(view.pixels[center] > 220, "T03: ground map disabled with region overlay off");
    Vec3 direction = world.sun().direction;
    world.sun().direction = normalize(Vec3(1, -0.01f, 0));
    const auto fallback = view.render(world, RenderMode::Cascades);
    require(!fallback.ground_shadow && fallback.near_shadow && view.pixels[center + 1] > 220,
            "T03: grazing sun did not fall back to near cascade");
    world.sun().enabled = false;
    const auto off = view.render(world, RenderMode::Cascades);
    require(!off.global_shadow && !off.near_shadow && !off.ground_shadow && view.red(480, 270) == 0 &&
            view.pixels[center] == 0 && view.pixels[center + 1] == 0, "T03: stale sun map");
    world.sun().enabled = true;
    world.sun().direction = direction;
    std::puts("T03: slope, ground fallback and disabled sun passed");
}

void checkLights(World& world, Viewport& view) {
    auto& wall = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0, 3, -4));
    wall.scale() = Vec3(20, 6, 1);
    auto& cube = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(-4, 3, 2));
    cube.scale() = Vec3(2, 6, 2);
    cube.rotation().y = 0.17f;
    view.camera.focus(Vec3(0, 2, 0), 16);
    for (int i = 0; i < 5; ++i) {
        auto& light = world.addLight(i == 0 ? LightType::Point : LightType::Spot, Vec3(i * 2.0f - 4, 9, 2));
        light.direction = normalize(Vec3(0.1f, -1, -0.2f));
    }
    view.settings.debug_light = 0;
    for (int mode = 0; mode < static_cast<int>(RenderMode::Count); ++mode) {
        const auto result = view.render(world, static_cast<RenderMode>(mode));
        require(result.local_shadow_faces == 9, "T04: expected one point and three spot shadows");
        bool visible = false;
        for (size_t i = 0; i < view.pixels.size(); i += 4) {
            if (view.pixels[i] || view.pixels[i + 1] || view.pixels[i + 2]) { visible = true; break; }
        }
        require(visible, "T04: empty diagnostic output");
    }
    view.settings.debug_light = 4;
    view.render(world, RenderMode::LocalMap);
    require(view.red(480, 270) == 0, "T04: unassigned light sampled another slot");
    std::swap(world.lights().front(), world.lights().back());
    world.lights()[0].position.x += 1;
    world.lights()[0].intensity *= 2;
    view.settings.debug_light = 0;
    require(view.render(world, RenderMode::LocalMap).local_shadow_faces == 4, "T04: slot remap failed");
    std::puts("T04: all modes, current first-four budget and remap passed");
}

void checkViews(World& world, Viewport& editor) {
    Viewport play;
    play.camera = editor.camera;
    play.resize(960, 540);
    play.settings.regions = editor.settings.regions;
    editor.settings.profile = true;
    bool timed = false;
    for (int i = 0; i < 10; ++i) {
        const auto result = editor.render(world, RenderMode::Lit);
        const auto& stats = result.profile;
        require(stats.draws > 0 && stats.triangles > 0 && stats.readback_bytes == 960 * 540 * 4,
                "T05: missing frame stats");
        if (stats.gpu_ms >= 0) {
            double total = 0;
            for (double time : stats.pass_ms) total += time;
            require(std::isfinite(total) && std::fabs(total - stats.gpu_ms) < 0.001, "T05: inconsistent GPU timing");
            timed = true;
        }
    }
    std::printf("GPU timestamps: %s\n", timed ? "valid" : "unavailable");
    for (RenderMode mode : {RenderMode::Lit, RenderMode::SunVisibility, RenderMode::Cascades}) {
        editor.render(world, mode);
        const auto other = play.render(world, mode);
        require(!other.profile.frame && editor.pixels == play.pixels, "T05: view or profile contamination");
        play.resize(640, 360);
        play.render(world, RenderMode::WorldNormal);
        play.resize(960, 540);
        play.render(world, mode);
        require(editor.pixels == play.pixels, "T05: resize changed output");
    }
    editor.settings.profile = false;
    require(editor.render(world, RenderMode::Lit).profile.frame == 0, "T05: disabled profiling still active");
    std::puts("T05: two independent viewports and resize passed");
}

}  // namespace render_check

int main(int argc, char** argv) {
    using namespace render_check;
    Viewport view;
    try {
        World world;
        require(world.init(128, 128, 4.0f) == 0, "world init failed");
        world.terrain().reset(0);
        world.sun().enabled = true;
        checkZoom(world, view);
        checkReceivers(world, view);
        checkCascades(world, view);
        checkLights(world, view);
        checkViews(world, view);
        if (argc == 2 && std::string(argv[1]) == "--capture") {
            view.save("render_lit.png");
            view.render(world, RenderMode::Cascades);
            view.save("render_cascades.png");
            view.render(world, RenderMode::SunVisibility);
            view.save("render_shadow.png");
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Render check failed: %s\n", error.what());
        return 1;
    }
    return 0;
}
