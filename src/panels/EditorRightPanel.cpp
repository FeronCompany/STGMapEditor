#include "app/EditorApp.h"

#include <algorithm>
#include <string>

#include "app/EditorFormat.h"

namespace cec {
namespace editor {

void EditorApp::drawRightPanel() {
    ui_.panel(right_panel_.x, right_panel_.y, right_panel_.w, right_panel_.h);
    if (right_panel_collapsed_) {
        // 折叠后只保留右侧窄条与展开标志，点击即可重新展开。
        const int bw = right_panel_.w - 6;
        if (ui_.arrowButton(5901, right_panel_.x + 3, right_panel_.y + 8, bw, 22, true)) {
            right_panel_collapsed_ = false;
        }
        return;
    }
    // 右上角折叠按钮。
    if (ui_.arrowButton(5900, right_panel_.x + right_panel_.w - 14 - 26, right_panel_.y + 8, 26, 22, false)) {
        right_panel_collapsed_ = true;
        return;
    }
    int cx = right_panel_.x + 14;
    int cw = right_panel_.w - 28;
    int cy = right_panel_.y + 12;
    int id = 400;

    if (map_selector_index_ != project_.activeMap() && map_selector_index_ >= 0 &&
        map_selector_index_ < static_cast<int>(project_.maps().size())) {
        switchMap(map_selector_index_);
    }
    const int map_count = static_cast<int>(project_.maps().size());
    ui_.header(cx, cy, cw - 30, trf(Str::HeaderProjectMaps, map_count).c_str());
    cy += 18;
    ui_.dropdown(5000, cx, cy, cw, 24, map_label_ptrs_.data(), map_count, &map_selector_index_);
    cy += 30;
    const int map_btn_w = cw / 2 - 4;
    if (ui_.button(id++, cx, cy, map_btn_w, 22, tr(Str::ButtonNewMap))) createNewMap();
    if (ui_.button(id++, cx + map_btn_w + 8, cy, map_btn_w, 22, tr(Str::ButtonDeleteMap))) {
        requestDeleteMap();
    }
    cy += 28;
    if (!project_.maps().empty()) {
        const int active =
            std::max(0, std::min(project_.activeMap(), static_cast<int>(project_.maps().size()) - 1));
        ui_.header(cx, cy, cw, tr(Str::HeaderMapName));
        cy += 16;
        std::string map_name = project_.maps()[static_cast<size_t>(active)].name;
        if (ui_.textField(id++, cx, cy, cw, 20, &map_name)) renameActiveMap(map_name);
        cy += 26;
    }
    ui_.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    const int help_y = right_panel_.y + right_panel_.h - 132;
    const int content_bottom = help_y - 12;
    const core::Terrain& terrain = world_.terrain();
    const auto& regions = world_.regions().regions();
    const auto& lights = world_.lights();

    if (ui_.collapseHeader(id++, cx, cy, cw, tr(Str::HeaderScene), scene_overview_expanded_)) {
        scene_overview_expanded_ = !scene_overview_expanded_;
    }
    cy += 20;

    if (scene_overview_expanded_) {
        ui_.text(cx, cy, trf(Str::SceneGrid, terrain.cellsX(), terrain.cellsZ(),
                             static_cast<double>(terrain.cellSize())).c_str(), theme::palette().text, 12);
        cy += 18;
        ui_.text(cx, cy,
                 trf(Str::SceneVerts, terrain.vertsX() * terrain.vertsZ(), static_cast<double>(terrain.sizeX()),
                     static_cast<double>(terrain.sizeZ())).c_str(), theme::palette().text, 12);
        cy += 18;
        ui_.text(cx, cy,
                 trf(Str::SceneCounts, static_cast<int>(world_.actors().size()), static_cast<int>(regions.size()) - 1,
                     static_cast<int>(lights.size())).c_str(), theme::palette().text, 12);
        cy += 22;

        const auto& actors = world_.actors();
        const int entity_count = static_cast<int>(actors.size() + lights.size());
        ui_.header(cx, cy, cw, trf(Str::HeaderObjectList, entity_count).c_str());
        cy += 18;
        const int object_limit = content_bottom - 96;
        int shown = 0;
        for (const std::shared_ptr<core::Actor>& actor_ptr : actors) {
            if (!actor_ptr) continue;
            if (cy + 20 > object_limit) break;
            const core::Actor& obj = *actor_ptr;
            const core::StaticMeshComponent* mesh_component = obj.getComponent<core::StaticMeshComponent>();
            const int mesh_kind = mesh_component ? static_cast<int>(mesh_component->mesh()) : 0;
            const std::string name = obj.name().empty() ? primitiveLabel(mesh_kind) : obj.name();
            std::string label = formatString("#%d  %s", obj.id(), name.c_str());
            const bool selected = (obj.id() == selected_object_id_);
            if (ui_.listRow(id++, cx, cy, cw, 20, label.c_str(), selected)) {
                selected_object_id_ = obj.id();
                selected_light_ = -1;
                light_axes_hidden_ = false;
                sun_direction_active_ = false;
                sun_drag_ring_ = -1;
                sun_hover_ring_ = -1;
                openDockPanel(ToolMode::Object);
                object_category_ = ObjectCategory::Basic;
                setStatus(trf(Str::StatusObjectSelected, obj.id()));
            }
            ui_.fill(cx + 12, cy + 5, 10, 10, toRgba(obj.color()));
            ui_.stroke(cx + 12, cy + 5, 10, 10, theme::palette().marker_stroke);
            cy += 22;
            ++shown;
        }
        for (size_t i = 0; i < lights.size(); ++i) {
            if (cy + 20 > object_limit) break;
            const core::Light& light = lights[i];
            const std::string name =
                light.name.empty() ? formatString("Light %d", static_cast<int>(i) + 1) : light.name;
            std::string label = formatString("L%d  %s", static_cast<int>(i) + 1, name.c_str());
            const bool selected = (selected_object_id_ == 0 && selected_light_ == static_cast<int>(i));
            if (ui_.listRow(id++, cx, cy, cw, 20, label.c_str(), selected)) {
                selected_light_ = static_cast<int>(i);
                selected_object_id_ = 0;
                light_axes_hidden_ = false;
                sun_direction_active_ = false;
                sun_drag_ring_ = -1;
                sun_hover_ring_ = -1;
                openDockPanel(ToolMode::Object);
                object_category_ = ObjectCategory::Light;
                if (transform_mode_ == TransformMode::Scale) transform_mode_ = TransformMode::Move;
                setStatus(trf(Str::StatusLightSelected, selected_light_ + 1));
            }
            ui_.disk(cx + 17, cy + 10, 3, toRgba(light.color));
            ui_.circle(cx + 17, cy + 10, 5, theme::palette().light_marker_ring, 16);
            cy += 22;
            ++shown;
        }
        if (shown < entity_count) {
            ui_.text(cx, cy, trf(Str::MoreObjects, entity_count - shown).c_str(), theme::palette().text_faint, 12);
            cy += 18;
        }
        cy += 4;
        ui_.fill(cx, cy, cw, 1, theme::palette().panel_border);
        cy += 12;
    }

    ui_.header(cx, cy, cw, tr(Str::HeaderRegions));
    cy += 20;

    for (size_t i = 1; i < regions.size(); ++i) {
        if (cy + 20 > content_bottom) break;
        const core::RegionInfo& info = regions[i];
        ui_.fill(cx, cy + 2, 14, 14, toRgba(info.color));
        ui_.stroke(cx, cy + 2, 14, 14, theme::palette().marker_stroke);
        ui_.text(cx + 22, cy, info.name.c_str(), info.visible ? theme::palette().text : theme::palette().text_faint, 12);
        float area = world_.regions().areaOf(terrain, info.id);
        std::string area_text = formatString("%.0f m²", static_cast<double>(area));
        int area_w = ui_.textWidth(area_text.c_str(), 12);
        ui_.text(cx + cw - area_w, cy, area_text.c_str(), theme::palette().text_dim, 12);
        cy += 20;
    }

    ui_.fill(cx, help_y - 12, cw, 1, theme::palette().panel_border);
    ui_.header(cx, help_y, cw, tr(Str::HeaderTips));
    int ty = help_y + 20;
    const Str tips[] = {Str::TipOrbit, Str::TipPan, Str::TipZoom, Str::TipTool,
                        Str::TipBrush, Str::TipSave, Str::TipDelete};
    for (Str tip : tips) {
        ui_.text(cx, ty, tr(tip), theme::palette().text_dim, 12);
        ty += 16;
    }
}

}  // namespace editor
}  // namespace cec
