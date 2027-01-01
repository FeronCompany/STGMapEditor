#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <cstdint>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "editor/EditorCamera.h"
#include "platform/Window.h"
#include "render/Image.h"
#include "render/MaterialLibrary.h"
#include "render/SceneRenderer.h"
#include "render/Lighting.h"
#include "scene/MaterialSlot.h"
#include "scene/World.h"
#include "ui/UiRenderer.h"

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
    auto& material = cylinder.getComponent<StaticMeshComponent>()->material;
    const auto original = material;
    for (bool pbr : {false, true}) {
        if (pbr) material.material_id = "builtin:default";
        for (int i = 0; i < 8; ++i) {
            cylinder.rotation().y = i * (2.0f * kPi / (64 * 8));
            view.render(world, RenderMode::Lit);
            require(view.red(500, 270) > view.red(615, 270) + 25, "T02: no cylinder terminator");
            for (int x = 515; x < 625; ++x) {
                const int diff = view.red(x, 270) - view.red(x - 1, 270);
                require(diff >= -10 && diff <= 3, "T02: discontinuous cylinder lighting");
            }
        }
    }
    material = original;
    std::puts("T02: wall occlusion, moved caster and classic/PBR cylinder rotations passed");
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
        light.intensity = i == 0 ? 12.0f : i == 4 ? 0.2f : 2.0f;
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
    auto& lights = world.lights();
    lights[4].intensity = 16;
    const auto promoted = view.render(world, RenderMode::LocalMap);
    const int slot = promoted.shadows.debug_slot;
    require(slot >= 0 && promoted.shadows.slotFor(4) == slot, "T04: important fifth light rejected");
    const auto depth = view.pixels;
    std::swap(lights.front(), lights.back());
    view.settings.debug_light = 0;
    const auto reordered = view.render(world, RenderMode::LocalMap);
    require(reordered.shadows.debug_slot == slot && view.pixels == depth, "T04: slot changed after reorder");
    lights[4].cast_shadows = false;
    require(view.render(world, RenderMode::LocalMap).local_shadow_faces == 4, "T04: disabled point still assigned");
    lights[4].cast_shadows = true;
    lights[4].intensity = 0.1f;
    lights[0].position.x += 1;
    require(view.render(world, RenderMode::LocalMap).local_shadow_faces == 4, "T04: low contribution point not evicted");
    std::puts("T04: all modes, fifth light promotion, slot stability, disable and eviction passed");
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

void checkCache(World& world, Viewport& view) {
    auto draw = [&]() { return view.render(world, RenderMode::Lit); };
    auto compare = [&]() {
        const auto cached = view.pixels;
        view.settings.force_shadow_redraw = true;
        const auto redraw = draw();
        view.settings.force_shadow_redraw = false;
        require(redraw.shadows.forced == redraw.shadows.redrawn && !redraw.shadows.reused && view.pixels == cached,
                "cached shadows differ from forced redraw");
    };
    draw();
    const auto idle = draw();
    const int total = idle.global_shadow + idle.near_shadow + idle.ground_shadow + idle.local_shadow_faces;
    require(total == 7 && idle.shadows.reused == total && idle.shadows.redrawn == 0, "idle shadows redrawn");
    compare();
    auto& lamp = world.lights()[0];
    const Vec3 saved = lamp.position;
    lamp.position.x += 0.75f;
    const auto moved = draw();
    require(moved.shadows.redrawn == 1 && moved.shadows.projection == 1, "single spot should redraw one layer");
    compare();
    lamp.position = saved;
    draw();
    auto& actor = *world.actors().back();
    const auto color = actor.color();
    actor.setColor(Vec3(0.81f, 0.26f, 0.41f));
    require(draw().shadows.redrawn == 0, "opaque albedo invalidated shadows");
    actor.setColor(color);
    const Vec3 pos = actor.position();
    actor.position().x += 67.0f;
    require(draw().shadows.geometry > 0, "caster movement missed");
    compare();
    actor.position() = pos;
    draw();
    compare();
    auto& terrain = world.terrain();
    const float height = terrain.heightAt(64, 64);
    terrain.setHeightAt(64, 64, height + 0.75f);
    require(draw().shadows.terrain > 0, "terrain edit missed");
    compare();
    terrain.setHeightAt(64, 64, height);
    draw();
    const auto sun = world.sun().direction;
    world.sun().direction = normalize(Vec3(0.47f, -0.5f, 0.23f));
    require(draw().shadows.redrawn == 3, "sun rotation invalidated local lights");
    compare();
    world.sun().direction = sun;
    draw();
    const auto camera = view.camera;
    view.camera.target.x += 2.0f;
    const auto pan = draw();
    require(pan.shadows.redrawn > 0 && pan.shadows.redrawn <= 2, "camera invalidated fixed lights");
    compare();
    view.camera = camera;
    draw();
    std::printf("Cache: %d idle hits, zero redraws; spot, sun, camera, geometry, terrain and forced comparison passed\n", total);
}

void checkGraphics(World& world, Viewport& view) {
    auto& g = view.settings.graphics;
    const auto map = world.saveSceneToString();
    g.fps_limit = 144;
    g.vsync = false;
    g.exposure_quarters = -2;
    for (auto level : {GraphicsPreset::Low, GraphicsPreset::Medium, GraphicsPreset::High, GraphicsPreset::Ultra}) {
        g.applyPreset(level);
        require(g.preset() == level && !g.vsync && g.fps_limit == 144 && g.exposure_quarters == -2,
                "preset changed display preferences");
        const auto result = view.render(world, RenderMode::Lit);
        require(result.render_width == (view.frame.width * g.scale_percent + 50) / 100 &&
                result.render_height == (view.frame.height * g.scale_percent + 50) / 100, "wrong render scale");
        require(result.global_shadow && result.near_shadow == (g.sun >= SunShadows::Near) &&
                result.ground_shadow == (g.sun == SunShadows::Ground), "wrong sun layers");
        require(result.local_shadow_faces == g.local_shadow_limit, "local light limit not applied");
    }
    g.scale_percent = 85;
    g.sun = SunShadows::Off;
    g.local_shadow_limit = 0;
    g.aa = AntiAliasing::Off;
    require(g.preset() == GraphicsPreset::Custom, "custom preset not detected");
    const auto off = view.render(world, RenderMode::Lit);
    require(off.effective.aa == AntiAliasing::Off && !off.global_shadow && !off.near_shadow && !off.ground_shadow &&
            !off.local_shadow_faces, "disabled shadows or AA still active");
    const auto without_aa = view.pixels;
    g.aa = AntiAliasing::Fxaa;
    require(view.render(world, RenderMode::Lit).effective.aa == AntiAliasing::Fxaa && without_aa != view.pixels,
            "FXAA did not change pixels at constant size");
    const auto dark = view.pixels;
    g.exposure_quarters = 4;
    view.render(world, RenderMode::Lit);
    require(dark != view.pixels, "exposure not applied");
    require(GraphicsSettings::supportedAA(AntiAliasing::Msaa4, true, false) == AntiAliasing::Msaa2 &&
            GraphicsSettings::supportedAA(AntiAliasing::Msaa4, false, false) == AntiAliasing::Fxaa,
            "invalid hardware fallback");
    GraphicsSettings restored;
    std::istringstream input(g.serialize());
    std::string key, value;
    while (input >> key >> value) require(restored.readOption(key, value), "invalid serialized option");
    require(!restored.readOption("graphics.scale_percent", "101bad") && !restored.readOption("graphics.sun", "9") &&
            !restored.readOption("graphics.local_shadows", "5") && restored.serialize() == g.serialize(),
            "graphics settings did not round trip");
    require(map == world.saveSceneToString(), "graphics changed the map");
    g = GraphicsSettings{};
    view.render(world, RenderMode::Lit);
    std::puts("Graphics: presets, scale, AA, exposure, shadows, fallback, persistence and map isolation passed");
}

void checkPresentation(World& world, Viewport& view) {
    Win32Window window;
    require(window.init("Render check", 640, 400) == 0 && window.backbufferView(), "DXGI not available");
    window.setVSync(false);
    UiRenderer ui;
    require(ui.init(window.d3dDevice(), window.d3dContext()), "GPU UI unavailable");
    window.setUiOverlay(&ui);
    view.resize(480, 270);
    view.settings.graphics.applyPreset(GraphicsPreset::Low);
    view.settings.profile = true;
    view.settings.mode = RenderMode::Lit;
    InputState input;
    for (int i = 0; i < 306; ++i) {
        require(window.pump(&input), "window closed");
        const RenderView target{view.camera, view.rasterizer, view.frame, view.camera.terrainFocus(world.terrain()),
                                {window.backbufferView(), 40, 40}};
        const auto result = SceneRenderer::render(world, target, view.settings);
        require(result.direct && result.profile.readback_bytes == 0 && result.render_width == 360,
                "presentation still copies scene to CPU");
        ui.begin(window.width(), window.height());
        ui.fillRect(2, 2, 24, 24, 0xffff0000u);
        require(window.present(true, i == 305), "presentation/capture failed");
    }
    const auto* surface = window.surface();
    require(surface[(8 * window.width() + 8) * 4 + 2] > 240, "capture missing UI");
    const auto pixel = (175 * window.width() + 280) * 4;
    require(surface[pixel] || surface[pixel + 1] || surface[pixel + 2], "capture missing scene");
    // 两个交换链交替使用同一即时上下文，预览关开后不得污染主画布或复用旧 RTV。
    Viewport preview;
    preview.resize(view.frame.width, view.frame.height);
    preview.camera = view.camera;
    preview.settings = view.settings;
    for (int session = 0; session < 2; ++session) {
        Win32Window second;
        require(second.init("Preview check", 640, 400, window.d3dDevice()) == 0 && second.backbufferView(),
                "preview swap chain unavailable");
        require(second.d3dDevice() == window.d3dDevice() && second.d3dContext() == window.d3dContext(),
                "preview did not reuse the graphics device");
        second.setVSync(false);
        for (auto level : {GraphicsPreset::Low, GraphicsPreset::High}) {
            auto draw = [&](Viewport& port, Win32Window& dest) {
                port.settings.graphics.applyPreset(level);
                const RenderView target{port.camera, port.rasterizer, port.frame, port.camera.terrainFocus(world.terrain()),
                                        {dest.backbufferView(), 40, 40}};
                const auto result = SceneRenderer::render(world, target, port.settings);
                require(result.direct && dest.present(true, true), "shared-device frame failed");
            };
            draw(preview, second);
            draw(view, window);
            for (int y = 40; y < 310; ++y) {
                const auto* a = window.surface() + (y * window.width() + 40) * 4;
                const auto* b = second.surface() + (y * second.width() + 40) * 4;
                require(std::equal(a, a + view.frame.width * 4, b), "shared-device scene mismatch");
            }
        }
        second.destroy();
    }
    std::puts("Presentation: two shared-device preview sessions, low/high pixel comparison passed");
    window.setUiOverlay(nullptr);
    ui.shutdown();
    window.destroy();
    view.settings.profile = false;
    view.render(world, RenderMode::Lit);
    std::puts("Presentation: 300 steady direct frames, zero scene readback, GPU UI capture and offscreen return passed");
}

