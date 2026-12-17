#include "panels/RegionSectionPanel.h"

#include <memory>
#include <string>

#include "app/EditorApp.h"
#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

RegionSectionPanel::RegionSectionPanel(EditorApp* app) : app_(app) {
    for (int i = 0; i < 8; ++i) swatch_colors_[i] = core::RegionMap::paletteColor(i);

    header_layer_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    new_region_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    new_region_button_->setOnClick([this]() {
        const int new_id = app_->world_.regions().createRegionAuto(
            formatString("Region_%d", static_cast<int>(app_->world_.regions().regions().size())));
        app_->active_region_id_ = new_id;
        const core::RegionInfo* info = app_->world_.regions().find(new_id);
        app_->setStatus(trf(Str::StatusRegionCreated, info ? info->name.c_str() : ""));
    });

    radius_slider_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&app_->brush_radius_, 3.0f, 120.0f)));

    header_pick_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));

    for (int i = 0; i < 8; ++i) {
        core::UiButton* row = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
        region_rows_[i] = row;
        row->setOnClick([this, i]() {
            auto& regions = app_->world_.regions().regions();
            const size_t index = static_cast<size_t>(i + 1);
            if (index < regions.size()) app_->active_region_id_ = regions[index].id;
        });
        region_chips_[i] = static_cast<core::UiColorBlock*>(addChild(std::make_unique<core::UiColorBlock>()));
    }

    erase_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    erase_button_->setOnClick([this]() {
        app_->active_region_id_ = 0;
        app_->setStatus(tr(Str::StatusEraseBrush));
    });
    undo_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    undo_button_->setOnClick([this]() { app_->undo(); });

    show_regions_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    show_regions_box_->setOnChange([this](bool value) { app_->show_regions_ = value; });

    header_name_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    name_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&name_edit_)));
    name_field_->setOnChange([this](const std::string& value) { applyRegionName(value); });

    header_color_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 8; ++i) {
        core::UiColorSwatch* swatch = static_cast<core::UiColorSwatch*>(
            addChild(std::make_unique<core::UiColorSwatch>(&swatch_colors_[i])));
        color_swatches_[i] = swatch;
        swatch->setOnClick([this, i]() {
            core::RegionInfo* info = findActiveRegion();
            if (info) {
                info->color = core::RegionMap::paletteColor(i);
                app_->world_.regions().markDirty();
            }
        });
    }
    color_picker_ =
        static_cast<core::UiColorPicker*>(addChild(std::make_unique<core::UiColorPicker>(&picker_color_)));

    header_rgb_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&rgb_[i], 0.0f, 255.0f)));
        rgb_fields_[i] = field;
        field->setOnChange([this](float) { applyRegionColorFromRgb(); });
    }
}

core::RegionInfo* RegionSectionPanel::findActiveRegion() {
    if (app_->active_region_id_ == 0) return nullptr;
    auto& regions = app_->world_.regions().regions();
    for (core::RegionInfo& info : regions) {
        if (info.id == app_->active_region_id_) return &info;
    }
    return nullptr;
}

void RegionSectionPanel::applyRegionName(const std::string& name) {
    core::RegionInfo* info = findActiveRegion();
    if (!info) return;
    const std::string trimmed = trimName(name);
    if (trimmed.empty()) {
        app_->setStatus(tr(Str::StatusNameEmpty));
        return;
    }
    const std::string key = lowerAscii(trimmed);
    bool duplicate = false;
    for (const core::RegionInfo& r : app_->world_.regions().regions()) {
        if (r.id == info->id) continue;
        if (lowerAscii(trimName(r.name)) == key) {
            duplicate = true;
            break;
        }
    }
    if (duplicate) {
        app_->setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
    } else if (trimmed != info->name) {
        info->name = trimmed;
        app_->setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
    }
}

void RegionSectionPanel::applyRegionColorFromRgb() {
    core::RegionInfo* info = findActiveRegion();
    if (!info) return;
    info->color = core::Vec3(core::clampf(rgb_[0] / 255.0f, 0.0f, 1.0f),
                             core::clampf(rgb_[1] / 255.0f, 0.0f, 1.0f),
                             core::clampf(rgb_[2] / 255.0f, 0.0f, 1.0f));
    app_->world_.regions().markDirty();
}

void RegionSectionPanel::postDraw() {
    // 调色盘可能修改了 picker_color_，这里按 id 找回行政区并回写颜色。
    if (picker_region_id_ == 0) return;
    auto& regions = app_->world_.regions().regions();
    for (core::RegionInfo& info : regions) {
        if (info.id != picker_region_id_) continue;
        if (info.color.x != picker_color_.x || info.color.y != picker_color_.y ||
            info.color.z != picker_color_.z) {
            info.color = picker_color_;
            app_->world_.regions().markDirty();
        }
        return;
    }
}

