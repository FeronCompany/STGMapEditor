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
    void setRowStep(float step);
    void setScroll(float scroll);
    void resetScroll() { setScroll(0.0f); }
    float scroll() const { return scroll_; }
    float contentHeight() const { return content_height_; }
    float contentWidth() const { return content_width_; }
    float rowStep() const { return row_step_; }
    bool horizontal() const { return horizontal_; }

protected:
    void updateSelf(InputState& input, float dt) override;
    void drawSelf(Ui& ui) override;
    void endDraw(Ui& ui) override;

private:
    float clampedScroll(float value) const;

    ContentPainter painter_;
    float content_height_ = 0.0f;
    float content_width_ = 0.0f;
    float row_step_ = 40.0f;
    float scroll_ = 0.0f;
    bool horizontal_ = false;
};

}  // namespace core
}  // namespace cec
