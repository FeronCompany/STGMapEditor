#pragma once

#include <string>

#include "math/Math.h"
#include "scene/World.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;

// 光源面板（对象化控件树）：太阳方向/强度/色温、光源列表、选中光源属性编辑。
class LightSectionPanel : public core::UiNode {
public:
    explicit LightSectionPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    core::Light* selectedLight();
    void applyLightName(const std::string& value);
    void applyDirection();

    EditorApp* app_ = nullptr;
    core::UiHeader* header_sun_ = nullptr;
    core::UiButton* place_sun_button_ = nullptr;
    core::UiButton* delete_sun_button_ = nullptr;
    core::UiSlider* latitude_slider_ = nullptr;
    core::UiSlider* longitude_slider_ = nullptr;
    core::UiSlider* time_slider_ = nullptr;
    core::UiSlider* intensity_slider_ = nullptr;
    core::UiSlider* scatter_slider_ = nullptr;
    core::UiHeader* header_rays_ = nullptr;
    core::UiSlider* rays_slider_ = nullptr;
    core::UiSlider* ray_length_slider_ = nullptr;
    core::UiSlider* ray_density_slider_ = nullptr;
    core::UiHeader* header_sun_tint_ = nullptr;
    core::UiColorSwatch* sun_swatches_[4] = {};
    core::UiColorPicker* sun_picker_ = nullptr;
    core::UiHeader* header_sky_ = nullptr;
    core::UiButton* add_sky_button_ = nullptr;
    core::UiLabel* hint_sky_pick_ = nullptr;
    core::UiButton* delete_sky_button_ = nullptr;
    core::UiSlider* cloud_size_slider_ = nullptr;
    core::UiSlider* cloud_density_slider_ = nullptr;
    core::UiSlider* cloud_thickness_slider_ = nullptr;
    core::UiSlider* cloud_clarity_slider_ = nullptr;
    core::UiHeader* header_cloud_tint_ = nullptr;
    core::UiColorSwatch* cloud_swatches_[4] = {};
    core::UiColorPicker* cloud_picker_ = nullptr;
    core::UiSeparator* separator_ = nullptr;
    core::UiHeader* header_lights_ = nullptr;
    core::UiListRow* type_rows_[3] = {};
    core::UiPaint* type_icons_[3] = {};
    core::UiHeader* header_light_type_ = nullptr;
    core::UiLabel* light_type_label_ = nullptr;
    core::UiHeader* header_light_name_ = nullptr;
    core::UiTextField* light_name_field_ = nullptr;
    core::UiHeader* header_position_ = nullptr;
    core::UiNumberField* light_pos_fields_[3] = {};
    core::UiSlider* light_intensity_slider_ = nullptr;
    core::UiSlider* light_radius_slider_ = nullptr;
    core::UiSlider* light_attenuation_slider_ = nullptr;
    core::UiSlider* light_cone_slider_ = nullptr;
    core::UiHeader* header_light_direction_ = nullptr;
    core::UiNumberField* light_dir_fields_[3] = {};
    core::UiLabel* hint_light_gizmo_ = nullptr;
    core::UiHeader* header_color_ = nullptr;
    core::UiColorSwatch* light_swatches_[4] = {};
    core::UiColorPicker* light_picker_ = nullptr;
    core::UiButton* delete_light_button_ = nullptr;
    core::UiCheckbox* show_gizmos_box_ = nullptr;

    std::string light_name_edit_;
    core::Vec3 sun_swatch_colors_[4];
    core::Vec3 light_swatch_colors_[4];
    core::Vec3 cloud_swatch_colors_[4];
    float dir_[3] = {0.0f, 0.0f, 0.0f};
    int type_icon_x_[3] = {0, 0, 0};
    int type_icon_y_[3] = {0, 0, 0};
    core::Rgba type_icon_color_[3] = {};
};

}  // namespace editor
}  // namespace cec