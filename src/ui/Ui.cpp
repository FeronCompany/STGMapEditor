#include "ui/Ui.h"
#include "i18n/I18n.h"
#include "cec/core/ui/UiRenderer.h"
#include "cec/core/diagnostics/Log.h"


#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace cec {
namespace editor {

namespace detail_ui {

// Ui 的颜色是 (r,g,b,a)，GPU 批渲染用 0xAARRGGBB
inline unsigned int toArgb(Rgba c) {
    return (static_cast<unsigned int>(c.a) << 24) | (static_cast<unsigned int>(c.r) << 16) |
           (static_cast<unsigned int>(c.g) << 8) | static_cast<unsigned int>(c.b);
}

// Ui 的颜色是 (r,g,b,a)，GPU 批渲染用 0xAARRGGBB


std::wstring toWide(const char* utf8) {
    if (!utf8 || !*utf8) return std::wstring();
    int size = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (size <= 1) return std::wstring();
    std::wstring out(static_cast<size_t>(size - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, &out[0], size);
    return out;
}

// 定点混合：UI 每帧要混合几十万像素，整数版比浮点版快 2~3 倍。
inline unsigned char blendChannel(unsigned char dst, unsigned char src, int alpha) {
    unsigned int value = static_cast<unsigned int>(dst) * static_cast<unsigned int>(255 - alpha) +
                         static_cast<unsigned int>(src) * static_cast<unsigned int>(alpha);
    return static_cast<unsigned char>((value + 128u) / 255u);
}

int CALLBACK enumFontProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM param) {
    *reinterpret_cast<bool*>(param) = true;
    return 0;
}

// 按可用性挑选中文字体，避免在缺字体的系统上按钮只剩底色、没有文案。
const wchar_t* pickFontFace(HDC dc) {
    static std::wstring cached;
    if (!cached.empty()) return cached.c_str();
    if (!dc) {
        cached = L"Segoe UI";
        return cached.c_str();
    }

    const wchar_t* candidates[] = {L"Microsoft YaHei UI", L"Microsoft YaHei", L"SimHei", L"Segoe UI"};
    for (const wchar_t* name : candidates) {
        LOGFONTW query = {};
        query.lfCharSet = DEFAULT_CHARSET;
        lstrcpynW(query.lfFaceName, name, LF_FACESIZE);
        bool found = false;
        EnumFontFamiliesExW(dc, &query, enumFontProc, reinterpret_cast<LPARAM>(&found), 0);
        if (found) {
            cached = name;
            return cached.c_str();
        }
    }
    cached = L"Segoe UI";
    return cached.c_str();
}

}  // namespace detail_ui
using namespace detail_ui;

int Ui::init() { return 0; }

int Ui::destroy() {
    releaseFonts();
    device_context_ = nullptr;
    return 0;
}

void Ui::releaseFonts() {
    for (auto& entry : fonts_) {
        if (entry.second) DeleteObject(static_cast<HFONT>(entry.second));
    }
    fonts_.clear();
}

void Ui::beginFrame(unsigned char* pixels, int width, int height, const core::InputState& input,
                    void* device_context) {
    if (device_context_ != device_context) {
        // 窗口重建过表面（缩放 / DPI 变化），旧 HDC 已失效，字体对象本身可以继续复用。
        device_context_ = device_context;
    }
    pixels_ = pixels;
    if (gpu_) gpu_->begin(width, height);
    width_ = width;
    height_ = height;
    mouse_ = input.mouse;
    mouse_down_ = input.mouse.left;
    mouse_pressed_ = input.mouse.left_pressed;
    mouse_released_ = input.mouse.left_released;
    press_ = mouse_pressed_ && !popupContains(mouse_.x, mouse_.y);
    over_ui_ = false;
    cursor_hand_ = false;
    blocked_.clear();

    HDC dc = static_cast<HDC>(device_context_);
    if (dc) SetBkMode(dc, TRANSPARENT);

    // 本帧键盘输入（供数值输入框消费）
    typed_count_ = input.text_count;
    for (int i = 0; i < typed_count_ && i < static_cast<int>(sizeof(typed_) - 1); ++i) typed_[i] = input.text[i];
    key_backspace_ = input.key_pressed[VK_BACK];
    key_delete_ = input.key_pressed[VK_DELETE];
    key_left_ = input.key_pressed[VK_LEFT];
    key_right_ = input.key_pressed[VK_RIGHT];
    key_home_ = input.key_pressed[VK_HOME];
    key_end_ = input.key_pressed[VK_END];
    key_return_ = input.key_pressed[VK_RETURN];
    key_escape_ = input.key_pressed[VK_ESCAPE];
    pending_focus_id_ = 0;
}

void Ui::suppressInputForBackground() {
    saved_mouse_ = mouse_;
    saved_mouse_down_ = mouse_down_;
    saved_mouse_pressed_ = mouse_pressed_;
    saved_mouse_released_ = mouse_released_;
    saved_press_ = press_;
    saved_active_id_ = active_id_;
    saved_typed_count_ = typed_count_;
    saved_key_backspace_ = key_backspace_;
    saved_key_delete_ = key_delete_;
    saved_key_left_ = key_left_;
    saved_key_right_ = key_right_;
    saved_key_home_ = key_home_;
    saved_key_end_ = key_end_;
    saved_key_return_ = key_return_;
    saved_key_escape_ = key_escape_;
    mouse_.x = -100000;
    mouse_.y = -100000;
    mouse_down_ = false;
    mouse_pressed_ = false;
    mouse_released_ = false;
    press_ = false;
    active_id_ = 0;
    typed_count_ = 0;
    key_backspace_ = false;
    key_delete_ = false;
    key_left_ = false;
    key_right_ = false;
    key_home_ = false;
    key_end_ = false;
    key_return_ = false;
    key_escape_ = false;
}

void Ui::restoreInputAfterBackground() {
    mouse_ = saved_mouse_;
    mouse_down_ = saved_mouse_down_;
    mouse_pressed_ = saved_mouse_pressed_;
    mouse_released_ = saved_mouse_released_;
    press_ = saved_press_;
    active_id_ = saved_active_id_;
    typed_count_ = saved_typed_count_;
    key_backspace_ = saved_key_backspace_;
    key_delete_ = saved_key_delete_;
    key_left_ = saved_key_left_;
    key_right_ = saved_key_right_;
    key_home_ = saved_key_home_;
    key_end_ = saved_key_end_;
    key_return_ = saved_key_return_;
    key_escape_ = saved_key_escape_;
}

void Ui::endFrame() {
    if (!mouse_down_) active_id_ = 0;
    if (pending_focus_id_ != 0) {
        edit_id_ = pending_focus_id_;
        edit_fresh_ = true;
        std::memcpy(edit_text_, pending_text_, sizeof(edit_text_));
        edit_len_ = pending_len_;
        edit_cursor_ = edit_len_;
        pending_focus_id_ = 0;
    }
}

void Ui::blockRect(int x, int y, int w, int h) {
    blocked_.push_back(x);
    blocked_.push_back(y);
    blocked_.push_back(w);
    blocked_.push_back(h);
}

bool Ui::isOverUi(int x, int y) const {
    for (size_t i = 0; i + 3 < blocked_.size(); i += 4) {
        if (x >= blocked_[i] && y >= blocked_[i + 1] && x < blocked_[i] + blocked_[i + 2] &&
            y < blocked_[i + 1] + blocked_[i + 3]) {
            return true;
        }
    }
    return false;
}

void Ui::blendPixel(int x, int y, Rgba color) {
    if (!pixels_ || x < 0 || y < 0 || x >= width_ || y >= height_) return;
    unsigned char* px = pixels_ + (static_cast<size_t>(y) * width_ + x) * 4;
    const int alpha = color.a;
    px[0] = blendChannel(px[0], color.b, alpha);
    px[1] = blendChannel(px[1], color.g, alpha);
    px[2] = blendChannel(px[2], color.r, alpha);
    px[3] = 255;
}

void Ui::fill(int x, int y, int w, int h, Rgba color) {
    if (gpu_) {
        gpu_->fillRect(static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h), toArgb(color));
        blockRect(x, y, w, h);
        return;
    }
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min(width_, x + w);
    int y1 = std::min(height_, y + h);
    if (x0 >= x1 || y0 >= y1) return;

