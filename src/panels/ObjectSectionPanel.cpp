#include "panels/ObjectSectionPanel.h"
#include "editor/EditorPorts.h"
#include "editor/EditorLayout.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "editor/EditorLeftSectionContext.h"
#include "editor/EditorUiIds.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/SelectionState.h"
#include "editor/SunSkyController.h"
#include "editor/EditorTypes.h"
#include "editor/ToolState.h"
#include "editor/PlacementState.h"
#include "editor/DockState.h"
#include "editor/PlacementController.h"
#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"
#include "scene/ActorClasses.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace {

constexpr int kIdClassMenuEdit = ui_id_ranges::kObjectSectionMenu.control(0);
constexpr int kIdClassMenuDelete = ui_id_ranges::kObjectSectionMenu.control(1);

}  // namespace

ObjectSectionPanel::ObjectSectionPanel(EditorLeftSectionContext ctx) : ctx_(ctx) {
    const Str tab_labels[3] = {Str::HeaderPrimitives, Str::CategoryCustom, Str::CategoryGroups};
    for (int i = 0; i < 3; ++i) {
        core::UiTab* tab = static_cast<core::UiTab*>(addChild(std::make_unique<core::UiTab>("")));
        tabs_[i] = tab;
        tab->setLabel(tr(tab_labels[i]));
        tab->setOnClick([this, i]() {
            active_tab_ = i;
            if (i == 2) {
                ctx_.placement.place_enabled_ = false;
                ctx_.placement.place_collision_volume_ = false;
                ctx_.placement.place_audio_source_ = false;
                ctx_.placement.place_player_actor_ = false;
                ctx_.placement.place_camera_actor_ = false;
                ctx_.placement.place_custom_class_key_.clear();
                return;
            }
            if (i == 0) {
                if (ctx_.tool.object_category_ == ObjectCategory::Custom) {
                    ctx_.placement.place_enabled_ = false;
                    ctx_.placement.place_collision_volume_ = false;
                    ctx_.placement.place_audio_source_ = false;
                    ctx_.placement.place_player_actor_ = false;
                    ctx_.placement.place_camera_actor_ = false;
                    ctx_.placement.place_custom_class_key_.clear();
                    ctx_.tool.object_category_ = ObjectCategory::Basic;
                }
                return;
            }
            if (ctx_.tool.object_category_ != ObjectCategory::Custom) {
                ctx_.placement.place_enabled_ = false;
                ctx_.placement.place_collision_volume_ = false;
                ctx_.placement.place_audio_source_ = false;
                ctx_.placement.place_player_actor_ = false;
                ctx_.placement.place_camera_actor_ = false;
                ctx_.placement.place_custom_class_key_.clear();
                ctx_.tool.object_category_ = ObjectCategory::Custom;
            }
        });
    }

    sep_top_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));

    custom_header_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    create_class_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    create_class_btn_->setOnClick([this]() { ctx_.dialogs.openCreateClass(); });
    custom_hint_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    custom_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    custom_scroll_view_->setRowStep(28.0f);
    for (int i = 0; i < kCustomRows; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(
            custom_scroll_view_->addChild(std::make_unique<core::UiListRow>("")));
        custom_rows_[i] = row;
        row->setOnClick([this, i]() {
            if (class_menu_open_) return;
            const std::string key = custom_row_keys_[i];
            if (key.empty()) return;
            const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Custom &&
                                ctx_.placement.place_custom_class_key_ == key;
            if (active) {
                ctx_.placement.place_enabled_ = false;
                ctx_.placement.place_custom_class_key_.clear();
                ctx_.status.setStatus(tr(Str::StatusReady));
            } else {
                ctx_.placement.place_enabled_ = true;
                ctx_.placement.place_collision_volume_ = false;
                ctx_.placement.place_audio_source_ = false;
                ctx_.placement.place_player_actor_ = false;
                ctx_.placement.place_camera_actor_ = false;
                ctx_.tool.object_category_ = ObjectCategory::Custom;
                ctx_.placement.place_custom_class_key_ = key;
                ctx_.status.setStatus(tr(Str::HintPlaceCustomClass));
            }
        });
    }

    // 基础物体面板内的“光源”分类：展开后统一列出点光源 / 圆锥光源 / 定向光源。
    cat_lights_ = static_cast<core::UiCollapseHeader*>(
        addChild(std::make_unique<core::UiCollapseHeader>("", light_expanded_)));
    cat_lights_->setOnToggle([this](bool expanded) { light_expanded_ = expanded; });
    for (int i = 0; i < 3; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
        light_type_rows_[i] = row;
        row->setOnClick([this, i]() {
            const core::LightType type = static_cast<core::LightType>(i);
            const bool add_placing = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Light;
            if (add_placing && ctx_.placement.place_light_type_ == type) {
                ctx_.placement.place_enabled_ = false;
                ctx_.status.setStatus(tr(Str::StatusReady));
            } else {
                ctx_.placement.place_enabled_ = true;
                ctx_.placement.place_collision_volume_ = false;
                ctx_.placement.place_audio_source_ = false;
                ctx_.placement.place_player_actor_ = false;
                ctx_.placement.place_camera_actor_ = false;
                ctx_.tool.object_category_ = ObjectCategory::Light;
                ctx_.placement.place_light_type_ = type;
                ctx_.status.setStatus(tr(Str::HintPlaceLight));
            }
        });
        core::UiPaint* icon = static_cast<core::UiPaint*>(
            addChild(std::make_unique<core::UiPaint>([this, i](core::Ui& ui) {
                drawLightTypeIcon(ui, static_cast<core::LightType>(i), light_type_icon_x_[i],
                                  light_type_icon_y_[i], light_type_icon_color_[i]);
            })));
        light_type_icons_[i] = icon;
    }

    // 光源分类末尾的太阳与天空条目：点击布置太阳/添加天空并跳转到参数面板；已存在时点击直接选中。
    sun_row_ = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
    sun_row_->setOnClick([this]() {
        if (ctx_.document.world_.hasSun()) {
            ctx_.selection.selectSun();
            ctx_.tool.tool_ = ToolMode::Object;
            ctx_.tool.object_category_ = ObjectCategory::Light;
            ctx_.dock.openParamPanel();
            ctx_.status.setStatus(tr(Str::StatusSunSelected));
            return;
        }
        ctx_.sun_sky.placeSun();
        ctx_.dock.openParamPanel();
    });
    sun_icon_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        drawSunIcon(ui, sun_icon_x_, sun_icon_y_, sun_icon_color_);
    })));
    sky_row_ = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
    sky_row_->setOnClick([this]() {
        if (ctx_.document.world_.hasSky()) {
            ctx_.selection.selectSky();
            ctx_.tool.tool_ = ToolMode::Object;
            ctx_.tool.object_category_ = ObjectCategory::Light;
            ctx_.dock.openParamPanel();
            ctx_.status.setStatus(tr(Str::StatusSkySelected));
            return;
        }
        ctx_.sun_sky.addSky();
        ctx_.dock.openParamPanel();
    });
    sky_icon_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        drawSkyIcon(ui, sky_icon_x_, sky_icon_y_, sky_icon_color_);
    })));

    // 基础物体分类折叠标题：几何体（原有基础图元）与物理（碰撞体积/空气墙）。
    cat_geometry_ = static_cast<core::UiCollapseHeader*>(
        addChild(std::make_unique<core::UiCollapseHeader>("", ctx_.preferences.settings_.primitives_geometry_expanded)));
    cat_geometry_->setOnToggle([this](bool expanded) {
        ctx_.preferences.settings_.primitives_geometry_expanded = expanded;
        ctx_.preferences.saveSettings();
    });
    cat_physics_ = static_cast<core::UiCollapseHeader*>(
        addChild(std::make_unique<core::UiCollapseHeader>("", ctx_.preferences.settings_.primitives_physics_expanded)));
    cat_physics_->setOnToggle([this](bool expanded) {
        ctx_.preferences.settings_.primitives_physics_expanded = expanded;
        ctx_.preferences.saveSettings();
    });
    cat_audio_ = static_cast<core::UiCollapseHeader*>(
        addChild(std::make_unique<core::UiCollapseHeader>("", ctx_.preferences.settings_.primitives_audio_expanded)));
    cat_audio_->setOnToggle([this](bool expanded) {
        ctx_.preferences.settings_.primitives_audio_expanded = expanded;
        ctx_.preferences.saveSettings();
    });
    cat_camera_ = static_cast<core::UiCollapseHeader*>(
        addChild(std::make_unique<core::UiCollapseHeader>("", camera_expanded_)));
    cat_camera_->setOnToggle([this](bool expanded) { camera_expanded_ = expanded; });

    for (int i = 0; i < core::primitiveKindCount(); ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
        primitive_rows_[i] = row;
        row->setOnClick([this, i]() {
            const core::PrimitiveKind kind = static_cast<core::PrimitiveKind>(i);
            const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                                !ctx_.placement.place_collision_volume_ && !ctx_.placement.place_audio_source_ &&
                                !ctx_.placement.place_player_actor_ && !ctx_.placement.place_camera_actor_ &&
                                ctx_.placement.place_kind_ == kind;
            if (active) {
                ctx_.placement.place_enabled_ = false;
            } else {
                ctx_.placement.place_kind_ = kind;
                ctx_.placement.place_collision_volume_ = false;
                ctx_.placement.place_audio_source_ = false;
                ctx_.placement.place_player_actor_ = false;
                ctx_.placement.place_camera_actor_ = false;
                ctx_.tool.object_category_ = ObjectCategory::Basic;
                ctx_.placement.place_enabled_ = true;
            }
        });
        core::UiPaint* icon = static_cast<core::UiPaint*>(
            addChild(std::make_unique<core::UiPaint>([this, i](core::Ui& ui) {
                drawPrimitiveIcon(ui, i, prim_icon_x_[i], prim_icon_y_[i], prim_icon_color_[i]);
            })));
        primitive_icons_[i] = icon;
    }

    // 物理分类：碰撞体积（空气墙）。
    collision_volume_row_ = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
    collision_volume_row_->setOnClick([this]() {
        const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                            ctx_.placement.place_collision_volume_;
        if (active) {
            ctx_.placement.place_enabled_ = false;
            ctx_.placement.place_collision_volume_ = false;
        } else {
            ctx_.placement.place_collision_volume_ = true;
            ctx_.placement.place_audio_source_ = false;
            ctx_.placement.place_player_actor_ = false;
            ctx_.placement.place_camera_actor_ = false;
            ctx_.tool.object_category_ = ObjectCategory::Basic;
            ctx_.placement.place_enabled_ = true;
        }
    });
    collision_volume_icon_ = static_cast<core::UiPaint*>(
        addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
            drawCollisionVolumeIcon(ui, collision_icon_x_, collision_icon_y_, collision_icon_color_);
        })));

    // 音频分类：音源对象，点击后进入放置模式，在场景中自动创建音源 Actor。
    audio_source_row_ = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
    audio_source_row_->setOnClick([this]() {
        const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                            ctx_.placement.place_audio_source_;
        if (active) {
            ctx_.placement.place_enabled_ = false;
            ctx_.placement.place_audio_source_ = false;
            ctx_.placement.place_player_actor_ = false;
            ctx_.placement.place_camera_actor_ = false;
        } else {
            ctx_.placement.place_audio_source_ = true;
            ctx_.placement.place_collision_volume_ = false;
            ctx_.placement.place_player_actor_ = false;
            ctx_.placement.place_camera_actor_ = false;
            ctx_.placement.place_custom_class_key_.clear();
            ctx_.tool.object_category_ = ObjectCategory::Basic;
            ctx_.placement.place_enabled_ = true;
        }
    });
    audio_source_icon_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        const core::Rgba color = audio_icon_color_;
        const int cx = audio_icon_x_ + 9;
        const int cy = audio_icon_y_ + 9;
        ui.fill(cx - 7, cy - 2, 4, 5, color);
        for (int dx = 0; dx < 6; ++dx) {
            const int half = 2 + (dx * 4) / 5;
            ui.fill(cx - 3 + dx, cy - half, 1, half * 2 + 1, color);
        }
        for (int radius : {4, 7}) {
            for (int y = -radius; y <= radius; ++y) {
                if (std::abs(y) > (radius * 7) / 10) continue;
                const int x = static_cast<int>(std::lround(std::sqrt(radius * radius - y * y)));
                ui.fill(cx + 2 + x - 1, cy + y, 2, 1, color);
            }
        }
    })));

    // 角色分类：主角 Actor（立方体模型 + 摄像头组件）。
    cat_character_ = static_cast<core::UiCollapseHeader*>(
        addChild(std::make_unique<core::UiCollapseHeader>("", character_expanded_)));
    cat_character_->setOnToggle([this](bool expanded) { character_expanded_ = expanded; });
    player_row_ = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
    player_row_->setOnClick([this]() {
        const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                            ctx_.placement.place_player_actor_;
        if (active) {
            ctx_.placement.place_enabled_ = false;
            ctx_.placement.place_player_actor_ = false;
        } else {
            ctx_.placement.place_player_actor_ = true;
            ctx_.placement.place_collision_volume_ = false;
            ctx_.placement.place_audio_source_ = false;
            ctx_.placement.place_camera_actor_ = false;
            ctx_.placement.place_custom_class_key_.clear();
            ctx_.tool.object_category_ = ObjectCategory::Basic;
            ctx_.placement.place_enabled_ = true;
        }
    });
    player_icon_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        const core::Rgba color = player_icon_color_;
        const int cx = player_icon_x_ + 9;
        const int cy = player_icon_y_ + 9;
        ui.disk(cx, cy - 5, 3, color);
        ui.fill(cx - 4, cy - 1, 8, 6, color);
        ui.fill(cx - 4, cy + 6, 3, 4, color);
        ui.fill(cx + 1, cy + 6, 3, 4, color);
    })));

    camera_row_ = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
    camera_row_->setOnClick([this]() {
        const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                            ctx_.placement.place_camera_actor_;
        if (active) {
            ctx_.placement.place_enabled_ = false;
            ctx_.placement.place_camera_actor_ = false;
        } else {
            ctx_.placement.place_camera_actor_ = true;
            ctx_.placement.place_collision_volume_ = false;
            ctx_.placement.place_audio_source_ = false;
            ctx_.placement.place_player_actor_ = false;
            ctx_.placement.place_custom_class_key_.clear();
            ctx_.tool.object_category_ = ObjectCategory::Basic;
            ctx_.placement.place_enabled_ = true;
        }
    });
    camera_icon_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        drawCameraIcon(ui, camera_icon_x_, camera_icon_y_, camera_icon_color_);
    })));

    no_placement_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    no_placement_btn_->setOnClick([this]() {
        ctx_.placement.place_enabled_ = false;
        ctx_.placement.place_collision_volume_ = false;
        ctx_.placement.place_audio_source_ = false;
        ctx_.placement.place_player_actor_ = false;
        ctx_.placement.place_camera_actor_ = false;
        ctx_.placement.place_custom_class_key_.clear();
        ctx_.tool.object_category_ = ObjectCategory::Basic;
    });

    place_size_slider_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&ctx_.placement.place_size_, 1.0f, 24.0f)));

    sep_sel_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));

    // ---- 组子面板 ----
    group_header_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    group_add_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    group_add_btn_->setOnClick([this]() {
        ctx_.history.pushUndo(Str::UndoGroupChange);
        const int id = ctx_.document.world_.addGroup();
        selected_group_id_ = id;
        group_name_synced_id_ = -1;
        const core::GroupInfo* info = ctx_.document.world_.findGroup(id);
        ctx_.status.setStatus(trf(Str::StatusGroupAdded, info ? info->name.c_str() : ""));
    });
    for (int i = 0; i < kGroupRows; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
        group_rows_[i] = row;
        row->setOnClick([this, i]() {
            const auto& groups = ctx_.document.world_.groups();
            if (i < 0 || i >= static_cast<int>(groups.size())) return;
            selected_group_id_ = groups[static_cast<size_t>(i)].id;
            group_name_synced_id_ = -1;
        });
        row->visible = false;
        core::UiColorBlock* chip = static_cast<core::UiColorBlock*>(addChild(std::make_unique<core::UiColorBlock>()));
        group_chips_[i] = chip;
        chip->visible = false;
    }
    group_name_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
    group_name_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&group_name_edit_)));
    group_name_field_->setOnChange([this](const std::string& value) {
        core::GroupInfo* info = ctx_.document.world_.findGroup(selected_group_id_);
        if (!info) return;
        const std::string trimmed = trimName(value);
        if (trimmed.empty()) {
            ctx_.status.setStatus(tr(Str::StatusNameEmpty));
            group_name_edit_ = info->name;
            return;
        }
        if (trimmed == info->name && ctx_.document.world_.findGroup(selected_group_id_) != nullptr) {
            group_name_synced_ = info->name;
            return;
        }
        for (const core::GroupInfo& other : ctx_.document.world_.groups()) {
            if (other.id != selected_group_id_ && lowerAscii(trimName(other.name)) == lowerAscii(trimmed)) {
                ctx_.status.setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
                group_name_edit_ = info->name;
                return;
            }
        }
        ctx_.history.pushUndo(Str::UndoGroupChange);
        if (!ctx_.document.world_.renameGroup(selected_group_id_, trimmed)) {
            ctx_.status.setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
            group_name_edit_ = info->name;
            return;
        }
        group_name_synced_ = trimmed;
    });
    group_color_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
    group_color_picker_ =
        static_cast<core::UiColorPicker*>(addChild(std::make_unique<core::UiColorPicker>(&group_color_pick_)));
    group_delete_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    group_delete_btn_->setOnClick([this]() {
        if (selected_group_id_ == 0) return;
        ctx_.history.pushUndo(Str::UndoGroupChange);
        if (!ctx_.document.world_.removeGroup(selected_group_id_)) return;
        selected_group_id_ = 0;
        group_name_synced_id_ = -1;
        ctx_.status.setStatus(tr(Str::StatusGroupDeleted));
    });
}

