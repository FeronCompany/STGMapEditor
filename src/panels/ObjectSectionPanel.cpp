#include "panels/ObjectSectionPanel.h"

#include <memory>
#include <string>

#include "app/EditorApp.h"
#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"
#include "panels/LightSectionPanel.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

ObjectSectionPanel::ObjectSectionPanel(EditorApp* app) : app_(app) {
    const Str tab_labels[3] = {Str::HeaderPrimitives, Str::ToolLight, Str::CategoryCustom};
    for (int i = 0; i < 3; ++i) {
        core::UiTab* tab = static_cast<core::UiTab*>(addChild(std::make_unique<core::UiTab>("")));
        tabs_[i] = tab;
        tab->setLabel(tr(tab_labels[i]));
        tab->setOnClick([this, i]() {
            const ObjectCategory next = static_cast<ObjectCategory>(i);
            if (next == ObjectCategory::Custom) app_->place_enabled_ = false;
            app_->object_category_ = next;
        });
    }

    sep_top_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));

    light_panel_ = static_cast<LightSectionPanel*>(addChild(std::make_unique<LightSectionPanel>(app_)));

    custom_header_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    custom_hint_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));

    for (int i = 0; i < 6; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
        primitive_rows_[i] = row;
        row->setOnClick([this, i]() {
            const core::PrimitiveKind kind = static_cast<core::PrimitiveKind>(i);
            const bool active = app_->place_enabled_ && app_->place_kind_ == kind;
            if (active) {
                app_->place_enabled_ = false;
            } else {
                app_->place_kind_ = kind;
                app_->place_enabled_ = true;
            }
        });
        core::UiPaint* icon = static_cast<core::UiPaint*>(
            addChild(std::make_unique<core::UiPaint>([this, i](core::Ui& ui) {
                drawPrimitiveIcon(ui, i, prim_icon_x_[i], prim_icon_y_[i], prim_icon_color_[i]);
            })));
        primitive_icons_[i] = icon;
    }

    no_placement_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    no_placement_btn_->setOnClick([this]() { app_->place_enabled_ = false; });

    place_size_slider_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&app_->place_size_, 1.0f, 24.0f)));

    sep_sel_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));

    header_selection_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        hint_labels_[i] = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    }

    header_selected_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    header_obj_name_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    obj_name_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&obj_name_edit_)));
    obj_name_field_->setOnChange([this](const std::string& value) {
        core::Actor* obj = app_->world_.findActor(app_->selected_object_id_);
        if (!obj) return;
        const std::string trimmed = trimName(value);
        if (trimmed.empty()) {
            app_->setStatus(tr(Str::StatusNameEmpty));
        } else if (app_->world_.isNameTaken(trimmed, obj->id(), -1)) {
            app_->setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
        } else if (trimmed != obj->name()) {
            app_->pushUndo(Str::UndoRenameObject);
            obj->setName(trimmed);
            app_->setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
        }
    });

    header_transform_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    const Str transform_labels[3] = {Str::TransformMove, Str::TransformRotate, Str::TransformScale};
    for (int i = 0; i < 3; ++i) {
        core::UiButton* button = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
        transform_btns_[i] = button;
        button->setLabel(tr(transform_labels[i]));
        button->setOnClick([this, i]() { app_->transform_mode_ = static_cast<TransformMode>(i); });
    }

    header_position_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        pos_fields_[i] = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(nullptr, -2048.0f, 2048.0f)));
    }

    header_rotation_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&rot_deg_[i], -720.0f, 720.0f)));
        rot_fields_[i] = field;
        field->setOnChange([this](float) {
            core::Actor* obj = app_->world_.findActor(app_->selected_object_id_);
            if (!obj) return;
            obj->setRotation(core::Vec3(rot_deg_[0] * core::kDegToRad, rot_deg_[1] * core::kDegToRad,
                                        rot_deg_[2] * core::kDegToRad));
        });
    }

    header_scale_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        scale_fields_[i] = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(nullptr, 0.05f, 200.0f)));
    }

    header_color_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    obj_picker_ = static_cast<core::UiColorPicker*>(addChild(std::make_unique<core::UiColorPicker>(nullptr)));

    header_material_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    auto surfaceOf = [this]() -> core::StaticMeshComponent* {
        core::Actor* obj = app_->world_.findActor(app_->selected_object_id_);
        return obj ? obj->getComponent<core::StaticMeshComponent>() : nullptr;
    };
    mat_pbr_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    mat_pbr_box_->setOnChange([this](bool value) {
        if (auto* obj = app_->world_.findActor(app_->selected_object_id_))
            if (auto* m = obj->getComponent<core::StaticMeshComponent>()) m->surface.pbr = value;
    });
    mat_bake_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", true)));
    mat_bake_box_->setOnChange([this, surfaceOf](bool value) {
        if (auto* m = surfaceOf()) m->surface.bake_static = value; });
    mat_metallic_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 1.0f)));
    mat_roughness_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.04f, 1.0f)));
    mat_occlusion_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 1.0f)));
    mat_emission_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 20.0f)));
    mat_cutoff_ = static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(nullptr, 0.0f, 0.95f)));
    auto mapField = [this](std::string& text, core::UiTextField** out, auto assign) {
        core::UiTextField* field = static_cast<core::UiTextField*>(
            addChild(std::make_unique<core::UiTextField>(&text)));
        *out = field;
        field->setOnChange([this, assign](const std::string& value) {
            if (auto* obj = app_->world_.findActor(app_->selected_object_id_))
                if (auto* m = obj->getComponent<core::StaticMeshComponent>()) {
                    app_->pushUndo(Str::UndoRenameObject);
                    assign(m->surface, value);
                }
        });
    };
    mapField(mat_color_text_, &mat_color_field_, [](core::Surface& s, const std::string& v) { s.color_map = v; });
    mapField(mat_normal_text_, &mat_normal_field_, [](core::Surface& s, const std::string& v) { s.normal_map = v; });
    mapField(mat_orm_text_, &mat_orm_field_, [](core::Surface& s, const std::string& v) { s.orm_map = v; });

    delete_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_btn_->setOnClick([this]() { app_->deleteSelectedObject(); });
}

