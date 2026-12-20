#pragma once

#include <string>
#include <vector>

#include "math/Math.h"
#include "scene/World.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {
class Actor;
class ColliderComponent;
}  // namespace core
namespace editor {

class EditorApp;
class LightSectionPanel;

// 独立“参数面板”：统一承载各类参数的子面板（选中物体属性、材质、碰撞体、物理、区域属性），
// 并内嵌光源/太阳/天空参数子面板（LightSectionPanel）。
class ParamPanel : public core::UiNode {
public:
    explicit ParamPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    enum class Mode { Empty, Object, Light, Region };

    core::Actor* selectedActor() const;
    // 取当前选中碰撞体；同时输出碰撞体总数与夹取后的下标。
    core::ColliderComponent* selectedCollider(int* out_count, int* out_index);
    float computeAutoMass(core::Actor* actor);
    float computeTotalVolume(core::Actor* actor);
    void finishScroll(core::Ui& ui, int content_end, int scroll_top, int panel_bottom);
    void hideObjectWidgets();
    void hideRegionWidgets();
    core::RegionInfo* findActiveRegion();
    void applyRegionName(const std::string& name);
    void applyRegionColorFromRgb();

    EditorApp* app_ = nullptr;
    LightSectionPanel* light_panel_ = nullptr;
    core::UiLabel* empty_hint_ = nullptr;

    // 选中物体参数子面板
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
    // 新材质系统：材质槽选择与编辑入口。
    core::UiLabel* mat_slot_label_ = nullptr;
    core::UiDropdown* mat_slot_dd_ = nullptr;
    core::UiButton* mat_edit_btn_ = nullptr;
    std::vector<std::string> mat_item_labels_;
    std::vector<std::string> mat_item_ids_;
    std::vector<const char*> mat_item_ptrs_;
    int mat_slot_index_ = -1;
    unsigned long long mat_list_revision_ = 0;
    void rebuildMaterialItems();

    core::UiHeader* header_collider_ = nullptr;
    core::UiLabel* collider_info_ = nullptr;
    core::UiButton* collider_prev_ = nullptr;
    core::UiButton* collider_next_ = nullptr;
    core::UiButton* collider_add_ = nullptr;
    core::UiButton* collider_remove_ = nullptr;
    core::UiCheckbox* col_trigger_ = nullptr;
    core::UiSlider* col_friction_s_ = nullptr;
    core::UiSlider* col_friction_d_ = nullptr;
    core::UiSlider* col_restitution_ = nullptr;
    float col_friction_s_value_ = 0.6f;
    float col_friction_d_value_ = 0.5f;
    float col_restitution_value_ = 0.1f;

    core::UiHeader* header_physics_ = nullptr;
    core::UiCheckbox* phys_enable_ = nullptr;
    core::UiLabel* phys_hint_ = nullptr;
    core::UiButton* phys_motion_btns_[3] = {};
    core::UiCheckbox* phys_manual_mass_ = nullptr;
    core::UiNumberField* phys_mass_ = nullptr;
    core::UiSlider* phys_lin_damp_ = nullptr;
    core::UiSlider* phys_ang_damp_ = nullptr;
    core::UiCheckbox* phys_lock_ = nullptr;
    core::UiNumberField* phys_iv_[3] = {};
    core::UiNumberField* phys_iav_[3] = {};
    float phys_mass_value_ = 0.0f;
    float phys_lin_damp_value_ = 0.0f;
    float phys_ang_damp_value_ = 0.05f;
    float phys_iv_value_[3] = {0.0f, 0.0f, 0.0f};
    float phys_iav_value_[3] = {0.0f, 0.0f, 0.0f};

    core::UiButton* class_editor_btn_ = nullptr;
    core::UiButton* delete_btn_ = nullptr;
    std::string obj_name_edit_;
    float rot_deg_[3] = {0.0f, 0.0f, 0.0f};
    float obj_pos_value_[3] = {0.0f, 0.0f, 0.0f};
    float obj_scale_value_[3] = {1.0f, 1.0f, 1.0f};

    // 选区/行政区参数子面板
    core::UiHeader* header_region_name_ = nullptr;
    core::UiTextField* region_name_field_ = nullptr;
    core::UiHeader* header_region_color_ = nullptr;
    core::UiColorPicker* region_color_picker_ = nullptr;
    core::UiHeader* header_region_rgb_ = nullptr;
    core::UiNumberField* region_rgb_fields_[3] = {};
    core::UiButton* delete_region_button_ = nullptr;
    std::string name_edit_;
    float rgb_[3] = {0.0f, 0.0f, 0.0f};
    core::Vec3 picker_color_{};
    int picker_region_id_ = 0;

    int collider_index_ = 0;
    float scroll_ = 0.0f;
    int content_height_ = 0;
    int scroll_key_ = -1;
};

}  // namespace editor
}  // namespace cec
