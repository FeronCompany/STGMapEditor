#include "panels/RegionSectionPanel.h"
#include "editor/EditorPorts.h"
#include "editor/EditorLayout.h"

#include <memory>
#include <string>

#include "editor/EditorLeftSectionContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/ToolState.h"
#include "editor/DockState.h"
#include "editor/EditorViewState.h"
#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

RegionSectionPanel::RegionSectionPanel(EditorLeftSectionContext ctx) : ctx_(ctx) {
    header_layer_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    new_region_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    new_region_button_->setOnClick([this]() {
        ctx_.history.pushUndo(Str::UndoRegionChange);
        const int new_id = ctx_.document.world_.regions().createRegionAuto(
            formatString("Region_%d", static_cast<int>(ctx_.document.world_.regions().regions().size())));
        ctx_.tool.active_region_id_ = new_id;
        const core::RegionInfo* info = ctx_.document.world_.regions().find(new_id);
        ctx_.status.setStatus(trf(Str::StatusRegionCreated, info ? info->name.c_str() : ""));
    });

    radius_slider_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&ctx_.tool.brush_radius_, 3.0f, 120.0f)));

    header_pick_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));

    for (int i = 0; i < 8; ++i) {
        core::UiButton* row = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
        region_rows_[i] = row;
        row->setOnClick([this, i]() {
            auto& regions = ctx_.document.world_.regions().regions();
            const size_t index = static_cast<size_t>(i + 1);
            if (index < regions.size()) ctx_.tool.active_region_id_ = regions[index].id;
        });
        region_chips_[i] = static_cast<core::UiColorBlock*>(addChild(std::make_unique<core::UiColorBlock>()));
    }

    erase_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    erase_button_->setOnClick([this]() {
        ctx_.tool.active_region_id_ = 0;
        ctx_.status.setStatus(tr(Str::StatusEraseBrush));
    });
    undo_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    undo_button_->setOnClick([this]() { ctx_.history.undo(); });

    edge_header_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    edge_region_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    edge_region_btn_->setOnClick([this]() { ctx_.document.world_.regions().setEdgeMode(core::RegionEdgeMode::Region); });
    edge_group_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    edge_group_btn_->setOnClick([this]() { ctx_.document.world_.regions().setEdgeMode(core::RegionEdgeMode::Group); });
}

void RegionSectionPanel::drawSelf(core::Ui& ui) {
    (void)ui;
    const int cx = x();
    const int cw = width();
    int cy = y();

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

    auto& regions = ctx_.document.world_.regions().regions();
    core::RegionInfo* active_info = nullptr;
    int row_count = 0;
    for (size_t i = 1; i < regions.size() && i <= 8; ++i) {
        core::RegionInfo& info = regions[i];
        const int idx = row_count++;
        region_rows_[idx]->visible = true;
        region_rows_[idx]->setBounds(cx, cy, cw, 22);
        region_rows_[idx]->setLabel(info.name.c_str());
        region_rows_[idx]->setActive(info.id == ctx_.tool.active_region_id_);
        region_chips_[idx]->visible = true;
        region_chips_[idx]->setBounds(cx + 4, cy + 7, 8, 8);
        region_chips_[idx]->setColor(core::toRgba(info.color));
        if (info.id == ctx_.tool.active_region_id_) active_info = &info;
        cy += 26;
    }
    for (int i = row_count; i < 8; ++i) {
        region_rows_[i]->visible = false;
        region_chips_[i]->visible = false;
    }
    if (active_info == nullptr && ctx_.tool.active_region_id_ != 0) {
        for (size_t i = 1; i < regions.size(); ++i) {
            if (regions[i].id == ctx_.tool.active_region_id_) {
                active_info = &regions[i];
                break;
            }
        }
    }

    cy += 4;
    erase_button_->setBounds(cx, cy, cw / 2 - 4, 24);
    erase_button_->setLabel(tr(Str::ButtonEraseBrush));
    erase_button_->setActive(ctx_.tool.active_region_id_ == 0);
    undo_button_->setBounds(cx + cw / 2 + 4, cy, cw / 2 - 4, 24);
    undo_button_->setLabel(tr(Str::ButtonUndoPaint));
    cy += 34;

    edge_header_->setBounds(cx, cy, cw, 0);
    edge_header_->setText(tr(Str::RegionEdgeHeader));
    cy += 18;
    {
        const int gap = 4;
        const int bw = (cw - gap) / 2;
        const core::RegionEdgeMode mode = ctx_.document.world_.regions().edgeMode();
        edge_region_btn_->setBounds(cx, cy, bw, 24);
        edge_region_btn_->setLabel(tr(Str::RegionEdgeByRegion));
        edge_region_btn_->setActive(mode == core::RegionEdgeMode::Region);
        edge_group_btn_->setBounds(cx + bw + gap, cy, bw, 24);
        edge_group_btn_->setLabel(tr(Str::RegionEdgeByGroup));
        edge_group_btn_->setActive(mode == core::RegionEdgeMode::Group);
        cy += 30;
    }

    // 行政区名称/颜色/RGB/删除等参数子面板已统一移至独立“参数面板”。
    (void)active_info;
    (void)cy;
}

}  // namespace editor
}  // namespace cec
