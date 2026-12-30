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
// 页签视觉顺序：对象 -> 地形 -> 行政区 -> 参数面板 -> 内容浏览器（注意 ToolMode 枚举值为 地形0/行政区1/对象2）。
constexpr int kTabOrder[5] = {static_cast<int>(ToolMode::Object), static_cast<int>(ToolMode::Terrain),
                              static_cast<int>(ToolMode::Region), 3, 4};
constexpr int kTabIdBase = 2300000;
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
        return iconNearSegment(x, y, -8.0f, -4.9f, 8.0f, -4.9f, 1.0f) ||
               iconNearSegment(x, y, -8.0f, 4.9f, 8.0f, 4.9f, 1.0f) ||
               iconInDisk(x, y, -3.6f, -4.9f, 3.0f) || iconInDisk(x, y, 3.6f, 4.9f, 3.0f);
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

LeftDockPanel::LeftDockPanel(EditorContext& ctx) : ctx_(ctx) {
    separator_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    empty_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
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
    tab_tooltip_.clear();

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
            entry.label = pick("内容浏览器", "Content Browser");
        } else {
            entry.label = toolLabel(static_cast<ToolMode>(index));
        }
        entry.width = kTabIconWidth;
        tabs.push_back(std::move(entry));
    }

    if (tabs.empty()) {
        separator_->visible = false;
        empty_label_->visible = true;
        empty_label_->setBounds(cx, y + 16, cw, 0);
        empty_label_->setText(tr(Str::DockEmptyHint));
        empty_label_->setColorOverride(true, theme::palette().text_dim);
        tab_scroll_ = 0.0f;
        tab_max_scroll_ = 0.0f;
        tab_content_width_ = 0.0f;
        last_active_tab_ = -1;
        dragging_tab_scrollbar_ = false;
        return;
    }

    empty_label_->visible = false;
    separator_->visible = true;

    int natural_total = 0;
    for (const TabEntry& entry : tabs) natural_total += entry.width;
    natural_total += kTabGap * (static_cast<int>(tabs.size()) - 1);
    // 宽度足够时显示关闭按钮；空间紧张时隐藏关闭按钮，把空间全部让给页签图标。
    const int close_extra_per_tab = kTabCloseReserve;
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
    tab_max_scroll_ = overflow ? max_scroll : 0.0f;
    tab_content_width_ = overflow ? static_cast<float>(std::max(1, content_w)) : 0.0f;
    tab_track_x_ = cx;
    tab_track_y_ = row_y + tab_h + 3;
    tab_track_w_ = cw;
    tab_strip_y_ = row_y;
    tab_strip_h_ = tab_h + kScrollBarHeight + 8;
    if (!overflow) {
        tab_scroll_ = 0.0f;
        dragging_tab_scrollbar_ = false;
    } else {
        tab_scroll_ = std::clamp(tab_scroll_, 0.0f, max_scroll);
    }

    const int bar_y = row_y + tab_h + 3;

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
        const int icon_area = entry.width - (show_close ? kTabCloseReserve : 0);
        const int icon_cx = tx + icon_area / 2;
        const int icon_cy = row_y + tab_h / 2;
        const int visible_left = std::max(tx, cx);
        const int visible_right = std::min(tx + entry.width, cx + cw);
        const bool hovered = mouse.x >= visible_left && mouse.x < visible_right && mouse.y >= row_y &&
                             mouse.y < row_y + tab_h;
        const bool icon_visible =
            icon_cx - kTabIconSize / 2 >= cx && icon_cx + kTabIconSize / 2 <= cx + cw;
        const bool clicked = ui.dockTabClipped(tab_id, tx, row_y, entry.width, tab_h, "", active,
                                               show_close ? &closed : nullptr, cx, cw);
        if (icon_visible) {
            const core::Rgba icon_color = active ? theme::palette().accent
                                                 : (hovered ? theme::palette().text_bright
                                                            : theme::palette().text_dim);
            drawDockTabIcon(ui, entry.index, icon_cx, icon_cy, icon_color);
        }
        if (hovered) {
            tab_tooltip_ = entry.label;
            tab_tooltip_x_ = std::clamp(icon_cx, cx, cx + cw);
            tab_tooltip_y_ = row_y + tab_h + 6;
        }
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
        const bool over_bar = ctx_.input.mouse.x >= track_x && ctx_.input.mouse.x < track_x + track_w &&
                              ctx_.input.mouse.y >= bar_y - 3 &&
                              ctx_.input.mouse.y < bar_y + kScrollBarHeight + 3;
        if (over_bar || dragging_tab_scrollbar_) ui.setCursorHand(true);
        if (over_bar) ui.blockRect(track_x, bar_y - 3, track_w, kScrollBarHeight + 6);
        const bool hot = dragging_tab_scrollbar_ ||
                         (ctx_.input.mouse.x >= thumb_x && ctx_.input.mouse.x < thumb_x + thumb_w &&
                          ctx_.input.mouse.y >= bar_y - 3 && ctx_.input.mouse.y < bar_y + kScrollBarHeight + 3);
        ui.fill(track_x, bar_y, track_w, kScrollBarHeight, theme::palette().panel_bg_soft);
        ui.fill(thumb_x, bar_y, thumb_w, kScrollBarHeight,
                hot ? theme::palette().accent : theme::palette().accent_soft);
    }

    const int content_y = row_y + tab_h + (overflow ? 18 : 12);
    separator_->setBounds(cx, content_y - 7, cw, 1);
}

