#pragma once

#include "ui/UiNode.h"

#include "editor/EditorDockContext.h"
namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {


// 横向紧凑工作台页签栏（对象化控件树）：主工作台固定不可关闭，其余工作台页签可关闭并显示修改标记。
class WorkbenchTabBarPanel : public core::UiNode {
public:
    explicit WorkbenchTabBarPanel(EditorDockContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawTabs(core::Ui& ui, int x, int y, int w, int h, float scroll);

    EditorDockContext ctx_;
    core::UiScrollView* scroll_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec
