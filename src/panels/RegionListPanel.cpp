#include "panels/RegionListPanel.h"

#include <memory>

#include "editor/EditorSidebarContext.h"
#include "editor/EditorDocument.h"
#include "i18n/I18n.h"
#include "app/EditorFormat.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

RegionListPanel::RegionListPanel(EditorSidebarContext ctx) : ctx_(ctx) {
    header_regions_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < kMaxRegionRows; ++i) {
        core::UiColorBlock* swatch =
            static_cast<core::UiColorBlock*>(addChild(std::make_unique<core::UiColorBlock>()));
        region_swatches_[i] = swatch;
        swatch->visible = false;
        region_names_[i] = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
        region_names_[i]->visible = false;
        region_areas_[i] = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
        region_areas_[i]->visible = false;
    }
}

void RegionListPanel::drawSelf(core::Ui& ui) { (void)ui; }

void RegionListPanel::layoutSelf() {
    const int cx = x();
    const int cw = width();
    int cy = y();
    const int max_bottom = y() + height();

    const core::Terrain& terrain = ctx_.document.world_.terrain();
    const auto& regions = ctx_.document.world_.regions().regions();

    header_regions_->setBounds(cx, cy, cw, 0);
    header_regions_->setText(tr(Str::HeaderRegions));
    cy += 20;

    int region_row = 0;
    for (size_t i = 1; i < regions.size(); ++i) {
        if (cy + 20 > max_bottom) break;
        if (region_row >= kMaxRegionRows) break;
        const core::RegionInfo& info = regions[i];
        const int slot = region_row++;
        region_swatches_[slot]->visible = true;
        region_swatches_[slot]->setBounds(cx, cy + 2, 14, 14);
        region_swatches_[slot]->setColor(core::toRgba(info.color));
        region_swatches_[slot]->setBorder(theme::palette().marker_stroke);
        region_names_[slot]->visible = true;
        region_names_[slot]->setBounds(cx + 22, cy, cw - 22, 0);
        region_names_[slot]->setText(info.name.c_str());
        region_names_[slot]->setColorOverride(true, info.visible ? theme::palette().text : theme::palette().text_faint);
        float area = ctx_.document.world_.regions().areaOf(terrain, info.id);
        region_area_storage_[slot] = formatString("%.0f m²", static_cast<double>(area));
        const int area_w = ctx_.ui.textWidth(region_area_storage_[slot].c_str(), 12);
        region_areas_[slot]->visible = true;
        region_areas_[slot]->setBounds(cx + cw - area_w, cy, area_w, 0);
        region_areas_[slot]->setText(region_area_storage_[slot]);
        region_areas_[slot]->setColorOverride(true, theme::palette().text_dim);
        cy += 20;
    }
    for (int i = region_row; i < kMaxRegionRows; ++i) {
        region_swatches_[i]->visible = false;
        region_names_[i]->visible = false;
        region_areas_[i]->visible = false;
    }
    setBounds(x(), y(), width(), cy - y());
}

}  // namespace editor
}  // namespace cec
