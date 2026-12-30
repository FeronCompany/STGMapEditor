#include "panels/AssetBrowserWidgets.h"

#include <algorithm>

#include "editor/EditorContext.h"
#include "ui/Theme.h"
#include "ui/Ui.h"

namespace cec {
namespace editor {

namespace detail_asset_browser_widgets {
constexpr int kIdAssetDelete = 2140030;
}  // namespace detail_asset_browser_widgets
using namespace detail_asset_browser_widgets;

bool drawAssetBrowserRow(EditorContext& ctx, int& pressed_id, core::Ui& ui, int id, int x, int y, int w, int h,
                         const std::string& label, const std::string& tag, bool custom, bool active,
                         bool reserve_thumb, const AssetThumbnailService::Cache* thumbnail, int label_max_width,
                         bool marquee) {
    const core::MouseState& mouse = ctx.input.mouse;
    const bool inside = mouse.x >= x && mouse.y >= y && mouse.x < x + w && mouse.y < y + h;
    if (inside) {
        ui.blockRect(x, y, w, h);
        ui.setCursorHand(true);
        if (mouse.left_pressed) pressed_id = id;
    }
    bool clicked = false;
    if (mouse.left_released && pressed_id == id) {
        clicked = inside;
        pressed_id = 0;
    }
    const core::Rgba base = custom ? core::rgba(96, 166, 220, 255) : core::rgba(180, 187, 197, 255);
    const core::Rgba hover = custom ? core::rgba(114, 184, 238, 255) : core::rgba(180, 187, 197, 255);
    const core::Rgba pressed_color = custom ? core::rgba(80, 148, 204, 255) : core::rgba(146, 153, 164, 255);
    const core::Rgba active_color = custom ? core::rgba(130, 198, 246, 255) : core::rgba(190, 196, 206, 255);
    const bool pressed = pressed_id == id && mouse.left && inside;
    core::Rgba background = active ? active_color : base;
    if (inside && pressed_id != id) background = hover;
    if (pressed) background = pressed_color;
    ui.fill(x, y, w, h, background);
    ui.stroke(x, y, w, h, active ? theme::palette().accent : theme::palette().button_border);

    int label_x = x + 10;
    if (reserve_thumb) {
        const int thumb_size = 24;
        const int thumb_x = x + 3;
        const int thumb_y = y + (h - thumb_size) / 2;
        if (thumbnail && !thumbnail->bgra.empty()) {
            ui.drawImage(thumbnail->image_id, thumb_x, thumb_y, thumb_size, thumb_size, thumbnail->bgra.data(),
                         thumb_size, thumb_size, thumbnail->version);
        } else {
            ui.fill(thumb_x, thumb_y, thumb_size, thumb_size, core::rgba(38, 44, 54, 255));
            ui.stroke(thumb_x, thumb_y, thumb_size, thumb_size, core::rgba(24, 30, 38, 160));
        }
        label_x = thumb_x + thumb_size + 6;
    }

    const core::Rgba text_color = core::rgba(22, 28, 36, 255);
    const int tag_font = 10;
    const std::string tag_text = tag;
    const int tag_w = tag.empty() ? 0 : (ui.textWidth(tag_text.c_str(), tag_font, true) + 10);
    const int tag_x = x + w - tag_w - 6;
    int label_max = std::max(10, (tag.empty() ? x + w - 10 : tag_x - 4) - label_x);
    if (label_max_width > 0) label_max = std::min(label_max, label_max_width);
    if (marquee) {
        ui.marqueeText(id, label_x, y + (h - 17) / 2, label.c_str(), text_color, 13, active, label_max, inside);
    } else {
        ui.text(label_x, y + (h - 17) / 2, label.c_str(), text_color, 13, active, label_max);
    }
    if (!tag.empty()) {
        const int tag_h = 16;
        const int tag_y = y + (h - tag_h) / 2;
        ui.fill(tag_x, tag_y, tag_w, tag_h, core::rgba(255, 255, 255, 120));
        ui.stroke(tag_x, tag_y, tag_w, tag_h, core::rgba(22, 28, 36, 90));
        ui.text(tag_x + 5, tag_y + 1, tag_text.c_str(), text_color, tag_font, true, std::max(4, tag_w - 8));
    }
    return clicked;
}

bool drawAssetDeleteMenu(EditorContext& ctx, core::Ui& ui, int cx, int top, int cw, int bottom, int menu_x,
                         int menu_y, std::string& asset_key, const char* label, std::string* out_key) {
    if (asset_key.empty()) return false;
    const core::MouseState& mouse = ctx.input.mouse;
    const int menu_w = 190;
    const int menu_h = 28 + 8;
    const int mx = std::clamp(menu_x, cx, std::max(cx, cx + cw - menu_w));
    const int my = std::clamp(menu_y, top, std::max(top, bottom - menu_h));
    ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(mx, my, menu_w, menu_h);
    bool clicked = false;
    if (ui.button(kIdAssetDelete, mx + 4, my + 4, menu_w - 8, 24, label, false)) {
        if (out_key) *out_key = asset_key;
        asset_key.clear();
        clicked = true;
    }
    const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
    if (!clicked && mouse.left_pressed && !inside_menu) asset_key.clear();
    return clicked;
}

}  // namespace editor
}  // namespace cec
