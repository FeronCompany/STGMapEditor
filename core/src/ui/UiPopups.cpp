#include "ui/Ui.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

namespace cec {
namespace core {

namespace detail_ui {

Vec3 hsvToRgb(float h, float s, float v) {
    h = std::fmod(h, 360.0f);
    if (h < 0.0f) h += 360.0f;
    float c = v * s;
    float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
    float m = v - c;
    float r = 0.0f, g = 0.0f, b = 0.0f;
    if (h < 60.0f) {
        r = c;
        g = x;
    } else if (h < 120.0f) {
        r = x;
        g = c;
    } else if (h < 180.0f) {
        g = c;
        b = x;
    } else if (h < 240.0f) {
        g = x;
        b = c;
    } else if (h < 300.0f) {
        r = x;
        b = c;
    } else {
        r = c;
        b = x;
    }
    return Vec3(r + m, g + m, b + m);
}

constexpr int kPaletteColumns = 12;
constexpr int kPaletteRows = 5;
constexpr int kPaletteCell = 15;
constexpr int kPaletteMargin = 4;
constexpr int kPaletteSliderRows = 3;
constexpr int kPaletteSliderStep = 17;
constexpr int kPaletteFooterH = 76;

Vec3 paletteCellColor(int col, int row) {
    if (row < kPaletteRows - 1) {
        static const float kSaturation[kPaletteRows - 1] = {0.95f, 0.85f, 0.70f, 0.52f};
        static const float kValue[kPaletteRows - 1] = {0.34f, 0.60f, 0.86f, 1.00f};
        float hue = static_cast<float>(col) * (360.0f / kPaletteColumns);
        return hsvToRgb(hue, kSaturation[row], kValue[row]);
    }
    float t = 0.04f + static_cast<float>(col) * (0.94f / (kPaletteColumns - 1));
    return Vec3(t, t, t);
}

// 试听图标：无边框小扬声器与声波；试听进行中显示停止方块。
void drawPreviewGlyph(Ui& ui, int cx, int cy, const Rgba& color, bool active) {
    if (active) {
        ui.fill(cx - 4, cy - 4, 8, 8, color);
        return;
    }
    ui.fill(cx - 7, cy - 2, 4, 5, color);
    for (int dx = 0; dx < 6; ++dx) {
        const int half = 2 + dx / 2;
        ui.fill(cx - 3 + dx, cy - half, 1, half * 2 + 1, color);
    }
    for (int radius : {4, 7}) {
        for (int y = -radius; y <= radius; ++y) {
            if (std::abs(y) > (radius * 6) / 10) continue;
            const int x = static_cast<int>(std::lround(std::sqrt(static_cast<double>(radius * radius - y * y))));
            ui.fill(cx + 2 + x, cy + y, 1, 1, color);
        }
    }
}

}  // namespace detail_ui
using namespace detail_ui;

void Ui::openPopup(int id, PopupKind kind, int x, int y, int w, int h) {
    if (popup_kind_ == PopupKind::SearchList) {
        stopSearchPreview();
        search_preview_callback_ = nullptr;
        search_display_items_.clear();
        search_item_details_.clear();
    }
    open_id_ = id;
    popup_kind_ = kind;
    popup_w_ = w;
    popup_h_ = h;
    popup_x_ = std::clamp(x, 4, std::max(4, width_ - w - 4));
    popup_y_ = (y + h <= height_ - 4) ? y : std::max(4, y - h);
    if (popup_y_ + h > height_ - 4) popup_y_ = std::max(4, popup_y_ - h - 6);
    popup_just_opened_ = true;
}

void Ui::dropdown(int id, int x, int y, int w, int h, const char* const* items, int count, int* selected) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    blockRect(x, y, w, h);
    if (inside) {
        over_ui_ = true;
        setCursorHand(true);
        if (press_) {
            if (open_id_ == id) {
                open_id_ = 0;
                popup_kind_ = PopupKind::None;
            } else {
                popup_items_ = items;
                popup_count_ = count;
                popup_selected_ = selected;
                popup_item_h_ = h;
                openPopup(id, PopupKind::List, x, y + h + 2, w, count * h);
            }
        }
    }

    const bool open = (open_id_ == id);
    Rgba background = style().button;
    if (open) {
        background = style().button_active;
    } else if (inside) {
        background = style().button_hover;
    }
    fill(x, y, w, h, background);
    stroke(x, y, w, h, open ? style().button_active_border : style().button_border);

    const char* label = (selected && *selected >= 0 && *selected < count) ? items[*selected] : "";
    int tx = x + (w - textWidth(label, 12)) / 2 - 6;
    text(tx, y + (h - 17) / 2, label, open ? style().text_on_active : style().text, 12);

    int ax = x + w - 14;
    int ay = y + h / 2 - 2;
    for (int i = 0; i < 4; ++i) {
        fill(ax + i, ay + i, 7 - i * 2, 1, style().arrow);
    }
}

void Ui::searchableDropdown(int id, int x, int y, int w, int h, const char* label,
                            const std::vector<std::string>& items, int* selected, std::string* search,
                            const char* placeholder, const std::function<void(int)>& on_preview,
                            const std::vector<std::string>& display_items,
                            const std::vector<std::string>& item_details) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    blockRect(x, y, w, h);
    if (inside) {
        over_ui_ = true;
        setCursorHand(true);
        if (press_) {
            if (open_id_ == id) {
                closePopup();
            } else {
                search_items_ = items;
                search_display_items_ = display_items.size() == items.size() ? display_items : items;
                search_item_details_ =
                    item_details.size() == items.size() ? item_details : std::vector<std::string>();
                popup_selected_ = selected;
                if (search) search->clear();
                search_text_ = search;
                search_placeholder_ = placeholder ? placeholder : "";
                search_scroll_ = 0;
                search_field_id_ = id + 1000001;
                search_focus_pending_ = true;
                text_id_ = 0;
                text_edit_len_ = 0;
                text_edit_[0] = 0;
                text_edit_cursor_ = 0;
                text_edit_selection_anchor_ = 0;
                text_dragging_ = false;
                const int popup_w = std::max(w, 240);
                openPopup(id, PopupKind::SearchList, x, y + h + 2, popup_w, 330);
                search_preview_callback_ = on_preview;
                search_preview_index_ = -1;
                marquee_id_ = 0;
                marquee_time_ = 0.0f;
            }
        }
    }
    const bool open = (open_id_ == id);
    Rgba background = style().button;
    if (open) background = style().button_active;
    else if (inside) background = style().button_hover;
    fill(x, y, w, h, background);
    stroke(x, y, w, h, open ? style().button_active_border : style().button_border);
    const char* text_value = label ? label : "";
    const int label_w = textWidth(text_value, 12);
    text(x + std::max(4, (w - label_w) / 2 - 6), y + (h - 17) / 2, text_value,
         open ? style().text_on_active : style().text, 12, false, std::max(8, w - 24));
    const int ax = x + w - 14;
    const int ay = y + h / 2 - 2;
    for (int i = 0; i < 4; ++i) fill(ax + i, ay + i, 7 - i * 2, 1, style().arrow);
}

