#pragma once

#include <optional>
#include "editor/EditorTypes.h"
#include "math/Math.h"

namespace cec {
namespace core {
class Rasterizer;
struct Mesh;
}

namespace editor {
  class EditorDocument;
  class ViewportGizmoOverlay;
  class InteractionController;
  struct EditorLayout;
  class MaterialService;
  class PlacementController;
  class EditorPreferences;
  class SelectionState;
  class ToolState;
  struct EditorViewState;

struct EditorContext;

// 绘制网格体的三角布线：顶点沿法线略微外扩；关闭深度测试时区分正面与背面。
void drawMeshWireframeEdges(core::Rasterizer& rasterizer, const core::Mesh& mesh, const core::Mat4& model,
                            const core::Vec3& eye, const core::Vec3& color, float front_alpha, float back_alpha,
                            bool depth_test, float pixel_offset);

// 视口场景渲染与叠加层绘制（网格、放置虚影、选择/灯光/天空图标、轴向指示器）。
class ViewportOverlayRenderer {
public:
    void bindContext(EditorContext& ctx);
    void renderScene();
    void drawTerrainGrid();
    void drawSceneOverlay();
    void drawMeshWireframes();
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
    void drawSelectedTileOutline();
    void drawLightPlacementGhost();
    void drawPrimitivePlacementGhost();
    void drawPlacementArrow(float arrow_len);
    void drawSkyCloud(float scale, const core::Vec3& color, bool depth_test, const core::Vec3& center, float size,
                      const core::Vec3& cam_right, const core::Vec3& cam_up, const core::Vec3& cam_fwd);
    void drawSkySelectionDashes(const core::Vec3& center, float size, const core::Vec3& cam_right,
                                const core::Vec3& cam_up);
    struct Context {
        EditorDocument& document;
        core::FrameBuffer& frame;
        ViewportGizmoOverlay& gizmo;
        core::InputState& input;
        InteractionController& interaction;
        EditorLayout& layout;
        MaterialService& materials;
        PlacementController& placement;
        EditorPreferences& preferences;
        core::Rasterizer& rasterizer;
        SelectionState& selection;
        ToolState& tool;
        core::Ui& ui;
        EditorViewState& view;
        core::Win32Window& window;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec
