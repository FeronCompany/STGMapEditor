#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;

// 工作台类型：主工作台（地图编辑）、类编辑器工作台（类参数/组件编辑）与材质编辑器工作台。
enum class WorkbenchKind { Main = 0, ClassEditor, MaterialEditor };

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
    explicit Workbench(EditorApp* app) : app_(app) {}
    ~Workbench() override = default;

    virtual WorkbenchKind kind() const = 0;
    virtual const char* id() const = 0;
    // 按窗口尺寸重新计算工作台内部各区域的布局。
    virtual void layoutWorkbench(int width, int height) {
        (void)width;
        (void)height;
    }

protected:
    EditorApp* app_ = nullptr;
};

}  // namespace editor
}  // namespace cec
