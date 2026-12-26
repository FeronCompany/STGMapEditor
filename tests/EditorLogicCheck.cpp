#include <cstdio>
#include <string>

#include "editor/EditorLayout.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/PlacementState.h"
#include "editor/DockState.h"
#include "editor/EditorTypes.h"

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
    placement.place_custom_class_key_ = "MyClass";
    placement.place_size_ = 12.0f;
    placement.place_rotation_y_ = 0.5f;
    expect(placement.active(), "placement active after enable");
    placement.cancel();
    expect(!placement.active(), "placement inactive after cancel");
    expect(!placement.place_collision_volume_, "placement cancel clears collision flag");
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
}

void testTerrainMaterialBrushDefaults() {
    cec::editor::ToolState tool;
    expect(tool.terrain_material_slot_ == -1, "terrain material slot is not selected by default");
    expect(!tool.terrain_material_paint_, "terrain material paint mode is off by default");
    expect(!tool.terrain_material_erase_, "terrain material erase brush is off by default");
    expect(!tool.terrain_material_stroke_armed_, "terrain material stroke is not armed by default");
    expect(tool.brush_radius_ > 0.0f && tool.brush_strength_ > 0.0f, "brush radius/strength have defaults");
}

}  // namespace

int main() {
    testSelectionState();
    testPlacementState();
    testDockState();
    testLayoutAndTypes();
    testTerrainMaterialBrushDefaults();
    if (g_failures > 0) {
        std::printf("editor_logic_check: %d failure(s) / %d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("editor_logic_check: %d checks passed\n", g_checks);
    return 0;
}