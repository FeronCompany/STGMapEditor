#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "platform/Window.h"
#include "ui/UiStyle.h"

namespace cec {
namespace core {

class UiRenderer;

// 鼠标指针形状请求：由 EditorApp 映射为系统光标（裁剪框方向提示等）。
enum class UiCursor { Arrow = 0, Hand, SizeWE, SizeNS, SizeNWSE, SizeNESW, SizeAll };

// 菜单一级子菜单数据：items/count 由使用方持有且地址稳定。
struct MenuSubmenu {
    const char* const* items = nullptr;
    int count = 0;
};

// 轻量立即模式 UI 工具集：直接写入 BGRA 表面（文字走 GDI），可选 GPU 批渲染后端。
class CEC_CORE_API Ui {
public:
    int init();
    int destroy();

    // 开始一帧 UI 绘制；device_context 为当前窗口的设备上下文。
    void beginFrame(unsigned char* pixels, int width, int height, InputState& input,
                    void* device_context);
    // 输入帧：建立本帧输入状态并允许控件处理命中/键盘，但所有绘制调用不写像素。
    void beginInputFrame(unsigned char* pixels, int width, int height, InputState& input,
                         void* device_context);
    // 绘制帧：禁用原始输入处理，仅保留鼠标位置供悬停绘制，并开始 GPU UI 批处理。
    void beginDrawPass();
    void endFrame();
    bool isInputPhase() const { return input_enabled_; }
    bool isDrawPhase() const { return draw_enabled_; }

    // 当前帧 UI 表面尺寸（像素），供 core 内的通用面板/对话框做居中布局。
    int screenWidth() const { return width_; }
    int screenHeight() const { return height_; }
    // 当前帧鼠标状态：输入帧为原始输入，绘制帧为净化后的悬停位置（不含按下/滚轮）。
    const MouseState& mouseState() const { return mouse_; }

    // 注入当前样式；传 nullptr 使用内置默认样式。
    void setStyle(const UiStyle* style) { style_ = style; }
    const UiStyle& style() const;

    void blockRect(int x, int y, int w, int h);
    bool isOverUi(int x, int y) const;

    // 当前裁剪矩形（屏幕像素坐标）；同时约束绘制与控件命中。
    void setClipRect(int x, int y, int w, int h);
    void clearClipRect();
    // 压入和弹出绘制、命中共用的裁剪矩形；嵌套裁剪自动取交集。
    void pushClipRect(int x, int y, int w, int h);
    void popClipRect();
    // 判断鼠标是否位于矩形内且未被当前裁剪区域裁掉。
    bool mouseOver(int x, int y, int w, int h) const;

    void fill(int x, int y, int w, int h, Rgba color);
    void stroke(int x, int y, int w, int h, Rgba color);
    void line(int x0, int y0, int x1, int y1, Rgba color);
    void circle(int cx, int cy, int radius, Rgba color, int segments = 48);
    // 圆角矩形填充。
    void roundedRect(int x, int y, int w, int h, int radius, Rgba color);
    // 实心圆盘（逐行扫描填充）。
    void disk(int cx, int cy, int radius, Rgba color);
    // 粗线段（按圆盘偏移绘制多条 1px 线）。
    void lineThick(float ax, float ay, float bx, float by, Rgba color, int thickness);
    void panel(int x, int y, int w, int h);
    void text(int x, int y, const char* utf8, Rgba color, int size = 14, bool bold = false, int max_width = 4096);
    int textWidth(const char* utf8, int size = 14, bool bold = false);
    // 单行文本：超出 max_width 时以省略号截断；hovered 时在文本单元内水平循环滚动显示完整文本。
    void marqueeText(int id, int x, int y, const char* utf8, Rgba color, int size = 14, bool bold = false,
                     int max_width = 4096, bool hovered = false);
    void header(int x, int y, int w, const char* utf8);

