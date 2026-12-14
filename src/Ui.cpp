#include "Ui.h"
#include "cec/core/UiRenderer.h"
#include "cec/core/Log.h"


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
    key_return_ = input.key_pressed[VK_RETURN];
    key_escape_ = input.key_pressed[VK_ESCAPE];
}

void Ui::endFrame() {
    if (!mouse_down_) active_id_ = 0;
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
        { static int n = 0; if (++n <= 3) LOG_FILE_INFO("DBG ui fill {} {} {} {}", x, y, w, h); }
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
    fill(x, y, w, h, theme::kPanelBg);
    stroke(x, y, w, h, theme::kPanelBorder);
    blockRect(x, y, w, h);
}

void* Ui::fontFor(int size, bool bold) {
    int key = size * 2 + (bold ? 1 : 0);
    auto found = fonts_.find(key);
    if (found != fonts_.end()) return found->second;

    HDC dc = static_cast<HDC>(device_context_);
    if (!dc) return nullptr;
    HFONT font = CreateFontW(-size, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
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
    text(x, y, utf8, theme::kTextDim, 12, true, w);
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

    Rgba background = theme::kButton;
    if (active) background = theme::kButtonActive;
    if (inside && active_id_ != id) background = active ? rgba(70, 124, 198, 255) : theme::kButtonHover;
    if (active_id_ == id && inside) background = active ? rgba(48, 92, 152, 255) : rgba(46, 54, 66, 255);

    fill(x, y, w, h, background);
    stroke(x, y, w, h, active ? rgba(120, 184, 255, 255) : rgba(58, 67, 80, 255));

    int label_w = textWidth(label, 13);
    int tx = x + (w - label_w) / 2;
    int ty = y + (h - 17) / 2;
    text(tx, ty, label, active ? rgba(240, 246, 255, 255) : theme::kText, 13);
    if (inside) setCursorHand(true);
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

    text(x, y + 1, label, theme::kTextDim, 12, false, w - field_w - 8);

    fill(track_x0, track_y, track_x1 - track_x0, 4, rgba(52, 60, 72, 255));
    int fill_w = static_cast<int>(t * static_cast<float>(track_x1 - track_x0));
    fill(track_x0, track_y, fill_w, 4, theme::kAccent);
    int knob_x = track_x0 + fill_w - 4;
    fill(knob_x, track_y - 4, 8, 12, rgba(226, 236, 248, 255));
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
    fill(x, y + 2, 13, 13, *value ? theme::kAccent : rgba(48, 56, 68, 255));
    stroke(x, y + 2, 13, 13, rgba(90, 100, 116, 255));
    if (*value) {
        text(x + 2, y - 2, "v", rgba(12, 18, 28, 255), 12, true);
    }
    text(x + 20, y, label, theme::kText, 12, false, w - 20);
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
    Rgba background = theme::kButton;
    if (open) {
        background = theme::kButtonActive;
    } else if (inside) {
        background = theme::kButtonHover;
    }
    fill(x, y, w, h, background);
    stroke(x, y, w, h, open ? rgba(120, 184, 255, 255) : rgba(58, 67, 80, 255));

    const char* label = (selected && *selected >= 0 && *selected < count) ? items[*selected] : "";
    int tx = x + (w - textWidth(label, 12)) / 2 - 6;
    text(tx, y + (h - 17) / 2, label, theme::kText, 12);

    // 右侧小三角
    int ax = x + w - 14;
    int ay = y + h / 2 - 2;
    for (int i = 0; i < 4; ++i) {
        fill(ax + i, ay + i, 7 - i * 2, 1, rgba(180, 192, 208, 235));
    }
}

bool Ui::popupContains(int x, int y) const {
    if (!open_id_) return false;
    return x >= popup_x_ && x < popup_x_ + popup_w_ && y >= popup_y_ && y < popup_y_ + popup_h_;
}

void Ui::drawPopups() {
    if (!open_id_) return;
    if (popup_kind_ == PopupKind::Palette) {
        drawPalettePopup();
        return;
    }
    if (!popup_items_ || !popup_selected_) return;

    fill(popup_x_ + 2, popup_y_ + 3, popup_w_, popup_h_, rgba(0, 0, 0, 90));
    fill(popup_x_, popup_y_, popup_w_, popup_h_, theme::kPanelBgSoft);
    stroke(popup_x_, popup_y_, popup_w_, popup_h_, theme::kPanelBorder);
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
            fill(popup_x_ + 1, iy, popup_w_ - 2, popup_item_h_, theme::kButtonHover);
        }
        if (i == *popup_selected_) {
            fill(popup_x_ + 1, iy + 2, 3, popup_item_h_ - 4, theme::kAccent);
        }
        text(popup_x_ + 10, iy + (popup_item_h_ - 17) / 2, popup_items_[i], theme::kText, 12);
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

    if (inside && press_ && edit_id_ != id) {
        edit_id_ = id;
        edit_fresh_ = true;
        std::snprintf(edit_text_, sizeof(edit_text_), "%.2f", static_cast<double>(*value));
        edit_len_ = static_cast<int>(std::strlen(edit_text_));
    } else if (press_ && edit_id_ == id && !inside) {
        commit();
    }

    if (edit_id_ == id) {
        for (int i = 0; i < typed_count_; ++i) {
            char c = typed_[i];
            bool ok = (c >= '0' && c <= '9') || c == '.' || c == '-';
            if (!ok) continue;
            if (edit_fresh_) {  // 首次输入覆盖原值
                edit_text_[0] = 0;
                edit_len_ = 0;
                edit_fresh_ = false;
            }
            if (c == '-' && edit_len_ != 0) continue;
            if (edit_len_ < static_cast<int>(sizeof(edit_text_)) - 1) {
                edit_text_[edit_len_++] = c;
                edit_text_[edit_len_] = 0;
            }
        }
        if (key_backspace_ && edit_len_ > 0) {
            edit_text_[--edit_len_] = 0;
            edit_fresh_ = false;
        }
        if (key_return_) commit();
        if (key_escape_) edit_id_ = 0;
    }

    const bool focused = (edit_id_ == id);
    fill(x, y, w, 18, focused ? rgba(24, 32, 44, 255) : rgba(32, 38, 48, 255));
    stroke(x, y, w, 18, focused ? theme::kAccent : rgba(58, 67, 80, 255));

    char buffer[48];
    if (!focused) {
        std::snprintf(buffer, sizeof(buffer), "%.2f%s", static_cast<double>(*value), suffix ? suffix : "");
    } else {
        std::snprintf(buffer, sizeof(buffer), "%s%s", edit_text_, suffix ? suffix : "");
    }
    int text_w = textWidth(buffer, 12);
    text(x + w - text_w - 6, y + 1, buffer, theme::kText, 12);
    if (focused) {
        int caret_x = x + w - text_w - 8;
        fill(caret_x, y + 3, 1, 12, rgba(226, 236, 248, 255));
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

void Ui::colorPicker(int id, int x, int y, int w, int h, core::Vec3* color) {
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
                popup_color_ = color;
                int pw = kPaletteColumns * (kPaletteCell + 1) + kPaletteMargin * 2 - 1;
                int ph = kPaletteRows * (kPaletteCell + 1) + kPaletteMargin * 2 - 1;
                openPopup(id, PopupKind::Palette, x + w / 2 - pw / 2, y + h + 2, pw, ph);
            }
        }
    }

    // 浮层打开期间每帧刷新指针：底层容器（物体/光源数组）一旦重分配，
    // 旧的 Vec3* 就悬空了，下一帧点选颜色会写进已释放内存。
    if (open_id_ == id && popup_kind_ == PopupKind::Palette) popup_color_ = color;

    fill(x, y, w, h, toRgba(*color));
    stroke(x, y, w, h, rgba(18, 22, 28, 220));
    if (open_id_ == id || inside) stroke(x - 1, y - 1, w + 2, h + 2, theme::kAccent);
    if (inside) setCursorHand(true);
}

