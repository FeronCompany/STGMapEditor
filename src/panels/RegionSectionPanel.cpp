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

    // 行政区名称/颜色/RGB/删除等参数子面板已统一移至独立“参数面板”。
    (void)active_info;
    (void)cy;
}

}  // namespace editor
}  // namespace cec