    // 自定义按钮配色（用于删除确认等需要区分语义颜色的按钮）。
    struct ButtonColors {
        Rgba background{};
        Rgba hover{};
        Rgba pressed{};
        Rgba border{};
        Rgba text{};
    };
    bool button(int id, int x, int y, int w, int h, const char* label, bool active = false);
    bool button(int id, int x, int y, int w, int h, const char* label, bool active, const ButtonColors* colors);
    // 带可用状态的按钮：enabled=false 时绘制为置灰状态且不响应点击。
    bool buttonEnabled(int id, int x, int y, int w, int h, const char* label, bool active, const ButtonColors* colors,
                       bool enabled);
    // 带实心三角箭头的图标按钮；point_left 为 true 时箭头朝左。
    bool arrowButton(int id, int x, int y, int w, int h, bool point_left);
    // 标签页按钮；active 表示当前激活页签。
    bool tab(int id, int x, int y, int w, int h, const char* label, bool active = false);
    // 可关闭的 docker 页签；返回值表示页签被点击，closed 置 true 表示点击了关闭按钮。
    bool dockTab(int id, int x, int y, int w, int h, const char* label, bool active, bool* closed);
    // 带水平裁剪矩形的 docker 页签：超出 [clip_x, clip_x + clip_w) 的部分不绘制也不响应点击，
    // 用于可左右卷动的页签栏。
    bool dockTabClipped(int id, int x, int y, int w, int h, const char* label, bool active, bool* closed, int clip_x,
                        int clip_w);
    // 顶部菜单按钮；items 为菜单项，checked 为勾选状态（可空），返回本帧被点击的条目下标（无则 -1）。
    // submenus 为可空的一级子菜单数组（长度与 items 相同），点击子项时 out_sub_item 写入子项下标。
    // keep_open_on_select 为 true 时，选择条目后菜单保持展开，由外部点击或再次点击菜单按钮关闭。
    int menu(int id, int x, int y, int w, int h, const char* label, const char* const* items, const bool* checked,
             int count, const MenuSubmenu* submenus = nullptr, int* out_sub_item = nullptr,
             bool keep_open_on_select = false);
    // 垂直列表行；active 表示当前选中项。
    bool listRow(int id, int x, int y, int w, int h, const char* label, bool active = false);
    // 滑条；log_scale 为 true 时按指数曲线映射（越靠右增量越大，要求 lo > 0 且 hi > lo）；
    // number_field_width 控制右上角数值输入框的宽度，便于紧凑排列多个滑条。
    bool slider(int id, int x, int y, int w, int h, const char* label, float* value, float lo, float hi,
                const char* suffix = "", bool log_scale = false, int number_field_width = 66);
    bool checkbox(int id, int x, int y, int w, const char* label, bool* value);
    bool colorSwatch(int id, int x, int y, int w, int h, Vec3* color, bool active = false);

    // 下拉框；选择结果写回 selected。
    void dropdown(int id, int x, int y, int w, int h, const char* const* items, int count, int* selected);
    // 带搜索框的下拉列表：展开后顶部可输入关键字实时过滤 items，选择结果写回 selected（原始下标）。
    // on_preview 非空时每项右侧显示无边框试听图标，点击图标以原始下标回调且不选中、不关闭；关闭列表时以 -1 回调。
    // display_items 为列表项主文本（如音频名），item_details 为列表项右侧次要文本（如类型与时长）；缺省时主文本取 items。
    void searchableDropdown(int id, int x, int y, int w, int h, const char* label,
                            const std::vector<std::string>& items, int* selected, std::string* search,
                            const char* placeholder = "",
                            const std::function<void(int)>& on_preview = {},
                            const std::vector<std::string>& display_items = {},
                            const std::vector<std::string>& item_details = {});
    // 取色器；颜色写回 color，选色后的下一帧返回 true。
    bool colorPicker(int id, int x, int y, int w, int h, Vec3* color);
    // 直接在指定锚点（弹窗水平中心 x、期望顶部 y）打开调色盘，颜色实时写回 color。
    bool openPalette(int id, int anchor_x, int anchor_y, Vec3* color);
    // 读取并清除指定取色器 id 的颜色变化事件（配合 openPalette 使用）。
    bool paletteChanged(int id);
    // 绘制缓存图像（BGRA，紧密排列）；version 变化时重新缓存并上传，支持软件与 GPU UI 两条路径。
    void drawImage(int image_id, int x, int y, int w, int h, const unsigned char* bgra, int src_w, int src_h,
                   unsigned int version);
    // 设置取色器随机取色按钮的文案（由使用方按当前语言提供）。
    void setColorPickerRandomLabel(const char* label) { color_picker_random_label_ = label ? label : "Random color"; }
    // 可折叠区域的标题栏；expanded 表示展开状态，点击返回 true。
    bool collapseHeader(int id, int x, int y, int w, const char* label, bool expanded);
    // 数值输入框；value 为编辑值，范围 [lo, hi]，suffix 为显示后缀；
    // border 的 alpha 非 0 时用作输入框边框颜色（变换输入框按轴色高亮）。
    bool numberField(int id, int x, int y, int w, float* value, float lo, float hi, const char* suffix = "",
                     Rgba border = Rgba{0, 0, 0, 0});
    // 文本输入框；out_text 为编辑文本。
    bool textField(int id, int x, int y, int w, int h, std::string* out_text);
    bool isEditingText() const { return edit_id_ != 0 || text_id_ != 0 || palette_edit_channel_ >= 0; }