int Ui::menu(int id, int x, int y, int w, int h, const char* label, const char* const* items, const bool* checked,
             int count, const MenuSubmenu* submenus, int* out_sub_item, bool keep_open_on_select) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    blockRect(x, y, w, h);
    if (inside) {
        over_ui_ = true;
        setCursorHand(true);
        if (press_) {
            if (open_id_ == id) {
                open_id_ = 0;
                popup_kind_ = PopupKind::None;
                menu_submenus_ = nullptr;
                menu_keep_open_ = false;
                menu_sub_open_ = -1;
            } else if (items && count > 0) {
                const int extra = (checked != nullptr) ? 40 : 24;
                int pw = w;
                for (int i = 0; i < count; ++i) {
                    const int sub_extra = (submenus && submenus[i].items && submenus[i].count > 0) ? 16 : 0;
                    pw = std::max(pw, textWidth(items[i], 12) + extra + sub_extra);
                }
                popup_items_ = items;
                popup_count_ = count;
                menu_checked_ = checked;
                menu_submenus_ = submenus;
                menu_keep_open_ = keep_open_on_select;
                menu_sub_open_ = -1;
                menu_sub_pending_ = -1;
                menu_sub_w_ = 0;
                menu_sub_h_ = 0;
                popup_selected_ = nullptr;
                popup_item_h_ = h;
                menu_pending_ = -1;
                menu_pending_id_ = 0;
                openPopup(id, PopupKind::Menu, x, y + h + 2, pw, count * h);
            }
        }
    }

    // 菜单按钮采用淡化背景与边框的轻量样式，不绘制下拉三角。
    const bool open = (open_id_ == id);
    Rgba background = style().panel_bg;
    background.a = 118;
    Rgba border = style().panel_border;
    border.a = 84;
    Rgba text_color = style().text_dim;
    if (open) {
        background = style().accent_soft;
        border = style().accent;
        border.a = 150;
        text_color = style().text_bright;
    } else if (inside) {
        background = style().button_hover;
        background.a = 150;
        border = style().panel_border;
        border.a = 140;
        text_color = style().text;
    }
    fill(x, y, w, h, background);
    stroke(x, y, w, h, border);
    const int label_w = textWidth(label, 12, open);
    text(x + (w - label_w) / 2, y + (h - 17) / 2, label, text_color, 12, open);

    // 仅消费属于当前菜单的选中结果，避免多个菜单在同一帧内串用结果。
    int picked = -1;
    int sub_picked = -1;
    if (menu_pending_id_ == id) {
        picked = menu_pending_;
        sub_picked = menu_sub_pending_;
        menu_pending_ = -1;
        menu_sub_pending_ = -1;
        menu_pending_id_ = 0;
    }
    if (out_sub_item) *out_sub_item = sub_picked;
    return picked;
}

bool Ui::popupContains(int x, int y) const {
    if (!open_id_) return false;
    if (x >= popup_x_ && x < popup_x_ + popup_w_ && y >= popup_y_ && y < popup_y_ + popup_h_) return true;
    if (popup_kind_ == PopupKind::Menu && menu_sub_open_ >= 0 && menu_sub_w_ > 0 && menu_sub_h_ > 0 &&
        x >= menu_sub_x_ && x < menu_sub_x_ + menu_sub_w_ && y >= menu_sub_y_ && y < menu_sub_y_ + menu_sub_h_) {
        return true;
    }
    return false;
}

void Ui::drawPopups() {
    if (!open_id_) return;
    if (mouse_pressed_ && !popup_just_opened_ && !popupContains(mouse_.x, mouse_.y)) {
        if (palette_edit_channel_ >= 0) {
            if (palette_edit_len_ > 0 && popup_color_) {
                int val = std::clamp(std::atoi(palette_edit_text_), 0, 255);
                float v = static_cast<float>(val) / 255.0f;
                if (palette_edit_channel_ == 0) popup_color_->x = v;
                else if (palette_edit_channel_ == 1) popup_color_->y = v;
                else popup_color_->z = v;
                color_pick_event_id_ = open_id_;
            }
            palette_edit_channel_ = -1;
        }
        stopSearchPreview();
        search_preview_callback_ = nullptr;
        if (popup_kind_ == PopupKind::SearchList && text_id_ == search_field_id_) text_id_ = 0;
        search_text_ = nullptr;
        search_display_items_.clear();
        search_item_details_.clear();
        search_focus_pending_ = false;
        open_id_ = 0;
        popup_kind_ = PopupKind::None;
        menu_submenus_ = nullptr;
        menu_keep_open_ = false;
        menu_sub_open_ = -1;
        menu_sub_pending_ = -1;
        menu_sub_w_ = 0;
        menu_sub_h_ = 0;
        popup_just_opened_ = false;
        return;
    }
    if (popup_kind_ == PopupKind::Palette) {
        drawPalettePopup();
        return;
    }
    if (popup_kind_ == PopupKind::Menu) {
        drawMenuPopup();
        return;
    }
    if (popup_kind_ == PopupKind::SearchList) {
        drawSearchablePopup();
        return;
    }
    if (!popup_items_ || !popup_selected_) return;

    fill(popup_x_ + 2, popup_y_ + 3, popup_w_, popup_h_, style().popup_shadow);
    fill(popup_x_, popup_y_, popup_w_, popup_h_, style().panel_bg_soft);
    stroke(popup_x_, popup_y_, popup_w_, popup_h_, style().panel_border);
    blockRect(popup_x_, popup_y_, popup_w_, popup_h_);

    int picked = -1;
    bool inside_any = false;
    for (int i = 0; i < popup_count_; ++i) {
        int iy = popup_y_ + i * popup_item_h_;
        bool hot = mouse_.x >= popup_x_ && mouse_.x < popup_x_ + popup_w_ && mouse_.y >= iy &&
                   mouse_.y < iy + popup_item_h_;
        if (hot) {
            inside_any = true;
            over_ui_ = true;
            setCursorHand(true);
            fill(popup_x_ + 1, iy, popup_w_ - 2, popup_item_h_, style().popup_hover);
        }
        if (i == *popup_selected_) {
            fill(popup_x_ + 1, iy + 2, 3, popup_item_h_ - 4, style().accent);
        }
        text(popup_x_ + 10, iy + (popup_item_h_ - 17) / 2, popup_items_[i], style().text, 12);
        if (hot && mouse_pressed_ && !popup_just_opened_) picked = i;
    }

    if (picked >= 0) {
        *popup_selected_ = picked;
        open_id_ = 0;
    } else if (mouse_pressed_ && !popup_just_opened_ && !inside_any) {
        open_id_ = 0;
    }
    popup_just_opened_ = false;
}