void ObjectSectionPanel::drawSelf(core::Ui& ui) {
    (void)ui;
    const int cx = x();
    const int cw = width();
    int cy = y();

    const int tab_w = (cw - 12) / 3;
    const Str tab_labels[3] = {Str::HeaderPrimitives, Str::CategoryCustom, Str::CategoryGroups};
    if (active_tab_ == 0 && ctx_.tool.object_category_ == ObjectCategory::Custom) active_tab_ = 1;
    if (active_tab_ == 1 && ctx_.tool.object_category_ != ObjectCategory::Custom) active_tab_ = 0;
    for (int i = 0; i < 3; ++i) {
        tabs_[i]->setBounds(cx + i * (tab_w + 6), cy, tab_w, 24);
        tabs_[i]->setLabel(tr(tab_labels[i]));
        tabs_[i]->setActive(i == active_tab_);
    }
    cy += 32;
    sep_top_->setBounds(cx, cy - 8, cw, 1);

    const bool is_groups = active_tab_ == 2;
    const bool is_custom = !is_groups && ctx_.tool.object_category_ == ObjectCategory::Custom;
    const bool is_basic = !is_groups && !is_custom;
    if (!is_custom) class_menu_open_ = false;

    custom_header_->visible = is_custom;
    custom_hint_->visible = is_custom;
    create_class_btn_->visible = is_custom;
    if (custom_scroll_view_) custom_scroll_view_->visible = false;
    for (int i = 0; i < kCustomRows; ++i) custom_rows_[i]->visible = false;
    cat_lights_->visible = is_basic;
    const bool light_open_all = is_basic && light_expanded_;
    for (int i = 0; i < 3; ++i) {
        light_type_rows_[i]->visible = light_open_all;
        light_type_icons_[i]->visible = light_open_all;
    }
    sun_row_->visible = light_open_all;
    sun_icon_->visible = light_open_all;
    sky_row_->visible = light_open_all;
    sky_icon_->visible = light_open_all;

    // 基础物体区可见性（受分类展开/折叠状态控制）
    const bool geometry_open = is_basic && ctx_.preferences.settings_.primitives_geometry_expanded;
    const bool physics_open = is_basic && ctx_.preferences.settings_.primitives_physics_expanded;
    const bool audio_open = is_basic && ctx_.preferences.settings_.primitives_audio_expanded;
    for (int i = 0; i < core::primitiveKindCount(); ++i) {
        primitive_rows_[i]->visible = geometry_open;
        primitive_icons_[i]->visible = geometry_open;
    }
    cat_geometry_->visible = is_basic;
    cat_physics_->visible = is_basic;
    cat_audio_->visible = is_basic;
    collision_volume_row_->visible = physics_open;
    collision_volume_icon_->visible = physics_open;
    audio_source_row_->visible = audio_open;
    audio_source_icon_->visible = audio_open;
    const bool camera_open = is_basic && camera_expanded_;
    cat_camera_->visible = is_basic;
    camera_row_->visible = camera_open;
    camera_icon_->visible = camera_open;
    const bool character_open = is_basic && character_expanded_;
    cat_character_->visible = is_basic;
    player_row_->visible = character_open;
    player_icon_->visible = character_open;
    no_placement_btn_->visible = is_basic;
    place_size_slider_->visible = is_basic;
    sep_sel_->visible = is_basic;

    group_header_->visible = false;
    group_add_btn_->visible = false;
    group_name_label_->visible = false;
    group_name_field_->visible = false;
    group_color_label_->visible = false;
    group_color_picker_->visible = false;
    group_delete_btn_->visible = false;
    for (int i = 0; i < kGroupRows; ++i) {
        group_rows_[i]->visible = false;
        group_chips_[i]->visible = false;
    }

    if (is_groups) {
        auto& groups = ctx_.document.world_.groups();
        if (selected_group_id_ != 0) {
            bool found = false;
            for (const core::GroupInfo& info : groups) {
                if (info.id == selected_group_id_) {
                    found = true;
                    break;
                }
            }
            if (!found) selected_group_id_ = 0;
        }
        group_header_->visible = true;
        group_header_->setBounds(cx, cy, cw, 0);
        group_header_->setText(tr(Str::HeaderGroups));
        cy += 20;
        group_add_btn_->visible = true;
        group_add_btn_->setBounds(cx, cy, cw, 24);
        group_add_btn_->setLabel(tr(Str::ButtonAddGroup));
        cy += 32;
        const int shown = std::min(static_cast<int>(groups.size()), kGroupRows);
        for (int i = 0; i < shown; ++i) {
            const core::GroupInfo& info = groups[static_cast<size_t>(i)];
            group_row_labels_[i] = info.name;
            group_rows_[i]->visible = true;
            group_rows_[i]->setBounds(cx, cy, cw, 22);
            group_rows_[i]->setLabel(group_row_labels_[i]);
            group_rows_[i]->setActive(info.id == selected_group_id_);
            group_chips_[i]->visible = true;
            group_chips_[i]->setBounds(cx + 10, cy + 7, 8, 8);
            group_chips_[i]->setColor(core::toRgba(info.color));
            group_chips_[i]->setBorder(theme::palette().marker_stroke);
            cy += 24;
        }
        core::GroupInfo* selected = ctx_.document.world_.findGroup(selected_group_id_);
        const bool has_selected = selected != nullptr;
        group_name_label_->visible = has_selected;
        group_name_field_->visible = has_selected;
        group_color_label_->visible = has_selected;
        group_color_picker_->visible = has_selected;
        group_delete_btn_->visible = true;
        group_delete_btn_->setEnabled(has_selected);
        if (has_selected) {
            if (group_name_synced_id_ != selected->id || group_name_synced_ != selected->name) {
                group_name_synced_id_ = selected->id;
                group_name_synced_ = selected->name;
                group_name_edit_ = selected->name;
            }
            cy += 8;
            group_name_label_->setBounds(cx, cy, cw, 14);
            group_name_label_->setText(tr(Str::GroupNameLabel));
            group_name_label_->setColorOverride(true, theme::palette().text_dim);
            cy += 16;
            group_name_field_->setBounds(cx, cy, cw, 20);
            cy += 26;
            group_color_label_->setBounds(cx, cy, cw, 14);
            group_color_label_->setText(tr(Str::HeaderColor));
            group_color_label_->setColorOverride(true, theme::palette().text_dim);
            cy += 16;
            if (group_color_sync_id_ != selected->id || selected->color.x != group_color_sync_source_.x ||
                selected->color.y != group_color_sync_source_.y || selected->color.z != group_color_sync_source_.z) {
                group_color_sync_id_ = selected->id;
                group_color_sync_source_ = selected->color;
                group_color_pick_ = selected->color;
            }
            group_color_picker_->setBounds(cx, cy, 24, 18);
            cy += 26;
        }
        group_delete_btn_->setBounds(cx, cy, cw, 24);
        group_delete_btn_->setLabel(tr(Str::ButtonDeleteGroup));
        return;
    }

    if (is_custom) {
        custom_header_->setBounds(cx, cy, cw, 0);
        custom_header_->setText(tr(Str::CategoryCustom));
        cy += 20;
        create_class_btn_->setBounds(cx, cy, cw, 24);
        create_class_btn_->setLabel(tr(Str::CreateCustomClass));
        cy += 30;

        const bool input_phase = ctx_.ui.isInputPhase();
        const core::MouseState& mouse = ctx_.input.mouse;
        if (input_phase && mouse.right_pressed) class_menu_open_ = false;

        core::ensureBuiltinActorClasses();
        std::vector<core::ActorClassInfo> classes;
        for (const core::ActorClassInfo& info : core::listActorClasses()) {
            if (info.source == core::ActorClassSource::EngineCpp || info.source == core::ActorClassSource::EditorCpp) {
                continue;
            }
            classes.push_back(info);
        }
        std::sort(classes.begin(), classes.end(), [](const core::ActorClassInfo& a, const core::ActorClassInfo& b) {
            if (a.source != b.source) return static_cast<int>(a.source) < static_cast<int>(b.source);
            return a.display_name < b.display_name;
        });

        for (int i = 0; i < kCustomRows; ++i) custom_row_keys_[i].clear();
        if (classes.empty()) {
            class_menu_open_ = false;
            custom_hint_->visible = true;
            custom_hint_->setBounds(cx, cy, cw, 0);
            custom_hint_->setText(tr(Str::HintNoCustomClasses));
            custom_hint_->setColorOverride(true, theme::palette().text_dim);
            return;
        }
        custom_hint_->visible = false;

        const int list_bottom = y() + height() - 8;
        const int view_h = std::max(20, list_bottom - cy);
        const int row_h = 26;
        const int row_step = row_h + 2;
        const int total = std::min(static_cast<int>(classes.size()), kCustomRows);
        if (custom_scroll_view_) {
            custom_scroll_view_->visible = true;
            custom_scroll_view_->setBounds(cx, cy, cw, view_h);
            custom_scroll_view_->setContentHeight(static_cast<float>(total * row_step));
        }
        const float scroll = custom_scroll_view_ ? custom_scroll_view_->scroll() : 0.0f;
        const bool placing = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Custom;
        for (int i = 0; i < total; ++i) {
            const int ry = cy + 2 + i * row_step - static_cast<int>(scroll);
            if (ry + row_h <= cy || ry >= list_bottom) continue;
            const core::ActorClassInfo& info = classes[static_cast<size_t>(i)];
            const bool active = placing && ctx_.placement.place_custom_class_key_ == info.type_key;
            std::string label = info.display_name;
            label += "  [";
            if (info.source == core::ActorClassSource::PdScript) {
                label += tr(Str::CustomClassKindScript);
            } else if (info.source == core::ActorClassSource::ProjectCpp) {
                label += tr(Str::CustomClassKindCpp);
            } else {
                label += tr(Str::ClassEditorCustomClass);
            }
            label += "]";
            custom_row_keys_[i] = info.type_key;
            custom_rows_[i]->visible = true;
            custom_rows_[i]->setBounds(cx, ry, cw, row_h);
            custom_rows_[i]->setLabel(label);
            custom_rows_[i]->setActive(active);
            // 右键点击可放置物体类条目：弹出菜单（编辑 / 删除类）。
            if (input_phase && mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw &&
                mouse.y < ry + row_h && mouse.x < x() + width()) {
                class_menu_open_ = true;
                class_menu_key_ = info.type_key;
                class_menu_x_ = mouse.x;
                class_menu_y_ = mouse.y;
            }
        }
        return;
    }

    const int row_h = 26;
    // 几何体分类：基础图元（含平面）
    cat_geometry_->setBounds(cx, cy, cw, 22);
    cat_geometry_->setLabel(tr(Str::CategoryGeometry));
    cat_geometry_->setExpanded(ctx_.preferences.settings_.primitives_geometry_expanded);
    cy += 26;
    if (ctx_.preferences.settings_.primitives_geometry_expanded) {
        const int primitive_count = core::primitiveKindCount();
        for (int i = 0; i < primitive_count; ++i) {
            const int ry = cy + i * (row_h + 3);
            const core::PrimitiveKind kind = static_cast<core::PrimitiveKind>(i);
            const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                                !ctx_.placement.place_collision_volume_ && !ctx_.placement.place_audio_source_ &&
                                !ctx_.placement.place_player_actor_ && !ctx_.placement.place_camera_actor_ &&
                                ctx_.placement.place_kind_ == kind;
            primitive_rows_[i]->setBounds(cx, ry, cw, row_h);
            primitive_rows_[i]->setLabel(primitiveLabel(i));
            primitive_rows_[i]->setActive(active);
            prim_icon_x_[i] = cx + 8;
            prim_icon_y_[i] = ry + 4;
            prim_icon_color_[i] = active ? theme::palette().text_on_active : theme::palette().text_dim;
        }
        cy += core::primitiveKindCount() * (row_h + 3) + 2;
    }
    // 物理分类：碰撞体积（空气墙）
    cat_physics_->setBounds(cx, cy, cw, 22);
    cat_physics_->setLabel(tr(Str::CategoryPhysics));
    cat_physics_->setExpanded(ctx_.preferences.settings_.primitives_physics_expanded);
    cy += 26;
    if (ctx_.preferences.settings_.primitives_physics_expanded) {
        const int ry = cy;
        const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                            ctx_.placement.place_collision_volume_;
        collision_volume_row_->setBounds(cx, ry, cw, row_h);
        collision_volume_row_->setLabel(tr(Str::PrimitiveCollisionVolume));
        collision_volume_row_->setActive(active);
        collision_icon_x_ = cx + 8;
        collision_icon_y_ = ry + 4;
        collision_icon_color_ = active ? theme::palette().text_on_active : theme::palette().text_dim;
        cy += row_h + 5;
    }
    // 音频分类：音源对象
    cat_audio_->setBounds(cx, cy, cw, 22);
    cat_audio_->setLabel(pick("音频", "Audio"));
    cat_audio_->setExpanded(ctx_.preferences.settings_.primitives_audio_expanded);
    cy += 26;
    if (ctx_.preferences.settings_.primitives_audio_expanded) {
        const int ry = cy;
        const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                            ctx_.placement.place_audio_source_;
        audio_source_row_->setBounds(cx, ry, cw, row_h);
        audio_source_row_->setLabel(pick("音源", "Sound Source"));
        audio_source_row_->setActive(active);
        audio_icon_x_ = cx + 8;
        audio_icon_y_ = ry + 4;
        audio_icon_color_ = active ? theme::palette().text_on_active : theme::palette().text_dim;
        cy += row_h + 5;
    }
    // 光源分类：统一列出点光源 / 圆锥光源 / 定向光源，点击条目进行放置。
    cat_lights_->setBounds(cx, cy, cw, 22);
    cat_lights_->setLabel(tr(Str::ToolLight));
    cat_lights_->setExpanded(light_expanded_);
    cy += 26;
    if (light_expanded_) {
        const bool light_placing = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Light;
        const Str light_labels[3] = {Str::LightTypePoint, Str::LightTypeSpot, Str::LightTypeDirectional};
        for (int i = 0; i < 3; ++i) {
            const core::LightType type = static_cast<core::LightType>(i);
            const bool active = light_placing && ctx_.placement.place_light_type_ == type;
            light_type_rows_[i]->setBounds(cx, cy, cw, row_h);
            light_type_rows_[i]->setLabel(tr(light_labels[i]));
            light_type_rows_[i]->setActive(active);
            light_type_icon_x_[i] = cx + 8;
            light_type_icon_y_[i] = cy + 4;
            light_type_icon_color_[i] = active ? theme::palette().text_on_active : theme::palette().text_dim;
            cy += row_h + 5;
        }
        // 太阳：已布置时置灰禁用；未布置时点击即布置太阳（同时补上天空）并选中。
        const bool has_sun = ctx_.document.world_.hasSun();
        sun_row_->setBounds(cx, cy, cw, row_h);
        sun_row_->setLabel(tr(Str::LightCategorySun));
        sun_row_->setActive(ctx_.selection.sun_selected_);
        sun_icon_x_ = cx + 8;
        sun_icon_y_ = cy + 4;
        sun_icon_color_ = ctx_.selection.sun_selected_ ? theme::palette().text_on_active
                           : (has_sun ? theme::palette().text_faint : theme::palette().text_dim);
        cy += row_h + 5;
        // 天空：已添加时置灰；未添加时点击即添加天空效果并选中。
        const bool has_sky = ctx_.document.world_.hasSky();
        sky_row_->setBounds(cx, cy, cw, row_h);
        sky_row_->setLabel(tr(Str::LightCategorySky));
        sky_row_->setActive(ctx_.selection.sky_selected_);
        sky_icon_x_ = cx + 8;
        sky_icon_y_ = cy + 4;
        sky_icon_color_ = ctx_.selection.sky_selected_ ? theme::palette().text_on_active
                           : (has_sky ? theme::palette().text_faint : theme::palette().text_dim);
        cy += row_h + 5;
    }
    // 相机分类：只有摄像头组件的 Actor，可作为主视口目标相机。
    cat_camera_->setBounds(cx, cy, cw, 22);
    cat_camera_->setLabel(pick("相机", "Camera"));
    cat_camera_->setExpanded(camera_expanded_);
    cy += 26;
    if (camera_expanded_) {
        const int ry = cy;
        const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                            ctx_.placement.place_camera_actor_;
        camera_row_->setBounds(cx, ry, cw, row_h);
        camera_row_->setLabel(pick("相机", "Camera"));
        camera_row_->setActive(active);
        camera_icon_x_ = cx + 8;
        camera_icon_y_ = ry + 4;
        camera_icon_color_ = active ? theme::palette().text_on_active : theme::palette().text_dim;
        cy += row_h + 5;
    }
    // 角色分类：主角 Actor（立方体模型 + 摄像头组件）
    cat_character_->setBounds(cx, cy, cw, 22);
    cat_character_->setLabel(pick("角色", "Characters"));
    cat_character_->setExpanded(character_expanded_);
    cy += 26;
    if (character_expanded_) {
        const int ry = cy;
        const bool active = ctx_.placement.place_enabled_ && ctx_.tool.object_category_ == ObjectCategory::Basic &&
                            ctx_.placement.place_player_actor_;
        player_row_->setBounds(cx, ry, cw, row_h);
        player_row_->setLabel(pick("主角", "Player"));
        player_row_->setActive(active);
        player_icon_x_ = cx + 8;
        player_icon_y_ = ry + 4;
        player_icon_color_ = active ? theme::palette().text_on_active : theme::palette().text_dim;
        cy += row_h + 5;
    }
    no_placement_btn_->setBounds(cx, cy, cw, 24);
    no_placement_btn_->setLabel(tr(Str::ButtonNoPlacement));
    no_placement_btn_->setActive(!ctx_.placement.place_enabled_);
    cy += 34;
    place_size_slider_->setBounds(cx, cy, cw, 30);
    place_size_slider_->setLabel(tr(Str::SliderPlaceSize));
    place_size_slider_->setSuffix(" m");
    cy += 40;
    sep_sel_->setBounds(cx, cy, cw, 1);
}

