#include "panels/ObjectPhysicsParamView.h"

#include <memory>

#include "editor/EditorParamContext.h"
#include "editor/EditorPorts.h"
#include "editor/EditorDocument.h"
#include "editor/SelectionState.h"
#include "i18n/I18n.h"
#include "scene/Actor.h"
#include "scene/ColliderComponent.h"
#include "scene/Component.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

ObjectPhysicsParamView::ObjectPhysicsParamView(EditorParamContext ctx, core::UiNode& owner)
    : ctx_(ctx), commands_(ctx_) {
    header_physics_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    phys_enable_ = static_cast<core::UiCheckbox*>(owner.addChild(std::make_unique<core::UiCheckbox>("", false)));
    phys_enable_->setOnChange([this](bool value) {
        core::Actor* actor = selectedActor();
        if (actor) commands_.setPhysicsEnabled(*actor, value);
    });
    phys_hint_ = static_cast<core::UiLabel*>(owner.addChild(std::make_unique<core::UiLabel>("", 12)));
    const Str motion_labels[3] = {Str::PhysicsMotionStatic, Str::PhysicsMotionDynamic, Str::PhysicsMotionKinematic};
    for (int i = 0; i < 3; ++i) {
        core::UiButton* button = static_cast<core::UiButton*>(
            owner.addChild(std::make_unique<core::UiButton>("")));
        phys_motion_btns_[i] = button;
        button->setLabel(tr(motion_labels[i]));
        button->setOnClick([this, i]() {
            core::Actor* actor = selectedActor();
            if (actor) commands_.setPhysicsMotion(*actor, i);
        });
    }
    phys_manual_mass_ = static_cast<core::UiCheckbox*>(owner.addChild(std::make_unique<core::UiCheckbox>("", false)));
    phys_manual_mass_->setOnChange([this](bool value) {
        core::Actor* actor = selectedActor();
        if (actor) commands_.setPhysicsManualMass(*actor, value);
    });
    phys_mass_ = static_cast<core::UiNumberField*>(
        owner.addChild(std::make_unique<core::UiNumberField>(&phys_mass_value_, 0.01f, 1000000.0f)));
    phys_mass_->setOnChange([this](float value) {
        core::Actor* actor = selectedActor();
        if (actor) commands_.setPhysicsMass(*actor, value);
    });
    phys_lin_damp_ = static_cast<core::UiSlider*>(
        owner.addChild(std::make_unique<core::UiSlider>(&phys_lin_damp_value_, 0.0f, 2.0f)));
    phys_lin_damp_->setOnChange([this](float value) {
        core::Actor* actor = selectedActor();
        if (actor) commands_.setPhysicsLinearDamping(*actor, value);
    });
    phys_ang_damp_ = static_cast<core::UiSlider*>(
        owner.addChild(std::make_unique<core::UiSlider>(&phys_ang_damp_value_, 0.0f, 2.0f)));
    phys_ang_damp_->setOnChange([this](float value) {
        core::Actor* actor = selectedActor();
        if (actor) commands_.setPhysicsAngularDamping(*actor, value);
    });
    phys_lock_ = static_cast<core::UiCheckbox*>(owner.addChild(std::make_unique<core::UiCheckbox>("", false)));
    phys_lock_->setOnChange([this](bool value) {
        core::Actor* actor = selectedActor();
        if (actor) commands_.setPhysicsLockRotation(*actor, value);
    });
    for (int i = 0; i < 3; ++i) {
        phys_iv_[i] = static_cast<core::UiNumberField*>(
            owner.addChild(std::make_unique<core::UiNumberField>(&phys_iv_value_[i], -200.0f, 200.0f)));
        phys_iv_[i]->setOnChange([this](float) {
            core::Actor* actor = selectedActor();
            if (actor) commands_.setPhysicsInitialVelocity(
                *actor, core::Vec3(phys_iv_value_[0], phys_iv_value_[1], phys_iv_value_[2]));
        });
        phys_iav_[i] = static_cast<core::UiNumberField*>(
            owner.addChild(std::make_unique<core::UiNumberField>(&phys_iav_value_[i], -50.0f, 50.0f)));
        phys_iav_[i]->setOnChange([this](float) {
            core::Actor* actor = selectedActor();
            if (actor) commands_.setPhysicsInitialAngularVelocity(
                *actor, core::Vec3(phys_iav_value_[0], phys_iav_value_[1], phys_iav_value_[2]));
        });
    }
}

core::Actor* ObjectPhysicsParamView::selectedActor() const {
    return ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
}

