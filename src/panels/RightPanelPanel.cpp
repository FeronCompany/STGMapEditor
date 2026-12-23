#include "panels/RightPanelPanel.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/DockState.h"
#include "editor/SunSkyController.h"
#include "editor/InteractionController.h"
#include "editor/EditorSession.h"
#include "app/EditorFormat.h"
#include "scene/ColliderComponent.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_rightpanel {

void paintPlayIcon(core::Ui& ui, int cx, int cy, core::Rgba color) {
    for (int dy = -6; dy <= 6; ++dy) {
        const float t = 1.0f - static_cast<float>(std::abs(dy)) / 6.0f;
        const int width = std::max(1, static_cast<int>(std::lround(t * 11.0f)) + 1);
        ui.fill(cx - 5, cy + dy, width, 1, color);
    }
}

void paintTestIcon(core::Ui& ui, int cx, int cy, core::Rgba color) {
    ui.fill(cx - 4, cy - 8, 9, 2, color);
    ui.fill(cx - 2, cy - 6, 5, 4, color);
    for (int i = 0; i <= 8; ++i) {
        const int half = 3 + (i * 5) / 8;
        ui.fill(cx - half, cy - 2 + i, half * 2 + 1, 1, color);
    }
}

void paintPauseIcon(core::Ui& ui, int cx, int cy, core::Rgba color) {
    ui.fill(cx - 6, cy - 6, 4, 13, color);
    ui.fill(cx + 2, cy - 6, 4, 13, color);
}

void paintEndIcon(core::Ui& ui, int cx, int cy, core::Rgba color) {
    ui.fill(cx - 6, cy - 6, 13, 13, color);
}

}  // namespace detail_rightpanel
using namespace detail_rightpanel;

