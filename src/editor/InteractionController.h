#pragma once

#include <string>

#include "editor/TransformGizmo.h"
#include "editor/EditorTypes.h"
#include "math/Math.h"

namespace cec {
namespace editor {

struct EditorContext;

// 画布交互控制器：悬停/拾取、对象与光源拖拽、gizmo 状态及工具操作。
class InteractionController {
public:
    bool hover_valid_ = false;
    core::Vec3 hover_point_ = core::Vec3(0.0f);
    int hover_region_id_ = 0;
    int hover_object_id_ = 0;
    bool sky_icon_hover_ = false;

    bool dragging_object_ = false;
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

    bool dragging_light_ = false;
    bool light_direction_drag_ = false;
    bool light_direction_drag_moved_ = false;
    bool light_direction_drag_undo_ = false;
    int light_direction_drag_x_ = 0;
    int light_direction_drag_y_ = 0;
    core::Vec3 light_direction_drag_start_ = core::Vec3(0.0f, -1.0f, 0.0f);
    bool light_drag_active_ = false;
    bool light_drag_undo_ = false;
    float light_drag_accum_ = 0.0f;
    core::Vec3 light_drag_offset_ = core::Vec3(0.0f, 12.0f, 0.0f);
    bool dragging_light_radius_ = false;
    bool light_radius_undo_ = false;
    bool light_axes_hidden_ = false;

    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    void applyTerrainStroke();
    void applyRegionStroke();
    void handleObjectTool();
    void deleteSelectedObject();
    void deleteSelectedLight();
    bool pickLight(int canvas_x, int canvas_y, int* out_light_index) const;
    bool pickObject(int canvas_x, int canvas_y, int* out_object_id) const;
    int pickHoverObject(int canvas_x, int canvas_y) const;

private:
    EditorContext* ctx_ = nullptr;
};

}  // namespace editor
}  // namespace cec