void Ui::drawSearchablePopup() {
    const int pad = 6;
    const int search_h = 28;
    const int row_h = 24;
    const int max_rows = 10;
    const int list_top = popup_y_ + pad + search_h + 6;
    std::string empty;
    std::string* search = search_text_ ? search_text_ : &empty;
    std::string query = *search;
    for (char& c : query) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    std::vector<int> filtered;
    filtered.reserve(search_items_.size());
    for (int i = 0; i < static_cast<int>(search_items_.size()); ++i) {
        std::string label = search_items_[static_cast<size_t>(i)];
        for (char& c : label) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        if (query.empty() || label.find(query) != std::string::npos) filtered.push_back(i);
    }
    const int visible_rows = std::min(static_cast<int>(filtered.size()), max_rows);
    popup_h_ = pad * 2 + search_h + 6 + std::max(1, visible_rows) * row_h;
    const int list_x = popup_x_ + pad;
    const int list_w = popup_w_ - pad * 2;
    const bool previewable = static_cast<bool>(search_preview_callback_);
    constexpr int preview_w = 24;
    constexpr int name_text_max_w = 134;

    fill(popup_x_ + 2, popup_y_ + 3, popup_w_, popup_h_, style().popup_shadow);
    fill(popup_x_, popup_y_, popup_w_, popup_h_, style().panel_bg_soft);
    stroke(popup_x_, popup_y_, popup_w_, popup_h_, style().panel_border);
    blockRect(popup_x_, popup_y_, popup_w_, popup_h_);

    const bool over_list = mouse_.x >= popup_x_ && mouse_.x < popup_x_ + popup_w_ &&
                           mouse_.y >= list_top && mouse_.y < list_top + visible_rows * row_h;
    if (over_list && mouse_.wheel != 0) {
        search_scroll_ -= mouse_.wheel * row_h;
    }
    const int max_scroll = std::max(0, static_cast<int>(filtered.size()) - max_rows) * row_h;
    search_scroll_ = std::clamp(search_scroll_, 0, max_scroll);

    textField(search_field_id_, popup_x_ + pad, popup_y_ + pad, popup_w_ - pad * 2, search_h, search);
    if (search_focus_pending_) {
        search_focus_pending_ = false;
        text_id_ = search_field_id_;
        text_edit_len_ = 0;
        text_edit_[0] = 0;
        text_edit_cursor_ = 0;
        text_edit_selection_anchor_ = 0;
        text_dragging_ = false;
    }
    if (search->empty() && !search_placeholder_.empty() && text_id_ != search_field_id_) {
        text(popup_x_ + pad + 8, popup_y_ + pad + 5, search_placeholder_.c_str(), style().text_faint, 12);
    }

    if (filtered.empty()) {
        text(list_x + 6, list_top + 4, "", style().text_faint, 12);
        if (key_escape_) {
            if (text_id_ == search_field_id_) text_id_ = 0;
            stopSearchPreview();
            search_preview_callback_ = nullptr;
            open_id_ = 0;
            popup_kind_ = PopupKind::None;
            search_text_ = nullptr;
            search_display_items_.clear();
            search_item_details_.clear();
            search_focus_pending_ = false;
        }
        popup_just_opened_ = false;
        return;
    }

    const int first = search_scroll_ / row_h;
    int picked = -1;
    for (int row = 0; row < visible_rows; ++row) {
        const int list_index = first + row;
        if (list_index >= static_cast<int>(filtered.size())) break;
        const int original_index = filtered[static_cast<size_t>(list_index)];
        const int iy = list_top + row * row_h;
        const bool hot = mouse_.x >= list_x && mouse_.x < list_x + list_w && mouse_.y >= iy &&
                         mouse_.y < iy + row_h;
        const int preview_x = list_x + list_w - preview_w - 2;
        const bool preview_hot = previewable && mouse_.x >= preview_x && mouse_.x < preview_x + preview_w &&
                                 mouse_.y >= iy && mouse_.y < iy + row_h;
        const std::string& display_text =
            original_index < static_cast<int>(search_display_items_.size())
                ? search_display_items_[static_cast<size_t>(original_index)]
                : search_items_[static_cast<size_t>(original_index)];
        const std::string* detail = original_index < static_cast<int>(search_item_details_.size())
                                        ? &search_item_details_[static_cast<size_t>(original_index)]
                                        : nullptr;
        const int detail_font = 10;
        const int detail_w = (detail && !detail->empty()) ? textWidth(detail->c_str(), detail_font) : 0;
        int right_limit = list_x + list_w - 2;
        if (previewable) right_limit -= preview_w;
        int detail_x = 0;
        if (detail_w > 0) {
            detail_x = right_limit - detail_w;
            right_limit = detail_x - 3;
        }
        const int name_x = list_x + 5;
        const int name_max_w = std::max(24, std::min(name_text_max_w, right_limit - name_x));
        if (hot) {
            over_ui_ = true;
            setCursorHand(true);
            fill(list_x, iy, list_w, row_h, style().popup_hover);
        }
        if (popup_selected_ && original_index == *popup_selected_) {
            fill(list_x + 1, iy + 2, 3, row_h - 4, style().accent);
        }
        marqueeText(0x40000000 | (original_index & 0xFFFF), name_x, iy + (row_h - 17) / 2,
                    display_text.c_str(), style().text, 12, false, name_max_w, hot);
        if (detail_w > 0) {
            text(detail_x, iy + (row_h - 14) / 2, detail->c_str(), style().text_dim, detail_font, false,
                 detail_w + 2);
        }
        bool preview_clicked = false;
        if (preview_hot && mouse_pressed_ && !popup_just_opened_) {
            preview_clicked = true;
            if (search_preview_index_ == original_index) {
                search_preview_index_ = -1;
                if (search_preview_callback_) search_preview_callback_(-1);
            } else {
                search_preview_index_ = original_index;
                if (search_preview_callback_) search_preview_callback_(original_index);
            }
            if (text_id_ == 0) text_id_ = search_field_id_;
        }
        if (previewable) {
            const bool active = search_preview_index_ == original_index;
            const Rgba color = active ? style().accent
                                      : (preview_hot ? style().text_bright : style().text_dim);
            drawPreviewGlyph(*this, preview_x + preview_w / 2 - 1, iy + row_h / 2, color, active);
        }
        if (hot && mouse_pressed_ && !popup_just_opened_ && !preview_clicked) picked = original_index;
    }
    if (search_scroll_ + max_rows * row_h < static_cast<int>(filtered.size()) * row_h) {
        fill(popup_x_ + popup_w_ - 5, list_top, 3, visible_rows * row_h, style().track_bg);
        const int total_h = static_cast<int>(filtered.size()) * row_h;
        const int bar_h = std::max(16, visible_rows * row_h * visible_rows * row_h / std::max(1, total_h));
        const int bar_y = list_top + search_scroll_ * std::max(1, visible_rows * row_h - bar_h) /
                                       std::max(1, max_scroll);
        fill(popup_x_ + popup_w_ - 5, bar_y, 3, bar_h, style().accent);
    }

    if (picked >= 0) {
        if (popup_selected_) *popup_selected_ = picked;
        if (text_id_ == search_field_id_) text_id_ = 0;
        stopSearchPreview();
        search_preview_callback_ = nullptr;
        search_text_ = nullptr;
        search_display_items_.clear();
        search_item_details_.clear();
        search_focus_pending_ = false;
        open_id_ = 0;
        popup_kind_ = PopupKind::None;
    } else if (key_escape_) {
        if (text_id_ == search_field_id_) text_id_ = 0;
        stopSearchPreview();
        search_preview_callback_ = nullptr;
        search_text_ = nullptr;
        search_display_items_.clear();
        search_item_details_.clear();
        search_focus_pending_ = false;
        open_id_ = 0;
        popup_kind_ = PopupKind::None;
    }
    popup_just_opened_ = false;
}

