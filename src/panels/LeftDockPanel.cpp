#include "panels/LeftDockPanel.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "editor/EditorContext.h"
#include "editor/EditorTypes.h"
#include "editor/DockState.h"
#include "ui/Theme.h"
#include "workbench/MainWorkbench.h"

namespace cec {
namespace editor {

namespace detail_leftdock {
// 页签视觉顺序：对象 -> 地形 -> 行政区 -> 参数面板 -> 材质浏览器（注意 ToolMode 枚举值为 地形0/行政区1/对象2）。
constexpr int kTabOrder[5] = {static_cast<int>(ToolMode::Object), static_cast<int>(ToolMode::Terrain),
                              static_cast<int>(ToolMode::Region), 3, 4};
constexpr int kTabIdBase = 2300000;
constexpr int kTabGap = 2;
constexpr int kScrollBarHeight = 4;
}  // namespace detail_leftdock
using namespace detail_leftdock;

LeftDockPanel::LeftDockPanel(EditorContext& ctx) : ctx_(ctx) {
    separator_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    empty_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
}

void LeftDockPanel::drawSelf(core::Ui& ui) {
    const int x = ctx_.layout.left_panel_.x;
    const int y = ctx_.layout.left_panel_.y;
    const int w = ctx_.layout.left_panel_.w;
    const int h = ctx_.layout.left_panel_.h;
    ui.panel(x, y, w, h);

    const bool grip_hot = ctx_.dock.resizing_left_panel_ || ctx_.dock.left_panel_resize_hover_;
    const int grip_x = x + w - 4;
    const int grip_y = y + h / 2 - 28;
    ui.fill(grip_x, grip_y, 3, 56, grip_hot ? theme::palette().accent : theme::palette().accent_soft);

    const int cx = x + 12;
    const int cw = w - 24;
    const int tab_h = 26;
    const int row_y = y + 8;

    struct TabEntry {
        int index = 0;
        std::string label;
        int width = 0;
        int offset = 0;
    };
    std::vector<TabEntry> tabs;
    for (int i = 0; i < 5; ++i) {
        const int index = kTabOrder[i];
        if (!ctx_.dock.dock_open_[index]) continue;
        TabEntry entry;
        entry.index = index;
        if (index == 3) {
            entry.label = tr(Str::ParamPanelTitle);
        } else if (index == 4) {
            entry.label = pick("材质浏览器", "Material Browser");
        } else {
            entry.label = toolLabel(static_cast<ToolMode>(index));
        }
        const int label_w = std::max(ui.textWidth(entry.label.c_str(), 12, false),
                                     ui.textWidth(entry.label.c_str(), 12, true));
        entry.width = label_w + 6;  // 无关闭按钮时每侧 3px 内边距
        tabs.push_back(std::move(entry));
    }

    has_section_ = false;
    if (tabs.empty()) {
        ctx_.dock.docker_content_y_ = y + 16;
        separator_->visible = false;
        empty_label_->visible = true;
        empty_label_->setBounds(cx, ctx_.dock.docker_content_y_, cw, 0);
        empty_label_->setText(tr(Str::DockEmptyHint));
        empty_label_->setColorOverride(true, theme::palette().text_dim);
        tab_scroll_ = 0.0f;
        last_active_tab_ = -1;
        dragging_tab_scrollbar_ = false;
        return;
    }

    empty_label_->visible = false;
    separator_->visible = true;

    int natural_total = 0;
    for (const TabEntry& entry : tabs) natural_total += entry.width;
    natural_total += kTabGap * (static_cast<int>(tabs.size()) - 1);
    // 宽度足够时显示关闭按钮；空间紧张时隐藏关闭按钮，把空间全部让给页签文字。
    const int close_extra_per_tab = 22;
    const bool show_close = natural_total + close_extra_per_tab * static_cast<int>(tabs.size()) <= cw;
    if (show_close) {
        for (TabEntry& entry : tabs) entry.width += close_extra_per_tab;
    }
    int content_w = 0;
    for (size_t i = 0; i < tabs.size(); ++i) {
        tabs[i].offset = content_w;
        content_w += tabs[i].width;
        if (i + 1 < tabs.size()) content_w += kTabGap;
    }
    const bool overflow = content_w > cw;
    if (!overflow) {
        // 空间足够时把剩余宽度均分给页签，避免右侧留白。
        const int extra = (cw - content_w) / static_cast<int>(tabs.size());
        for (TabEntry& entry : tabs) entry.width += extra;
        content_w = 0;
        for (size_t i = 0; i < tabs.size(); ++i) {
            tabs[i].offset = content_w;
            content_w += tabs[i].width;
            if (i + 1 < tabs.size()) content_w += kTabGap;
        }
    }
    const float max_scroll = static_cast<float>(std::max(0, content_w - cw));
    if (!overflow) {
        tab_scroll_ = 0.0f;
        dragging_tab_scrollbar_ = false;
    } else {
        tab_scroll_ = std::clamp(tab_scroll_, 0.0f, max_scroll);
    }

    const int bar_y = row_y + tab_h + 3;
    if (overflow) {
        const core::MouseState& mouse = ctx_.input.mouse;
        const bool over_strip = mouse.x >= cx && mouse.x < cx + cw && mouse.y >= row_y &&
                                mouse.y < row_y + tab_h + kScrollBarHeight + 8;
        if (mouse.wheel != 0 && over_strip) {
            tab_scroll_ -= static_cast<float>(mouse.wheel) * 46.0f;
            tab_scroll_ = std::clamp(tab_scroll_, 0.0f, max_scroll);
        }

        const int track_x = cx;
        const int track_w = cw;
        const int thumb_w = std::max(24, static_cast<int>(static_cast<float>(track_w) * cw /
                                                          static_cast<float>(std::max(1, content_w))));
        int thumb_x = track_x + static_cast<int>((static_cast<float>(track_w - thumb_w)) * (tab_scroll_ / max_scroll));
        const int hit_y = bar_y - 3;
        const int hit_h = kScrollBarHeight + 6;
        const bool over_bar = mouse.x >= track_x && mouse.x < track_x + track_w && mouse.y >= hit_y &&
                              mouse.y < hit_y + hit_h;
        if (over_bar || dragging_tab_scrollbar_) ui.setCursorHand(true);
        if (dragging_tab_scrollbar_) {
            if (!mouse.left) {
                dragging_tab_scrollbar_ = false;
            } else {
                const int travel = std::max(1, track_w - thumb_w);
                const int nx = std::clamp(mouse.x - static_cast<int>(tab_scroll_drag_offset_ + 0.5f), track_x,
                                          track_x + travel);
                const float ratio = static_cast<float>(nx - track_x) / static_cast<float>(travel);
                tab_scroll_ = std::clamp(ratio * max_scroll, 0.0f, max_scroll);
            }
        } else if (mouse.left_pressed && over_bar) {
            const bool on_thumb = mouse.x >= thumb_x && mouse.x < thumb_x + thumb_w;
            const int offset = on_thumb ? mouse.x - thumb_x : thumb_w / 2;
            tab_scroll_drag_offset_ = static_cast<float>(offset);
            dragging_tab_scrollbar_ = true;
            const int travel = std::max(1, track_w - thumb_w);
            const int nx = std::clamp(mouse.x - offset, track_x, track_x + travel);
            const float ratio = static_cast<float>(nx - track_x) / static_cast<float>(travel);
            tab_scroll_ = std::clamp(ratio * max_scroll, 0.0f, max_scroll);
        }
        if (over_bar) ui.blockRect(track_x, hit_y, track_w, hit_h);
    }

    // 切到其它页签时自动把当前页签滚入可视区（拖动滑条时不强行拉回）。
    if (!overflow) {
        last_active_tab_ = ctx_.dock.active_dock_panel_;
    } else if (!dragging_tab_scrollbar_ && last_active_tab_ != ctx_.dock.active_dock_panel_) {
        last_active_tab_ = ctx_.dock.active_dock_panel_;
        for (const TabEntry& entry : tabs) {
            if (entry.index != ctx_.dock.active_dock_panel_) continue;
            const float start = static_cast<float>(entry.offset);
            const float end = start + static_cast<float>(entry.width);
            if (start < tab_scroll_) tab_scroll_ = start;
            else if (end > tab_scroll_ + static_cast<float>(cw)) tab_scroll_ = end - static_cast<float>(cw);
            tab_scroll_ = std::clamp(tab_scroll_, 0.0f, max_scroll);
            break;
        }
    }

    const int scroll_int = static_cast<int>(tab_scroll_ + 0.5f);
    const core::MouseState& mouse = ctx_.input.mouse;
    for (const TabEntry& entry : tabs) {
        const int tx = cx + entry.offset - scroll_int;
        bool closed = false;
        const int tab_id = kTabIdBase + entry.index;
        const bool active = ctx_.dock.active_dock_panel_ == entry.index;
        const bool clicked = ui.dockTabClipped(tab_id, tx, row_y, entry.width, tab_h, entry.label.c_str(), active,
                                               show_close ? &closed : nullptr, cx, cw);
        const bool right_clicked = !show_close && mouse.right_pressed && mouse.x >= std::max(tx, cx) &&
                                   mouse.x < std::min(tx + entry.width, cx + cw) && mouse.y >= row_y &&
                                   mouse.y < row_y + tab_h;
        if (closed || right_clicked) {
            ctx_.dock.closeDockPanelAt(entry.index);
        } else if (clicked) {
            if (entry.index == 3) ctx_.dock.openParamPanel();
            else if (entry.index == 4) ctx_.workbenches.openMaterialBrowser();
            else ctx_.dock.openDockPanel(static_cast<ToolMode>(entry.index));
        }
    }

    if (overflow) {
        const int track_x = cx;
        const int track_w = cw;
        const int thumb_w = std::max(24, static_cast<int>(static_cast<float>(track_w) * cw /
                                                          static_cast<float>(std::max(1, content_w))));
        const int travel = std::max(1, track_w - thumb_w);
        const int thumb_x = track_x + static_cast<int>(static_cast<float>(travel) * (tab_scroll_ / max_scroll));
        const bool hot = dragging_tab_scrollbar_ || (ctx_.input.mouse.x >= thumb_x &&
                                                      ctx_.input.mouse.x < thumb_x + thumb_w &&
                                                      ctx_.input.mouse.y >= bar_y - 3 &&
                                                      ctx_.input.mouse.y < bar_y + kScrollBarHeight + 3);
        ui.fill(track_x, bar_y, track_w, kScrollBarHeight, theme::palette().panel_bg_soft);
        ui.fill(thumb_x, bar_y, thumb_w, kScrollBarHeight,
                hot ? theme::palette().accent : theme::palette().accent_soft);
    }

    ctx_.dock.docker_content_y_ = row_y + tab_h + (overflow ? 18 : 12);
    separator_->setBounds(cx, ctx_.dock.docker_content_y_ - 7, cw, 1);
    has_section_ = true;
}

void LeftDockPanel::postDraw() {
    if (!has_section_) return;
    // 内容子面板由主工作台统一持有，这里只按当前激活页签请求绘制。
    if (dock_content_callback_) dock_content_callback_(ctx_.ui, ctx_.dock.active_dock_panel_);
}

}  // namespace editor
}  // namespace cec
