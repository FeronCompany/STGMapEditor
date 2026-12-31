#pragma once

#include "ui/UiNode.h"

#include "editor/EditorCanvasContext.h"

namespace cec {
namespace editor {


// 画布浮层节点（对象化）：工具提示徽标、光标坐标、提示文案，以及光源手柄与坐标轴指示器。
class CanvasOverlayPanel : public core::UiNode {
public:
    explicit CanvasOverlayPanel(EditorCanvasContext ctx);

protected:
    void inputSelf(core::Ui& ui) override;
    void drawSelf(core::Ui& ui) override;

private:
    EditorCanvasContext ctx_;
    core::UiPaint* screen_log_paint_ = nullptr;
    core::UiPaint* hint_badge_ = nullptr;
    core::UiLabel* hint_label_ = nullptr;
    core::UiLabel* cursor_label_ = nullptr;
    core::UiLabel* warning_label_ = nullptr;
    core::UiPaint* sun_icon_paint_ = nullptr;
    core::UiPaint* light_icon_paint_ = nullptr;
    core::UiPaint* sound_source_icon_paint_ = nullptr;
    core::UiPaint* gizmo_paint_ = nullptr;
    core::UiPaint* camera_icon_paint_ = nullptr;
    core::UiPaint* camera_handle_paint_ = nullptr;
    core::UiMenu* viewport_menu_ = nullptr;
    std::string viewport_menu_items_[7];
    const char* viewport_menu_ptrs_[7] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    bool viewport_menu_checked_[7] = {false, false, false, false, false, false, false};

    int badge_x_ = 0;
    int badge_y_ = 0;
    int badge_w_ = 0;
    int badge_h_ = 0;
};

}  // namespace editor
}  // namespace cec
