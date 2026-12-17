#include "ui/UiScroll.h"

#include <algorithm>

namespace cec {
namespace core {

float UiScroll::update(const InputState& input, int x, int y, int w, int h, float scroll, float content_height,
                       float viewport_height, float step) {
    const float max_scroll = std::max(0.0f, content_height - viewport_height);
    const MouseState& mouse = input.mouse;
    if (input.mouse.wheel != 0 && mouse.x >= x && mouse.x < x + w && mouse.y >= y && mouse.y < y + h) {
        scroll -= static_cast<float>(mouse.wheel) * step;
    }
    return std::max(0.0f, std::min(scroll, max_scroll));
}

void UiScroll::drawBar(Ui& ui, int x, int y, int w, int h, float scroll, float content_height,
                       float viewport_height) {
    const float max_scroll = content_height - viewport_height;
    if (max_scroll <= 0.0f || content_height <= 0.0f) return;
    const int thumb_h = std::max(24, static_cast<int>(h * (viewport_height / content_height)));
    const int thumb_y = y + static_cast<int>((h - thumb_h) * (scroll / max_scroll));
    ui.fill(x, y, w, h, ui.style().panel_border);
    ui.fill(x, thumb_y, w, thumb_h, ui.style().text_dim);
}

}  // namespace core
}  // namespace cec