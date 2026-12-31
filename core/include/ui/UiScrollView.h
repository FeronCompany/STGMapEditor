#pragma once

#include <functional>
#include <utility>

#include "ui/UiNode.h"

namespace cec {
namespace core {

// 通用滚动视口节点：自身负责滚轮滚动、可视区裁剪与滚动条绘制。
class CEC_CORE_API UiScrollView : public UiClipNode {
public:
    // 内容绘制回调：参数依次为 Ui、视口矩形与滚动偏移，内容坐标按自身布局绘制，节点负责裁剪。
    using ContentPainter = std::function<void(Ui&, int x, int y, int w, int h, float scroll)>;

    UiScrollView() = default;

    void setContentPainter(ContentPainter painter) { painter_ = std::move(painter); }
    void setContentHeight(float height);
    void setContentWidth(float width);
    void setHorizontal(bool horizontal);
    // 横向滚动条粗细（像素），默认 2；可加粗用于页签栏等狭窄滚动区域。
    void setHorizontalBarThickness(int thickness) { horizontal_bar_thickness_ = std::max(1, thickness); }
    void setRowStep(float step);
    void setScroll(float scroll);
    void resetScroll() { setScroll(0.0f); }
    float scroll() const { return scroll_; }
    float contentHeight() const { return content_height_; }
    float contentWidth() const { return content_width_; }
    float rowStep() const { return row_step_; }
    bool horizontal() const { return horizontal_; }
    // 横向滚动条当前是否正在被拖动。
    bool draggingScrollBar() const { return dragging_bar_; }

protected:
    // 输入帧入口：内容仍走绘制回调以兼容立即模式控件，滚动条拖动状态机只在此处理。
    void inputSelf(Ui& ui) override;
    void updateSelf(InputState& input, float dt) override;
    void drawSelf(Ui& ui) override;
    void endDraw(Ui& ui) override;

private:
    float clampedScroll(float value) const;
    bool horizontalBarVisible() const;
    // 横向滚动条轨道与滑块矩形，以及滑块可拖动行程。
    void horizontalBarRect(int* track_x, int* track_y, int* track_w, int* thumb_x, int* thumb_w,
                           int* travel) const;

    ContentPainter painter_;
    float content_height_ = 0.0f;
    float content_width_ = 0.0f;
    float row_step_ = 40.0f;
    float scroll_ = 0.0f;
    bool horizontal_ = false;
    int horizontal_bar_thickness_ = 2;
    bool dragging_bar_ = false;
    float bar_drag_offset_ = 0.0f;
};

}  // namespace core
}  // namespace cec
