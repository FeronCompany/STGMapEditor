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

    dock.right_panel_collapsed_ = true;
    dock.openParamPanel();
    expect(!dock.right_panel_collapsed_ && dock.active_dock_panel_ != 3,
           "openParamPanel expands the right sidebar without activating a left tab");
    dock.openObjectBrowser();
    expect(dock.active_dock_panel_ == 3 && dock.dock_open_[3], "openObjectBrowser activates object browser dock");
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
    expect(tool.sculpt_mode_ == cec::core::SculptMode::None, "no sculpt mode is selected when entering the terrain panel");
    expect(tool.terrain_material_slot_ == -1, "terrain material slot is not selected by default");
    expect(!tool.terrain_material_paint_, "terrain material paint mode is off by default");
    expect(!tool.terrain_material_erase_, "terrain material erase brush is off by default");
    expect(!tool.terrain_material_stroke_armed_, "terrain material stroke is not armed by default");
    expect(!tool.vegetation_browser_ && !tool.vegetation_paint_ && !tool.vegetation_erase_ &&
               !tool.vegetation_stroke_armed_ && tool.vegetation_type_id_ == 0,
           "vegetation browser and brushes are off by default");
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

void testMapScriptApi() {
    using namespace cec::core;
    World world;
    expect(world.init(8, 8, 1) == 0, "world init for map script api");
    auto hero = std::make_shared<Actor>();
    hero->setName("Hero");
    world.addActor(hero);
    const int region_id = world.regions().createRegionAuto("Province");

    ScriptInterpreter interpreter;
    expect(interpreter.init() == 0, "script init for map api");
    expect(interpreter.registerNative("createGroup", [&](ScriptCallContext& context) {
               return cec::editor::scriptCreateGroup(world, context);
           }) == 0 &&
               interpreter.registerNative("getGroupName", [&](ScriptCallContext& context) {
                   return cec::editor::scriptGetGroupName(world, context);
               }) == 0 &&
               interpreter.registerNative("getGroupColor", [&](ScriptCallContext& context) {
                   return cec::editor::scriptGetGroupColor(world, context);
               }) == 0 &&
               interpreter.registerNative("setActorGroup", [&](ScriptCallContext& context) {
                   return cec::editor::scriptSetActorGroup(world, context);
               }) == 0 &&
               interpreter.registerNative("getActorGroup", [&](ScriptCallContext& context) {
                   return cec::editor::scriptGetActorGroup(world, context);
               }) == 0 &&
               interpreter.registerNative("setRegionGroup", [&](ScriptCallContext& context) {
                   return cec::editor::scriptSetRegionGroup(world, context);
               }) == 0 &&
               interpreter.registerNative("getRegionGroup", [&](ScriptCallContext& context) {
                   return cec::editor::scriptGetRegionGroup(world, context);
               }) == 0 &&
               interpreter.registerNative("expandMap", [&](ScriptCallContext& context) {
                   return cec::editor::scriptExpandMap(world, context);
               }) == 0 &&
               interpreter.registerNative("addTerrainTile", [&](ScriptCallContext& context) {
                   return cec::editor::scriptExpandMap(world, context);
               }) == 0 &&
               interpreter.registerNative("loadTerrainTile", [&](ScriptCallContext& context) {
                   return cec::editor::scriptExpandMap(world, context);
               }) == 0 &&
               interpreter.registerNative("removeMapTile", [&](ScriptCallContext& context) {
                   return cec::editor::scriptRemoveMapTile(world, context);
               }) == 0 &&
               interpreter.registerNative("removeTerrainTile", [&](ScriptCallContext& context) {
                   return cec::editor::scriptRemoveMapTile(world, context);
               }) == 0 &&
               interpreter.registerNative("deleteTerrainTile", [&](ScriptCallContext& context) {
                   return cec::editor::scriptRemoveMapTile(world, context);
               }) == 0 &&
               interpreter.registerNative("getMapSize", [&](ScriptCallContext& context) {
                   return cec::editor::scriptGetMapSize(world, context);
               }) == 0 &&
               interpreter.registerNative("getMapBounds", [&](ScriptCallContext& context) {
                   return cec::editor::scriptGetMapBounds(world, context);
               }) == 0 &&
               interpreter.registerNative("getMapTiles", [&](ScriptCallContext& context) {
                   return cec::editor::scriptGetMapTiles(world, context);
               }) == 0 &&
               interpreter.registerNative("getMapTileSize", [&](ScriptCallContext& context) {
                   return cec::editor::scriptGetMapTileSize(world, context);
               }) == 0,
           "map and group script natives register");
    const std::string source =
        "package map_api;\n"
        "var createCountry() { return ::createGroup(\"Country\"); }\n"
        "var countryName() { return ::getGroupName(\"Country\"); }\n"
        "var countryColor() { return ::getGroupColor(1); }\n"
        "var assignActor() { return ::setActorGroup(\"Hero\", \"Country\"); }\n"
        "var actorGroup() { return ::getActorGroup(\"Hero\"); }\n"
        "var assignRegion() { return ::setRegionGroup(\"Province\", \"Country\"); }\n"
        "var regionGroup() { return ::getRegionGroup(1); }\n"
        "var clearActor() { return ::setActorGroup(\"Hero\", 0); }\n"
        "var clearRegion() { return ::setRegionGroup(\"Province\", \"\"); }\n"
        "var assignMissing() { return ::setActorGroup(\"No Such Actor\", \"Country\"); }\n"
        "var assignMissingGroup() { return ::setRegionGroup(\"Province\", \"No Such Group\"); }\n"
        "var expandRight() { return ::expandMap(\"right\", 2); }\n"
        "var expandLeftTile() { return ::addTerrainTile(\"left\"); }\n"
        "var loadBottomTile() { return ::loadTerrainTile(\"bottom\"); }\n"
        "var expandBadDirection() { return ::expandMap(\"upward\"); }\n"
        "var expandBadTiles() { return ::expandMap(\"right\", 0); }\n"
        "var mapSize() { return ::getMapSize(); }\n"
        "var mapBounds() { return ::getMapBounds(); }\n"
        "var mapTiles() { return ::getMapTiles(); }\n"
        "var tileSize() { return ::getMapTileSize(); }\n"
        "var removeLeft() { return ::removeMapTile(\"left\"); }\n"
        "var removeBottom() { return ::deleteTerrainTile(\"bottom\"); }\n"
        "var removeLast() { return ::removeTerrainTile(\"bottom\"); }\n"
        "var removeRightTwo() { return ::removeMapTile(\"right\", 2); }\n"
        "var removeBadDirection() { return ::removeMapTile(\"sideways\"); }\n"
        "var removeBadTiles() { return ::removeMapTile(\"right\", 0); }\n";
    expect(interpreter.loadSource("map_api.pdscript", source) == 0, "map script source loads");
    ScriptValue result;
    expect(interpreter.runFunction("createCountry", {}, &result) == 0 && result.isInt() && result.asInt() == 1,
           "script creates a group and receives its id");
    expect(interpreter.runFunction("countryName", {}, &result) == 0 && result.isString() &&
               result.asString() == "Country",
           "script reads a group name by id or name");
    expect(interpreter.runFunction("countryColor", {}, &result) == 0 && result.isArray() &&
               result.asArray().size() == 3,
           "script reads a group color");
    expect(interpreter.runFunction("assignActor", {}, &result) == 0 && result.asBool() &&
               world.findActor(1)->groupId() == 1,
           "script assigns an actor to a group by name");
    expect(interpreter.runFunction("actorGroup", {}, &result) == 0 && result.asInt() == 1,
           "script reads the actor group id");
    expect(interpreter.runFunction("assignRegion", {}, &result) == 0 && result.asBool() &&
               world.regions().find(region_id)->group_id == 1,
           "script assigns an administrative region to a group by name");
    expect(interpreter.runFunction("regionGroup", {}, &result) == 0 && result.asInt() == 1,
           "script reads the region group id");
    expect(interpreter.runFunction("assignMissing", {}, &result) != 0, "script rejects a missing actor for group");
    expect(interpreter.runFunction("assignMissingGroup", {}, &result) != 0,
           "script rejects assigning a missing group");
    expect(interpreter.runFunction("clearActor", {}, &result) == 0 && world.findActor(1)->groupId() == 0,
           "script clears an actor group with 0");
    expect(interpreter.runFunction("clearRegion", {}, &result) == 0 &&
               world.regions().find(region_id)->group_id == 0,
           "script clears a region group with an empty string");
    expect(interpreter.runFunction("expandRight", {}, &result) == 0 && world.terrain().cellsX() == 24 &&
               world.tilesX() == 3 && world.terrain().cellsZ() == 8,
           "script expands the map by multiple tiles on the right");
    expect(interpreter.runFunction("expandLeftTile", {}, &result) == 0 && world.terrain().cellsX() == 32 &&
               world.terrain().cellsZ() == 8 && world.tilesX() == 4 && world.tilesZ() == 1 &&
               std::fabs(world.terrain().originX() + 12.0f) < 1e-4f,
           "addTerrainTile alias expands a tile on the left");
    expect(interpreter.runFunction("expandBadDirection", {}, &result) != 0 &&
               interpreter.runFunction("expandBadTiles", {}, &result) != 0 && world.terrain().cellsX() == 32 &&
               world.terrain().cellsZ() == 8,
           "script rejects invalid map expansion arguments without changing the map");
    expect(interpreter.runFunction("loadBottomTile", {}, &result) == 0 && world.terrain().cellsZ() == 16 &&
               world.tilesZ() == 2,
           "loadTerrainTile alias expands a tile on the bottom");
    expect(interpreter.runFunction("mapSize", {}, &result) == 0 && result.isArray() &&
               result.asArray().size() == 2 && result.asArray()[0].asInt() == 32 &&
               result.asArray()[1].asInt() == 16,
           "script reads the expanded map cell size");
    expect(interpreter.runFunction("mapTiles", {}, &result) == 0 && result.isArray() &&
               result.asArray()[0].asInt() == 4 && result.asArray()[1].asInt() == 2,
           "script reads the expanded tile counts");
    expect(interpreter.runFunction("tileSize", {}, &result) == 0 && result.isArray() &&
               result.asArray()[0].asInt() == 8 && result.asArray()[1].asInt() == 8,
           "script reads the logical tile cell size");
    expect(interpreter.runFunction("mapBounds", {}, &result) == 0 && result.isArray() &&
               result.asArray().size() == 4 && std::fabs(result.asArray()[0].asDouble() + 12.0) < 1e-4 &&
               std::fabs(result.asArray()[1].asDouble() + 4.0) < 1e-4 &&
               std::fabs(result.asArray()[2].asDouble() - 32.0) < 1e-4 &&
               std::fabs(result.asArray()[3].asDouble() - 16.0) < 1e-4,
           "script reads expanded map world bounds");
    expect(interpreter.runFunction("removeBadDirection", {}, &result) != 0 &&
               interpreter.runFunction("removeBadTiles", {}, &result) != 0 && world.terrain().cellsX() == 32 &&
               world.terrain().cellsZ() == 16,
           "script rejects invalid tile removal arguments without changing the map");
    expect(interpreter.runFunction("removeLeft", {}, &result) == 0 && world.terrain().cellsX() == 24 &&
               world.terrain().cellsZ() == 16 && world.tilesX() == 3 && world.tilesZ() == 2 &&
               std::fabs(world.terrain().originX() + 4.0f) < 1e-4f && world.tileOriginX() == 0,
           "script removes a left tile and keeps the remaining world placement");
    expect(interpreter.runFunction("removeBottom", {}, &result) == 0 && world.terrain().cellsX() == 24 &&
               world.terrain().cellsZ() == 8 && world.tilesX() == 3 && world.tilesZ() == 1 &&
               std::fabs(world.terrain().originZ() + 4.0f) < 1e-4f,
           "deleteTerrainTile alias removes a bottom tile");
    expect(interpreter.runFunction("removeLast", {}, &result) != 0 && world.terrain().cellsZ() == 8 &&
               world.tilesZ() == 1,
           "script refuses to remove the last tile on an axis");
    expect(interpreter.runFunction("removeRightTwo", {}, &result) == 0 && world.terrain().cellsX() == 8 &&
               world.tilesX() == 1 && std::fabs(world.terrain().originX() + 4.0f) < 1e-4f,
           "script removes multiple right tiles while preserving the left tile");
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
    testMapScriptApi();
    if (g_failures > 0) {
        std::printf("editor_logic_check: %d failure(s) / %d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("editor_logic_check: %d checks passed\n", g_checks);
    return 0;
}
