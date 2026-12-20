#include "panels/ParamPanel.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>

#include "app/EditorApp.h"
#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"
#include "panels/LightSectionPanel.h"
#include "scene/Actor.h"
#include "scene/ColliderComponent.h"
#include "ui/Theme.h"
#include "ui/UiScroll.h"

namespace cec {
namespace editor {

ParamPanel::ParamPanel(EditorApp* app) : app_(app) {
    empty_hint_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    light_panel_ = static_cast<LightSectionPanel*>(addChild(std::make_unique<LightSectionPanel>(app_)));

    // ---- 选中物体参数子面板（原物体面板中的参数部分） ----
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
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&obj_pos_value_[i], -2048.0f, 2048.0f)));
        pos_fields_[i] = field;
        field->setOnChange([this](float) {
            core::Actor* actor = app_->world_.findActor(app_->selected_object_id_);
            if (!actor) return;
            actor->setPosition(core::axisVectorToInternal(
                app_->axisMode(), core::Vec3(obj_pos_value_[0], obj_pos_value_[1], obj_pos_value_[2])));
        });
    }

    header_rotation_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&rot_deg_[i], -720.0f, 720.0f)));
        rot_fields_[i] = field;
        field->setOnChange([this](float) {
            core::Actor* actor = app_->world_.findActor(app_->selected_object_id_);
            if (!actor) return;
            const core::Vec3 user_rot(rot_deg_[0] * core::kDegToRad, rot_deg_[1] * core::kDegToRad,
                                      rot_deg_[2] * core::kDegToRad);
            actor->setRotation(core::axisRotationToInternal(app_->axisMode(), user_rot));
        });
    }

    header_scale_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&obj_scale_value_[i], 0.05f, 200.0f)));
        scale_fields_[i] = field;
        field->setOnChange([this](float) {
            core::Actor* actor = app_->world_.findActor(app_->selected_object_id_);
            if (!actor) return;
            actor->setScale(core::axisScaleToInternal(
                app_->axisMode(), core::Vec3(obj_scale_value_[0], obj_scale_value_[1], obj_scale_value_[2])));
        });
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
        if (auto* m = surfaceOf()) m->surface.bake_static = value;
    });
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

    mat_slot_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
    mat_slot_dd_ = static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&mat_slot_index_)));
    mat_slot_dd_->setOnChange([this](int index) {
        if (index < 0 || index >= static_cast<int>(mat_item_ids_.size())) return;
        core::Actor* obj = app_->world_.findActor(app_->selected_object_id_);
        core::StaticMeshComponent* mesh = obj ? obj->getComponent<core::StaticMeshComponent>() : nullptr;
        if (!mesh) return;
        app_->pushUndo(Str::UndoRenameObject);
        mesh->material.material_id = mat_item_ids_[static_cast<size_t>(index)];
        mesh->material.clearOverrides();
    });
    mat_edit_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    mat_edit_btn_->setOnClick([this]() {
        core::Actor* obj = app_->world_.findActor(app_->selected_object_id_);
        core::StaticMeshComponent* mesh = obj ? obj->getComponent<core::StaticMeshComponent>() : nullptr;
        if (!mesh) return;
        const core::MaterialSlot slot = core::effectiveMaterialSlot(mesh->material, mesh->surface);
        app_->openMaterialEditor(slot.material_id);
    });

    delete_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_btn_->setOnClick([this]() { app_->deleteSelectedObject(); });

    // 类编辑器入口：对选中 Actor 的类进行参数与组件编辑（后续可扩展到其它开放给脚本的类）。
    class_editor_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    class_editor_btn_->setOnClick([this]() { app_->openClassEditorForSelectedActor(); });

    // ---- 碰撞体子面板 ----
    header_collider_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    collider_info_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    collider_prev_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    collider_prev_->setOnClick([this]() {
        int count = 0, index = 0;
        if (selectedCollider(&count, &index) && count > 1) collider_index_ = (index - 1 + count) % count;
    });
    collider_next_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    collider_next_->setOnClick([this]() {
        int count = 0, index = 0;
        if (selectedCollider(&count, &index) && count > 1) collider_index_ = (index + 1) % count;
    });
    collider_add_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    collider_add_->setOnClick([this]() {
        core::Actor* actor = selectedActor();
        if (!actor) return;
        app_->pushUndo(Str::UndoAddCollider);
        auto collider = std::make_shared<core::ColliderComponent>();
        const core::StaticMeshComponent* mesh = actor->getComponent<core::StaticMeshComponent>();
        collider->setSourcePrimitive(mesh ? mesh->mesh() : core::PrimitiveKind::Cube);
        actor->addComponent(collider);
        int count = 0, index = 0;
        selectedCollider(&count, &index);
        collider_index_ = std::max(0, count - 1);
    });
    collider_remove_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    collider_remove_->setOnClick([this]() {
        core::Actor* actor = selectedActor();
        int count = 0, index = 0;
        core::ColliderComponent* collider = selectedCollider(&count, &index);
        if (!actor || !collider) return;
        app_->pushUndo(Str::UndoRemoveCollider);
        actor->removeComponent(collider);
        if (count <= 1 && actor->physics().enabled) actor->physics().enabled = false;
        int new_count = 0, new_index = 0;
        selectedCollider(&new_count, &new_index);
        collider_index_ = std::max(0, std::min(collider_index_, std::max(0, new_count - 1)));
    });
    col_trigger_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    col_trigger_->setOnChange([this](bool value) {
        int count = 0, index = 0;
        if (core::ColliderComponent* collider = selectedCollider(&count, &index)) collider->setTrigger(value);
    });
    col_friction_s_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&col_friction_s_value_, 0.0f, 1.5f)));
    col_friction_s_->setOnChange([this](float value) {
        int count = 0, index = 0;
        if (core::ColliderComponent* collider = selectedCollider(&count, &index)) collider->setFrictionStatic(value);
    });
    col_friction_d_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&col_friction_d_value_, 0.0f, 1.5f)));
    col_friction_d_->setOnChange([this](float value) {
        int count = 0, index = 0;
        if (core::ColliderComponent* collider = selectedCollider(&count, &index)) collider->setFrictionDynamic(value);
    });
    col_restitution_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&col_restitution_value_, 0.0f, 1.0f)));
    col_restitution_->setOnChange([this](float value) {
        int count = 0, index = 0;
        if (core::ColliderComponent* collider = selectedCollider(&count, &index)) collider->setRestitution(value);
    });

    // ---- Actor 物理开关与物理参数子面板 ----
    header_physics_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    phys_enable_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    phys_enable_->setOnChange([this](bool value) {
        core::Actor* actor = selectedActor();
        if (!actor) return;
        if (value && !actor->getComponent<core::ColliderComponent>()) return;
        actor->physics().enabled = value;
    });
    phys_hint_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    const Str motion_labels[3] = {Str::PhysicsMotionStatic, Str::PhysicsMotionDynamic, Str::PhysicsMotionKinematic};
    for (int i = 0; i < 3; ++i) {
        core::UiButton* button = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
        phys_motion_btns_[i] = button;
        button->setLabel(tr(motion_labels[i]));
        button->setOnClick([this, i]() {
            core::Actor* actor = selectedActor();
            if (actor) actor->physics().motion = static_cast<core::ActorMotionType>(i);
        });
    }
    phys_manual_mass_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    phys_manual_mass_->setOnChange([this](bool value) {
        core::Actor* actor = selectedActor();
        if (actor) actor->physics().manual_mass = value;
    });
    phys_mass_ = static_cast<core::UiNumberField*>(
        addChild(std::make_unique<core::UiNumberField>(&phys_mass_value_, 0.01f, 1000000.0f)));
    phys_mass_->setOnChange([this](float value) {
        core::Actor* actor = selectedActor();
        if (!actor) return;
        if (!actor->physics().manual_mass) actor->physics().manual_mass = true;
        actor->physics().mass = value;
        // 面板不显示密度：质量变化时按非触发器碰撞体总体积反推密度。
        const float volume = computeTotalVolume(actor);
        if (volume > 1e-9f) {
            const float density = value / volume;
            for (const std::shared_ptr<core::Component>& component : actor->components()) {
                core::ColliderComponent* collider =
                    component ? dynamic_cast<core::ColliderComponent*>(component.get()) : nullptr;
                if (collider && !collider->trigger()) collider->setDensity(density);
            }
        }
    });
    phys_lin_damp_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&phys_lin_damp_value_, 0.0f, 2.0f)));
    phys_lin_damp_->setOnChange([this](float value) {
        core::Actor* actor = selectedActor();
        if (actor) actor->physics().linear_damping = value;
    });
    phys_ang_damp_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&phys_ang_damp_value_, 0.0f, 2.0f)));
    phys_ang_damp_->setOnChange([this](float value) {
        core::Actor* actor = selectedActor();
        if (actor) actor->physics().angular_damping = value;
    });
    phys_lock_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    phys_lock_->setOnChange([this](bool value) {
        core::Actor* actor = selectedActor();
        if (actor) actor->physics().lock_rotation = value;
    });
    for (int i = 0; i < 3; ++i) {
        phys_iv_[i] = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&phys_iv_value_[i], -200.0f, 200.0f)));
        phys_iv_[i]->setOnChange([this](float) {
            core::Actor* actor = selectedActor();
            if (actor) {
                actor->physics().initial_velocity = core::axisVectorToInternal(
                    app_->axisMode(), core::Vec3(phys_iv_value_[0], phys_iv_value_[1], phys_iv_value_[2]));
            }
        });
        phys_iav_[i] = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&phys_iav_value_[i], -50.0f, 50.0f)));
        phys_iav_[i]->setOnChange([this](float) {
            core::Actor* actor = selectedActor();
            if (actor) {
                actor->physics().initial_angular_velocity = core::axisVectorToInternal(
                    app_->axisMode(), core::Vec3(phys_iav_value_[0], phys_iav_value_[1], phys_iav_value_[2]));
            }
        });
    }

    // ---- 行政区参数子面板 ----
    header_region_name_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    region_name_field_ =
        static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&name_edit_)));
    region_name_field_->setOnChange([this](const std::string& value) { applyRegionName(value); });
    header_region_color_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    region_color_picker_ =
        static_cast<core::UiColorPicker*>(addChild(std::make_unique<core::UiColorPicker>(&picker_color_)));
    header_region_rgb_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&rgb_[i], 0.0f, 255.0f)));
        region_rgb_fields_[i] = field;
        field->setOnChange([this](float) { applyRegionColorFromRgb(); });
    }
    delete_region_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_region_button_->setOnClick([this]() {
        const int region_id = app_->active_region_id_;
        if (region_id == 0) return;
        if (!app_->world_.regions().removeRegion(region_id)) return;
        const auto& regions = app_->world_.regions().regions();
        app_->active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
        app_->setStatus(tr(Str::StatusRegionDeleted));
    });

    light_panel_->visible = false;
}

