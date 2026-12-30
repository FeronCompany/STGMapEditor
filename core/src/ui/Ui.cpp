#include "ui/Ui.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <string>

#include "diagnostics/Log.h"
#include "ui/UiRenderer.h"

namespace cec {
namespace core {

namespace detail_ui {

// Ui 的颜色是 (r,g,b,a)，GPU 批渲染用 0xAARRGGBB
inline unsigned int toArgb(Rgba c) {
    return (static_cast<unsigned int>(c.a) << 24) | (static_cast<unsigned int>(c.r) << 16) |
           (static_cast<unsigned int>(c.g) << 8) | static_cast<unsigned int>(c.b);
}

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

const UiStyle& Ui::style() const { return style_ ? *style_ : default_style_; }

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

void Ui::beginInputFrame(unsigned char* pixels, int width, int height, InputState& input,
                         void* device_context) {
    if (device_context_ != device_context) {
        // 窗口重建过表面（缩放 / DPI 变化），旧 HDC 已失效，字体对象本身可以继续复用。
        device_context_ = device_context;
    }
    input_state_ = &input;
    input_enabled_ = true;
    draw_enabled_ = false;
    frame_delta_time_ = std::max(0.0f, input.delta_time);
    clip_active_ = false;
    clip_x_ = clip_y_ = clip_w_ = clip_h_ = 0;
    clip_stack_.clear();
    input.ime_active = false;
    input.ime_x = 0;
    input.ime_y = 0;
    input.ime_height = 0;
    pixels_ = pixels;
    width_ = width;
    height_ = height;
    mouse_ = input.mouse;
    mouse_down_ = input.mouse.left;
    mouse_pressed_ = input.mouse.left_pressed;
    mouse_released_ = input.mouse.left_released;
    press_ = mouse_pressed_ && !popupContains(mouse_.x, mouse_.y);
    over_ui_ = false;
    cursor_hand_ = false;
    cursor_shape_ = UiCursor::Arrow;

    HDC dc = static_cast<HDC>(device_context_);
    if (dc) SetBkMode(dc, TRANSPARENT);

    // 本帧键盘输入（供数值输入框消费）
    typed_count_ = input.text_count;
    for (int i = 0; i < typed_count_ && i < static_cast<int>(sizeof(typed_) - 1); ++i) typed_[i] = input.text[i];
    // 退格/Delete 使用 UI 侧短延迟快速连发：按下立即生效，按住约 0.16s 后即以 30ms 间隔连续删除，
    // 避免依赖系统约 500ms 的首次重复延迟导致删除响应慢。
    const float dt = std::max(0.001f, input.delta_time);
    auto repeatEditKey = [&](int vk, float* timer) -> bool {
        if (input.key_pressed[vk]) {
            *timer = 0.16f;
            return true;
        }
        if (!input.key_down[vk]) {
            *timer = 0.0f;
            return false;
        }
        *timer -= dt;
        bool fire = false;
        while (*timer <= 0.0f) {
            fire = true;
            *timer += 0.03f;
        }
        return fire;
    };
    key_backspace_ = repeatEditKey(VK_BACK, &key_backspace_repeat_timer_);
    key_delete_ = repeatEditKey(VK_DELETE, &key_delete_repeat_timer_);
    key_left_ = input.key_pressed[VK_LEFT] || input.key_repeat[VK_LEFT];
    key_right_ = input.key_pressed[VK_RIGHT] || input.key_repeat[VK_RIGHT];
    key_home_ = input.key_pressed[VK_HOME] || input.key_repeat[VK_HOME];
    key_end_ = input.key_pressed[VK_END] || input.key_repeat[VK_END];
    key_return_ = input.key_pressed[VK_RETURN];
    key_escape_ = input.key_pressed[VK_ESCAPE];
    key_copy_ = input.ctrl && input.key_pressed['C'];
    key_paste_ = input.ctrl && input.key_pressed['V'];
    key_select_all_ = input.ctrl && input.key_pressed['A'];
    pending_focus_id_ = 0;
}

void Ui::beginFrame(unsigned char* pixels, int width, int height, InputState& input, void* device_context) {
    beginInputFrame(pixels, width, height, input, device_context);
    beginDrawPass();
}

void Ui::beginDrawPass() {
    if (!input_state_) return;
    draw_enabled_ = true;
    input_enabled_ = false;
    clip_active_ = false;
    clip_x_ = clip_y_ = clip_w_ = clip_h_ = 0;
    clip_stack_.clear();
    over_ui_ = false;
    cursor_hand_ = false;
    cursor_shape_ = UiCursor::Arrow;
    blocked_.clear();
    if (!draw_input_saved_) {
        saved_draw_input_ = *input_state_;
        draw_input_saved_ = true;
        input_state_->ui_draw_phase = true;
        input_state_->mouse.delta_x = 0;
        input_state_->mouse.delta_y = 0;
        input_state_->mouse.wheel = 0;
        input_state_->mouse.left_pressed = false;
        input_state_->mouse.left_released = false;
        input_state_->mouse.right_pressed = false;
        input_state_->mouse.right_released = false;
        input_state_->mouse.double_click = false;
        std::memset(input_state_->key_pressed, 0, sizeof(input_state_->key_pressed));
        std::memset(input_state_->key_repeat, 0, sizeof(input_state_->key_repeat));
        input_state_->text_count = 0;
        input_state_->text[0] = 0;
    }
    mouse_ = input_state_->mouse;
    mouse_.double_click = false;
    mouse_.wheel = 0;
    mouse_down_ = input_state_->mouse.left;
    mouse_pressed_ = false;
    mouse_released_ = false;
    press_ = false;
    typed_count_ = 0;
    key_backspace_ = false;
    key_delete_ = false;
    key_left_ = false;
    key_right_ = false;
    key_home_ = false;
    key_end_ = false;
    key_return_ = false;
    key_escape_ = false;
    key_copy_ = false;
    key_paste_ = false;
    key_select_all_ = false;
    if (gpu_) gpu_->begin(width_, height_);
}

void Ui::setImeAnchor(int caret_x, int caret_y, int caret_height) {
    if (!input_state_) return;
    input_state_->ime_active = true;
    input_state_->ime_x = caret_x;
    input_state_->ime_y = caret_y;
    input_state_->ime_height = caret_height;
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
    saved_key_copy_ = key_copy_;
    saved_key_paste_ = key_paste_;
    saved_key_select_all_ = key_select_all_;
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
    key_copy_ = false;
    key_paste_ = false;
    key_select_all_ = false;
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
    key_copy_ = saved_key_copy_;
    key_paste_ = saved_key_paste_;
    key_select_all_ = saved_key_select_all_;
}

void Ui::endFrame() {
    if (!mouse_down_) active_id_ = 0;
    if (pending_focus_id_ != 0) {
        edit_id_ = pending_focus_id_;
        edit_fresh_ = pending_fresh_;
        std::memcpy(edit_text_, pending_text_, sizeof(edit_text_));
        edit_len_ = pending_len_;
        edit_cursor_ = std::clamp(pending_cursor_, 0, edit_len_);
        edit_selection_anchor_ = std::clamp(pending_anchor_, 0, edit_len_);
        edit_dragging_ = pending_dragging_;
        pending_focus_id_ = 0;
    }
    if (draw_input_saved_ && input_state_) {
        *input_state_ = saved_draw_input_;
        input_state_->ui_draw_phase = false;
        draw_input_saved_ = false;
    }
    draw_enabled_ = true;
    input_enabled_ = true;
}

void Ui::blockRect(int x, int y, int w, int h) {
    if (clip_active_) {
        const int x0 = std::max(x, clip_x_);
        const int y0 = std::max(y, clip_y_);
        const int x1 = std::min(x + w, clip_x_ + clip_w_);
        const int y1 = std::min(y + h, clip_y_ + clip_h_);
        x = x0;
        y = y0;
        w = std::max(0, x1 - x0);
        h = std::max(0, y1 - y0);
    }
    if (w <= 0 || h <= 0) return;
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

void Ui::setClipRect(int x, int y, int w, int h) {
    clip_active_ = w > 0 && h > 0;
    clip_x_ = x;
    clip_y_ = y;
    clip_w_ = std::max(0, w);
    clip_h_ = std::max(0, h);
    if (gpu_) gpu_->setClipRect(x, y, w, h);
}

void Ui::clearClipRect() {
    clip_active_ = false;
    clip_x_ = clip_y_ = clip_w_ = clip_h_ = 0;
    if (gpu_) gpu_->clearClipRect();
}

void Ui::pushClipRect(int x, int y, int w, int h) {
    ClipState saved;
    saved.active = clip_active_;
    saved.x = clip_x_;
    saved.y = clip_y_;
    saved.w = clip_w_;
    saved.h = clip_h_;
    clip_stack_.push_back(saved);
    if (clip_active_) {
        const int x0 = std::max(clip_x_, x);
        const int y0 = std::max(clip_y_, y);
        const int x1 = std::min(clip_x_ + clip_w_, x + w);
        const int y1 = std::min(clip_y_ + clip_h_, y + h);
        clip_active_ = true;
        clip_x_ = x0;
        clip_y_ = y0;
        clip_w_ = std::max(0, x1 - x0);
        clip_h_ = std::max(0, y1 - y0);
        if (gpu_) gpu_->setClipRect(clip_x_, clip_y_, clip_w_, clip_h_);
    } else {
        setClipRect(x, y, w, h);
    }
}

void Ui::popClipRect() {
    if (clip_stack_.empty()) return;
    const ClipState saved = clip_stack_.back();
    clip_stack_.pop_back();
    if (saved.active) {
        setClipRect(saved.x, saved.y, saved.w, saved.h);
    } else {
        clearClipRect();
    }
}

bool Ui::mouseOver(int x, int y, int w, int h) const {
    if (mouse_.x < x || mouse_.y < y || mouse_.x >= x + w || mouse_.y >= y + h) return false;
    if (!clip_active_) return true;
    return mouse_.x >= clip_x_ && mouse_.y >= clip_y_ && mouse_.x < clip_x_ + clip_w_ &&
           mouse_.y < clip_y_ + clip_h_;
}

void Ui::blendPixel(int x, int y, Rgba color) {
    if (!pixels_ || x < 0 || y < 0 || x >= width_ || y >= height_) return;
    if (clip_active_ && (x < clip_x_ || y < clip_y_ || x >= clip_x_ + clip_w_ || y >= clip_y_ + clip_h_)) return;
    unsigned char* px = pixels_ + (static_cast<size_t>(y) * width_ + x) * 4;
    const int alpha = color.a;
    px[0] = blendChannel(px[0], color.b, static_cast<unsigned char>(alpha));
    px[1] = blendChannel(px[1], color.g, static_cast<unsigned char>(alpha));
    px[2] = blendChannel(px[2], color.r, static_cast<unsigned char>(alpha));
    px[3] = 255;
}

void Ui::fill(int x, int y, int w, int h, Rgba color) {
    if (!draw_enabled_) return;
    if (gpu_) {
        gpu_->fillRect(static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h),
                       toArgb(color));
        blockRect(x, y, w, h);
        return;
    }
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min(width_, x + w);
    int y1 = std::min(height_, y + h);
    if (clip_active_) {
        x0 = std::max(x0, clip_x_);
        y0 = std::max(y0, clip_y_);
        x1 = std::min(x1, clip_x_ + clip_w_);
        y1 = std::min(y1, clip_y_ + clip_h_);
    }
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

void Ui::drawImage(int image_id, int x, int y, int w, int h, const unsigned char* bgra, int src_w, int src_h,
                   unsigned int version) {
    if (!draw_enabled_) return;
    if (!bgra || src_w <= 0 || src_h <= 0 || w <= 0 || h <= 0) return;
    ImageCache& cache = images_[image_id];
    if (cache.version != version || cache.width != src_w || cache.height != src_h || cache.pixels.empty()) {
        cache.version = version;
        cache.width = src_w;
        cache.height = src_h;
        cache.pixels.assign(bgra, bgra + static_cast<size_t>(src_w) * static_cast<size_t>(src_h) * 4u);
        cache.uploaded = false;
    }
    if (gpu_) {
        if (!cache.uploaded) {
            cache.uploaded = gpu_->uploadImage(image_id, cache.width, cache.height, cache.pixels.data());
        }
        if (cache.uploaded) {
            gpu_->drawImage(image_id, static_cast<float>(x), static_cast<float>(y), static_cast<float>(w),
                            static_cast<float>(h));
        }
        return;
    }
    if (!pixels_) return;
    for (int dy = 0; dy < h; ++dy) {
        const int py = y + dy;
        if (py < 0 || py >= height_) continue;
        if (clip_active_ && (py < clip_y_ || py >= clip_y_ + clip_h_)) continue;
        const int sy = (dy * cache.height) / h;
        const unsigned char* src_row =
            cache.pixels.data() + static_cast<size_t>(sy) * static_cast<size_t>(cache.width) * 4u;
        for (int dx = 0; dx < w; ++dx) {
            const int px = x + dx;
            if (px < 0 || px >= width_) continue;
            if (clip_active_ && (px < clip_x_ || px >= clip_x_ + clip_w_)) continue;
            const int sx = (dx * cache.width) / w;
            const unsigned char* sp = src_row + static_cast<size_t>(sx) * 4u;
            if (sp[3] == 0) continue;
            if (sp[3] == 255) {
                unsigned char* dst = pixels_ + (static_cast<size_t>(py) * width_ + px) * 4;
                dst[0] = sp[0];
                dst[1] = sp[1];
                dst[2] = sp[2];
                dst[3] = 255;
            } else {
                blendPixel(px, py, rgba(sp[2], sp[1], sp[0], sp[3]));
            }
        }
    }
}

void Ui::stroke(int x, int y, int w, int h, Rgba color) {
    if (!draw_enabled_) return;
    fill(x, y, w, 1, color);
    fill(x, y + h - 1, w, 1, color);
    fill(x, y, 1, h, color);
    fill(x + w - 1, y, 1, h, color);
}

void Ui::line(int x0, int y0, int x1, int y1, Rgba color) {
    if (!draw_enabled_) return;
    if (gpu_) {
        gpu_->line(static_cast<float>(x0) + 0.5f, static_cast<float>(y0) + 0.5f, static_cast<float>(x1) + 0.5f,
                   static_cast<float>(y1) + 0.5f, toArgb(color));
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
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void Ui::circle(int cx, int cy, int radius, Rgba color, int segments) {
    if (!draw_enabled_) return;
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

void Ui::roundedRect(int x, int y, int w, int h, int radius, Rgba color) {
    if (!draw_enabled_) return;
    if (w <= 0 || h <= 0) return;
    radius = std::min(radius, std::min(w, h) / 2);
    for (int row = 0; row < h; ++row) {
        float inset = 0.0f;
        if (row < radius) {
            const float dy = static_cast<float>(radius - row) - 0.5f;
            inset = static_cast<float>(radius) -
                    std::sqrt(std::max(0.0f, static_cast<float>(radius * radius) - dy * dy));
        } else if (row >= h - radius) {
            const float dy = static_cast<float>(row - (h - radius)) + 0.5f;
            inset = static_cast<float>(radius) -
                    std::sqrt(std::max(0.0f, static_cast<float>(radius * radius) - dy * dy));
        }
        const int left = static_cast<int>(std::lround(inset));
        fill(x + left, y + row, w - left * 2, 1, color);
    }
}

void Ui::disk(int cx, int cy, int radius, Rgba color) {
    if (!draw_enabled_) return;
    for (int dy = -radius; dy <= radius; ++dy) {
        const int half = static_cast<int>(std::sqrt(static_cast<float>(radius * radius - dy * dy)));
        fill(cx - half, cy + dy, half * 2 + 1, 1, color);
    }
}

void Ui::lineThick(float ax, float ay, float bx, float by, Rgba color, int thickness) {
    if (!draw_enabled_) return;
    const int half = thickness / 2;
    for (int oy = -half; oy <= half; ++oy) {
        for (int ox = -half; ox <= half; ++ox) {
            if (ox * ox + oy * oy > half * half + 1) continue;
            line(static_cast<int>(ax) + ox, static_cast<int>(ay) + oy, static_cast<int>(bx) + ox,
                 static_cast<int>(by) + oy, color);
        }
    }
}

void Ui::panel(int x, int y, int w, int h) {
    fill(x, y, w, h, style().panel_bg);
    stroke(x, y, w, h, style().panel_border);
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
    if (!draw_enabled_) return;
    if (gpu_) {
        if (utf8) gpu_->text(static_cast<float>(x), static_cast<float>(y), std::string(utf8), toArgb(color), size, bold,
                             max_width);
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

    int saved_dc = 0;
    if (clip_active_) {
        saved_dc = SaveDC(dc);
        IntersectClipRect(dc, clip_x_, clip_y_, clip_x_ + clip_w_, clip_y_ + clip_h_);
    }
    SetTextColor(dc, RGB(color.r, color.g, color.b));
    TextOutW(dc, x, y, wide.c_str(), static_cast<int>(wide.size()));
    if (saved_dc) RestoreDC(dc, saved_dc);
}

void Ui::marqueeText(int id, int x, int y, const char* utf8, Rgba color, int size, bool bold, int max_width,
                     bool hovered) {
    if (!draw_enabled_) return;
    if (!utf8 || !*utf8) return;
    const int text_w = textWidth(utf8, size, bold);
    const bool overflow = max_width > 0 && text_w > max_width;
    if (!overflow || !hovered) {
        if (marquee_id_ == id) {
            marquee_id_ = 0;
            marquee_time_ = 0.0f;
        }
        text(x, y, utf8, color, size, bold, max_width > 0 ? max_width : 4096);
        return;
    }
    if (marquee_id_ != id) {
        marquee_id_ = id;
        marquee_time_ = 0.0f;
    } else {
        marquee_time_ += frame_delta_time_;
    }
    constexpr float kSpeed = 36.0f;
    constexpr float kStartPause = 0.6f;
    constexpr float kEndPause = 0.8f;
    const float scroll_duration = static_cast<float>(text_w - max_width) / kSpeed;
    const float cycle = kStartPause + scroll_duration + kEndPause;
    const float t = cycle > 0.0f ? std::fmod(marquee_time_, cycle) : 0.0f;
    float offset = 0.0f;
    if (t > kStartPause) {
        offset = std::min(static_cast<float>(text_w - max_width), (t - kStartPause) * kSpeed);
    }
    const bool had_clip = clip_active_;
    const int old_x = clip_x_;
    const int old_y = clip_y_;
    const int old_w = clip_w_;
    const int old_h = clip_h_;
    setClipRect(x, y - 2, max_width, size + 8);
    text(static_cast<int>(std::lround(static_cast<float>(x) - offset)), y, utf8, color, size, bold, 0);
    if (had_clip) {
        setClipRect(old_x, old_y, old_w, old_h);
    } else {
        clearClipRect();
    }
}

void Ui::header(int x, int y, int w, const char* utf8) {
    if (!draw_enabled_) return;
    text(x, y, utf8, style().text_dim, 12, true, w);
}

}  // namespace core
}  // namespace cec