RightPanelPanel::RightPanelPanel(EditorContext& ctx) : ctx_(ctx) {
    expand_btn_ = static_cast<core::UiArrowButton*>(addChild(std::make_unique<core::UiArrowButton>(true)));
    expand_btn_->setOnClick([this]() { ctx_.dock.right_panel_collapsed_ = false; });
    collapse_btn_ = static_cast<core::UiArrowButton*>(addChild(std::make_unique<core::UiArrowButton>(false)));
    collapse_btn_->setOnClick([this]() { ctx_.dock.right_panel_collapsed_ = true; });

    content_group_ = addChild(std::make_unique<core::UiGroupNode>());

    header_maps_ = static_cast<core::UiHeader*>(content_group_->addChild(std::make_unique<core::UiHeader>("")));
    map_dropdown_ = static_cast<core::UiDropdown*>(content_group_->addChild(std::make_unique<core::UiDropdown>(nullptr)));
    new_map_btn_ = static_cast<core::UiButton*>(content_group_->addChild(std::make_unique<core::UiButton>("")));
    new_map_btn_->setOnClick([this]() { ctx_.project_workflow.createNewMap(); });
    delete_map_btn_ = static_cast<core::UiButton*>(content_group_->addChild(std::make_unique<core::UiButton>("")));
    delete_map_btn_->setOnClick([this]() { ctx_.dialogs.requestDeleteMap(); });
    header_map_name_ = static_cast<core::UiHeader*>(content_group_->addChild(std::make_unique<core::UiHeader>("")));
    map_name_field_ = static_cast<core::UiTextField*>(
        content_group_->addChild(std::make_unique<core::UiTextField>(&map_name_edit_)));
    map_name_field_->setOnChange([this](const std::string& value) { ctx_.project_workflow.renameActiveMap(value); });

    play_btn_ = static_cast<core::UiIconButton*>(content_group_->addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int cx, int cy, int /*w*/, int /*h*/) {
            const bool active = ctx_.session.run_mode_ == RunMode::Play;
            paintPlayIcon(ui, cx, cy, active ? theme::palette().accent : theme::palette().text);
        })));
    play_btn_->setOnClick([this]() { ctx_.session.startPlaySession(); });
    test_btn_ = static_cast<core::UiIconButton*>(content_group_->addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int cx, int cy, int /*w*/, int /*h*/) {
            const bool active = ctx_.session.run_mode_ == RunMode::Test;
            paintTestIcon(ui, cx, cy, active ? theme::palette().accent : theme::palette().text);
        })));
    test_btn_->setOnClick([this]() { ctx_.session.startTestSession(); });
    pause_btn_ = static_cast<core::UiIconButton*>(content_group_->addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int cx, int cy, int /*w*/, int /*h*/) {
            const bool active_session = ctx_.session.run_mode_ != RunMode::None;
            const core::Rgba color = ctx_.session.session_paused_
                                         ? theme::palette().warning
                                         : (active_session ? theme::palette().text : theme::palette().text_faint);
            paintPauseIcon(ui, cx, cy, color);
        })));
    pause_btn_->setOnClick([this]() { ctx_.session.togglePauseSession(); });
    end_btn_ = static_cast<core::UiIconButton*>(content_group_->addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int cx, int cy, int /*w*/, int /*h*/) {
            const bool active_session = ctx_.session.run_mode_ != RunMode::None;
            const core::Rgba color = active_session ? theme::palette().warning : theme::palette().text_faint;
            paintEndIcon(ui, cx, cy, color);
        })));
    end_btn_->setOnClick([this]() { ctx_.session.endRunSession(); });

    sep1_ = static_cast<core::UiSeparator*>(content_group_->addChild(std::make_unique<core::UiSeparator>()));

    overview_header_ = static_cast<core::UiCollapseHeader*>(
        content_group_->addChild(std::make_unique<core::UiCollapseHeader>("", true)));
    overview_header_->setOnToggle([this](bool expanded) { ctx_.preferences.settings_.overview_expanded = expanded; });

    overview_group_ = content_group_->addChild(std::make_unique<core::UiGroupNode>());
    scene_grid_label_ =
        static_cast<core::UiLabel*>(overview_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
    scene_verts_label_ =
        static_cast<core::UiLabel*>(overview_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
    scene_counts_label_ =
        static_cast<core::UiLabel*>(overview_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
    header_objects_ =
        static_cast<core::UiHeader*>(overview_group_->addChild(std::make_unique<core::UiHeader>("")));

    for (int i = 0; i < kMaxEntityRows; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(
            overview_group_->addChild(std::make_unique<core::UiListRow>("")));
        entity_rows_[i] = row;
        entity_kind_[i] = 0;
        row->setOnClick([this, i]() {
            if (entity_kind_[i] == 1) {
                const int actor_id = entity_actor_id_[i];
                ctx_.selection.selected_object_id_ = actor_id;
                ctx_.selection.selected_light_ = -1;
                ctx_.selection.sun_selected_ = false;
                ctx_.selection.sky_selected_ = false;
                ctx_.interaction.light_axes_hidden_ = false;
                ctx_.sun_sky.sun_direction_active_ = false;
                ctx_.sun_sky.sun_drag_ring_ = -1;
                ctx_.sun_sky.sun_hover_ring_ = -1;
                ctx_.tool.tool_ = ToolMode::Object;
                ctx_.dock.dock_open_[static_cast<int>(ToolMode::Object)] = true;
                ctx_.dock.openParamPanel();
                ctx_.tool.object_category_ = ObjectCategory::Basic;
                ctx_.status.setStatus(trf(Str::StatusObjectSelected, actor_id));
            } else if (entity_kind_[i] == 2) {
                const int light_index = entity_light_index_[i];
                ctx_.selection.selected_light_ = light_index;
                ctx_.selection.selected_object_id_ = 0;
                ctx_.selection.sun_selected_ = false;
                ctx_.selection.sky_selected_ = false;
                ctx_.interaction.light_axes_hidden_ = false;
                ctx_.sun_sky.sun_direction_active_ = false;
                ctx_.sun_sky.sun_drag_ring_ = -1;
                ctx_.sun_sky.sun_hover_ring_ = -1;
                ctx_.tool.tool_ = ToolMode::Object;
                ctx_.dock.dock_open_[static_cast<int>(ToolMode::Object)] = true;
                ctx_.dock.openParamPanel();
                ctx_.tool.object_category_ = ObjectCategory::Light;
                if (ctx_.tool.transform_mode_ == TransformMode::Scale) ctx_.tool.transform_mode_ = TransformMode::Move;
                ctx_.status.setStatus(trf(Str::StatusLightSelected, light_index + 1));
            }
        });
        core::UiPaint* icon = static_cast<core::UiPaint*>(
            overview_group_->addChild(std::make_unique<core::UiPaint>([this, i](core::Ui& ui) {
                const int kind = entity_kind_[i];
                const int cx = entity_icon_cx_[i];
                const int cy = entity_icon_cy_[i];
                const core::Vec3& c = entity_icon_color_[i];
                if (kind == 1) {
                    ui.fill(cx - 5, cy - 5, 10, 10, core::toRgba(c));
                    ui.stroke(cx - 5, cy - 5, 10, 10, theme::palette().marker_stroke);
                } else if (kind == 2) {
                    ui.disk(cx, cy, 3, core::toRgba(c));
                    ui.circle(cx, cy, 5, theme::palette().light_marker_ring, 16);
                }
            })));
        entity_icons_[i] = icon;
        entity_rows_[i]->visible = false;
        entity_icons_[i]->visible = false;
    }
    more_label_ = static_cast<core::UiLabel*>(overview_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
    sep2_ = static_cast<core::UiSeparator*>(overview_group_->addChild(std::make_unique<core::UiSeparator>()));

    header_regions_ = static_cast<core::UiHeader*>(content_group_->addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < kMaxRegionRows; ++i) {
        core::UiColorBlock* swatch =
            static_cast<core::UiColorBlock*>(content_group_->addChild(std::make_unique<core::UiColorBlock>()));
        region_swatches_[i] = swatch;
        swatch->visible = false;
        region_names_[i] = static_cast<core::UiLabel*>(content_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
        region_names_[i]->visible = false;
        region_areas_[i] = static_cast<core::UiLabel*>(content_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
        region_areas_[i]->visible = false;
    }
    sep3_ = static_cast<core::UiSeparator*>(content_group_->addChild(std::make_unique<core::UiSeparator>()));
    header_tips_ = static_cast<core::UiHeader*>(content_group_->addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 7; ++i) {
        tip_labels_[i] = static_cast<core::UiLabel*>(content_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
    }
    tooltip_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (ctx_.dock.right_panel_collapsed_ || content_group_ == nullptr || !content_group_->visible) return;
        const core::MouseState& mouse = ctx_.input.mouse;
        auto hovered = [&mouse](const core::UiWidget* widget) {
            if (!widget || !widget->visible) return false;
            return mouse.x >= widget->x() && mouse.x < widget->x() + widget->width() && mouse.y >= widget->y() &&
                   mouse.y < widget->y() + widget->height();
        };
        const char* text = nullptr;
        if (hovered(play_btn_)) {
            text = tr(Str::TooltipPlay);
        } else if (hovered(test_btn_)) {
            text = tr(Str::TooltipTest);
        } else if (hovered(pause_btn_)) {
            text = tr(ctx_.session.session_paused_ ? Str::TooltipResume : Str::TooltipPause);
        } else if (hovered(end_btn_)) {
            text = tr(Str::TooltipEnd);
        }
        if (!text) return;
        const int text_w = ui.textWidth(text, 12);
        const int box_w = text_w + 16;
        const int box_h = 24;
        int bx = play_btn_->x();
        int by = play_btn_->y() + play_btn_->height() + 6;
        bx = std::max(4, std::min(bx, ctx_.window.width() - box_w - 4));
        if (by + box_h > ctx_.window.height() - 4) by = play_btn_->y() - box_h - 6;
        ui.fill(bx + 2, by + 2, box_w, box_h, core::rgba(0, 0, 0, 90));
        ui.fill(bx, by, box_w, box_h, theme::palette().panel_bg_soft);
        ui.stroke(bx, by, box_w, box_h, theme::palette().panel_border);
        ui.text(bx + 8, by + 3, text, theme::palette().text, 12);
    })));
}

void RightPanelPanel::drawSelf(core::Ui& ui) {
    const int rx = ctx_.layout.right_panel_.x;
    const int ry = ctx_.layout.right_panel_.y;
    const int rw = ctx_.layout.right_panel_.w;
    const int rh = ctx_.layout.right_panel_.h;
    ui.panel(rx, ry, rw, rh);

    const bool collapsed = ctx_.dock.right_panel_collapsed_;
    expand_btn_->visible = collapsed;
    collapse_btn_->visible = !collapsed;
    content_group_->visible = !collapsed;
    if (collapsed) {
        expand_btn_->setBounds(rx + 3, ry + 8, rw - 6, 22);
        expand_btn_->setPointLeft(true);
        return;
    }
    collapse_btn_->setBounds(rx + rw - 14 - 26, ry + 8, 26, 22);
    collapse_btn_->setPointLeft(false);

    int cx = rx + 14;
    int cw = rw - 28;
    int cy = ry + 12;

    const auto& maps = ctx_.document.project_.maps();
    const int active_map = ctx_.document.project_.activeMap();
    const int map_count = static_cast<int>(maps.size());
    if (last_active_map_ != active_map) {
        // 项目加载/创建/删除/其他入口切换地图后，下拉框同步到当前激活地图。
        map_selector_index_ = active_map;
        last_active_map_ = active_map;
    } else if (map_selector_index_ != active_map && map_selector_index_ >= 0 && map_selector_index_ < map_count) {
        // 下拉框索引先于 activeMap 变化，说明用户在弹出列表里选择了新地图。
        ctx_.project_workflow.switchMap(map_selector_index_);
        last_active_map_ = ctx_.document.project_.activeMap();
        if (map_selector_index_ != last_active_map_) map_selector_index_ = last_active_map_;
    }
    map_label_storage_.resize(maps.size());
    for (size_t i = 0; i < maps.size(); ++i) map_label_storage_[i] = maps[i].name;
    map_label_ptrs_.resize(maps.size());
    for (size_t i = 0; i < maps.size(); ++i) map_label_ptrs_[i] = map_label_storage_[i].c_str();
    if (map_label_ptrs_.empty()) map_label_ptrs_.push_back("");
    if (map_selector_index_ < 0 || map_selector_index_ >= map_count) {
        map_selector_index_ = active_map;
        last_active_map_ = active_map;
    }
    header_maps_->setBounds(cx, cy, cw - 30, 0);
    header_maps_->setText(trf(Str::HeaderProjectMaps, map_count));
    cy += 18;
    map_dropdown_->setBounds(cx, cy, cw, 24);
    map_dropdown_->setRawItems(map_label_ptrs_.data(), map_count);
    map_dropdown_->setSelected(&map_selector_index_);
    cy += 30;
    const int map_btn_w = cw / 2 - 4;
    new_map_btn_->setBounds(cx, cy, map_btn_w, 22);
    new_map_btn_->setLabel(tr(Str::ButtonNewMap));
    delete_map_btn_->setBounds(cx + map_btn_w + 8, cy, map_btn_w, 22);
    delete_map_btn_->setLabel(tr(Str::ButtonDeleteMap));
    cy += 28;
    const bool has_maps = !ctx_.document.project_.maps().empty();
    header_map_name_->visible = has_maps;
    map_name_field_->visible = has_maps;
    if (has_maps) {
        const int active = std::max(
            0, std::min(ctx_.document.project_.activeMap(), static_cast<int>(ctx_.document.project_.maps().size()) - 1));
        header_map_name_->setBounds(cx, cy, cw, 0);
        header_map_name_->setText(tr(Str::HeaderMapName));
        cy += 16;
        map_name_edit_ = ctx_.document.project_.maps()[static_cast<size_t>(active)].name;
        map_name_field_->setBounds(cx, cy, cw, 20);
        cy += 26;
    }
    {
        const int action_w = (cw - 3 * 6) / 4;
        play_btn_->setBounds(cx, cy, action_w, 24);
        test_btn_->setBounds(cx + action_w + 6, cy, action_w, 24);
        pause_btn_->setBounds(cx + (action_w + 6) * 2, cy, action_w, 24);
        end_btn_->setBounds(cx + (action_w + 6) * 3, cy, action_w, 24);
        play_btn_->setActive(ctx_.session.run_mode_ == RunMode::Play);
        test_btn_->setActive(ctx_.session.run_mode_ == RunMode::Test);
        pause_btn_->setActive(ctx_.session.session_paused_);
        end_btn_->setActive(false);
        cy += 30;
    }
    sep1_->setBounds(cx, cy, cw, 1);
    cy += 12;

    const int help_y = ry + rh - 132;
    const int content_bottom = help_y - 12;
    const core::Terrain& terrain = ctx_.document.world_.terrain();
    const auto& regions = ctx_.document.world_.regions().regions();
    const auto& lights = ctx_.document.world_.lights();

    overview_header_->setBounds(cx, cy, cw, 18);
    overview_header_->setLabel(tr(Str::HeaderScene));
    overview_header_->setExpanded(ctx_.preferences.settings_.overview_expanded);
    cy += 20;

    overview_group_->visible = ctx_.preferences.settings_.overview_expanded;
    if (ctx_.preferences.settings_.overview_expanded) {
        scene_grid_label_->setBounds(cx, cy, cw, 0);
        scene_grid_label_->setText(trf(Str::SceneGrid, terrain.cellsX(), terrain.cellsZ(),
                                      static_cast<double>(terrain.cellSize())));
        scene_grid_label_->setColorOverride(false, core::Rgba{});
        cy += 18;
        scene_verts_label_->setBounds(cx, cy, cw, 0);
        scene_verts_label_->setText(trf(Str::SceneVerts, terrain.vertsX() * terrain.vertsZ(),
                                       static_cast<double>(terrain.sizeX()), static_cast<double>(terrain.sizeZ())));
        scene_verts_label_->setColorOverride(false, core::Rgba{});
        cy += 18;
        scene_counts_label_->setBounds(cx, cy, cw, 0);
        scene_counts_label_->setText(trf(Str::SceneCounts, static_cast<int>(ctx_.document.world_.actors().size()),
                                        static_cast<int>(regions.size()) - 1,
                                        static_cast<int>(lights.size())));
        scene_counts_label_->setColorOverride(false, core::Rgba{});
        cy += 22;

        const auto& actors = ctx_.document.world_.actors();
        const int entity_count = static_cast<int>(actors.size() + lights.size());
        header_objects_->setBounds(cx, cy, cw, 0);
        header_objects_->setText(trf(Str::HeaderObjectList, entity_count));
        cy += 18;
        const int object_limit = content_bottom - 96;
        int shown = 0;
        int total_slots = 0;
        for (const std::shared_ptr<core::Actor>& actor_ptr : actors) {
            if (!actor_ptr) continue;
            if (cy + 20 > object_limit) break;
            if (total_slots >= kMaxEntityRows) break;
            const core::Actor& obj = *actor_ptr;
            const core::StaticMeshComponent* mesh_component = obj.getComponent<core::StaticMeshComponent>();
            const core::ColliderComponent* root_collider =
                dynamic_cast<const core::ColliderComponent*>(obj.rootComponent());
            const int mesh_kind = mesh_component ? static_cast<int>(mesh_component->mesh()) : 0;
            const std::string fallback_name =
                (!mesh_component && root_collider != nullptr) ? tr(Str::PrimitiveCollisionVolume)
                                                              : primitiveLabel(mesh_kind);
            const std::string name = obj.name().empty() ? fallback_name : obj.name();
            const int slot = total_slots++;
            entity_kind_[slot] = 1;
            entity_actor_id_[slot] = obj.id();
            entity_label_storage_[slot] = formatString("#%d  %s", obj.id(), name.c_str());
            entity_icon_cx_[slot] = cx + 17;
            entity_icon_cy_[slot] = cy + 10;
            entity_icon_color_[slot] = obj.color();
            entity_rows_[slot]->visible = true;
            entity_rows_[slot]->setBounds(cx, cy, cw, 20);
            entity_rows_[slot]->setLabel(entity_label_storage_[slot].c_str());
            entity_rows_[slot]->setActive(obj.id() == ctx_.selection.selected_object_id_);
            entity_icons_[slot]->visible = true;
            cy += 22;
            ++shown;
        }
        for (size_t i = 0; i < lights.size(); ++i) {
            if (cy + 20 > object_limit) break;
            if (total_slots >= kMaxEntityRows) break;
            const core::Light& light = lights[i];
            const std::string name =
                light.name.empty() ? formatString("Light %d", static_cast<int>(i) + 1) : light.name;
            const int slot = total_slots++;
            entity_kind_[slot] = 2;
            entity_light_index_[slot] = static_cast<int>(i);
            entity_label_storage_[slot] = formatString("L%d  %s", static_cast<int>(i) + 1, name.c_str());
            entity_icon_cx_[slot] = cx + 17;
            entity_icon_cy_[slot] = cy + 10;
            entity_icon_color_[slot] = light.color;
            entity_rows_[slot]->visible = true;
            entity_rows_[slot]->setBounds(cx, cy, cw, 20);
            entity_rows_[slot]->setLabel(entity_label_storage_[slot].c_str());
            entity_rows_[slot]->setActive(ctx_.selection.selected_object_id_ == 0 &&
                                          ctx_.selection.selected_light_ == static_cast<int>(i));
            entity_icons_[slot]->visible = true;
            cy += 22;
            ++shown;
        }
        for (int i = total_slots; i < kMaxEntityRows; ++i) {
            entity_kind_[i] = 0;
            entity_rows_[i]->visible = false;
            entity_icons_[i]->visible = false;
        }
        more_label_->visible = shown < entity_count;
        if (shown < entity_count) {
            more_label_->setBounds(cx, cy, cw, 0);
            more_label_->setText(trf(Str::MoreObjects, entity_count - shown));
            more_label_->setColorOverride(true, theme::palette().text_faint);
            cy += 18;
        }
        cy += 4;
        sep2_->setBounds(cx, cy, cw, 1);
        cy += 12;
    }

    header_regions_->setBounds(cx, cy, cw, 0);
    header_regions_->setText(tr(Str::HeaderRegions));
    cy += 20;

    int region_row = 0;
    for (size_t i = 1; i < regions.size(); ++i) {
        if (cy + 20 > content_bottom) break;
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
        const int area_w = ui.textWidth(region_area_storage_[slot].c_str(), 12);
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

    sep3_->setBounds(cx, help_y - 12, cw, 1);
    header_tips_->setBounds(cx, help_y, cw, 0);
    header_tips_->setText(tr(Str::HeaderTips));
    int ty = help_y + 20;
    const Str tips[] = {Str::TipOrbit, Str::TipPan, Str::TipZoom, Str::TipTool,
                        Str::TipBrush, Str::TipSave, Str::TipDelete};
    for (int i = 0; i < 7; ++i) {
        tip_labels_[i]->setBounds(cx, ty, cw, 0);
        tip_labels_[i]->setText(tr(tips[i]));
        tip_labels_[i]->setColorOverride(true, theme::palette().text_dim);
        ty += 16;
    }
}

}  // namespace editor
}  // namespace cec