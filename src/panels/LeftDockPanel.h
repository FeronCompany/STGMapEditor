#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;

// 左侧 docker 面板（对象化控件树）：面板背景/拖拽手柄、页签、空提示，并承载当前工具子面板。
class LeftDockPanel : public core::UiNode {
public:
    explicit LeftDockPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    EditorApp* app_ = nullptr;
    core::UiSeparator* separator_ = nullptr;
    core::UiLabel* empty_label_ = nullptr;
    bool has_section_ = false;
    // 左侧页签栏水平卷动偏移（像素）与上次激活页签，用于切换面板时自动把当前页签滚入可视区。
    float tab_scroll_ = 0.0f;
    int last_active_tab_ = -1;
    // 页签栏下方窄滑条拖动状态。
    bool dragging_tab_scrollbar_ = false;
    float tab_scroll_drag_offset_ = 0.0f;
};

}  // namespace editor
}  // namespace cec