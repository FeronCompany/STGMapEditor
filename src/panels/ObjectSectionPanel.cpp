#include "panels/ObjectSectionPanel.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "app/EditorApp.h"
#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"
#include "scene/ActorClasses.h"
#include "ui/Theme.h"
#include "ui/UiScroll.h"

namespace cec {
namespace editor {

namespace {

constexpr int kIdClassMenuEdit = 2070000;
constexpr int kIdClassMenuDelete = 2070001;

}  // namespace

ObjectSectionPanel::ObjectSectionPanel(EditorApp* app) : app_(app) {
    const Str tab_labels[2] = {Str::HeaderPrimitives, Str::CategoryCustom};
    for (int i = 0; i < 2; ++i) {
        core::UiTab* tab = static_cast<core::UiTab*>(addChild(std::make_unique<core::UiTab>("")));
        tabs_[i] = tab;
        tab->setLabel(tr(tab_labels[i]));
        tab->setOnClick([this, i]() {
            if (i == 0) {
                if (app_->object_category_ == ObjectCategory::Custom) {
                    app_->place_enabled_ = false;
                    app_->place_collision_volume_ = false;
                    app_->place_custom_class_key_.clear();
                    app_->object_category_ = ObjectCategory::Basic;
                }
                return;
            }
            if (app_->object_category_ != ObjectCategory::Custom) {
                app_->place_enabled_ = false;
                app_->place_collision_volume_ = false;
                app_->place_custom_class_key_.clear();
                app_->object_category_ = ObjectCategory::Custom;
            }
        });
    }

    sep_top_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));

    custom_header_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    create_class_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    create_class_btn_->setOnClick([this]() { app_->openCreateClassDialog(); });
    reload_project_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    reload_project_btn_->setOnClick([this]() { app_->reloadProjectResources(); });
    custom_hint_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    for (int i = 0; i < kCustomRows; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
        custom_rows_[i] = row;
        row->setOnClick([this, i]() {
            if (class_menu_open_) return;
            const std::string key = custom_row_keys_[i];
            if (key.empty()) return;
            const bool active = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Custom &&
                                app_->place_custom_class_key_ == key;
            if (active) {
                app_->place_enabled_ = false;
                app_->place_custom_class_key_.clear();
                app_->setStatus(tr(Str::StatusReady));
            } else {
                app_->place_enabled_ = true;
                app_->place_collision_volume_ = false;
                app_->object_category_ = ObjectCategory::Custom;
                app_->place_custom_class_key_ = key;
                app_->setStatus(tr(Str::HintPlaceCustomClass));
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
            const bool add_placing = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Light;
            if (add_placing && app_->place_light_type_ == type) {
                app_->place_enabled_ = false;
                app_->setStatus(tr(Str::StatusReady));
            } else {
                app_->place_enabled_ = true;
                app_->place_collision_volume_ = false;
                app_->object_category_ = ObjectCategory::Light;
                app_->place_light_type_ = type;
                app_->setStatus(tr(Str::HintPlaceLight));
            }
        });
        core::UiPaint* icon = static_cast<core::UiPaint*>(
            addChild(std::make_unique<core::UiPaint>([this, i](core::Ui& ui) {
                drawLightTypeIcon(ui, static_cast<core::LightType>(i), light_type_icon_x_[i],
                                  light_type_icon_y_[i], light_type_icon_color_[i]);
            })));
        light_type_icons_[i] = icon;
    }

    // 基础物体分类折叠标题：几何体（原有基础图元）与物理（碰撞体积/空气墙）。
    cat_geometry_ = static_cast<core::UiCollapseHeader*>(
        addChild(std::make_unique<core::UiCollapseHeader>("", app_->basic_geometry_expanded_)));
    cat_geometry_->setOnToggle([this](bool expanded) {
        app_->basic_geometry_expanded_ = expanded;
        app_->saveSettings();
    });
    cat_physics_ = static_cast<core::UiCollapseHeader*>(
        addChild(std::make_unique<core::UiCollapseHeader>("", app_->basic_physics_expanded_)));
    cat_physics_->setOnToggle([this](bool expanded) {
        app_->basic_physics_expanded_ = expanded;
        app_->saveSettings();
    });

    for (int i = 0; i < 6; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
        primitive_rows_[i] = row;
        row->setOnClick([this, i]() {
            const core::PrimitiveKind kind = static_cast<core::PrimitiveKind>(i);
            const bool active = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Basic &&
                                !app_->place_collision_volume_ && app_->place_kind_ == kind;
            if (active) {
                app_->place_enabled_ = false;
            } else {
                app_->place_kind_ = kind;
                app_->place_collision_volume_ = false;
                app_->object_category_ = ObjectCategory::Basic;
                app_->place_enabled_ = true;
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
        const bool active = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Basic &&
                            app_->place_collision_volume_;
        if (active) {
            app_->place_enabled_ = false;
            app_->place_collision_volume_ = false;
        } else {
            app_->place_collision_volume_ = true;
            app_->object_category_ = ObjectCategory::Basic;
            app_->place_enabled_ = true;
        }
    });
    collision_volume_icon_ = static_cast<core::UiPaint*>(
        addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
            drawCollisionVolumeIcon(ui, collision_icon_x_, collision_icon_y_, collision_icon_color_);
        })));