void checkSelection(World& world, Viewport& view) {
    const auto saved_lights = world.lights();
    const auto old_settings = view.settings;
    auto& lights = world.lights();
    lights.clear();
    for (int i = 0; i < 5; ++i) {
        auto& light = world.addLight(LightType::Spot, Vec3(0, 12, 0));
        light.direction = normalize(Vec3(0.1f, -1, 0));
        light.intensity = 2;
    }
    view.settings.debug_light = 4;
    auto draw = [&]() { return view.render(world, RenderMode::Lit); };
    const auto initial = draw();
    require(initial.shadows.debug_selection == ShadowSelection::Budget, "equal score tie was not stable");
    for (int i = 0; i < 8; ++i) {
        lights[4].intensity = i % 2 ? 1.98f : 2.2f;
        const auto stable = draw();
        require(stable.shadows.debug_slot == -1 && stable.shadows.redrawn == 0, "near tie caused slot churn");
    }
    lights[4].shadow_priority = 2;
    const auto promoted = draw();
    require(promoted.shadows.debug_slot >= 0 && promoted.shadows.reassigned == 1,
            "priority did not move the fifth light into the budget");
    lights[4].position = Vec3(0, 0, 50000);
    require(draw().shadows.debug_selection == ShadowSelection::Invisible, "offscreen light still assigned");
    lights[4].position = Vec3(0, 12, 0);
    lights[4].cast_shadows = false;
    require(draw().shadows.debug_selection == ShadowSelection::Disabled, "disabled light selected");
    const auto lit = view.pixels;
    lights[4].intensity = 0;
    draw();
    require(lit != view.pixels, "unassigned light lost direct illumination");
    lights = saved_lights;
    view.settings = old_settings;
    draw();
    std::puts("Selection: stable ties, priority, visibility, disabled and direct-only lights passed");
}

void checkSceneSwitch(World& world, Viewport& view) {
    const auto original = world.saveSceneToString();
    World next;
    require(next.init(128, 128, 4.0f) == 0, "second scene init failed");
    next.terrain().reset(1.0f);
    next.sun().enabled = true;
    next.spawnPrimitive(PrimitiveKind::Cube, Vec3(0, 4, 0)).scale() = Vec3(6);
    const auto other = next.saveSceneToString();
    for (const auto* text : {&other, &original}) {
        require(world.loadSceneFromString(*text) == 0, "scene replacement failed");
        const auto result = view.render(world, RenderMode::Lit);
        require(!result.shadows.reused && result.shadows.cold > 0, "previous scene depth was reused");
        const auto cold = view.pixels;
        const auto warm = view.render(world, RenderMode::Lit);
        require(!warm.shadows.redrawn && cold == view.pixels, "new scene did not converge");
        Viewport reference;
        reference.camera = view.camera;
        reference.settings = view.settings;
        reference.resize(view.frame.width, view.frame.height);
        reference.render(world, RenderMode::Lit);
        require(reference.pixels == view.pixels, "scene switch differs from fresh viewport");
    }
    std::puts("Scene switch: two in-place loads match freshly created viewports");
}

void checkShaderReload(World& world, Viewport& view, const char* source, const char* invalid) {
    view.resize(640, 360);
    view.camera.focus(Vec3(0, 2, 0), 16);
    world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0, 2, 0)).scale() = Vec3(4);
    view.render(world, RenderMode::Lit);
    const auto original = view.pixels;
    require(view.rasterizer.reloadSceneShaders(source), "valid shader reload failed");
    const auto valid = view.render(world, RenderMode::Lit);
    require(view.pixels == original && valid.shadows.cold > 0, "valid reload changed output or kept old depth");
    require(!view.rasterizer.reloadSceneShaders(invalid), "invalid shader accepted");
    const auto retained = view.render(world, RenderMode::Lit);
    require(view.pixels == original && retained.shadows.reused > 0 && retained.shadows.redrawn == 0,
            "failed reload invalidated the working pipeline");
    require(view.rasterizer.reloadSceneShaders({}), "embedded shader restore failed");
    view.render(world, RenderMode::Lit);
    require(view.pixels == original, "embedded shader restore changed pixels");
    std::puts("Shaders: source reload, invalid candidate rollback and embedded restore passed");
}

void checkAdvanced() {
    World world;
    require(world.init(64, 64, 4.0f) == 0, "advanced: world init");
    world.terrain().reset(0.0f);
    world.sun().enabled = true;
    world.sun().direction = normalize(Vec3(-0.4f, -0.8f, -0.5f));
    world.sun().intensity = 1.6f;
    world.sky().enabled = true;
    world.sky().independent = true;
    world.sky().skylight = 1.2f;
    Actor& box = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0, 2, 0));
    box.scale() = Vec3(4);
    Actor& wall = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(5, 3, 0));
    wall.scale() = Vec3(1, 6, 8);
    auto* component = box.getComponent<StaticMeshComponent>();
    require(component != nullptr, "advanced: missing mesh component");
    component->surface.pbr = true;
    component->surface.roughness = 0.45f;
    Viewport view;
    view.resize(480, 270);
    view.settings.regions = false;
    view.camera.focus(Vec3(0, 2, 0), 14);
    auto& g = view.settings.graphics;
    g.aa = AntiAliasing::Off;
    g.sun = SunShadows::Global;
    g.local_shadow_limit = 0;
    g.hdr = true;
    g.ao = Occlusion::Off;
    const auto base = view.render(world, RenderMode::Lit);
    require(base.effective.hdr && view.rasterizer.usingGpu(), "advanced: HDR path unavailable");
    component->surface.emission = 20.0f;
    view.render(world, RenderMode::Lit);
    const auto color = view.pixels;
    view.settings.effect_view = 3;
    view.render(world, RenderMode::Lit);
    int peak = 0;
    for (int i = 2; i + 3 < static_cast<int>(view.pixels.size()); i += 4) peak = std::max(peak, int(view.pixels[i]));
    require(peak > 150, "advanced: linear HDR debug did not expose values above one");
    view.settings.effect_view = 0;
    component->surface.emission = 0.0f;
    component->surface.roughness = 0.9f;
    view.render(world, RenderMode::Lit);
    require(view.pixels != color, "advanced: roughness had no effect");
    component->surface.roughness = 0.12f;
    component->surface.metallic = 1.0f;
    view.render(world, RenderMode::Lit);
    const auto metal = view.pixels;
    component->surface.metallic = 0.0f;
    view.render(world, RenderMode::Lit);
    require(metal != view.pixels, "advanced: metallic had no effect");
    component->surface.metallic = 0.0f;
    component->surface.roughness = 0.45f;
    view.render(world, RenderMode::Lit);
    const auto noAo = view.pixels;
    g.ao = Occlusion::Gtao;
    view.render(world, RenderMode::Lit);
    require(view.pixels != noAo, "advanced: AO had no effect");
    g.ao = Occlusion::Off;
    g.contact_shadows = true;
    view.render(world, RenderMode::Lit);
    require(view.pixels != noAo, "advanced: contact shadow had no effect");
    g.contact_shadows = false;
    g.soft_shadows = true;
    world.sun().angular_diameter = 20.0f;
    view.render(world, RenderMode::Lit);
    const auto soft = view.pixels;
    g.soft_shadows = false;
    view.render(world, RenderMode::Lit);
    require(soft != view.pixels, "advanced: PCSS had no effect");
    g.aa = AntiAliasing::Taa;
    view.render(world, RenderMode::Lit);
    view.render(world, RenderMode::Lit);
    g.aa = AntiAliasing::Off;
    view.render(world, RenderMode::Lit);
    require(view.pixels.size() == color.size(), "advanced: TAA resize failure");
    g.bloom = true;
    component->surface.emission = 4.0f;
    view.render(world, RenderMode::Lit);
    const auto bloom = view.pixels;
    g.bloom = false;
    view.render(world, RenderMode::Lit);
    require(bloom != view.pixels, "advanced: bloom had no effect");
    g.white_balance = 3200;
    view.render(world, RenderMode::Lit);
    const auto warm = view.pixels;
    g.white_balance = 9000;
    view.render(world, RenderMode::Lit);
    require(warm != view.pixels, "advanced: white balance had no effect");
    g.white_balance = 6500;
    component->surface.emission = 0.0f;
    component->surface.color_map = "missing.png";
    world.asset_root = "does-not-exist";
    view.render(world, RenderMode::Lit);
    bool fallbackVisible = false;
    for (const auto value : view.pixels) fallbackVisible |= value > 0;
    require(fallbackVisible, "advanced: missing texture broke fallback");

    // 地形高度之外，物理灯、天空光和相机与环境贴图旋转参数也属于场景。
    auto& lights = world.lights();
    lights.clear();
    auto& light = world.addLight(LightType::Point, Vec3(0, 6, 0));
    light.physical = true;
    light.candela = 400.0f;
    light.radius = 60.0f;
    light.source_radius = 0.1f;
    light.kelvin = 2700.0f;
    const auto env = world.makeShadeEnv(Vec3(0, 1, 0));
    require(std::fabs(env.lights[0].intensity - 400.0f) < 1e-3f, "advanced: physical light intensity");
    const float at5 = physicalIlluminance(400, 5, 60, 0.1f);
    const float at10 = physicalIlluminance(400, 10, 60, 0.1f);
    require(std::fabs(at5 / at10 - 4.0f) < 0.01f, "advanced: inverse square response");
    require(temperatureTint(2700).x > temperatureTint(2700).z, "advanced: warm temperature");
    sun_physical:
    world.sun().physical = true; world.sun().lux = 25000; world.sun().kelvin = 5600; world.sun().angular_diameter = 0.8f;
    world.sky().independent = true; world.sky().skylight = 2.0f; world.sun().enabled = false;
    const auto skyOnly = world.makeShadeEnv(Vec3());
    require(maxComponent(skyOnly.ambient_sky) > 0.01f, "advanced: independent skylight unavailable");
    g.hdr = false;
    const auto saved = world.saveSceneToString();
    World loaded;
    require(loaded.init(16, 16, 1.0f) == 0, "advanced: second world init");
    require(loaded.loadSceneFromString(saved) == 0, "advanced: v14 scene load failed");
    const auto* loadedComp = loaded.actors().front()->getComponent<StaticMeshComponent>();
    require(loaded.sun().physical && std::fabs(loaded.sun().lux - 25000) < 0.01f &&
            std::fabs(loaded.sun().angular_diameter - 0.8f) < 0.01f && loaded.sky().independent &&
            std::fabs(loaded.sky().skylight - 2.0f) < 0.01f && loaded.lights().front().physical &&
            loadedComp && loadedComp->surface.pbr && loadedComp->surface.color_map == "missing.png",
            "advanced: v14 lighting/material round trip failed");

    // 静态探针：完整烘焙、取消、版本失效、序列化后重定位、局部重建。
    world.probes.begin(world, Vec3(0, 2, 0), 18.0f);
    require(world.probes.baking, "probe: did not begin");
    for (int i = 0; i < 300 && world.probes.baking; ++i) world.probes.advance(world, 16);
    require(world.probes.valid() && !world.probes.baking, "probe: baking did not finish");
    float energy = 0;
    for (const auto& p : world.probes.data) energy += p.diffuse.x + p.diffuse.y + p.diffuse.z;
    require(energy > 0, "probe: no captured radiance");
    const auto probeText = world.saveSceneToString();
    World restored;
    restored.init(16, 16, 1.0f);
    require(restored.loadSceneFromString(probeText) == 0 && restored.probes.valid(), "probe: save round trip");
    restored.actors().front()->setColor(Vec3(0.9f, 0.1f, 0.1f));
    restored.probes.validate(restored);
    require(restored.probes.stale, "probe: static change was not marked stale");
    require(restored.makeShadeEnv(Vec3()).probes == nullptr, "probe: stale volume still used");
    restored.probes.begin(restored, Vec3(0, 2, 0), 18.0f);
    restored.probes.cancel();
    require(!restored.probes.baking, "probe: cancel failed");
    world.probes.begin(world, Vec3(0, 2, 0), 18.0f);
    for (int i = 0; i < 300 && world.probes.baking; ++i) world.probes.advance(world, 16);
    world.probes.begin(world, Vec3(0, 2, 0), 9.0f, true);
    for (int i = 0; i < 300 && world.probes.baking; ++i) world.probes.advance(world, 16);
    require(world.probes.valid(), "probe: local rebuild failed");
    std::puts("Advanced: HDR/PBR, physical lights, independent sky, AO/contact/PCSS/TAA/Bloom, v14 maps and probes passed");
}