void Ui::stopSearchPreview() {
    if (search_preview_index_ < 0) return;
    search_preview_index_ = -1;
    if (search_preview_callback_) search_preview_callback_(-1);
}

void Ui::drawMenuPopup() {
    if (!popup_items_ || popup_count_ <= 0) return;

    fill(popup_x_ + 2, popup_y_ + 3, popup_w_, popup_h_, style().popup_shadow);
    fill(popup_x_, popup_y_, popup_w_, popup_h_, style().panel_bg_soft);
    stroke(popup_x_, popup_y_, popup_w_, popup_h_, style().panel_border);
    blockRect(popup_x_, popup_y_, popup_w_, popup_h_);

    auto submenuHasItems = [&](int index) {
        return menu_submenus_ && index >= 0 && index < popup_count_ && menu_submenus_[index].items &&
               menu_submenus_[index].count > 0;
    };
    auto computeSubmenuRect = [&](int index, int* rx, int* ry, int* rw, int* rh) {
        const MenuSubmenu& submenu = menu_submenus_[index];
        int sw = 120;
        for (int j = 0; j < submenu.count; ++j) sw = std::max(sw, textWidth(submenu.items[j], 12) + 24);
        const int sh = submenu.count * popup_item_h_;
        int sx = popup_x_ + popup_w_ + 2;
        if (sx + sw > width_ - 4) sx = std::max(4, popup_x_ - sw - 2);
        int sy = popup_y_ + index * popup_item_h_ - 4;
        sy = std::clamp(sy, 4, std::max(4, height_ - sh - 4));
        *rx = sx;
        *ry = sy;
        *rw = sw;
        *rh = sh;
    };

    const bool had_open_sub = submenuHasItems(menu_sub_open_);
    int prev_sub_x = 0;
    int prev_sub_y = 0;
    int prev_sub_w = 0;
    int prev_sub_h = 0;
    if (had_open_sub) computeSubmenuRect(menu_sub_open_, &prev_sub_x, &prev_sub_y, &prev_sub_w, &prev_sub_h);
    const bool mouse_over_prev_sub = had_open_sub && mouse_.x >= prev_sub_x && mouse_.x < prev_sub_x + prev_sub_w &&
                                     mouse_.y >= prev_sub_y && mouse_.y < prev_sub_y + prev_sub_h;

    int picked = -1;
    int picked_sub = -1;
    bool inside_any = mouse_over_prev_sub;
    int hover_top = -1;
    for (int i = 0; i < popup_count_; ++i) {
        const int iy = popup_y_ + i * popup_item_h_;
        const bool hot = mouse_.x >= popup_x_ && mouse_.x < popup_x_ + popup_w_ && mouse_.y >= iy &&
                         mouse_.y < iy + popup_item_h_;
        if (hot) {
            inside_any = true;
            over_ui_ = true;
            setCursorHand(true);
            fill(popup_x_ + 1, iy, popup_w_ - 2, popup_item_h_, style().popup_hover);
            hover_top = i;
        }
        const bool has_checks = menu_checked_ != nullptr;
        if (has_checks) {
            const bool checked = menu_checked_[i];
            const int box_x = popup_x_ + 10;
            const int box_y = iy + (popup_item_h_ - 12) / 2;
            fill(box_x, box_y, 12, 12, checked ? style().accent : style().check_off);
            stroke(box_x, box_y, 12, 12, style().check_border);
            if (checked) fill(box_x + 3, box_y + 3, 6, 6, style().check_mark);
        }
        text(popup_x_ + (has_checks ? 30 : 12), iy + (popup_item_h_ - 17) / 2, popup_items_[i], style().text, 12);
        if (submenuHasItems(i)) {
            const int ax = popup_x_ + popup_w_ - 12;
            const int ay = iy + popup_item_h_ / 2 - 3;
            fill(ax, ay, 1, 6, style().text_dim);
            fill(ax + 1, ay + 1, 1, 4, style().text_dim);
            fill(ax + 2, ay + 2, 1, 2, style().text_dim);
        }
        if (hot && mouse_pressed_ && !popup_just_opened_ && !submenuHasItems(i)) picked = i;
    }

    if (hover_top >= 0) {
        if (submenuHasItems(hover_top)) menu_sub_open_ = hover_top;
        else menu_sub_open_ = -1;
    } else if (!mouse_over_prev_sub) {
        menu_sub_open_ = -1;
    }

    if (submenuHasItems(menu_sub_open_)) {
        computeSubmenuRect(menu_sub_open_, &menu_sub_x_, &menu_sub_y_, &menu_sub_w_, &menu_sub_h_);
        fill(menu_sub_x_ + 2, menu_sub_y_ + 3, menu_sub_w_, menu_sub_h_, style().popup_shadow);
        fill(menu_sub_x_, menu_sub_y_, menu_sub_w_, menu_sub_h_, style().panel_bg_soft);
        stroke(menu_sub_x_, menu_sub_y_, menu_sub_w_, menu_sub_h_, style().panel_border);
        blockRect(menu_sub_x_, menu_sub_y_, menu_sub_w_, menu_sub_h_);
        const MenuSubmenu& submenu = menu_submenus_[menu_sub_open_];
        for (int j = 0; j < submenu.count; ++j) {
            const int jy = menu_sub_y_ + j * popup_item_h_;
            const bool hot = mouse_.x >= menu_sub_x_ && mouse_.x < menu_sub_x_ + menu_sub_w_ && mouse_.y >= jy &&
                             mouse_.y < jy + popup_item_h_;
            if (hot) {
                inside_any = true;
                over_ui_ = true;
                setCursorHand(true);
                fill(menu_sub_x_ + 1, jy, menu_sub_w_ - 2, popup_item_h_, style().popup_hover);
                if (mouse_pressed_ && !popup_just_opened_) {
                    picked = menu_sub_open_;
                    picked_sub = j;
                }
            }
            text(menu_sub_x_ + 10, jy + (popup_item_h_ - 17) / 2, submenu.items[j], style().text, 12);
        }
    } else {
        menu_sub_w_ = 0;
        menu_sub_h_ = 0;
    }

    if (picked >= 0) {
        menu_pending_id_ = open_id_;
        menu_pending_ = picked;
        menu_sub_pending_ = picked_sub;
        if (menu_keep_open_) {
            menu_sub_open_ = -1;
            menu_sub_x_ = 0;
            menu_sub_y_ = 0;
            menu_sub_w_ = 0;
            menu_sub_h_ = 0;
        } else {
            open_id_ = 0;
            popup_kind_ = PopupKind::None;
            menu_submenus_ = nullptr;
            menu_keep_open_ = false;
            menu_sub_open_ = -1;
            menu_sub_x_ = 0;
            menu_sub_y_ = 0;
            menu_sub_w_ = 0;
            menu_sub_h_ = 0;
        }
    } else if (mouse_pressed_ && !popup_just_opened_ && !inside_any) {
        open_id_ = 0;
        popup_kind_ = PopupKind::None;
        menu_submenus_ = nullptr;
        menu_keep_open_ = false;
        menu_sub_open_ = -1;
        menu_sub_x_ = 0;
        menu_sub_y_ = 0;
        menu_sub_w_ = 0;
        menu_sub_h_ = 0;
    }
    popup_just_opened_ = false;
}

