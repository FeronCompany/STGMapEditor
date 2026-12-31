#pragma once

namespace cec {
namespace core {
  struct InputState;
  class Win32Window;
  class Ui;
}
}

namespace cec {
namespace editor {
  class IDialogHost;
  class DockState;
  class EditorDocument;
  class EditorHistory;
  class InteractionController;
  struct EditorLayout;
  class ScenePicker;
  class PlacementController;
  class EditorPreferences;
  class ProjectWorkflow;
  class SelectionState;
  class EditorStatus;
  class SunSkyController;
  class ToolState;
  struct EditorViewState;
  class IWorkbenchRuntime;
  class IWorkbenchHost;

struct EditorContext;

// 输入路由：模态/快捷键/工作台/画布相机与工具分派。
class EditorInputRouter {
public:
    explicit EditorInputRouter(EditorContext& ctx);
    void bindContext(EditorContext& ctx);
    void handleInput();

private:
    bool handleGlobalShortcuts();
    bool handlePanelResize();
    void handleOrbitInput(bool over_canvas, float dt, bool typing);
    void handlePanAndPlacementWheel(bool over_canvas, float dt, bool typing);
    void handleKeyboardCameraMove(bool typing);
    void handleHoverPicking(bool over_canvas);
    void handleToolShortcuts(bool typing);
    void handleLoadAndDeleteShortcuts(bool typing);
    void handleActiveTool(bool over_popup, bool typing);
    void drainSmoothed(float dt, float* pending_x, float* pending_y, float* out_x, float* out_y);
    struct Context {
        IDialogHost& dialogs;
        DockState& dock;
        EditorDocument& document;
        EditorHistory& history;
        core::InputState& input;
        InteractionController& interaction;
        EditorLayout& layout;
        ScenePicker& picker;
        PlacementController& placement;
        EditorPreferences& preferences;
        ProjectWorkflow& project_workflow;
        SelectionState& selection;
        EditorStatus& status;
        SunSkyController& sun_sky;
        ToolState& tool;
        core::Ui& ui;
        EditorViewState& view;
        core::Win32Window& window;
        IWorkbenchRuntime& workbench_runtime;
        IWorkbenchHost& workbenches;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec
