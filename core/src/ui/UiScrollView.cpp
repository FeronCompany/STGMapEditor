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

bool UiScrollView::horizontalBarVisible() const {
    return horizontal_ && content_width_ > static_cast<float>(width()) && height() > horizontal_bar_thickness_;
}

void UiScrollView::horizontalBarRect(int* track_x, int* track_y, int* track_w, int* thumb_x, int* thumb_w,
                                     int* travel) const {
    const int bar_thickness = horizontal_bar_thickness_;
    const int tx = x();
    const int ty = y() + height() - bar_thickness;
    const int tw = std::max(1, width() - 4);
    const float max_scroll = std::max(1.0f, content_width_ - static_cast<float>(width()));
    const int w = std::min(tw, std::max(24, static_cast<int>(static_cast<float>(tw) * width() /
                                                               std::max(1.0f, content_width_))));
    const int range = std::max(1, tw - w);
    const int thumb = tx + static_cast<int>(static_cast<float>(range) * (scroll_ / max_scroll));
    if (track_x) *track_x = tx;
    if (track_y) *track_y = ty;
    if (track_w) *track_w = tw;
    if (thumb_x) *thumb_x = thumb;
    if (thumb_w) *thumb_w = w;
    if (travel) *travel = range;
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

void UiScrollView::inputSelf(Ui& ui) {
    // 立即模式内容控件仍依赖输入帧探针；Ui 在输入帧会抑制其中所有像素写入。
    if (painter_) painter_(ui, x(), y(), width(), height(), scroll_);
    if (!horizontalBarVisible()) {
        dragging_bar_ = false;
        return;
    }
    int track_x = 0, track_y = 0, track_w = 0, thumb_x = 0, thumb_w = 0, travel = 1;
    horizontalBarRect(&track_x, &track_y, &track_w, &thumb_x, &thumb_w, &travel);
    const MouseState& mouse = ui.mouseState();
    const int hit_y = track_y - 3;
    const int hit_h = horizontal_bar_thickness_ + 6;
    const bool over_bar = mouse.x >= track_x && mouse.x < track_x + track_w && mouse.y >= hit_y && mouse.y < hit_y + hit_h;
    if (over_bar || dragging_bar_) {
        ui.blockRect(track_x, hit_y, track_w, hit_h);
        ui.setCursorHand(true);
    }
    if (dragging_bar_) {
        if (!mouse.left) {
            dragging_bar_ = false;
            return;
        }
        const float max_scroll = std::max(0.0f, content_width_ - static_cast<float>(width()));
        const int nx = std::clamp(mouse.x - static_cast<int>(bar_drag_offset_ + 0.5f), track_x, track_x + travel);
        const float ratio = static_cast<float>(nx - track_x) / static_cast<float>(std::max(1, travel));
        scroll_ = clampedScroll(ratio * max_scroll);
        return;
    }
    if (mouse.left_pressed && over_bar) {
        const bool on_thumb = mouse.x >= thumb_x && mouse.x < thumb_x + thumb_w;
        const int offset = on_thumb ? mouse.x - thumb_x : thumb_w / 2;
        bar_drag_offset_ = static_cast<float>(offset);
        dragging_bar_ = true;
        const float max_scroll = std::max(0.0f, content_width_ - static_cast<float>(width()));
        const int nx = std::clamp(mouse.x - offset, track_x, track_x + travel);
        const float ratio = static_cast<float>(nx - track_x) / static_cast<float>(std::max(1, travel));
        scroll_ = clampedScroll(ratio * max_scroll);
    }
}

void UiScrollView::drawSelf(Ui& ui) {
    if (painter_) painter_(ui, x(), y(), width(), height(), scroll_);
}

void UiScrollView::endDraw(Ui& ui) {
    if (horizontalBarVisible()) {
        int track_x = 0, track_y = 0, track_w = 0, thumb_x = 0, thumb_w = 0, travel = 0;
        horizontalBarRect(&track_x, &track_y, &track_w, &thumb_x, &thumb_w, &travel);
        (void)travel;
        const MouseState& mouse = ui.mouseState();
        const bool hot = dragging_bar_ || (mouse.x >= thumb_x && mouse.x < thumb_x + thumb_w &&
                                           mouse.y >= track_y - 3 && mouse.y < track_y + horizontal_bar_thickness_ + 3);
        ui.fill(track_x, track_y, track_w, horizontal_bar_thickness_, ui.style().panel_border);
        ui.fill(thumb_x, track_y, thumb_w, horizontal_bar_thickness_,
                hot ? ui.style().accent : ui.style().text_dim);
    } else if (!horizontal_ && content_height_ > static_cast<float>(height()) && width() > 4) {
        UiScroll::drawBar(ui, x() + width() - 4, y(), 4, height(), scroll_, content_height_,
                          static_cast<float>(height()));
    }
    UiClipNode::endDraw(ui);
}

}  // namespace core
}  // namespace cec
