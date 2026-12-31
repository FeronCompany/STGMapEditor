#pragma once

#include "platform/Window.h"

namespace cec {
namespace core {
class Ui;
class Win32Window;
}
namespace editor {

class EditorDocument;
class EditorStatus;
class SelectionState;
class EditorHistory;
class EditorPreferences;
class MaterialService;
class TextureService;
class MeshService;
class AudioService;
class IDialogHost;
class DockState;
class IWorkbenchHost;
struct EditorLayout;
struct EditorViewState;
struct EditorContext;

// 视图窄依赖集合：只包含资产浏览器、工作台视图与工作台宿主实际读取的服务与状态，替代对完整 EditorContext 的依赖。
struct EditorViewContext {
    core::Ui& ui;
    core::InputState& input;
    core::Win32Window& window;
    EditorLayout& layout;
    DockState& dock;
    EditorDocument& document;
    MaterialService& materials;
    TextureService& textures;
    MeshService& meshes;
    AudioService& audios;
    EditorHistory& history;
    EditorPreferences& preferences;
    EditorStatus& status;
    SelectionState& selection;
    EditorViewState& view;
    IWorkbenchHost& workbenches;
    IDialogHost& dialogs;

    // 允许完整上下文隐式转换为窄视图上下文。
    EditorViewContext(EditorContext& ctx);
    static EditorViewContext from(EditorContext& ctx);
};

}  // namespace editor
}  // namespace cec
