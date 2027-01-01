#include "panels/LeftDockPanel.h"
#include "editor/EditorPorts.h"
#include "editor/EditorLayout.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "editor/EditorDockContext.h"
#include "editor/EditorUiIds.h"
#include "editor/EditorTypes.h"
#include "editor/DockState.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"
#include "workbench/MainWorkbench.h"

namespace cec {
namespace editor {

namespace detail_leftdock {
// 页签视觉顺序：对象 -> 地形 -> 行政区 -> 参数面板 -> 内容浏览器（注意 ToolMode 枚举值为 地形0/行政区1/对象2）。
constexpr int kTabOrder[5] = {static_cast<int>(ToolMode::Object), static_cast<int>(ToolMode::Terrain),
                              static_cast<int>(ToolMode::Region), 3, 4};
constexpr int kTabGap = 2;
constexpr int kTabIconWidth = 46;
constexpr int kTabCloseReserve = 22;
constexpr int kScrollBarHeight = 4;
constexpr int kTabIconSize = 20;
constexpr int kTabIconSamples = 4;

struct IconPoint {
    float x;
    float y;
};

constexpr IconPoint kObjectTop[] = {{0.0f, -9.0f}, {9.0f, -4.5f}, {0.0f, 0.0f}, {-9.0f, -4.5f}};
constexpr IconPoint kObjectLeft[] = {{-9.0f, -4.5f}, {0.0f, 0.0f}, {0.0f, 9.0f}, {-9.0f, 4.5f}};
constexpr IconPoint kObjectRight[] = {{0.0f, 0.0f}, {9.0f, -4.5f}, {9.0f, 4.5f}, {0.0f, 9.0f}};
constexpr IconPoint kTerrainShape[] = {
    {-9.6f, 7.8f}, {-4.2f, -6.2f}, {-0.7f, 0.4f}, {3.8f, -4.4f}, {9.6f, 7.8f}};
constexpr IconPoint kRegionFlag[] = {
    {-4.0f, -8.2f}, {8.8f, -8.2f}, {6.0f, -4.0f}, {8.8f, 0.2f}, {-4.0f, 0.2f}};
constexpr IconPoint kFolderShoulder[] = {
    {-3.2f, -6.4f}, {-2.0f, -6.4f}, {-0.2f, -3.2f}, {-3.2f, -3.2f}};

bool iconPointInPolygon(float x, float y, const IconPoint* points, int count) {
    bool inside = false;
    int previous = count - 1;
    for (int i = 0; i < count; ++i) {
        const IconPoint& a = points[i];
        const IconPoint& b = points[previous];
        if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
        previous = i;
    }
    return inside;
}

template <std::size_t N>
bool iconPointInPolygon(float x, float y, const IconPoint (&points)[N]) {
    return iconPointInPolygon(x, y, points, static_cast<int>(N));
}

bool iconNearSegment(float x, float y, float ax, float ay, float bx, float by, float radius) {
    const float dx = bx - ax;
    const float dy = by - ay;
    const float length_sq = dx * dx + dy * dy;
    float t = 0.0f;
    if (length_sq > 0.0f) {
        t = std::clamp(((x - ax) * dx + (y - ay) * dy) / length_sq, 0.0f, 1.0f);
    }
    const float px = x - (ax + t * dx);
    const float py = y - (ay + t * dy);
    return px * px + py * py <= radius * radius;
}

bool iconInDisk(float x, float y, float cx, float cy, float radius) {
    const float dx = x - cx;
    const float dy = y - cy;
    return dx * dx + dy * dy <= radius * radius;
}

bool iconInRoundedRect(float x, float y, float x0, float y0, float x1, float y1, float radius) {
    if (x < x0 || x > x1 || y < y0 || y > y1) return false;
    const float dx = std::max(0.0f, std::max(x0 + radius - x, x - (x1 - radius)));
    const float dy = std::max(0.0f, std::max(y0 + radius - y, y - (y1 - radius)));
    return dx * dx + dy * dy <= radius * radius;
}

bool iconContains(float x, float y, int index) {
    if (index == static_cast<int>(ToolMode::Object)) {
        if (!iconPointInPolygon(x, y, kObjectTop) && !iconPointInPolygon(x, y, kObjectLeft) &&
            !iconPointInPolygon(x, y, kObjectRight)) {
            return false;
        }
        return !iconNearSegment(x, y, -9.0f, -4.5f, 0.0f, 0.0f, 0.4f) &&
               !iconNearSegment(x, y, 0.0f, 0.0f, 9.0f, -4.5f, 0.4f) &&
               !iconNearSegment(x, y, 0.0f, 0.0f, 0.0f, 9.0f, 0.4f);
    }
    if (index == static_cast<int>(ToolMode::Terrain)) {
        return iconPointInPolygon(x, y, kTerrainShape);
    }
    if (index == static_cast<int>(ToolMode::Region)) {
        if (x >= -6.0f && x <= -4.0f && y >= -9.0f && y <= 9.0f) return true;
        return iconPointInPolygon(x, y, kRegionFlag);
    }
    if (index == 3) {
        for (float row = -6.0f; row <= 6.1f; row += 6.0f) {
            if (iconInDisk(x, y, -7.0f, row, 1.7f)) return true;
            if (iconNearSegment(x, y, -3.5f, row, 8.5f, row, 1.2f)) return true;
        }
        return false;
    }
    if (index == 4) {
        return iconInRoundedRect(x, y, -9.0f, -3.2f, 9.0f, 8.0f, 1.5f) ||
               iconInRoundedRect(x, y, -9.0f, -6.4f, -2.0f, -3.0f, 1.1f) ||
               iconPointInPolygon(x, y, kFolderShoulder);
    }
    return false;
}

const unsigned char* tabIconCoverage(int index) {
    if (index < 0 || index >= 5) return nullptr;
    static unsigned char masks[5][kTabIconSize * kTabIconSize] = {};
    static bool built[5] = {};
    if (built[index]) return masks[index];
    constexpr int kSampleCount = kTabIconSamples * kTabIconSamples;
    for (int py = 0; py < kTabIconSize; ++py) {
        for (int px = 0; px < kTabIconSize; ++px) {
            int hits = 0;
            for (int sy = 0; sy < kTabIconSamples; ++sy) {
                const float y = static_cast<float>(py - kTabIconSize / 2) +
                                (static_cast<float>(sy) + 0.5f) / static_cast<float>(kTabIconSamples);
                for (int sx = 0; sx < kTabIconSamples; ++sx) {
                    const float x = static_cast<float>(px - kTabIconSize / 2) +
                                    (static_cast<float>(sx) + 0.5f) / static_cast<float>(kTabIconSamples);
                    if (iconContains(x, y, index)) ++hits;
                }
            }
            masks[index][py * kTabIconSize + px] =
                static_cast<unsigned char>((hits * 255 + kSampleCount / 2) / kSampleCount);
        }
    }
    built[index] = true;
    return masks[index];
}

void drawDockTabIcon(core::Ui& ui, int index, int cx, int cy, const core::Rgba& color) {
    const unsigned char* coverage = tabIconCoverage(index);
    if (!coverage) return;
    const int left = cx - kTabIconSize / 2;
    const int top = cy - kTabIconSize / 2;
    for (int py = 0; py < kTabIconSize; ++py) {
        int run_start = 0;
        unsigned char run_alpha = coverage[py * kTabIconSize];
        for (int px = 1; px <= kTabIconSize; ++px) {
            const unsigned char next_alpha =
                px < kTabIconSize ? coverage[py * kTabIconSize + px] : static_cast<unsigned char>(0);
            if (px < kTabIconSize && next_alpha == run_alpha) continue;
            if (run_alpha > 0) {
                const unsigned int alpha =
                    static_cast<unsigned int>(color.a) * static_cast<unsigned int>(run_alpha) / 255u;
                ui.fill(left + run_start, top + py, px - run_start, 1,
                        core::rgba(color.r, color.g, color.b, static_cast<unsigned char>(alpha)));
            }
            run_start = px;
            run_alpha = next_alpha;
        }
    }
}
}  // namespace detail_leftdock
using namespace detail_leftdock;

LeftDockPanel::LeftDockPanel(EditorDockContext ctx) : ctx_(ctx) {
    separator_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    empty_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    tab_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    tab_scroll_view_->setHorizontal(true);
    tab_scroll_view_->setRowStep(46.0f);
    tab_scroll_view_->setHorizontalBarThickness(kScrollBarHeight);
    tab_scroll_view_->setContentPainter([this](core::Ui& ui, int tx, int ty, int tw, int th, float scroll) {
        drawTabs(ui, tx, ty, tw, th, scroll);
    });
}

void LeftDockPanel::addContent(int id, std::unique_ptr<core::UiNode> content) {
    if (!content) return;
    content_[id] = content.get();
    addChild(std::move(content));
}

bool LeftDockPanel::hasOpenTabs() const {
    for (int i = 0; i < 5; ++i) {
        if (ctx_.dock.dock_open_[kTabOrder[i]]) return true;
    }
    return false;
}

int LeftDockPanel::contentTop() const {
    if (!hasOpenTabs()) return 16;
    int count = 0;
    for (int i = 0; i < 5; ++i) {
        if (ctx_.dock.dock_open_[kTabOrder[i]]) ++count;
    }
    const int cw = width() - 24;
    const int natural_total = count * kTabIconWidth + kTabGap * (count - 1);
    const bool show_close = natural_total + kTabCloseReserve * count <= cw;
    const int content_w = natural_total + (show_close ? kTabCloseReserve * count : 0);
    const bool overflow = content_w > cw;
    return 8 + 32 + (overflow ? 18 : 12);
}

void LeftDockPanel::layoutSelf() {
    const int top = contentTop();
    const bool open = hasOpenTabs();
    for (auto& item : content_) {
        core::UiNode* node = item.second;
        if (!node) continue;
        node->setBounds(x() + 14, y() + top, width() - 28, height() - top - 8);
        node->visible = open && ctx_.dock.dock_open_[item.first] &&
                        ctx_.dock.active_dock_panel_ == item.first;
    }
    core::UiNode::layoutSelf();
}

void LeftDockPanel::drawSelf(core::Ui& ui) {
    const int x = this->x();
    const int y = this->y();
    const int w = width();
    const int h = height();
    ui.panel(x, y, w, h);

    const bool grip_hot = ctx_.dock.resizing_left_panel_ || ctx_.dock.left_panel_resize_hover_;
    const int grip_x = x + w - 4;
    const int grip_y = y + h / 2 - 28;
    ui.fill(grip_x, grip_y, 3, 56, grip_hot ? theme::palette().accent : theme::palette().accent_soft);

    const int cx = x + 12;
    const int cw = w - 24;
    const int tab_h = 32;
    const int row_y = y + 8;

    int count = 0;
    int natural_total = 0;
    for (int i = 0; i < 5; ++i) {
        if (!ctx_.dock.dock_open_[kTabOrder[i]]) continue;
        ++count;
        natural_total += kTabIconWidth;
        if (count > 1) natural_total += kTabGap;
    }

    if (count == 0) {
        separator_->visible = false;
        empty_label_->visible = true;
        empty_label_->setBounds(cx, y + 16, cw, 0);
        empty_label_->setText(tr(Str::DockEmptyHint));
        empty_label_->setColorOverride(true, theme::palette().text_dim);
        if (tab_scroll_view_) {
            tab_scroll_view_->visible = false;
            tab_scroll_view_->setContentWidth(0.0f);
            tab_scroll_view_->resetScroll();
        }
        last_active_tab_ = -1;
        return;
    }

    empty_label_->visible = false;
    separator_->visible = true;

    const bool show_close = natural_total + kTabCloseReserve * count <= cw;
    const int content_w = natural_total + (show_close ? kTabCloseReserve * count : 0);
    const bool overflow = content_w > cw;
    if (tab_scroll_view_) {
        tab_scroll_view_->visible = true;
        tab_scroll_view_->setBounds(cx, row_y, cw, tab_h + (overflow ? kScrollBarHeight + 5 : 0));
        tab_scroll_view_->setContentWidth(overflow ? static_cast<float>(content_w) : static_cast<float>(cw));
        if (!overflow) {
            tab_scroll_view_->resetScroll();
        }
    }
    if (last_active_tab_ != ctx_.dock.active_dock_panel_) {
        last_active_tab_ = ctx_.dock.active_dock_panel_;
        if (overflow && tab_scroll_view_ && !tab_scroll_view_->draggingScrollBar()) {
            int offset = 0;
            int active_offset = -1;
            int active_width = 0;
            for (int i = 0; i < 5; ++i) {
                const int index = kTabOrder[i];
                if (!ctx_.dock.dock_open_[index]) continue;
                const int width_i = kTabIconWidth + (show_close ? kTabCloseReserve : 0);
                if (index == ctx_.dock.active_dock_panel_) {
                    active_offset = offset;
                    active_width = width_i;
                    break;
                }
                offset += width_i + kTabGap;
            }
            if (active_offset >= 0) {
                float scroll = tab_scroll_view_->scroll();
                if (static_cast<float>(active_offset) < scroll) scroll = static_cast<float>(active_offset);
                else if (static_cast<float>(active_offset + active_width) > scroll + static_cast<float>(cw)) {
                    scroll = static_cast<float>(active_offset + active_width - cw);
                }
                tab_scroll_view_->setScroll(scroll);
            }
        }
    }

    const int content_y = row_y + tab_h + (overflow ? 18 : 12);
    separator_->setBounds(cx, content_y - 7, cw, 1);
}

void LeftDockPanel::drawTabs(core::Ui& ui, int x, int y, int w, int h, float scroll) {
    (void)h;
    const bool input_phase = ui.isInputPhase();
    if (input_phase) tab_tooltip_.clear();
    const int tab_h = 32;
    int count = 0;
    int natural_total = 0;
    for (int i = 0; i < 5; ++i) {
        if (!ctx_.dock.dock_open_[kTabOrder[i]]) continue;
        ++count;
        natural_total += kTabIconWidth;
        if (count > 1) natural_total += kTabGap;
    }
    if (count == 0) return;
    const bool show_close = natural_total + kTabCloseReserve * count <= w;
    const int content_w = natural_total + (show_close ? kTabCloseReserve * count : 0);
    if (content_w <= w) {
        // 非溢出时页面把剩余宽度均分给各页签，右缘贴合可视区。
        const int entry_width = (w - kTabGap * (count - 1)) / count;
        const int extra = w - (entry_width * count + kTabGap * (count - 1));
        int offset = 0;
        int cursor = 0;
        const core::MouseState& mouse = ctx_.input.mouse;
        for (int i = 0; i < 5; ++i) {
            const int index = kTabOrder[i];
            if (!ctx_.dock.dock_open_[index]) continue;
            const int entry_width_i = entry_width + (cursor == count - 1 ? extra : 0);
            ++cursor;
            const int tx = x + offset;
            const int tab_id = ui_id_ranges::kLeftDockTabs.control(index);
            const bool active = ctx_.dock.active_dock_panel_ == index;
            const int icon_area = entry_width_i - (show_close ? kTabCloseReserve : 0);
            const int icon_cx = tx + icon_area / 2;
            const int icon_cy = y + tab_h / 2;
            bool closed = false;
            const bool hovered = mouse.x >= tx && mouse.x < tx + entry_width_i && mouse.y >= y && mouse.y < y + tab_h;
            const bool clicked = ui.dockTabClipped(tab_id, tx, y, entry_width_i, tab_h, "", active,
                                                   show_close ? &closed : nullptr, x, w);
            if (hovered && input_phase) {
                const int label_index = index;
                if (label_index == 3) {
                    tab_tooltip_ = tr(Str::ObjectBrowserTitle);
                } else if (label_index == 4) {
                    tab_tooltip_ = pick("内容浏览器", "Content Browser");
                } else {
                    tab_tooltip_ = toolLabel(static_cast<ToolMode>(label_index));
                }
                tab_tooltip_x_ = std::clamp(icon_cx, x, x + w);
                tab_tooltip_y_ = y + tab_h + 6;
            }
            const core::Rgba icon_color = active ? theme::palette().accent
                                                 : (hovered ? theme::palette().text_bright
                                                            : theme::palette().text_dim);
            drawDockTabIcon(ui, index, icon_cx, icon_cy, icon_color);
            const bool right_clicked = !show_close && mouse.right_pressed && hovered;
            if (closed || right_clicked) {
                ctx_.dock.closeDockPanelAt(index);
            } else if (clicked) {
                if (index == 3) ctx_.dock.openObjectBrowser();
                else if (index == 4) ctx_.workbenches.openMaterialBrowser();
                else ctx_.dock.openDockPanel(static_cast<ToolMode>(index));
            }
            offset += entry_width_i + kTabGap;
        }
        return;
    }

    const int scroll_int = static_cast<int>(scroll + 0.5f);
    int offset = 0;
    const core::MouseState& mouse = ctx_.input.mouse;
    for (int i = 0; i < 5; ++i) {
        const int index = kTabOrder[i];
        if (!ctx_.dock.dock_open_[index]) continue;
        const int entry_width = kTabIconWidth + (show_close ? kTabCloseReserve : 0);
        const int tx = x + offset - scroll_int;
        std::string label;
        if (index == 3) {
            label = tr(Str::ObjectBrowserTitle);
        } else if (index == 4) {
            label = pick("内容浏览器", "Content Browser");
        } else {
            label = toolLabel(static_cast<ToolMode>(index));
        }
        const int tab_id = ui_id_ranges::kLeftDockTabs.control(index);
        const bool active = ctx_.dock.active_dock_panel_ == index;
        const int icon_area = entry_width - (show_close ? kTabCloseReserve : 0);
        const int icon_cx = tx + icon_area / 2;
        const int icon_cy = y + tab_h / 2;
        const int visible_left = std::max(tx, x);
        const int visible_right = std::min(tx + entry_width, x + w);
        const bool hovered = mouse.x >= visible_left && mouse.x < visible_right && mouse.y >= y &&
                             mouse.y < y + tab_h;
        const bool icon_visible = icon_cx - kTabIconSize / 2 >= x && icon_cx + kTabIconSize / 2 <= x + w;
        bool closed = false;
        const bool clicked = ui.dockTabClipped(tab_id, tx, y, entry_width, tab_h, "", active,
                                               show_close ? &closed : nullptr, x, w);
        if (icon_visible) {
            const core::Rgba icon_color = active ? theme::palette().accent
                                                 : (hovered ? theme::palette().text_bright
                                                            : theme::palette().text_dim);
            drawDockTabIcon(ui, index, icon_cx, icon_cy, icon_color);
        }
        if (hovered && input_phase) {
            tab_tooltip_ = label;
            tab_tooltip_x_ = std::clamp(icon_cx, x, x + w);
            tab_tooltip_y_ = y + tab_h + 6;
        }
        const bool right_clicked = !show_close && mouse.right_pressed && hovered;
        if (closed || right_clicked) {
            ctx_.dock.closeDockPanelAt(index);
        } else if (clicked) {
            if (index == 3) ctx_.dock.openObjectBrowser();
            else if (index == 4) ctx_.workbenches.openMaterialBrowser();
            else ctx_.dock.openDockPanel(static_cast<ToolMode>(index));
        }
        offset += entry_width + kTabGap;
    }
}

void LeftDockPanel::postDraw() {
    drawTabTooltip(ctx_.ui);
}

void LeftDockPanel::drawTabTooltip(core::Ui& ui) {
    if (tab_tooltip_.empty()) return;
    const int text_w = ui.textWidth(tab_tooltip_.c_str(), 12);
    const int box_w = text_w + 16;
    const int box_h = 24;
    int bx = tab_tooltip_x_ - box_w / 2;
    bx = std::clamp(bx, 4, std::max(4, ctx_.window.width() - box_w - 4));
    int by = tab_tooltip_y_;
    if (by + box_h > ctx_.window.height() - 4) by = ctx_.window.height() - box_h - 4;
    ui.fill(bx + 2, by + 2, box_w, box_h, core::rgba(0, 0, 0, 90));
    ui.fill(bx, by, box_w, box_h, theme::palette().panel_bg_soft);
    ui.stroke(bx, by, box_w, box_h, theme::palette().panel_border);
    ui.text(bx + 8, by + 3, tab_tooltip_.c_str(), theme::palette().text, 12);
}

}  // namespace editor
}  // namespace cec