    if (color.a >= 255) {
        for (int py = y0; py < y1; ++py) {
            unsigned char* row = pixels_ + (static_cast<size_t>(py) * width_ + x0) * 4;
            for (int px = x0; px < x1; ++px) {
                row[0] = color.b;
                row[1] = color.g;
                row[2] = color.r;
                row[3] = 255;
                row += 4;
            }
        }
    } else {
        for (int py = y0; py < y1; ++py) {
            for (int px = x0; px < x1; ++px) blendPixel(px, py, color);
        }
    }
}

void Ui::stroke(int x, int y, int w, int h, Rgba color) {
    fill(x, y, w, 1, color);
    fill(x, y + h - 1, w, 1, color);
    fill(x, y, 1, h, color);
    fill(x + w - 1, y, 1, h, color);
}

void Ui::line(int x0, int y0, int x1, int y1, Rgba color) {
    if (gpu_) {
        gpu_->line(static_cast<float>(x0) + 0.5f, static_cast<float>(y0) + 0.5f, static_cast<float>(x1) + 0.5f, static_cast<float>(y1) + 0.5f, toArgb(color));
        return;
    }
    int dx = std::abs(x1 - x0);
    int dy = -std::abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    int guard = 0;
    while (guard++ < 100000) {
        blendPixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void Ui::circle(int cx, int cy, int radius, Rgba color, int segments) {
    if (segments < 3) segments = 3;
    const float step = 6.2831853f / static_cast<float>(segments);
    int px = cx + radius;
    int py = cy;
    for (int i = 1; i <= segments; ++i) {
        float angle = step * static_cast<float>(i);
        int nx = cx + static_cast<int>(radius * std::cos(angle));
        int ny = cy + static_cast<int>(radius * std::sin(angle));
        line(px, py, nx, ny, color);
        px = nx;
        py = ny;
    }
}

void Ui::panel(int x, int y, int w, int h) {
    fill(x, y, w, h, theme::palette().panel_bg);
    stroke(x, y, w, h, theme::palette().panel_border);
    blockRect(x, y, w, h);
}

void* Ui::fontFor(int size, bool bold) {
    int key = size * 2 + (bold ? 1 : 0);
    auto found = fonts_.find(key);
    if (found != fonts_.end()) return found->second;

    HDC dc = static_cast<HDC>(device_context_);
    if (!dc) return nullptr;
    HFONT font = CreateFontW(-size, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                             pickFontFace(dc));
    fonts_[key] = font;
    return font;
}

int Ui::textWidth(const char* utf8, int size, bool bold) {
    if (gpu_ && utf8) return static_cast<int>(std::lround(gpu_->textWidth(std::string(utf8), size, bold)));
    HDC dc = static_cast<HDC>(device_context_);
    if (!dc || !utf8) return 0;
    std::wstring wide = toWide(utf8);
    if (wide.empty()) return 0;
    void* font = fontFor(size, bold);
    if (font) SelectObject(dc, static_cast<HFONT>(font));
    SIZE extent = {};
    GetTextExtentPoint32W(dc, wide.c_str(), static_cast<int>(wide.size()), &extent);
    return static_cast<int>(extent.cx);
}

void Ui::text(int x, int y, const char* utf8, Rgba color, int size, bool bold, int max_width) {
    if (gpu_) {
        if (utf8) gpu_->text(static_cast<float>(x), static_cast<float>(y), std::string(utf8), toArgb(color), size, bold, max_width);
        return;
    }
    HDC dc = static_cast<HDC>(device_context_);
    if (!dc || !utf8 || !*utf8) return;

    std::wstring wide = toWide(utf8);
    if (wide.empty()) return;

    void* font = fontFor(size, bold);
    if (font) SelectObject(dc, static_cast<HFONT>(font));

    SIZE extent = {};
    GetTextExtentPoint32W(dc, wide.c_str(), static_cast<int>(wide.size()), &extent);
    if (max_width > 0 && extent.cx > max_width) {
        std::wstring truncated = wide;
        while (!truncated.empty()) {
            truncated.pop_back();
            GetTextExtentPoint32W(dc, truncated.c_str(), static_cast<int>(truncated.size()), &extent);
            if (extent.cx <= max_width - 12) break;
        }
        truncated += L"..";
        wide = truncated;
    }

    SetTextColor(dc, RGB(color.r, color.g, color.b));
    TextOutW(dc, x, y, wide.c_str(), static_cast<int>(wide.size()));
}

void Ui::header(int x, int y, int w, const char* utf8) {
    text(x, y, utf8, theme::palette().text_dim, 12, true, w);
}

bool Ui::button(int id, int x, int y, int w, int h, const char* label, bool active) {
    bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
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

    Rgba background = theme::palette().button;
    if (active) background = theme::palette().button_active;
    if (inside && active_id_ != id) background = active ? theme::palette().accent_hover : theme::palette().button_hover;
    if (active_id_ == id && inside) background = active ? theme::palette().accent_pressed : theme::palette().button_pressed;

    fill(x, y, w, h, background);
    stroke(x, y, w, h, active ? theme::palette().button_active_border : theme::palette().button_border);

    int label_w = textWidth(label, 13);
    int tx = x + (w - label_w) / 2;
    int ty = y + (h - 17) / 2;
    text(tx, ty, label, active ? theme::palette().text_on_active : theme::palette().text, 13);
    if (inside) setCursorHand(true);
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

    Rgba background = active ? theme::palette().tab_bg_active : theme::palette().tab_bg;
    if (inside && active_id_ != id) background = active ? theme::palette().tab_hover : theme::palette().button_hover;
    if (active_id_ == id && inside) background = theme::palette().tab_pressed;
    fill(x, y, w, h, background);
    stroke(x, y, w, h, active ? theme::palette().tab_active_border : theme::palette().tab_border);
    if (active) fill(x, y, w, 2, theme::palette().accent);

    const int label_w = textWidth(label, 13, active);
    const int tx = x + (w - label_w) / 2;
    const int ty = y + (h - 17) / 2;
    text(tx, ty, label, active ? theme::palette().text_bright : theme::palette().text_dim, 13, active);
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
    Rgba background = active ? theme::palette().tab_bg_active : theme::palette().tab_bg;
    if (inside && !pressing) background = active ? theme::palette().tab_hover : theme::palette().button_hover;
    if (pressing && active_id_ == id) background = theme::palette().tab_pressed;
    fill(x, y, w, h, background);
    stroke(x, y, w, h, active ? theme::palette().tab_active_border : theme::palette().tab_border);
    if (active) fill(x, y, w, 2, theme::palette().accent);

    const int label_w = textWidth(label, 12, active);
    const int label_area = w - close_size - 10;
    const int tx = x + std::max(4, (label_area - label_w) / 2);
    const int ty = y + (h - 17) / 2;
    text(tx, ty, label, active ? theme::palette().text_bright : theme::palette().text_dim, 12, active, 0);

    if (close_inside) {
        fill(close_x, close_y, close_size, close_size,
             active_id_ == close_id ? theme::palette().tab_pressed : theme::palette().button_hover);
        stroke(close_x, close_y, close_size, close_size, theme::palette().tab_border);
    }
    const Rgba glyph = close_inside ? theme::palette().text_bright : theme::palette().text_dim;
    const int gx = close_x + 5;
    const int gy = close_y + 5;
    line(gx, gy, gx + 5, gy + 5, glyph);
    line(gx + 5, gy, gx, gy + 5, glyph);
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

    Rgba background = theme::palette().button;
    if (active) background = theme::palette().button_active;
    if (inside && active_id_ != id) background = active ? theme::palette().accent_hover : theme::palette().button_hover;
    if (active_id_ == id && inside) background = active ? theme::palette().accent_pressed : theme::palette().button_pressed;
    fill(x, y, w, h, background);
    stroke(x, y, w, h, active ? theme::palette().button_active_border : theme::palette().button_border);
    if (active) fill(x, y, 3, h, theme::palette().accent);

    text(x + 36, y + (h - 17) / 2, label, active ? theme::palette().text_on_active : theme::palette().text, 13, false,
         w - 42);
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
    if (inside && active_id_ != id) fill(x, y, w, 18, theme::palette().list_hover_bg);

    const int ax = x + 1;
    const int ay = y + 5;
    if (expanded) {
        fill(ax, ay, 7, 1, theme::palette().text_dim);
        fill(ax + 1, ay + 1, 5, 1, theme::palette().text_dim);
        fill(ax + 2, ay + 2, 3, 1, theme::palette().text_dim);
        fill(ax + 3, ay + 3, 1, 1, theme::palette().text_dim);
    } else {
        fill(ax, ay, 1, 7, theme::palette().text_dim);
        fill(ax + 1, ay + 1, 1, 5, theme::palette().text_dim);
        fill(ax + 2, ay + 2, 1, 3, theme::palette().text_dim);
        fill(ax + 3, ay + 3, 1, 1, theme::palette().text_dim);
    }
    text(x + 13, y, label, theme::palette().text_dim, 12, true, w - 13);
    return clicked;
}

bool Ui::slider(int id, int x, int y, int w, int h, const char* label, float* value, float lo, float hi,
                const char* suffix) {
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
        float new_value = lo + t * (hi - lo);
        if (new_value != *value) {
            *value = new_value;
            changed = true;
        }
    }

    const float t = (hi - lo) > 1e-8f ? std::clamp((*value - lo) / (hi - lo), 0.0f, 1.0f) : 0.0f;

    text(x, y + 1, label, theme::palette().text_dim, 12, false, w - field_w - 8);

    fill(track_x0, track_y, track_x1 - track_x0, 4, theme::palette().track_bg);
    int fill_w = static_cast<int>(t * static_cast<float>(track_x1 - track_x0));
    fill(track_x0, track_y, fill_w, 4, theme::palette().accent);
    int knob_x = track_x0 + fill_w - 4;
    fill(knob_x, track_y - 4, 8, 12, theme::palette().caret);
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
    fill(x, y + 2, 13, 13, *value ? theme::palette().accent : theme::palette().check_off);
    stroke(x, y + 2, 13, 13, theme::palette().check_border);
    if (*value) {
        text(x + 2, y - 2, "v", theme::palette().check_mark, 12, true);
    }
    text(x + 20, y, label, theme::palette().text, 12, false, w - 20);
    if (inside) setCursorHand(true);
    return false;
}

void Ui::openPopup(int id, PopupKind kind, int x, int y, int w, int h) {
    open_id_ = id;
    popup_kind_ = kind;
    popup_w_ = w;
    popup_h_ = h;
    popup_x_ = std::clamp(x, 4, std::max(4, width_ - w - 4));
    popup_y_ = (y + h <= height_ - 4) ? y : std::max(4, y - h - 2 * 0);
    // 空间不够就向上展开
    if (popup_y_ + h > height_ - 4) popup_y_ = std::max(4, popup_y_ - h - 6);
    popup_just_opened_ = true;  // 同一帧的按下事件不再用于选择/关闭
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
    Rgba background = theme::palette().button;
    if (open) {
        background = theme::palette().button_active;
    } else if (inside) {
        background = theme::palette().button_hover;
    }
    fill(x, y, w, h, background);
    stroke(x, y, w, h, open ? theme::palette().button_active_border : theme::palette().button_border);

    const char* label = (selected && *selected >= 0 && *selected < count) ? items[*selected] : "";
    int tx = x + (w - textWidth(label, 12)) / 2 - 6;
    text(tx, y + (h - 17) / 2, label, open ? theme::palette().text_on_active : theme::palette().text, 12);

    // 右侧小三角
    int ax = x + w - 14;
    int ay = y + h / 2 - 2;
    for (int i = 0; i < 4; ++i) {
        fill(ax + i, ay + i, 7 - i * 2, 1, theme::palette().arrow);
    }
}

int Ui::menu(int id, int x, int y, int w, int h, const char* label, const char* const* items, const bool* checked,
             int count) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    blockRect(x, y, w, h);
    if (inside) {
        over_ui_ = true;
        setCursorHand(true);
        if (press_) {
            if (open_id_ == id) {
                open_id_ = 0;
                popup_kind_ = PopupKind::None;
            } else if (items && count > 0) {
                const int extra = (checked != nullptr) ? 40 : 24;
                int pw = w;
                for (int i = 0; i < count; ++i) {
                    pw = std::max(pw, textWidth(items[i], 12) + extra);
                }
                popup_items_ = items;
                popup_count_ = count;
                menu_checked_ = checked;
                popup_selected_ = nullptr;
                popup_item_h_ = h;
                menu_pending_ = -1;
                openPopup(id, PopupKind::Menu, x, y + h + 2, pw, count * h);
            }
        }
    }

    // 菜单按钮采用淡化背景与边框的轻量样式，不绘制下拉三角。
    const bool open = (open_id_ == id);
    Rgba background = theme::palette().panel_bg;
    background.a = 118;
    Rgba border = theme::palette().panel_border;
    border.a = 84;
    Rgba text_color = theme::palette().text_dim;
    if (open) {
        background = theme::palette().accent_soft;
        border = theme::palette().accent;
        border.a = 150;
        text_color = theme::palette().text_bright;
    } else if (inside) {
        background = theme::palette().button_hover;
        background.a = 150;
        border = theme::palette().panel_border;
        border.a = 140;
        text_color = theme::palette().text;
    }
    fill(x, y, w, h, background);
    stroke(x, y, w, h, border);
    const int label_w = textWidth(label, 12, open);
    text(x + (w - label_w) / 2, y + (h - 17) / 2, label, text_color, 12, open);

    const int picked = menu_pending_;
    menu_pending_ = -1;
    return picked;
}