core::Actor* ParamPanel::selectedActor() const {
    return app_->world_.findActor(app_->selected_object_id_);
}

core::ColliderComponent* ParamPanel::selectedCollider(int* out_count, int* out_index) {
    int count = 0;
    const core::Actor* actor = selectedActor();
    if (actor) {
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            if (component && dynamic_cast<const core::ColliderComponent*>(component.get())) ++count;
        }
    }
    if (count <= 0) {
        collider_index_ = 0;
        if (out_count) *out_count = 0;
        if (out_index) *out_index = 0;
        return nullptr;
    }
    collider_index_ = std::max(0, std::min(collider_index_, count - 1));
    if (out_count) *out_count = count;
    if (out_index) *out_index = collider_index_;
    int seen = 0;
    core::Actor* mutable_actor = selectedActor();
    if (!mutable_actor) return nullptr;
    for (const std::shared_ptr<core::Component>& component : mutable_actor->components()) {
        core::ColliderComponent* collider = component ? dynamic_cast<core::ColliderComponent*>(component.get()) : nullptr;
        if (!collider) continue;
        if (seen == collider_index_) return collider;
        ++seen;
    }
    return nullptr;
}

float ParamPanel::computeAutoMass(core::Actor* actor) {
    if (!actor) return 0.0f;
    float total = 0.0f;
    for (const std::shared_ptr<core::Component>& component : actor->components()) {
        if (!component) continue;
        core::ColliderComponent* collider = dynamic_cast<core::ColliderComponent*>(component.get());
        if (!collider || collider->trigger()) continue;
        const core::ColliderShape& shape = collider->ensureShape(actor->scale());
        const float density = std::max(0.0f, collider->density());
        for (const core::ConvexPart& part : shape.parts) total += part.volume() * density;
    }
    return total;
}

