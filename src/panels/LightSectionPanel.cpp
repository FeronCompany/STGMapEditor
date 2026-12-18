#include "panels/LightSectionPanel.h"

#include <memory>
#include <string>

#include "app/EditorApp.h"
#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_lightsection {

const Str kLightTypeLabels[3] = {Str::LightTypePoint, Str::LightTypeSpot, Str::LightTypeDirectional};

core::Vec3 safeLightDirection(const core::Vec3& direction) {
    const float len = core::length(direction);
    if (len <= 1e-5f) return core::Vec3(0.0f, -1.0f, 0.0f);
    return direction * (1.0f / len);
}

}  // namespace detail_lightsection
using namespace detail_lightsection;

LightSectionPanel::LightSectionPanel(EditorApp* app) : app_(app) {
    for (int i = 0; i < 4; ++i) {
        sun_swatch_colors_[i] = kSunPresets[i];
        light_swatch_colors_[i] = kLightPresets[i];
        cloud_swatch_colors_[i] = kCloudPresets[i];
    }

    header_sun_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    place_sun_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    place_sun_button_->setOnClick([this]() {
        core::DirectionalLight& sun = app_->world_.sun();
        if (sun.enabled) return;  // 每个地图只能布置一个太阳
        app_->pushUndo(Str::UndoPlaceSun);
        sun.enabled = true;
        if (!app_->world_.sky().enabled) {
            // 布置太阳时一并补上天空效果，保证与原有效果一致（之后仍可单独删除/添加天空）。
            app_->world_.sky().enabled = true;
            app_->sky_last_state_ = app_->world_.sky();
            app_->sky_change_active_ = false;
        }
        app_->applySolarDirection();
        app_->selected_object_id_ = 0;
        app_->selected_light_ = -1;
        app_->light_axes_hidden_ = false;
        app_->sky_selected_ = false;
        app_->sun_selected_ = true;
        app_->sun_last_state_ = app_->world_.sun();
        app_->setStatus(tr(Str::StatusSunPlaced));
    });
    delete_sun_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_sun_button_->setOnClick([this]() { app_->deleteSun(); });
    latitude_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, -90.0f, 90.0f)));
    longitude_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, -180.0f, 180.0f)));
    time_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 24.0f)));
    intensity_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 8.0f)));
    scatter_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 1.0f)));
    rays_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 1.0f)));
    ray_length_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 1.0f)));
    ray_density_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 1.0f)));
    header_rays_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    header_sun_tint_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 4; ++i) {
        core::UiColorSwatch* swatch = static_cast<core::UiColorSwatch*>(
            addChild(std::make_unique<core::UiColorSwatch>(&sun_swatch_colors_[i])));
        sun_swatches_[i] = swatch;
        swatch->setOnClick([this, i]() { app_->world_.sun().color = kSunPresets[i]; });
    }
    sun_picker_ = static_cast<core::UiColorPicker*>(addChild(std::make_unique<core::UiColorPicker>(nullptr)));

    // 天空效果（含云层）：整体可添加/删除，云层参数全部可调。
    header_sky_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    add_sky_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    add_sky_button_->setOnClick([this]() {
        core::SkyEffect& sky = app_->world_.sky();
        if (sky.enabled) return;  // 每个地图只能添加一个天空效果
        app_->pushUndo(Str::UndoAddSky);
        sky.enabled = true;
        app_->sky_last_state_ = app_->world_.sky();
        app_->sky_change_active_ = false;
        // 添加后立即选中天空效果，直接在面板中编辑云层参数。
        app_->selected_object_id_ = 0;
        app_->selected_light_ = -1;
        app_->sun_selected_ = false;
        app_->sun_direction_active_ = false;
        app_->sun_drag_ring_ = -1;
        app_->sun_hover_ring_ = -1;
        app_->light_axes_hidden_ = false;
        app_->sky_selected_ = true;
        app_->setStatus(tr(Str::StatusSkyAdded));
    });
    hint_sky_pick_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    delete_sky_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_sky_button_->setOnClick([this]() { app_->deleteSky(); });
    cloud_size_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.2f, 3.0f)));
    cloud_density_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 1.0f)));
    cloud_thickness_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 1.0f)));
    cloud_clarity_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 1.0f)));
    header_cloud_tint_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 4; ++i) {
        core::UiColorSwatch* swatch = static_cast<core::UiColorSwatch*>(
            addChild(std::make_unique<core::UiColorSwatch>(&cloud_swatch_colors_[i])));
        cloud_swatches_[i] = swatch;
        swatch->setOnClick([this, i]() { app_->world_.sky().clouds.color = kCloudPresets[i]; });
    }
    cloud_picker_ = static_cast<core::UiColorPicker*>(addChild(std::make_unique<core::UiColorPicker>(nullptr)));

    separator_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    header_lights_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));

    for (int i = 0; i < 3; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
        type_rows_[i] = row;
        row->setOnClick([this, i]() {
            const core::LightType type = static_cast<core::LightType>(i);
            const bool add_placing = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Light;
            if (add_placing && app_->place_light_type_ == type) {
                app_->place_enabled_ = false;
                app_->setStatus(tr(Str::StatusReady));
            } else {
                app_->place_enabled_ = true;
                app_->object_category_ = ObjectCategory::Light;
                app_->place_light_type_ = type;
                app_->setStatus(tr(Str::HintPlaceLight));
            }
        });
        core::UiPaint* icon = static_cast<core::UiPaint*>(
            addChild(std::make_unique<core::UiPaint>([this, i](core::Ui& ui) {
                drawLightTypeIcon(ui, static_cast<core::LightType>(i), type_icon_x_[i], type_icon_y_[i],
                                  type_icon_color_[i]);
            })));
        type_icons_[i] = icon;
    }

    header_light_type_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    light_type_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    header_light_name_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    light_name_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&light_name_edit_)));
    light_name_field_->setOnChange([this](const std::string& value) { applyLightName(value); });

    header_position_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        light_pos_fields_[i] = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(nullptr, -2048.0f, 2048.0f)));
    }

    light_intensity_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.2f, 16.0f)));
    light_radius_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 5.0f, 100.0f)));
    light_attenuation_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.25f, 4.0f)));
    light_cone_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 5.0f, 80.0f)));
    cast_shadow_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", true)));
    cast_shadow_box_->setOnChange([this](bool enabled) {
        if (auto* light = selectedLight()) light->cast_shadows = enabled;
    });
    shadow_priority_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.25f, 4.0f)));

    header_light_direction_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&dir_[i], -1.0f, 1.0f)));
        light_dir_fields_[i] = field;
        field->setOnChange([this](float) { applyDirection(); });
    }

    hint_light_gizmo_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
    header_color_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 4; ++i) {
        core::UiColorSwatch* swatch = static_cast<core::UiColorSwatch*>(
            addChild(std::make_unique<core::UiColorSwatch>(&light_swatch_colors_[i])));
        light_swatches_[i] = swatch;
        swatch->setOnClick([this, i]() {
            core::Light* light = selectedLight();
            if (light) light->color = kLightPresets[i];
        });
    }
    light_picker_ = static_cast<core::UiColorPicker*>(addChild(std::make_unique<core::UiColorPicker>(nullptr)));

    delete_light_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_light_button_->setOnClick([this]() { app_->deleteSelectedLight(); });

    show_gizmos_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    show_gizmos_box_->setOnChange([this](bool value) { app_->show_light_gizmos_ = value; });

    sun_physical_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    sun_physical_box_->setOnChange([this](bool value) { app_->world_.sun().physical = value; });
    sun_lux_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 1000.0f, 100000.0f)));
    sun_kelvin_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 2000.0f, 12000.0f)));
    sun_diameter_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.1f, 10.0f)));
    light_physical_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    light_physical_box_->setOnChange([this](bool value) { if (auto* l = selectedLight()) l->physical = value; });
    light_candela_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 1.0f, 5000.0f)));
    light_kelvin_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 2000.0f, 12000.0f)));
    light_source_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.01f, 2.0f)));
    light_inner_cone_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 1.0f, 80.0f)));
    sky_independent_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    sky_independent_box_->setOnChange([this](bool value) { app_->world_.sky().independent = value; });
    sky_strength_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 4.0f)));
    sky_rotation_slider_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 360.0f)));
    sky_env_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&sky_env_edit_)));
    sky_env_field_->setOnChange([this](const std::string& value) { app_->world_.sky().environment_map = value; });
    header_probe_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    probe_bake_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    probe_bake_button_->setOnClick([this]() {
        auto& world = app_->world_;
        world.probes.begin(world, app_->camera_.target, std::max(world.terrain().sizeX(), world.terrain().sizeZ()) * 0.45f);
    });
    probe_local_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    probe_local_button_->setOnClick([this]() {
        auto& world = app_->world_;
        world.probes.begin(world, app_->camera_.target, std::min(world.terrain().sizeX(), world.terrain().sizeZ()) * 0.15f, true);
    });
    probe_cancel_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    probe_cancel_button_->setOnClick([this]() { app_->world_.probes.cancel(); });
    probe_status_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
}

