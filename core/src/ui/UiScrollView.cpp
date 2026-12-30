#include "ui/UiScrollView.h"

#include <algorithm>

#include "ui/UiScroll.h"

namespace cec {
namespace core {

float UiScrollView::clampedScroll(float value) const {
    const float extent = horizontal_ ? content_width_ : content_height_;
    const float viewport = static_cast<float>(horizontal_ ? width() : height());
    const float maximum = std::max(0.0f, extent - viewport);
    return std::max(0.0f, std::min(value, maximum));
}

void UiScrollView::setContentHeight(float height) {
    content_height_ = std::max(0.0f, height);
    scroll_ = clampedScroll(scroll_);
}

void UiScrollView::setContentWidth(float width) {
    content_width_ = std::max(0.0f, width);
    scroll_ = clampedScroll(scroll_);
}

void UiScrollView::setHorizontal(bool horizontal) {
    horizontal_ = horizontal;
    scroll_ = clampedScroll(scroll_);
}

void UiScrollView::setRowStep(float step) {
    row_step_ = std::max(1.0f, step);
}

void UiScrollView::setScroll(float scroll) {
    scroll_ = clampedScroll(scroll);
}

void UiScrollView::updateSelf(InputState& input, float dt) {
    (void)dt;
    const MouseState& mouse = input.mouse;
    const bool inside = mouse.x >= x() && mouse.x < x() + width() && mouse.y >= y() && mouse.y < y() + height();
    if (inside && mouse.wheel != 0) {
        scroll_ = clampedScroll(scroll_ - static_cast<float>(mouse.wheel) * row_step_);
        input.wheel_consumed = true;
    }
}

void UiScrollView::drawSelf(Ui& ui) {
    if (painter_) painter_(ui, x(), y(), width(), height(), scroll_);
}

void UiScrollView::endDraw(Ui& ui) {
    if (horizontal_ && content_width_ > static_cast<float>(width()) && height() > 2) {
        const int track_x = x();
        const int track_y = y() + height() - 2;
        const int track_w = width() - 4;
        const int track_h = 2;
        const float max_scroll = content_width_ - static_cast<float>(width());
        const int thumb_w = std::max(24, static_cast<int>(static_cast<float>(track_w) * width() / content_width_));
        const int travel = std::max(0, track_w - thumb_w);
        const int thumb_x = track_x + static_cast<int>(static_cast<float>(travel) * (scroll_ / max_scroll));
        ui.fill(track_x, track_y, track_w, track_h, ui.style().panel_border);
        ui.fill(thumb_x, track_y, thumb_w, track_h, ui.style().text_dim);
    } else if (!horizontal_ && content_height_ > static_cast<float>(height()) && width() > 4) {
        UiScroll::drawBar(ui, x() + width() - 4, y(), 4, height(), scroll_, content_height_,
                          static_cast<float>(height()));
    }
    UiClipNode::endDraw(ui);
}

}  // namespace core
}  // namespace cec
