#include "panels/ObjectBaseParamView.h"

#include <memory>

#include "editor/EditorParamContext.h"
#include "editor/EditorPorts.h"
#include "editor/EditorDocument.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/TransformGizmo.h"
#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"
#include "scene/Actor.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/ColliderComponent.h"
#include "scene/Component.h"
#include "scene/SoundSourceComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace editor {

ObjectBaseParamView::ObjectBaseParamView(EditorParamContext ctx, core::UiNode& owner)
    : ctx_(ctx), commands_(ctx_) {
    header_selected_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    header_obj_name_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    obj_name_field_ = static_cast<core::UiTextField*>(
        owner.addChild(std::make_unique<core::UiTextField>(&obj_name_edit_)));
    obj_name_field_->setOnChange([this](const std::string& value) {
        core::Actor* obj = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
        if (!obj) return;
        commands_.renameActor(*obj, value);
    });
    header_group_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    group_dd_ = static_cast<core::UiDropdown*>(owner.addChild(std::make_unique<core::UiDropdown>(&group_index_)));

    header_transform_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    const Str transform_labels[3] = {Str::TransformMove, Str::TransformRotate, Str::TransformScale};
    for (int i = 0; i < 3; ++i) {
        core::UiButton* button = static_cast<core::UiButton*>(
            owner.addChild(std::make_unique<core::UiButton>("")));
        transform_btns_[i] = button;
        button->setLabel(tr(transform_labels[i]));
        button->setOnClick([this, i]() { ctx_.tool.transform_mode_ = static_cast<TransformMode>(i); });
    }

    header_position_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            owner.addChild(std::make_unique<core::UiNumberField>(&obj_pos_value_[i], -2048.0f, 2048.0f)));
        pos_fields_[i] = field;
        field->setBorderColor(core::toRgba(transformGizmoAxisColor(i)));
        field->setOnChange([this](float) {
            core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
            if (!actor) return;
            commands_.setPosition(*actor, core::Vec3(obj_pos_value_[0], obj_pos_value_[1], obj_pos_value_[2]));
        });
    }

    header_rotation_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            owner.addChild(std::make_unique<core::UiNumberField>(&rot_deg_[i], -720.0f, 720.0f)));
        rot_fields_[i] = field;
        field->setBorderColor(core::toRgba(transformGizmoAxisColor(i)));
        field->setOnChange([this](float) {
            core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
            if (!actor) return;
            commands_.setRotation(*actor, core::Vec3d(rot_deg_[0], rot_deg_[1], rot_deg_[2]));
        });
    }

    header_scale_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            owner.addChild(std::make_unique<core::UiNumberField>(&obj_scale_value_[i], 0.05f, 200.0f)));
        scale_fields_[i] = field;
        field->setBorderColor(core::toRgba(transformGizmoAxisColor(i)));
        field->setOnChange([this](float) {
            core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
            if (!actor) return;
            commands_.setScale(*actor, core::Vec3(obj_scale_value_[0], obj_scale_value_[1], obj_scale_value_[2]));
        });
    }
}

