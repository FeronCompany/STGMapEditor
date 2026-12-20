#pragma once

#include <string>

#include "math/Math.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;

// 左侧“物体”工具面板（对象化控件树）：承载基础物体放置区（几何体 / 物理 / 光源分类）；
// 光源已并入基础物体面板，点光源/圆锥光源/定向光源作为独立分类存在；
// 各类物体、光源、太阳等参数子面板统一位于独立“参数面板”（ParamPanel）。
class ObjectSectionPanel : public core::UiNode {
public:
    explicit ObjectSectionPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    EditorApp* app_ = nullptr;
    core::UiTab* tabs_[2] = {};
    core::UiSeparator* sep_top_ = nullptr;
    core::UiHeader* custom_header_ = nullptr;
    core::UiLabel* custom_hint_ = nullptr;
    core::UiButton* create_class_btn_ = nullptr;
    core::UiButton* reload_project_btn_ = nullptr;
    static constexpr int kCustomRows = 32;
    core::UiListRow* custom_rows_[kCustomRows] = {};
    std::string custom_row_keys_[kCustomRows];
    float custom_scroll_ = 0.0f;
    bool class_menu_open_ = false;
    std::string class_menu_key_;
    int class_menu_x_ = 0;
    int class_menu_y_ = 0;
    // 基础物体面板内的“光源”分类：展开后统一列出点光源 / 圆锥光源 / 定向光源。
    core::UiCollapseHeader* cat_lights_ = nullptr;
    bool light_expanded_ = true;
    core::UiListRow* light_type_rows_[3] = {};
    core::UiPaint* light_type_icons_[3] = {};
    int light_type_icon_x_[3] = {};
    int light_type_icon_y_[3] = {};
    core::Rgba light_type_icon_color_[3] = {};

    core::UiCollapseHeader* cat_geometry_ = nullptr;
    core::UiCollapseHeader* cat_physics_ = nullptr;
    core::UiListRow* primitive_rows_[6] = {};
    core::UiPaint* primitive_icons_[6] = {};
    core::UiListRow* collision_volume_row_ = nullptr;
    core::UiPaint* collision_volume_icon_ = nullptr;
    int collision_icon_x_ = 0;
    int collision_icon_y_ = 0;
    core::Rgba collision_icon_color_{};
    core::UiButton* no_placement_btn_ = nullptr;
    core::UiSlider* place_size_slider_ = nullptr;
    core::UiSeparator* sep_sel_ = nullptr;

    int prim_icon_x_[6] = {};
    int prim_icon_y_[6] = {};
    core::Rgba prim_icon_color_[6] = {};
};

}  // namespace editor
}  // namespace cec
