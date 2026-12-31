#pragma once

namespace cec {
namespace core {
class Ui;
struct InputState;
class Win32Window;
}
namespace editor {

class EditorDocument;
class ProjectWorkflow;
class EditorPreferences;
class EditorStatus;
class SelectionState;
class ToolState;
class SunSkyController;
class InteractionController;
class DockState;
class EditorSession;
class IDialogHost;
struct EditorViewState;
struct EditorContext;

// 右侧栏及其地图综合、对象列表、行政区列表子面板实际读取的服务与状态。
struct EditorSidebarContext {
    core::Ui& ui;
    core::InputState& input;
    core::Win32Window& window;
    EditorDocument& document;
    ProjectWorkflow& project_workflow;
    EditorPreferences& preferences;
    EditorStatus& status;
    SelectionState& selection;
    ToolState& tool;
    EditorViewState& view;
    SunSkyController& sun_sky;
    InteractionController& interaction;
    DockState& dock;
    EditorSession& session;
    IDialogHost& dialogs;

    // 允许完整上下文隐式转换为窄上下文。
    EditorSidebarContext(EditorContext& ctx);
};

}  // namespace editor
}  // namespace cec