bool Ui::openPalette(int id, int anchor_x, int anchor_y, Vec3* color) {
    if (!color) return false;
    popup_color_ = color;
    palette_slider_ = -1;
    palette_edit_channel_ = -1;
    palette_edit_selection_anchor_ = -1;
    palette_edit_dragging_ = false;
    const int pw = kPaletteColumns * (kPaletteCell + 1) + kPaletteMargin * 2 - 1;
    const int ph = kPaletteRows * (kPaletteCell + 1) + kPaletteMargin * 2 - 1 + kPaletteFooterH;
    openPopup(id, PopupKind::Palette, anchor_x - pw / 2, anchor_y, pw, ph);
    return true;
}

bool Ui::paletteChanged(int id) {
    if (color_pick_event_id_ != id) return false;
    color_pick_event_id_ = 0;
    return true;
}

bool Ui::colorPicker(int id, int x, int y, int w, int h, Vec3* color) {
    const bool picked = (color_pick_event_id_ == id);
    if (picked) color_pick_event_id_ = 0;
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    blockRect(x, y, w, h);
    if (inside) {
        over_ui_ = true;
        setCursorHand(true);
        if (press_) {
            if (open_id_ == id) {
                if (palette_edit_channel_ >= 0 && palette_edit_len_ > 0 && color) {
                    const int val = std::clamp(std::atoi(palette_edit_text_), 0, 255);
                    const float v = static_cast<float>(val) / 255.0f;
                    if (palette_edit_channel_ == 0) color->x = v;
                    else if (palette_edit_channel_ == 1) color->y = v;
                    else color->z = v;
                    color_pick_event_id_ = id;
                }
                palette_edit_channel_ = -1;
                open_id_ = 0;
                popup_kind_ = PopupKind::None;
            } else {
                popup_color_ = color;
                palette_slider_ = -1;
                palette_edit_channel_ = -1;
                int pw = kPaletteColumns * (kPaletteCell + 1) + kPaletteMargin * 2 - 1;
                int ph = kPaletteRows * (kPaletteCell + 1) + kPaletteMargin * 2 - 1 + kPaletteFooterH;
                openPopup(id, PopupKind::Palette, x + w / 2 - pw / 2, y + h + 2, pw, ph);
            }
        }
    }

    if (open_id_ == id && popup_kind_ == PopupKind::Palette) popup_color_ = color;

    fill(x, y, w, h, toRgba(*color));
    stroke(x, y, w, h, style().swatch_border);
    if (open_id_ == id || inside) stroke(x - 1, y - 1, w + 2, h + 2, style().accent);
    if (inside) setCursorHand(true);
    return picked;
}