void RegionSectionPanel::drawSelf(core::Ui& ui) {
    (void)ui;
    int cx = app_->left_panel_.x + 14;
    int cw = app_->left_panel_.w - 28;
    int cy = app_->docker_content_y_;

    header_layer_->setBounds(cx, cy, cw, 0);
    header_layer_->setText(tr(Str::HeaderRegionLayer));
    cy += 18;

    new_region_button_->setBounds(cx, cy, cw, 24);
    new_region_button_->setLabel(tr(Str::ButtonNewRegion));
    cy += 30;

    radius_slider_->setBounds(cx, cy, cw, 30);
    radius_slider_->setLabel(tr(Str::SliderRegionBrushRadius));
    radius_slider_->setSuffix(" m");
    cy += 40;

    header_pick_->setBounds(cx, cy, cw, 0);
    header_pick_->setText(tr(Str::HeaderPickRegion));
    cy += 18;

    auto& regions = app_->world_.regions().regions();
    core::RegionInfo* active_info = nullptr;
    int row_count = 0;
    for (size_t i = 1; i < regions.size() && i <= 8; ++i) {
        core::RegionInfo& info = regions[i];
        const int idx = row_count++;
        region_rows_[idx]->visible = true;
        region_rows_[idx]->setBounds(cx, cy, cw, 22);
        region_rows_[idx]->setLabel(info.name.c_str());
        region_rows_[idx]->setActive(info.id == app_->active_region_id_);
        region_chips_[idx]->visible = true;
        region_chips_[idx]->setBounds(cx + 4, cy + 7, 8, 8);
        region_chips_[idx]->setColor(core::toRgba(info.color));
        if (info.id == app_->active_region_id_) active_info = &info;
        cy += 26;
    }
    for (int i = row_count; i < 8; ++i) {
        region_rows_[i]->visible = false;
        region_chips_[i]->visible = false;
    }
    if (active_info == nullptr && app_->active_region_id_ != 0) {
        for (size_t i = 1; i < regions.size(); ++i) {
            if (regions[i].id == app_->active_region_id_) {
                active_info = &regions[i];
                break;
            }
        }
    }

    cy += 4;
    erase_button_->setBounds(cx, cy, cw / 2 - 4, 24);
    erase_button_->setLabel(tr(Str::ButtonEraseBrush));
    erase_button_->setActive(app_->active_region_id_ == 0);
    undo_button_->setBounds(cx + cw / 2 + 4, cy, cw / 2 - 4, 24);
    undo_button_->setLabel(tr(Str::ButtonUndoPaint));
    cy += 34;

    show_regions_box_->setBounds(cx, cy, cw, 18);
    show_regions_box_->setLabel(tr(Str::CheckShowRegions));
    show_regions_box_->setValue(app_->show_regions_);
    cy += 28;

    const bool has_active = active_info != nullptr;
    header_name_->visible = has_active;
    name_field_->visible = has_active;
    header_color_->visible = has_active;
    for (int i = 0; i < 8; ++i) color_swatches_[i]->visible = has_active;
    color_picker_->visible = has_active;
    header_rgb_->visible = has_active;
    for (int i = 0; i < 3; ++i) rgb_fields_[i]->visible = has_active;

    picker_region_id_ = has_active ? active_info->id : 0;
    if (!has_active) return;

    header_name_->setBounds(cx, cy, cw, 0);
    header_name_->setText(tr(Str::HeaderRegionName));
    cy += 16;
    name_edit_ = active_info->name;
    name_field_->setBounds(cx, cy, cw, 20);
    cy += 26;

    header_color_->setBounds(cx, cy, cw, 0);
    header_color_->setText(tr(Str::HeaderColor));
    cy += 18;
    for (int i = 0; i < 8; ++i) color_swatches_[i]->setBounds(cx + i * 25, cy, 22, 18);
    color_picker_->setBounds(cx + 8 * 25 + 2, cy, 24, 18);
    picker_color_ = active_info->color;
    cy += 30;

    header_rgb_->setBounds(cx, cy, cw, 0);
    header_rgb_->setText(tr(Str::HeaderRgb));
    cy += 16;
    const int fw = (cw - 12) / 3;
    rgb_[0] = active_info->color.x * 255.0f;
    rgb_[1] = active_info->color.y * 255.0f;
    rgb_[2] = active_info->color.z * 255.0f;
    for (int i = 0; i < 3; ++i) rgb_fields_[i]->setBounds(cx + i * (fw + 6), cy, fw, 18);
}

}  // namespace editor
}  // namespace cec