void checkMaterialShadows(MaterialLibrary& library) {
    MaterialAsset mask = createDefaultMaterial("project:Mask", "Mask");
    mask.blend = MaterialBlend::Cutout;
    mask.graph.nodes.push_back({5, "param_float", 0, 0, "cutoff", Vec4(0.5f, 0, 0, 0)});
    mask.graph.nodes.push_back({6, "actor_color"});
    mask.graph.links.push_back({6, 0, 100, 6});
    require(library.saveProjectMaterial(mask, library.resourceDir()) == 0, "shadow: save mask");
    MaterialAsset receiver = createDefaultMaterial("project:Receiver", "Receiver");
    receiver.graph.nodes.push_back({5, "param_color", 0, 0, "normal", Vec4(0, 0, 1, 0)});
    receiver.graph.links.push_back({5, 0, 100, 5});
    require(library.saveProjectMaterial(receiver, library.resourceDir()) == 0, "shadow: save receiver");

    World world;
    require(world.init(32, 32, 1.0f) == 0, "shadow: world init");
    world.terrain().reset(0);
    world.asset_root = library.resourceDir();
    Viewport view;
    view.resize(640, 360);
    view.settings.regions = false;
    view.settings.materials = &library;
    view.settings.graphics.aa = AntiAliasing::Off;
    view.settings.debug_light = 0;
    view.camera.yaw = 0;
    auto& box = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(-1, 1, 0));
    auto& caster = box.getComponent<StaticMeshComponent>()->material;
    caster.material_id = mask.id;
    auto& light = world.addLight(LightType::Point, Vec3(-8, 8, 0));
    light.radius = 40;
    light.intensity = 4;
    light.cone_angle = 80;
    light.source_radius = 0.5f;
    for (bool wall : {false, true}) {
        const Vec3 target = wall ? Vec3(0, 2, 0) : Vec3(0);
        MaterialSlot* surface = &world.terrainMaterial();
        if (wall) {
            auto& panel = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0, 2, -0.5f));
            panel.scale() = Vec3(12, 4, 1);
            surface = &panel.getComponent<StaticMeshComponent>()->material;
        }
        surface->material_id = receiver.id;
        view.camera.pitch = wall ? 0.05f : 1.35f;
        view.camera.focus(target, 6);
        box.position() = wall ? Vec3(-1, 2, 1) : Vec3(-1, 1, 0);
        box.scale() = Vec3(1, 2, 2);
        light.position = wall ? Vec3(-8, 2, 8) : Vec3(-8, 8, 0);
        world.sun().direction = normalize(target - light.position);
        for (int kind = -1; kind <= 2; ++kind) {
            const bool sun = kind < 0;
            world.sun().enabled = sun;
            light.type = sun ? LightType::Point : static_cast<LightType>(kind);
            light.cast_shadows = !sun;
            light.direction = world.sun().direction;
            // 聚光灯让接收点落到 60 度以外；点光灯的接收点横跨两个立方体面。
            if (light.type == LightType::Spot)
                light.direction = normalize(wall ? Vec3(-0.4f, 0, -1) : Vec3(-0.4f, -1, 0));
            const auto mode = sun ? RenderMode::SunVisibility : RenderMode::LocalVisibility;
            caster.clearOverrides();
            box.color() = Vec3(0.1f);
            surface->setParam("normal", Vec4(0, 0, 1, 0));
            view.render(world, mode);
            require(view.red(320, 180) > 245, "shadow: clipped caster still blocks light");
            box.color() = Vec3(1);
            require(view.render(world, mode).shadows.geometry > 0, "shadow: mask color change missed");
            for (int x = 314; x <= 326; ++x) require(view.red(x, 180) < 12, "shadow: detached or split projection");
            require(view.red(500, 180) > 245, "shadow: receiver self-shadowed");
            const auto hard = view.pixels;
            surface->setParam("normal", Vec4(0.85f, 0, 0.52f, 0));
            require(view.render(world, mode).shadows.redrawn == 0 && view.pixels == hard,
                    "shadow: shading normal moved projection");
            view.settings.graphics.soft_shadows = true;
            view.render(world, mode);
            require(view.red(320, 180) < 20 && view.red(500, 180) > 240, "shadow: soft shadow lost core");
            if (!sun) require(hard != view.pixels, "shadow: local source radius ignored");
            view.settings.graphics.soft_shadows = false;
            box.color() = Vec3(0.1f);
            view.render(world, mode);
            require(view.red(320, 180) > 245, "shadow: stale caster after mask edit");
            caster.setParam("cutoff", Vec4(0, 0, 0, 0));
            view.render(world, mode);
            require(view.red(320, 180) < 12, "shadow: cutoff override did not restore caster");
            const auto cached = view.pixels;
            view.settings.force_shadow_redraw = true;
            view.render(world, mode);
            view.settings.force_shadow_redraw = false;
            require(view.pixels == cached, "shadow: cached mask differs from redraw");
        }
    }
    // 保持同一实例和覆盖参数，只修改项目图，确保旧深度不会跨材质版本复用。
    auto* threshold = findMaterialNode(mask, 5);
    require(threshold != nullptr, "shadow: missing threshold");
    threshold->type = "const_float";
    require(library.saveProjectMaterial(mask, library.resourceDir()) == 0, "shadow: update mask");
    const auto refreshed = view.render(world, RenderMode::LocalVisibility);
    require(refreshed.shadows.redrawn > 0 && view.red(320, 180) > 245,
            "shadow: stale material graph or missing default cutout threshold");
    require(view.render(world, RenderMode::LocalVisibility).shadows.redrawn == 0,
            "shadow: unchanged mask invalidated cache");
    std::puts("Shadows: four light types on PBR ground and walls, cutout, normal, soft and cache passed");
}

void checkSunSky(bool save_images) {
    World world;
    require(world.init(16, 16, 4.0f) == 0, "sun sky test: world init");
    world.terrain().reset(0.0f);
    world.sun().enabled = true;
    world.sun().direction = normalize(Vec3(-0.30f, -0.55f, -0.60f));
    world.sun().intensity = 1.35f;
    world.sky().enabled = true;
    world.sky().clouds.density = 0.0f;

    Viewport view;
    view.resize(480, 270);
    view.camera.focus(Vec3(0.0f, 80.0f, 0.0f), 90.0f);
    view.camera.yaw = -2.35f;
    view.camera.pitch = 0.02f;
    view.settings.regions = false;
    view.settings.graphics.fog = false;
    view.settings.graphics.sun = SunShadows::Off;
    view.settings.graphics.clouds = false;
    view.settings.graphics.aa = AntiAliasing::Off;
    view.settings.graphics.hdr = false;

    auto skyStats = [&](double* avg_out, double* max_out, int* bright_out) {
        double sum = 0.0;
        double peak = 0.0;
        int bright = 0;
        int count = 0;
        const int y0 = 10;
        const int y1 = view.frame.height / 2;
        for (int y = y0; y < y1; ++y) {
            for (int x = 20; x < view.frame.width - 20; ++x) {
                const size_t index = (static_cast<size_t>(y) * view.frame.width + x) * 4;
                const double b = view.pixels[index];
                const double g = view.pixels[index + 1];
                const double r = view.pixels[index + 2];
                const double lum = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0;
                sum += lum;
                peak = std::max(peak, lum);
                if (lum > 0.45) ++bright;
                ++count;
            }
        }
        *avg_out = count > 0 ? sum / count : 0.0;
        *max_out = peak;
        *bright_out = bright;
    };
    view.render(world, RenderMode::Lit);
    if (save_images) view.save("sun_sky_day.png");
    double day_avg = 0.0, day_max = 0.0;
    int day_bright = 0;
    skyStats(&day_avg, &day_max, &day_bright);
    require(day_avg > 0.25, "sun sky test: day sky too dark");

    world.sun().intensity = 0.02f;
    view.render(world, RenderMode::Lit);
    if (save_images) view.save("sun_sky_night.png");
    double night_avg = 0.0, night_max = 0.0;
    int night_bright = 0;
    skyStats(&night_avg, &night_max, &night_bright);
    require(night_avg < day_avg * 0.35, "sun sky test: lowering sun intensity did not darken sky");
    require(night_avg < 0.08, "sun sky test: night sky not dark");
    require(night_max > 0.35 && night_bright > 8, "sun sky test: night sky has no visible stars");
    std::printf("SunSky: day avg %.3f -> night avg %.3f, star pixels %d\n", day_avg, night_avg, night_bright);
}