bool Ui::popupContains(int x, int y) const {
    if (!open_id_) return false;
    return x >= popup_x_ && x < popup_x_ + popup_w_ && y >= popup_y_ && y < popup_y_ + popup_h_;
}

void Ui::drawPopups() {
    if (!open_id_) return;
    if (mouse_pressed_ && !popup_just_opened_ && !popupContains(mouse_.x, mouse_.y)) {
        // 点击浮层外：先提交正在编辑的 RGB 数值，再关闭并跳过绘制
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
        open_id_ = 0;
        popup_kind_ = PopupKind::None;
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
    if (!popup_items_ || !popup_selected_) return;

    fill(popup_x_ + 2, popup_y_ + 3, popup_w_, popup_h_, theme::palette().popup_shadow);
    fill(popup_x_, popup_y_, popup_w_, popup_h_, theme::palette().panel_bg_soft);
    stroke(popup_x_, popup_y_, popup_w_, popup_h_, theme::palette().panel_border);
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
            fill(popup_x_ + 1, iy, popup_w_ - 2, popup_item_h_, theme::palette().popup_hover);
        }
        if (i == *popup_selected_) {
            fill(popup_x_ + 1, iy + 2, 3, popup_item_h_ - 4, theme::palette().accent);
        }
        text(popup_x_ + 10, iy + (popup_item_h_ - 17) / 2, popup_items_[i], theme::palette().text, 12);
        if (hot && mouse_pressed_ && !popup_just_opened_) picked = i;
    }

    if (picked >= 0) {
        *popup_selected_ = picked;
        open_id_ = 0;
    } else if (mouse_pressed_ && !popup_just_opened_ && !inside_any) {
        open_id_ = 0;  // 点击浮层外面即关闭
    }
    popup_just_opened_ = false;
}

