#include "ui/UiNode.h"

#include <cstddef>
#include <utility>

namespace cec {
namespace core {

namespace detail_uinode {

// 当前绘制 / 更新递归深度：>0 表示正在遍历节点，结构性变更需延迟到本帧清理阶段。
int g_draw_depth = 0;

int nextWidgetId() {
    static int counter = 100000;
    return ++counter;
}

}  // namespace detail_uinode
using namespace detail_uinode;

UiNode::~UiNode() {
    // 先断开子节点的 parent 指针再释放，避免子节点析构时回访已销毁的父节点。
    for (auto& child : children_) child->parent_ = nullptr;
    children_.clear();
    for (auto& child : pending_add_) child->parent_ = nullptr;
    pending_add_.clear();
}

UiNode* UiNode::addChild(std::unique_ptr<UiNode> child) {
    if (!child) return nullptr;
    child->parent_ = this;
    if (g_draw_depth > 0) {
        pending_add_.push_back(std::move(child));
        return pending_add_.back().get();
    }
    children_.push_back(std::move(child));
    return children_.back().get();
}

std::unique_ptr<UiNode> UiNode::detachChild(UiNode* child) {
    if (!child) return nullptr;
    for (size_t i = 0; i < pending_add_.size(); ++i) {
        if (pending_add_[i].get() == child) {
            std::unique_ptr<UiNode> out = std::move(pending_add_[i]);
            pending_add_.erase(pending_add_.begin() + static_cast<std::ptrdiff_t>(i));
            out->parent_ = nullptr;
            return out;
        }
    }
    for (size_t i = 0; i < children_.size(); ++i) {
        if (children_[i].get() == child) {
            std::unique_ptr<UiNode> out = std::move(children_[i]);
            children_.erase(children_.begin() + static_cast<std::ptrdiff_t>(i));
            out->parent_ = nullptr;
            return out;
        }
    }
    return nullptr;
}

bool UiNode::removeChild(UiNode* child) {
    if (!child) return false;
    if (g_draw_depth > 0) {
        // 遍历过程中不立即销毁，标记后在父节点清理阶段统一移除。
        child->remove_requested_ = true;
        return true;
    }
    return detachChild(child) != nullptr;
}

void UiNode::draw(Ui& ui) {
    if (!visible) return;
    ++g_draw_depth;
    beginDraw(ui);
    drawSelf(ui);
    for (size_t i = 0; i < children_.size(); ++i) {
        children_[i]->draw(ui);
    }
    endDraw(ui);
    postDraw();
    --g_draw_depth;
    purgeChildren();
}

void UiNode::input(Ui& ui) {
    if (!visible) return;
    ++g_draw_depth;
    beginDraw(ui);
    inputSelf(ui);
    for (size_t i = 0; i < children_.size(); ++i) {
        children_[i]->input(ui);
    }
    endDraw(ui);
    postDraw();
    --g_draw_depth;
    purgeChildren();
}

void UiNode::update(InputState& input, float dt) {
    if (!visible) return;
    ++g_draw_depth;
    updateSelf(input, dt);
    for (size_t i = 0; i < children_.size(); ++i) {
        children_[i]->update(input, dt);
    }
    --g_draw_depth;
    purgeChildren();
}

void UiNode::layout() {
    layoutSelf();
    for (auto& child : children_) child->layout();
}

void UiNode::purgeChildren() {
    // 并入绘制期间新增的子节点。
    for (auto& child : pending_add_) {
        child->parent_ = this;
        children_.push_back(std::move(child));
    }
    pending_add_.clear();
    // 移除并销毁被标记的子节点；其余递归清理。
    for (size_t i = 0; i < children_.size();) {
        if (children_[i]->remove_requested_) {
            std::unique_ptr<UiNode> doomed = std::move(children_[i]);
            children_.erase(children_.begin() + static_cast<std::ptrdiff_t>(i));
            if (doomed) doomed->parent_ = nullptr;
        } else {
            children_[i]->purgeChildren();
            ++i;
        }
    }
}

void UiWidget::layoutSelf() {
    if (layout_) layout_->arrange(*this);
}

void UiLinearLayout::arrange(UiNode& parent) {
    int cursor = (flow_ == UiFlow::Vertical) ? parent.y() + margin_ : parent.x() + margin_;
    const int avail_w = parent.width() - margin_ * 2;
    const int avail_h = parent.height() - margin_ * 2;
    for (const auto& child_ptr : parent.children()) {
        UiNode* child = child_ptr.get();
        if (!child || !child->visible) continue;
        if (flow_ == UiFlow::Vertical) {
            const int cw = child->width() > 0 ? child->width() : avail_w;
            const int ch = child->height();
            child->setBounds(parent.x() + margin_, cursor, cw, ch);
            cursor += ch + spacing_;
        } else {
            const int cw = child->width();
            const int ch = child->height() > 0 ? child->height() : avail_h;
            child->setBounds(cursor, parent.y() + margin_, cw, ch);
            cursor += cw + spacing_;
        }
    }
}

void UiModalPanel::beginModalFrame(Ui& ui) {
    const int w = ui.screenWidth();
    const int h = ui.screenHeight();
    frame_x_ = (w - dialog_w_) / 2;
    frame_y_ = (h - dialog_h_) / 2;
    ui.fill(0, 0, w, h, ui.style().modal_backdrop);
    ui.blockRect(0, 0, w, h);
    ui.fill(frame_x_ + 4, frame_y_ + 4, dialog_w_, dialog_h_, ui.style().popup_shadow);
    ui.fill(frame_x_, frame_y_, dialog_w_, dialog_h_, ui.style().panel_bg_soft);
    ui.stroke(frame_x_, frame_y_, dialog_w_, dialog_h_, ui.style().panel_border);
    ui.blockRect(frame_x_, frame_y_, dialog_w_, dialog_h_);
}

void UiPanel::drawSelf(Ui& ui) {
    ui.panel(x(), y(), width(), height());
    if (!title_.empty()) {
        ui.header(x() + padding_, y() + padding_ / 2, width() - padding_ * 2, title_.c_str());
    }
}

UiButton::UiButton(std::string label) : label_(std::move(label)), widget_id_(nextWidgetId()) {}

void UiButton::drawSelf(Ui& ui) {
    const bool clicked =
        ui.buttonEnabled(widget_id_, x(), y(), width(), height(), label_.c_str(), active_,
                         has_button_colors_ ? &button_colors_ : nullptr, isEnabled());
    if (clicked) {
        if (toggle_) active_ = !active_;
        if (on_click_) on_click_();
    }
}

void UiIconButton::drawSelf(Ui& ui) {
    UiButton::drawSelf(ui);
    if (icon_paint_) icon_paint_(ui, x() + width() / 2, y() + height() / 2, width(), height());
}

UiLabel::UiLabel(std::string text, int font_size, bool bold)
    : text_(std::move(text)), font_size_(font_size), bold_(bold) {}

void UiLabel::drawSelf(Ui& ui) {
    const Rgba color = override_color_ ? color_ : ui.style().text;
    const int max_width = width() > 0 ? width() : 4096;
    ui.text(x(), y(), text_.c_str(), color, font_size_, bold_, max_width);
}

UiCheckbox::UiCheckbox(std::string label, bool value)
    : label_(std::move(label)), widget_id_(nextWidgetId()), value_(value) {}

void UiCheckbox::drawSelf(Ui& ui) {
    const bool old_value = value_;
    ui.checkbox(widget_id_, x(), y(), width(), label_.c_str(), &value_);
    if (value_ != old_value && on_change_) on_change_(value_);
}

UiHeader::UiHeader(std::string text) : text_(std::move(text)) {}

void UiHeader::drawSelf(Ui& ui) { ui.header(x(), y(), width(), text_.c_str()); }

void UiSeparator::drawSelf(Ui& ui) { ui.fill(x(), y(), width(), height() > 0 ? height() : 1, ui.style().panel_border); }

UiSlider::UiSlider(float* value, float lo, float hi)
    : widget_id_(nextWidgetId()), value_(value), lo_(lo), hi_(hi) {}

void UiSlider::drawSelf(Ui& ui) {
    if (!value_) return;
    if (ui.slider(widget_id_, x(), y(), width(), height(), label_.c_str(), value_, lo_, hi_, suffix_.c_str(),
                  log_scale_)) {
        if (on_change_) on_change_(*value_);
    }
}

UiNumberField::UiNumberField(float* value, float lo, float hi)
    : widget_id_(nextWidgetId()), value_(value), lo_(lo), hi_(hi) {}

void UiNumberField::drawSelf(Ui& ui) {
    if (!value_) return;
    const Rgba border = has_border_color_ ? border_color_ : rgba(0, 0, 0, 0);
    if (ui.numberField(widget_id_, x(), y(), width(), value_, lo_, hi_, suffix_.c_str(), border)) {
        if (on_change_) on_change_(*value_);
    }
}

UiTextField::UiTextField(std::string* text) : widget_id_(nextWidgetId()), text_(text) {}

void UiTextField::drawSelf(Ui& ui) {
    if (!text_) return;
    if (ui.textField(widget_id_, x(), y(), width(), height(), text_)) {
        if (on_change_) on_change_(*text_);
    }
}

UiDropdown::UiDropdown(int* selected) : widget_id_(nextWidgetId()), selected_(selected) {}

void UiDropdown::setItems(const std::vector<std::string>& items) {
    items_ = items;
    item_ptrs_.clear();
    item_ptrs_.reserve(items_.size());
    for (const std::string& item : items_) item_ptrs_.push_back(item.c_str());
    raw_items_ = nullptr;
    raw_count_ = 0;
}

void UiDropdown::drawSelf(Ui& ui) {
    if (!selected_) return;
    const int old_selected = *selected_;
    const char* const* items = raw_items_ ? raw_items_ : (item_ptrs_.empty() ? nullptr : item_ptrs_.data());
    const int count = raw_items_ ? raw_count_ : static_cast<int>(item_ptrs_.size());
    ui.dropdown(widget_id_, x(), y(), width(), height(), items, count, selected_);
    if (*selected_ != old_selected && on_change_) on_change_(*selected_);
}

UiColorSwatch::UiColorSwatch(Vec3* color, bool active)
    : widget_id_(nextWidgetId()), color_(color), active_(active) {}

void UiColorSwatch::drawSelf(Ui& ui) {
    if (!color_) return;
    if (ui.colorSwatch(widget_id_, x(), y(), width(), height(), color_, active_)) {
        if (on_click_) on_click_();
    }
}

UiColorPicker::UiColorPicker(Vec3* color) : widget_id_(nextWidgetId()), color_(color) {}

void UiColorPicker::drawSelf(Ui& ui) {
    if (!color_) return;
    if (ui.colorPicker(widget_id_, x(), y(), width(), height(), color_)) {
        if (on_change_) on_change_();
    }
}

UiListRow::UiListRow(std::string label) : widget_id_(nextWidgetId()), label_(std::move(label)) {}

void UiListRow::drawSelf(Ui& ui) {
    if (ui.listRow(widget_id_, x(), y(), width(), height(), label_.c_str(), active_)) {
        if (on_click_) on_click_();
    }
}

UiDockTab::UiDockTab(std::string label) : widget_id_(nextWidgetId()), label_(std::move(label)) {}

void UiDockTab::drawSelf(Ui& ui) {
    bool closed = false;
    const bool clicked = ui.dockTab(widget_id_, x(), y(), width(), height(), label_.c_str(), active_, &closed);
    if (closed) {
        if (on_close_) on_close_();
    } else if (clicked) {
        if (on_click_) on_click_();
    }
}

UiCollapseHeader::UiCollapseHeader(std::string label, bool expanded)
    : widget_id_(nextWidgetId()), label_(std::move(label)), expanded_(expanded) {}

void UiCollapseHeader::drawSelf(Ui& ui) {
    if (ui.collapseHeader(widget_id_, x(), y(), width(), label_.c_str(), expanded_)) {
        expanded_ = !expanded_;
        if (on_toggle_) on_toggle_(expanded_);
    }
}

UiTab::UiTab(std::string label) : widget_id_(nextWidgetId()), label_(std::move(label)) {}

void UiTab::drawSelf(Ui& ui) {
    if (ui.tab(widget_id_, x(), y(), width(), height(), label_.c_str(), active_)) {
        if (on_click_) on_click_();
    }
}

UiArrowButton::UiArrowButton(bool point_left)
    : widget_id_(nextWidgetId()), point_left_(point_left) {}

void UiArrowButton::drawSelf(Ui& ui) {
    if (ui.arrowButton(widget_id_, x(), y(), width(), height(), point_left_)) {
        if (on_click_) on_click_();
    }
}

UiMenu::UiMenu(std::string label) : widget_id_(nextWidgetId()), label_(std::move(label)) {}

void UiMenu::drawSelf(Ui& ui) {
    if (!items_ || count_ <= 0) return;
    int sub_picked = -1;
    const int picked =
        ui.menu(widget_id_, x(), y(), width(), height(), label_.c_str(), items_, checked_, count_, submenus_,
                &sub_picked, keep_open_on_select_);
    if (picked >= 0) {
        if (sub_picked >= 0) {
            if (on_sub_select_) on_sub_select_(picked, sub_picked);
        } else if (on_select_) {
            on_select_(picked);
        }
    }
}

}  // namespace core
}  // namespace cec
