#pragma once

#include <string>

#include "editor/EditorTypes.h"
#include "math/Math.h"

namespace cec {
namespace editor {

struct EditorContext;

// 视口渲染、gizmo/图标几何辅助与拾取投影。
class ViewportController {
public:
    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }

    bool projectToCanvas(const core::Vec3& world, float* out_x, float* out_y) const;
    bool lightRangeHandleScreen(float* out_cx, float* out_cy, float* out_hx, float* out_hy, float* out_ppm) const;
    float lightDirectionHandleLength(const core::Vec3& position) const;
    bool lightDirectionHandleScreen(float* out_hx, float* out_hy) const;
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
    bool selectedTransformCenter(core::Vec3* out_center, bool* out_is_light) const;
    bool selectedTransformEditable(core::Vec3** out_pos, core::Vec3** out_rot, core::Vec3** out_scale,
                                   bool* out_is_light);
    core::Light* selectedDirectionLight();
    int pickGizmoAxis(int canvas_x, int canvas_y) const;
    void beginGizmoDrag(int axis, int canvas_x, int canvas_y);
    void updateGizmoDrag(int canvas_x, int canvas_y);

    void renderScene();
    void drawTerrainGrid();
    void drawSceneOverlay();
    void drawBrushRing();
    core::Vec3 lightPlacementPosition() const;
    void drawPlacementGhost();
    void drawSelectionGizmo();
    void drawLightGizmos();
    void drawSkyIcon();
    void drawSunDirectionRings();
    void drawTransformGizmo();
    void drawAxisIndicator();
    void exportRenderStats();
    void exportScreenshot(const std::string& path);

private:
    EditorContext* ctx_ = nullptr;
};

}  // namespace editor
}  // namespace cec