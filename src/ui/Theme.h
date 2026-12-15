#pragma once

#include <string>

#include "cec/core/math/Math.h"

namespace cec {
namespace editor {

struct Rgba {
    unsigned char r = 255;
    unsigned char g = 255;
    unsigned char b = 255;
    unsigned char a = 255;
};

inline Rgba rgba(unsigned char r, unsigned char g, unsigned char b, unsigned char a = 255) {
    return Rgba{r, g, b, a};
}

inline Rgba toRgba(const core::Vec3& c, unsigned char a = 255) {
    return rgba(static_cast<unsigned char>(core::clampf(c.x, 0.0f, 1.0f) * 255.0f + 0.5f),
                static_cast<unsigned char>(core::clampf(c.y, 0.0f, 1.0f) * 255.0f + 0.5f),
                static_cast<unsigned char>(core::clampf(c.z, 0.0f, 1.0f) * 255.0f + 0.5f), a);
}

// 主题配色表：所有 UI 颜色集中在这里，新增主题只需在 Theme.cpp 的主题表里追加一项。
struct ThemePalette {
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
};

struct ThemeInfo {
    std::string id;
    std::string name_zh;
    std::string name_en;
    ThemePalette palette;
};

namespace theme {

// 重新扫描主题配置目录并加载全部 *.theme 配置文件。
void reload();
int count();
const ThemeInfo& info(int index);
const char* id(int index);
const char* name(int index);
int findById(const std::string& id);
int currentIndex();
void setIndex(int index);
const ThemePalette& palette();

}  // namespace theme

}  // namespace editor
}  // namespace cec
