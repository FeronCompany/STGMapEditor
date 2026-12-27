#pragma once

#include <functional>
#include <string>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 左侧 docker 面板（对象化控件树）：面板背景/拖拽手柄、页签、空提示，并承载当前工具子面板。
class LeftDockPanel : public core::UiNode {
public:
    explicit LeftDockPanel(EditorContext& ctx);
    // 设置当前激活内容页的绘制回调，由主工作台注入。
    void setDockContentCallback(std::function<void(core::Ui&, int)> callback) {
        dock_content_callback_ = std::move(callback);
    }

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    EditorContext& ctx_;
    std::function<void(core::Ui&, int)> dock_content_callback_;
    void drawTabTooltip(core::Ui& ui);
    core::UiSeparator* separator_ = nullptr;
    core::UiLabel* empty_label_ = nullptr;
    bool has_section_ = false;
    // 左侧页签栏水平卷动偏移（像素）与上次激活页签，用于切换面板时自动把当前页签滚入可视区。
    float tab_scroll_ = 0.0f;
    int last_active_tab_ = -1;
    // 页签栏下方窄滑条拖动状态。
    bool dragging_tab_scrollbar_ = false;
    float tab_scroll_drag_offset_ = 0.0f;
    std::string tab_tooltip_;
    int tab_tooltip_x_ = 0;
    int tab_tooltip_y_ = 0;
};

}  // namespace editor
}  // namespace cec
