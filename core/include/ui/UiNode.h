#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Export.h"
#include "ui/Ui.h"

namespace cec {
namespace core {

// UI 节点基类：统一面板 / 控件的父子关系与生命周期。
// 子节点由父节点以 unique_ptr 独占持有；绘制期间的增删会延迟到本帧清理阶段处理，
// 避免遍历子节点时发生插入 / 销毁导致的迭代失效与悬空指针。
class CEC_CORE_API UiNode {
public:
    UiNode() = default;
    virtual ~UiNode();
    UiNode(const UiNode&) = delete;
    UiNode& operator=(const UiNode&) = delete;

    void setBounds(int x, int y, int w, int h) {
        x_ = x;
        y_ = y;
        w_ = w;
        h_ = h;
    }
    int x() const { return x_; }
    int y() const { return y_; }
    int width() const { return w_; }
    int height() const { return h_; }

    bool visible = true;

    // ---- 父子关系与生命周期 ----
    UiNode* parent() const { return parent_; }
    // 添加子节点（独占所有权）；绘制期间调用会延迟到帧末并入。
    UiNode* addChild(std::unique_ptr<UiNode> child);
    // 移除子节点并返回所有权；未找到返回空。
    std::unique_ptr<UiNode> detachChild(UiNode* child);
    // 移除并销毁子节点；绘制期间调用会延迟到帧末销毁。返回是否找到该子节点。
    bool removeChild(UiNode* child);
    // 请求在父节点下一次清理时移除并销毁自己（可在按钮回调里安全调用）。
    void requestRemove() { remove_requested_ = true; }
    bool removeRequested() const { return remove_requested_; }
    const std::vector<std::unique_ptr<UiNode>>& children() const { return children_; }

    // ---- 每帧递归处理 ----
    void draw(Ui& ui);
    // 输入帧遍历：按与绘制相同的树顺序执行 drawSelf，但 Ui 处于只处理输入的阶段。
    void input(Ui& ui);
    void update(InputState& input, float dt);
    void layout();

protected:
    virtual void drawSelf(Ui& ui) {}
    // 输入帧入口；默认复用 drawSelf，复合节点可拆出独立输入函数。
    virtual void inputSelf(Ui& ui) { drawSelf(ui); }
    virtual void updateSelf(InputState& input, float dt) {}
    virtual void layoutSelf() {}
    // 整个节点绘制前后的钩子，供裁剪等容器约束自身与整棵子树。
    virtual void beginDraw(Ui& ui) { (void)ui; }
    virtual void endDraw(Ui& ui) { (void)ui; }
    // 子节点绘制完成后的钩子：可用于在回调可能修改数据后做收尾处理。
    virtual void postDraw() {}

private:
    void purgeChildren();

    UiNode* parent_ = nullptr;
    std::vector<std::unique_ptr<UiNode>> children_;
    std::vector<std::unique_ptr<UiNode>> pending_add_;
    bool remove_requested_ = false;
    int x_ = 0;
    int y_ = 0;
    int w_ = 0;
    int h_ = 0;
};

// 布局基类：在父节点内排布其可见子节点。
class CEC_CORE_API UiLayout {
public:
    virtual ~UiLayout() = default;
    virtual void arrange(UiNode& parent) = 0;
};

enum class UiFlow { Vertical, Horizontal };

// 线性布局：沿垂直 / 水平方向依次排列可见子节点，支持外边距与间距。
class CEC_CORE_API UiLinearLayout : public UiLayout {
public:
    UiLinearLayout(UiFlow flow, int margin = 0, int spacing = 0)
        : flow_(flow), margin_(margin), spacing_(spacing) {}
    void setMargin(int margin) { margin_ = margin; }
    void setSpacing(int spacing) { spacing_ = spacing; }
    UiFlow flow() const { return flow_; }
    void arrange(UiNode& parent) override;

private:
    UiFlow flow_ = UiFlow::Vertical;
    int margin_ = 0;
    int spacing_ = 0;
};

// 组件基类（Widget）：在节点基础上提供可见性、可用状态、几何便捷接口与可选布局，
// 作为面板与各类控件（按钮、输入框等）的公共父类。
class CEC_CORE_API UiWidget : public UiNode {
public:
    UiWidget() = default;
    ~UiWidget() override = default;

    void setVisible(bool value) { visible = value; }
    bool isVisible() const { return visible; }
    void show() { visible = true; }
    void hide() { visible = false; }

    // 可用状态：禁用后控件通常跳过交互（具体控件在需要时查询）。
    void setEnabled(bool enabled) { enabled_ = enabled; }
    bool isEnabled() const { return enabled_; }

