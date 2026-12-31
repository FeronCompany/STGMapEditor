#pragma once

#include <optional>
#include "math/Math.h"
#include "editor/TransformGizmo.h"
#include "render/Rasterizer.h"

namespace cec {
namespace core {
class Actor;
class CameraComponent;
}
namespace editor {
  class EditorDocument;
  class EditorHistory;
  class InteractionController;
  struct EditorLayout;
  class ScenePicker;
  class SelectionState;
  class EditorStatus;
  class SunSkyController;
  class ToolState;
  struct EditorViewState;

struct EditorContext;

constexpr int kCameraAimHandleBase = 100;

struct CameraFovHandleScreen {
    float center_x = 0.0f;
    float center_y = 0.0f;
    float unit_x = 0.0f;
    float unit_y = 0.0f;
    float handle_x = 0.0f;
    float handle_y = 0.0f;
};

// 视口 gizmo/太阳手柄几何与拖动计算（绘制与命中判定）。
class ViewportGizmoOverlay {
public:
    void bindContext(EditorContext& ctx);
    bool lightRangeHandleScreen(float* out_cx, float* out_cy, float* out_hx, float* out_hy, float* out_ppm) const;
    float lightDirectionHandleLength(const core::Vec3& position) const;
    bool lightDirectionHandleScreen(float* out_hx, float* out_hy) const;
    core::Actor* selectedRootCameraActor() const;
    core::CameraComponent* selectedRootCamera() const;
    float cameraGizmoDepth(const core::Vec3& origin) const;
    float cameraDirectionHandleLength(const core::Vec3& origin) const;
    bool cameraAimGizmoFrame(TransformGizmoFrame* out) const;
    bool cameraFovHandleScreen(CameraFovHandleScreen* out) const;
    float gizmoLength(const core::Vec3& center) const;
    core::Vec3 sunOrbitCenter() const;
    core::Vec3 sunToSunDir() const;
    core::Vec3 sunUpTiltDir(float north_south_deg) const;
    core::Vec3 sunIconCenter() const;
    core::Vec3 skyIconCenter() const;
    float skyIconWorldSize() const;
    bool skyIconScreen(float* out_cx, float* out_cy, float* out_radius) const;
    bool hitSkyIcon(int canvas_x, int canvas_y) const;
    float sunDirectionHandleLength() const;
    core::Vec3 sunDirectionHandleWorld() const;
    core::Vec3 sunNorthSouthKnobWorld() const;
    bool sunDirectionHandleScreen(float* out_hx, float* out_hy) const;
    bool sunRingAngleAt(int ring, int canvas_x, int canvas_y, float* out_angle) const;
    bool hitSunRing(int canvas_x, int canvas_y, int* out_ring) const;
    void beginSunRingDrag(int ring, int canvas_x, int canvas_y);
    void updateSunRingDrag(int canvas_x, int canvas_y);
    void drawSunDirectionRings();
    bool selectedTransformCenter(core::Vec3* out_center, bool* out_is_light) const;
    bool selectedTransformEditable(core::Vec3** out_pos, core::Vec3** out_rot, core::Vec3** out_scale,
                                   bool* out_is_light);
    core::Light* selectedDirectionLight();
    void drawTransformGizmo();
    int pickGizmoAxis(int canvas_x, int canvas_y) const;
    void beginGizmoDrag(int axis, int canvas_x, int canvas_y);
    void updateGizmoDrag(int canvas_x, int canvas_y);

private:
    void applyGizmoMove(core::Vec3* pos, bool is_light, const TransformGizmoDelta& delta);
    void applyGizmoScale(core::Vec3* scale, int axis, const TransformGizmoDelta& delta);
    void applyGizmoRotate(core::Vec3* rot, int axis, const TransformGizmoDelta& delta);

    // disabled

private:
    struct Context {
        EditorDocument& document;
        EditorHistory& history;
        core::InputState& input;
        InteractionController& interaction;
        EditorLayout& layout;
        ScenePicker& picker;
        core::Rasterizer& rasterizer;
        SelectionState& selection;
        EditorStatus& status;
        SunSkyController& sun_sky;
        ToolState& tool;
        EditorViewState& view;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec
