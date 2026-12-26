#include "ui/Ui.h"

#include <algorithm>
#include <cmath>

namespace cec {
namespace core {

bool Ui::button(int id, int x, int y, int w, int h, const char* label, bool active) {
    return button(id, x, y, w, h, label, active, nullptr);
}

bool Ui::button(int id, int x, int y, int w, int h, const char* label, bool active, const ButtonColors* colors) {
    return buttonEnabled(id, x, y, w, h, label, active, colors, true);
}

bool Ui::buttonEnabled(int id, int x, int y, int w, int h, const char* label, bool active, const ButtonColors* colors,
                       bool enabled) {
    bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    if (inside) {
        hot_id_ = id;
        over_ui_ = true;
        if (press_ && enabled) active_id_ = id;
    }
    bool clicked = false;
    if (active_id_ == id && mouse_released_) {
        if (inside && enabled) clicked = true;
        active_id_ = 0;
    }
    if (!enabled) inside = false;

    Rgba background;
    Rgba border;
    Rgba text_color;
    if (colors) {
        background = colors->background;
        if (inside && active_id_ != id) background = colors->hover;
        if (active_id_ == id && inside) background = colors->pressed;
        border = colors->border;
        text_color = colors->text;
    } else if (!enabled) {
        // 不可用按钮：使用弱化底色 + 暗淡文字，与可用状态明显区分。
        const Rgba base = style().button;
        background = rgba(static_cast<unsigned char>(base.r * 0.55f), static_cast<unsigned char>(base.g * 0.55f),
                          static_cast<unsigned char>(base.b * 0.55f), base.a);
        border = rgba(style().button_border.r, style().button_border.g, style().button_border.b, 110);
        text_color = rgba(style().text.r, style().text.g, style().text.b, 95);
    } else {
        background = style().button;
        if (active) background = style().button_active;
        if (inside && active_id_ != id) background = active ? style().accent_hover : style().button_hover;
        if (active_id_ == id && inside) background = active ? style().accent_pressed : style().button_pressed;
        border = active ? style().button_active_border : style().button_border;
        text_color = active ? style().text_on_active : style().text;
    }

    fill(x, y, w, h, background);
    stroke(x, y, w, h, border);

    int label_w = textWidth(label, 13);
    int tx = x + (w - label_w) / 2;
    int ty = y + (h - 17) / 2;
    text(tx, ty, label, text_color, 13);
    if (inside) setCursorHand(true);
    return clicked;
}

bool Ui::arrowButton(int id, int x, int y, int w, int h, bool point_left) {
    const bool clicked = button(id, x, y, w, h, "", true);
    const int mx = x + w / 2;
    const int my = y + h / 2;
    const int dir = point_left ? -1 : 1;
    const Rgba color = style().text_on_active;
    const int half_h = 6;
    const int len = 9;
    const int base_x = mx - dir * (len / 2);
    for (int dy = -half_h; dy <= half_h; ++dy) {
        const float t = 1.0f - static_cast<float>(std::abs(dy)) / static_cast<float>(half_h + 1);
        const int reach = static_cast<int>(std::lround(t * static_cast<float>(len)));
        const int x0 = std::min(base_x, base_x + dir * reach);
        fill(x0, my + dy, std::abs(reach) + 1, 1, color);
    }
    return clicked;
}

bool Ui::tab(int id, int x, int y, int w, int h, const char* label, bool active) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    if (inside) {
        hot_id_ = id;
        over_ui_ = true;
        if (press_) active_id_ = id;
    }
    bool clicked = false;
    if (active_id_ == id && mouse_released_) {
        if (inside) clicked = true;
        active_id_ = 0;
    }

    Rgba background = active ? style().tab_bg_active : style().tab_bg;
    if (inside && active_id_ != id) background = active ? style().tab_hover : style().button_hover;
    if (active_id_ == id && inside) background = style().tab_pressed;
    fill(x, y, w, h, background);
    stroke(x, y, w, h, active ? style().tab_active_border : style().tab_border);
    if (active) fill(x, y, w, 2, style().accent);

