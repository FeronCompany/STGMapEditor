#pragma once

#include "editor/EditorTypes.h"
#include "math/Math.h"

namespace cec {
namespace editor {

struct EditorContext;

// 视口场景渲染与叠加层绘制（网格、放置虚影、选择/灯光/天空图标、轴向指示器）。
class ViewportOverlayRenderer {
public:
    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    void renderScene();
    void drawTerrainGrid();
    void drawSceneOverlay();
    void drawBrushRing();
    core::Vec3 lightPlacementPosition() const;
    void drawPlacementGhost();
    void drawSelectionGizmo();
    void drawCameraGizmos();
    void drawLightGizmos();
    // 范围音源的编辑器音频范围标识：按最大可听距离绘制球面线框。
    void drawAudioRangeGizmos();
    void drawSkyIcon();
    void drawAxisIndicator();

private:
    void drawCustomPlacementGhost();
    void drawLightPlacementGhost();
    void drawPrimitivePlacementGhost();
    void drawPlacementArrow(float arrow_len);
    void drawSkyCloud(float scale, const core::Vec3& color, bool depth_test, const core::Vec3& center, float size,
                      const core::Vec3& cam_right, const core::Vec3& cam_up, const core::Vec3& cam_fwd);
    void drawSkySelectionDashes(const core::Vec3& center, float size, const core::Vec3& cam_right,
                                const core::Vec3& cam_up);
    EditorContext* ctx_ = nullptr;
};

}  // namespace editor
}  // namespace cec