void Ui::drawPalettePopup() {
    if (!popup_color_) return;

    fill(popup_x_ + 2, popup_y_ + 3, popup_w_, popup_h_, rgba(0, 0, 0, 90));
    fill(popup_x_, popup_y_, popup_w_, popup_h_, theme::kPanelBgSoft);
    stroke(popup_x_, popup_y_, popup_w_, popup_h_, theme::kPanelBorder);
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
                stroke(cx - 1, cy - 1, kPaletteCell + 2, kPaletteCell + 2, rgba(255, 255, 255, 235));
                if (mouse_pressed_ && !popup_just_opened_) {
                    *popup_color_ = cell;
                    open_id_ = 0;
                    popup_kind_ = PopupKind::None;
                }
            }
        }
    }

    if (picked_col >= 0) {
        int cx = popup_x_ + kPaletteMargin + picked_col * (kPaletteCell + 1);
        int cy = popup_y_ + kPaletteMargin + picked_row * (kPaletteCell + 1);
        stroke(cx - 1, cy - 1, kPaletteCell + 2, kPaletteCell + 2, rgba(255, 216, 120, 240));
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
    stroke(x, y, w, h, active ? rgba(255, 255, 255, 255) : rgba(20, 24, 30, 200));
    if (active) stroke(x - 1, y - 1, w + 2, h + 2, theme::kAccent);
    if (inside) {
        setCursorHand(true);
        return press_;
    }
    return false;
}

}  // namespace editor
}  // namespace cec