    no_placement_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    no_placement_btn_->setOnClick([this]() {
        app_->place_enabled_ = false;
        app_->place_collision_volume_ = false;
        app_->place_custom_class_key_.clear();
        app_->object_category_ = ObjectCategory::Basic;
    });

    place_size_slider_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&app_->place_size_, 1.0f, 24.0f)));

    sep_sel_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
}

void ObjectSectionPanel::drawSelf(core::Ui& ui) {
    (void)ui;
    const int cx = app_->left_panel_.x + 14;
    const int cw = app_->left_panel_.w - 28;
    int cy = app_->docker_content_y_;

    const int tab_w = cw / 2 - 4;
    const Str tab_labels[2] = {Str::HeaderPrimitives, Str::CategoryCustom};
    for (int i = 0; i < 2; ++i) {
        tabs_[i]->setBounds(cx + i * (tab_w + 6), cy, tab_w, 24);
        tabs_[i]->setLabel(tr(tab_labels[i]));
        tabs_[i]->setActive(i == 0 ? app_->object_category_ != ObjectCategory::Custom
                                   : app_->object_category_ == ObjectCategory::Custom);
    }
    cy += 32;
    sep_top_->setBounds(cx, cy - 8, cw, 1);

    const bool is_custom = app_->object_category_ == ObjectCategory::Custom;
    const bool is_basic = !is_custom;
    if (!is_custom) class_menu_open_ = false;

    custom_header_->visible = is_custom;
    custom_hint_->visible = is_custom;
    create_class_btn_->visible = is_custom;
    reload_project_btn_->visible = is_custom;
    for (int i = 0; i < kCustomRows; ++i) custom_rows_[i]->visible = false;
    cat_lights_->visible = is_basic;
    for (int i = 0; i < 3; ++i) {
        const bool light_open = is_basic && light_expanded_;
        light_type_rows_[i]->visible = light_open;
        light_type_icons_[i]->visible = light_open;
    }

    // 基础物体区可见性（受分类展开/折叠状态控制）
    const bool geometry_open = is_basic && app_->basic_geometry_expanded_;
    const bool physics_open = is_basic && app_->basic_physics_expanded_;
    for (int i = 0; i < 6; ++i) {
        primitive_rows_[i]->visible = geometry_open;
        primitive_icons_[i]->visible = geometry_open;
    }
    cat_geometry_->visible = is_basic;
    cat_physics_->visible = is_basic;
    collision_volume_row_->visible = physics_open;
    collision_volume_icon_->visible = physics_open;
    no_placement_btn_->visible = is_basic;
    place_size_slider_->visible = is_basic;
    sep_sel_->visible = is_basic;

    if (is_custom) {
        custom_header_->setBounds(cx, cy, cw, 0);
        custom_header_->setText(tr(Str::CategoryCustom));
        cy += 20;
        create_class_btn_->setBounds(cx, cy, cw, 24);
        create_class_btn_->setLabel(tr(Str::CreateCustomClass));
        cy += 28;
        reload_project_btn_->setBounds(cx, cy, cw, 24);
        reload_project_btn_->setLabel(tr(Str::ReloadProjectResources));
        cy += 32;

        const core::MouseState& mouse = app_->input_.mouse;
        if (mouse.right_pressed) class_menu_open_ = false;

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

        const int list_bottom = app_->left_panel_.y + app_->left_panel_.h - 8;
        const int view_h = std::max(20, list_bottom - cy);
        const int row_h = 26;
        const int row_step = row_h + 2;
        const int total = std::min(static_cast<int>(classes.size()), kCustomRows);
        custom_scroll_ = core::UiScroll::update(app_->input_, cx, cy, cw, view_h, custom_scroll_,
                                                static_cast<float>(total * row_step), static_cast<float>(view_h),
                                                static_cast<float>(row_step));
        const bool placing = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Custom;
        for (int i = 0; i < total; ++i) {
            const int ry = cy + 2 + i * row_step - static_cast<int>(custom_scroll_);
            if (ry + row_h <= cy || ry >= list_bottom) continue;
            const core::ActorClassInfo& info = classes[static_cast<size_t>(i)];
            const bool active = placing && app_->place_custom_class_key_ == info.type_key;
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
            if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw &&
                mouse.y < ry + row_h) {
                class_menu_open_ = true;
                class_menu_key_ = info.type_key;
                class_menu_x_ = mouse.x;
                class_menu_y_ = mouse.y;
            }
        }
        core::UiScroll::drawBar(ui, cx + cw - 4, cy, 4, view_h, custom_scroll_,
                                static_cast<float>(total * row_step), static_cast<float>(view_h));
        return;
    }

    const int row_h = 26;
    // 几何体分类：原有 6 种基础图元
    cat_geometry_->setBounds(cx, cy, cw, 22);
    cat_geometry_->setLabel(tr(Str::CategoryGeometry));
    cat_geometry_->setExpanded(app_->basic_geometry_expanded_);
    cy += 26;
    if (app_->basic_geometry_expanded_) {
        for (int i = 0; i < 6; ++i) {
            const int ry = cy + i * (row_h + 3);
            const core::PrimitiveKind kind = static_cast<core::PrimitiveKind>(i);
            const bool active = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Basic &&
                                !app_->place_collision_volume_ && app_->place_kind_ == kind;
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
    cat_physics_->setExpanded(app_->basic_physics_expanded_);
    cy += 26;
    if (app_->basic_physics_expanded_) {
        const int ry = cy;
        const bool active = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Basic &&
                            app_->place_collision_volume_;
        collision_volume_row_->setBounds(cx, ry, cw, row_h);
        collision_volume_row_->setLabel(tr(Str::PrimitiveCollisionVolume));
        collision_volume_row_->setActive(active);
        collision_icon_x_ = cx + 8;
        collision_icon_y_ = ry + 4;
        collision_icon_color_ = active ? theme::palette().text_on_active : theme::palette().text_dim;
        cy += row_h + 5;
    }
    // 光源分类：统一列出点光源 / 圆锥光源 / 定向光源，点击条目进行放置。
    cat_lights_->setBounds(cx, cy, cw, 22);
    cat_lights_->setLabel(tr(Str::ToolLight));
    cat_lights_->setExpanded(light_expanded_);
    cy += 26;
    if (light_expanded_) {
        const bool light_placing = app_->place_enabled_ && app_->object_category_ == ObjectCategory::Light;
        const Str light_labels[3] = {Str::LightTypePoint, Str::LightTypeSpot, Str::LightTypeDirectional};
        for (int i = 0; i < 3; ++i) {
            const core::LightType type = static_cast<core::LightType>(i);
            const bool active = light_placing && app_->place_light_type_ == type;
            light_type_rows_[i]->setBounds(cx, cy, cw, row_h);
            light_type_rows_[i]->setLabel(tr(light_labels[i]));
            light_type_rows_[i]->setActive(active);
            light_type_icon_x_[i] = cx + 8;
            light_type_icon_y_[i] = cy + 4;
            light_type_icon_color_[i] = active ? theme::palette().text_on_active : theme::palette().text_dim;
            cy += row_h + 5;
        }
    }
    no_placement_btn_->setBounds(cx, cy, cw, 24);
    no_placement_btn_->setLabel(tr(Str::ButtonNoPlacement));
    no_placement_btn_->setActive(!app_->place_enabled_);
    cy += 34;
    place_size_slider_->setBounds(cx, cy, cw, 30);
    place_size_slider_->setLabel(tr(Str::SliderPlaceSize));
    place_size_slider_->setSuffix(" m");
    cy += 40;
    sep_sel_->setBounds(cx, cy, cw, 1);
}

void ObjectSectionPanel::postDraw() {
    if (!class_menu_open_ || !app_) return;
    core::Ui& ui = app_->ui_;
    core::ensureBuiltinActorClasses();
    if (app_->object_category_ != ObjectCategory::Custom || !core::findActorClass(class_menu_key_)) {
        class_menu_open_ = false;
        class_menu_key_.clear();
        return;
    }
    const core::MouseState& mouse = app_->input_.mouse;
    const int item_h = 24;
    const int pad = 6;
    const int gap = 2;
    const char* edit_label = tr(Str::ClassContextEdit);
    const char* delete_label = tr(Str::ClassContextDelete);
    const int text_w = std::max(ui.textWidth(edit_label, 12), ui.textWidth(delete_label, 12));
    const int menu_w = std::min(std::max(140, text_w + 32), std::max(80, app_->left_panel_.w - 8));
    const int menu_h = pad * 2 + item_h * 2 + gap;
    const int panel_x = app_->left_panel_.x;
    const int panel_w = app_->left_panel_.w;
    const int x = std::clamp(class_menu_x_, panel_x + 4, std::max(panel_x + 4, panel_x + panel_w - menu_w - 4));
    const int y = std::clamp(class_menu_y_, 4, std::max(4, app_->window_.height() - menu_h - 4));

    ui.fill(x + 2, y + 3, menu_w, menu_h, theme::palette().popup_shadow);
    ui.fill(x, y, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(x, y, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(x, y, menu_w, menu_h);

    int action = 0;
    if (ui.button(kIdClassMenuEdit, x + pad, y + pad, menu_w - pad * 2, item_h, edit_label)) action = 1;
    if (ui.button(kIdClassMenuDelete, x + pad, y + pad + item_h + gap, menu_w - pad * 2, item_h, delete_label)) {
        action = 2;
    }

    const bool inside = mouse.x >= x && mouse.x < x + menu_w && mouse.y >= y && mouse.y < y + menu_h;
    if (action == 1) {
        const std::string key = class_menu_key_;
        class_menu_open_ = false;
        class_menu_key_.clear();
        app_->openClassEditorForClass(key);
    } else if (action == 2) {
        const std::string key = class_menu_key_;
        class_menu_open_ = false;
        class_menu_key_.clear();
        app_->requestDeleteClass(key);
    } else if (mouse.left_pressed && !inside) {
        class_menu_open_ = false;
        class_menu_key_.clear();
    }
}

}  // namespace editor
}  // namespace cec
