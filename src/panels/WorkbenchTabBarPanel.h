#pragma once

#include "ui/UiNode.h"

#include "editor/EditorDockContext.h"
#include <string>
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
    std::string drag_tab_id_;
    int drag_start_x_ = 0;
    int drag_source_index_ = -1;
    int drag_target_index_ = -1;
    bool drag_active_ = false;
};

}  // namespace editor
}  // namespace cec