void checkMaterials() {
    namespace fs = std::filesystem;
    const fs::path temp_dir = fs::current_path() / "stg_render_material_check";
    std::error_code ec;
    fs::remove_all(temp_dir, ec);
    MaterialAsset custom = createDefaultMaterial("project:TestMat", "TestMat");
    MaterialNode* base = findMaterialNode(custom, 1);
    require(base != nullptr, "material test: missing base color node");
    base->type = "param_color";
    base->name = "tint";
    base->value = Vec4(0.9f, 0.2f, 0.2f, 1.0f);
    MaterialLibrary library;
    require(library.saveProjectMaterial(custom, temp_dir.u8string()) == 0, "material test: save failed");
    MaterialLibrary loaded;
    loaded.loadProject(temp_dir.u8string());
    require(loaded.find("project:TestMat") != nullptr, "material test: load failed");

    MaterialAsset instance = *loaded.find("project:TestMat");
    instance.name = "TestInst";
    instance.id = "instance:TestInst";
    instance.is_instance = true;
    instance.base_material_id = "project:TestMat";
    instance.instance_overrides.clear();
    instance.instance_overrides.push_back(MaterialParamOverride{"tint", Vec4(0.1f, 0.2f, 1.0f, 1.0f)});
    require(library.saveProjectMaterial(instance, temp_dir.u8string()) == 0, "material test: instance save failed");
    MaterialLibrary loaded_instances;
    loaded_instances.loadProject(temp_dir.u8string());
    const MaterialAsset* loaded_instance = loaded_instances.find("instance:TestInst");
    require(loaded_instance != nullptr && loaded_instance->is_instance &&
                loaded_instance->base_material_id == "project:TestMat",
            "material test: instance load failed");
    require(loaded_instances.instanceMaterials().size() == 1, "material test: instance list missing");
    if (loaded_instance) {
        const auto instance_params = enumerateMaterialParams(*loaded_instance);
        const auto it = std::find_if(instance_params.begin(), instance_params.end(), [](const MaterialParamInfo& info) {
            return info.name == "tint";
        });
        require(it != instance_params.end() && std::fabs(it->default_value.x - 0.1f) < 1e-5f &&
                    std::fabs(it->default_value.z - 1.0f) < 1e-5f,
                "material test: instance override not resolved");
    }
    const MaterialAsset* loaded_base = loaded_instances.find("project:TestMat");
    const auto base_params = loaded_base ? enumerateMaterialParams(*loaded_base) : std::vector<MaterialParamInfo>{};
    const auto base_tint = std::find_if(base_params.begin(), base_params.end(), [](const MaterialParamInfo& info) {
        return info.name == "tint";
    });
    require(base_tint != base_params.end() && std::fabs(base_tint->default_value.x - 0.9f) < 1e-5f,
            "material test: instance override leaked into base material");
    // 修改基础材质时，实例保留自身覆盖值并重新解析基础图。
    if (loaded_base) {
        MaterialAsset base_updated = *loaded_base;
        if (MaterialNode* tint_node = findMaterialNode(base_updated, 1)) {
            tint_node->value = Vec4(0.2f, 0.8f, 0.2f, 1.0f);
        }
        require(loaded_instances.saveProjectMaterial(base_updated, temp_dir.u8string()) == 0,
                "material test: base update failed");
        const MaterialAsset* refreshed = loaded_instances.find("instance:TestInst");
        require(refreshed != nullptr && std::fabs(enumerateMaterialParams(*refreshed).front().default_value.x - 0.1f) < 1e-5f,
                "material test: instance override lost after base update");
    }
    require(loaded_instances.renameProjectInstance("TestInst", "TestInstRenamed", temp_dir.u8string()) == 0,
            "material test: instance rename failed");
    require(loaded_instances.find("instance:TestInst") == nullptr &&
                loaded_instances.find("instance:TestInstRenamed") != nullptr,
            "material test: renamed instance id not updated");
    MaterialLibrary reload_renamed;
    reload_renamed.loadProject(temp_dir.u8string());
    const MaterialAsset* renamed = reload_renamed.find("instance:TestInstRenamed");
    require(renamed != nullptr && renamed->is_instance && renamed->base_material_id == "project:TestMat" &&
                reload_renamed.find("instance:TestInst") == nullptr,
            "material test: renamed instance reload failed");
    if (renamed) {
        const auto renamed_params = enumerateMaterialParams(*renamed);
        require(!renamed_params.empty() && std::fabs(renamed_params.front().default_value.x - 0.1f) < 1e-5f,
                "material test: renamed instance overrides lost");
    }

    World world;
    require(world.init(32, 32, 4.0f) == 0, "material test: world init");
    world.terrain().reset(0.0f);
    world.sun().enabled = true;
    world.sun().direction = normalize(Vec3(-0.4f, -0.8f, -0.5f));
    world.sun().intensity = 1.5f;
    Actor& box = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0.0f, 2.0f, 0.0f));
    box.scale() = Vec3(6.0f);
    StaticMeshComponent* component = box.getComponent<StaticMeshComponent>();
    require(component != nullptr, "material test: missing mesh component");
    component->material.material_id = "project:TestMat";
    component->material.clearOverrides();
    component->material.setParam("tint", Vec4(1.0f, 0.1f, 0.1f, 1.0f));

    Viewport view;
    view.resize(320, 180);
    view.camera.focus(Vec3(0.0f, 2.0f, 0.0f), 14.0f);
    view.settings.regions = false;
    view.settings.materials = &loaded;
    view.settings.graphics.aa = AntiAliasing::Off;
    view.settings.graphics.sun = SunShadows::Off;
    view.settings.graphics.local_shadow_limit = 0;
    view.settings.graphics.hdr = false;
    view.render(world, RenderMode::Lit);
    const auto red = view.pixels;
    component->material.setParam("tint", Vec4(0.1f, 0.2f, 1.0f, 1.0f));
    view.render(world, RenderMode::Lit);
    require(view.pixels != red, "material test: instance parameter override had no effect");

    component->material.material_id = "project:Missing";
    view.render(world, RenderMode::Lit);
    bool visible = false;
    for (unsigned char value : view.pixels) visible |= value > 0;
    require(visible, "material test: missing material fallback broke rendering");
    checkMaterialShadows(loaded);
    fs::remove_all(temp_dir, ec);
    std::puts("Materials: runtime node graph compile, parameter overrides and fallback passed");
}