bool Ui::numberField(int id, int x, int y, int w, float* value, float lo, float hi, const char* suffix) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + 18;
    blockRect(x, y, w, 18);

    bool changed = false;
    auto commit = [&]() {
        if (edit_len_ > 0) {
            float parsed = static_cast<float>(std::atof(edit_text_));
            parsed = std::clamp(parsed, lo, hi);
            if (parsed != *value) {
                *value = parsed;
                changed = true;
            }
        }
        edit_id_ = 0;
    };

    if (inside && press_) {
        if (edit_id_ == id) {
            // 再次点击当前框：光标放回最右侧并重新开始一次输入
            edit_cursor_ = edit_len_;
            edit_fresh_ = true;
        } else if (edit_id_ == 0) {
            edit_id_ = id;
            edit_fresh_ = true;
            std::snprintf(edit_text_, sizeof(edit_text_), "%.2f", static_cast<double>(*value));
            edit_len_ = static_cast<int>(std::strlen(edit_text_));
            edit_cursor_ = edit_len_;
        } else {
            // 另一个框正在编辑：先记录待聚焦目标，让旧框在本帧后续调用里提交数值，
            // 避免点到绘制顺序靠前的框时旧框直接丢值。
            pending_focus_id_ = id;
            std::snprintf(pending_text_, sizeof(pending_text_), "%.2f", static_cast<double>(*value));
            pending_len_ = static_cast<int>(std::strlen(pending_text_));
        }
    } else if (press_ && edit_id_ == id && !inside) {
        commit();
    }

    if (edit_id_ == id) {
        if (edit_cursor_ > edit_len_) edit_cursor_ = edit_len_;
        if (edit_cursor_ < 0) edit_cursor_ = 0;
        for (int i = 0; i < typed_count_; ++i) {
            char c = typed_[i];
            bool ok = (c >= '0' && c <= '9') || c == '.' || c == '-';
            if (!ok) continue;
            if (edit_fresh_) {  // 首次输入覆盖原值
                edit_text_[0] = 0;
                edit_len_ = 0;
                edit_cursor_ = 0;
                edit_fresh_ = false;
            }
            if (c == '-' && edit_cursor_ != 0) continue;
            if (c == '.' && std::strchr(edit_text_, '.') != nullptr) continue;
            if (edit_len_ < static_cast<int>(sizeof(edit_text_)) - 1) {
                std::memmove(&edit_text_[edit_cursor_ + 1], &edit_text_[edit_cursor_],
                             static_cast<size_t>(edit_len_ - edit_cursor_) + 1);
                edit_text_[edit_cursor_] = c;
                ++edit_len_;
                ++edit_cursor_;
            }
        }
        if (key_left_ && edit_cursor_ > 0) {
            --edit_cursor_;
            edit_fresh_ = false;
        }
        if (key_right_ && edit_cursor_ < edit_len_) {
            ++edit_cursor_;
            edit_fresh_ = false;
        }
        if (key_home_) {
            edit_cursor_ = 0;
            edit_fresh_ = false;
        }
        if (key_end_) {
            edit_cursor_ = edit_len_;
            edit_fresh_ = false;
        }
        if (key_backspace_ && edit_cursor_ > 0) {
            std::memmove(&edit_text_[edit_cursor_ - 1], &edit_text_[edit_cursor_],
                         static_cast<size_t>(edit_len_ - edit_cursor_) + 1);
            --edit_cursor_;
            --edit_len_;
            edit_fresh_ = false;
        }
        if (key_delete_ && edit_cursor_ < edit_len_) {
            // Del：删除光标右侧的字符（不是清空全部）
            std::memmove(&edit_text_[edit_cursor_], &edit_text_[edit_cursor_ + 1],
                         static_cast<size_t>(edit_len_ - edit_cursor_));
            --edit_len_;
            edit_fresh_ = false;
        }
        if (key_return_) commit();
        if (key_escape_) edit_id_ = 0;
    }

    const bool focused = (edit_id_ == id);
    fill(x, y, w, 18, focused ? theme::palette().input_bg_focus : theme::palette().input_bg);
    stroke(x, y, w, 18, focused ? theme::palette().accent : theme::palette().button_border);

    char buffer[48];
    if (!focused) {
        std::snprintf(buffer, sizeof(buffer), "%.2f%s", static_cast<double>(*value), suffix ? suffix : "");
    } else {
        std::snprintf(buffer, sizeof(buffer), "%s%s", edit_text_, suffix ? suffix : "");
    }
    int text_w = textWidth(buffer, 12);
    const int text_x = x + w - text_w - 6;
    text(text_x, y + 1, buffer, theme::palette().text, 12);
    if (focused) {
        char prefix[32];
        const int cursor = std::clamp(edit_cursor_, 0, edit_len_);
        std::memcpy(prefix, edit_text_, static_cast<size_t>(cursor));
        prefix[cursor] = 0;
        const int caret_x = text_x + textWidth(prefix, 12);
        fill(caret_x, y + 3, 1, 12, theme::palette().caret);
    }
    if (inside) setCursorHand(true);
    return changed;
}