    // 设置 GPU UI 后端；renderer 为空时使用 GDI 绘制。
    void setGpuRenderer(UiRenderer* renderer) { gpu_ = renderer; }
    bool usingGpu() const { return gpu_ != nullptr; }
    void drawPopups();
    bool popupOpen() const { return open_id_ != 0; }
    bool popupContains(int x, int y) const;
    void closePopup() {
        if (popup_kind_ == PopupKind::SearchList && text_id_ == search_field_id_) text_id_ = 0;
        open_id_ = 0;
        popup_kind_ = PopupKind::None;
        palette_edit_channel_ = -1;
        palette_edit_selection_anchor_ = -1;
        palette_edit_dragging_ = false;
        menu_submenus_ = nullptr;
        menu_sub_open_ = -1;
        menu_sub_pending_ = -1;
        stopSearchPreview();
        search_preview_callback_ = nullptr;
        search_text_ = nullptr;
        search_items_.clear();
        search_display_items_.clear();
        search_item_details_.clear();
        search_focus_pending_ = false;
        marquee_id_ = 0;
        marquee_time_ = 0.0f;
    }
    void cancelEditing() {
        edit_id_ = 0;
        edit_selection_anchor_ = -1;
        edit_dragging_ = false;
        text_id_ = 0;
        text_edit_selection_anchor_ = -1;
        text_dragging_ = false;
        palette_edit_channel_ = -1;
        palette_edit_selection_anchor_ = -1;
        palette_edit_dragging_ = false;
    }

    void setCursorHand(bool hand) { cursor_hand_ = hand; }
    bool wantsHandCursor() const { return cursor_hand_; }
    void setCursorShape(UiCursor shape) { cursor_shape_ = shape; }
    UiCursor cursorShape() const {
        if (cursor_shape_ != UiCursor::Arrow) return cursor_shape_;
        return cursor_hand_ ? UiCursor::Hand : UiCursor::Arrow;
    }
    void suppressInputForBackground();
    void restoreInputAfterBackground();

private:
    void blendPixel(int x, int y, Rgba color);
    void* fontFor(int size, bool bold);
    void releaseFonts();
    // 记录当前文本编辑光标位置，写入 InputState 用于输入法候选窗口定位。
    void setImeAnchor(int caret_x, int caret_y, int caret_height);
    // 按文本绘制起点与鼠标 x 坐标，计算最近的 UTF-8 字符边界光标索引（所有输入框共用）。
    int caretIndexForX(const char* text, int len, int origin_x, int click_x, int font_size);

    InputState* input_state_ = nullptr;
    InputState saved_draw_input_;
    bool draw_input_saved_ = false;
    bool input_enabled_ = true;
    bool draw_enabled_ = true;

    bool clip_active_ = false;
    int clip_x_ = 0;
    int clip_y_ = 0;
    int clip_w_ = 0;
    int clip_h_ = 0;
    struct ClipState {
        bool active = false;
        int x = 0;
        int y = 0;
        int w = 0;
        int h = 0;
    };
    std::vector<ClipState> clip_stack_;

    void* device_context_ = nullptr;
    unsigned char* pixels_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    MouseState mouse_;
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
    UiCursor cursor_shape_ = UiCursor::Arrow;
    std::vector<int> blocked_;
    struct ImageCache {
        unsigned int version = 0;
        int width = 0;
        int height = 0;
        bool uploaded = false;
        std::vector<unsigned char> pixels;
    };
    std::map<int, ImageCache> images_;
    std::map<int, void*> fonts_;
    const UiStyle* style_ = nullptr;
    UiStyle default_style_ = defaultUiStyle();
    std::string color_picker_random_label_ = "Random color";

