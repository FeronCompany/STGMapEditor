#pragma once

#include <map>
#include <memory>
#include <string>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 左侧 docker 面板（对象化控件树）：面板背景/拖拽手柄、页签、空提示，并承载当前工具子面板。
class LeftDockPanel : public core::UiNode {
public:
    explicit LeftDockPanel(EditorContext& ctx);
    // 挂接一个页签内容节点，id 与 DockState 的页签下标一致。
    void addContent(int id, std::unique_ptr<core::UiNode> content);

protected:
    void drawSelf(core::Ui& ui) override;
    void layoutSelf() override;
    void postDraw() override;
    void updateSelf(core::InputState& input, float dt) override;

private:
    int contentTop() const;
    bool hasOpenTabs() const;
    void drawTabTooltip(core::Ui& ui);

    EditorContext& ctx_;
    std::map<int, core::UiNode*> content_;
    core::UiSeparator* separator_ = nullptr;
    core::UiLabel* empty_label_ = nullptr;
    // 左侧页签栏水平卷动偏移（像素）与上次激活页签，用于切换面板时自动把当前页签滚入可视区。
    float tab_scroll_ = 0.0f;
    int last_active_tab_ = -1;
    // 页签栏下方窄滑条拖动状态。
    bool dragging_tab_scrollbar_ = false;
    float tab_scroll_drag_offset_ = 0.0f;
    // 页签滚动条上一帧布局，供更新阶段处理滚轮与滑条拖动。
    int tab_track_x_ = 0;
    int tab_track_y_ = 0;
    int tab_track_w_ = 0;
    int tab_strip_y_ = 0;
    int tab_strip_h_ = 0;
    float tab_content_width_ = 0.0f;
    float tab_max_scroll_ = 0.0f;
    std::string tab_tooltip_;
    int tab_tooltip_x_ = 0;
    int tab_tooltip_y_ = 0;
};

}  // namespace editor
}  // namespace cec
