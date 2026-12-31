#pragma once

namespace cec {
namespace core {
class Ui;
}
namespace editor {

class EditorDocument;
class ProjectWorkflow;
class EditorHistory;
class EditorStatus;
class DockState;
class IWorkbenchHost;
class IDialogHost;
struct EditorLayout;
struct EditorViewState;
struct FrameStats;
struct EditorContext;

// 顶栏与底部状态栏实际读取的布局、统计、菜单与工作台状态。
struct EditorShellContext {
    core::Ui& ui;
    const FrameStats& stats;
    EditorLayout& layout;
    EditorDocument& document;
    ProjectWorkflow& project_workflow;
    EditorHistory& history;
    EditorStatus& status;
    EditorViewState& view;
    DockState& dock;
    IWorkbenchHost& workbenches;
    IDialogHost& dialogs;

    // 允许完整上下文隐式转换为窄上下文。
    EditorShellContext(EditorContext& ctx);
};

}  // namespace editor
}  // namespace cec
