#pragma once

#include <string>
#include <vector>

#include "editor/EditorLeftSectionContext.h"
#include "i18n/I18n.h"
#include "scene/Vegetation.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {

// 地形面板子面板：植被浏览器。浏览/管理植被类型、网格体变体、显示铺设参数与风摆动画。
class VegetationBrowserView : public core::UiNode {
public:
    explicit VegetationBrowserView(EditorLeftSectionContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    enum ParamKind {
        DisplayDistance = 0,
        Density,
        MinScale,
        MaxScale,
        AnimSpeed,
        WindStrength,
        TriggerDistance,
        SparseDistance,
        ParamCount
    };

    struct AssetChoice {
        std::string id;
        std::string label;
        bool skeletal = false;
        bool builtin = false;
    };

    struct AnimationChoice {
        std::string id;
        std::string label;
    };

    void drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);
    void refreshAssetChoices();
    void refreshTriggerChoices();
    core::VegetationType* selectedType();
    std::string meshDisplayName(const std::string& id) const;
    void selectType(int index, bool start_paint);
    void createType();
    void requestDeleteType();
    void addMeshFromChoice(int choice);
    void removeMesh(int index);
    void applyParam(int kind, float value);
    void applyAnimationChoice(int index);
    void applyTriggerChoice(int index);
    void updateStaticText();
    void pushTypeUndo(Str label);

    EditorLeftSectionContext ctx_;
    core::UiScrollView* scroll_view_ = nullptr;

    core::UiHeader* type_header_ = nullptr;
    core::UiListRow* type_rows_[core::kMaxVegetationTypes] = {};
    core::UiButton* new_type_button_ = nullptr;
    core::UiButton* delete_type_button_ = nullptr;
    core::UiLabel* name_label_ = nullptr;
    core::UiTextField* name_field_ = nullptr;
    std::string name_edit_;
    std::string name_synced_;
    int name_type_id_ = -1;

    core::UiButton* paint_button_ = nullptr;
    core::UiButton* erase_button_ = nullptr;
    core::UiSlider* radius_slider_ = nullptr;
    core::UiLabel* brush_hint_ = nullptr;

    core::UiHeader* mesh_header_ = nullptr;
    core::UiLabel* mesh_label_ = nullptr;
    core::UiDropdown* mesh_dropdown_ = nullptr;
    core::UiListRow* mesh_rows_[core::kMaxVegetationMeshesPerType] = {};
    core::UiButton* mesh_remove_buttons_[core::kMaxVegetationMeshesPerType] = {};
    core::UiLabel* mesh_empty_hint_ = nullptr;

    core::UiHeader* params_header_ = nullptr;
    core::UiLabel* params_hint_ = nullptr;
    core::UiSlider* param_sliders_[ParamCount] = {};
    float param_values_[ParamCount] = {};
    float param_synced_[ParamCount] = {};
    int param_type_id_ = -1;
    bool param_dragging_ = false;

    core::UiCheckbox* align_checkbox_ = nullptr;
    core::UiCheckbox* shadow_checkbox_ = nullptr;
    core::UiCheckbox* collision_checkbox_ = nullptr;
    bool align_value_ = true;
    bool shadow_value_ = true;
    bool collision_value_ = false;
    core::UiLabel* collision_hint_ = nullptr;

    core::UiHeader* animation_header_ = nullptr;
    core::UiCheckbox* animation_checkbox_ = nullptr;
    core::UiLabel* animation_label_ = nullptr;
    core::UiDropdown* animation_dropdown_ = nullptr;
    core::UiLabel* trigger_label_ = nullptr;
    core::UiDropdown* trigger_dropdown_ = nullptr;
    core::UiSlider* animation_speed_slider_ = nullptr;
    core::UiSlider* wind_slider_ = nullptr;
    core::UiSlider* trigger_distance_slider_ = nullptr;
    core::UiLabel* animation_hint_ = nullptr;
    bool animation_value_ = false;
    int animation_choice_ = 0;
    int animation_synced_choice_ = 0;
    int trigger_choice_ = 2;
    int trigger_synced_choice_ = 2;
    int animation_sync_type_ = -1;

    core::UiLabel* footer_hint_ = nullptr;

    std::vector<AssetChoice> asset_choices_;
    std::vector<std::string> mesh_choice_labels_;
    std::vector<const char*> mesh_choice_ptrs_;
    int mesh_choice_ = -1;
    std::vector<AnimationChoice> animation_choices_;
    std::vector<std::string> animation_choice_labels_;
    std::vector<const char*> animation_choice_ptrs_;
    std::vector<std::string> trigger_choice_labels_;
    std::vector<const char*> trigger_choice_ptrs_;
    std::string seen_trigger_language_;
    bool asset_choices_loaded_ = false;
    unsigned long long seen_asset_revision_ = 0;
    std::string seen_asset_root_;
    int asset_choice_sync_ = -2;
};

}  // namespace editor
}  // namespace cec
