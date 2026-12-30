#pragma once

#include "editor/EditorTypes.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 工作台内部区域矩形（窗口像素坐标）。
struct WorkbenchRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

// 工作台基类：顶栏以下可整体切换的界面区域。
class Workbench : public core::UiNode {
public:
    explicit Workbench(EditorContext& ctx) : ctx_(ctx) {}
    ~Workbench() override = default;

    virtual WorkbenchKind kind() const = 0;
    virtual const char* id() const = 0;
    // 处理当前工作台的输入；由宿主统一通过工作台基类分发。
    virtual void handleInput() {}
    // 按窗口尺寸重新计算工作台内部各区域的布局。
    virtual void layoutWorkbench(int width, int height) {
        (void)width;
        (void)height;
    }
    // 工作台被切换激活/离开时调用。
    virtual void onActivated() {}
    virtual void onDeactivated() {}

protected:
    EditorContext& ctx_;
};

}  // namespace editor
}  // namespace cec
