#pragma once

#include <string>

#include "math/Math.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;
class LightSectionPanel;

// 物体面板（对象化控件树）：分类页签、基础物体放置与选中物体属性、光源子面板。
class ObjectSectionPanel : public core::UiNode {
public:
    explicit ObjectSectionPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorApp* app_ = nullptr;
    core::UiTab* tabs_[3] = {};
    core::UiSeparator* sep_top_ = nullptr;
    LightSectionPanel* light_panel_ = nullptr;
    core::UiHeader* custom_header_ = nullptr;
    core::UiLabel* custom_hint_ = nullptr;

    core::UiListRow* primitive_rows_[6] = {};
    core::UiPaint* primitive_icons_[6] = {};
    core::UiButton* no_placement_btn_ = nullptr;
    core::UiSlider* place_size_slider_ = nullptr;
    core::UiSeparator* sep_sel_ = nullptr;

    core::UiHeader* header_selection_ = nullptr;
    core::UiLabel* hint_labels_[3] = {};

    core::UiHeader* header_selected_ = nullptr;
    core::UiHeader* header_obj_name_ = nullptr;
    core::UiTextField* obj_name_field_ = nullptr;
    core::UiHeader* header_transform_ = nullptr;
    core::UiButton* transform_btns_[3] = {};
    core::UiHeader* header_position_ = nullptr;
    core::UiNumberField* pos_fields_[3] = {};
    core::UiHeader* header_rotation_ = nullptr;
    core::UiNumberField* rot_fields_[3] = {};
    core::UiHeader* header_scale_ = nullptr;
    core::UiNumberField* scale_fields_[3] = {};
    core::UiHeader* header_color_ = nullptr;
    core::UiColorPicker* obj_picker_ = nullptr;
    core::UiHeader* header_material_ = nullptr;
    core::UiCheckbox* mat_pbr_box_ = nullptr;
    core::UiCheckbox* mat_bake_box_ = nullptr;
    core::UiSlider* mat_metallic_ = nullptr;
    core::UiSlider* mat_roughness_ = nullptr;
    core::UiSlider* mat_occlusion_ = nullptr;
    core::UiSlider* mat_emission_ = nullptr;
    core::UiSlider* mat_cutoff_ = nullptr;
    core::UiTextField* mat_color_field_ = nullptr;
    core::UiTextField* mat_normal_field_ = nullptr;
    core::UiTextField* mat_orm_field_ = nullptr;
    std::string mat_color_text_, mat_normal_text_, mat_orm_text_;
    core::UiButton* delete_btn_ = nullptr;

    std::string obj_name_edit_;
    float rot_deg_[3] = {0.0f, 0.0f, 0.0f};
    int prim_icon_x_[6] = {};
    int prim_icon_y_[6] = {};
    core::Rgba prim_icon_color_[6] = {};
};

}  // namespace editor
}  // namespace cec