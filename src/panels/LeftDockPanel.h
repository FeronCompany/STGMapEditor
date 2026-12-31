#pragma once

#include <map>
#include <memory>
#include <string>

#include "ui/UiNode.h"

#include "editor/EditorDockContext.h"
namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {


// 左侧 docker 面板（对象化控件树）：面板背景/拖拽手柄、页签、空提示，并承载当前工具子面板。
class LeftDockPanel : public core::UiNode {
public:
    explicit LeftDockPanel(EditorDockContext ctx);
    // 挂接一个页签内容节点，id 与 DockState 的页签下标一致。
    void addContent(int id, std::unique_ptr<core::UiNode> content);

protected:
    void drawSelf(core::Ui& ui) override;
    void layoutSelf() override;
    void postDraw() override;

private:
    int contentTop() const;
    bool hasOpenTabs() const;
    // 标签条内容绘制回调：负责页签、关闭/点击处理与悬停提示。
    void drawTabs(core::Ui& ui, int x, int y, int w, int h, float scroll);
    void drawTabTooltip(core::Ui& ui);

    EditorDockContext ctx_;
    std::map<int, core::UiNode*> content_;
    core::UiSeparator* separator_ = nullptr;
    core::UiLabel* empty_label_ = nullptr;
    // 标签条通用横向滚动视口：滚轮滚动、可视区裁剪与滚动条由 UiScrollView 负责。
    core::UiScrollView* tab_scroll_view_ = nullptr;
    // 上次激活页签，用于切换面板时自动把当前页签滚入可视区。
    int last_active_tab_ = -1;
    std::string tab_tooltip_;
    int tab_tooltip_x_ = 0;
    int tab_tooltip_y_ = 0;
};

}  // namespace editor
}  // namespace cec
