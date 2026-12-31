#pragma once

namespace cec {
namespace core {
class Ui;
struct InputState;
class Win32Window;
}
namespace editor {

class DockState;
class IWorkbenchHost;
struct EditorLayout;
struct EditorContext;

// 停靠区与工作台页签栏实际读取的布局、输入与工作台导航状态。
struct EditorDockContext {
    core::Ui& ui;
    core::InputState& input;
    core::Win32Window& window;
    EditorLayout& layout;
    DockState& dock;
    IWorkbenchHost& workbenches;

    // 允许完整上下文隐式转换为窄上下文。
    EditorDockContext(EditorContext& ctx);
};

}  // namespace editor
}  // namespace cec
