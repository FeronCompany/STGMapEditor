#pragma once

#include <vector>

#include "ui/UiNode.h"

#include "editor/EditorCanvasContext.h"

namespace cec {
namespace core {
class World;
}
namespace editor {

// 单个可添加的相邻空地块及其在世界空间中的共享边中点。
struct MapTileAddAnchor {
    int target_x = 0;
    int target_z = 0;
    float world_x = 0.0f;
    float world_z = 0.0f;
};

// 画布浮层节点（对象化）：工具提示徽标、光标坐标、提示文案，以及光源手柄与坐标轴指示器。
class CanvasOverlayPanel : public core::UiNode {
public:
    explicit CanvasOverlayPanel(EditorCanvasContext ctx);
    // 收集所有有效地块外露的相邻边；每条边对应一个只添加相邻一块地块的 + 号。
    static void collectTileAddAnchors(const core::World& world, std::vector<MapTileAddAnchor>* out_anchors);

protected:
    void beginDraw(core::Ui& ui) override;
    void endDraw(core::Ui& ui) override;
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
    static constexpr int kMaxExpandButtons = 256;
    core::UiButton* expand_buttons_[kMaxExpandButtons] = {};
    int expand_target_x_[kMaxExpandButtons] = {};
    int expand_target_z_[kMaxExpandButtons] = {};
    bool expand_target_valid_[kMaxExpandButtons] = {};
    core::UiLabel* expand_hint_label_ = nullptr;
    core::UiPaint* hud_paint_ = nullptr;
    core::UiMenu* viewport_menu_ = nullptr;
    std::string viewport_menu_items_[8];
    const char* viewport_menu_ptrs_[8] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    bool viewport_menu_checked_[8] = {false, false, false, false, false, false, false, false};

    int badge_x_ = 0;
    int badge_y_ = 0;
    int badge_w_ = 0;
    int badge_h_ = 0;
};

}  // namespace editor
}  // namespace cec
