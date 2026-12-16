#include "app/EditorApp.h"

#include <string>

#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"

namespace cec {
namespace editor {

void EditorApp::drawRegionSection(int& id) {
    int cx = left_panel_.x + 14;
    int cw = left_panel_.w - 28;
    int cy = docker_content_y_;

    ui_.header(cx, cy, cw, tr(Str::HeaderRegionLayer));
    cy += 18;

    if (ui_.button(id++, cx, cy, cw, 24, tr(Str::ButtonNewRegion))) {
        int new_id = world_.regions().createRegionAuto(
            formatString("Region_%d", static_cast<int>(world_.regions().regions().size())));
        active_region_id_ = new_id;
        setStatus(trf(Str::StatusRegionCreated, world_.regions().find(new_id)->name.c_str()));
    }
    cy += 30;

    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderRegionBrushRadius), &brush_radius_, 3.0f, 120.0f, " m");
    cy += 40;

    ui_.header(cx, cy, cw, tr(Str::HeaderPickRegion));
    cy += 18;

    auto& regions = world_.regions().regions();
    core::RegionInfo* active_info = nullptr;
    for (size_t i = 1; i < regions.size() && i <= 8; ++i) {
        core::RegionInfo& info = regions[i];
        bool active = (info.id == active_region_id_);
        if (ui_.button(id++, cx, cy, cw, 22, info.name.c_str(), active)) {
            active_region_id_ = info.id;
            active = true;
        }
        if (active) active_info = &info;
        ui_.fill(cx + 4, cy + 7, 8, 8, toRgba(info.color));
        cy += 26;
    }
    if (active_info == nullptr && active_region_id_ != 0) {
        for (size_t i = 1; i < regions.size(); ++i) {
            if (regions[i].id == active_region_id_) {
                active_info = &regions[i];
                break;
            }
        }
    }

    cy += 4;
    if (ui_.button(id++, cx, cy, cw / 2 - 4, 24, tr(Str::ButtonEraseBrush), active_region_id_ == 0)) {
        active_region_id_ = 0;
        active_info = nullptr;
        setStatus(tr(Str::StatusEraseBrush));
    }
    if (ui_.button(id++, cx + cw / 2 + 4, cy, cw / 2 - 4, 24, tr(Str::ButtonUndoPaint))) undo();
    cy += 34;

    ui_.checkbox(id++, cx, cy, cw, tr(Str::CheckShowRegions), &show_regions_);
    cy += 28;

    if (active_info != nullptr) {
        ui_.header(cx, cy, cw, tr(Str::HeaderRegionName));
        cy += 16;
        std::string region_name = active_info->name;
        if (ui_.textField(id++, cx, cy, cw, 20, &region_name)) {
            const std::string trimmed = trimName(region_name);
            if (trimmed.empty()) {
                setStatus(tr(Str::StatusNameEmpty));
            } else {
                const std::string key = lowerAscii(trimmed);
                bool duplicate = false;
                for (const core::RegionInfo& r : world_.regions().regions()) {
                    if (r.id == active_info->id) continue;
                    if (lowerAscii(trimName(r.name)) == key) {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate) {
                    setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
                } else if (trimmed != active_info->name) {
                    active_info->name = trimmed;
                    setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
                }
            }
        }
        cy += 26;

        ui_.header(cx, cy, cw, tr(Str::HeaderColor));
        cy += 18;
        for (int i = 0; i < 8; ++i) {
            core::Vec3 color = core::RegionMap::paletteColor(i);
            if (ui_.colorSwatch(id++, cx + i * 25, cy, 22, 18, &color)) {
                active_info->color = core::RegionMap::paletteColor(i);
                world_.regions().markDirty();
            }
        }
        if (ui_.colorPicker(id++, cx + 8 * 25 + 2, cy, 24, 18, &active_info->color)) {
            world_.regions().markDirty();
        }
        cy += 30;

        ui_.header(cx, cy, cw, tr(Str::HeaderRgb));
        cy += 16;
        const int fw = (cw - 12) / 3;
        float rgb[3] = {active_info->color.x * 255.0f, active_info->color.y * 255.0f, active_info->color.z * 255.0f};
        bool color_changed = false;
        for (int i = 0; i < 3; ++i) {
            if (ui_.numberField(id++, cx + i * (fw + 6), cy, fw, &rgb[i], 0.0f, 255.0f, "")) {
                color_changed = true;
            }
        }
        if (color_changed) {
            active_info->color = core::Vec3(core::clampf(rgb[0] / 255.0f, 0.0f, 1.0f),
                                            core::clampf(rgb[1] / 255.0f, 0.0f, 1.0f),
                                            core::clampf(rgb[2] / 255.0f, 0.0f, 1.0f));
            world_.regions().markDirty();
        }
    }
}

}  // namespace editor
}  // namespace cec
