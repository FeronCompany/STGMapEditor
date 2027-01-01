#pragma once

namespace cec {
namespace core {
  struct InputState;
}
}

#include <optional>
#include "editor/EditorTypes.h"
#include "editor/TransformGizmo.h"
#include "math/Math.h"

namespace cec {
namespace editor {
  class DockState;
  class EditorDocument;
  class ViewportGizmoOverlay;
  class EditorHistory;
  struct EditorLayout;
  class ViewportOverlayRenderer;
  class ScenePicker;
  class PlacementController;
  class SelectionState;
  class EditorStatus;
  class SunSkyController;
  class ToolState;
  struct EditorViewState;

struct EditorContext;

// 交互模式：互斥的拖拽/放置阶段，替代并行布尔开关。
enum class InteractionMode {
    None,
    ObjectDrag,
    GizmoDrag,
    LightPress,
    LightMove,
    LightRadius,
    LightDirection,
    CameraFov
};

// 画布交互控制器：悬停/拾取、对象与光源拖拽、gizmo 状态及工具操作。
class InteractionController {
public:
    bool hover_valid_ = false;
    core::Vec3 hover_point_ = core::Vec3(0.0f);
    int hover_region_id_ = 0;
    int hover_object_id_ = 0;
    bool sky_icon_hover_ = false;
    InteractionMode mode_ = InteractionMode::None;

    core::Vec3 drag_start_object_pos_ = core::Vec3(0.0f);
    core::Vec3 drag_start_hit_ = core::Vec3(0.0f);

    int gizmo_axis_ = -1;
    int gizmo_drag_axis_ = -1;
    bool gizmo_drag_undo_ = false;
    bool gizmo_drag_direction_ = false;
    TransformGizmoDragState gizmo_drag_state_;
    core::Vec3 gizmo_start_pos_ = core::Vec3(0.0f);
    core::Vec3 gizmo_start_scale_ = core::Vec3(1.0f);
    core::Vec3 gizmo_start_rot_ = core::Vec3(0.0f);

    bool light_direction_drag_moved_ = false;
    bool light_direction_drag_undo_ = false;
    int light_direction_drag_x_ = 0;
    int light_direction_drag_y_ = 0;
    core::Vec3 light_direction_drag_start_ = core::Vec3(0.0f, -1.0f, 0.0f);
    bool light_drag_undo_ = false;
    float light_drag_accum_ = 0.0f;
    core::Vec3 light_drag_offset_ = core::Vec3(0.0f, 12.0f, 0.0f);
    bool light_radius_undo_ = false;
    bool light_axes_hidden_ = false;

    void bindContext(EditorContext& ctx);
    InteractionMode mode() const { return mode_; }
    bool anyDragActive() const { return mode_ != InteractionMode::None; }
    bool objectDragging() const { return mode_ == InteractionMode::ObjectDrag; }
    bool gizmoDragging() const { return mode_ == InteractionMode::GizmoDrag; }
    bool lightDragging() const {
        return mode_ == InteractionMode::LightPress || mode_ == InteractionMode::LightMove;
    }
    bool lightRadiusDragging() const { return mode_ == InteractionMode::LightRadius; }
    bool lightDirectionDragging() const { return mode_ == InteractionMode::LightDirection; }
    bool cameraFovDragging() const { return mode_ == InteractionMode::CameraFov; }
    void reset();

    void applyTerrainStroke();
    void applyTerrainMaterialStroke();
    void applyVegetationStroke();
    void applyRegionStroke();
    void handleObjectTool();
    void deleteSelectedObject();
    void deleteSelectedLight();

private:
    bool updateActiveDrag(int canvas_x, int canvas_y, int light_count);
    void updateLightRadiusDrag(int canvas_x, int canvas_y, int light_count);
    void updateLightDirectionDrag(int light_count);
    void updateCameraFovDrag(int canvas_x, int canvas_y);
    void handleOutsideCanvas();
    bool handleSunDirectionInput(int canvas_x, int canvas_y);
    bool updateLightMoveDrag(int light_count);
    bool handleGizmoHoverAndDrag(int canvas_x, int canvas_y);
    bool handlePress(int canvas_x, int canvas_y, int light_count);
    bool handleSkyIconClick(int canvas_x, int canvas_y);
    bool handleSunHandleClick(int canvas_x, int canvas_y);
    bool handleLightDirectionHandleClick(int canvas_x, int canvas_y, int light_count);
    bool handleCameraFovHandleClick(int canvas_x, int canvas_y);
    bool handleGizmoClick(int canvas_x, int canvas_y);
    bool handleLightRangeHandleClick(int canvas_x, int canvas_y, int light_count);
    bool handleShiftAddLight(int light_count);
    bool handlePickOrPlaceClick(int canvas_x, int canvas_y, int light_count);
    void clearSelectionOnEmptyClick();
    void updateObjectDrag();
    void resetReleaseState();

    struct Context {
        DockState& dock;
        EditorDocument& document;
        ViewportGizmoOverlay& gizmo;
        EditorHistory& history;
        core::InputState& input;
        EditorLayout& layout;
        ViewportOverlayRenderer& overlay;
        ScenePicker& picker;
        PlacementController& placement;
        SelectionState& selection;
        EditorStatus& status;
        SunSkyController& sun_sky;
        ToolState& tool;
        EditorViewState& view;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
    bool camera_fov_undo_ = false;
    float camera_fov_drag_start_tan_ = 1.0f;
    float camera_fov_drag_start_pixels_ = 0.0f;
};

}  // namespace editor
}  // namespace cec
