#pragma once

#include "Export.h"
#include "ui/Ui.h"

namespace cec {
namespace core {

// 纵向滚动辅助：封装列表类面板/对话框复用的鼠标滚轮处理与滚动条绘制。
class CEC_CORE_API UiScroll {
public:
    // 处理鼠标滚轮并夹取滚动偏移。content_height / viewport_height 为内容与可视区高度，
    // step 为每格滚轮滚动的像素数；返回更新后的滚动偏移。
    static float update(const InputState& input, int x, int y, int w, int h, float scroll, float content_height,
                        float viewport_height, float step);
    // 在 [x, y, w, h] 区域绘制滚动条轨道与滑块；内容未超出可视区时不绘制。
    static void drawBar(Ui& ui, int x, int y, int w, int h, float scroll, float content_height,
                        float viewport_height);
};

}  // namespace core
}  // namespace cec