float ParamPanel::computeTotalVolume(core::Actor* actor) {
    if (!actor) return 0.0f;
    float total = 0.0f;
    for (const std::shared_ptr<core::Component>& component : actor->components()) {
        if (!component) continue;
        core::ColliderComponent* collider = dynamic_cast<core::ColliderComponent*>(component.get());
        if (!collider || collider->trigger()) continue;
        const core::ColliderShape& shape = collider->ensureShape(actor->scale());
        for (const core::ConvexPart& part : shape.parts) total += part.volume();
    }
    return total;
}

void ParamPanel::finishScroll(core::Ui& ui, int content_end, int scroll_top, int panel_bottom) {
    const int viewport_h = std::max(1, panel_bottom - scroll_top);
    content_height_ = std::max(0, (content_end + static_cast<int>(scroll_)) - scroll_top);
    core::UiScroll::drawBar(ui, app_->left_panel_.x + app_->left_panel_.w - 10, scroll_top, 4, viewport_h, scroll_,
                            static_cast<float>(content_height_), static_cast<float>(viewport_h));
    for (const std::unique_ptr<core::UiNode>& child : children()) {
        if (!child || !child->visible) continue;
        if (child.get() == light_panel_ || child.get() == empty_hint_) continue;
        const int h_eff = child->height() > 0 ? child->height() : 16;
        const int top = child->y();
        const int bottom = top + h_eff;
        if (bottom <= scroll_top || top < scroll_top || bottom > panel_bottom) child->visible = false;
    }
}