void checkRaisedTerrain() {
    World world;
    Viewport view;
    require(world.init(128, 128, 4.0f) == 0, "raised terrain: world init");
    auto& ground = world.terrain();
    ground.reset(0);
    ground.sculpt(Vec3(0), 55.0f, 34.0f, SculptMode::Raise);
    view.resize(640, 360);
    view.camera.yaw = 0.31f;
    view.camera.pitch = 1.15f;
    view.camera.focus(Vec3(0, 10, 0), 95);
    view.settings.regions = false;
    view.settings.graphics.aa = AntiAliasing::Off;
    world.sun().direction = normalize(Vec3(-0.45f, -0.9f, -0.5f));
    view.settings.debug_light = 0;
    auto& light = world.addLight(LightType::Point, Vec3(0, 60, 0));
    light.radius = 600;
    light.direction = Vec3(0, -1, 0);
    light.cone_angle = 55;
    int darkest = 255;
    for (int kind = -1; kind <= 2; ++kind) {
        world.sun().enabled = kind < 0;
        light.cast_shadows = kind >= 0;
        light.type = kind < 0 ? LightType::Point : static_cast<LightType>(kind);
        light.intensity = kind < 0 ? 0.0f : 2.0f;
        for (bool soft : {false, true}) {
            view.settings.graphics.soft_shadows = soft;
            view.render(world, kind < 0 ? RenderMode::SunVisibility : RenderMode::LocalVisibility);
            int low = 255, count = 0;
            for (int y = 60; y < 300; ++y) for (int x = 190; x < 450; ++x) {
                const int value = view.red(x, y);
                low = std::min(low, value);
                if (value < 245) ++count;
            }
            darkest = std::min(darkest, low);
            std::printf("Raised terrain: kind=%d soft=%d min=%d dark pixels=%d\n", kind, soft, low, count);
            if (kind < 0 && !soft) {
                view.render(world, RenderMode::Lit);
                const auto lit = view.pixels;
                view.settings.graphics.sun = SunShadows::Off;
                view.render(world, RenderMode::Lit);
                view.settings.graphics.sun = SunShadows::Ground;
                require(lit == view.pixels, "raised terrain: shadows darken an unobstructed hill");
            }
        }
    }
    require(darkest >= 245, "raised terrain: false shadow on unobstructed slope");

    light.intensity = 0.0f;
    world.sun().enabled = true;
    view.settings.graphics.sun = SunShadows::Ground;
    world.sun().direction = normalize(Vec3(1.0f, -0.38f, 0.18f));
    view.camera.yaw = 0.22f;
    view.camera.pitch = 1.15f;
    view.camera.focus(Vec3(10, 10, 0), 110);
    require(view.render(world, RenderMode::Lit).ground_shadow, "raised terrain: sun shadow inactive");
    const auto litOn = view.pixels;
    view.settings.graphics.sun = SunShadows::Off;
    view.render(world, RenderMode::Lit);
    const auto litOff = view.pixels;
    const Vec3 sunColor = world.sun().color;
    world.sun().color = Vec3(0);
    view.render(world, RenderMode::Lit);
    const auto ambientOnly = view.pixels;
    world.sun().color = sunColor;
    view.settings.graphics.sun = SunShadows::Ground;
    view.render(world, RenderMode::SunVisibility);
    const auto visibility = view.pixels;
    const Mat4 vp = view.camera.projection() * view.camera.view();
    int shaded = 0;
    for (float z = -24.0f; z <= 24.0f; z += 4.0f) {
        for (float x = 4.0f; x <= 44.0f; x += 4.0f) {
            const Vec3 p(x, ground.worldHeight(x, z), z);
            if (dot(ground.normalAtWorld(x, z), -world.sun().direction) >= -0.05f) continue;
            const Vec4 clip = vp * Vec4(p, 1.0f);
            const int px = static_cast<int>((clip.x / clip.w * 0.5f + 0.5f) * view.frame.width);
            const int py = static_cast<int>((0.5f - clip.y / clip.w * 0.5f) * view.frame.height);
            if (px < 2 || py < 2 || px >= view.frame.width - 2 || py >= view.frame.height - 2) continue;
            const size_t center = (static_cast<size_t>(py) * view.frame.width + px) * 4;
            require(visibility[center + 2] >= 245, "raised terrain: noisy self shadow on shaded slope");
            require(std::abs(int(litOn[center + 2]) - int(litOff[center + 2])) <= 1,
                    "raised terrain: shadow grid visible on shaded slope");
            require(std::abs(int(litOff[center + 2]) - int(ambientOnly[center + 2])) <= 2,
                    "raised terrain: wrap light leaks onto back-facing slope");
            ++shaded;
        }
    }
    require(shaded > 6, "raised terrain: shaded slope not covered");
    world.sun().direction = normalize(Vec3(-0.45f, -0.9f, -0.5f));
    view.camera.yaw = 0.31f;
    view.camera.pitch = 1.15f;
    view.settings.graphics.soft_shadows = false;
    light.intensity = 2.0f;
    const Vec3 slope(12, ground.worldHeight(12, 0), 0);
    view.camera.focus(slope, 16);
    auto& box = world.spawnPrimitive(PrimitiveKind::Cube, slope - world.sun().direction * 8.0f);
    box.scale() = Vec3(2);
    view.render(world, RenderMode::SunVisibility);
    require(view.red(320, 180) < 10, "raised terrain: missing object shadow on slope");
    world.removeActor(box.id());
    view.render(world, RenderMode::SunVisibility);
    require(view.red(320, 180) > 245, "raised terrain: stale object shadow on slope");

    view.camera.focus(Vec3(65, 0, 0), 16);
    world.sun().direction = normalize(Vec3(1, -0.2f, 0));
    light.position = Vec3(-40, 14, 0);
    light.direction = world.sun().direction;
    for (auto level : {SunShadows::Global, SunShadows::Near, SunShadows::Ground}) {
        view.settings.graphics.sun = level;
        view.render(world, RenderMode::SunVisibility);
        require(view.red(320, 180) < 10, "raised terrain: hill lost sun shadow");
    }
    for (auto type : {LightType::Point, LightType::Spot, LightType::Directional}) {
        light.type = type;
        view.render(world, RenderMode::LocalVisibility);
        require(view.red(320, 180) < 10, "raised terrain: hill lost local shadow");
    }
    ground.reset(0);
    view.render(world, RenderMode::SunVisibility);
    require(view.red(320, 180) > 245, "raised terrain: stale hill shadow");
}

void checkSculptedGrid(World& world, Viewport& view) {
    auto& ground = world.terrain();
    const float cell = ground.cellSize();
    ground.reset(0);
    ground.sculpt(Vec3(0), 24.0f, 14.0f, SculptMode::Raise);
    view.resize(960, 720);
    view.camera.yaw = 0.24f;
    view.camera.pitch = 1.4f;
    view.camera.focus(Vec3(0, 7, 0), 58);
    view.settings.regions = false;
    view.settings.graphics.applyPreset(GraphicsPreset::High);
    world.sun().direction = normalize(Vec3(-0.55f, -0.72f, -0.42f));
    const Mat4 vp = view.camera.projection() * view.camera.view();
    auto sample = [&](float x, float z) {
        const Vec4 p = vp * Vec4(x, ground.worldHeight(x, z), z, 1);
        float u = (p.x / p.w * 0.5f + 0.5f) * view.frame.width - 0.5f;
        float v = (0.5f - p.y / p.w * 0.5f) * view.frame.height - 0.5f;
        int px = static_cast<int>(u), py = static_cast<int>(v);
        require(px >= 0 && py >= 0 && px + 1 < view.frame.width && py + 1 < view.frame.height,
                "sculpted grid: sample outside viewport");
        auto rgb = [&](int i, int j) {
            const auto* c = view.pixels.data() + (j * view.frame.width + i) * 4;
            return Vec3(c[2], c[1], c[0]);
        };
        return lerp(lerp(rgb(px, py), rgb(px + 1, py), u - px),
                    lerp(rgb(px, py + 1), rgb(px + 1, py + 1), u - px), v - py);
    };
    for (auto mode : {RenderMode::WorldNormal, RenderMode::BaseColor, RenderMode::Lighting, RenderMode::Lit}) {
        view.render(world, mode);
        if (mode == RenderMode::Lit) {
            const auto withShadows = view.pixels;
            view.settings.graphics.sun = SunShadows::Off;
            view.render(world, mode);
            require(view.pixels == withShadows, "sculpted grid: shadow on an unobstructed slope");
            view.settings.graphics.sun = SunShadows::Ground;
        }
        // 对比格边与格内的二阶差分：即使颜色连续，梯度在格边反复跳变也会显出网格。
        float bends[2] = {};
        int count = 0;
        for (int i = -5; i <= 5; ++i) for (int j = -20; j < 20; ++j) {
            const float along = (j + 0.5f) * 0.25f * cell;
            if (i * i * cell * cell + along * along > 20 * 20) continue;
            for (int k = 0; k < 2; ++k) {
                const float x = (i + 0.5f * k) * cell, d = cell * 0.125f;
                bends[k] += length(sample(x - d, along) + sample(x + d, along) - sample(x, along) * 2);
                bends[k] += length(sample(along, x - d) + sample(along, x + d) - sample(along, x) * 2);
            }
            count += 2;
        }
        std::printf("Sculpted grid: mode=%d edge=%.3f interior=%.3f samples=%d\n", int(mode),
                    bends[0] / count, bends[1] / count, count);
        require(bends[0] < 1.4f * bends[1], "sculpted grid: repeated creases along terrain cells");
    }
    ground.reset(0);
}

void checkTerrainTransitions(World& world, Viewport& view) {
    auto& ground = world.terrain();
    const int cx = ground.cellsX() / 2, cz = ground.cellsZ() / 2;
    const float cell = ground.cellSize();
    view.resize(640, 360);
    view.camera.yaw = 0;
    view.camera.pitch = 1.3f;
    view.settings.regions = false;
    view.settings.graphics.aa = AntiAliasing::Off;
    view.settings.graphics.sun = SunShadows::Off;
    world.sun().direction = normalize(Vec3(1, -0.12f, 0));
    for (int z = 0; z < ground.vertsZ(); ++z) ground.setHeightAt(cx + 2, z, 0.1f * cell);
    view.camera.focus(Vec3(0), 12);
    view.render(world, RenderMode::Lighting);
    int seam = 0;
    for (int x = 300; x < 340; ++x) seam = std::max(seam, std::abs(view.red(x, 180) - view.red(x - 1, 180)));

    ground.reset(0);
    ground.setHeightAt(cx + 1, cz, cell);
    const float mid = 0.5f * cell;
    view.camera.focus(Vec3(mid, ground.worldHeight(mid, mid), mid), 10);
    view.render(world, RenderMode::WorldNormal);
    const Vec3 n = ground.normalAtWorld(mid, mid);
    const int normalError = std::abs(view.red(320, 180) - int((n.x + 1) * 127.5f));

    // 高台落差为一格，太阳斜率小于陡坎、却大于两端顶点的平均坡度。
    ground.reset(0);
    for (int z = 0; z < ground.vertsZ(); ++z) {
        for (int x = 0; x <= cx; ++x) ground.setHeightAt(x, z, cell);
    }
    world.sun().direction = normalize(Vec3(1, -0.8f, 0));
    view.camera.focus(Vec3(0.875f * cell, 0.125f * cell, 0), 12);
    view.render(world, RenderMode::Lit);
    const int unshadowed = view.red(320, 180);
    view.settings.graphics.sun = SunShadows::Ground;
    view.render(world, RenderMode::Lit);
    const int shaded = view.red(320, 180);
    require(unshadowed > shaded + 20, "terrain: missing contrast between enabled and disabled ridge shadow");
    const Vec3 color = world.sun().color;
    world.sun().color = Vec3(0);
    view.render(world, RenderMode::Lit);
    const int leak = shaded - view.red(320, 180);
    std::printf("Terrain transitions: flat seam=%d normal error=%d sun leak=%d\n", seam, normalError, leak);
    require(seam <= 3, "terrain: discontinuous grazing light at flat/slope boundary");
    require(normalError <= 2, "terrain: diagonal crease in interpolated normal");
    require(std::abs(leak) <= 2, "terrain: sunlight leaked through the ridge");
    world.sun().color = color;
    ground.reset(0);
    view.settings.graphics.aa = AntiAliasing::Msaa4;
}