bool Ui::textField(int id, int x, int y, int w, int h, std::string* out_text) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    blockRect(x, y, w, h);

    bool changed = false;
    auto commit = [&]() {
        if (out_text && text_edit_len_ > 0) {
            std::string next(text_edit_, static_cast<size_t>(text_edit_len_));
            if (next != *out_text) {
                *out_text = next;
                changed = true;
            }
        }
        text_id_ = 0;
    };

    if (inside && press_) {
        if (text_id_ == id) {
            text_edit_cursor_ = text_edit_len_;
        } else {
            text_id_ = id;
            const std::string src = out_text ? *out_text : std::string();
            int len = std::min(static_cast<int>(src.size()), static_cast<int>(sizeof(text_edit_)) - 1);
            for (int i = 0; i < len; ++i) text_edit_[i] = src[static_cast<size_t>(i)];
            text_edit_[len] = 0;
            text_edit_len_ = len;
            text_edit_cursor_ = len;
        }
    } else if (press_ && text_id_ == id && !inside) {
        commit();
    }

    if (text_id_ == id) {
        if (text_edit_cursor_ > text_edit_len_) text_edit_cursor_ = text_edit_len_;
        if (text_edit_cursor_ < 0) text_edit_cursor_ = 0;

        for (int i = 0; i < typed_count_;) {
            const unsigned char lead = static_cast<unsigned char>(typed_[i]);
            int seq = 1;
            if ((lead & 0xE0) == 0xC0) seq = 2;
            else if ((lead & 0xF0) == 0xE0) seq = 3;
            else if ((lead & 0xF8) == 0xF0) seq = 4;
            if (i + seq > typed_count_) break;
            if (text_edit_len_ + seq < static_cast<int>(sizeof(text_edit_))) {
                std::memmove(&text_edit_[text_edit_cursor_ + seq], &text_edit_[text_edit_cursor_],
                             static_cast<size_t>(text_edit_len_ - text_edit_cursor_) + 1);
                for (int k = 0; k < seq; ++k) text_edit_[text_edit_cursor_ + k] = typed_[i + k];
                text_edit_len_ += seq;
                text_edit_cursor_ += seq;
            }
            i += seq;
        }

        auto prevBoundary = [&](int index) {
            if (index <= 0) return 0;
            --index;
            while (index > 0 && (static_cast<unsigned char>(text_edit_[index]) & 0xC0) == 0x80) --index;
            return index;
        };
        auto nextBoundary = [&](int index) {
            if (index >= text_edit_len_) return text_edit_len_;
            ++index;
            while (index < text_edit_len_ && (static_cast<unsigned char>(text_edit_[index]) & 0xC0) == 0x80) ++index;
            return index;
        };

        if (key_left_) text_edit_cursor_ = prevBoundary(text_edit_cursor_);
        if (key_right_) text_edit_cursor_ = nextBoundary(text_edit_cursor_);
        if (key_home_) text_edit_cursor_ = 0;
        if (key_end_) text_edit_cursor_ = text_edit_len_;
        if (key_backspace_ && text_edit_cursor_ > 0) {
            const int prev = prevBoundary(text_edit_cursor_);
            const int count = text_edit_cursor_ - prev;
            std::memmove(&text_edit_[prev], &text_edit_[text_edit_cursor_],
                         static_cast<size_t>(text_edit_len_ - text_edit_cursor_) + 1);
            text_edit_len_ -= count;
            text_edit_cursor_ = prev;
        }
        if (key_delete_ && text_edit_cursor_ < text_edit_len_) {
            const int next = nextBoundary(text_edit_cursor_);
            const int count = next - text_edit_cursor_;
            std::memmove(&text_edit_[text_edit_cursor_], &text_edit_[next],
                         static_cast<size_t>(text_edit_len_ - next) + 1);
            text_edit_len_ -= count;
        }
        if (key_return_) commit();
        if (key_escape_) text_id_ = 0;
    }

    const bool focused = (text_id_ == id);
    fill(x, y, w, h, focused ? theme::palette().input_bg_focus : theme::palette().input_bg);
    stroke(x, y, w, h, focused ? theme::palette().accent : theme::palette().button_border);
    const int ty = y + (h - 17) / 2;
    if (focused) {
        text(x + 6, ty, text_edit_, theme::palette().text, 12);
        char prefix[64];
        const int cursor = std::clamp(text_edit_cursor_, 0, text_edit_len_);
        std::memcpy(prefix, text_edit_, static_cast<size_t>(cursor));
        prefix[cursor] = 0;
        const int caret_x = x + 6 + textWidth(prefix, 12);
        fill(caret_x, y + 3, 1, h - 6, theme::palette().caret);
    } else {
        text(x + 6, ty, out_text ? out_text->c_str() : "", theme::palette().text, 12);
    }
    if (inside) setCursorHand(true);
    return changed;
}