void ParamPanel::hideObjectWidgets() {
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
    header_material_->visible = false;
    mat_pbr_box_->visible = false;
    mat_bake_box_->visible = false;
    mat_metallic_->visible = false;
    mat_roughness_->visible = false;
    mat_occlusion_->visible = false;
    mat_emission_->visible = false;
    mat_cutoff_->visible = false;
    mat_color_field_->visible = false;
    mat_normal_field_->visible = false;
    mat_orm_field_->visible = false;
    if (mat_slot_label_) mat_slot_label_->visible = false;
    if (mat_slot_dd_) mat_slot_dd_->visible = false;
    if (mat_edit_btn_) mat_edit_btn_->visible = false;
    header_collider_->visible = false;
    collider_info_->visible = false;
    collider_prev_->visible = false;
    collider_next_->visible = false;
    collider_add_->visible = false;
    collider_remove_->visible = false;
    col_trigger_->visible = false;
    col_friction_s_->visible = false;
    col_friction_d_->visible = false;
    col_restitution_->visible = false;
    header_physics_->visible = false;
    phys_enable_->visible = false;
    phys_hint_->visible = false;
    for (int i = 0; i < 3; ++i) {
        phys_motion_btns_[i]->visible = false;
        phys_iv_[i]->visible = false;
        phys_iav_[i]->visible = false;
    }
    phys_manual_mass_->visible = false;
    phys_mass_->visible = false;
    phys_lin_damp_->visible = false;
    phys_ang_damp_->visible = false;
    phys_lock_->visible = false;
    class_editor_btn_->visible = false;
    delete_btn_->visible = false;
}

void ParamPanel::hideRegionWidgets() {
    header_region_name_->visible = false;
    region_name_field_->visible = false;
    header_region_color_->visible = false;
    region_color_picker_->visible = false;
    header_region_rgb_->visible = false;
    for (int i = 0; i < 3; ++i) region_rgb_fields_[i]->visible = false;
    delete_region_button_->visible = false;
}

core::RegionInfo* ParamPanel::findActiveRegion() {
    if (app_->active_region_id_ == 0) return nullptr;
    auto& regions = app_->world_.regions().regions();
    for (core::RegionInfo& info : regions) {
        if (info.id == app_->active_region_id_) return &info;
    }
    return nullptr;
}

void ParamPanel::applyRegionName(const std::string& name) {
    core::RegionInfo* info = findActiveRegion();
    if (!info) return;
    const std::string trimmed = trimName(name);
    if (trimmed.empty()) {
        app_->setStatus(tr(Str::StatusNameEmpty));
        return;
    }
    const std::string key = lowerAscii(trimmed);
    bool duplicate = false;
    for (const core::RegionInfo& r : app_->world_.regions().regions()) {
        if (r.id == info->id) continue;
        if (lowerAscii(trimName(r.name)) == key) {
            duplicate = true;
            break;
        }
    }
    if (duplicate) {
        app_->setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
    } else if (trimmed != info->name) {
        info->name = trimmed;
        app_->setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
    }
}

void ParamPanel::applyRegionColorFromRgb() {
    core::RegionInfo* info = findActiveRegion();
    if (!info) return;
    info->color = core::Vec3(core::clampf(rgb_[0] / 255.0f, 0.0f, 1.0f),
                             core::clampf(rgb_[1] / 255.0f, 0.0f, 1.0f),
                             core::clampf(rgb_[2] / 255.0f, 0.0f, 1.0f));
    app_->world_.regions().markDirty();
}

void ParamPanel::postDraw() {
    if (picker_region_id_ == 0) return;
    auto& regions = app_->world_.regions().regions();
    for (core::RegionInfo& info : regions) {
        if (info.id != picker_region_id_) continue;
        if (info.color.x != picker_color_.x || info.color.y != picker_color_.y || info.color.z != picker_color_.z) {
            info.color = picker_color_;
            app_->world_.regions().markDirty();
        }
        return;
    }
}

void ParamPanel::rebuildMaterialItems() {
    if (mat_list_revision_ == app_->materials_.revision() && !mat_item_ids_.empty()) return;
    mat_list_revision_ = app_->materials_.revision();
    mat_item_labels_.clear();
    mat_item_ids_.clear();
    const std::string builtin_tag = std::string(" [") + pick("内置", "Built-in") + "]";
    for (const core::MaterialAsset* material : app_->materials_.builtinMaterials()) {
        if (!material) continue;
        mat_item_labels_.push_back(material->name + builtin_tag);
        mat_item_ids_.push_back(material->id);
    }
    for (const core::MaterialAsset* material : app_->materials_.projectMaterials()) {
        if (!material) continue;
        mat_item_labels_.push_back(material->name);
        mat_item_ids_.push_back(material->id);
    }
    mat_item_ptrs_.clear();
    for (const std::string& label : mat_item_labels_) mat_item_ptrs_.push_back(label.c_str());
    mat_slot_dd_->setRawItems(mat_item_ptrs_.data(), static_cast<int>(mat_item_ptrs_.size()));
}

