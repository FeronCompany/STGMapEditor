#pragma once

#include <map>
#include <string>
#include <vector>

#include "cec/core/Math.h"
#include "cec/core/Window.h"

namespace cec {
namespace core {
class UiRenderer;
}  // namespace core

namespace editor {

struct Rgba {
    unsigned char r = 255;
    unsigned char g = 255;
    unsigned char b = 255;
    unsigned char a = 255;
};

inline Rgba rgba(unsigned char r, unsigned char g, unsigned char b, unsigned char a = 255) { return Rgba{r, g, b, a}; }
inline Rgba toRgba(const core::Vec3& c, unsigned char a = 255) {
    return rgba(static_cast<unsigned char>(core::clampf(c.x, 0.0f, 1.0f) * 255.0f + 0.5f),
                static_cast<unsigned char>(core::clampf(c.y, 0.0f, 1.0f) * 255.0f + 0.5f),
                static_cast<unsigned char>(core::clampf(c.z, 0.0f, 1.0f) * 255.0f + 0.5f), a);
}

namespace theme {
// 面板底色用不透明色：填充走「直接写字节」的快路径（不透明时省掉整条混合循环），
// 面板本来就不需要透出后面的内容，每帧能省下 1~2 ms。
const Rgba kPanelBg = rgba(20, 24, 30, 255);
const Rgba kPanelBgSoft = rgba(28, 34, 42, 255);
const Rgba kPanelBorder = rgba(64, 74, 88, 255);
const Rgba kText = rgba(222, 228, 236, 255);
const Rgba kTextDim = rgba(140, 150, 164, 255);
const Rgba kTextFaint = rgba(100, 110, 124, 255);
const Rgba kAccent = rgba(84, 164, 255, 255);
const Rgba kAccentSoft = rgba(84, 164, 255, 90);
const Rgba kButton = rgba(40, 47, 57, 255);
const Rgba kButtonHover = rgba(56, 65, 78, 255);
const Rgba kButtonActive = rgba(58, 106, 172, 255);
const Rgba kWarning = rgba(240, 178, 74, 255);
}  // namespace theme

// Minimal immediate mode UI drawn straight into the 32bpp BGRA window surface (GDI for text).
class Ui {
public:
    int init();
    int destroy();

    // device_context 必须每帧传入：窗口尺寸变化（含 DPI 缩放）时窗口会重建 DIB 与 HDC，
    // 缓存旧 HDC 会让 GDI 文本全部静默失效（只剩面板底色，看不到任何文字）。
    void beginFrame(unsigned char* pixels, int width, int height, const core::InputState& input,
                    void* device_context);
    void endFrame();

    void blockRect(int x, int y, int w, int h);
    bool isOverUi(int x, int y) const;

    void fill(int x, int y, int w, int h, Rgba color);
    void stroke(int x, int y, int w, int h, Rgba color);
    void line(int x0, int y0, int x1, int y1, Rgba color);
    void circle(int cx, int cy, int radius, Rgba color, int segments = 48);
    void panel(int x, int y, int w, int h);
    void text(int x, int y, const char* utf8, Rgba color, int size = 14, bool bold = false, int max_width = 4096);
    int textWidth(const char* utf8, int size = 14, bool bold = false);
    void header(int x, int y, int w, const char* utf8);

    bool button(int id, int x, int y, int w, int h, const char* label, bool active = false);
    bool slider(int id, int x, int y, int w, int h, const char* label, float* value, float lo, float hi,
                const char* suffix = "");
    bool checkbox(int id, int x, int y, int w, const char* label, bool* value);
    bool colorSwatch(int id, int x, int y, int w, int h, core::Vec3* color, bool active = false);

    // 下拉框：点击展开浮层，选择结果写回 selected（下一帧生效）。浮层由 drawPopups() 在帧尾绘制。
    void dropdown(int id, int x, int y, int w, int h, const char* const* items, int count, int* selected);
    // 取色器：点击展开调色盘浮层（12 色相 × 4 明度 + 灰阶），点色块直接写回 color。
    void colorPicker(int id, int x, int y, int w, int h, core::Vec3* color);
    // 数值输入框：点击进入编辑，可输入数字/小数点/负号，回车或点别处提交、Esc 取消。
    bool numberField(int id, int x, int y, int w, float* value, float lo, float hi, const char* suffix = "");
    bool isEditingText() const { return edit_id_ != 0; }

    // 设置 GPU UI 后端，传 nullptr 退回 GDI 绘制。
    void setGpuRenderer(core::UiRenderer* renderer) { gpu_ = renderer; }
    bool usingGpu() const { return gpu_ != nullptr; }
    void drawPopups();
    bool popupOpen() const { return open_id_ != 0; }
    bool popupContains(int x, int y) const;

    void setCursorHand(bool hand) { cursor_hand_ = hand; }
    bool wantsHandCursor() const { return cursor_hand_; }

private:
    void blendPixel(int x, int y, Rgba color);
    void* fontFor(int size, bool bold);
    void releaseFonts();

    void* device_context_ = nullptr;
    unsigned char* pixels_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    core::MouseState mouse_;
    bool mouse_down_ = false;
    bool mouse_pressed_ = false;
    bool mouse_released_ = false;
    // 有效按下：浮层（下拉框/调色盘）展开且光标在浮层内时为 false，
    // 否则同一次点击会既选中浮层条目、又点到浮层下方被遮挡的控件。
    bool press_ = false;
    int hot_id_ = 0;
    int active_id_ = 0;
    bool over_ui_ = false;
    bool cursor_hand_ = false;
    std::vector<int> blocked_;
    std::map<int, void*> fonts_;

    // 浮层（下拉框 / 调色盘）状态
    enum class PopupKind { None, List, Palette };
    int open_id_ = 0;
    PopupKind popup_kind_ = PopupKind::None;
    int popup_x_ = 0;
    int popup_y_ = 0;
    int popup_w_ = 0;
    int popup_h_ = 0;
    int popup_item_h_ = 22;
    const char* const* popup_items_ = nullptr;
    int popup_count_ = 0;
    int* popup_selected_ = nullptr;
    core::Vec3* popup_color_ = nullptr;
    bool popup_just_opened_ = false;

    void openPopup(int id, PopupKind kind, int x, int y, int w, int h);
    void drawPalettePopup();

    // 文本编辑状态（数值输入框）
    core::UiRenderer* gpu_ = nullptr;
    int edit_id_ = 0;
    char edit_text_[32] = {};
    int edit_len_ = 0;
    bool edit_fresh_ = false;  // 刚点开：第一次输入直接覆盖原值，省得手动清空
    char typed_[32] = {};
    int typed_count_ = 0;
    bool key_backspace_ = false;
    bool key_return_ = false;
    bool key_escape_ = false;
};

}  // namespace editor
}  // namespace cec