namespace detail_ui {

// Ui 的颜色是 (r,g,b,a)，GPU 批渲染用 0xAARRGGBB


core::Vec3 hsvToRgb(float h, float s, float v) {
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
    return core::Vec3(r + m, g + m, b + m);
}

constexpr int kPaletteColumns = 12;
constexpr int kPaletteRows = 5;  // 4 个明度档 + 1 行灰阶
constexpr int kPaletteCell = 15;
constexpr int kPaletteMargin = 4;
constexpr int kPaletteSliderRows = 3;
constexpr int kPaletteSliderStep = 17;
constexpr int kPaletteFooterH = 76;

core::Vec3 paletteCellColor(int col, int row) {
    if (row < kPaletteRows - 1) {
        static const float kSaturation[kPaletteRows - 1] = {0.95f, 0.85f, 0.70f, 0.52f};
        static const float kValue[kPaletteRows - 1] = {0.34f, 0.60f, 0.86f, 1.00f};
        float hue = static_cast<float>(col) * (360.0f / kPaletteColumns);
        return hsvToRgb(hue, kSaturation[row], kValue[row]);
    }
    float t = 0.04f + static_cast<float>(col) * (0.94f / (kPaletteColumns - 1));
    return core::Vec3(t, t, t);
}

}  // namespace detail_ui
using namespace detail_ui;