void ObjectBaseParamView::draw(core::Ui& ui, core::Actor* actor, int cx, int& cy, int cw) {
    if (!actor) {
        hide();
        return;
    }

    const core::StaticMeshComponent* mesh_component = actor->getComponent<core::StaticMeshComponent>();
    const int mesh_kind = mesh_component ? static_cast<int>(mesh_component->mesh()) : 0;
    const core::Component* root_component = actor->rootComponent();
    const char* selected_kind_label = primitiveLabel(mesh_kind);
    if (dynamic_cast<const core::SkeletalMeshComponent*>(root_component) != nullptr) {
        selected_kind_label = pick("骨骼网格体", "Skeletal Mesh");
    } else if (dynamic_cast<const core::ColliderComponent*>(root_component) != nullptr &&
               dynamic_cast<const core::StaticMeshComponent*>(root_component) == nullptr) {
        selected_kind_label = tr(Str::PrimitiveCollisionVolume);
    } else if (dynamic_cast<const core::SoundSourceComponent*>(root_component) != nullptr &&
               dynamic_cast<const core::StaticMeshComponent*>(root_component) == nullptr) {
        selected_kind_label = pick("音源", "Sound Source");
    } else if (dynamic_cast<const core::PlayerActor*>(actor) != nullptr) {
        selected_kind_label = pick("主角", "Player");
    } else if (dynamic_cast<const core::CameraActor*>(actor) != nullptr) {
        selected_kind_label = pick("相机", "Camera");
    }
    header_selected_->visible = true;
    header_selected_->setBounds(cx, cy, cw, 0);
    header_selected_->setText(trf(Str::HeaderSelected, actor->id(), selected_kind_label));
    cy += 20;

    header_obj_name_->visible = true;
    header_obj_name_->setBounds(cx, cy, cw, 0);
    header_obj_name_->setText(tr(Str::HeaderObjectName));
    cy += 16;
    obj_name_field_->visible = true;
    obj_name_edit_ = actor->name();
    obj_name_field_->setBounds(cx, cy, cw, 20);
    cy += 26;

    // 所属组：下拉索引在弹窗中改变后，在下一帧与 Actor 当前组同步并提交一次变更。
    header_group_->visible = true;
    header_group_->setBounds(cx, cy, cw, 0);
    header_group_->setText(tr(Str::HeaderGroupAssignment));
    cy += 16;
    {
        const auto& groups = ctx_.document.world_.groups();
        std::string signature;
        for (const core::GroupInfo& info : groups) {
            signature += std::to_string(info.id) + ":" + info.name + "|";
        }
        if (signature != group_list_sig_) {
            group_list_sig_ = signature;
            group_labels_.clear();
            group_labels_.push_back(tr(Str::GroupUngrouped));
            for (const core::GroupInfo& info : groups) group_labels_.push_back(info.name);
            group_dd_->setItems(group_labels_);
            group_sync_actor_ = -1;
        }
        int expected = 0;
        for (size_t i = 0; i < groups.size(); ++i) {
            if (groups[i].id == actor->groupId()) {
                expected = static_cast<int>(i) + 1;
                break;
            }
        }
        const int item_count = static_cast<int>(group_labels_.size());
        if (group_sync_actor_ == actor->id() && group_sync_group_ == actor->groupId() && group_index_ >= 0 &&
            group_index_ < item_count && group_index_ != expected) {
            const int group_id = group_index_ == 0 ? 0 : groups[static_cast<size_t>(group_index_ - 1)].id;
            commands_.setActorGroup(*actor, group_id);
            expected = group_index_;
            group_sync_group_ = actor->groupId();
        } else if (group_sync_actor_ != actor->id() || group_sync_group_ != actor->groupId()) {
            group_sync_actor_ = actor->id();
            group_sync_group_ = actor->groupId();
            group_index_ = expected;
        }
        group_dd_->setBounds(cx, cy, cw, 24);
        cy += 30;
    }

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
            transform_btns_[i]->setActive(static_cast<int>(ctx_.tool.transform_mode_) == i);
        }
    }
    cy += 32;

    const int fw = (cw - 12) / 3;
    const core::AxisMode axis_mode = ctx_.document.axisMode();
    header_position_->visible = true;
    header_position_->setBounds(cx, cy, cw, 0);
    header_position_->setText(tr(Str::HeaderPosition));
    cy += 16;
    const core::Vec3 user_pos = core::axisVectorFromInternal(axis_mode, actor->position());
    obj_pos_value_[0] = user_pos.x;
    obj_pos_value_[1] = user_pos.y;
    obj_pos_value_[2] = user_pos.z;
    for (int i = 0; i < 3; ++i) {
        pos_fields_[i]->visible = true;
        pos_fields_[i]->setBounds(cx + i * (fw + 6), cy, fw, 18);
        pos_fields_[i]->setRange(-2048.0f, 2048.0f);
        pos_fields_[i]->setValue(&obj_pos_value_[i]);
    }
    cy += 26;

    header_rotation_->visible = true;
    header_rotation_->setBounds(cx, cy, cw, 0);
    header_rotation_->setText(tr(Str::HeaderRotation));
    cy += 16;
    const core::Vec3d rotation = core::axisRotationFromInternalDegrees(axis_mode, actor->rotationDegrees());
    rot_deg_[0] = static_cast<float>(rotation.x);
    rot_deg_[1] = static_cast<float>(rotation.y);
    rot_deg_[2] = static_cast<float>(rotation.z);
    for (int i = 0; i < 3; ++i) {
        rot_fields_[i]->visible = true;
        rot_fields_[i]->setBounds(cx + i * (fw + 6), cy, fw, 18);
        rot_fields_[i]->setValue(&rot_deg_[i]);
    }
    cy += 26;

    header_scale_->visible = true;
    header_scale_->setBounds(cx, cy, cw, 0);
    header_scale_->setText(tr(Str::HeaderScale));
    cy += 16;
    const core::Vec3 user_scale = core::axisScaleFromInternal(axis_mode, actor->scale());
    obj_scale_value_[0] = user_scale.x;
    obj_scale_value_[1] = user_scale.y;
    obj_scale_value_[2] = user_scale.z;
    for (int i = 0; i < 3; ++i) {
        scale_fields_[i]->visible = true;
        scale_fields_[i]->setBounds(cx + i * (fw + 6), cy, fw, 18);
        scale_fields_[i]->setValue(&obj_scale_value_[i]);
    }
    cy += 26;
}

void ObjectBaseParamView::hide() {
    header_selected_->visible = false;
    header_obj_name_->visible = false;
    obj_name_field_->visible = false;
    header_group_->visible = false;
    group_dd_->visible = false;
    header_transform_->visible = false;
    for (int i = 0; i < 3; ++i) transform_btns_[i]->visible = false;
    header_position_->visible = false;
    for (int i = 0; i < 3; ++i) pos_fields_[i]->visible = false;
    header_rotation_->visible = false;
    for (int i = 0; i < 3; ++i) rot_fields_[i]->visible = false;
    header_scale_->visible = false;
    for (int i = 0; i < 3; ++i) scale_fields_[i]->visible = false;
}

}  // namespace editor
}  // namespace cec
