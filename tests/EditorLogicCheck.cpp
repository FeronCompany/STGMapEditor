#include <cstdio>
#include <cmath>
#include <memory>
#include <string>

#include "editor/EditorLayout.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/PlacementState.h"
#include "editor/DockState.h"
#include "editor/EditorTypes.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorViewState.h"
#include "editor/PlayerController.h"
#include "editor/ProjectModule.h"
#include "input/KeyBindings.h"
#include "platform/Window.h"
#include "script/ScriptInterpreter.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/Project.h"
#include "scene/World.h"

namespace {

int g_checks = 0;
int g_failures = 0;

void expect(bool condition, const char* message) {
    ++g_checks;
    if (condition) return;
    ++g_failures;
    std::printf("FAIL: %s\n", message);
}

void testSelectionState() {
    cec::editor::SelectionState selection;
    expect(selection.selected_object_id_ == 0, "object defaults to 0");
    expect(selection.selected_light_ == -1, "light defaults to -1");
    expect(!selection.sun_selected_ && !selection.sky_selected_, "sun/sky default false");

    selection.selectObject(7);
    expect(selection.selected_object_id_ == 7, "object selected");
    expect(selection.selected_light_ == -1 && !selection.sun_selected_ && !selection.sky_selected_,
           "object selection clears other targets");

    selection.selectLight(3);
    expect(selection.selected_light_ == 3 && selection.selected_object_id_ == 0 &&
               !selection.sun_selected_ && !selection.sky_selected_,
           "light selection clears other targets");

    selection.selectSun();
    expect(selection.sun_selected_ && selection.selected_light_ == -1 && selection.selected_object_id_ == 0,
           "sun selection clears object/light");

    selection.selectSky();
    expect(selection.sky_selected_ && !selection.sun_selected_ && selection.selected_light_ == -1 &&
               selection.selected_object_id_ == 0,
           "sky selection clears other targets");

    selection.selectObject(11);
    selection.clearObjectAndLight();
    expect(selection.selected_object_id_ == 0 && selection.selected_light_ == -1,
           "clearObjectAndLight clears object and light");

    selection.selectObject(9);
    selection.clear();
    expect(selection.selected_object_id_ == 0 && selection.selected_light_ == -1 && !selection.sun_selected_ &&
               !selection.sky_selected_,
           "clear clears all targets");
}

void testPlacementState() {
    cec::editor::PlacementState placement;
    placement.place_enabled_ = true;
    placement.place_collision_volume_ = true;
    placement.place_camera_actor_ = true;
    placement.place_custom_class_key_ = "MyClass";
    placement.place_size_ = 12.0f;
    placement.place_rotation_y_ = 0.5f;
    expect(placement.active(), "placement active after enable");
    placement.cancel();
    expect(!placement.active(), "placement inactive after cancel");
    expect(!placement.place_collision_volume_, "placement cancel clears collision flag");
    expect(!placement.place_camera_actor_, "placement cancel clears camera flag");
    expect(placement.place_custom_class_key_.empty(), "placement cancel clears custom class");
}

void testDockState() {
    cec::editor::ToolState tool;
    cec::editor::DockState dock;
    dock.bind(&tool);

    tool.tool_ = cec::editor::ToolMode::Terrain;
    dock.active_dock_panel_ = 2;
    dock.normalizeDockPanels();
    expect(dock.active_dock_panel_ == 2, "normalize keeps valid active dock");

    dock.dock_open_[2] = false;
    dock.active_dock_panel_ = 2;
    dock.normalizeDockPanels();
    expect(dock.active_dock_panel_ == 0, "normalize falls back to current tool dock");
    expect(tool.tool_ == cec::editor::ToolMode::Terrain, "normalize keeps current tool mode");

    tool.tool_ = cec::editor::ToolMode::Object;
    dock.openDockPanel(cec::editor::ToolMode::Region);
    expect(dock.active_dock_panel_ == 1, "openDockPanel activates target panel");
    expect(tool.tool_ == cec::editor::ToolMode::Region, "openDockPanel updates tool mode");
    expect(dock.dock_open_[1], "openDockPanel opens target dock");

    dock.closeDockPanel(cec::editor::ToolMode::Region);
    expect(!dock.dock_open_[1], "closeDockPanel closes target dock");
    expect(dock.active_dock_panel_ == 0, "closing active tool dock picks first open dock");
    expect(tool.tool_ == cec::editor::ToolMode::Terrain, "fallback updates tool to first open tool dock");

    dock.openParamPanel();
    expect(dock.active_dock_panel_ == 3 && dock.dock_open_[3], "openParamPanel activates param dock");
    dock.openMaterialBrowser();
    expect(dock.active_dock_panel_ == 4 && dock.dock_open_[4], "openMaterialBrowser activates material dock");
    dock.closeDockPanelAt(4);
    expect(!dock.dock_open_[4], "closeDockPanelAt closes specified dock");
    expect(dock.active_dock_panel_ == 0, "closing active material dock falls back to open tool dock");
}

void testLayoutAndTypes() {
    cec::editor::EditorRect rect{10, 20, 100, 50};
    expect(rect.contains(10, 20), "rect contains top-left corner");
    expect(rect.contains(109, 69), "rect contains bottom-right inclusive pixel");
    expect(!rect.contains(110, 20), "rect excludes right edge");
    expect(!rect.contains(10, 70), "rect excludes bottom edge");

    cec::editor::EditorLayout layout;
    expect(layout.canvas_.w == 0 && layout.canvas_.h == 0, "layout rects default to zero");
    expect(static_cast<int>(cec::editor::ToolMode::Terrain) != static_cast<int>(cec::editor::ToolMode::Region),
           "tool mode enum values are distinct");
    cec::editor::EditorViewState view;
    expect(view.show_audio_ranges_ && view.show_camera_angle_guides_ && !view.show_mesh_wireframe_ && !view.show_xray_,
           "audio range and camera angle viewport helpers default to on; mesh wireframe and x-ray default to off");
    cec::editor::EditorPreferences::UserSettings user_settings;
    expect(!user_settings.viewport_show_colliders && !user_settings.viewport_show_object_outlines &&
               user_settings.viewport_show_map_grid && user_settings.viewport_show_audio_ranges &&
               user_settings.viewport_show_camera_angle_guides && !user_settings.viewport_show_mesh_wireframe &&
               !user_settings.viewport_show_xray,
           "viewport display user preference defaults");
}

void testTerrainMaterialBrushDefaults() {
    cec::editor::ToolState tool;
    expect(tool.terrain_material_slot_ == -1, "terrain material slot is not selected by default");
    expect(!tool.terrain_material_paint_, "terrain material paint mode is off by default");
    expect(!tool.terrain_material_erase_, "terrain material erase brush is off by default");
    expect(!tool.terrain_material_stroke_armed_, "terrain material stroke is not armed by default");
    expect(tool.brush_radius_ > 0.0f && tool.brush_strength_ > 0.0f, "brush radius/strength have defaults");
}

void testPlayerController() {
    cec::core::World world;
    expect(world.init(16, 16, 1) == 0, "world init for player controller");
    auto player = std::make_shared<cec::core::PlayerActor>(cec::core::Vec3(0.0f, 0.9f, 0.0f));
    world.addActor(player);
    cec::core::InputState input;
    cec::editor::PlayerController controller;
    cec::core::PlayerKeyBindings bindings;
    expect(bindings.get(cec::core::PlayerAction::Forward).key == 'W' &&
               bindings.get(cec::core::PlayerAction::Sprint).key == 0x10,
           "player key bindings default to WASD and Shift");
    input.key_down['W'] = true;
    expect(controller.update(world, input, 1.0f, bindings), "player controller binds PlayerActor");
    expect(std::fabs(player->position().z - 4.0f) < 1e-4f, "W moves player forward");
    expect(std::fabs(player->position().y - 0.9f) < 1e-4f, "player stays on the ground plane");
    input.key_down['W'] = false;
    input.key_down['D'] = true;
    controller.update(world, input, 0.5f, bindings);
    expect(std::fabs(player->position().x + 2.0f) < 1e-3f && std::fabs(player->position().z - 4.0f) < 1e-3f,
           "D strafes player right");
    input.key_down['D'] = false;
    input.mouse.delta_x = 100;
    input.mouse.delta_y = 50;
    controller.update(world, input, 0.0f, bindings);
    expect(player->rotation().y < -0.2f, "mouse horizontal movement turns player yaw");
    auto* camera = player->getComponent<cec::core::CameraComponent>();
    expect(camera != nullptr && camera->localRotation().x > 0.1f, "mouse vertical movement pitches camera");
    input.mouse.delta_x = 0;
    input.mouse.delta_y = 0;
    const cec::core::Vec3 before_sprint = player->position();
    input.key_down['W'] = true;
    input.shift = true;
    controller.update(world, input, 1.0f, bindings);
    expect(std::fabs(cec::core::length(player->position() - before_sprint) - 7.0f) < 0.02f,
           "shift sprints at higher speed");
    controller.reset();
    input.key_down['W'] = false;
    input.shift = false;
    cec::core::Vec3 before_reset = player->position();
    input.key_down['S'] = true;
    expect(controller.update(world, input, 1.0f, bindings), "controller rebinds after reset");
    expect(cec::core::length(player->position() - before_reset) > 0.0f, "controller moves again after reset");

    cec::core::KeyChord shift_chord;
    expect(cec::core::KeyChord::parse("Shift", &shift_chord) && shift_chord.key == 0x10 && !shift_chord.shift,
           "modifier-only player binding parses");
    expect(shift_chord.toString() == "Shift", "modifier-only player binding formats as Shift");
    bindings.set(cec::core::PlayerAction::Forward, cec::core::KeyChord{0x26, false, false, false});
    input.key_down['S'] = false;
    input.key_down['W'] = true;
    const cec::core::Vec3 before_rebind = player->position();
    controller.reset();
    controller.update(world, input, 1.0f, bindings);
    expect(cec::core::length(player->position() - before_rebind) < 1e-4f,
           "old key no longer moves after rebinding Forward");
    input.key_down['W'] = false;
    input.key_down[0x26] = true;
    controller.update(world, input, 1.0f, bindings);
    expect(cec::core::length(player->position() - before_rebind) > 0.1f,
           "project binding key moves player");
    cec::core::Project project;
    project.playerBindings().set(cec::core::PlayerAction::Forward, cec::core::KeyChord{0x26, false, false, false});
    const std::string project_text = project.saveToString();
    expect(project_text.find("player_bind \"Forward\" \"Up\"") != std::string::npos,
           "project serializes player key binding");
}

void testCameraScriptApi() {
    using namespace cec::core;
    World world;
    expect(world.init(8, 8, 1) == 0, "world init for camera script api");
    auto camera_actor = std::make_shared<CameraActor>();
    camera_actor->setName("Shot Camera");
    const int camera_id = world.addActor(camera_actor).id();
    auto plain_actor = std::make_shared<Actor>();
    plain_actor->setName("Plain Actor");
    world.addActor(plain_actor);

    int active_camera_id = 0;
    ScriptInterpreter interpreter;
    expect(interpreter.init() == 0, "script init for camera api");
    expect(interpreter.registerNative("setMainViewportCamera",
                                      [&](ScriptCallContext& context) {
                                          return cec::editor::scriptSetMainViewportCamera(world, context,
                                                                                          &active_camera_id);
                                      }) == 0,
           "camera script native registers");
    const std::string source =
        "package camera_api;\n"
        "var useByName() { ::setMainViewportCamera(\"Shot Camera\"); }\n"
        "var useById() { ::setMainViewportCamera(" +
        std::to_string(camera_id) +
        "); }\n"
        "var useMissing() { ::setMainViewportCamera(\"No Such Camera\"); }\n"
        "var useWithoutCamera() { ::setMainViewportCamera(\"Plain Actor\"); }\n"
        "var restoreDefault() { ::setMainViewportCamera(0); }\n"
        "var restoreByEmpty() { ::setMainViewportCamera(\"\"); }\n";
    expect(interpreter.loadSource("camera_api.pdscript", source) == 0, "camera script source loads");
    expect(interpreter.runFunction("useByName", {}) == 0 && active_camera_id == camera_id,
           "script switches main viewport camera by actor name");
    active_camera_id = 0;
    expect(interpreter.runFunction("useById", {}) == 0 && active_camera_id == camera_id,
           "script switches main viewport camera by actor id");
    expect(interpreter.runFunction("useMissing", {}) != 0 && active_camera_id == camera_id,
           "script rejects missing camera actor without changing active camera");
    expect(interpreter.runFunction("useWithoutCamera", {}) != 0 && active_camera_id == camera_id,
           "script rejects actor without camera component");
    expect(interpreter.runFunction("restoreDefault", {}) == 0 && active_camera_id == 0,
           "script restores default main viewport camera");
    expect(interpreter.runFunction("useByName", {}) == 0 && active_camera_id == camera_id, "camera reactivates");
    expect(interpreter.runFunction("restoreByEmpty", {}) == 0 && active_camera_id == 0,
           "empty actor name restores default main viewport camera");
    interpreter.destroy();
}

}  // namespace

int main() {
    testSelectionState();
    testPlacementState();
    testDockState();
    testLayoutAndTypes();
    testTerrainMaterialBrushDefaults();
    testPlayerController();
    testCameraScriptApi();
    if (g_failures > 0) {
        std::printf("editor_logic_check: %d failure(s) / %d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("editor_logic_check: %d checks passed\n", g_checks);
    return 0;
}