bool Ui::colorPicker(int id, int x, int y, int w, int h, core::Vec3* color) {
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

    // 浮层打开期间每帧刷新指针：底层容器（物体/光源数组）一旦重分配，
    // 旧的 Vec3* 就悬空了，下一帧点选颜色会写进已释放内存。
    if (open_id_ == id && popup_kind_ == PopupKind::Palette) popup_color_ = color;

    fill(x, y, w, h, toRgba(*color));
    stroke(x, y, w, h, theme::palette().swatch_border);
    if (open_id_ == id || inside) stroke(x - 1, y - 1, w + 2, h + 2, theme::palette().accent);
    if (inside) setCursorHand(true);
    return picked;
}

void Ui::drawMenuPopup() {
    if (!popup_items_ || popup_count_ <= 0) return;

    fill(popup_x_ + 2, popup_y_ + 3, popup_w_, popup_h_, theme::palette().popup_shadow);
    fill(popup_x_, popup_y_, popup_w_, popup_h_, theme::palette().panel_bg_soft);
    stroke(popup_x_, popup_y_, popup_w_, popup_h_, theme::palette().panel_border);
    blockRect(popup_x_, popup_y_, popup_w_, popup_h_);

    int picked = -1;
    bool inside_any = false;
    for (int i = 0; i < popup_count_; ++i) {
        const int iy = popup_y_ + i * popup_item_h_;
        const bool hot = mouse_.x >= popup_x_ && mouse_.x < popup_x_ + popup_w_ && mouse_.y >= iy &&
                         mouse_.y < iy + popup_item_h_;
        if (hot) {
            inside_any = true;
            over_ui_ = true;
            setCursorHand(true);
            fill(popup_x_ + 1, iy, popup_w_ - 2, popup_item_h_, theme::palette().popup_hover);
        }
        const bool has_checks = menu_checked_ != nullptr;
        if (has_checks) {
            const bool checked = menu_checked_[i];
            const int box_x = popup_x_ + 10;
            const int box_y = iy + (popup_item_h_ - 12) / 2;
            fill(box_x, box_y, 12, 12, checked ? theme::palette().accent : theme::palette().check_off);
            stroke(box_x, box_y, 12, 12, theme::palette().check_border);
            if (checked) fill(box_x + 3, box_y + 3, 6, 6, theme::palette().check_mark);
        }
        text(popup_x_ + (has_checks ? 30 : 12), iy + (popup_item_h_ - 17) / 2, popup_items_[i],
             theme::palette().text, 12);
        if (hot && mouse_pressed_ && !popup_just_opened_) picked = i;
    }

    if (picked >= 0) {
        menu_pending_ = picked;
        open_id_ = 0;
        popup_kind_ = PopupKind::None;
    } else if (mouse_pressed_ && !popup_just_opened_ && !inside_any) {
        open_id_ = 0;
        popup_kind_ = PopupKind::None;
    }
    popup_just_opened_ = false;
}