void ObjectSectionPanel::endDraw(core::Ui& ui) {
    if (active_tab_ == 2 && selected_group_id_ > 0 && group_color_sync_id_ == selected_group_id_) {
        core::GroupInfo* info = ctx_.document.world_.findGroup(selected_group_id_);
        const bool picker_changed = group_color_pick_.x != group_color_sync_source_.x ||
                                    group_color_pick_.y != group_color_sync_source_.y ||
                                    group_color_pick_.z != group_color_sync_source_.z;
        const bool source_unchanged =
            info && info->color.x == group_color_sync_source_.x && info->color.y == group_color_sync_source_.y &&
            info->color.z == group_color_sync_source_.z;
        if (info && picker_changed && source_unchanged) {
            ctx_.history.pushUndo(Str::UndoGroupChange);
            ctx_.document.world_.setGroupColor(selected_group_id_,
                                               core::Vec3(group_color_pick_.x, group_color_pick_.y, group_color_pick_.z));
            group_color_sync_source_ = info->color;
        }
    }
    core::UiNode::endDraw(ui);
    drawClassMenu(ui);
}

void ObjectSectionPanel::drawClassMenu(core::Ui& ui) {
    if (!class_menu_open_) return;
    core::ensureBuiltinActorClasses();
    if (ctx_.tool.object_category_ != ObjectCategory::Custom || !core::findActorClass(class_menu_key_)) {
        class_menu_open_ = false;
        class_menu_key_.clear();
        return;
    }
    const core::MouseState& mouse = ctx_.input.mouse;
    const int item_h = 24;
    const int pad = 6;
    const int gap = 2;
    const char* edit_label = tr(Str::ClassContextEdit);
    const char* delete_label = tr(Str::ClassContextDelete);
    const int text_w = std::max(ui.textWidth(edit_label, 12), ui.textWidth(delete_label, 12));
    const int menu_w = std::min(std::max(140, text_w + 32), std::max(40, width() - 8));
    const int menu_h = pad * 2 + item_h * 2 + gap;
    const int panel_x = x();
    const int panel_bottom = y() + height();
    const int menu_x = std::clamp(class_menu_x_, panel_x + 4, std::max(panel_x + 4, panel_x + width() - menu_w - 4));
    const int menu_y = std::clamp(class_menu_y_, 4, std::max(4, panel_bottom - menu_h - 4));

    ui.fill(menu_x + 2, menu_y + 3, menu_w, menu_h, theme::palette().popup_shadow);
    ui.fill(menu_x, menu_y, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(menu_x, menu_y, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(menu_x, menu_y, menu_w, menu_h);

    int action = 0;
    if (ui.button(kIdClassMenuEdit, menu_x + pad, menu_y + pad, menu_w - pad * 2, item_h, edit_label)) action = 1;
    if (ui.button(kIdClassMenuDelete, menu_x + pad, menu_y + pad + item_h + gap, menu_w - pad * 2, item_h,
                  delete_label)) {
        action = 2;
    }

    const bool inside = mouse.x >= menu_x && mouse.x < menu_x + menu_w && mouse.y >= menu_y &&
                        mouse.y < menu_y + menu_h;
    if (action == 1) {
        const std::string key = class_menu_key_;
        class_menu_open_ = false;
        class_menu_key_.clear();
        ctx_.workbenches.openClassEditorForClass(key);
    } else if (action == 2) {
        const std::string key = class_menu_key_;
        class_menu_open_ = false;
        class_menu_key_.clear();
        ctx_.dialogs.requestDeleteClass(key);
    } else if (ui.isInputPhase() && mouse.left_pressed && !inside) {
        class_menu_open_ = false;
        class_menu_key_.clear();
    }
}

}  // namespace editor
}  // namespace cec