core::Light* LightSectionPanel::selectedLight() {
    const int count = static_cast<int>(app_->world_.lights().size());
    if (count <= 0 || app_->selected_light_ < 0 || app_->selected_light_ >= count) return nullptr;
    return &app_->world_.lights()[static_cast<size_t>(app_->selected_light_)];
}

void LightSectionPanel::applyLightName(const std::string& value) {
    core::Light* light = selectedLight();
    if (!light) return;
    const std::string trimmed = trimName(value);
    if (trimmed.empty()) {
        app_->setStatus(tr(Str::StatusNameEmpty));
    } else if (app_->world_.isNameTaken(trimmed, -1, app_->selected_light_)) {
        app_->setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
    } else if (trimmed != light->name) {
        app_->pushUndo(Str::UndoRenameLight);
        light->name = trimmed;
        app_->setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
    }
}

void LightSectionPanel::applyDirection() {
    core::Light* light = selectedLight();
    if (!light) return;
    light->direction = safeLightDirection(core::Vec3(dir_[0], dir_[1], dir_[2]));
}

void LightSectionPanel::drawSelf(core::Ui& ui) {
    const int cx = app_->left_panel_.x + 14;
    const int cw = app_->left_panel_.w - 28;
    int cy = app_->docker_content_y_ + 32;

    const bool has_sun = app_->world_.sun().enabled;
    const bool sun_selected = has_sun && app_->sun_selected_;

    // 太阳参数控件仅在选中太阳时显示；未布置太阳时顶部只显示“布置太阳”按钮。
    latitude_slider_->visible = sun_selected;
    longitude_slider_->visible = sun_selected;
    time_slider_->visible = sun_selected;
    intensity_slider_->visible = sun_selected;
    scatter_slider_->visible = sun_selected;
    header_rays_->visible = sun_selected;
    rays_slider_->visible = sun_selected;
    ray_length_slider_->visible = sun_selected;
    ray_density_slider_->visible = sun_selected;
    header_sun_tint_->visible = sun_selected;
    for (int i = 0; i < 4; ++i) sun_swatches_[i]->visible = sun_selected;
    sun_picker_->visible = sun_selected;
    delete_sun_button_->visible = sun_selected;
    header_sun_->visible = (!has_sun) || sun_selected;
    place_sun_button_->visible = !has_sun;

    if (!has_sun) {
        header_sun_->setBounds(cx, cy, cw, 0);
        header_sun_->setText(tr(Str::HeaderSun));
        cy += 16;
        place_sun_button_->setBounds(cx, cy, cw, 24);
        place_sun_button_->setLabel(tr(Str::ButtonPlaceSun));
        cy += 34;
    }

    separator_->visible = !has_sun;
    if (!has_sun) {
        separator_->setBounds(cx, cy, cw, 1);
        cy += 8;
    }

    const int light_count = static_cast<int>(app_->world_.lights().size());
    header_lights_->setBounds(cx, cy, cw, 0);
    header_lights_->setText(trf(Str::HeaderPointLights, light_count));
    cy += 18;

    const bool add_placing = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Light;
    for (int i = 0; i < 3; ++i) {
        const core::LightType type = static_cast<core::LightType>(i);
        const bool active = add_placing && app_->place_light_type_ == type;
        type_rows_[i]->setBounds(cx, cy, cw, 20);
        type_rows_[i]->setLabel(tr(kLightTypeLabels[i]));
        type_rows_[i]->setActive(active);
        type_icon_x_[i] = cx + 12;
        type_icon_y_[i] = cy + 3;
        type_icon_color_[i] = active ? theme::palette().text_on_active : theme::palette().text_dim;
        cy += 22;
    }

    core::Light* light = selectedLight();
    const bool has_selected = light != nullptr && !sun_selected;
    const bool is_spot = has_selected && light->type == core::LightType::Spot;
    const bool has_dir = has_selected && light->type != core::LightType::Point;

    header_light_type_->visible = has_selected;
    light_type_label_->visible = has_selected;
    header_light_name_->visible = has_selected;
    light_name_field_->visible = has_selected;
    header_position_->visible = has_selected;
    for (int i = 0; i < 3; ++i) light_pos_fields_[i]->visible = has_selected;
    light_intensity_slider_->visible = has_selected;
    light_radius_slider_->visible = has_selected;
    light_attenuation_slider_->visible = has_selected;
    light_cone_slider_->visible = is_spot;
    cast_shadow_box_->visible = has_selected;
    shadow_priority_slider_->visible = has_selected && light->cast_shadows;
    header_light_direction_->visible = has_dir;
    for (int i = 0; i < 3; ++i) light_dir_fields_[i]->visible = has_dir;
    hint_light_gizmo_->visible = has_selected;
    header_color_->visible = has_selected;
    for (int i = 0; i < 4; ++i) light_swatches_[i]->visible = has_selected;
    light_picker_->visible = has_selected;
    delete_light_button_->visible = has_selected;
    const bool sun_physical = app_->world_.sun().physical;
    const bool sky_independent = app_->world_.sky().independent;
    sun_physical_box_->visible = sun_selected;
    sun_lux_slider_->visible = sun_selected && sun_physical;
    sun_kelvin_slider_->visible = sun_selected && sun_physical;
    sun_diameter_slider_->visible = sun_selected && sun_physical;
    light_physical_box_->visible = has_selected;
    light_candela_slider_->visible = has_selected && light->physical;
    light_kelvin_slider_->visible = has_selected && light->physical;
    light_source_slider_->visible = has_selected && light->physical;
    light_inner_cone_slider_->visible = has_selected && light->physical && is_spot;
    probe_bake_button_->visible = probe_local_button_->visible = probe_cancel_button_->visible = true;

    if (sun_selected) {
        // 太阳参数面板：展示位置与物体/光源属性面板一致（位于光源列表/类型下方）。
        header_sun_->setBounds(cx, cy, cw, 0);
        header_sun_->setText(tr(Str::HeaderSun));
        cy += 16;

        latitude_slider_->setBounds(cx, cy, cw, 30);
        latitude_slider_->setLabel(tr(Str::SliderSunLatitude));
        latitude_slider_->setSuffix("°");
        latitude_slider_->setRange(-90.0f, 90.0f);
        latitude_slider_->setValue(&app_->sun_latitude_);
        cy += 32;

        longitude_slider_->setBounds(cx, cy, cw, 30);
        longitude_slider_->setLabel(tr(Str::SliderSunLongitude));
        longitude_slider_->setSuffix("°");
        longitude_slider_->setRange(-180.0f, 180.0f);
        longitude_slider_->setValue(&app_->sun_longitude_);
        cy += 32;

        time_slider_->setBounds(cx, cy, cw, 30);
        time_slider_->setLabel(tr(Str::SliderSunTime));
        time_slider_->setSuffix(" h");
        time_slider_->setRange(0.0f, 24.0f);
        time_slider_->setValue(&app_->sun_time_);
        cy += 32;

        intensity_slider_->setBounds(cx, cy, cw, 30);
        intensity_slider_->setLabel(tr(Str::SliderIntensity));
        intensity_slider_->setSuffix("");
        intensity_slider_->setRange(0.0f, 8.0f);
        intensity_slider_->setValue(&app_->world_.sun().intensity);
        cy += 32;

        scatter_slider_->setBounds(cx, cy, cw, 30);
        scatter_slider_->setLabel(tr(Str::SliderSunScatter));
        scatter_slider_->setSuffix("");
        scatter_slider_->setRange(0.0f, 1.0f);
        scatter_slider_->setValue(&app_->world_.sun().scatter);
        cy += 32;

        // 光芒参数分组：用线框围起来（强度 / 长度 / 密度）。
        const int rays_box_y = cy;
        header_rays_->setBounds(cx + 8, cy + 4, cw - 16, 0);
        header_rays_->setText(tr(Str::HeaderSunRays));
        cy += 18;

        rays_slider_->setBounds(cx + 8, cy, cw - 16, 30);
        rays_slider_->setLabel(tr(Str::SliderSunRays));
        rays_slider_->setSuffix("");
        rays_slider_->setRange(0.0f, 1.0f);
        rays_slider_->setValue(&app_->world_.sun().rays);
        cy += 32;

        ray_length_slider_->setBounds(cx + 8, cy, cw - 16, 30);
        ray_length_slider_->setLabel(tr(Str::SliderSunRayLength));
        ray_length_slider_->setSuffix("");
        ray_length_slider_->setRange(0.0f, 1.0f);
        ray_length_slider_->setValue(&app_->world_.sun().ray_length);
        cy += 32;

        ray_density_slider_->setBounds(cx + 8, cy, cw - 16, 30);
        ray_density_slider_->setLabel(tr(Str::SliderSunRayDensity));
        ray_density_slider_->setSuffix("");
        ray_density_slider_->setRange(0.0f, 1.0f);
        ray_density_slider_->setValue(&app_->world_.sun().ray_density);
        cy += 32;

        const int rays_box_h = cy - rays_box_y;
        ui.fill(cx, rays_box_y, cw, rays_box_h, theme::palette().panel_bg_soft);
        ui.stroke(cx, rays_box_y, cw, rays_box_h, theme::palette().panel_border);

        header_sun_tint_->setBounds(cx, cy, cw, 0);
        header_sun_tint_->setText(tr(Str::HeaderSunTint));
        cy += 14;

        for (int i = 0; i < 4; ++i) sun_swatches_[i]->setBounds(cx + i * 30, cy, 24, 18);
        sun_picker_->setBounds(cx + 4 * 30 + 4, cy, 24, 18);
        sun_picker_->setColor(&app_->world_.sun().color);
        cy += 22;

        auto& sun = app_->world_.sun();
        sun_physical_box_->setLabel(tr(Str::PhysicsEnabled));
        sun_physical_box_->setValue(sun.physical);
        sun_physical_box_->setBounds(cx, cy, cw, 18); cy += 22;
        if (sun.physical) {
            sun_lux_slider_->setBounds(cx, cy, cw, 26); sun_lux_slider_->setLabel(tr(Str::PhysicsLux));
            sun_lux_slider_->setRange(1000.0f, 100000.0f); sun_lux_slider_->setValue(&sun.lux); cy += 28;
            sun_kelvin_slider_->setBounds(cx, cy, cw, 26); sun_kelvin_slider_->setLabel(tr(Str::PhysicsKelvin));
            sun_kelvin_slider_->setRange(2000.0f, 12000.0f); sun_kelvin_slider_->setValue(&sun.kelvin); cy += 28;
            sun_diameter_slider_->setBounds(cx, cy, cw, 26); sun_diameter_slider_->setLabel(tr(Str::SunDiameter));
            sun_diameter_slider_->setRange(0.1f, 10.0f); sun_diameter_slider_->setValue(&sun.angular_diameter); cy += 28;
        }
        delete_sun_button_->setBounds(cx, cy, cw, 22);
        delete_sun_button_->setLabel(tr(Str::ButtonDeleteSun));
        cy += 30;
    } else if (has_selected) {
        header_light_type_->setBounds(cx, cy, cw, 0);
        header_light_type_->setText(tr(Str::HeaderLightType));
        cy += 16;
        light_type_label_->setBounds(cx, cy, cw, 0);
        light_type_label_->setText(tr(kLightTypeLabels[static_cast<int>(light->type)]));
        cy += 18;

        header_light_name_->setBounds(cx, cy, cw, 0);
        header_light_name_->setText(tr(Str::HeaderLightName));
        cy += 16;
        light_name_edit_ = light->name;
        light_name_field_->setBounds(cx, cy, cw, 20);
        cy += 24;

        const int fw = (cw - 12) / 3;
        header_position_->setBounds(cx, cy, cw, 0);
        header_position_->setText(tr(Str::HeaderPosition));
        cy += 16;
        light_pos_fields_[0]->setBounds(cx, cy, fw, 18);
        light_pos_fields_[0]->setRange(-2048.0f, 2048.0f);
        light_pos_fields_[0]->setValue(&light->position.x);
        light_pos_fields_[1]->setBounds(cx + fw + 6, cy, fw, 18);
        light_pos_fields_[1]->setRange(-512.0f, 1024.0f);
        light_pos_fields_[1]->setValue(&light->position.y);
        light_pos_fields_[2]->setBounds(cx + (fw + 6) * 2, cy, fw, 18);
        light_pos_fields_[2]->setRange(-2048.0f, 2048.0f);
        light_pos_fields_[2]->setValue(&light->position.z);
        cy += 24;

        light_intensity_slider_->setBounds(cx, cy, cw, 30);
        light_intensity_slider_->setLabel(tr(Str::SliderLightIntensity));
        light_intensity_slider_->setSuffix("");
        light_intensity_slider_->setRange(0.2f, 16.0f);
        light_intensity_slider_->setValue(&light->intensity);
        cy += 32;

        const bool directional = light->type == core::LightType::Directional;
        light_radius_slider_->setBounds(cx, cy, cw, 30);
        light_radius_slider_->setLabel(tr(directional ? Str::SliderLightDistance : Str::SliderLightRadius));
        light_radius_slider_->setSuffix(" m");
        light_radius_slider_->setRange(5.0f, core::maxLightRange(light->type));
        light_radius_slider_->setValue(&light->radius);
        cy += 32;

        light_attenuation_slider_->setBounds(cx, cy, cw, 30);
        light_attenuation_slider_->setLabel(tr(Str::SliderLightAttenuation));
        light_attenuation_slider_->setSuffix("");
        light_attenuation_slider_->setRange(0.25f, 4.0f);
        light_attenuation_slider_->setValue(&light->attenuation);
        cy += 32;

        cast_shadow_box_->setBounds(cx, cy, cw, 20);
        cast_shadow_box_->setLabel(tr(Str::LightCastShadows));
        cast_shadow_box_->setValue(light->cast_shadows);
        cy += 24;
        if (light->cast_shadows) {
            shadow_priority_slider_->setBounds(cx, cy, cw, 30);
            shadow_priority_slider_->setLabel(tr(Str::LightShadowPriority));
            shadow_priority_slider_->setValue(&light->shadow_priority);
            cy += 32;
        }
        light_physical_box_->setLabel(tr(Str::PhysicsEnabled));
        light_physical_box_->setValue(light->physical);
        light_physical_box_->setBounds(cx, cy, cw, 20); cy += 24;
        if (light->physical) {
            light_candela_slider_->setBounds(cx, cy, cw, 26); light_candela_slider_->setLabel(tr(Str::PhysicsCandela));
            light_candela_slider_->setRange(1.0f, 5000.0f); light_candela_slider_->setValue(&light->candela); cy += 28;
            light_kelvin_slider_->setBounds(cx, cy, cw, 26); light_kelvin_slider_->setLabel(tr(Str::PhysicsKelvin));
            light_kelvin_slider_->setRange(2000.0f, 12000.0f); light_kelvin_slider_->setValue(&light->kelvin); cy += 28;
            light_source_slider_->setBounds(cx, cy, cw, 26); light_source_slider_->setLabel(tr(Str::PhysicsSourceRadius));
            light_source_slider_->setRange(0.01f, 2.0f); light_source_slider_->setValue(&light->source_radius); cy += 28;
            if (is_spot) {
                light_inner_cone_slider_->setBounds(cx, cy, cw, 26);
                light_inner_cone_slider_->setLabel(tr(Str::PhysicsInnerCone));
                light_inner_cone_slider_->setRange(1.0f, 80.0f); light_inner_cone_slider_->setValue(&light->inner_cone); cy += 28;
            }
        }

        if (is_spot) {
            light_cone_slider_->setBounds(cx, cy, cw, 30);
            light_cone_slider_->setLabel(tr(Str::SliderLightCone));
            light_cone_slider_->setSuffix("°");
            light_cone_slider_->setRange(5.0f, 80.0f);
            light_cone_slider_->setValue(&light->cone_angle);
            cy += 32;
        }

        if (has_dir) {
            header_light_direction_->setBounds(cx, cy, cw, 0);
            header_light_direction_->setText(tr(Str::HeaderLightDirection));
            cy += 16;
            dir_[0] = light->direction.x;
            dir_[1] = light->direction.y;
            dir_[2] = light->direction.z;
            for (int i = 0; i < 3; ++i) light_dir_fields_[i]->setBounds(cx + i * (fw + 6), cy, fw, 18);
            cy += 24;
        }

        hint_light_gizmo_->setBounds(cx, cy, cw, 0);
        hint_light_gizmo_->setText(tr(Str::HintLightGizmo));
        hint_light_gizmo_->setColorOverride(true, theme::palette().text_faint);
        cy += 18;

        header_color_->setBounds(cx, cy, cw, 0);
        header_color_->setText(tr(Str::HeaderColor));
        cy += 14;
        for (int i = 0; i < 4; ++i) light_swatches_[i]->setBounds(cx + i * 30, cy, 24, 18);
        light_picker_->setBounds(cx + 4 * 30 + 4, cy, 24, 18);
        light_picker_->setColor(&light->color);
        cy += 22;

        delete_light_button_->setBounds(cx, cy, cw, 22);
        delete_light_button_->setLabel(tr(Str::ButtonDeleteLight));
        cy += 30;
    }

    // 天空效果（含云层）：整体添加/删除；选中地图上的云朵图标后才展示云层参数面板。
    const bool has_sky = app_->world_.sky().enabled;
    const bool sky_selected = has_sky && app_->sky_selected_;
    sky_independent_box_->visible = sky_selected;
    sky_strength_slider_->visible = sky_selected && sky_independent;
    sky_rotation_slider_->visible = sky_selected;
    sky_env_field_->visible = sky_selected;
    header_sky_->visible = true;
    add_sky_button_->visible = !has_sky;
    hint_sky_pick_->visible = has_sky && !sky_selected;
    delete_sky_button_->visible = sky_selected;
    cloud_size_slider_->visible = sky_selected;
    cloud_density_slider_->visible = sky_selected;
    cloud_thickness_slider_->visible = sky_selected;
    cloud_clarity_slider_->visible = sky_selected;
    header_cloud_tint_->visible = sky_selected;
    for (int i = 0; i < 4; ++i) cloud_swatches_[i]->visible = sky_selected;
    cloud_picker_->visible = sky_selected;

    header_sky_->setBounds(cx, cy, cw, 0);
    header_sky_->setText(tr(Str::HeaderSky));
    cy += 16;
    if (!has_sky) {
        add_sky_button_->setBounds(cx, cy, cw, 24);
        add_sky_button_->setLabel(tr(Str::ButtonAddSky));
        cy += 32;
    } else if (!sky_selected) {
        hint_sky_pick_->setBounds(cx, cy, cw, 0);
        hint_sky_pick_->setText(tr(Str::HintSkyPick));
        hint_sky_pick_->setColorOverride(true, theme::palette().text_faint);
        cy += 20;
    } else {
        core::CloudSettings& clouds = app_->world_.sky().clouds;

        cloud_size_slider_->setBounds(cx, cy, cw, 28);
        cloud_size_slider_->setLabel(tr(Str::SliderCloudSize));
        cloud_size_slider_->setSuffix("");
        cloud_size_slider_->setRange(0.2f, 3.0f);
        cloud_size_slider_->setValue(&clouds.size);
        cy += 30;

        cloud_density_slider_->setBounds(cx, cy, cw, 28);
        cloud_density_slider_->setLabel(tr(Str::SliderCloudDensity));
        cloud_density_slider_->setSuffix("");
        cloud_density_slider_->setRange(0.0f, 1.0f);
        cloud_density_slider_->setValue(&clouds.density);
        cy += 30;

        cloud_thickness_slider_->setBounds(cx, cy, cw, 28);
        cloud_thickness_slider_->setLabel(tr(Str::SliderCloudThickness));
        cloud_thickness_slider_->setSuffix("");
        cloud_thickness_slider_->setRange(0.0f, 1.0f);
        cloud_thickness_slider_->setValue(&clouds.thickness);
        cy += 30;

        cloud_clarity_slider_->setBounds(cx, cy, cw, 28);
        cloud_clarity_slider_->setLabel(tr(Str::SliderCloudClarity));
        cloud_clarity_slider_->setSuffix("");
        cloud_clarity_slider_->setRange(0.0f, 1.0f);
        cloud_clarity_slider_->setValue(&clouds.clarity);
        cy += 30;

        header_cloud_tint_->setBounds(cx, cy, cw, 0);
        header_cloud_tint_->setText(tr(Str::HeaderCloudTint));
        cy += 14;

        for (int i = 0; i < 4; ++i) cloud_swatches_[i]->setBounds(cx + i * 30, cy, 24, 18);
        cloud_picker_->setBounds(cx + 4 * 30 + 4, cy, 24, 18);
        cloud_picker_->setColor(&clouds.color);
        cy += 22;

        auto& sky = app_->world_.sky();
        sky_independent_box_->setLabel(tr(Str::SkyIndependent));
        sky_independent_box_->setValue(sky.independent); sky_independent_box_->setBounds(cx, cy, cw, 18); cy += 22;
        if (sky.independent) {
            sky_strength_slider_->setBounds(cx, cy, cw, 26); sky_strength_slider_->setLabel(tr(Str::SkyStrength));
            sky_strength_slider_->setRange(0.0f, 4.0f); sky_strength_slider_->setValue(&sky.skylight); cy += 28;
        }
        sky_rotation_slider_->setBounds(cx, cy, cw, 26); sky_rotation_slider_->setLabel(tr(Str::SkyRotation));
        sky_rotation_slider_->setRange(0.0f, 360.0f); sky_rotation_slider_->setValue(&sky.rotation); cy += 28;
        ui.text(cx, cy + 2, tr(Str::SkyEnvironmentMap), theme::palette().text_dim, 11);
        sky_env_edit_ = sky.environment_map;
        sky_env_field_->setBounds(cx + 76, cy, cw - 76, 18); cy += 24;
        delete_sky_button_->setBounds(cx, cy, cw, 22);
        delete_sky_button_->setLabel(tr(Str::ButtonDeleteSky));
        cy += 30;
    }
    header_probe_->setBounds(cx, cy, cw, 0); header_probe_->setText(tr(Str::ProbeHeader)); cy += 18;
    const int half = (cw - 6) / 2;
    probe_bake_button_->setBounds(cx, cy, half, 22); probe_bake_button_->setLabel(tr(Str::ProbeBake));
    probe_cancel_button_->setBounds(cx + half + 6, cy, half - half / 2, 22); probe_cancel_button_->setLabel(tr(Str::ProbeCancel)); cy += 26;
    probe_local_button_->setBounds(cx, cy, half, 22); probe_local_button_->setLabel(tr(Str::ProbeBakeLocal));
    probe_status_->setBounds(cx + half + 6, cy + 2, cw - half - 6, 0);
    auto& probes = app_->world_.probes;
    probe_status_->setText(probes.baking ? trf(Str::ProbeProgress, probes.progress * 100 / core::ProbeVolume::count)
        : probes.stale ? tr(Str::ProbeStale) : probes.valid() ? tr(Str::ProbeReady) : tr(Str::ProbeMissing));
    cy += 30;

    show_gizmos_box_->setBounds(cx, app_->left_panel_.y + app_->left_panel_.h - 28, cw, 18);
    show_gizmos_box_->setLabel(tr(Str::CheckShowGizmos));
    show_gizmos_box_->setValue(app_->show_light_gizmos_);
}

}  // namespace editor
}  // namespace cec