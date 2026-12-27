#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "math/Math.h"
#include "scene/World.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {
class Actor;
class Component;
class ColliderComponent;
}  // namespace core
namespace editor {

struct EditorContext;
class LightSectionPanel;

// 独立“参数面板”：统一承载各类参数的子面板（选中物体属性、物理、区域属性），
// 并内嵌光源/太阳/天空参数子面板（LightSectionPanel）。
// 选中 Actor 后，组件参数按对象所属类的组件层级递归展开。
class ParamPanel : public core::UiNode {
public:
    explicit ParamPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    enum class Mode { Empty, Object, Light, Region };

    struct ComponentUiState {
        bool collapsed = false;
        int mesh_index = -1;
        int mesh_synced = -1;
        std::string mesh_synced_asset;
        unsigned long long mesh_list_revision = 0;
        std::string mesh_search;
        int material_slot = 0;
        int material_index = -1;
        unsigned long long material_revision = 0;
        std::string material_synced_id;
        int sound_audio_index = -1;
        std::string sound_audio_synced_ref;
        std::string sound_audio_search;
    };

    core::Actor* selectedActor() const;
    float computeAutoMass(core::Actor* actor);
    float computeTotalVolume(core::Actor* actor);
    void finishScroll(core::Ui& ui, int content_end, int scroll_top, int panel_bottom);
    void hideObjectWidgets();
    void hideRegionWidgets();
    core::RegionInfo* findActiveRegion();
    void applyRegionName(const std::string& name);
    void applyRegionColorFromRgb();
    void rebuildMaterialItems();
    void refreshMeshItems();
    // 刷新选中 Actor 所属类的默认模板 Actor 与默认组件顺序，用于比较参数并显示撤回箭头。
    void refreshClassDefaults(const core::Actor* actor);
    // 递归展开 Actor 组件树并绘制各组件参数（局部变换、网格体/材质槽、碰撞体参数等）。
    void drawComponentTree(core::Ui& ui, core::Actor* actor, int cx, int& cy, int cw, int scroll_top,
                           int panel_bottom);

    EditorContext& ctx_;
    LightSectionPanel* light_panel_ = nullptr;
    core::UiLabel* empty_hint_ = nullptr;

    // 选中物体基础参数子面板（名称/变换/物理/类编辑器入口/删除）。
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

    // 组件参数树状态与材质/网格体下拉条目缓存。
    std::map<const core::Component*, ComponentUiState> component_states_;
    int component_state_actor_id_ = -1;
    // 统一网格体选择列表：内置图元在前，项目静态网格体在后。
    std::vector<std::string> component_mesh_labels_;
    std::vector<std::string> component_mesh_search_items_;
    std::vector<std::string> component_mesh_details_;
    std::vector<std::string> component_mesh_asset_paths_;
    unsigned long long mesh_list_revision_ = 0;
    std::string mesh_list_root_;
    std::vector<std::string> mat_item_labels_;
    std::vector<std::string> mat_item_ids_;
    std::vector<const char*> mat_item_ptrs_;
    unsigned long long mat_list_revision_ = 0;

    // 选中 Actor 所属类的默认模板缓存（用于“恢复类默认参数”比较）。
    std::shared_ptr<core::Actor> class_default_actor_;
    std::vector<const core::Component*> class_default_components_;
    std::string class_default_type_key_;
    int class_default_actor_id_ = -1;
    unsigned long long class_default_revision_ = 0;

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

    float scroll_ = 0.0f;
    int content_height_ = 0;
    int scroll_key_ = -1;
};

}  // namespace editor
}  // namespace cec