    // 浮层（下拉框 / 菜单 / 调色盘）状态
    enum class PopupKind { None, List, Menu, Palette, SearchList };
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
    const bool* menu_checked_ = nullptr;
    bool menu_keep_open_ = false;
    int menu_pending_ = -1;
    int menu_pending_id_ = 0;
    const MenuSubmenu* menu_submenus_ = nullptr;
    int menu_sub_open_ = -1;
    int menu_sub_pending_ = -1;
    int menu_sub_x_ = 0;
    int menu_sub_y_ = 0;
    int menu_sub_w_ = 0;
    int menu_sub_h_ = 0;
    Vec3* popup_color_ = nullptr;
    int color_pick_event_id_ = 0;
    int palette_slider_ = -1;
    int palette_edit_channel_ = -1;
    char palette_edit_text_[8] = {};
    int palette_edit_len_ = 0;
    int palette_edit_cursor_ = 0;
    int palette_edit_selection_anchor_ = -1;
    bool palette_edit_dragging_ = false;
    bool palette_edit_fresh_ = false;
    bool popup_just_opened_ = false;
    std::vector<std::string> search_items_;
    std::vector<std::string> search_display_items_;
    std::vector<std::string> search_item_details_;
    std::string* search_text_ = nullptr;
    std::string search_placeholder_;
    int search_field_id_ = 0;
    int search_scroll_ = 0;
    bool search_focus_pending_ = false;
    std::function<void(int)> search_preview_callback_;
    int search_preview_index_ = -1;
    int marquee_id_ = 0;
    float marquee_time_ = 0.0f;
    float frame_delta_time_ = 0.016f;

    void openPopup(int id, PopupKind kind, int x, int y, int w, int h);
    void drawMenuPopup();
    void drawPalettePopup();
    void drawSearchablePopup();
    void stopSearchPreview();

    // 文本编辑状态（数值输入框）
    UiRenderer* gpu_ = nullptr;
    int edit_id_ = 0;
    char edit_text_[32] = {};
    int edit_len_ = 0;
    int edit_cursor_ = 0;  // 光标位置（0..edit_len_），点击后默认放在最右侧
    int edit_selection_anchor_ = -1;
    bool edit_dragging_ = false;
    bool edit_fresh_ = false;  // 刚点开：第一次输入直接覆盖原值，省得手动清空
    int pending_focus_id_ = 0;  // 点击另一个数值框时延迟到帧尾切换，先让旧框提交本帧值
    char pending_text_[32] = {};
    int pending_len_ = 0;
    int pending_cursor_ = 0;
    int pending_anchor_ = -1;
    bool pending_dragging_ = false;
    bool pending_fresh_ = false;
    int text_id_ = 0;
    char text_edit_[512] = {};
    int text_edit_len_ = 0;
    int text_edit_cursor_ = 0;
    int text_edit_selection_anchor_ = -1;
    bool text_dragging_ = false;
    char typed_[64] = {};
    int typed_count_ = 0;
    bool key_backspace_ = false;
    bool key_delete_ = false;
    bool key_left_ = false;
    bool key_right_ = false;
    bool key_home_ = false;
    bool key_end_ = false;
    bool key_return_ = false;
    bool key_escape_ = false;
    bool key_copy_ = false;
    bool key_paste_ = false;
    bool key_select_all_ = false;
    float key_backspace_repeat_timer_ = 0.0f;
    float key_delete_repeat_timer_ = 0.0f;

    MouseState saved_mouse_;
    bool saved_mouse_down_ = false;
    bool saved_mouse_pressed_ = false;
    bool saved_mouse_released_ = false;
    bool saved_press_ = false;
    int saved_active_id_ = 0;
    int saved_typed_count_ = 0;
    bool saved_key_backspace_ = false;
    bool saved_key_delete_ = false;
    bool saved_key_left_ = false;
    bool saved_key_right_ = false;
    bool saved_key_home_ = false;
    bool saved_key_end_ = false;
    bool saved_key_return_ = false;
    bool saved_key_escape_ = false;
    bool saved_key_copy_ = false;
    bool saved_key_paste_ = false;
    bool saved_key_select_all_ = false;
};

}  // namespace core
}  // namespace cec
