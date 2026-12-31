#pragma once

namespace cec {
namespace core {
class Ui;
}
namespace editor {

class EditorDocument;
class MaterialService;
class MeshService;
class AudioService;
class EditorHistory;
class EditorStatus;
class SelectionState;
class ToolState;
class EditorViewState;
class SunSkyController;
class InteractionController;
class ProjectWorkflow;
class IWorkbenchHost;
struct EditorContext;

// 参数面板窄依赖集合：只包含对象、光源与区域参数视图及编辑命令实际读取的服务与状态。
struct EditorParamContext {
    core::Ui& ui;
    EditorDocument& document;
    MaterialService& materials;
    MeshService& meshes;
    AudioService& audios;
    EditorHistory& history;
    EditorStatus& status;
    SelectionState& selection;
    ToolState& tool;
    EditorViewState& view;
    SunSkyController& sun_sky;
    InteractionController& interaction;
    ProjectWorkflow& project_workflow;
    IWorkbenchHost& workbenches;

    // 允许完整上下文隐式转换为窄参数上下文。
    EditorParamContext(EditorContext& ctx);
};

}  // namespace editor
}  // namespace cec
