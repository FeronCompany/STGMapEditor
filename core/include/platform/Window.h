#pragma once

#include <string>

#include "Export.h"

namespace cec {
namespace core {

struct MouseState {
    int x = 0;
    int y = 0;
    int delta_x = 0;
    int delta_y = 0;
    int wheel = 0;
    bool left = false;
    bool right = false;
    bool middle = false;
    bool left_pressed = false;
    bool left_released = false;
    bool right_pressed = false;
    bool right_released = false;
    bool double_click = false;
};

struct InputState {
    MouseState mouse;
    bool key_down[256] = {};
    bool key_pressed[256] = {};
    // 按键自动重复（按住时系统重复发送的 WM_KEYDOWN），用于文本编辑的光标连续移动与连续删除。
    bool key_repeat[256] = {};
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    bool quit = false;
    float delta_time = 0.016f;
    bool surface_changed = false;
    // 本帧滚轮是否已被 UI 更新阶段消费，供视口相机避免重复响应。
    bool wheel_consumed = false;
    // 当前是否处于 UI 绘制帧（与输入帧分离）；绘制帧只绘制，不处理新的原始输入。
    bool ui_draw_phase = false;

    // 本帧输入的可见字符（WM_CHAR，UTF-8 编码），供文本框使用；不包含退格/回车等控制键
    // （它们走 key_pressed[VK_BACK] / key_pressed[VK_RETURN]）。
    char text[64] = {};
    int text_count = 0;

    // 当前文本编辑光标的客户区位置，由 UI 每帧写入，供输入法定位组合/候选窗口。
    bool ime_active = false;
    int ime_x = 0;
    int ime_y = 0;
    int ime_height = 0;
    // 输入法当前组合字符串（UTF-8），用于在输入框内实时预览拼音/候选组合。
    char ime_composition[128] = {};
    int ime_composition_len = 0;
};

// 标准鼠标指针形状（由窗口在 WM_SETCURSOR 时应用）。
enum class CursorKind { Arrow = 0, Hand, SizeWE, SizeNS, SizeNWSE, SizeNESW, SizeAll };

// 将 UTF-8 文本写入 Windows 剪贴板（CF_UNICODETEXT），供文本框复制快捷键使用。
CEC_CORE_API bool setClipboardTextUtf8(const std::string& text);
// 从 Windows 剪贴板读取 UTF-8 文本（CF_UNICODETEXT），供文本框粘贴快捷键使用。
CEC_CORE_API bool getClipboardTextUtf8(std::string* out_text);

// Thin Win32 window with a 32bpp top-down DIB surface (also used as the GDI overlay target).
class CEC_CORE_API Win32Window {
public:
    int init(const char* title_utf8, int width, int height, void* shared_device = nullptr,
             bool show_window = true);
    int destroy();
    // 显示窗口，可按保存的窗口状态直接最大化显示。
    void show(bool maximized = false);

    // own_messages_only 为 true 时只取本窗口消息，避免多窗口共用线程队列时互相抢走输入。
    bool pump(InputState* io, bool own_messages_only = false);
    // 显示并把窗口激活到前台，供独立游玩窗体获取键鼠输入。
    void activate();
    // direct 表示场景已画到本窗口后台；capture 仅在需要截图时回读合成后的窗口。
    bool present(bool direct = false, bool capture = false);
    // 设置当前鼠标指针形状；鼠标位于窗口内时立即生效。
    void setCursorKind(CursorKind kind);
    // 鼠标捕获：隐藏并锁定到窗口内，用于第一人称鼠标视角；释放后恢复系统指针。
    void setMouseCaptured(bool captured);
    bool mouseCaptured() const { return mouse_captured_; }
    // 将鼠标移到窗口客户区中心。
    void centerMouse();
    // 窗口是否为当前前台窗口。
    bool isForeground() const;
    // 垂直同步开关：开启时上屏与桌面合成器对齐。
    void setUiOverlay(void* renderer) { ui_overlay_ = renderer; }
    void* d3dDevice() const { return d3d_device_; }
    void* d3dContext() const { return d3d_context_; }
    void* backbufferView() const { return backbuffer_rtv_; }

    void setVSync(bool enabled) { vsync_ = enabled; }
    bool vsync() const { return vsync_; }

    unsigned char* surface() const { return pixels_; }
    void* deviceContext() const { return mem_dc_; }
    void* handle() const { return hwnd_; }

    int width() const { return width_; }
    int height() const { return height_; }

    void setTitle(const char* title_utf8);

private:
    void createSurface(int width, int height, void* shared_device = nullptr);
    void destroySurface();

    // 每个窗口持有单独的交换链，可以共享同一个设备。
    bool initPresent(void* shared_device);
    void resizePresent(int width, int height);
    void destroyPresent();
    bool presentFrameDxgi(bool direct, bool capture);
    void* d3d_device_ = nullptr;
    void* d3d_context_ = nullptr;
    void* swap_chain_ = nullptr;
    void* upload_texture_ = nullptr;
    bool dxgi_ok_ = false;
    void* backbuffer_rtv_ = nullptr;
    void* ui_overlay_ = nullptr;

    void* hwnd_ = nullptr;
    void* mem_dc_ = nullptr;
    void* bitmap_ = nullptr;
    unsigned char* pixels_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    bool quit_ = false;
    bool closed_ = false;
    bool ime_anchor_valid_ = false;
    int ime_anchor_x_ = 0;
    int ime_anchor_y_ = 0;
    int ime_anchor_height_ = 0;
    bool vsync_ = true;
    bool mouse_captured_ = false;
    int refresh_hz_ = 60;
    double last_present_s_ = 0.0;
    long long last_time_ = 0;
};

}  // namespace core
}  // namespace cec