    const int label_w = textWidth(label, 13, active);
    const int tx = x + (w - label_w) / 2;
    const int ty = y + (h - 17) / 2;
    text(tx, ty, label, active ? style().text_bright : style().text_dim, 13, active);
    if (inside) setCursorHand(true);
    return clicked;
}

bool Ui::dockTab(int id, int x, int y, int w, int h, const char* label, bool active, bool* closed) {
    if (closed) *closed = false;
    const int close_id = id + 500000;
    const int close_size = 16;
    const int close_x = x + w - close_size - 3;
    const int close_y = y + (h - close_size) / 2;
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    const bool close_inside = mouse_.x >= close_x && mouse_.y >= close_y && mouse_.x < close_x + close_size &&
                              mouse_.y < close_y + close_size;
    if (inside) {
        hot_id_ = id;
        over_ui_ = true;
        setCursorHand(true);
        if (press_) active_id_ = close_inside ? close_id : id;
    }
    bool clicked = false;
    if (active_id_ == id && mouse_released_) {
        if (inside && !close_inside) clicked = true;
        active_id_ = 0;
    }
    if (active_id_ == close_id && mouse_released_) {
        if (close_inside && closed) *closed = true;
        active_id_ = 0;
    }

    const bool pressing = (active_id_ == id || active_id_ == close_id) && inside;
    Rgba background = active ? style().tab_bg_active : style().tab_bg;
    if (inside && !pressing) background = active ? style().tab_hover : style().button_hover;
    if (pressing && active_id_ == id) background = style().tab_pressed;
    fill(x, y, w, h, background);
    stroke(x, y, w, h, active ? style().tab_active_border : style().tab_border);
    if (active) fill(x, y, w, 2, style().accent);

    const int label_w = textWidth(label, 12, active);
    const int label_area = w - close_size - 10;
    const int tx = x + std::max(4, (label_area - label_w) / 2);
    const int ty = y + (h - 17) / 2;
    text(tx, ty, label, active ? style().text_bright : style().text_dim, 12, active, 0);

    if (close_inside) {
        fill(close_x, close_y, close_size, close_size,
             active_id_ == close_id ? style().tab_pressed : style().button_hover);
        stroke(close_x, close_y, close_size, close_size, style().tab_border);
    }
    const Rgba glyph = close_inside ? style().text_bright : style().text_dim;
    const int gx = close_x + 5;
    const int gy = close_y + 5;
    line(gx, gy, gx + 5, gy + 5, glyph);
    line(gx + 5, gy, gx, gy + 5, glyph);
    if (inside) setCursorHand(true);
    return clicked;
}

bool Ui::dockTabClipped(int id, int x, int y, int w, int h, const char* label, bool active, bool* closed,
                        int clip_x, int clip_w) {
    if (closed) *closed = false;
    const int clip_right = clip_x + clip_w;
    auto in_clip_x = [&](int px) { return px >= clip_x && px < clip_right; };
    auto fill_clipped = [&](int fx, int fy, int fw, int fh, Rgba color) {
        const int x0 = std::max(fx, clip_x);
        const int x1 = std::min(fx + fw, clip_right);
        if (x1 > x0 && fh > 0) fill(x0, fy, x1 - x0, fh, color);
    };
    const bool show_close = closed != nullptr;
    const int close_id = id + 500000;
    const int close_size = 14;
    const int close_x = x + w - close_size - 2;
    const int close_y = y + (h - close_size) / 2;
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h && in_clip_x(mouse_.x);
    const bool close_inside = show_close && mouse_.x >= close_x && mouse_.y >= close_y &&
                              mouse_.x < close_x + close_size && mouse_.y < close_y + close_size &&
                              in_clip_x(mouse_.x);
    if (inside) {
        hot_id_ = id;
        over_ui_ = true;
        setCursorHand(true);
        if (press_) active_id_ = close_inside ? close_id : id;
    }
    bool clicked = false;
    if (active_id_ == id && mouse_released_) {
        if (inside && !close_inside) clicked = true;
        active_id_ = 0;
    }
    if (show_close && active_id_ == close_id && mouse_released_) {
        if (close_inside && closed) *closed = true;
        active_id_ = 0;
    }

    const bool pressing = (active_id_ == id || active_id_ == close_id) && inside;
    Rgba background = active ? style().tab_bg_active : style().tab_bg;
    if (inside && !pressing) background = active ? style().tab_hover : style().button_hover;
    if (pressing && active_id_ == id) background = style().tab_pressed;
    const Rgba border = active ? style().tab_active_border : style().tab_border;
    fill_clipped(x, y, w, h, background);
    fill_clipped(x, y, w, 1, border);
    fill_clipped(x, y + h - 1, w, 1, border);
    if (x >= clip_x) fill(x, y, 1, h, border);
    if (x + w <= clip_right) fill(x + w - 1, y, 1, h, border);
    if (active) fill_clipped(x, y, w, 2, style().accent);

    const int label_w = textWidth(label, 12, active);
    const int label_area = w - (show_close ? (close_size + 8) : 0);
    const int tx = x + std::max(show_close ? 4 : 1, (label_area - label_w) / 2);
    const int ty = y + (h - 17) / 2;
    const int visible_left = std::max(tx, clip_x);
    const int visible_right = std::min(tx + label_w, clip_right);
    if (visible_right > visible_left) {
        text(visible_left, ty, label, active ? style().text_bright : style().text_dim, 12, active,
             visible_right - visible_left);
    }

    const bool close_visible = show_close && close_x >= clip_x && close_x + close_size <= clip_right;
    if (close_visible) {
        if (close_inside) {
            fill(close_x, close_y, close_size, close_size,
                 active_id_ == close_id ? style().tab_pressed : style().button_hover);
            stroke(close_x, close_y, close_size, close_size, style().tab_border);
        }
        const Rgba glyph = close_inside ? style().text_bright : style().text_dim;
        const int gx = close_x + 5;
        const int gy = close_y + 5;
        line(gx, gy, gx + 4, gy + 4, glyph);
        line(gx + 4, gy, gx, gy + 4, glyph);
    }
    if (inside) setCursorHand(true);
    return clicked;
}

bool Ui::listRow(int id, int x, int y, int w, int h, const char* label, bool active) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    if (inside) {
        hot_id_ = id;
        over_ui_ = true;
        if (press_) active_id_ = id;
    }
    bool clicked = false;
    if (active_id_ == id && mouse_released_) {
        if (inside) clicked = true;
        active_id_ = 0;
    }

