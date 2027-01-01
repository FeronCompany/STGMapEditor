#pragma once

namespace cec {
namespace core {
struct InputState;
class Rasterizer;
}
namespace editor {

class EditorDocument;
class EditorPreferences;
class SelectionState;
class ToolState;
class PlacementController;
class EditorSession;
class EditorHistory;
class EditorStatus;
class ProjectWorkflow;
class ScenePicker;
class ViewportGizmoOverlay;
class ViewportOverlayRenderer;
class SunSkyController;
class InteractionController;
struct EditorLayout;
struct EditorViewState;
struct EditorContext;

// 画布浮层视图实际读取的编辑状态、选择与相机服务.
struct EditorCanvasContext {
    core::InputState& input;
    EditorDocument& document;
    core::Rasterizer& rasterizer;
    EditorLayout& layout;
    EditorViewState& view;
    EditorPreferences& preferences;
    SelectionState& selection;
    ToolState& tool;
    PlacementController& placement;
    EditorSession& session;
    EditorHistory& history;
    EditorStatus& status;
    ProjectWorkflow& project_workflow;
    ScenePicker& picker;
    ViewportGizmoOverlay& gizmo;
    ViewportOverlayRenderer& overlay;
    SunSkyController& sun_sky;
    InteractionController& interaction;

    // 允许完整上下文隐式转换为窄上下文。
    EditorCanvasContext(EditorContext& ctx);
};

}  // namespace editor
}  // namespace cec