    void setPosition(int x, int y) { setBounds(x, y, width(), height()); }
    void setSize(int w, int h) { setBounds(x(), y(), w, h); }
    int right() const { return x() + width(); }
    int bottom() const { return y() + height(); }
    bool contains(int px, int py) const {
        return px >= x() && py >= y() && px < x() + width() && py < y() + height();
    }

    // 设置布局后，layout() 阶段会按布局自动排布可见子节点。
    void setLayout(std::unique_ptr<UiLayout> layout) { layout_ = std::move(layout); }
    UiLayout* layout() const { return layout_.get(); }

protected:
    void layoutSelf() override;

private:
    bool enabled_ = true;
    std::unique_ptr<UiLayout> layout_;
};

// 面板基类：自带背景 / 边框 / 标题，可作为容器包含控件与子面板。
class CEC_CORE_API UiPanel : public UiWidget {
public:
    void setTitle(std::string title) { title_ = std::move(title); }
    const std::string& title() const { return title_; }
    void setPadding(int padding) { padding_ = padding; }
    int padding() const { return padding_; }

protected:
    void drawSelf(Ui& ui) override;

private:
    std::string title_;
    int padding_ = 8;
};

// 纯容器节点：不绘制自身，只按顺序绘制子节点，用于界面分层组合。
class CEC_CORE_API UiGroupNode : public UiNode {
public:
    UiGroupNode() = default;
};

// 裁剪容器：自身不绘制，子节点只能在容器矩形内绘制和响应鼠标。
class CEC_CORE_API UiClipNode : public UiNode {
public:
    UiClipNode() = default;

protected:
    void beginDraw(Ui& ui) override { ui.pushClipRect(x(), y(), width(), height()); }
    void endDraw(Ui& ui) override { ui.popClipRect(); }
};

// 函数节点：把任意绘制函数包装成节点，便于把现有立即模式绘制接入节点树。
class CEC_CORE_API UiFunctionNode : public UiNode {
public:
    explicit UiFunctionNode(std::function<void(Ui&)> draw_fn) : draw_fn_(std::move(draw_fn)) {}

protected:
    void drawSelf(Ui& ui) override {
        if (draw_fn_) draw_fn_(ui);
    }

private:
    std::function<void(Ui&)> draw_fn_;
};

// 模态对话框基类：统一绘制遮罩与居中底板（阴影/面板/边框），并提供对话框矩形供子类布局。
class CEC_CORE_API UiModalPanel : public UiWidget {
public:
    void setDialogSize(int w, int h) {
        dialog_w_ = w;
        dialog_h_ = h;
    }

protected:
    // 在 drawSelf 开头调用：绘制遮罩与居中对话框底板，并计算对话框矩形。
    void beginModalFrame(Ui& ui);
    int frameX() const { return frame_x_; }
    int frameY() const { return frame_y_; }
    int frameWidth() const { return dialog_w_; }
    int frameHeight() const { return dialog_h_; }

private:
    int dialog_w_ = 460;
    int dialog_h_ = 190;
    int frame_x_ = 0;
    int frame_y_ = 0;
};

// 控件基类：面板内的具体交互 / 显示单元（继承自 UiWidget），同样可以再包含子节点。
class CEC_CORE_API UiControl : public UiWidget {
public:
    ~UiControl() override = default;
};

class CEC_CORE_API UiButton : public UiControl {
public:
    explicit UiButton(std::string label);
    void setLabel(std::string label) { label_ = std::move(label); }
    void setOnClick(std::function<void()> callback) { on_click_ = std::move(callback); }
    void setToggle(bool toggle) { toggle_ = toggle; }
    void setActive(bool active) { active_ = active; }
    bool active() const { return active_; }
    void setButtonColors(const Ui::ButtonColors& colors) {
        button_colors_ = colors;
        has_button_colors_ = true;
    }
    void clearButtonColors() { has_button_colors_ = false; }

protected:
    void drawSelf(Ui& ui) override;

private:
    std::string label_;
    std::function<void()> on_click_;
    int widget_id_ = 0;
    bool toggle_ = false;
    bool active_ = false;
    bool has_button_colors_ = false;
    Ui::ButtonColors button_colors_{};
};

// 图标按钮：在标准按钮上叠加自定义图标绘制，适合齿轮 / 图形按钮等基础组件。
// 图标回调参数：Ui、按钮中心坐标 (cx, cy)、按钮宽高。
class CEC_CORE_API UiIconButton : public UiButton {
public:
    using IconPaint = std::function<void(Ui&, int cx, int cy, int w, int h)>;
    explicit UiIconButton(IconPaint icon_paint) : UiButton(""), icon_paint_(std::move(icon_paint)) {}

protected:
    void drawSelf(Ui& ui) override;

private:
    IconPaint icon_paint_;
};

class CEC_CORE_API UiLabel : public UiControl {
public:
    explicit UiLabel(std::string text, int font_size = 13, bool bold = false);
    void setText(std::string text) { text_ = std::move(text); }
    void setColorOverride(bool enabled, Rgba color) {
        override_color_ = enabled;
        color_ = color;
    }

protected:
    void drawSelf(Ui& ui) override;

private:
    std::string text_;
    int font_size_ = 13;
    bool bold_ = false;
    bool override_color_ = false;
    Rgba color_{};
};

class CEC_CORE_API UiCheckbox : public UiControl {
public:
    explicit UiCheckbox(std::string label, bool value = false);
    void setLabel(std::string label) { label_ = std::move(label); }
    void setValue(bool value) { value_ = value; }
    bool value() const { return value_; }
    void setOnChange(std::function<void(bool)> callback) { on_change_ = std::move(callback); }

protected:
    void drawSelf(Ui& ui) override;

private:
    std::string label_;
    int widget_id_ = 0;
    bool value_ = false;
    std::function<void(bool)> on_change_;
};

class CEC_CORE_API UiHeader : public UiControl {
public:
    explicit UiHeader(std::string text);
    void setText(std::string text) { text_ = std::move(text); }

protected:
    void drawSelf(Ui& ui) override;

private:
    std::string text_;
};

class CEC_CORE_API UiSeparator : public UiControl {
public:
    UiSeparator() = default;

protected:
    void drawSelf(Ui& ui) override;
};

// 纯色块控件：用于绘制颜色指示方块等非交互元素。
class CEC_CORE_API UiColorBlock : public UiControl {
public:
    UiColorBlock() = default;
    void setColor(Rgba color) { color_ = color; }
    void setBorder(Rgba color) {
        border_ = color;
        has_border_ = color.a != 0;
    }

protected:
    void drawSelf(Ui& ui) override {
        ui.fill(x(), y(), width(), height(), color_);
        if (has_border_) ui.stroke(x(), y(), width(), height(), border_);
    }

private:
    Rgba color_{};
    Rgba border_{};
    bool has_border_ = false;
};

class CEC_CORE_API UiSlider : public UiControl {
public:
    UiSlider(float* value, float lo, float hi);
    void setLabel(std::string label) { label_ = std::move(label); }
    void setSuffix(std::string suffix) { suffix_ = std::move(suffix); }
    void setRange(float lo, float hi) {
        lo_ = lo;
        hi_ = hi;
    }
    void setOnChange(std::function<void(float)> callback) { on_change_ = std::move(callback); }
    void setValue(float* value) { value_ = value; }
    void setLogScale(bool on) { log_scale_ = on; }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    float* value_ = nullptr;
    float lo_ = 0.0f;
    float hi_ = 1.0f;
    std::string label_;
    std::string suffix_;
    bool log_scale_ = false;
    std::function<void(float)> on_change_;
};

class CEC_CORE_API UiNumberField : public UiControl {
public:
    UiNumberField(float* value, float lo, float hi);
    void setSuffix(std::string suffix) { suffix_ = std::move(suffix); }
    void setRange(float lo, float hi) {
        lo_ = lo;
        hi_ = hi;
    }
    void setOnChange(std::function<void(float)> callback) { on_change_ = std::move(callback); }
    void setValue(float* value) { value_ = value; }
    // 设置边框颜色；alpha 为 0 时恢复默认边框色。
    void setBorderColor(Rgba border) {
        border_color_ = border;
        has_border_color_ = border.a != 0;
    }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    float* value_ = nullptr;
    float lo_ = 0.0f;
    float hi_ = 1.0f;
    std::string suffix_;
    std::function<void(float)> on_change_;
    Rgba border_color_{0, 0, 0, 0};
    bool has_border_color_ = false;
};

class CEC_CORE_API UiTextField : public UiControl {
public:
    explicit UiTextField(std::string* text);
    void setOnChange(std::function<void(const std::string&)> callback) { on_change_ = std::move(callback); }
    void setText(std::string* text) { text_ = text; }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    std::string* text_ = nullptr;
    std::function<void(const std::string&)> on_change_;
};

class CEC_CORE_API UiDropdown : public UiControl {
public:
    explicit UiDropdown(int* selected);
    void setItems(const std::vector<std::string>& items);
    void setRawItems(const char* const* items, int count) {
        raw_items_ = items;
        raw_count_ = count;
    }
    void setOnChange(std::function<void(int)> callback) { on_change_ = std::move(callback); }
    void setSelected(int* selected) { selected_ = selected; }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    int* selected_ = nullptr;
    std::vector<std::string> items_;
    std::vector<const char*> item_ptrs_;
    const char* const* raw_items_ = nullptr;
    int raw_count_ = 0;
    std::function<void(int)> on_change_;
};

class CEC_CORE_API UiColorSwatch : public UiControl {
public:
    explicit UiColorSwatch(Vec3* color, bool active = false);
    void setActive(bool active) { active_ = active; }
    void setColor(Vec3* color) { color_ = color; }
    void setOnClick(std::function<void()> callback) { on_click_ = std::move(callback); }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    Vec3* color_ = nullptr;
    bool active_ = false;
    std::function<void()> on_click_;
};

class CEC_CORE_API UiColorPicker : public UiControl {
public:
    explicit UiColorPicker(Vec3* color);
    void setColor(Vec3* color) { color_ = color; }
    void setOnChange(std::function<void()> callback) { on_change_ = std::move(callback); }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    Vec3* color_ = nullptr;
    std::function<void()> on_change_;
};

class CEC_CORE_API UiListRow : public UiControl {
public:
    explicit UiListRow(std::string label);
    void setLabel(std::string label) { label_ = std::move(label); }
    void setActive(bool active) { active_ = active; }
    bool active() const { return active_; }
    void setOnClick(std::function<void()> callback) { on_click_ = std::move(callback); }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    std::string label_;
    bool active_ = false;
    std::function<void()> on_click_;
};

class CEC_CORE_API UiDockTab : public UiControl {
public:
    explicit UiDockTab(std::string label);
    void setLabel(std::string label) { label_ = std::move(label); }
    void setActive(bool active) { active_ = active; }
    void setOnClick(std::function<void()> callback) { on_click_ = std::move(callback); }
    void setOnClose(std::function<void()> callback) { on_close_ = std::move(callback); }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    std::string label_;
    bool active_ = false;
    std::function<void()> on_click_;
    std::function<void()> on_close_;
};

class CEC_CORE_API UiCollapseHeader : public UiControl {
public:
    UiCollapseHeader(std::string label, bool expanded = true);
    void setLabel(std::string label) { label_ = std::move(label); }
    void setExpanded(bool expanded) { expanded_ = expanded; }
    bool expanded() const { return expanded_; }
    void setOnToggle(std::function<void(bool)> callback) { on_toggle_ = std::move(callback); }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    std::string label_;
    bool expanded_ = true;
    std::function<void(bool)> on_toggle_;
};

class CEC_CORE_API UiTab : public UiControl {
public:
    explicit UiTab(std::string label);
    void setLabel(std::string label) { label_ = std::move(label); }
    void setActive(bool active) { active_ = active; }
    bool active() const { return active_; }
    void setOnClick(std::function<void()> callback) { on_click_ = std::move(callback); }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    std::string label_;
    bool active_ = false;
    std::function<void()> on_click_;
};

class CEC_CORE_API UiArrowButton : public UiControl {
public:
    explicit UiArrowButton(bool point_left);
    void setPointLeft(bool point_left) { point_left_ = point_left; }
    void setOnClick(std::function<void()> callback) { on_click_ = std::move(callback); }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    bool point_left_ = true;
    std::function<void()> on_click_;
};

// 顶部下拉菜单按钮：条目数组由使用方持有（需保持地址稳定）。
class CEC_CORE_API UiMenu : public UiControl {
public:
    explicit UiMenu(std::string label);
    void setLabel(std::string label) { label_ = std::move(label); }
    void setItems(const char* const* items, const bool* checked, int count) {
        items_ = items;
        checked_ = checked;
        count_ = count;
    }
    // 设置一级子菜单数组（长度与 items 相同，元素可空），由使用方持有且地址稳定。
    void setSubmenus(const MenuSubmenu* submenus) { submenus_ = submenus; }
    void setKeepOpenOnSelect(bool keep_open) { keep_open_on_select_ = keep_open; }
    void setOnSelect(std::function<void(int)> callback) { on_select_ = std::move(callback); }
    void setOnSubSelect(std::function<void(int, int)> callback) { on_sub_select_ = std::move(callback); }

protected:
    void drawSelf(Ui& ui) override;

private:
    int widget_id_ = 0;
    std::string label_;
    const char* const* items_ = nullptr;
    const bool* checked_ = nullptr;
    int count_ = 0;
    const MenuSubmenu* submenus_ = nullptr;
    bool keep_open_on_select_ = false;
    std::function<void(int)> on_select_;
    std::function<void(int, int)> on_sub_select_;
};

// 通用绘制控件：把自定义立即模式绘制包装成节点，用于图标 / 色块等叠加绘制。
class CEC_CORE_API UiPaint : public UiControl {
public:
    explicit UiPaint(std::function<void(Ui&)> paint) : paint_(std::move(paint)) {}

protected:
    void drawSelf(Ui& ui) override {
        if (paint_) paint_(ui);
    }

private:
    std::function<void(Ui&)> paint_;
};

}  // namespace core
}  // namespace cec