void LeftDockPanel::updateSelf(core::InputState& input, float dt) {
    (void)dt;
    const core::MouseState& mouse = input.mouse;
    if (tab_max_scroll_ <= 0.0f || tab_track_w_ <= 0) {
        dragging_tab_scrollbar_ = false;
        return;
    }
    const int thumb_w = std::max(24, static_cast<int>(static_cast<float>(tab_track_w_) * tab_track_w_ /
                                                      tab_content_width_));
    const int travel = std::max(1, tab_track_w_ - thumb_w);
    const int thumb_x = tab_track_x_ +
                        static_cast<int>(static_cast<float>(travel) * (tab_scroll_ / tab_max_scroll_));
    const int hit_y = tab_track_y_ - 3;
    const int hit_h = kScrollBarHeight + 6;
    const bool over_bar = mouse.x >= tab_track_x_ && mouse.x < tab_track_x_ + tab_track_w_ && mouse.y >= hit_y &&
                          mouse.y < hit_y + hit_h;
    const bool over_strip = mouse.x >= tab_track_x_ && mouse.x < tab_track_x_ + tab_track_w_ &&
                            mouse.y >= tab_strip_y_ && mouse.y < tab_strip_y_ + tab_strip_h_;
    if (mouse.wheel != 0 && over_strip) {
        tab_scroll_ = std::clamp(tab_scroll_ - static_cast<float>(mouse.wheel) * 46.0f, 0.0f, tab_max_scroll_);
        input.wheel_consumed = true;
    }
    if (dragging_tab_scrollbar_) {
        if (!mouse.left) {
            dragging_tab_scrollbar_ = false;
        } else {
            const int nx = std::clamp(mouse.x - static_cast<int>(tab_scroll_drag_offset_ + 0.5f), tab_track_x_,
                                      tab_track_x_ + travel);
            const float ratio = static_cast<float>(nx - tab_track_x_) / static_cast<float>(travel);
            tab_scroll_ = std::clamp(ratio * tab_max_scroll_, 0.0f, tab_max_scroll_);
        }
    } else if (mouse.left_pressed && over_bar) {
        const bool on_thumb = mouse.x >= thumb_x && mouse.x < thumb_x + thumb_w;
        const int offset = on_thumb ? mouse.x - thumb_x : thumb_w / 2;
        tab_scroll_drag_offset_ = static_cast<float>(offset);
        dragging_tab_scrollbar_ = true;
        const int nx = std::clamp(mouse.x - offset, tab_track_x_, tab_track_x_ + travel);
        const float ratio = static_cast<float>(nx - tab_track_x_) / static_cast<float>(travel);
        tab_scroll_ = std::clamp(ratio * tab_max_scroll_, 0.0f, tab_max_scroll_);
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
