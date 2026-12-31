#pragma once

namespace cec {
namespace core {
class Ui;
struct InputState;
class Rasterizer;
}
namespace editor {

struct AppOptions;
class EditorDocument;
class TextureService;
class MeshService;
class AudioService;
class ProjectWorkflow;
class EditorPreferences;
class EditorStatus;
class EditorSession;
class EditorDiagnostics;
struct EditorViewState;
class IWorkbenchHost;
class IDialogHost;
struct EditorContext;

// 模态对话框窄依赖集合：只包含设置、导入、工程与音频对话框实际读取的服务与状态。
struct EditorDialogContext {
    core::Ui& ui;
    core::InputState& input;
    EditorDocument& document;
    TextureService& textures;
    MeshService& meshes;
    AudioService& audios;
    ProjectWorkflow& project_workflow;
    EditorPreferences& preferences;
    EditorStatus& status;
    EditorViewState& view;
    EditorSession& session;
    EditorDiagnostics& diagnostics;
    AppOptions& options;
    core::Rasterizer& rasterizer;
    IWorkbenchHost& workbenches;
    IDialogHost& dialogs;

    // 允许完整上下文隐式转换为窄对话框上下文。
    EditorDialogContext(EditorContext& ctx);
};

}  // namespace editor
}  // namespace cec
