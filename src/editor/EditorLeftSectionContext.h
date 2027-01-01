#pragma once

namespace cec {
namespace core {
class Ui;
struct InputState;
}
namespace editor {

class EditorDocument;
class ProjectWorkflow;
class MaterialService;
class MeshService;
class EditorHistory;
class EditorPreferences;
class EditorStatus;
class SelectionState;
class ToolState;
class PlacementController;
class SunSkyController;
class InteractionController;
class DockState;
class IWorkbenchHost;
class IDialogHost;
struct EditorLayout;
struct EditorViewState;
struct EditorContext;

// 左侧对象、地形与行政区 section 面板实际读取的服务与状态。
struct EditorLeftSectionContext {
    core::Ui& ui;
    core::InputState& input;
    EditorLayout& layout;
    EditorDocument& document;
    ProjectWorkflow& project_workflow;
    MaterialService& materials;
    MeshService& meshes;
    EditorHistory& history;
    EditorPreferences& preferences;
    EditorStatus& status;
    SelectionState& selection;
    ToolState& tool;
    PlacementController& placement;
    EditorViewState& view;
    SunSkyController& sun_sky;
    InteractionController& interaction;
    DockState& dock;
    IWorkbenchHost& workbenches;
    IDialogHost& dialogs;

    // 允许完整上下文隐式转换为窄上下文。
    EditorLeftSectionContext(EditorContext& ctx);
};

}  // namespace editor
}  // namespace cec