void Ui::drawPalettePopup() {
    if (!popup_color_) return;

    fill(popup_x_ + 2, popup_y_ + 3, popup_w_, popup_h_, theme::palette().popup_shadow);
    fill(popup_x_, popup_y_, popup_w_, popup_h_, theme::palette().panel_bg_soft);
    stroke(popup_x_, popup_y_, popup_w_, popup_h_, theme::palette().panel_border);
    blockRect(popup_x_, popup_y_, popup_w_, popup_h_);

    const core::Vec3 current = *popup_color_;
    int picked_col = -1;
    int picked_row = -1;
    bool inside_any = false;
    float best = 0.004f;

    for (int row = 0; row < kPaletteRows; ++row) {
        for (int col = 0; col < kPaletteColumns; ++col) {
            int cx = popup_x_ + kPaletteMargin + col * (kPaletteCell + 1);
            int cy = popup_y_ + kPaletteMargin + row * (kPaletteCell + 1);
            core::Vec3 cell = paletteCellColor(col, row);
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
                stroke(cx - 1, cy - 1, kPaletteCell + 2, kPaletteCell + 2, theme::palette().palette_hover_outline);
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
        stroke(cx - 1, cy - 1, kPaletteCell + 2, kPaletteCell + 2, theme::palette().palette_selected_outline);
    }

    core::Vec3 edited = current;
    int slider_y0 = popup_y_ + kPaletteMargin + kPaletteRows * (kPaletteCell + 1) + 2;
    const int track_x0 = popup_x_ + kPaletteMargin + 14;
    const int field_w = 28;
    const int field_x = popup_x_ + popup_w_ - kPaletteMargin - field_w;
    const int track_x1 = field_x - 6;
    const char* channel_names[3] = {"R", "G", "B"};
    bool palette_dirty = false;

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
    };

    if (palette_edit_channel_ >= 0) {
        for (int i = 0; i < typed_count_; ++i) {
            const char c = typed_[i];
            if (c < '0' || c > '9') continue;
            if (palette_edit_fresh_) {
                palette_edit_text_[0] = 0;
                palette_edit_len_ = 0;
                palette_edit_cursor_ = 0;
                palette_edit_fresh_ = false;
            }
            if (palette_edit_len_ < static_cast<int>(sizeof(palette_edit_text_)) - 1) {
                std::memmove(&palette_edit_text_[palette_edit_cursor_ + 1], &palette_edit_text_[palette_edit_cursor_],
                             static_cast<size_t>(palette_edit_len_ - palette_edit_cursor_) + 1);
                palette_edit_text_[palette_edit_cursor_++] = c;
                ++palette_edit_len_;
            }
        }
        if (key_left_ && palette_edit_cursor_ > 0) {
            --palette_edit_cursor_;
            palette_edit_fresh_ = false;
        }
        if (key_right_ && palette_edit_cursor_ < palette_edit_len_) {
            ++palette_edit_cursor_;
            palette_edit_fresh_ = false;
        }
        if (key_home_) {
            palette_edit_cursor_ = 0;
            palette_edit_fresh_ = false;
        }
        if (key_end_) {
            palette_edit_cursor_ = palette_edit_len_;
            palette_edit_fresh_ = false;
        }
        if (key_backspace_ && palette_edit_cursor_ > 0) {
            std::memmove(&palette_edit_text_[palette_edit_cursor_ - 1], &palette_edit_text_[palette_edit_cursor_],
                         static_cast<size_t>(palette_edit_len_ - palette_edit_cursor_) + 1);
            --palette_edit_cursor_;
            --palette_edit_len_;
            palette_edit_fresh_ = false;
        }
        if (key_delete_ && palette_edit_cursor_ < palette_edit_len_) {
            std::memmove(&palette_edit_text_[palette_edit_cursor_], &palette_edit_text_[palette_edit_cursor_ + 1],
                         static_cast<size_t>(palette_edit_len_ - palette_edit_cursor_));
            --palette_edit_len_;
            palette_edit_fresh_ = false;
        }
        if (key_return_) commitPaletteEdit();
        if (key_escape_) palette_edit_channel_ = -1;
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
                    palette_edit_cursor_ = palette_edit_len_;
                    palette_edit_fresh_ = true;
                } else {
                    palette_edit_cursor_ = palette_edit_len_;
                    palette_edit_fresh_ = true;
                }
            }
        }
        text(popup_x_ + kPaletteMargin, row_y - 1, channel_names[ch], theme::palette().text_dim, 10);
        for (int x = track_x0; x <= track_x1; ++x) {
            const float t = (track_x1 > track_x0) ? static_cast<float>(x - track_x0) / static_cast<float>(track_x1 - track_x0) : 0.0f;
            core::Vec3 c = edited;
            if (ch == 0) c.x = t;
            else if (ch == 1) c.y = t;
            else c.z = t;
            fill(x, row_y + 3, 1, 8, toRgba(c));
        }
        const float val = (ch == 0) ? edited.x : ((ch == 1) ? edited.y : edited.z);
        const int knob_x = track_x0 + static_cast<int>(std::lround(val * static_cast<float>(track_x1 - track_x0)));
        fill(knob_x - 1, row_y + 1, 3, 12, theme::palette().knob);
        stroke(knob_x - 1, row_y + 1, 3, 12, theme::palette().knob_outline);

        const bool editing_row = (palette_edit_channel_ == ch);
        fill(field_x, row_y - 1, field_w, 15, editing_row ? theme::palette().input_bg_focus : theme::palette().input_bg);
        stroke(field_x, row_y - 1, field_w, 15, editing_row ? theme::palette().accent : theme::palette().input_border);
        if (editing_row) {
            const int tw = textWidth(palette_edit_text_, 10);
            const int tx = field_x + field_w - tw - 3;
            text(tx, row_y - 1, palette_edit_text_, theme::palette().text, 10);
            char prefix[8];
            const int cursor = std::clamp(palette_edit_cursor_, 0, palette_edit_len_);
            std::memcpy(prefix, palette_edit_text_, static_cast<size_t>(cursor));
            prefix[cursor] = 0;
            fill(tx + textWidth(prefix, 10), row_y + 1, 1, 10, theme::palette().caret);
        } else {
            char value_text[8];
            std::snprintf(value_text, sizeof(value_text), "%d", static_cast<int>(std::lround(val * 255.0f)));
            text(field_x + field_w - textWidth(value_text, 10) - 3, row_y - 1, value_text, theme::palette().text, 10);
        }
    }
    if (!mouse_down_ && !mouse_pressed_) {
        palette_slider_ = -1;
    } else if (palette_slider_ >= 0) {
        const float t = core::clampf(static_cast<float>(mouse_.x - track_x0) /
                                         static_cast<float>(std::max(1, track_x1 - track_x0)),
                                     0.0f, 1.0f);
        if (palette_slider_ == 0) edited.x = t;
        else if (palette_slider_ == 1) edited.y = t;
        else edited.z = t;
        palette_dirty = true;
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
    fill(rx, ry, rw, rh, random_hot ? theme::palette().button_hover : theme::palette().button);
    stroke(rx, ry, rw, rh, random_hot ? theme::palette().button_active_border : theme::palette().button_border);
    const char* random_label = pick("随机取色", "Random color");
    text(rx + (rw - textWidth(random_label, 12)) / 2, ry + (rh - 17) / 2, random_label, theme::palette().text, 12);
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

bool Ui::colorSwatch(int id, int x, int y, int w, int h, core::Vec3* color, bool active) {
    bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    if (inside) over_ui_ = true;
    fill(x, y, w, h, toRgba(*color));
    stroke(x, y, w, h, active ? theme::palette().text_on_active : theme::palette().swatch_border);
    if (active) stroke(x - 1, y - 1, w + 2, h + 2, theme::palette().accent);
    if (inside) {
        setCursorHand(true);
        return press_;
    }
    return false;
}

}  // namespace editor
}  // namespace cec