void checkTerrainMaterialBlend(World& world, Viewport& view) {
    auto& ground = world.terrain();
    view.resize(640, 360);
    view.camera.yaw = 0;
    view.camera.pitch = 1.35f;
    view.settings.regions = false;
    view.settings.graphics.aa = AntiAliasing::Off;
    view.settings.graphics.sun = SunShadows::Off;
    world.sun().direction = normalize(Vec3(0.3f, -1.0f, 0.2f));
    ground.reset(0);
    view.camera.focus(Vec3(0), 12);
    TerrainMaterialSet& layers = world.terrainMaterials();
    layers.reset(ground.cellsX(), ground.cellsZ());
    view.render(world, RenderMode::Lit);
    // 把世界坐标投影到屏幕像素：涂抹中心 (-7,0) 与远处未涂抹点 (+16,0)。
    const Mat4 vp = view.camera.projection() * view.camera.view();
    auto project_x = [&](float wx) {
        const Vec4 pc = vp * Vec4(wx, 0.0f, 0.0f, 1.0f);
        return static_cast<int>((pc.x / pc.w * 0.5f + 0.5f) * view.frame.width);
    };
    const int left_px = project_x(-7.0f);
    const int right_px = std::min(view.frame.width - 1, project_x(16.0f));
    const int baseRed = view.red(std::max(0, left_px), 180);
    const int baseRight = view.red(right_px, 180);
    // 在 (-7,0) 附近涂抹金属材质，右侧保持底色（地形顶点色），两侧应出现明显色差。
    layers.addSlot("builtin:metal");
    const int painted = layers.paint(Vec3(-7.0f, 0.0f, 0.0f), 10.0f, ground.cellSize(), 1, 1.0f, false);
    require(painted > 0, "terrain material: paint produced no cells");
    const float cell = ground.cellSize();
    const int gx_painted = static_cast<int>((-7.0f + ground.sizeX() * 0.5f) / cell);
    const int gz_mid = ground.cellsZ() / 2;
    require(layers.weightAt(1, gz_mid * ground.cellsX() + gx_painted) > 0.9f,
            "terrain material: painted area weight too low");
    require(layers.weightAt(1, gz_mid * ground.cellsX() + gx_painted + 25) == 0.0f,
            "terrain material: unpainted area contains weight");
    // 新增材质槽会触发多材质混合着色器的后台异步编译：先渲染一帧入队，等待编译完成后再渲染一帧取结果。
    view.render(world, RenderMode::Lit);
    flushTerrainBlendShaderCompiles();
    view.render(world, RenderMode::Lit);
    const int leftRed = view.red(std::max(0, left_px), 180);
    const int rightRed = view.red(right_px, 180);
    const int diff = std::abs(leftRed - baseRed);
    std::printf("Terrain material blend: base=%d left=%d right=%d(unpainted base=%d) diff=%d slots=%d\n", baseRed,
                leftRed, rightRed, baseRight, diff, layers.slotCount());
    require(diff > 6, "terrain material: painted region looks identical to base material");
    require(std::abs(rightRed - baseRight) <= 2, "terrain material: unpainted region changed");
    // 擦除后恢复为底色（柔边笔刷 + 平滑过渡的边缘需用稍大半径重复擦除才完全清除）。
    for (int pass = 0; pass < 8; ++pass) {
        layers.paint(Vec3(-7.0f, 0.0f, 0.0f), 16.0f, ground.cellSize(), 0, 1.0f, true);
    }
    require(!layers.hasOverlay(), "terrain material: erase left residual weights");
    view.render(world, RenderMode::Lit);
    require(std::abs(view.red(std::max(0, left_px), 180) - baseRed) <= 2,
            "terrain material: erase did not restore base look");
    layers.reset(ground.cellsX(), ground.cellsZ());
    // 恢复后续用例依赖的渲染设置（与上一个用例结束时保持一致）。
    view.settings.graphics.sun = SunShadows::Ground;
    view.settings.graphics.aa = AntiAliasing::Msaa4;
}

void checkSteepTerrain(World& world, Viewport& view) {
    auto& ground = world.terrain();
    view.resize(960, 720);
    view.camera.yaw = -2.23f;
    view.camera.pitch = 0.38f;
    view.settings.regions = false;
    view.settings.graphics.applyPreset(GraphicsPreset::High);
    world.sun().direction = normalize(Vec3(-0.55f, -0.72f, -0.42f));
    const Vec3 color = world.sun().color;
    for (int h : {14, 18, 22, 26, 32, 44, 64}) {
        ground.reset(0);
        ground.sculpt(Vec3(0), 24.0f, float(h), SculptMode::Raise);
        view.camera.focus(Vec3(-7, h * 0.5f, -5), 40.0f + h * 0.65f);
        view.settings.graphics.sun = SunShadows::Ground;
        require(view.render(world, RenderMode::Lit).ground_shadow, "steep hill: missing ground shadow");
        const auto lit = view.pixels;
        view.settings.graphics.sun = SunShadows::Off;
        view.render(world, RenderMode::Lit);
        const auto plain = view.pixels;
        world.sun().color = Vec3(0);
        view.render(world, RenderMode::Lit);
        world.sun().color = color;

        // 只检查背阴山脊，排除轮廓、固有颜色变化和投到远处地面上的真实阴影边缘。
        int peak = 0;
        for (int y = 40; y < 360; ++y) for (int x = 310; x < 650; ++x) {
            const size_t i = (y * view.frame.width + x) * 4 + 2;
            for (size_t j : {i + 4, i + 4 * view.frame.width}) {
                if (std::abs(plain[i] - plain[j]) > 3 || std::abs(view.pixels[i] - view.pixels[j]) > 3) continue;
                peak = std::max(peak, std::abs(lit[i] - lit[j]));
            }
        }
        std::printf("Steep hill: height=%d peak step=%d\n", h, peak);
        require(peak <= 10, "steep hill: polygonal shadow on crest");
        if (h == 44) {
            // 此视角下左侧坡脚完全在山体投影内，但平滑法线仍朝向太阳。
            int leak = 0, contrast = 0;
            for (int y = 576; y < 659; ++y) for (int x = 357; x < 397; ++x) {
                const size_t i = (y * view.frame.width + x) * 4 + 2;
                leak = std::max(leak, int(lit[i]) - view.pixels[i]);
                contrast = std::max(contrast, int(plain[i]) - view.pixels[i]);
            }
            require(contrast > 50 && leak <= 2, "steep hill: light patch inside hill shadow");
        }
    }
    ground.reset(0);
    view.settings.graphics.sun = SunShadows::Ground;
}

Mesh saddleGrid(unsigned steps, bool flip) {
    Mesh mesh;
    for (unsigned z = 0; z <= steps; ++z) {
        for (unsigned x = 0; x <= steps; ++x) {
            const float u = 6.0f * x / steps - 3, v = 6.0f * z / steps - 3;
            mesh.vertices.emplace_back(Vec3(u, 0.09f * (u * u - v * v), v), normalize(Vec3(-0.18f * u, 1, 0.18f * v)));
            if (x == 0 || z == 0) continue;
            const unsigned d = z * (steps + 1) + x, c = d - 1, b = d - steps - 1, a = b - 1;
            if (flip) mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
            else mesh.indices.insert(mesh.indices.end(), {a, c, d, a, d, b});
        }
    }
    return mesh;
}

void checkFreeMesh() {
    World world;
    Viewport view;
    require(world.init(32, 32, 2) == 0, "grid: init");
    world.terrain().reset(0);
    view.resize(640, 360);
    view.settings.regions = false;
    view.settings.debug_light = 0;
    view.settings.mesh_shadows = MeshShadowMode::Adjacent;
    view.camera.pitch = 1.15f;
    view.camera.yaw = 0;
    const Vec3 center(0, 3, 0), light = normalize(Vec3(0.25f, 1, 0.35f));
    view.camera.focus(center, 8);
    auto actor = std::make_shared<Actor>();
    auto surface = std::make_shared<StaticMeshComponent>();
    actor->addComponent(surface);
    actor->setPosition(center);
    world.addActor(actor);
    world.sun().direction = -light;
    auto& lamp = world.addLight(LightType::Point, center + light * 9.0f);
    lamp.direction = -light;
    lamp.radius = 32;
    auto& box = world.spawnPrimitive(PrimitiveKind::Cube, center + light * 2.0f);
    box.scale() = Vec3(0.55f);
    for (unsigned n : {6u, 12u, 24u}) {
        for (bool flip : {false, true}) {
            MeshAsset input;
            input.mesh = saddleGrid(n, flip);
            // 让相邻三角形跨过子网格分界，并打乱提交次序，不改变三角形绕序。
            auto& ids = input.mesh.indices;
            for (size_t i = 0; i < ids.size() / 2; i += 3) {
                const size_t j = ids.size() - 3 - i;
                for (int k = 0; k < 3; ++k) std::swap(ids[i + k], ids[j + k]);
            }
            const unsigned half = static_cast<unsigned>(ids.size() / 2);
            input.parts = {{0, half, 0}, {half, half, 1}};
            input.materials.resize(2);
            auto asset = makeMeshAsset(std::move(input));
            require(asset && !asset->topology.triangles.empty(), "grid: missing topology");
            surface->setMeshResource(asset);
            for (int kind = -1; kind < 3; ++kind) {
                world.sun().enabled = kind < 0;
                lamp.cast_shadows = kind >= 0;
                lamp.type = kind < 0 ? LightType::Point : static_cast<LightType>(kind);
                const auto mode = kind < 0 ? RenderMode::SunVisibility : RenderMode::LocalVisibility;
                box.position() = center + light * 2.0f;
                const auto result = view.render(world, mode);
                require(kind < 0 ? result.near_shadow : result.shadows.debug_slot >= 0, "grid: no shadow layer");
                require(view.red(320, 180) < 25, "grid: detached occluder leaked");
                box.position().x += 6;
                view.render(world, mode);
                int dark = 0;
                for (int y = 145; y < 215; ++y) for (int x = 260; x < 380; ++x) dark += view.red(x, y) < 230;
                if (dark > 42) std::fprintf(stderr, "Grid: n=%u flip=%d kind=%d dark=%d center=%d\n",
                                             n, flip, kind, dark, view.red(320, 180));
                if (dark > 42) view.save("grid_failed.png");
                require(dark <= 42, "grid: residual self shadow after moving caster");
                const auto pixels = view.pixels;
                std::reverse(world.actors().begin(), world.actors().end());
                require(view.render(world, mode).shadows.redrawn == 0 && view.pixels == pixels,
                        "grid: actor order invalidated shadows");
            }
        }
    }
    std::puts("Grid: arbitrary saddle, four lights, two diagonals, movement and reorder passed");
}

