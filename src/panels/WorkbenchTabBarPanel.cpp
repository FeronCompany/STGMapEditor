#include "panels/WorkbenchTabBarPanel.h"
#include "editor/EditorPorts.h"
#include "editor/EditorLayout.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "editor/EditorDockContext.h"
#include "editor/EditorUiIds.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_workbenchtabbar {
constexpr int kTabIdBase = ui_id_ranges::kWorkbenchTabBar.base;
constexpr int kTabIdStride = 4;
constexpr int kPadX = 6;
constexpr int kTabGap = 2;
constexpr int kTabHeight = 22;
}  // namespace detail_workbenchtabbar
using namespace detail_workbenchtabbar;

WorkbenchTabBarPanel::WorkbenchTabBarPanel(EditorDockContext ctx) : ctx_(ctx) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setHorizontal(true);
    scroll_view_->setRowStep(80.0f);
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int x, int y, int w, int h, float scroll) { drawTabs(ui, x, y, w, h, scroll); });
}

void WorkbenchTabBarPanel::drawSelf(core::Ui& ui) {
    const EditorRect& rect = ctx_.layout.workbench_tabs_;
    if (rect.w <= 0 || rect.h <= 0) return;
    ui.panel(rect.x, rect.y, rect.w, rect.h);
    ui.blockRect(rect.x, rect.y, rect.w, rect.h);
    const int count = ctx_.workbenches.workbenchTabCount();
    if (count <= 0) {
        if (scroll_view_) {
            scroll_view_->visible = false;
            scroll_view_->setContentWidth(0.0f);
            scroll_view_->resetScroll();
        }
        return;
    }

    int content_w = kPadX * 2;
    for (int i = 0; i < count; ++i) {
        const WorkbenchTabInfo info = ctx_.workbenches.workbenchTabAt(i);
        std::string label = info.title;
        if (info.dirty) label += " *";
        const int label_w =
            std::max(ui.textWidth(label.c_str(), 12, true), ui.textWidth(label.c_str(), 12, false));
        content_w += std::max(64, label_w + 14 + (info.closable ? 20 : 0));
        if (i > 0) content_w += kTabGap;
    }
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(rect.x, rect.y, rect.w, rect.h);
        scroll_view_->setContentWidth(static_cast<float>(content_w));
    }
}

void WorkbenchTabBarPanel::drawTabs(core::Ui& ui, int x, int y, int w, int h, float scroll) {
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    const EditorRect& rect = ctx_.layout.workbench_tabs_;
    const int count = ctx_.workbenches.workbenchTabCount();
    if (rect.w <= 0 || rect.h <= 0 || count <= 0) return;

    struct TabItem {
        WorkbenchTabInfo info;
        std::string label;
        int width = 0;
    };
    std::vector<TabItem> items;
    items.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        TabItem item;
        item.info = ctx_.workbenches.workbenchTabAt(i);
        item.label = item.info.title;
        if (item.info.dirty) item.label += " *";
        const int label_w = std::max(ui.textWidth(item.label.c_str(), 12, true),
                                     ui.textWidth(item.label.c_str(), 12, false));
        item.width = std::max(64, label_w + 14 + (item.info.closable ? 20 : 0));
        items.push_back(std::move(item));
    }
    const int scroll_int = static_cast<int>(scroll + 0.5f);
    const int row_y = rect.y + (rect.h - kTabHeight) / 2 - 1;

    const core::MouseState& mouse = ctx_.input.mouse;
    int hovered_index = -1;
    int hovered_x = 0;
    int probe_x = rect.x + kPadX - scroll_int;
    for (int i = 0; i < count; ++i) {
        const TabItem& item = items[static_cast<size_t>(i)];
        if (mouse.x >= rect.x && mouse.x < rect.x + rect.w && mouse.x >= probe_x && mouse.x < probe_x + item.width &&
            mouse.y >= row_y && mouse.y < row_y + kTabHeight) {
            hovered_index = i;
            hovered_x = probe_x;
            break;
        }
        probe_x += item.width + kTabGap;
    }
    if (mouse.left_pressed) {
        drag_tab_id_.clear();
        drag_source_index_ = -1;
        drag_target_index_ = -1;
        drag_active_ = false;
        if (hovered_index > 0) {
            const TabItem& item = items[static_cast<size_t>(hovered_index)];
            const bool on_close =
                item.info.closable && mouse.x >= hovered_x + item.width - 18;
            if (!on_close) {
                drag_tab_id_ = item.info.id;
                drag_start_x_ = mouse.x;
                drag_source_index_ = hovered_index;
                drag_target_index_ = hovered_index;
            }
        }
    }
    if (!drag_tab_id_.empty() && mouse.left) {
        if (!drag_active_ && std::abs(mouse.x - drag_start_x_) > 4) drag_active_ = true;
        if (drag_active_) {
            int best_index = 1;
            int best_distance = 0x7fffffff;
            int center_x = rect.x + kPadX - scroll_int;
            for (int i = 0; i < count; ++i) {
                const TabItem& item = items[static_cast<size_t>(i)];
                const int center = center_x + item.width / 2;
                if (i > 0) {
                    const int distance = std::abs(mouse.x - center);
                    if (distance < best_distance) {
                        best_distance = distance;
                        best_index = i;
                    }
                }
                center_x += item.width + kTabGap;
            }
            drag_target_index_ = best_index;
        }
    }

    std::string activate_id;
    std::string close_id;
    int tab_x = rect.x + kPadX - scroll_int;
    int target_x = -1;
    int target_width = 0;
    for (int i = 0; i < count; ++i) {
        const TabItem& item = items[static_cast<size_t>(i)];
        bool closed = false;
        const int tab_id = kTabIdBase + i * kTabIdStride;
        if (drag_active_ && i == drag_target_index_) {
            target_x = tab_x;
            target_width = item.width;
        }
        const bool clicked = ui.dockTabClipped(tab_id, tab_x, row_y, item.width, kTabHeight, item.label.c_str(),
                                               item.info.active, item.info.closable ? &closed : nullptr, rect.x,
                                               rect.w);
        if (closed) close_id = item.info.id;
        else if (clicked) activate_id = item.info.id;
        tab_x += item.width + kTabGap;
    }

    bool suppress_click = false;
    if (!drag_tab_id_.empty() && mouse.left_released) {
        if (drag_active_) {
            if (drag_target_index_ > 0 && drag_target_index_ != drag_source_index_) {
                ctx_.workbenches.moveWorkbenchTab(drag_tab_id_, drag_target_index_);
            }
            suppress_click = true;
        }
        drag_tab_id_.clear();
        drag_source_index_ = -1;
        drag_target_index_ = -1;
        drag_active_ = false;
    } else if (!drag_tab_id_.empty() && !mouse.left) {
        drag_tab_id_.clear();
        drag_source_index_ = -1;
        drag_target_index_ = -1;
        drag_active_ = false;
    }
    if (drag_active_ && target_x >= rect.x && target_x < rect.x + rect.w && target_width > 0) {
        const int visible_x = std::max(target_x, rect.x);
        const int visible_right = std::min(target_x + target_width, rect.x + rect.w);
        if (visible_right > visible_x) {
            ui.fill(visible_x, row_y + kTabHeight - 2, visible_right - visible_x, 2, theme::palette().accent);
        }
    }
    if (suppress_click) {
        return;
    }
    if (!close_id.empty()) {
        ctx_.workbenches.closeWorkbenchTab(close_id);
    } else if (!activate_id.empty()) {
        ctx_.workbenches.activateWorkbenchTab(activate_id);
    }
}

}  // namespace editor
}  // namespace cec