void ObjectPhysicsParamView::draw(core::Ui& ui, core::Actor* actor, int cx, int& cy, int cw, int scroll_top,
                                  int panel_bottom) {
    if (!actor) {
        hide();
        return;
    }
    auto label = [&](int lx, int ly, const char* text) {
        if (ly >= scroll_top && ly + 16 <= panel_bottom) ui.text(lx, ly, text, theme::palette().text_dim, 11);
    };
    bool has_collider = false;
    for (const std::shared_ptr<core::Component>& component : actor->components()) {
        if (component && dynamic_cast<const core::ColliderComponent*>(component.get())) {
            has_collider = true;
            break;
        }
    }
    header_physics_->visible = true;
    header_physics_->setBounds(cx, cy, cw, 16);
    header_physics_->setText(tr(Str::PhysicsBodyHeader));
    cy += 20;
    phys_enable_->visible = true;
    phys_enable_->setBounds(cx, cy, cw, 18);
    phys_enable_->setLabel(tr(Str::PhysicsEnable));
    phys_enable_->setValue(actor->physics().enabled && has_collider);
    cy += 22;
    phys_hint_->visible = !has_collider;
    if (!has_collider) {
        phys_hint_->setBounds(cx, cy, cw, 16);
        phys_hint_->setText(tr(Str::PhysicsNeedCollider));
        phys_hint_->setColorOverride(true, theme::palette().text_dim);
        cy += 20;
    }
    const bool show_physics = has_collider && actor->physics().enabled;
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
    if (!show_physics) return;
    const int bw = cw / 3 - 4;
    const Str motion_labels[3] = {Str::PhysicsMotionStatic, Str::PhysicsMotionDynamic, Str::PhysicsMotionKinematic};
    for (int i = 0; i < 3; ++i) {
        phys_motion_btns_[i]->setBounds(cx + i * (bw + 6), cy, bw, 22);
        phys_motion_btns_[i]->setLabel(tr(motion_labels[i]));
        phys_motion_btns_[i]->setActive(static_cast<int>(actor->physics().motion) == i);
    }
    cy += 28;
    phys_manual_mass_->setBounds(cx, cy, cw, 18);
    phys_manual_mass_->setLabel(tr(Str::PhysicsManualMass));
    phys_manual_mass_->setValue(actor->physics().manual_mass);
    cy += 22;
    phys_mass_value_ = actor->physics().manual_mass ? actor->physics().mass : commands_.computeAutoMass(*actor);
    label(cx, cy + 2, tr(Str::PhysicsMass));
    phys_mass_->setSuffix(" kg");
    phys_mass_->setBounds(cx + 76, cy, cw - 76, 18);
    phys_mass_->setRange(0.01f, 1000000.0f);
    cy += 24;
    phys_lin_damp_value_ = actor->physics().linear_damping;
    phys_lin_damp_->setBounds(cx, cy, cw, 26);
    phys_lin_damp_->setLabel(tr(Str::PhysicsLinearDamping));
    phys_lin_damp_->setRange(0.0f, 2.0f);
    cy += 28;
    phys_ang_damp_value_ = actor->physics().angular_damping;
    phys_ang_damp_->setBounds(cx, cy, cw, 26);
    phys_ang_damp_->setLabel(tr(Str::PhysicsAngularDamping));
    phys_ang_damp_->setRange(0.0f, 2.0f);
    cy += 28;
    phys_lock_->setBounds(cx, cy, cw, 18);
    phys_lock_->setLabel(tr(Str::PhysicsLockRotation));
    phys_lock_->setValue(actor->physics().lock_rotation);
    cy += 22;
    const int fw3 = (cw - 12) / 3;
    label(cx, cy + 2, tr(Str::PhysicsInitialVelocity));
    cy += 16;
    const core::Vec3 user_vel = core::axisVectorFromInternal(ctx_.document.axisMode(), actor->physics().initial_velocity);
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
    const core::Vec3 user_avel =
        core::axisVectorFromInternal(ctx_.document.axisMode(), actor->physics().initial_angular_velocity);
    phys_iav_value_[0] = user_avel.x;
    phys_iav_value_[1] = user_avel.y;
    phys_iav_value_[2] = user_avel.z;
    for (int i = 0; i < 3; ++i) {
        phys_iav_[i]->setBounds(cx + i * (fw3 + 6), cy, fw3, 18);
        phys_iav_[i]->setRange(-50.0f, 50.0f);
    }
    cy += 24;
}

void ObjectPhysicsParamView::hide() {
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
}

}  // namespace editor
}  // namespace cec