void Ui::drawPalettePopup() {
    if (!popup_color_) return;

    fill(popup_x_ + 2, popup_y_ + 3, popup_w_, popup_h_, style().popup_shadow);
    fill(popup_x_, popup_y_, popup_w_, popup_h_, style().panel_bg_soft);
    stroke(popup_x_, popup_y_, popup_w_, popup_h_, style().panel_border);
    blockRect(popup_x_, popup_y_, popup_w_, popup_h_);

    const Vec3 current = *popup_color_;
    int picked_col = -1;
    int picked_row = -1;
    bool inside_any = false;
    float best = 0.004f;

    for (int row = 0; row < kPaletteRows; ++row) {
        for (int col = 0; col < kPaletteColumns; ++col) {
            int cx = popup_x_ + kPaletteMargin + col * (kPaletteCell + 1);
            int cy = popup_y_ + kPaletteMargin + row * (kPaletteCell + 1);
            Vec3 cell = paletteCellColor(col, row);
            fill(cx, cy, kPaletteCell, kPaletteCell, toRgba(cell));

            float d2 = (cell.x - current.x) * (cell.x - current.x) + (cell.y - current.y) * (cell.y - current.y) +
                       (cell.z - current.z) * (cell.z - current.z);
            if (d2 < best) {
                best = d2;
                picked_col = col;
                picked_row = row;
            }

            bool hot = mouse_.x >= cx && mouse_.y >= cy && mouse_.x < cx + kPaletteCell &&
                       mouse_.y < cy + kPaletteCell;
            if (hot) {
                inside_any = true;
                over_ui_ = true;
                setCursorHand(true);
                stroke(cx - 1, cy - 1, kPaletteCell + 2, kPaletteCell + 2, style().palette_hover_outline);
                if (mouse_pressed_ && !popup_just_opened_) {
                    palette_edit_channel_ = -1;
                    *popup_color_ = cell;
                    color_pick_event_id_ = open_id_;
                    open_id_ = 0;
                    popup_kind_ = PopupKind::None;
                }
            }
        }
    }

    if (picked_col >= 0) {
        int cx = popup_x_ + kPaletteMargin + picked_col * (kPaletteCell + 1);
        int cy = popup_y_ + kPaletteMargin + picked_row * (kPaletteCell + 1);
        stroke(cx - 1, cy - 1, kPaletteCell + 2, kPaletteCell + 2, style().palette_selected_outline);
    }

    Vec3 edited = current;
    int slider_y0 = popup_y_ + kPaletteMargin + kPaletteRows * (kPaletteCell + 1) + 2;
    const int track_x0 = popup_x_ + kPaletteMargin + 14;
    const int field_w = 28;
    const int field_x = popup_x_ + popup_w_ - kPaletteMargin - field_w;
    const int track_x1 = field_x - 6;
    const char* channel_names[3] = {"R", "G", "B"};
    bool palette_dirty = false;

    auto paletteCursorForX = [&](const char* editable, int len) {
        const int text_x = field_x + field_w - textWidth(editable, 10) - 3;
        return caretIndexForX(editable, len, text_x, mouse_.x, 10);
    };
    auto paletteSelectionStart = [&]() {
        return palette_edit_selection_anchor_ >= 0
                   ? std::min(palette_edit_selection_anchor_, palette_edit_cursor_)
                   : palette_edit_cursor_;
    };
    auto paletteSelectionEnd = [&]() {
        return palette_edit_selection_anchor_ >= 0
                   ? std::max(palette_edit_selection_anchor_, palette_edit_cursor_)
                   : palette_edit_cursor_;
    };
    auto paletteHasSelection = [&]() {
        return palette_edit_selection_anchor_ >= 0 &&
               palette_edit_selection_anchor_ != palette_edit_cursor_;
    };
    auto erasePaletteSelection = [&]() {
        if (!paletteHasSelection()) return false;
        const int start = std::clamp(paletteSelectionStart(), 0, palette_edit_len_);
        const int end = std::clamp(paletteSelectionEnd(), 0, palette_edit_len_);
        if (end <= start) return false;
        std::memmove(&palette_edit_text_[start], &palette_edit_text_[end],
                     static_cast<size_t>(palette_edit_len_ - end) + 1);
        palette_edit_len_ -= end - start;
        palette_edit_cursor_ = start;
        palette_edit_selection_anchor_ = start;
        palette_edit_dragging_ = false;
        return true;
    };
    auto commitPaletteEdit = [&]() {
        if (palette_edit_channel_ < 0) return;
        if (palette_edit_len_ > 0) {
            const int parsed = std::clamp(std::atoi(palette_edit_text_), 0, 255);
            const float v = static_cast<float>(parsed) / 255.0f;
            if (palette_edit_channel_ == 0) edited.x = v;
            else if (palette_edit_channel_ == 1) edited.y = v;
            else edited.z = v;
            palette_dirty = true;
        }
        palette_edit_channel_ = -1;
        palette_edit_selection_anchor_ = -1;
        palette_edit_dragging_ = false;
    };

    if (input_enabled_ && palette_edit_channel_ >= 0) {
        if (palette_edit_cursor_ > palette_edit_len_) palette_edit_cursor_ = palette_edit_len_;
        if (palette_edit_cursor_ < 0) palette_edit_cursor_ = 0;
        if (palette_edit_selection_anchor_ > palette_edit_len_) palette_edit_selection_anchor_ = palette_edit_len_;
        if (palette_edit_selection_anchor_ < -1) palette_edit_selection_anchor_ = -1;
        if (palette_edit_selection_anchor_ < 0) palette_edit_selection_anchor_ = palette_edit_cursor_;
        if (palette_edit_dragging_ && mouse_down_) {
            const int next_cursor = paletteCursorForX(palette_edit_text_, palette_edit_len_);
            if (next_cursor != palette_edit_cursor_) {
                palette_edit_cursor_ = next_cursor;
                palette_edit_fresh_ = false;
            }
        } else if (!mouse_down_) {
            palette_edit_dragging_ = false;
        }
        if (key_select_all_) {
            palette_edit_selection_anchor_ = 0;
            palette_edit_cursor_ = palette_edit_len_;
            palette_edit_dragging_ = false;
            palette_edit_fresh_ = false;
        }
        for (int i = 0; i < typed_count_; ++i) {
            const char c = typed_[i];
            if (c < '0' || c > '9') continue;
            if (palette_edit_fresh_) {
                palette_edit_text_[0] = 0;
                palette_edit_len_ = 0;
                palette_edit_cursor_ = 0;
                palette_edit_selection_anchor_ = 0;
                palette_edit_fresh_ = false;
            }
            if (paletteHasSelection()) erasePaletteSelection();
            if (palette_edit_len_ < static_cast<int>(sizeof(palette_edit_text_)) - 1) {
                std::memmove(&palette_edit_text_[palette_edit_cursor_ + 1], &palette_edit_text_[palette_edit_cursor_],
                             static_cast<size_t>(palette_edit_len_ - palette_edit_cursor_) + 1);
                palette_edit_text_[palette_edit_cursor_++] = c;
                ++palette_edit_len_;
                palette_edit_selection_anchor_ = palette_edit_cursor_;
            }
        }
        if (key_left_) {
            palette_edit_cursor_ = paletteHasSelection() ? paletteSelectionStart() : std::max(0, palette_edit_cursor_ - 1);
            palette_edit_selection_anchor_ = palette_edit_cursor_;
            palette_edit_dragging_ = false;
            palette_edit_fresh_ = false;
        }
        if (key_right_) {
            palette_edit_cursor_ = paletteHasSelection() ? paletteSelectionEnd() : std::min(palette_edit_len_, palette_edit_cursor_ + 1);
            palette_edit_selection_anchor_ = palette_edit_cursor_;
            palette_edit_dragging_ = false;
            palette_edit_fresh_ = false;
        }
        if (key_home_) {
            palette_edit_cursor_ = 0;
            palette_edit_selection_anchor_ = 0;
            palette_edit_dragging_ = false;
            palette_edit_fresh_ = false;
        }
        if (key_end_) {
            palette_edit_cursor_ = palette_edit_len_;
            palette_edit_selection_anchor_ = palette_edit_cursor_;
            palette_edit_dragging_ = false;
            palette_edit_fresh_ = false;
        }
        if (key_backspace_) {
            if (!erasePaletteSelection() && palette_edit_cursor_ > 0) {
                std::memmove(&palette_edit_text_[palette_edit_cursor_ - 1], &palette_edit_text_[palette_edit_cursor_],
                             static_cast<size_t>(palette_edit_len_ - palette_edit_cursor_) + 1);
                --palette_edit_cursor_;
                --palette_edit_len_;
                palette_edit_selection_anchor_ = palette_edit_cursor_;
            }
            palette_edit_fresh_ = false;
        }
        if (key_delete_) {
            if (!erasePaletteSelection() && palette_edit_cursor_ < palette_edit_len_) {
                std::memmove(&palette_edit_text_[palette_edit_cursor_], &palette_edit_text_[palette_edit_cursor_ + 1],
                             static_cast<size_t>(palette_edit_len_ - palette_edit_cursor_));
                --palette_edit_len_;
                palette_edit_selection_anchor_ = palette_edit_cursor_;
            }
            palette_edit_fresh_ = false;
        }
        if (key_return_) commitPaletteEdit();
        if (key_escape_) {
            palette_edit_channel_ = -1;
            palette_edit_selection_anchor_ = -1;
            palette_edit_dragging_ = false;
        }
    }

    for (int ch = 0; ch < kPaletteSliderRows; ++ch) {
        const int row_y = slider_y0 + ch * kPaletteSliderStep;
        const bool hot_slider = mouse_.x >= track_x0 - 3 && mouse_.x <= track_x1 + 3 &&
                                mouse_.y >= row_y && mouse_.y < row_y + 15;
        const bool hot_field = mouse_.x >= field_x && mouse_.x < field_x + field_w &&
                               mouse_.y >= row_y - 1 && mouse_.y < row_y + 15;
        if (hot_slider) {
            inside_any = true;
            over_ui_ = true;
            setCursorHand(true);
            if (mouse_pressed_ && !popup_just_opened_) {
                commitPaletteEdit();
                palette_slider_ = ch;
            }
        }
        if (hot_field) {
            inside_any = true;
            over_ui_ = true;
            setCursorHand(true);
            if (mouse_pressed_ && !popup_just_opened_) {
                if (palette_edit_channel_ >= 0 && palette_edit_channel_ != ch) commitPaletteEdit();
                if (palette_edit_channel_ != ch) {
                    palette_edit_channel_ = ch;
                    const float v = (ch == 0) ? edited.x : ((ch == 1) ? edited.y : edited.z);
                    std::snprintf(palette_edit_text_, sizeof(palette_edit_text_), "%d",
                                  static_cast<int>(std::lround(v * 255.0f)));
                    palette_edit_len_ = static_cast<int>(std::strlen(palette_edit_text_));
                    palette_edit_cursor_ = paletteCursorForX(palette_edit_text_, palette_edit_len_);
                    palette_edit_selection_anchor_ = palette_edit_cursor_;
                    palette_edit_dragging_ = true;
                    palette_edit_fresh_ = (palette_edit_cursor_ == palette_edit_len_);
                } else {
                    palette_edit_cursor_ = paletteCursorForX(palette_edit_text_, palette_edit_len_);
                    palette_edit_selection_anchor_ = palette_edit_cursor_;
                    palette_edit_dragging_ = true;
                    palette_edit_fresh_ = false;
                }
            }
            if (palette_edit_channel_ == ch && mouse_.double_click) {
                palette_edit_selection_anchor_ = 0;
                palette_edit_cursor_ = palette_edit_len_;
                palette_edit_dragging_ = false;
                palette_edit_fresh_ = false;
            }
        }
        text(popup_x_ + kPaletteMargin, row_y - 1, channel_names[ch], style().text_dim, 10);
        for (int x = track_x0; x <= track_x1; ++x) {
            const float t =
                (track_x1 > track_x0) ? static_cast<float>(x - track_x0) / static_cast<float>(track_x1 - track_x0)
                                      : 0.0f;
            Vec3 c = edited;
            if (ch == 0) c.x = t;
            else if (ch == 1) c.y = t;
            else c.z = t;
            fill(x, row_y + 3, 1, 8, toRgba(c));
        }
        const float val = (ch == 0) ? edited.x : ((ch == 1) ? edited.y : edited.z);
        const int knob_x = track_x0 + static_cast<int>(std::lround(val * static_cast<float>(track_x1 - track_x0)));
        fill(knob_x - 1, row_y + 1, 3, 12, style().knob);
        stroke(knob_x - 1, row_y + 1, 3, 12, style().knob_outline);

        const bool editing_row = (palette_edit_channel_ == ch);
        fill(field_x, row_y - 1, field_w, 15, editing_row ? style().input_bg_focus : style().input_bg);
        stroke(field_x, row_y - 1, field_w, 15, editing_row ? style().accent : style().input_border);
        if (editing_row) {
            const int tw = textWidth(palette_edit_text_, 10);
            const int tx = field_x + field_w - tw - 3;
            if (paletteHasSelection()) {
                const int start = std::clamp(paletteSelectionStart(), 0, palette_edit_len_);
                const int end = std::clamp(paletteSelectionEnd(), 0, palette_edit_len_);
                if (end > start) {
                    char prefix[8];
                    std::memcpy(prefix, palette_edit_text_, static_cast<size_t>(start));
                    prefix[start] = 0;
                    const int sel_x1 = tx + textWidth(prefix, 10);
                    std::memcpy(prefix, palette_edit_text_, static_cast<size_t>(end));
                    prefix[end] = 0;
                    const int sel_x2 = tx + textWidth(prefix, 10);
                    Rgba selection_color = style().accent;
                    selection_color.a = 140;
                    fill(sel_x1, row_y, std::max(1, sel_x2 - sel_x1), 12, selection_color);
                }
            }
            text(tx, row_y - 1, palette_edit_text_, style().text, 10);
            char prefix[8];
            const int cursor = std::clamp(palette_edit_cursor_, 0, palette_edit_len_);
            std::memcpy(prefix, palette_edit_text_, static_cast<size_t>(cursor));
            prefix[cursor] = 0;
            fill(tx + textWidth(prefix, 10), row_y + 1, 1, 10, style().caret);
        } else {
            char value_text[8];
            std::snprintf(value_text, sizeof(value_text), "%d", static_cast<int>(std::lround(val * 255.0f)));
            text(field_x + field_w - textWidth(value_text, 10) - 3, row_y - 1, value_text, style().text, 10);
        }
    }
    if (input_enabled_) {
        if (!mouse_down_ && !mouse_pressed_) {
            palette_slider_ = -1;
        } else if (palette_slider_ >= 0) {
            const float t = clampf(static_cast<float>(mouse_.x - track_x0) /
                                       static_cast<float>(std::max(1, track_x1 - track_x0)),
                                   0.0f, 1.0f);
            if (palette_slider_ == 0) edited.x = t;
            else if (palette_slider_ == 1) edited.y = t;
            else edited.z = t;
            palette_dirty = true;
        }
    }
    if (palette_dirty) {
        *popup_color_ = edited;
        color_pick_event_id_ = open_id_;
    }

    const int rx = popup_x_ + kPaletteMargin;
    const int ry = slider_y0 + kPaletteSliderRows * kPaletteSliderStep + 3;
    const int rw = popup_w_ - kPaletteMargin * 2;
    const int rh = 18;
    const bool random_hot = mouse_.x >= rx && mouse_.x < rx + rw && mouse_.y >= ry && mouse_.y < ry + rh;
    if (random_hot) {
        inside_any = true;
        over_ui_ = true;
        setCursorHand(true);
    }
    fill(rx, ry, rw, rh, random_hot ? style().button_hover : style().button);
    stroke(rx, ry, rw, rh, random_hot ? style().button_active_border : style().button_border);
    const char* random_label = color_picker_random_label_.c_str();
    text(rx + (rw - textWidth(random_label, 12)) / 2, ry + (rh - 17) / 2, random_label, style().text, 12);
    if (random_hot && mouse_pressed_ && !popup_just_opened_) {
        palette_edit_channel_ = -1;
        static unsigned int rng = 0;
        if (rng == 0) rng = static_cast<unsigned int>(GetTickCount()) ^ 0x9E3779B9u;
        rng = rng * 1664525u + 1013904223u;
        const float hue = static_cast<float>((rng >> 8) % 360u);
        rng = rng * 1664525u + 1013904223u;
        const float sat = 0.45f + 0.50f * static_cast<float>((rng >> 8) % 1000u) / 1000.0f;
        rng = rng * 1664525u + 1013904223u;
        const float val = 0.62f + 0.38f * static_cast<float>((rng >> 8) % 1000u) / 1000.0f;
        *popup_color_ = hsvToRgb(hue, sat, val);
        color_pick_event_id_ = open_id_;
    }

    if (mouse_pressed_ && !popup_just_opened_ && !inside_any) {
        open_id_ = 0;
        popup_kind_ = PopupKind::None;
    }
    popup_just_opened_ = false;
}

}  // namespace core
}  // namespace cec