    Rgba background = style().button;
    if (active) background = style().button_active;
    if (inside && active_id_ != id) background = active ? style().accent_hover : style().button_hover;
    if (active_id_ == id && inside) background = active ? style().accent_pressed : style().button_pressed;
    fill(x, y, w, h, background);
    stroke(x, y, w, h, active ? style().button_active_border : style().button_border);
    if (active) fill(x, y, 3, h, style().accent);

    text(x + 36, y + (h - 17) / 2, label, active ? style().text_on_active : style().text, 13, false, w - 42);
    if (inside) setCursorHand(true);
    return clicked;
}

bool Ui::collapseHeader(int id, int x, int y, int w, const char* label, bool expanded) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + 18;
    if (inside) {
        hot_id_ = id;
        over_ui_ = true;
        setCursorHand(true);
        if (press_) active_id_ = id;
    }
    bool clicked = false;
    if (active_id_ == id && mouse_released_) {
        if (inside) clicked = true;
        active_id_ = 0;
    }
    if (inside && active_id_ != id) fill(x, y, w, 18, style().list_hover_bg);

    const int ax = x + 1;
    const int ay = y + 5;
    if (expanded) {
        fill(ax, ay, 7, 1, style().text_dim);
        fill(ax + 1, ay + 1, 5, 1, style().text_dim);
        fill(ax + 2, ay + 2, 3, 1, style().text_dim);
        fill(ax + 3, ay + 3, 1, 1, style().text_dim);
    } else {
        fill(ax, ay, 1, 7, style().text_dim);
        fill(ax + 1, ay + 1, 1, 5, style().text_dim);
        fill(ax + 2, ay + 2, 1, 3, style().text_dim);
        fill(ax + 3, ay + 3, 1, 1, style().text_dim);
    }
    text(x + 13, y, label, style().text_dim, 12, true, w - 13);
    return clicked;
}