void checkMeshContact() {
    World world;
    require(world.init(32, 32, 2) == 0, "contact: init");
    world.terrain().reset(0);
    const Vec3 center(0, 3, 0);
    const auto actor = std::make_shared<Actor>();
    auto component = std::make_shared<StaticMeshComponent>();
    actor->addComponent(component);
    actor->setPosition(center);
    world.addActor(actor);
    Viewport view;
    view.resize(640, 360);
    view.settings.regions = false;
    view.settings.mesh_shadows = MeshShadowMode::Adjacent;
    view.settings.graphics.aa = AntiAliasing::Off;
    view.settings.debug_light = 0;
    view.camera.pitch = 1.35f;
    view.camera.yaw = 0;
    view.camera.focus(center, 8);
    const auto light = normalize(Vec3(1, 1, 0));
    world.sun().enabled = true;
    world.sun().direction = -light;
    float worst = 0;
    for (float height : {0.8f, 1.25f}) {
        MeshAsset input;
        input.mesh = saddleGrid(12, false);
        const unsigned first = static_cast<unsigned>(input.mesh.indices.size());
        const unsigned base = static_cast<unsigned>(input.mesh.vertices.size());
        for (float z : {-0.6f, 0.6f}) for (float x : {-0.35f, 0.35f})
            input.mesh.vertices.emplace_back(Vec3(height + x, height, z), Vec3(0, 1, 0));
        input.mesh.indices.insert(input.mesh.indices.end(), {base, base+2, base+1, base+1, base+2, base+3});
        input.parts = {{0, first, 0}, {first, 6, 0}};
        const auto asset = makeMeshAsset(std::move(input));
        require(asset && meshOccluded(asset->mesh, Vec3(), light, 4) && !meshOccluded(asset->mesh, Vec3(), light, 0.5f),
                "contact: same-resource thin shell not found by CPU ray");
        component->setMeshResource(asset);
        const auto result = view.render(world, RenderMode::SunVisibility);
        require(result.near_shadow && result.shadows.redrawn > 0, "contact: changed shell not redrawn");
        int leaks = 0;
        for (int y = 170; y < 190; ++y) for (int x = 310; x < 330; ++x) leaks += view.red(x, y) > 25;
        require(leaks <= 2, "contact: light leaked through same-resource thin shell");
        const auto cached = view.pixels;
        view.settings.force_shadow_redraw = true;
        require(view.render(world, RenderMode::SunVisibility).shadows.redrawn > 0 && cached == view.pixels,
                "contact: stale geometry after same-count replacement");
        view.settings.force_shadow_redraw = false;
        // 中央剖面为 y = 0.045 * |x|，右侧投影边界满足 x - y = 0.35。
        const float edge = 0.35f / (1 - 0.045f);
        const Vec4 clip = (view.camera.projection() * view.camera.view()) * Vec4(center + Vec3(edge, 0.045f * edge, 0), 1);
        const float reference = (clip.x / clip.w + 1) * 320;
        int px = 320;
        while (px < 350 && view.red(px, 180) < 128) ++px;
        worst = std::max(worst, std::fabs(static_cast<float>(px) - reference));
        require(worst <= 1.0f, "contact: detached shadow edge exceeds one pixel");
    }
    world.sun().enabled = false;
    auto& point = world.addLight(LightType::Point, center + light * 9);
    point.radius = 30;
    int max_jump = 0, last = -1;
    for (int step = 0; step <= 24; ++step) {
        const float phase = static_cast<float>(step) / 24;
        view.camera.distance = 9 - 2 * phase;
        point.position = center + normalize(Vec3(0.94f + 0.12f * phase, 1, 0)) * 9;
        point.source_radius = 0.02f + phase * 0.08f;
        view.settings.graphics.soft_shadows = true;
        const auto result = view.render(world, RenderMode::LocalVisibility);
        require(result.shadows.debug_slot >= 0 && result.shadows.redrawn > 0, "contact: missing moving cube shadow");
        const int value = view.red(320, 180);
        require(value <= 25, "contact: moving cube face leaked");
        if (last >= 0) max_jump = std::max(max_jump, std::abs(value - last));
        last = value;
    }
    std::printf("Contact: same-resource shell, worst edge %.3f px, cube transition jump %d\n", worst, max_jump);
}

void benchmarkMeshes() {
    World world;
    require(world.init(64, 64, 2) == 0, "mesh benchmark: init");
    world.terrain().reset(0);
    world.sun().enabled = true;
    world.sun().direction = normalize(Vec3(0.3f, -1, -0.4f));
    auto& light = world.addLight(LightType::Point, Vec3(2, 8, 3));
    light.radius = 30;
    MeshAsset input;
    input.mesh = saddleGrid(256, false);
    const auto resource = makeMeshAsset(std::move(input));
    require(resource && resource->mesh.vertices.size() > 65535, "mesh benchmark: 32-bit index fixture");
    for (int scene = 0; scene < 2; ++scene) {
        world.actors().clear();
        if (scene == 0) {
            for (int i = 0; i < 36; ++i) {
                auto& item = world.spawnPrimitive(static_cast<PrimitiveKind>(i % primitiveKindCount()),
                                                  Vec3((i % 6 - 2.5f) * 2, 1, (i / 6 - 2.5f) * 2));
                item.scale() = Vec3(1.8f);
            }
        } else {
            for (int i = 0; i < 4; ++i) {
                auto& item = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(i % 2 ? 3.0f : -3.0f, 2, i / 2 ? 3.0f : -3.0f));
                item.getComponent<StaticMeshComponent>()->setMeshResource(resource);
            }
        }
        Viewport view;
        view.resize(960, 540);
        view.settings.profile = true;
        view.settings.regions = false;
        view.camera.pitch = 0.9f;
        view.camera.yaw = 0.2f;
        view.camera.focus(Vec3(0, 1, 0), 17);
        for (int run = 0; run < 3; ++run) {
            for (int phase = 0; phase < 2; ++phase) {
                const bool adjacent = (phase ^ (run & 1)) != 0;
                view.settings.mesh_shadows = adjacent ? MeshShadowMode::Adjacent : MeshShadowMode::Compatible;
                for (int i = 0; i < 60; ++i) view.render(world, RenderMode::Lit);
                std::vector<double> cpu, gpu;
                unsigned draws = 0;
                unsigned long long triangles = 0;
                for (int i = 0; i < 300; ++i) {
                    const auto result = view.render(world, RenderMode::Lit);
                    const auto& p = result.profile;
                    require(result.shadows.redrawn == 0 && p.mesh_upload_bytes == 0, "mesh benchmark: static cache missed");
                    cpu.push_back(p.cpu_ms);
                    if (p.gpu_ms >= 0) gpu.push_back(p.gpu_ms);
                    draws = p.draws;
                    triangles = p.triangles;
                }
                std::sort(cpu.begin(), cpu.end());
                std::sort(gpu.begin(), gpu.end());
                std::printf("Mesh bench scene=%d run=%d adjacent=%d draws=%u triangles=%llu CPU=%.3f/%.3f GPU=%.3f/%.3f samples=%zu uploads=0\n",
                            scene, run, adjacent, draws, triangles, cpu[149], cpu[284],
                            gpu.empty() ? -1.0 : gpu[(gpu.size() - 1) / 2],
                            gpu.empty() ? -1.0 : gpu[(gpu.size() * 95 - 1) / 100], gpu.size());
                std::fflush(stdout);
            }
        }
    }
}

