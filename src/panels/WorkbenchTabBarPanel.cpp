#include "panels/WorkbenchTabBarPanel.h"

#include <algorithm>
#include <string>
#include <vector>

#include "editor/EditorContext.h"
#include "ui/Theme.h"
#include "ui/UiScroll.h"

namespace cec {
namespace editor {

namespace detail_workbenchtabbar {
constexpr int kTabIdBase = 2500000;
constexpr int kTabIdStride = 4;
constexpr int kPadX = 6;
constexpr int kTabGap = 2;
constexpr int kTabHeight = 22;
}  // namespace detail_workbenchtabbar
using namespace detail_workbenchtabbar;

WorkbenchTabBarPanel::WorkbenchTabBarPanel(EditorContext& ctx) : ctx_(ctx) {}

void WorkbenchTabBarPanel::drawSelf(core::Ui& ui) {
    const EditorRect& rect = ctx_.layout.workbench_tabs_;
    if (rect.w <= 0 || rect.h <= 0) return;
    ui.panel(rect.x, rect.y, rect.w, rect.h);
    ui.blockRect(rect.x, rect.y, rect.w, rect.h);
    const int count = ctx_.workbenches.workbenchTabCount();
    if (count <= 0) {
        scroll_ = 0.0f;
        return;
    }

    struct TabItem {
        WorkbenchTabInfo info;
        std::string label;
        int width = 0;
    };
    std::vector<TabItem> items;
    items.reserve(static_cast<size_t>(count));
    int content_w = kPadX * 2;
    for (int i = 0; i < count; ++i) {
        TabItem item;
        item.info = ctx_.workbenches.workbenchTabAt(i);
        item.label = item.info.title;
        if (item.info.dirty) item.label += " *";
        const int label_w = std::max(ui.textWidth(item.label.c_str(), 12, true),
                                     ui.textWidth(item.label.c_str(), 12, false));
        item.width = std::max(64, label_w + 14 + (item.info.closable ? 20 : 0));
        content_w += item.width;
        if (i > 0) content_w += kTabGap;
        items.push_back(std::move(item));
    }
    scroll_ = core::UiScroll::update(ctx_.input, rect.x, rect.y, rect.w, rect.h, scroll_,
                                     static_cast<float>(content_w), static_cast<float>(rect.w), 80.0f);
    const bool overflow = content_w > rect.w;
    const int scroll_int = static_cast<int>(scroll_ + 0.5f);
    const int row_y = rect.y + (rect.h - kTabHeight) / 2 - (overflow ? 1 : 0);

    std::string activate_id;
    std::string close_id;
    int x = rect.x + kPadX - scroll_int;
    for (int i = 0; i < count; ++i) {
        const TabItem& item = items[static_cast<size_t>(i)];
        bool closed = false;
        const int tab_id = kTabIdBase + i * kTabIdStride;
        const bool clicked = ui.dockTabClipped(tab_id, x, row_y, item.width, kTabHeight, item.label.c_str(),
                                               item.info.active, item.info.closable ? &closed : nullptr, rect.x,
                                               rect.w);
        if (closed) close_id = item.info.id;
        else if (clicked) activate_id = item.info.id;
        x += item.width + kTabGap;
    }
    if (!close_id.empty()) {
        ctx_.workbenches.closeWorkbenchTab(close_id);
    } else if (!activate_id.empty()) {
        ctx_.workbenches.activateWorkbenchTab(activate_id);
    }
    if (overflow) {
        const float max_scroll = static_cast<float>(std::max(1, content_w - rect.w));
        const int track_x = rect.x + kPadX;
        const int track_w = rect.w - kPadX * 2;
        const int thumb_w = std::max(24, static_cast<int>(static_cast<float>(track_w) * rect.w / content_w));
        const int travel = std::max(1, track_w - thumb_w);
        const int thumb_x = track_x + static_cast<int>(static_cast<float>(travel) * (scroll_ / max_scroll));
        const int bar_y = rect.y + rect.h - 4;
        ui.fill(track_x, bar_y, track_w, 2, theme::palette().panel_bg_soft);
        ui.fill(thumb_x, bar_y, thumb_w, 2, theme::palette().accent);
    }
}

}  // namespace editor
}  // namespace cec
