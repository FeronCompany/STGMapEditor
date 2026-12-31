#include "panels/MapOverviewPanel.h"
#include "editor/EditorPorts.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "editor/EditorSidebarContext.h"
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
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_mapoverview {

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

}  // namespace detail_mapoverview
using namespace detail_mapoverview;

MapOverviewPanel::MapOverviewPanel(EditorSidebarContext ctx) : ctx_(ctx) {
    header_maps_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    map_dropdown_ = static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(nullptr)));
    new_map_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    new_map_btn_->setOnClick([this]() { ctx_.project_workflow.createNewMap(); });
    delete_map_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_map_btn_->setOnClick([this]() { ctx_.dialogs.requestDeleteMap(); });
    header_map_name_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    map_name_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&map_name_edit_)));
    map_name_field_->setOnChange([this](const std::string& value) { ctx_.project_workflow.renameActiveMap(value); });

    play_btn_ = static_cast<core::UiIconButton*>(addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int cx, int cy, int /*w*/, int /*h*/) {
            const bool active = ctx_.session.run_mode_ == RunMode::Play;
            paintPlayIcon(ui, cx, cy, active ? theme::palette().accent : theme::palette().text);
        })));
    play_btn_->setOnClick([this]() { ctx_.session.startPlaySession(); });
    test_btn_ = static_cast<core::UiIconButton*>(addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int cx, int cy, int /*w*/, int /*h*/) {
            const bool active = ctx_.session.run_mode_ == RunMode::Test;
            paintTestIcon(ui, cx, cy, active ? theme::palette().accent : theme::palette().text);
        })));
    test_btn_->setOnClick([this]() { ctx_.session.startTestSession(); });
    pause_btn_ = static_cast<core::UiIconButton*>(addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int cx, int cy, int /*w*/, int /*h*/) {
            const bool active_session = ctx_.session.run_mode_ != RunMode::None;
            const core::Rgba color = ctx_.session.session_paused_
                                         ? theme::palette().warning
                                         : (active_session ? theme::palette().text : theme::palette().text_faint);
            paintPauseIcon(ui, cx, cy, color);
        })));
    pause_btn_->setOnClick([this]() { ctx_.session.togglePauseSession(); });
    end_btn_ = static_cast<core::UiIconButton*>(addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int cx, int cy, int /*w*/, int /*h*/) {
            const bool active_session = ctx_.session.run_mode_ != RunMode::None;
            const core::Rgba color = active_session ? theme::palette().warning : theme::palette().text_faint;
            paintEndIcon(ui, cx, cy, color);
        })));
    end_btn_->setOnClick([this]() { ctx_.session.endRunSession(); });

    sep1_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));

    overview_header_ =
        static_cast<core::UiCollapseHeader*>(addChild(std::make_unique<core::UiCollapseHeader>("", true)));
    overview_header_->setOnToggle([this](bool expanded) { ctx_.preferences.settings_.overview_expanded = expanded; });

    overview_group_ = static_cast<core::UiGroupNode*>(addChild(std::make_unique<core::UiGroupNode>()));
    scene_grid_label_ = static_cast<core::UiLabel*>(overview_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
    scene_verts_label_ = static_cast<core::UiLabel*>(overview_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
    scene_counts_label_ = static_cast<core::UiLabel*>(overview_group_->addChild(std::make_unique<core::UiLabel>("", 12)));

    tooltip_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        // 悬停提示仅在面板可见时绘制。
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

void MapOverviewPanel::drawSelf(core::Ui& ui) { (void)ui; }

int MapOverviewPanel::preferredHeight() const {
    const bool has_maps = !ctx_.document.project_.maps().empty();
    const bool expanded = ctx_.preferences.settings_.overview_expanded;
    return 18 + 30 + 28 + (has_maps ? 42 : 0) + 30 + 12 + 20 + (expanded ? 58 : 0);
}

void MapOverviewPanel::layoutSelf() {
    const int cx = x();
    const int cw = width();
    int cy = y();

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
    }
    setBounds(x(), y(), width(), cy - y());
}

}  // namespace editor
}  // namespace cec