void ParamPanel::drawSelf(core::Ui& ui) {
    // 与物体/地形/行政区面板平级：绘制在左侧停靠面板内容区（背景与页签由 LeftDockPanel 提供）。
    const int x = app_->left_panel_.x;
    const int y = app_->left_panel_.y;
    const int w = app_->left_panel_.w;
    const int h = app_->left_panel_.h;
    if (w <= 0 || h <= 0) {
        hideObjectWidgets();
        hideRegionWidgets();
        light_panel_->visible = false;
        empty_hint_->visible = false;
        return;
    }

    const int cx = x + 14;
    const int cw = w - 28;
    const int content_top = app_->docker_content_y_;
    const int panel_bottom = y + h - 8;

    core::Actor* obj = app_->world_.findActor(app_->selected_object_id_);
    const bool light_ctx = app_->sun_selected_ || app_->sky_selected_ || app_->selected_light_ >= 0 ||
                           app_->object_category_ == ObjectCategory::Light;
    Mode mode = Mode::Empty;
    if (app_->tool_ == ToolMode::Region && app_->active_region_id_ != 0) mode = Mode::Region;
    else if (light_ctx) mode = Mode::Light;
    else if (obj != nullptr) mode = Mode::Object;

    light_panel_->visible = (mode == Mode::Light);
    empty_hint_->visible = (mode == Mode::Empty);
    hideObjectWidgets();
    hideRegionWidgets();
    picker_region_id_ = 0;

    if (mode == Mode::Empty) {
        empty_hint_->setBounds(cx, content_top + 4, cw, 20);
        empty_hint_->setText(tr(Str::ParamPanelEmptyHint));
        empty_hint_->setColorOverride(true, theme::palette().text_dim);
        return;
    }
    if (mode == Mode::Light) {
        // LightSectionPanel 作为子节点随后绘制，使用左侧停靠面板坐标体系。
        return;
    }
    if (mode == Mode::Region) {
        core::RegionInfo* info = findActiveRegion();
        if (!info) return;
        header_region_name_->visible = region_name_field_->visible = true;
        header_region_color_->visible = region_color_picker_->visible = true;
        header_region_rgb_->visible = true;
        for (int i = 0; i < 3; ++i) region_rgb_fields_[i]->visible = true;
        delete_region_button_->visible = true;
        int cy = content_top;
        header_region_name_->setBounds(cx, cy, cw, 0);
        header_region_name_->setText(tr(Str::HeaderRegionName));
        cy += 16;
        name_edit_ = info->name;
        region_name_field_->setBounds(cx, cy, cw, 20);
        cy += 26;
        header_region_color_->setBounds(cx, cy, cw, 0);
        header_region_color_->setText(tr(Str::HeaderColor));
        cy += 18;
        region_color_picker_->setBounds(cx, cy, 24, 18);
        picker_color_ = info->color;
        cy += 30;
        header_region_rgb_->setBounds(cx, cy, cw, 0);
        header_region_rgb_->setText(tr(Str::HeaderRgb));
        cy += 16;
        const int fw = (cw - 12) / 3;
        rgb_[0] = info->color.x * 255.0f;
        rgb_[1] = info->color.y * 255.0f;
        rgb_[2] = info->color.z * 255.0f;
        for (int i = 0; i < 3; ++i) region_rgb_fields_[i]->setBounds(cx + i * (fw + 6), cy, fw, 18);
        cy += 26;
        delete_region_button_->setBounds(cx, cy, cw, 24);
        delete_region_button_->setLabel(tr(Str::ButtonDeleteRegion));
        picker_region_id_ = info->id;
        return;
    }

    if (!obj) return;

    // ---- 选中物体参数（可滚动） ----
    const int scroll_top = content_top;
    const int viewport_h = std::max(1, panel_bottom - scroll_top);
    const int scroll_key = app_->selected_object_id_ ^ 0x5f3a;
    if (scroll_key != scroll_key_) {
        scroll_key_ = scroll_key;
        scroll_ = 0.0f;
    }
    scroll_ = core::UiScroll::update(app_->input_, x, scroll_top, w, viewport_h, scroll_, static_cast<float>(content_height_),
                                     static_cast<float>(viewport_h), 48.0f);
    int cy = scroll_top - static_cast<int>(scroll_);
    auto label = [&](int lx, int ly, const char* text) {
        if (ly >= scroll_top && ly + 16 <= panel_bottom) ui.text(lx, ly, text, theme::palette().text_dim, 11);
    };

    const core::StaticMeshComponent* mesh_component = obj->getComponent<core::StaticMeshComponent>();
    const bool has_surface = mesh_component != nullptr;
    const int mesh_kind = mesh_component ? static_cast<int>(mesh_component->mesh()) : 0;
    const core::Component* root_component = obj->rootComponent();
    const char* selected_kind_label = primitiveLabel(mesh_kind);
    if (dynamic_cast<const core::ColliderComponent*>(root_component) != nullptr &&
        dynamic_cast<const core::StaticMeshComponent*>(root_component) == nullptr) {
        selected_kind_label = tr(Str::PrimitiveCollisionVolume);
    }
    header_selected_->visible = true;
    header_selected_->setBounds(cx, cy, cw, 0);
    header_selected_->setText(trf(Str::HeaderSelected, obj->id(), selected_kind_label));
    cy += 20;

    header_obj_name_->visible = true;
    header_obj_name_->setBounds(cx, cy, cw, 0);
    header_obj_name_->setText(tr(Str::HeaderObjectName));
    cy += 16;
    obj_name_field_->visible = true;
    obj_name_edit_ = obj->name();
    obj_name_field_->setBounds(cx, cy, cw, 20);
    cy += 26;

    header_transform_->visible = true;
    header_transform_->setBounds(cx, cy, cw, 0);
    header_transform_->setText(tr(Str::HeaderTransform));
    cy += 18;
    {
        const int bw = cw / 3 - 4;
        const Str labels[3] = {Str::TransformMove, Str::TransformRotate, Str::TransformScale};
        for (int i = 0; i < 3; ++i) {
            transform_btns_[i]->visible = true;
            transform_btns_[i]->setBounds(cx + i * (bw + 6), cy, bw, 24);
            transform_btns_[i]->setLabel(tr(labels[i]));
            transform_btns_[i]->setActive(static_cast<int>(app_->transform_mode_) == i);
        }
    }
    cy += 32;

    const int fw = (cw - 12) / 3;
    const core::AxisMode axis_mode = app_->axisMode();
    header_position_->visible = true;
    header_position_->setBounds(cx, cy, cw, 0);
    header_position_->setText(tr(Str::HeaderPosition));
    cy += 16;
    const core::Vec3 user_pos = core::axisVectorFromInternal(axis_mode, obj->position());
    obj_pos_value_[0] = user_pos.x;
    obj_pos_value_[1] = user_pos.y;
    obj_pos_value_[2] = user_pos.z;
    pos_fields_[0]->visible = true;
    pos_fields_[0]->setBounds(cx, cy, fw, 18);
    pos_fields_[0]->setRange(-2048.0f, 2048.0f);
    pos_fields_[0]->setValue(&obj_pos_value_[0]);
    pos_fields_[1]->visible = true;
    pos_fields_[1]->setBounds(cx + fw + 6, cy, fw, 18);
    pos_fields_[1]->setRange(-2048.0f, 2048.0f);
    pos_fields_[1]->setValue(&obj_pos_value_[1]);
    pos_fields_[2]->visible = true;
    pos_fields_[2]->setBounds(cx + (fw + 6) * 2, cy, fw, 18);
    pos_fields_[2]->setRange(-2048.0f, 2048.0f);
    pos_fields_[2]->setValue(&obj_pos_value_[2]);
    cy += 26;

    header_rotation_->visible = true;
    header_rotation_->setBounds(cx, cy, cw, 0);
    header_rotation_->setText(tr(Str::HeaderRotation));
    cy += 16;
    {
        const core::Vec3 rotation = core::axisRotationFromInternal(axis_mode, obj->rotation());
        rot_deg_[0] = rotation.x * core::kRadToDeg;
        rot_deg_[1] = rotation.y * core::kRadToDeg;
        rot_deg_[2] = rotation.z * core::kRadToDeg;
        for (int i = 0; i < 3; ++i) {
            rot_fields_[i]->visible = true;
            rot_fields_[i]->setBounds(cx + i * (fw + 6), cy, fw, 18);
            rot_fields_[i]->setValue(&rot_deg_[i]);
        }
    }
    cy += 26;

    header_scale_->visible = true;
    header_scale_->setBounds(cx, cy, cw, 0);
    header_scale_->setText(tr(Str::HeaderScale));
    cy += 16;
    const core::Vec3 user_scale = core::axisScaleFromInternal(axis_mode, obj->scale());
    obj_scale_value_[0] = user_scale.x;
    obj_scale_value_[1] = user_scale.y;
    obj_scale_value_[2] = user_scale.z;
    scale_fields_[0]->visible = true;
    scale_fields_[0]->setBounds(cx, cy, fw, 18);
    scale_fields_[0]->setValue(&obj_scale_value_[0]);
    scale_fields_[1]->visible = true;
    scale_fields_[1]->setBounds(cx + fw + 6, cy, fw, 18);
    scale_fields_[1]->setValue(&obj_scale_value_[1]);
    scale_fields_[2]->visible = true;
    scale_fields_[2]->setBounds(cx + (fw + 6) * 2, cy, fw, 18);
    scale_fields_[2]->setValue(&obj_scale_value_[2]);
    cy += 26;

    header_color_->visible = true;
    header_color_->setBounds(cx, cy, cw, 0);
    header_color_->setText(tr(Str::HeaderColor));
    cy += 18;
    obj_picker_->visible = true;
    obj_picker_->setBounds(cx, cy, 24, 18);
    obj_picker_->setColor(&obj->color());
    cy += 28;

    class_editor_btn_->visible = true;
    class_editor_btn_->setBounds(cx, cy, cw, 24);
    class_editor_btn_->setLabel(tr(Str::ButtonClassEditor));
    cy += 32;

    // ---- 碰撞体子面板 ----
    int collider_count = 0;
    int collider_sel = 0;
    core::ColliderComponent* collider = selectedCollider(&collider_count, &collider_sel);
    const bool has_collider = collider != nullptr;
    header_collider_->visible = has_collider;
    collider_info_->visible = has_collider;
    collider_prev_->visible = has_collider && collider_count > 1;
    collider_next_->visible = has_collider && collider_count > 1;
    collider_add_->visible = has_collider;
    collider_remove_->visible = has_collider;
    col_trigger_->visible = has_collider;
    if (collider) {
        collider->ensureShape(obj->scale());
        header_collider_->setBounds(cx, cy, cw, 16);
        header_collider_->setText(tr(Str::ColliderHeader));
        cy += 20;
        if (collider_count > 1) {
            const int bw = cw / 2 - 3;
            collider_prev_->setBounds(cx, cy, bw, 20);
            collider_prev_->setLabel(tr(Str::ColliderPrev));
            collider_next_->setBounds(cx + bw + 6, cy, bw, 20);
            collider_next_->setLabel(tr(Str::ColliderNext));
            cy += 26;
        }
        char info[192];
        std::snprintf(info, sizeof(info), "%s  LOD%d  parts %d  verts %d%s", core::colliderShapeName(collider->shapeKind()),
                      collider->generatedLod(), static_cast<int>(collider->shape().parts.size()),
                      collider->shape().totalVertexCount(),
                      collider_count > 1 ? ("  " + std::to_string(collider_sel + 1) + "/" + std::to_string(collider_count)).c_str()
                                         : "");
        collider_info_->setBounds(cx, cy, cw, 16);
        collider_info_->setText(info);
        collider_info_->setColorOverride(true, theme::palette().text_dim);
        cy += 20;
        const int half_w = cw / 2 - 3;
        collider_add_->setBounds(cx, cy, half_w, 22);
        collider_add_->setLabel(tr(Str::ColliderAdd));
        collider_remove_->setBounds(cx + half_w + 6, cy, half_w, 22);
        collider_remove_->setLabel(tr(Str::ColliderRemove));
        cy += 28;
        col_trigger_->setBounds(cx, cy, cw, 18);
        col_trigger_->setLabel(tr(Str::ColliderTrigger));
        col_trigger_->setValue(collider->trigger());
        cy += 22;
    }

    // ---- 物理开关与物理参数子面板 ----
    header_physics_->visible = true;
    header_physics_->setBounds(cx, cy, cw, 16);
    header_physics_->setText(tr(Str::PhysicsBodyHeader));
    cy += 20;
    phys_enable_->visible = true;
    phys_enable_->setBounds(cx, cy, cw, 18);
    phys_enable_->setLabel(tr(Str::PhysicsEnable));
    phys_enable_->setValue(obj->physics().enabled && has_collider);
    cy += 22;
    phys_hint_->visible = !has_collider;
    if (!has_collider) {
        phys_hint_->setBounds(cx, cy, cw, 16);
        phys_hint_->setText(tr(Str::PhysicsNeedCollider));
        phys_hint_->setColorOverride(true, theme::palette().text_dim);
        cy += 20;
    }
    const bool show_physics = has_collider && obj->physics().enabled;
    for (int i = 0; i < 3; ++i) {
        phys_motion_btns_[i]->visible = show_physics;
        phys_iv_[i]->visible = show_physics;
        phys_iav_[i]->visible = show_physics;
    }
    phys_manual_mass_->visible = show_physics;
    phys_mass_->visible = show_physics;
    phys_lin_damp_->visible = show_physics;
    phys_ang_damp_->visible = show_physics;
    phys_lock_->visible = show_physics;
    col_friction_s_->visible = show_physics;
    col_friction_d_->visible = show_physics;
    col_restitution_->visible = show_physics;
    if (show_physics) {
        const int bw = cw / 3 - 4;
        const Str motion_labels[3] = {Str::PhysicsMotionStatic, Str::PhysicsMotionDynamic, Str::PhysicsMotionKinematic};
        for (int i = 0; i < 3; ++i) {
            phys_motion_btns_[i]->setBounds(cx + i * (bw + 6), cy, bw, 22);
            phys_motion_btns_[i]->setLabel(tr(motion_labels[i]));
            phys_motion_btns_[i]->setActive(static_cast<int>(obj->physics().motion) == i);
        }
        cy += 28;
        phys_manual_mass_->setBounds(cx, cy, cw, 18);
        phys_manual_mass_->setLabel(tr(Str::PhysicsManualMass));
        phys_manual_mass_->setValue(obj->physics().manual_mass);
        cy += 22;
        phys_mass_value_ = obj->physics().manual_mass ? obj->physics().mass : computeAutoMass(obj);
        label(cx, cy + 2, tr(Str::PhysicsMass));
        phys_mass_->setSuffix(" kg");
        phys_mass_->setBounds(cx + 76, cy, cw - 76, 18);
        phys_mass_->setRange(0.01f, 1000000.0f);
        cy += 24;
        col_friction_s_value_ = collider->frictionStatic();
        col_friction_s_->setBounds(cx, cy, cw, 26);
        col_friction_s_->setLabel(tr(Str::ColliderFrictionStatic));
        col_friction_s_->setRange(0.0f, 1.5f);
        cy += 28;
        col_friction_d_value_ = collider->frictionDynamic();
        col_friction_d_->setBounds(cx, cy, cw, 26);
        col_friction_d_->setLabel(tr(Str::ColliderFrictionDynamic));
        col_friction_d_->setRange(0.0f, 1.5f);
        cy += 28;
        col_restitution_value_ = collider->restitution();
        col_restitution_->setBounds(cx, cy, cw, 26);
        col_restitution_->setLabel(tr(Str::ColliderRestitution));
        col_restitution_->setRange(0.0f, 1.0f);
        cy += 28;
        phys_lin_damp_value_ = obj->physics().linear_damping;
        phys_lin_damp_->setBounds(cx, cy, cw, 26);
        phys_lin_damp_->setLabel(tr(Str::PhysicsLinearDamping));
        phys_lin_damp_->setRange(0.0f, 2.0f);
        cy += 28;
        phys_ang_damp_value_ = obj->physics().angular_damping;
        phys_ang_damp_->setBounds(cx, cy, cw, 26);
        phys_ang_damp_->setLabel(tr(Str::PhysicsAngularDamping));
        phys_ang_damp_->setRange(0.0f, 2.0f);
        cy += 28;
        phys_lock_->setBounds(cx, cy, cw, 18);
        phys_lock_->setLabel(tr(Str::PhysicsLockRotation));
        phys_lock_->setValue(obj->physics().lock_rotation);
        cy += 22;
        const int fw3 = (cw - 12) / 3;
        label(cx, cy + 2, tr(Str::PhysicsInitialVelocity));
        cy += 16;
        const core::Vec3 user_vel = core::axisVectorFromInternal(axis_mode, obj->physics().initial_velocity);
        phys_iv_value_[0] = user_vel.x;
        phys_iv_value_[1] = user_vel.y;
        phys_iv_value_[2] = user_vel.z;
        for (int i = 0; i < 3; ++i) {
            phys_iv_[i]->setBounds(cx + i * (fw3 + 6), cy, fw3, 18);
            phys_iv_[i]->setRange(-200.0f, 200.0f);
        }
        cy += 24;
        label(cx, cy + 2, tr(Str::PhysicsInitialAngularVelocity));
        cy += 16;
        const core::Vec3 user_avel = core::axisVectorFromInternal(axis_mode, obj->physics().initial_angular_velocity);
        phys_iav_value_[0] = user_avel.x;
        phys_iav_value_[1] = user_avel.y;
        phys_iav_value_[2] = user_avel.z;
        for (int i = 0; i < 3; ++i) {
            phys_iav_[i]->setBounds(cx + i * (fw3 + 6), cy, fw3, 18);
            phys_iav_[i]->setRange(-50.0f, 50.0f);
        }
        cy += 24;
    }

    // ---- 材质槽（旧 Surface 内联控件已由材质资产取代，仅保留隐藏兼容控件） ----
    header_material_->visible = has_surface;
    mat_pbr_box_->visible = false;
    mat_bake_box_->visible = false;
    mat_metallic_->visible = false;
    mat_roughness_->visible = false;
    mat_occlusion_->visible = false;
    mat_emission_->visible = false;
    mat_cutoff_->visible = false;
    mat_color_field_->visible = false;
    mat_normal_field_->visible = false;
    mat_orm_field_->visible = false;
    if (mesh_component) {
        rebuildMaterialItems();
        const core::MaterialSlot slot = core::effectiveMaterialSlot(mesh_component->material, mesh_component->surface);
        mat_slot_index_ = -1;
        for (int i = 0; i < static_cast<int>(mat_item_ids_.size()); ++i) {
            if (mat_item_ids_[static_cast<size_t>(i)] == slot.material_id) {
                mat_slot_index_ = i;
                break;
            }
        }
        if (mat_slot_index_ < 0) mat_slot_index_ = 0;
        header_material_->setBounds(cx, cy, cw, 0);
        header_material_->setText(pick("材质", "Material"));
        cy += 18;
        mat_slot_label_->visible = true;
        mat_slot_label_->setBounds(cx, cy, cw, 16);
        mat_slot_label_->setText(pick("材质槽", "Material slot"));
        mat_slot_label_->setColorOverride(true, theme::palette().text_dim);
        cy += 18;
        mat_slot_dd_->visible = true;
        mat_slot_dd_->setBounds(cx, cy, cw, 24);
        mat_slot_dd_->setRawItems(mat_item_ptrs_.data(), static_cast<int>(mat_item_ptrs_.size()));
        cy += 30;
        mat_edit_btn_->visible = true;
        mat_edit_btn_->setBounds(cx, cy, cw, 24);
        mat_edit_btn_->setLabel(pick("编辑材质", "Edit Material"));
        cy += 30;
    }

    delete_btn_->visible = true;
    delete_btn_->setBounds(cx, cy, cw, 24);
    delete_btn_->setLabel(tr(Str::ButtonDeleteObject));
    cy += 30;
    finishScroll(ui, cy, scroll_top, panel_bottom);
}

}  // namespace editor
}  // namespace cec