void checkMeshAssetRendering() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = fs::absolute("mesh_render_" + std::to_string(stamp));
    require(fs::create_directory(root), "GLB: fixture directory");
    struct Cleanup {
        fs::path root;
        ~Cleanup() {
            std::error_code ec;
            for (const char* name : {"albedo.png", "panel.glb", "panel.stgmap", "panel.stgmap.pre18.bak"})
                fs::remove(root / name, ec);
            fs::remove(root / "relocated" / "panel.glb", ec);
            fs::remove(root / "relocated" / "panel.stgmap", ec);
            fs::remove(root / "relocated", ec);
            fs::remove(root, ec);
        }
    } cleanup{root};
    const auto image = root / "albedo.png";
    const unsigned char texels[] = {0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255};
    require(writePngBgra(image.u8string(), texels, 2, 2) == 0, "GLB: create texture");
    std::ifstream png(image, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(png)), std::istreambuf_iterator<char>());
    const auto image_size = bytes.size();
    while (bytes.size() % 4) bytes.push_back(0);
    const float points[] = {-2,-2,0, 2,-2,0, -2,2,0, 2,2,0};
    const float uv[] = {0,0, 1,0, 0,1, 1,1};
    const unsigned short indices[] = {0,1,2, 2,1,3};
    const auto binary_size = static_cast<std::uint32_t>(sizeof(points) + sizeof(uv) + sizeof(indices) + bytes.size());
    std::string json = R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"translation":[0,1,0],"children":[1]},{"mesh":0,"translation":[0,-1,0]}],
        "buffers":[{"byteLength":)" + std::to_string(binary_size) + R"(}],
        "bufferViews":[{"buffer":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":32},
        {"buffer":0,"byteOffset":80,"byteLength":12},{"buffer":0,"byteOffset":92,"byteLength":)" + std::to_string(image_size) + R"(}],
        "images":[{"bufferView":3,"mimeType":"image/png"}],"textures":[{"source":0}],
        "accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3","min":[-2,-2,0],"max":[2,2,0]},
        {"bufferView":1,"componentType":5126,"count":4,"type":"VEC2"},
        {"bufferView":2,"componentType":5123,"count":3,"type":"SCALAR"},
        {"bufferView":2,"byteOffset":6,"componentType":5123,"count":3,"type":"SCALAR"}],
        "materials":[{"alphaMode":"MASK","pbrMetallicRoughness":{"baseColorTexture":{"index":0}}},
        {"pbrMetallicRoughness":{"baseColorFactor":[0,1,0,1]}}],"meshes":[{"primitives":[
        {"attributes":{"POSITION":0,"TEXCOORD_0":1},"indices":2,"material":0},
        {"attributes":{"POSITION":0,"TEXCOORD_0":1},"indices":3,"material":1}]}]})";
    while (json.size() % 4) json.push_back(' ');
    const auto size = static_cast<std::uint32_t>(json.size());
    const std::uint32_t header[] = {0x46546c67, 2, 28 + size + binary_size, size, 0x4e4f534a};
    const std::uint32_t bin[] = {binary_size, 0x004e4942};
    std::ofstream out(root / "panel.glb", std::ios::binary);
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    out << json;
    out.write(reinterpret_cast<const char*>(bin), sizeof(bin));
    out.write(reinterpret_cast<const char*>(points), sizeof(points));
    out.write(reinterpret_cast<const char*>(uv), sizeof(uv));
    out.write(reinterpret_cast<const char*>(indices), sizeof(indices));
    out << bytes;
    out.close();
    require(out.good(), "GLB: fixture write");

    World world;
    require(world.init(32, 32, 2) == 0, "GLB: init");
    world.terrain().reset(0);
    world.asset_root = root.u8string();
    world.sun().enabled = true;
    world.sun().direction = normalize(Vec3(0.2f, -0.6f, -1));
    auto& actor = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0, 3, 0));
    auto* component = actor.getComponent<StaticMeshComponent>();
    const auto file = (root / "panel.stgmap").u8string();
    require(world.saveScene(file) == 0, "GLB: save old map");
    std::string error;
    if (!world.setMeshAsset(*component, "panel.glb", &error)) throw std::runtime_error(error);
    const auto panel_asset = component->meshAsset();
    require(panel_asset->mesh.vertices.size() == 4 && panel_asset->topology.open_edges == 4 &&
            panel_asset->topology.triangles[0].opposite[0] == 3, "GLB: lost shared indices at material boundary");
    require(world.saveScene(file) == 0 && fs::exists(root / "panel.stgmap.pre18.bak"), "GLB: missing original map backup");
    Viewport view;
    view.resize(640, 360);
    view.camera.pitch = 0;
    view.camera.yaw = 0;
    view.camera.focus(actor.position(), 7);
    view.settings.regions = false;
    view.settings.mesh_shadows = MeshShadowMode::Adjacent;
    view.render(world, RenderMode::BaseColor);
    const auto initial = view.pixels;
    const auto green = [&](int x) { return view.pixels[(180 * 640 + x) * 4 + 1]; };
    require(view.red(270, 180) > 245 && green(270) < 10 && view.red(370, 180) < 10 && green(370) > 245,
            "GLB: embedded PNG, base factor or submesh index range incorrect");
    actor.scale().x = -1;
    view.render(world, RenderMode::BaseColor);
    require(view.red(370, 180) > 245 && green(270) > 245, "GLB: reflected front face culled");
    actor.scale().x = 1;
    actor.rotation().y = kPi;
    view.render(world, RenderMode::BaseColor);
    require(view.red(370, 180) < 245 && green(270) < 245, "GLB: back face not culled");
    component->material.setParam("two_sided", Vec4(1,0,0,0));
    view.render(world, RenderMode::BaseColor);
    require(view.red(370, 180) > 245, "GLB: two-sided leaf missing");
    actor.rotation().y = 0;
    component->material.setParam("base_color", Vec4(1,1,1,0));
    view.render(world, RenderMode::BaseColor);
    require(view.red(270, 180) < 245 && green(370) > 245, "GLB: alpha factor ignored");
    const auto relocated = root / "relocated";
    require(fs::create_directory(relocated), "GLB: create relocated project");
    fs::rename(root / "panel.glb", relocated / "panel.glb");
    fs::rename(root / "panel.stgmap", relocated / "panel.stgmap");
    World restored;
    restored.asset_root = relocated.u8string();
    require(restored.loadScene((relocated / "panel.stgmap").u8string()) == 0, "GLB: reload relocated map");
    view.render(restored, RenderMode::BaseColor);
    require(view.pixels == initial, "GLB: restored frame differs");
    auto* panel = restored.actors().front()->getComponent<StaticMeshComponent>();
    require(panel && panel->meshAsset(), "GLB: missing relocated asset");
    view.render(restored, RenderMode::SunVisibility);
    const auto shadows = view.pixels;
    panel->material.setTexture("normal_map", "glb:image/0");
    require(view.render(restored, RenderMode::SunVisibility).shadows.redrawn == 0 && view.pixels == shadows,
            "GLB: normal map changed shadow visibility");
    view.settings.force_shadow_redraw = true;
    require(view.render(restored, RenderMode::SunVisibility).shadows.redrawn > 0 && view.pixels == shadows,
            "GLB: forced shadow redraw differs");
    MeshAsset program;
    program.has_uv = true;
    program.materials = panel_asset->materials;
    program.images = panel_asset->images;
    program.parts = {{0, 3, 0}, {3, 3, 1}};
    for (int i = 0; i < 4; ++i) {
        program.mesh.vertices.emplace_back(Vec3(points[3*i], points[3*i+1], points[3*i+2]), Vec3(0,0,1));
        program.mesh.vertices.back().uv = Vec2(uv[2*i], uv[2*i+1]);
    }
    program.mesh.indices.assign(std::begin(indices), std::end(indices));
    auto transient = makeMeshAsset(std::move(program));
    require(transient != nullptr, "GLB: programmatic reference");
    panel->setMeshResource(transient);
    view.settings.force_shadow_redraw = false;
    require(view.render(restored, RenderMode::SunVisibility).shadows.redrawn > 0 && view.pixels == shadows,
            "GLB: same-size geometry change did not refresh matching shadows");
    view.render(restored, RenderMode::BaseColor);
    require(view.pixels == initial, "GLB: programmatic geometry differs from imported frame");
    std::puts("GLB: embedded texture, two slots, winding, mask, normal, relocation and source equivalence passed");
}

void checkTorus() {
    World world;
    Viewport view;
    require(world.init(128, 128, 4.0f) == 0, "torus: world init");
    world.terrain().reset(0);
    view.resize(960, 540);
    view.settings.regions = false;
    view.settings.debug_light = 0;
    view.camera.yaw = 0;
    view.camera.pitch = 0.72f;
    const Vec3 center(0, 2, 0);
    view.camera.focus(center, 9.0f);
    auto& ring = world.spawnPrimitive(PrimitiveKind::Torus, center);
    ring.scale() = Vec3(7);
    const Vec3 front = normalize(Vec3(0, 0.9f, 1));
    const Vec3 grazing = normalize(Vec3(0.25f, 0.32f, 1));
    auto check = [&](RenderMode mode) {
        for (bool soft : {false, true}) {
            view.settings.graphics.soft_shadows = soft;
            auto illuminate = [&](const Vec3& direction) {
                world.sun().direction = -direction;
                if (!world.lights().empty()) {
                    world.lights().front().position = center + direction * 9.0f;
                    world.lights().front().direction = -direction;
                }
                const auto result = view.render(world, mode);
                require(world.sun().enabled ? result.near_shadow : result.shadows.debug_slot >= 0,
                        "torus: missing shadow map");
            };
            illuminate(front);
            // 远侧内壁正对光源，采样区不包含环孔、轮廓和地面。
            int darkest = 255;
            for (int y = 175; y < 235; ++y) {
                for (int x = 390; x < 570; ++x) darkest = std::min(darkest, view.red(x, y));
            }
            if (darkest < 210) view.save("torus_failed.png");
            if (view.settings.mesh_shadows == MeshShadowMode::Adjacent && world.sun().enabled && !soft) {
                const auto corrected = view.pixels;
                view.settings.mesh_shadows = MeshShadowMode::Plane;
                illuminate(front);
                int baseline = 255;
                for (int y = 175; y < 235; ++y) for (int x = 390; x < 570; ++x)
                    baseline = std::min(baseline, view.red(x, y));
                std::printf("Torus A/B: plane=%d corrected=%d\n", baseline, darkest);
                require(baseline < darkest, "torus: baseline did not reproduce cross-edge occlusion");
                view.settings.mesh_shadows = MeshShadowMode::Adjacent;
                illuminate(front);
                require(view.pixels == corrected, "torus: switching shadow receivers altered cached visibility");
            }
            illuminate(grazing);
            std::printf("Torus: mode=%d light=%d soft=%d lit min=%d shadow=%d\n",
                        static_cast<int>(view.settings.mesh_shadows), world.sun().enabled ? -1 :
                        static_cast<int>(world.lights().front().type), soft, darkest, view.red(480, 235));
            std::fflush(stdout);
            require(darkest >= 210, "torus: false shadow on lit inner wall");
            require(view.red(480, 235) < 40 && view.red(480, 190) > 220, "torus: missing inner wall shadow edge");
        }
    };
    for (auto mode : {MeshShadowMode::Compatible, MeshShadowMode::Adjacent}) {
        view.settings.mesh_shadows = mode;
        world.sun().enabled = true;
        check(RenderMode::SunVisibility);
        world.sun().enabled = false;
        for (auto type : {LightType::Point, LightType::Spot, LightType::Directional}) {
            auto& lamp = world.addLight(type, center + front * 9.0f);
            lamp.radius = 32;
            lamp.source_radius = 0.1f;
            check(RenderMode::LocalVisibility);
            world.lights().clear();
        }
    }
}

void checkBacklitTerrain() {
    World world;
    require(world.loadScene("C:/Users/mowen/Documents/TestProject1/TestProject1_data/maps/主地图.stgmap") == 0,
            "backlit: load map");
    Viewport view;
    view.resize(960, 540);
    view.camera.yaw = -2.35f;
    view.camera.pitch = 0.34f;
    view.camera.focus(Vec3(0, 20, 0), 305);
    view.settings.regions = false;
    view.settings.graphics.aa = AntiAliasing::Off;
    view.settings.graphics.sun = SunShadows::Ground;
    view.render(world, RenderMode::Lit);
    view.save("main_lit.png");
    view.render(world, RenderMode::WorldNormal);
    view.save("main_normal.png");
    view.settings.graphics.sun = SunShadows::Off;
    view.settings.graphics.local_shadow_limit = 0;
    view.render(world, RenderMode::Lit);
    view.save("main_plain.png");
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
        if (argc == 4 && std::string(argv[1]) == "--shader-check") {
            checkShaderReload(world, view, argv[2], argv[3]);
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--sun-sky-capture") {
            checkSunSky(true);
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--mesh-benchmark") {
            benchmarkMeshes();
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--backlit") {
            checkBacklitTerrain();
            return 0;
        }
        checkMeshAssetRendering();
        checkTorus();
        checkFreeMesh();
        checkMeshContact();
        checkRaisedTerrain();
        checkSculptedGrid(world, view);
        checkSteepTerrain(world, view);
        checkTerrainTransitions(world, view);
        checkTerrainMaterialBlend(world, view);
        checkZoom(world, view);
        checkReceivers(world, view);
        checkCascades(world, view);
        checkLights(world, view);
        checkViews(world, view);
        checkCache(world, view);
        checkSelection(world, view);
        checkGraphics(world, view);
        checkAdvanced();
        checkSunSky(false);
        checkMaterials();
        checkSceneSwitch(world, view);
        if (argc == 2 && std::string(argv[1]) == "--present") checkPresentation(world, view);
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