void ObjectSectionPanel::drawSelf(core::Ui& ui) {
    (void)ui;
    const int cx = app_->left_panel_.x + 14;
    const int cw = app_->left_panel_.w - 28;
    int cy = app_->docker_content_y_;

    const int tab_w = cw / 3 - 4;
    const Str tab_labels[3] = {Str::HeaderPrimitives, Str::ToolLight, Str::CategoryCustom};
    for (int i = 0; i < 3; ++i) {
        tabs_[i]->setBounds(cx + i * (tab_w + 6), cy, tab_w, 24);
        tabs_[i]->setLabel(tr(tab_labels[i]));
        tabs_[i]->setActive(static_cast<int>(app_->object_category_) == i);
    }
    cy += 32;
    sep_top_->setBounds(cx, cy - 8, cw, 1);

    const bool is_light = app_->object_category_ == ObjectCategory::Light;
    const bool is_custom = app_->object_category_ == ObjectCategory::Custom;
    const bool is_basic = !is_light && !is_custom;

    light_panel_->visible = is_light;
    custom_header_->visible = is_custom;
    custom_hint_->visible = is_custom;

    // 基础物体区可见性
    for (int i = 0; i < 6; ++i) {
        primitive_rows_[i]->visible = is_basic;
        primitive_icons_[i]->visible = is_basic;
    }
    no_placement_btn_->visible = is_basic;
    place_size_slider_->visible = is_basic;
    sep_sel_->visible = is_basic;

    if (!is_basic) {
        // 非基础物体页签时隐藏所有基础物体与选中物体属性控件，避免与光源/太阳面板重叠。
        header_selection_->visible = false;
        for (int i = 0; i < 3; ++i) hint_labels_[i]->visible = false;
        header_selected_->visible = false;
        header_obj_name_->visible = false;
        obj_name_field_->visible = false;
        header_transform_->visible = false;
        for (int i = 0; i < 3; ++i) transform_btns_[i]->visible = false;
        header_position_->visible = false;
        for (int i = 0; i < 3; ++i) pos_fields_[i]->visible = false;
        header_rotation_->visible = false;
        for (int i = 0; i < 3; ++i) rot_fields_[i]->visible = false;
        header_scale_->visible = false;
        for (int i = 0; i < 3; ++i) scale_fields_[i]->visible = false;
        header_color_->visible = false;
        obj_picker_->visible = false;
        delete_btn_->visible = false;
    }

    if (is_custom) {
        custom_header_->setBounds(cx, cy, cw, 0);
        custom_header_->setText(tr(Str::CategoryCustom));
        cy += 20;
        custom_hint_->setBounds(cx, cy, cw, 0);
        custom_hint_->setText(tr(Str::HintNoCustomObjects));
        custom_hint_->setColorOverride(true, theme::palette().text_dim);
        return;
    }
    if (is_light) return;

    // 基础物体
    const int row_h = 26;
    for (int i = 0; i < 6; ++i) {
        const int ry = cy + i * (row_h + 3);
        const core::PrimitiveKind kind = static_cast<core::PrimitiveKind>(i);
        const bool active = app_->place_enabled_ && app_->place_kind_ == kind;
        primitive_rows_[i]->setBounds(cx, ry, cw, row_h);
        primitive_rows_[i]->setLabel(primitiveLabel(i));
        primitive_rows_[i]->setActive(active);
        prim_icon_x_[i] = cx + 8;
        prim_icon_y_[i] = ry + 4;
        prim_icon_color_[i] = active ? theme::palette().text_on_active : theme::palette().text_dim;
    }
    cy += core::primitiveKindCount() * (row_h + 3) + 4;

    no_placement_btn_->setBounds(cx, cy, cw, 24);
    no_placement_btn_->setLabel(tr(Str::ButtonNoPlacement));
    no_placement_btn_->setActive(!app_->place_enabled_);
    cy += 34;

    place_size_slider_->setBounds(cx, cy, cw, 30);
    place_size_slider_->setLabel(tr(Str::SliderPlaceSize));
    place_size_slider_->setSuffix(" m");
    cy += 40;

    sep_sel_->setBounds(cx, cy, cw, 1);
    cy += 10;

    core::Actor* obj = app_->world_.findActor(app_->selected_object_id_);
    const bool has_obj = obj != nullptr && !app_->sun_selected_;

    header_selection_->visible = !has_obj;
    for (int i = 0; i < 3; ++i) hint_labels_[i]->visible = !has_obj;

    header_selected_->visible = has_obj;
    header_obj_name_->visible = has_obj;
    obj_name_field_->visible = has_obj;
    header_transform_->visible = has_obj;
    for (int i = 0; i < 3; ++i) transform_btns_[i]->visible = has_obj;
    header_position_->visible = has_obj;
    for (int i = 0; i < 3; ++i) pos_fields_[i]->visible = has_obj;
    header_rotation_->visible = has_obj;
    for (int i = 0; i < 3; ++i) rot_fields_[i]->visible = has_obj;
    header_scale_->visible = has_obj;
    for (int i = 0; i < 3; ++i) scale_fields_[i]->visible = has_obj;
    header_color_->visible = has_obj;
    obj_picker_->visible = has_obj;
    delete_btn_->visible = has_obj;

    if (!has_obj) {
        header_selection_->setBounds(cx, cy, cw, 0);
        header_selection_->setText(tr(Str::HeaderSelection));
        cy += 18;
        hint_labels_[0]->setBounds(cx, cy, cw, 0);
        hint_labels_[0]->setText(tr(app_->place_enabled_ ? Str::HintPlaceObject : Str::HintPickPlaceKind));
        hint_labels_[0]->setColorOverride(true, theme::palette().text_dim);
        cy += 16;
        hint_labels_[1]->setBounds(cx, cy, cw, 0);
        hint_labels_[1]->setText(tr(Str::HintDragObject));
        hint_labels_[1]->setColorOverride(true, theme::palette().text_dim);
        cy += 16;
        hint_labels_[2]->setBounds(cx, cy, cw, 0);
        hint_labels_[2]->setText(tr(Str::HintDeleteKey));
        hint_labels_[2]->setColorOverride(true, theme::palette().text_faint);
        return;
    }

    const core::StaticMeshComponent* mesh_component = obj->getComponent<core::StaticMeshComponent>();
    const bool has_surface = mesh_component != nullptr;
    header_material_->visible = has_surface;
    mat_pbr_box_->visible = has_surface;
    mat_bake_box_->visible = has_surface;
    mat_metallic_->visible = has_surface;
    mat_roughness_->visible = has_surface;
    mat_occlusion_->visible = has_surface;
    mat_emission_->visible = has_surface;
    mat_cutoff_->visible = has_surface;
    mat_color_field_->visible = has_surface;
    mat_normal_field_->visible = has_surface;
    mat_orm_field_->visible = has_surface;
    const int mesh_kind = mesh_component ? static_cast<int>(mesh_component->mesh()) : 0;
    header_selected_->setBounds(cx, cy, cw, 0);
    header_selected_->setText(trf(Str::HeaderSelected, obj->id(), primitiveLabel(mesh_kind)));
    cy += 20;

    header_obj_name_->setBounds(cx, cy, cw, 0);
    header_obj_name_->setText(tr(Str::HeaderObjectName));
    cy += 16;
    obj_name_edit_ = obj->name();
    obj_name_field_->setBounds(cx, cy, cw, 20);
    cy += 26;

    header_transform_->setBounds(cx, cy, cw, 0);
    header_transform_->setText(tr(Str::HeaderTransform));
    cy += 18;
    {
        const int bw = cw / 3 - 4;
        const Str labels[3] = {Str::TransformMove, Str::TransformRotate, Str::TransformScale};
        for (int i = 0; i < 3; ++i) {
            transform_btns_[i]->setBounds(cx + i * (bw + 6), cy, bw, 24);
            transform_btns_[i]->setLabel(tr(labels[i]));
            transform_btns_[i]->setActive(static_cast<int>(app_->transform_mode_) == i);
        }
    }
    cy += 32;

    const int fw = (cw - 12) / 3;
    header_position_->setBounds(cx, cy, cw, 0);
    header_position_->setText(tr(Str::HeaderPosition));
    cy += 16;
    pos_fields_[0]->setBounds(cx, cy, fw, 18);
    pos_fields_[0]->setRange(-2048.0f, 2048.0f);
    pos_fields_[0]->setValue(&obj->position().x);
    pos_fields_[1]->setBounds(cx + fw + 6, cy, fw, 18);
    pos_fields_[1]->setRange(-512.0f, 1024.0f);
    pos_fields_[1]->setValue(&obj->position().y);
    pos_fields_[2]->setBounds(cx + (fw + 6) * 2, cy, fw, 18);
    pos_fields_[2]->setRange(-2048.0f, 2048.0f);
    pos_fields_[2]->setValue(&obj->position().z);
    cy += 26;

    header_rotation_->setBounds(cx, cy, cw, 0);
    header_rotation_->setText(tr(Str::HeaderRotation));
    cy += 16;
    {
        const core::Vec3 rotation = obj->rotation();
        rot_deg_[0] = rotation.x * core::kRadToDeg;
        rot_deg_[1] = rotation.y * core::kRadToDeg;
        rot_deg_[2] = rotation.z * core::kRadToDeg;
        for (int i = 0; i < 3; ++i) rot_fields_[i]->setBounds(cx + i * (fw + 6), cy, fw, 18);
    }
    cy += 26;

    header_scale_->setBounds(cx, cy, cw, 0);
    header_scale_->setText(tr(Str::HeaderScale));
    cy += 16;
    scale_fields_[0]->setBounds(cx, cy, fw, 18);
    scale_fields_[0]->setValue(&obj->scale().x);
    scale_fields_[1]->setBounds(cx + fw + 6, cy, fw, 18);
    scale_fields_[1]->setValue(&obj->scale().y);
    scale_fields_[2]->setBounds(cx + (fw + 6) * 2, cy, fw, 18);
    scale_fields_[2]->setValue(&obj->scale().z);
    cy += 26;

    header_color_->setBounds(cx, cy, cw, 0);
    header_color_->setText(tr(Str::HeaderColor));
    cy += 18;
    obj_picker_->setBounds(cx, cy, 24, 18);
    obj_picker_->setColor(&obj->color());
    cy += 28;

    if (mesh_component) {
        auto& s = const_cast<core::Surface&>(mesh_component->surface);
        header_material_->setBounds(cx, cy, cw, 0);
        header_material_->setText(tr(Str::MaterialHeader)); cy += 18;
        mat_pbr_box_->setLabel(tr(Str::MaterialPBR)); mat_pbr_box_->setValue(s.pbr);
        mat_pbr_box_->setBounds(cx, cy, cw, 18); cy += 22;
        auto slider = [&](core::UiSlider* slider, Str label, float lo, float hi, float* value) {
            slider->setBounds(cx, cy, cw, 26);
            slider->setLabel(tr(label)); slider->setRange(lo, hi); slider->setValue(value); cy += 28;
        };
        slider(mat_metallic_, Str::MaterialMetallic, 0, 1, &s.metallic);
        slider(mat_roughness_, Str::MaterialRoughness, 0.04f, 1, &s.roughness);
        slider(mat_occlusion_, Str::MaterialOcclusion, 0, 1, &s.occlusion);
        slider(mat_emission_, Str::MaterialEmission, 0, 20, &s.emission);
        slider(mat_cutoff_, Str::MaterialCutoff, 0, 0.95f, &s.cutoff);
        mat_bake_box_->setLabel(tr(Str::MaterialBakeStatic)); mat_bake_box_->setValue(s.bake_static);
        mat_bake_box_->setBounds(cx, cy, cw, 18); cy += 22;
        auto mapRow = [&](Str label, std::string& text, const std::string& current, core::UiTextField* field) {
            ui.text(cx, cy + 2, tr(label), theme::palette().text_dim, 11);
            text = current; field->setBounds(cx + 76, cy, cw - 76, 18); cy += 22;
        };
        mapRow(Str::MaterialColorMap, mat_color_text_, s.color_map, mat_color_field_);
        mapRow(Str::MaterialNormalMap, mat_normal_text_, s.normal_map, mat_normal_field_);
        mapRow(Str::MaterialORMMap, mat_orm_text_, s.orm_map, mat_orm_field_);
    }

    delete_btn_->setBounds(cx, cy, cw, 24);
    delete_btn_->setLabel(tr(Str::ButtonDeleteObject));
}

}  // namespace editor
}  // namespace cec