bool Ui::slider(int id, int x, int y, int w, int h, const char* label, float* value, float lo, float hi,
                const char* suffix, bool log_scale) {
    // 整行（含标签、数值框与滑动轨道）登记为 UI 拦截区域：指针在其上时不得穿透到画布工具。
    blockRect(x, y - 4, w, h + 4);
    // 右上角是可直接输入数值的输入框（自动夹到 [lo, hi]），左下是滑动条。
    const int field_w = 66;
    const int field_x = x + w - field_w;
    const int field_y = y - 4;
    const bool inside_field =
        mouse_.x >= field_x && mouse_.y >= field_y && mouse_.x < field_x + field_w && mouse_.y < field_y + 18;

    const int track_y = y + h - 7;
    const int track_x0 = x + 2;
    const int track_x1 = x + w - 2;
    const bool inside_track = !inside_field && mouse_.x >= x && mouse_.x < x + w && mouse_.y >= track_y - 8 &&
                              mouse_.y < y + h;
    const bool use_log = log_scale && lo > 1e-6f && hi > lo;
    const float log_span = use_log ? std::log(hi / lo) : 1.0f;
    auto tToValue = [&](float t) {
        return use_log ? lo * std::exp(t * log_span) : lo + t * (hi - lo);
    };
    auto valueToT = [&](float v) {
        if (use_log) return std::clamp(std::log(std::max(v, lo) / lo) / log_span, 0.0f, 1.0f);
        return (hi - lo) > 1e-8f ? std::clamp((v - lo) / (hi - lo), 0.0f, 1.0f) : 0.0f;
    };

    bool changed = false;

    // 数值输入框（点一下就能键入精确值）
    if (numberField(id + 1000000, field_x, field_y, field_w, value, lo, hi, suffix)) changed = true;

    if (inside_track) {
        over_ui_ = true;
        if (press_) active_id_ = id;
    }
    if (active_id_ == id && !mouse_down_) active_id_ = 0;

    if (active_id_ == id) {
        float t = static_cast<float>(mouse_.x - track_x0) / static_cast<float>(std::max(1, track_x1 - track_x0));
        t = std::clamp(t, 0.0f, 1.0f);
        float new_value = tToValue(t);
        if (new_value != *value) {
            *value = new_value;
            changed = true;
        }
    }

    const float t = valueToT(*value);

    text(x, y + 1, label, style().text_dim, 12, false, w - field_w - 8);

    fill(track_x0, track_y, track_x1 - track_x0, 4, style().track_bg);
    int fill_w = static_cast<int>(t * static_cast<float>(track_x1 - track_x0));
    fill(track_x0, track_y, fill_w, 4, style().accent);
    int knob_x = track_x0 + fill_w - 4;
    fill(knob_x, track_y - 4, 8, 12, style().caret);
    if (inside_track || active_id_ == id) setCursorHand(true);
    return changed;
}

bool Ui::checkbox(int id, int x, int y, int w, const char* label, bool* value) {
    bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + 18;
    if (inside) {
        over_ui_ = true;
        if (press_) {
            *value = !*value;
            return true;
        }
    }
    fill(x, y + 2, 13, 13, *value ? style().accent : style().check_off);
    stroke(x, y + 2, 13, 13, style().check_border);
    if (*value) {
        text(x + 2, y - 2, "v", style().check_mark, 12, true);
    }
    text(x + 20, y, label, style().text, 12, false, w - 20);
    if (inside) setCursorHand(true);
    return false;
}

bool Ui::colorSwatch(int id, int x, int y, int w, int h, Vec3* color, bool active) {
    bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    if (inside) over_ui_ = true;
    fill(x, y, w, h, toRgba(*color));
    stroke(x, y, w, h, active ? style().text_on_active : style().swatch_border);
    if (active) stroke(x - 1, y - 1, w + 2, h + 2, style().accent);
    if (inside) {
        setCursorHand(true);
        return press_;
    }
    return false;
}

}  // namespace core
}  // namespace cec
