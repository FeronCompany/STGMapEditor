#pragma once

#include "math/Math.h"

namespace cec {
namespace core {

// 颜色值（RGBA，0-255）。
struct Rgba {
    unsigned char r = 255;
    unsigned char g = 255;
    unsigned char b = 255;
    unsigned char a = 255;
};

inline Rgba rgba(unsigned char r, unsigned char g, unsigned char b, unsigned char a = 255) {
    return Rgba{r, g, b, a};
}

inline Rgba toRgba(const Vec3& c, unsigned char a = 255) {
    return rgba(static_cast<unsigned char>(clampf(c.x, 0.0f, 1.0f) * 255.0f + 0.5f),
                static_cast<unsigned char>(clampf(c.y, 0.0f, 1.0f) * 255.0f + 0.5f),
                static_cast<unsigned char>(clampf(c.z, 0.0f, 1.0f) * 255.0f + 0.5f), a);
}

// UI 样式配色表：核心控件只读取这里的颜色，具体主题由使用方注入。
struct UiStyle {
    Rgba panel_bg;
    Rgba panel_bg_soft;
    Rgba panel_border;
    Rgba bar_bg;

    Rgba text;
    Rgba text_dim;
    Rgba text_faint;
    Rgba text_bright;
    Rgba text_on_active;

    Rgba accent;
    Rgba accent_soft;
    Rgba accent_hover;
    Rgba accent_pressed;

    Rgba button;
    Rgba button_hover;
    Rgba button_pressed;
    Rgba button_border;
    Rgba button_active;
    Rgba button_active_border;

    Rgba tab_bg;
    Rgba tab_bg_active;
    Rgba tab_hover;
    Rgba tab_pressed;
    Rgba tab_border;
    Rgba tab_active_border;
    Rgba list_hover_bg;

    Rgba input_bg;
    Rgba input_bg_focus;
    Rgba input_border;
    Rgba caret;
    Rgba track_bg;
    Rgba knob;
    Rgba knob_outline;

    Rgba check_off;
    Rgba check_border;
    Rgba check_mark;

    Rgba arrow;
    Rgba popup_shadow;
    Rgba popup_hover;
    Rgba swatch_border;
    Rgba palette_hover_outline;
    Rgba palette_selected_outline;

    Rgba marker_stroke;
    Rgba light_marker_ring;
    Rgba canvas_badge_bg;
    Rgba canvas_badge_text;
    Rgba canvas_text;
    Rgba light_handle_bg;
    Rgba light_handle_ring;
    Rgba light_handle_fill;
    Rgba axis_bg;
    Rgba axis_ring;
    Rgba warning;
    Rgba modal_backdrop;
    Rgba gear;
};

// 内置深色默认样式（编辑器主题未加载或使用方未注入样式时使用）。
inline UiStyle defaultUiStyle() {
    UiStyle p{};
    p.panel_bg = rgba(20, 24, 30, 255);
    p.panel_bg_soft = rgba(28, 34, 42, 255);
    p.panel_border = rgba(64, 74, 88, 255);
    p.bar_bg = rgba(13, 16, 21, 244);
    p.text = rgba(222, 228, 236, 255);
    p.text_dim = rgba(140, 150, 164, 255);
    p.text_faint = rgba(100, 110, 124, 255);
    p.text_bright = rgba(240, 246, 255, 255);
    p.text_on_active = rgba(240, 246, 255, 255);
    p.accent = rgba(84, 164, 255, 255);
    p.accent_soft = rgba(84, 164, 255, 90);
    p.accent_hover = rgba(70, 124, 198, 255);
    p.accent_pressed = rgba(48, 92, 152, 255);
    p.button = rgba(40, 47, 57, 255);
    p.button_hover = rgba(56, 65, 78, 255);
    p.button_pressed = rgba(46, 54, 66, 255);
    p.button_border = rgba(58, 67, 80, 255);
    p.button_active = rgba(58, 106, 172, 255);
    p.button_active_border = rgba(120, 184, 255, 255);
    p.tab_bg = rgba(27, 33, 41, 255);
    p.tab_bg_active = rgba(38, 48, 62, 255);
    p.tab_hover = rgba(48, 62, 80, 255);
    p.tab_pressed = rgba(42, 76, 122, 255);
    p.tab_border = rgba(52, 61, 74, 255);
    p.tab_active_border = rgba(96, 132, 178, 255);
    p.list_hover_bg = rgba(32, 40, 52, 255);
    p.input_bg = rgba(32, 38, 48, 255);
    p.input_bg_focus = rgba(24, 32, 44, 255);
    p.input_border = rgba(58, 67, 80, 255);
    p.caret = rgba(226, 236, 248, 255);
    p.track_bg = rgba(52, 60, 72, 255);
    p.knob = rgba(226, 236, 248, 255);
    p.knob_outline = rgba(20, 26, 34, 255);
    p.check_off = rgba(48, 56, 68, 255);
    p.check_border = rgba(90, 100, 116, 255);
    p.check_mark = rgba(12, 18, 28, 255);
    p.arrow = rgba(180, 192, 208, 235);
    p.popup_shadow = rgba(0, 0, 0, 90);
    p.popup_hover = rgba(56, 65, 78, 255);
    p.swatch_border = rgba(18, 22, 28, 220);
    p.palette_hover_outline = rgba(255, 255, 255, 235);
    p.palette_selected_outline = rgba(255, 216, 120, 240);
    p.marker_stroke = rgba(10, 12, 16, 200);
    p.light_marker_ring = rgba(236, 224, 174, 220);
    p.canvas_badge_bg = rgba(10, 13, 18, 170);
    p.canvas_badge_text = rgba(216, 226, 240, 235);
    p.canvas_text = rgba(226, 234, 246, 220);
    p.light_handle_bg = rgba(15, 18, 24, 215);
    p.light_handle_ring = rgba(255, 255, 255, 240);
    p.light_handle_fill = rgba(255, 255, 255, 255);
    p.axis_bg = rgba(14, 18, 24, 190);
    p.axis_ring = rgba(74, 86, 104, 170);
    p.warning = rgba(240, 178, 74, 255);
    p.modal_backdrop = rgba(0, 0, 0, 150);
    p.gear = rgba(245, 200, 66, 255);
    return p;
}

}  // namespace core
}  // namespace cec
