#pragma once

#include <string>

#include "editor/EditorTypes.h"
#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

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
    explicit Workbench(EditorViewContext ctx) : ctx_(ctx) {}
    ~Workbench() override = default;

    virtual WorkbenchKind kind() const = 0;
    virtual const char* id() const = 0;
    // 页签标题；返回空时由宿主回退到页签键。
    virtual std::string tabTitle() const { return {}; }
    // 当前工作台是否有未保存的修改。
    virtual bool modified() const { return false; }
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
    // 切换进入前完成布局与资源预热。
    virtual void prepare() {}
    // 渲染工作台自己的视口；返回 true 表示宿主无需再渲染主场景。
    virtual bool renderViewport() { return false; }
    // 处理快捷保存；返回 true 表示该快捷键已被当前工作台消费。
    virtual bool handleSave() { return false; }
    // 处理快捷撤销；返回 true 表示该快捷键已被当前工作台消费。
    virtual bool handleUndo() { return false; }
    // 保存或关闭前持久化工作台数据。
    virtual void persist() {}
    // 仅持久化类编辑器数据。
    virtual void persistClassData() {}
    // 指针位于可拖动分隔条时返回 true。
    virtual bool splitterHot() const { return false; }

protected:
    // 工作台只依赖窄视图上下文：界面、布局、偏好与工作所需的领域服务。
    EditorViewContext ctx_;
};

}  // namespace editor
}  // namespace cec
