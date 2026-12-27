#include "panels/ParamPanel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <set>
#include <string>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/MaterialService.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/DockState.h"
#include "editor/InteractionController.h"
#include "editor/TransformGizmo.h"
#include "app/EditorFormat.h"
#include "audio/AudioAsset.h"
#include "editor/AudioService.h"
#include "editor/MeshService.h"
#include "panels/EditorSectionShared.h"
#include "panels/LightSectionPanel.h"
#include "scene/Actor.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/ColliderComponent.h"
#include "scene/Component.h"
#include "scene/SoundSourceComponent.h"
#include "scene/MaterialSlot.h"
#include "scene/StaticMeshComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "ui/Theme.h"
#include "ui/UiScroll.h"

namespace cec {
namespace editor {

namespace detail_parampanel {
// 参数面板组件树立即模式控件 id 段（与 UiNode 控件 id、类编辑器段错开）。
constexpr int kIdCompTreeBase = 2160000;
constexpr int kCompIdStride = 48;
constexpr int kCompCollapse = 0;
constexpr int kCompOffset = 1;
constexpr int kCompRotation = 4;
constexpr int kCompScale = 7;
constexpr int kCompMesh = 10;
constexpr int kCompMaterial = 11;
constexpr int kCompTrigger = 13;
constexpr int kCompDensity = 14;
constexpr int kCompFrictionStatic = 15;
constexpr int kCompFrictionDynamic = 16;
constexpr int kCompRestitution = 17;
// “恢复类默认值”箭头按钮 id。
constexpr int kCompRevertOffset = 20;
constexpr int kCompRevertRotation = 21;
constexpr int kCompRevertScale = 22;
constexpr int kCompRevertMesh = 23;
constexpr int kCompRevertMaterial = 24;
constexpr int kCompRevertTrigger = 25;
constexpr int kCompRevertDensity = 26;
constexpr int kCompRevertFrictionStatic = 27;
constexpr int kCompRevertFrictionDynamic = 28;
constexpr int kCompRevertRestitution = 29;
constexpr int kCompChooseMesh = 30;
constexpr int kCompPrevSlot = 32;
constexpr int kCompNextSlot = 33;
constexpr int kCompSoundChoose = 34;
constexpr int kCompSoundModeGlobal = 35;
constexpr int kCompSoundModeRange = 36;
constexpr int kCompSoundVolume = 37;
constexpr int kCompSoundStartOffset = 38;
constexpr int kCompSoundStartDelay = 39;
constexpr int kCompSoundPitch = 40;
constexpr int kCompSoundMinDistance = 41;
constexpr int kCompSoundMaxDistance = 42;
constexpr int kCompSoundAttenuation = 43;
constexpr int kCompSoundAutoPlay = 44;
constexpr int kCompSoundLoop = 45;
constexpr int kCompCameraFov = 44;
constexpr int kCompCameraNear = 45;
constexpr int kCompCameraFar = 46;
constexpr int kCompSkeletalChooseAnim = 12;
constexpr int kCompSkeletalClip = 13;
constexpr int kCompSkeletalTime = 14;
constexpr int kCompSkeletalSpeed = 15;
constexpr int kCompSkeletalLoop = 16;
constexpr int kCompSkeletalPlaying = 17;
}  // namespace detail_parampanel
using namespace detail_parampanel;

ParamPanel::ParamPanel(EditorContext& ctx) : ctx_(ctx) {
    empty_hint_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    light_panel_ = static_cast<LightSectionPanel*>(addChild(std::make_unique<LightSectionPanel>(ctx_)));

    // ---- 选中物体基础参数子面板 ----
    header_selected_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    header_obj_name_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    obj_name_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&obj_name_edit_)));
    obj_name_field_->setOnChange([this](const std::string& value) {
        core::Actor* obj = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
        if (!obj) return;
        const std::string trimmed = trimName(value);
        if (trimmed.empty()) {
            ctx_.status.setStatus(tr(Str::StatusNameEmpty));
        } else if (ctx_.document.world_.isNameTaken(trimmed, obj->id(), -1)) {
            ctx_.status.setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
        } else if (trimmed != obj->name()) {
            ctx_.history.pushUndo(Str::UndoRenameObject);
            obj->setName(trimmed);
            ctx_.status.setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
        }
    });

    header_transform_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    const Str transform_labels[3] = {Str::TransformMove, Str::TransformRotate, Str::TransformScale};
    for (int i = 0; i < 3; ++i) {
        core::UiButton* button = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
        transform_btns_[i] = button;
        button->setLabel(tr(transform_labels[i]));
        button->setOnClick([this, i]() { ctx_.tool.transform_mode_ = static_cast<TransformMode>(i); });
    }

    header_position_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&obj_pos_value_[i], -2048.0f, 2048.0f)));
        pos_fields_[i] = field;
        field->setBorderColor(core::toRgba(transformGizmoAxisColor(i)));
        field->setOnChange([this](float) {
            core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
            if (!actor) return;
            actor->setPosition(core::axisVectorToInternal(
                ctx_.document.axisMode(), core::Vec3(obj_pos_value_[0], obj_pos_value_[1], obj_pos_value_[2])));
        });
    }

    header_rotation_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&rot_deg_[i], -720.0f, 720.0f)));
        rot_fields_[i] = field;
        field->setBorderColor(core::toRgba(transformGizmoAxisColor(i)));
        field->setOnChange([this](float) {
            core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
            if (!actor) return;
            const core::Vec3d user_deg(rot_deg_[0], rot_deg_[1], rot_deg_[2]);
            actor->setRotationDegrees(core::axisRotationToInternalDegrees(ctx_.document.axisMode(), user_deg));
        });
    }

    header_scale_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&obj_scale_value_[i], 0.05f, 200.0f)));
        scale_fields_[i] = field;
        field->setBorderColor(core::toRgba(transformGizmoAxisColor(i)));
        field->setOnChange([this](float) {
            core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
            if (!actor) return;
            actor->setScale(core::axisScaleToInternal(
                ctx_.document.axisMode(), core::Vec3(obj_scale_value_[0], obj_scale_value_[1], obj_scale_value_[2])));
        });
    }

    // ---- Actor 物理开关与物理参数子面板 ----
    header_physics_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    phys_enable_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    phys_enable_->setOnChange([this](bool value) {
        core::Actor* actor = selectedActor();
        if (!actor) return;
        bool has_collider = false;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            if (component && dynamic_cast<core::ColliderComponent*>(component.get())) {
                has_collider = true;
                break;
            }
        }
        if (value && !has_collider) return;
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
                    ctx_.document.axisMode(), core::Vec3(phys_iv_value_[0], phys_iv_value_[1], phys_iv_value_[2]));
            }
        });
        phys_iav_[i] = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&phys_iav_value_[i], -50.0f, 50.0f)));
        phys_iav_[i]->setOnChange([this](float) {
            core::Actor* actor = selectedActor();
            if (actor) {
                actor->physics().initial_angular_velocity = core::axisVectorToInternal(
                    ctx_.document.axisMode(), core::Vec3(phys_iav_value_[0], phys_iav_value_[1], phys_iav_value_[2]));
            }
        });
    }

    delete_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_btn_->setOnClick([this]() { ctx_.interaction.deleteSelectedObject(); });

    class_editor_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    class_editor_btn_->setOnClick([this]() { ctx_.workbenches.openClassEditorForSelectedActor(); });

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
        const int region_id = ctx_.tool.active_region_id_;
        if (region_id == 0) return;
        if (!ctx_.document.world_.regions().removeRegion(region_id)) return;
        const auto& regions = ctx_.document.world_.regions().regions();
        ctx_.tool.active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
        ctx_.status.setStatus(tr(Str::StatusRegionDeleted));
    });

    refreshMeshItems();
    light_panel_->visible = false;
}

core::Actor* ParamPanel::selectedActor() const {
    return ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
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
    core::UiScroll::drawBar(ui, ctx_.layout.left_panel_.x + ctx_.layout.left_panel_.w - 10, scroll_top, 4, viewport_h, scroll_,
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
    if (ctx_.tool.active_region_id_ == 0) return nullptr;
    auto& regions = ctx_.document.world_.regions().regions();
    for (core::RegionInfo& info : regions) {
        if (info.id == ctx_.tool.active_region_id_) return &info;
    }
    return nullptr;
}

void ParamPanel::applyRegionName(const std::string& name) {
    core::RegionInfo* info = findActiveRegion();
    if (!info) return;
    const std::string trimmed = trimName(name);
    if (trimmed.empty()) {
        ctx_.status.setStatus(tr(Str::StatusNameEmpty));
        return;
    }
    const std::string key = lowerAscii(trimmed);
    bool duplicate = false;
    for (const core::RegionInfo& r : ctx_.document.world_.regions().regions()) {
        if (r.id == info->id) continue;
        if (lowerAscii(trimName(r.name)) == key) {
            duplicate = true;
            break;
        }
    }
    if (duplicate) {
        ctx_.status.setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
    } else if (trimmed != info->name) {
        info->name = trimmed;
        ctx_.status.setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
    }
}

void ParamPanel::applyRegionColorFromRgb() {
    core::RegionInfo* info = findActiveRegion();
    if (!info) return;
    info->color = core::Vec3(core::clampf(rgb_[0] / 255.0f, 0.0f, 1.0f),
                             core::clampf(rgb_[1] / 255.0f, 0.0f, 1.0f),
                             core::clampf(rgb_[2] / 255.0f, 0.0f, 1.0f));
    ctx_.document.world_.regions().markDirty();
}

void ParamPanel::postDraw() {
    if (picker_region_id_ == 0) return;
    auto& regions = ctx_.document.world_.regions().regions();
    for (core::RegionInfo& info : regions) {
        if (info.id != picker_region_id_) continue;
        if (info.color.x != picker_color_.x || info.color.y != picker_color_.y || info.color.z != picker_color_.z) {
            info.color = picker_color_;
            ctx_.document.world_.regions().markDirty();
        }
        return;
    }
}

void ParamPanel::refreshMeshItems() {
    component_mesh_labels_.clear();
    component_mesh_search_items_.clear();
    component_mesh_details_.clear();
    component_mesh_asset_paths_.clear();
    const int count = core::primitiveKindCount();
    const std::string builtin_tag = std::string("[") + pick("内置", "Built-in") + "]";
    const std::string builtin_detail = pick("内置图元", "Built-in primitive");
    component_mesh_labels_.reserve(static_cast<size_t>(count));
    component_mesh_search_items_.reserve(static_cast<size_t>(count));
    component_mesh_details_.reserve(static_cast<size_t>(count));
    component_mesh_asset_paths_.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        const char* label = primitiveLabel(i);
        const std::string name = label ? label : "";
        component_mesh_labels_.push_back(name);
        component_mesh_search_items_.push_back(name + " " + builtin_tag + " " +
                                               core::primitiveKindName(static_cast<core::PrimitiveKind>(i)));
        component_mesh_details_.push_back(builtin_detail);
        component_mesh_asset_paths_.push_back(std::string());
    }
    const std::string project_tag = std::string("[") + pick("项目", "Project") + "]";
    const std::string project_detail = pick("项目网格体", "Project mesh");
    for (const MeshAssetEntry& entry : ctx_.meshes.listMeshes()) {
        component_mesh_labels_.push_back(entry.display_name);
        component_mesh_search_items_.push_back(entry.display_name + " " + project_tag + " " + entry.relative_path);
        component_mesh_details_.push_back(project_detail);
        component_mesh_asset_paths_.push_back(entry.relative_path);
    }
    mesh_list_revision_ = ctx_.meshes.revision();
    mesh_list_root_ = ctx_.meshes.meshResourceDir();
}

void ParamPanel::rebuildMaterialItems() {
    if (mat_list_revision_ == ctx_.materials.materials_.revision() && !mat_item_ids_.empty()) return;
    mat_list_revision_ = ctx_.materials.materials_.revision();
    mat_item_labels_.clear();
    mat_item_ids_.clear();
    const std::string builtin_tag = std::string(" [") + pick("内置", "Built-in") + "]";
    for (const core::MaterialAsset* material : ctx_.materials.materials_.builtinMaterials()) {
        if (!material) continue;
        mat_item_labels_.push_back(material->name + builtin_tag);
        mat_item_ids_.push_back(material->id);
    }
    for (const core::MaterialAsset* material : ctx_.materials.materials_.projectMaterials()) {
        if (!material) continue;
        mat_item_labels_.push_back(material->name);
        mat_item_ids_.push_back(material->id);
    }
    const std::string instance_tag = std::string(" [") + pick("实例", "Instance") + "]";
    for (const core::MaterialAsset* material : ctx_.materials.materials_.instanceMaterials()) {
        if (!material) continue;
        mat_item_labels_.push_back(material->name + instance_tag);
        mat_item_ids_.push_back(material->id);
    }
    mat_item_ptrs_.clear();
    for (const std::string& label : mat_item_labels_) mat_item_ptrs_.push_back(label.c_str());
}

void ParamPanel::refreshClassDefaults(const core::Actor* actor) {
    if (!actor) {
        class_default_actor_.reset();
        class_default_components_.clear();
        class_default_type_key_.clear();
        class_default_actor_id_ = -1;
        class_default_revision_ = 0;
        return;
    }
    const std::string type_key = actor->effectiveTypeKey();
    const unsigned long long revision = ctx_.document.class_definition_revision_;
    if (class_default_actor_id_ == actor->id() && class_default_type_key_ == type_key &&
        class_default_revision_ == revision) {
        return;
    }
    class_default_actor_id_ = actor->id();
    class_default_type_key_ = type_key;
    class_default_revision_ = revision;
    class_default_actor_.reset();
    class_default_components_.clear();
    if (type_key.empty()) return;
    class_default_actor_ = ctx_.document.createActorForClassImpl(type_key, true);
    if (!class_default_actor_) return;
    std::set<const core::Component*> visited;
    std::function<void(const core::Component*)> collect = [&](const core::Component* comp) {
        if (!comp || !visited.insert(comp).second) return;
        class_default_components_.push_back(comp);
        for (const core::Component* child : comp->children()) collect(child);
    };
    for (const std::shared_ptr<core::Component>& component : class_default_actor_->components()) {
        if (!component || component->parent() != nullptr) continue;
        collect(component.get());
    }
    for (const std::shared_ptr<core::Component>& component : class_default_actor_->components()) {
        if (!component || visited.count(component.get())) continue;
        collect(component.get());
    }
}

void ParamPanel::drawComponentTree(core::Ui& ui, core::Actor* actor, int cx, int& cy, int cw, int scroll_top,
                                   int panel_bottom) {
    if (!actor) return;
    rebuildMaterialItems();
    if (mesh_list_revision_ != ctx_.meshes.revision() || mesh_list_root_ != ctx_.meshes.meshResourceDir()) {
        refreshMeshItems();
    }
    auto visible = [&](int y, int h) { return y >= scroll_top && y + h <= panel_bottom; };

    if (visible(cy, 20)) ui.header(cx, cy, cw, pick("组件参数", "Component Parameters"));
    cy += 24;
    if (actor->components().empty()) {
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, pick("该对象没有组件", "This object has no components"), theme::palette().text_faint, 11,
                    false, cw);
        }
        cy += 22;
        return;
    }

    const int label_w = 64;
    const int arrow_w = 20;
    const int row_x = cx + 10;
    const int right_x = cx + cw - 18;
    const int field_x = row_x + label_w;
    const int fields_w = std::max(48, (right_x - 4) - field_x);
    const int fw3 = std::max(16, (fields_w - 8) / 3);
    const int row_w = std::max(32, (right_x - 4) - row_x);
    (void)arrow_w;
    std::set<const core::Component*> visited;
    int component_index = 0;

    auto sameComponentType = [](const core::Component* a, const core::Component* b) {
        if (!a || !b) return false;
        const char* ta = a->typeKey();
        const char* tb = b->typeKey();
        return ta && tb && std::string(ta) == std::string(tb);
    };
    auto defaultComponentFor = [&](const core::Component* comp, int index) -> const core::Component* {
        if (!comp || class_default_components_.empty()) return nullptr;
        if (index >= 0 && index < static_cast<int>(class_default_components_.size())) {
            const core::Component* candidate = class_default_components_[static_cast<size_t>(index)];
            if (sameComponentType(candidate, comp)) return candidate;
        }
        if (!comp->name().empty()) {
            for (const core::Component* candidate : class_default_components_) {
                if (candidate && candidate->name() == comp->name() && sameComponentType(candidate, comp)) {
                    return candidate;
                }
            }
        }
        return nullptr;
    };
    // 在参数右侧绘制“恢复类默认值”撤回箭头；仅当参数与类默认值不一致时显示。
    auto drawRevertArrow = [&](int id, int y, bool differs, const std::function<void()>& reset) {
        if (!differs) return;
        if (!visible(y, 18)) return;
        if (ui.button(id, right_x, y, 18, 18, "", false)) {
            ctx_.history.pushUndo(Str::UndoClassComponentParam);
            reset();
        }
        const core::Rgba color = theme::palette().accent;
        const float ccx = static_cast<float>(right_x) + 9.0f;
        const float ccy = static_cast<float>(y) + 9.0f;
        const float radius = 4.2f;
        auto arcPoint = [&](float angle) {
            return core::Vec2{ccx + std::cos(angle) * radius, ccy + std::sin(angle) * radius};
        };
        core::Vec2 previous = arcPoint(-0.35f);
        for (int i = 1; i <= 10; ++i) {
            const float angle = -0.35f + (5.2f * static_cast<float>(i)) / 10.0f;
            const core::Vec2 point = arcPoint(angle);
            ui.lineThick(previous.x, previous.y, point.x, point.y, color, 2);
            previous = point;
        }
        // 左上方箭头尖。
        const core::Vec2 tip = arcPoint(-0.35f);
        ui.lineThick(tip.x + 1.0f, tip.y - 3.5f, tip.x - 1.2f, tip.y + 0.4f, color, 2);
        ui.lineThick(tip.x - 1.2f, tip.y + 0.4f, tip.x + 2.4f, tip.y + 1.6f, color, 2);
    };

    std::function<void(core::Component*, int)> drawComp = [&](core::Component* comp, int depth) {
        if (!comp || !visited.insert(comp).second) return;
        const int component_slot = component_index;
        const int id_base = kIdCompTreeBase + component_slot * kCompIdStride;
        ++component_index;
        const core::Component* default_comp = defaultComponentFor(comp, component_slot);
        ComponentUiState& state = component_states_[comp];
        const int indent = std::min(depth, 6) * 10;
        const int hx = cx + indent;
        const int hw = std::max(40, cw - indent);
        const char* type_key = comp->typeKey();
        std::string type_text = type_key ? type_key : "Component";
        const bool camera_component = dynamic_cast<core::CameraComponent*>(comp) != nullptr;
        const bool skeletal_component = dynamic_cast<core::SkeletalMeshComponent*>(comp) != nullptr;
        const bool root_camera = camera_component && comp == actor->rootComponent();
        if (camera_component) type_text = pick("相机组件", "Camera Component");
        else if (skeletal_component) type_text = pick("骨骼网格体组件", "Skeletal Mesh Component");
        std::string title = comp->name().empty() ? type_text : (comp->name() + " · " + type_text);
        if (root_camera) title = type_text;
        if (visible(cy, 18)) {
            if (ui.collapseHeader(id_base + kCompCollapse, hx, cy, hw, title.c_str(), !state.collapsed)) {
                state.collapsed = !state.collapsed;
            }
        }
        cy += 20;
        if (state.collapsed) return;

        auto vec3_row = [&](int id_offset, int revert_id, const char* label_text, const core::Vec3& value,
                            const core::Vec3& default_value, bool has_default, float lo, float hi,
                            const std::function<core::Vec3(const core::Vec3&)>& transform,
                            const std::function<void(const core::Vec3&)>& apply,
                            const std::function<void()>& reset_default) {
            if (visible(cy, 18)) {
                ui.text(row_x, cy + 2, label_text, theme::palette().text_dim, 10, false, label_w - 4);
                float values[3] = {value.x, value.y, value.z};
                bool changed = false;
                for (int i = 0; i < 3; ++i) {
                    if (ui.numberField(id_base + id_offset + i, field_x + i * (fw3 + 4), cy, fw3, &values[i], lo, hi,
                                       "", core::toRgba(transformGizmoAxisColor(i)))) {
                        changed = true;
                    }
                }
                if (changed) {
                    ctx_.history.pushUndo(Str::UndoClassComponentParam);
                    const core::Vec3 input(values[0], values[1], values[2]);
                    apply(transform ? transform(input) : input);
                }
                const bool differs =
                    has_default && (std::fabs(value.x - default_value.x) > 1e-3f ||
                                    std::fabs(value.y - default_value.y) > 1e-3f ||
                                    std::fabs(value.z - default_value.z) > 1e-3f);
                drawRevertArrow(id_base + revert_id, cy, differs, reset_default);
            }
            cy += 22;
        };

        if (!root_camera) {
            const core::Vec3 default_offset = default_comp ? default_comp->localOffset() : core::Vec3();
            vec3_row(kCompOffset, kCompRevertOffset, pick("局部位置", "Offset"), comp->localOffset(), default_offset,
                     default_comp != nullptr, -1000.0f, 1000.0f, nullptr,
                     [&](const core::Vec3& value) { comp->setLocalOffset(value); },
                     [&, default_offset]() { comp->setLocalOffset(default_offset); });
            const core::Vec3d rot_deg = comp->localRotationDegrees();
            const core::Vec3d default_rot_deg = default_comp ? default_comp->localRotationDegrees() : core::Vec3d();
            vec3_row(kCompRotation, kCompRevertRotation, pick("局部旋转", "Rotation"),
                     core::Vec3(static_cast<float>(rot_deg.x), static_cast<float>(rot_deg.y),
                                static_cast<float>(rot_deg.z)),
                     core::Vec3(static_cast<float>(default_rot_deg.x), static_cast<float>(default_rot_deg.y),
                                static_cast<float>(default_rot_deg.z)),
                     default_comp != nullptr, -360.0f, 360.0f, nullptr,
                     [&](const core::Vec3& value) {
                         comp->setLocalRotationDegrees(core::Vec3d(value.x, value.y, value.z));
                     },
                     [&, default_rot_deg]() { comp->setLocalRotationDegrees(default_rot_deg); });
            const core::Vec3 default_scale = default_comp ? default_comp->localScale() : core::Vec3(1.0f);
            vec3_row(kCompScale, kCompRevertScale, pick("局部缩放", "Scale"), comp->localScale(), default_scale,
                     default_comp != nullptr, 0.01f, 100.0f, nullptr,
                     [&](const core::Vec3& value) {
                         comp->setLocalScale(core::Vec3(std::max(0.01f, value.x), std::max(0.01f, value.y),
                                                        std::max(0.01f, value.z)));
                     },
                     [&, default_scale]() { comp->setLocalScale(default_scale); });
        }

        if (auto* skeletal = dynamic_cast<core::SkeletalMeshComponent*>(comp)) {
            if (visible(cy, 22)) {
                ui.text(row_x, cy + 4, pick("骨骼网格体", "Skeletal Mesh"), theme::palette().text_dim, 10, false,
                        label_w - 4);
                if (ui.button(id_base + kCompChooseMesh, field_x, cy, fields_w, 22,
                              pick("选择骨骼网格体...", "Choose Skeletal Mesh..."), false)) {
                    ctx_.document.chooseSkeletalMeshAsset(*skeletal);
                }
            }
            cy += 26;
            if (!skeletal->meshAssetId().empty()) {
                if (visible(cy, 18)) {
                    ui.text(row_x, cy + 1, pick("资源", "Asset"), theme::palette().text_dim, 10, false, label_w - 4);
                    ui.text(field_x, cy + 1, skeletal->meshAssetId().c_str(), theme::palette().accent, 10, false,
                            fields_w);
                }
                cy += 22;
            } else if (visible(cy, 18)) {
                ui.text(field_x, cy + 1, pick("尚未绑定骨骼网格体", "No skeletal mesh assigned"),
                        theme::palette().text_faint, 10, false, fields_w);
                cy += 22;
            }
            if (visible(cy, 22)) {
                ui.text(row_x, cy + 4, pick("骨骼动作", "Animation"), theme::palette().text_dim, 10, false,
                        label_w - 4);
                if (ui.button(id_base + kCompSkeletalChooseAnim, field_x, cy, fields_w, 22,
                              pick("选择骨骼动作...", "Choose Animation..."), false)) {
                    ctx_.document.chooseAnimationAsset(*skeletal);
                }
            }
            cy += 26;
            if (skeletal->animationAsset()) {
                if (visible(cy, 18)) {
                    ui.text(row_x, cy + 1, pick("动作文件", "Clip File"), theme::palette().text_dim, 10, false,
                            label_w - 4);
                    ui.text(field_x, cy + 1, skeletal->animationAssetId().c_str(), theme::palette().accent, 10, false,
                            fields_w);
                }
                cy += 22;
                const auto& clips = skeletal->animationAsset()->clips;
                if (!clips.empty() && visible(cy, 22)) {
                    ui.text(row_x, cy + 4, pick("动作片段", "Clip"), theme::palette().text_dim, 10, false,
                            label_w - 4);
                    std::vector<std::string> clip_labels;
                    std::vector<const char*> clip_ptrs;
                    clip_labels.reserve(clips.size());
                    for (const auto& clip : clips) clip_labels.push_back(clip.name);
                    for (const auto& label : clip_labels) clip_ptrs.push_back(label.c_str());
                    int clip_index = std::clamp(skeletal->animationClipIndex(), 0,
                                                static_cast<int>(clips.size()) - 1);
                    ui.dropdown(id_base + kCompSkeletalClip, field_x, cy, fields_w, 22, clip_ptrs.data(),
                                static_cast<int>(clip_ptrs.size()), &clip_index);
                    if (clip_index != skeletal->animationClipIndex()) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        skeletal->setAnimationClip(clip_index);
                    }
                }
                cy += 26;
                const float duration = std::max(0.01f, skeletal->animationDuration());
                if (visible(cy, 26)) {
                    float time = skeletal->animationTime();
                    if (ui.slider(id_base + kCompSkeletalTime, row_x, cy, row_w, 26,
                                  pick("播放时间（秒）", "Time (s)"), &time, 0.0f, duration) &&
                        std::fabs(time - skeletal->animationTime()) > 1e-5f) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        skeletal->setAnimationTime(time);
                    }
                }
                cy += 28;
                if (visible(cy, 26)) {
                    float speed = skeletal->animationSpeed();
                    if (ui.slider(id_base + kCompSkeletalSpeed, row_x, cy, row_w, 26,
                                  pick("播放速度", "Speed"), &speed, -2.0f, 4.0f) &&
                        std::fabs(speed - skeletal->animationSpeed()) > 1e-5f) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        skeletal->setAnimationSpeed(speed);
                    }
                }
                cy += 28;
                if (visible(cy, 18)) {
                    bool loop = skeletal->animationLoop();
                    if (ui.checkbox(id_base + kCompSkeletalLoop, row_x, cy, row_w,
                                    pick("循环播放", "Loop Animation"), &loop)) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        skeletal->setAnimationLoop(loop);
                    }
                }
                cy += 22;
                if (visible(cy, 18)) {
                    bool playing = skeletal->animationPlaying();
                    if (ui.checkbox(id_base + kCompSkeletalPlaying, row_x, cy, row_w,
                                    pick("自动播放（Play/Test）", "Auto-play in Play/Test"), &playing)) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        skeletal->setAnimationPlaying(playing);
                    }
                }
                cy += 22;
            } else if (visible(cy, 18)) {
                ui.text(field_x, cy + 1, pick("静止姿态（未绑定骨骼动作）", "Rest pose (no animation assigned)"),
                        theme::palette().text_faint, 10, false, fields_w);
                cy += 22;
            }
            const int slot_count = std::max(1, skeletal->materialSlotCount());
            state.material_slot = std::clamp(state.material_slot, 0, slot_count - 1);
            if (slot_count > 1) {
                if (visible(cy, 22)) {
                    ui.text(row_x, cy + 4, pick("材质槽", "Slot"), theme::palette().text_dim, 10, false, label_w - 4);
                    if (ui.button(id_base + kCompPrevSlot, field_x, cy, 20, 22, "<", false)) {
                        state.material_slot = (state.material_slot + slot_count - 1) % slot_count;
                    }
                    if (ui.button(id_base + kCompNextSlot, field_x + fields_w - 20, cy, 20, 22, ">", false)) {
                        state.material_slot = (state.material_slot + 1) % slot_count;
                    }
                    const std::string label = std::to_string(state.material_slot + 1) + " / " +
                                              std::to_string(slot_count);
                    ui.text(field_x + 24, cy + 4, label.c_str(), theme::palette().text_dim, 10, false, fields_w - 44);
                }
                cy += 26;
            }
            core::MaterialSlot* material = skeletal->materialSlot(state.material_slot);
            if (!material) material = &skeletal->material;
            const core::MaterialSlot slot = core::effectiveMaterialSlot(*material, skeletal->surface);
            if (state.material_synced_id != slot.material_id || state.material_revision != mat_list_revision_) {
                state.material_revision = mat_list_revision_;
                state.material_synced_id = slot.material_id;
                state.material_index = -1;
                for (int i = 0; i < static_cast<int>(mat_item_ids_.size()); ++i) {
                    if (mat_item_ids_[static_cast<size_t>(i)] == slot.material_id) {
                        state.material_index = i;
                        break;
                    }
                }
            }
            if (visible(cy, 22)) {
                ui.text(row_x, cy + 4, pick("材质", "Material"), theme::palette().text_dim, 10, false, label_w - 4);
                if (!mat_item_ptrs_.empty()) {
                    ui.dropdown(id_base + kCompMaterial, field_x, cy, fields_w, 22, mat_item_ptrs_.data(),
                                static_cast<int>(mat_item_ptrs_.size()), &state.material_index);
                    if (state.material_index >= 0 &&
                        state.material_index < static_cast<int>(mat_item_ids_.size())) {
                        const std::string& chosen = mat_item_ids_[static_cast<size_t>(state.material_index)];
                        if (chosen != slot.material_id) {
                            ctx_.history.pushUndo(Str::UndoClassComponentParam);
                            material->material_id = chosen;
                            material->clearOverrides();
                            ctx_.materials.materials_.touch();
                            state.material_synced_id = chosen;
                        }
                    }
                }
            }
            cy += 26;
        } else if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(comp)) {
            const auto* default_mesh = dynamic_cast<const core::StaticMeshComponent*>(default_comp);
            auto currentMeshChoice = [&]() -> int {
                if (mesh->meshAssetId().empty()) {
                    const int kind = static_cast<int>(mesh->mesh());
                    return kind >= 0 && kind < core::primitiveKindCount() ? kind : 0;
                }
                for (int i = core::primitiveKindCount(); i < static_cast<int>(component_mesh_asset_paths_.size()); ++i) {
                    if (component_mesh_asset_paths_[static_cast<size_t>(i)] == mesh->meshAssetId()) return i;
                }
                return -1;
            };
            int current_choice = currentMeshChoice();
            const int mesh_kind = static_cast<int>(mesh->mesh());
            if (state.mesh_synced != mesh_kind || state.mesh_synced_asset != mesh->meshAssetId() ||
                state.mesh_list_revision != mesh_list_revision_) {
                state.mesh_synced = mesh_kind;
                state.mesh_synced_asset = mesh->meshAssetId();
                state.mesh_list_revision = mesh_list_revision_;
                state.mesh_index = current_choice;
            }
            if (state.mesh_index >= 0 && state.mesh_index < static_cast<int>(component_mesh_labels_.size()) &&
                state.mesh_index != current_choice) {
                if (state.mesh_index < core::primitiveKindCount()) {
                    const auto kind = static_cast<core::PrimitiveKind>(state.mesh_index);
                    if (!(mesh->meshAssetId().empty() && mesh->mesh() == kind)) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        mesh->setMesh(kind);
                    }
                } else {
                    const std::string path = component_mesh_asset_paths_[static_cast<size_t>(state.mesh_index)];
                    std::string error;
                    if (!ctx_.history.setMeshAsset(*mesh, path, &error)) {
                        ctx_.status.setStatusTransient(std::string(pick("网格加载失败：", "Mesh load failed: ")) + error,
                                                       5.0f);
                    }
                }
                current_choice = currentMeshChoice();
                state.mesh_synced = static_cast<int>(mesh->mesh());
                state.mesh_synced_asset = mesh->meshAssetId();
                state.mesh_list_revision = mesh_list_revision_;
                state.mesh_index = current_choice;
            }
            if (state.mesh_index < -1 || state.mesh_index >= static_cast<int>(component_mesh_labels_.size())) {
                state.mesh_index = current_choice;
            }
            std::string current_label;
            if (state.mesh_index >= 0 && state.mesh_index < static_cast<int>(component_mesh_labels_.size())) {
                current_label = component_mesh_labels_[static_cast<size_t>(state.mesh_index)];
            } else if (!mesh->meshAssetId().empty()) {
                current_label = mesh->meshAssetId();
                if (!ctx_.meshes.exists(mesh->meshAssetId())) current_label += pick(" [缺失]", " [Missing]");
            } else {
                current_label = primitiveLabel(static_cast<int>(mesh->mesh()));
            }
            const int mesh_row_y = cy;
            if (visible(cy, 22)) {
                ui.text(row_x, cy + 4, pick("网格体", "Mesh"), theme::palette().text_dim, 10, false, label_w - 4);
                ui.searchableDropdown(id_base + kCompMesh, field_x, cy, fields_w, 22, current_label.c_str(),
                                      component_mesh_search_items_, &state.mesh_index, &state.mesh_search,
                                      pick("搜索内置图元或项目网格体...", "Search built-in or project meshes..."), {},
                                      component_mesh_labels_, component_mesh_details_);
            }
            bool mesh_differs = false;
            if (default_mesh) {
                mesh_differs = mesh->meshAssetId() != default_mesh->meshAssetId() || mesh->mesh() != default_mesh->mesh();
            }
            const int default_kind = default_mesh ? static_cast<int>(default_mesh->mesh()) : 0;
            const std::string default_asset = default_mesh ? default_mesh->meshAssetId() : std::string();
            ComponentUiState* state_ptr = &state;
            drawRevertArrow(id_base + kCompRevertMesh, mesh_row_y + 2, mesh_differs,
                            [&, mesh, state_ptr, default_kind, default_asset]() {
                                if (default_asset.empty()) {
                                    mesh->setMesh(static_cast<core::PrimitiveKind>(default_kind));
                                } else {
                                    std::string error;
                                    ctx_.document.world_.setMeshAsset(*mesh, default_asset, &error);
                                }
                                state_ptr->mesh_synced = static_cast<int>(mesh->mesh());
                                state_ptr->mesh_synced_asset = mesh->meshAssetId();
                                state_ptr->mesh_list_revision = mesh_list_revision_;
                                state_ptr->mesh_index = currentMeshChoice();
                            });
            cy += 26;
            if (!mesh->meshAssetId().empty()) {
                if (visible(cy, 18)) {
                    ui.text(row_x, cy + 1, pick("引用", "Asset"), theme::palette().text_dim, 10, false, label_w - 4);
                    ui.text(field_x, cy + 1, mesh->meshAssetId().c_str(), theme::palette().accent, 10, false, fields_w);
                }
                cy += 22;
            }

            const int slot_count = std::max(1, mesh->materialSlotCount());
            state.material_slot = std::clamp(state.material_slot, 0, slot_count - 1);
            if (slot_count > 1) {
                if (visible(cy, 22)) {
                    ui.text(row_x, cy + 4, pick("材质槽", "Slot"), theme::palette().text_dim, 10, false, label_w - 4);
                    if (ui.button(id_base + kCompPrevSlot, field_x, cy, 20, 22, "<", false)) {
                        state.material_slot = (state.material_slot + slot_count - 1) % slot_count;
                    }
                    if (ui.button(id_base + kCompNextSlot, field_x + fields_w - 20, cy, 20, 22, ">", false)) {
                        state.material_slot = (state.material_slot + 1) % slot_count;
                    }
                    const std::string label = std::to_string(state.material_slot + 1) + " / " + std::to_string(slot_count);
                    ui.text(field_x + 24, cy + 4, label.c_str(), theme::palette().text_dim, 10, false, fields_w - 44);
                }
                cy += 26;
            }
            core::MaterialSlot* material = mesh->materialSlot(state.material_slot);
            if (!material) material = &mesh->material;
            const core::MaterialSlot slot = core::effectiveMaterialSlot(*material, mesh->surface);
            if (state.material_synced_id != slot.material_id || state.material_revision != mat_list_revision_) {
                state.material_revision = mat_list_revision_;
                state.material_synced_id = slot.material_id;
                state.material_index = -1;
                for (int i = 0; i < static_cast<int>(mat_item_ids_.size()); ++i) {
                    if (mat_item_ids_[static_cast<size_t>(i)] == slot.material_id) {
                        state.material_index = i;
                        break;
                    }
                }
            }
            if (visible(cy, 22)) {
                ui.text(row_x, cy + 4, pick("材质", "Material"), theme::palette().text_dim, 10, false, label_w - 4);
                if (!mat_item_ptrs_.empty()) {
                    ui.dropdown(id_base + kCompMaterial, field_x, cy, fields_w, 22, mat_item_ptrs_.data(),
                                static_cast<int>(mat_item_ptrs_.size()), &state.material_index);
                    if (state.material_index >= 0 &&
                        state.material_index < static_cast<int>(mat_item_ids_.size())) {
                        const std::string& chosen = mat_item_ids_[static_cast<size_t>(state.material_index)];
                        if (chosen != slot.material_id) {
                            ctx_.history.pushUndo(Str::UndoClassComponentParam);
                            material->material_id = chosen;
                            material->clearOverrides();
                            ctx_.materials.materials_.touch();
                            state.material_synced_id = chosen;
                        }
                    }
                }
                const auto* default_slot = default_mesh ? default_mesh->materialSlot(state.material_slot) : nullptr;
                if (default_slot) {
                    const auto initial = core::effectiveMaterialSlot(*default_slot, default_mesh->surface);
                    drawRevertArrow(id_base + kCompRevertMaterial, cy + 2, slot.material_id != initial.material_id,
                                    [&]() {
                                        *material = *default_slot;
                                        if (state.material_slot == 0) mesh->surface = default_mesh->surface;
                                        ctx_.materials.materials_.touch();
                                    });
                }
            }
            cy += 26;
        } else if (auto* sound = dynamic_cast<core::SoundSourceComponent*>(comp)) {
            const std::vector<AudioAssetChoice> choices = ctx_.audios.audioChoices();
            std::vector<std::string> choice_labels;
            std::vector<std::string> choice_names;
            std::vector<std::string> choice_details;
            choice_labels.reserve(choices.size());
            choice_names.reserve(choices.size());
            choice_details.reserve(choices.size());
            for (const AudioAssetChoice& choice : choices) {
                choice_labels.push_back(choice.label);
                choice_names.push_back(choice.name);
                choice_details.push_back(choice.detail);
            }
            if (state.sound_audio_synced_ref != sound->audioAsset()) {
                state.sound_audio_synced_ref = sound->audioAsset();
                state.sound_audio_index = -1;
                for (int i = 0; i < static_cast<int>(choices.size()); ++i) {
                    if (choices[static_cast<size_t>(i)].reference == sound->audioAsset()) {
                        state.sound_audio_index = i;
                        break;
                    }
                }
            }
            if (visible(cy, 22)) {
                ui.text(row_x, cy + 4, pick("音频", "Audio"), theme::palette().text_dim, 10, false, label_w - 4);
                const std::string current_label = ctx_.audios.audioAssetLabel(sound->audioAsset());
                EditorContext* preview_ctx = &ctx_;
                ui.searchableDropdown(id_base + kCompSoundChoose, field_x, cy, fields_w, 22, current_label.c_str(),
                                      choice_labels, &state.sound_audio_index, &state.sound_audio_search,
                                      pick("搜索音频...", "Search audio..."), [preview_ctx](int index) {
                                          if (index < 0) {
                                              preview_ctx->audios.stopPreview();
                                              return;
                                          }
                                          std::string error;
                                          if (!preview_ctx->audios.previewChoice(index, &error)) {
                                              preview_ctx->status.setStatusTransient(
                                                  std::string(pick("试听失败：", "Preview failed: ")) + error, 4.0f);
                                          }
                                      },
                                      choice_names, choice_details);
            }
            cy += 26;
            if (state.sound_audio_index >= 0 && state.sound_audio_index < static_cast<int>(choices.size()) &&
                choices[static_cast<size_t>(state.sound_audio_index)].reference != sound->audioAsset()) {
                ctx_.history.pushUndo(Str::UndoClassComponentParam);
                sound->setAudioAsset(choices[static_cast<size_t>(state.sound_audio_index)].reference);
                state.sound_audio_synced_ref = sound->audioAsset();
            }
            if (visible(cy, 22)) {
                ui.text(row_x, cy + 4, pick("模式", "Mode"), theme::palette().text_dim, 10, false, label_w - 4);
                const int half = std::max(32, (fields_w - 4) / 2);
                if (ui.button(id_base + kCompSoundModeGlobal, field_x, cy, half, 22, pick("全局", "Global"),
                              sound->playbackMode() == core::SoundPlaybackMode::Global)) {
                    if (sound->playbackMode() != core::SoundPlaybackMode::Global) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        sound->setPlaybackMode(core::SoundPlaybackMode::Global);
                    }
                }
                if (ui.button(id_base + kCompSoundModeRange, field_x + half + 4, cy, fields_w - half - 4, 22,
                              pick("范围", "Range"), sound->playbackMode() == core::SoundPlaybackMode::Range)) {
                    if (sound->playbackMode() != core::SoundPlaybackMode::Range) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        sound->setPlaybackMode(core::SoundPlaybackMode::Range);
                    }
                }
            }
            cy += 26;
            auto sound_slider = [&](int id_offset, const char* label, float lo, float hi, float current,
                                    const std::function<void(float)>& apply) {
                if (visible(cy, 26)) {
                    float value = current;
                    if (ui.slider(id_base + id_offset, row_x, cy, row_w, 26, label, &value, lo, hi) &&
                        std::fabs(value - current) > 1e-6f) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        apply(value);
                    }
                }
                cy += 28;
            };
            sound_slider(kCompSoundVolume, pick("音量", "Volume"), 0.0f, 1.0f, sound->volume(),
                         [&](float value) { sound->setVolume(value); });
            sound_slider(kCompSoundStartOffset, pick("起始偏移（秒）", "Start Offset (s)"), 0.0f, 600.0f,
                         sound->startOffset(), [&](float value) { sound->setStartOffset(value); });
            sound_slider(kCompSoundStartDelay, pick("启动延迟（秒）", "Start Delay (s)"), 0.0f, 60.0f,
                         sound->startDelay(), [&](float value) { sound->setStartDelay(value); });
            sound_slider(kCompSoundPitch, pick("频率倍率", "Pitch"), 0.25f, 4.0f, sound->pitch(),
                         [&](float value) { sound->setPitch(value); });
            if (sound->playbackMode() == core::SoundPlaybackMode::Range) {
                sound_slider(kCompSoundMinDistance, pick("衰减起点（米）", "Range Start (m)"), 0.0f, 200.0f,
                             sound->minDistance(), [&](float value) { sound->setMinDistance(value); });
                sound_slider(kCompSoundMaxDistance, pick("最大距离（米）", "Max Distance (m)"), 1.0f, 1000.0f,
                             sound->maxDistance(), [&](float value) { sound->setMaxDistance(value); });
                sound_slider(kCompSoundAttenuation, pick("衰减指数", "Attenuation"), 0.1f, 8.0f,
                             sound->attenuationExponent(),
                             [&](float value) { sound->setAttenuationExponent(value); });
            }
            if (visible(cy, 18)) {
                bool auto_play = sound->autoPlay();
                if (ui.checkbox(id_base + kCompSoundAutoPlay, row_x, cy, row_w,
                                pick("进入游玩/调试时自动播放", "Auto-play on Run"), &auto_play)) {
                    ctx_.history.pushUndo(Str::UndoClassComponentParam);
                    sound->setAutoPlay(auto_play);
                }
            }
            cy += 22;
            if (visible(cy, 18)) {
                bool loop = sound->loop();
                if (ui.checkbox(id_base + kCompSoundLoop, row_x, cy, row_w,
                                pick("自动播放时循环", "Loop when Auto-played"), &loop)) {
                    ctx_.history.pushUndo(Str::UndoClassComponentParam);
                    sound->setLoop(loop);
                }
            }
            cy += 22;
            if (visible(cy, 18)) {
                ui.text(row_x, cy + 1, pick("仅在游玩和调试模式下发声", "Sounds only in Play and Test modes"),
                        theme::palette().text_faint, 10, false, row_w);
            }
            cy += 20;
        } else if (auto* camera = dynamic_cast<core::CameraComponent*>(comp)) {
            auto camera_slider = [&](int id_offset, const char* label, float lo, float hi, float current,
                                     const std::function<void(float)>& apply) {
                if (visible(cy, 26)) {
                    float value = current;
                    if (ui.slider(id_base + id_offset, row_x, cy, row_w, 26, label, &value, lo, hi) &&
                        std::fabs(value - current) > 1e-6f) {
                        ctx_.history.pushUndo(Str::UndoClassComponentParam);
                        apply(value);
                    }
                }
                cy += 28;
            };
            camera_slider(kCompCameraFov, pick("视场角", "Field of View"), 10.0f, 170.0f, camera->fovDegrees(),
                          [&](float value) { camera->setFovDegrees(value); });
            camera_slider(kCompCameraNear, pick("近裁剪面（米）", "Near Plane (m)"), 0.01f, 5.0f,
                          camera->nearPlane(), [&](float value) { camera->setNearPlane(value); });
            camera_slider(kCompCameraFar, pick("远裁剪面（米）", "Far Plane (m)"), 10.0f, 5000.0f,
                          camera->farPlane(), [&](float value) { camera->setFarPlane(value); });
            if (visible(cy, 18)) {
                ui.text(row_x, cy + 1, pick("观察方向：组件局部 +Z", "View direction: local +Z"),
                        theme::palette().text_faint, 10, false, row_w);
            }
            cy += 20;
            if (visible(cy, 18)) {
                ui.text(row_x, cy + 1, pick("拖动图标移动 · 方向移动手柄调朝向",
                                             "Drag icon to move · move handles to aim"),
                        theme::palette().text_faint, 10, false, row_w);
            }
            cy += 18;
            if (visible(cy, 18)) {
                ui.text(row_x, cy + 1, pick("右侧方块调整视场角", "Right square changes FOV"),
                        theme::palette().text_faint, 10, false, row_w);
            }
            cy += 20;
        } else if (auto* collider = dynamic_cast<core::ColliderComponent*>(comp)) {
            const auto* default_collider = dynamic_cast<const core::ColliderComponent*>(default_comp);
            const core::ColliderShape& shape = collider->ensureShape(actor->scale());
            char info[224];
            std::snprintf(info, sizeof(info), "%s  LOD%d  parts %d  verts %d  layer %u  mask 0x%08X",
                          core::colliderShapeName(collider->shapeKind()), collider->generatedLod(),
                          static_cast<int>(shape.parts.size()), shape.totalVertexCount(), collider->layer(),
                          collider->mask());
            if (visible(cy, 18)) {
                ui.text(row_x, cy + 1, info, theme::palette().text_dim, 10, false, row_w);
            }
            cy += 22;
            if (visible(cy, 18)) {
                bool trigger = collider->trigger();
                if (ui.checkbox(id_base + kCompTrigger, row_x, cy, row_w, tr(Str::ColliderTrigger), &trigger)) {
                    ctx_.history.pushUndo(Str::UndoClassComponentParam);
                    collider->setTrigger(trigger);
                }
                const bool trigger_differs = default_collider && trigger != default_collider->trigger();
                const bool default_trigger = default_collider ? default_collider->trigger() : false;
                drawRevertArrow(id_base + kCompRevertTrigger, cy, trigger_differs,
                                [&, collider, default_trigger]() { collider->setTrigger(default_trigger); });
            }
            cy += 22;
            auto slider_row = [&](int id_offset, int revert_id, const char* label, float lo, float hi,
                                  float current, const std::function<void(float)>& apply,
                                  bool has_default, float default_value,
                                  const std::function<void(float)>& reset_default) {
                if (visible(cy, 26)) {
                    float value = current;
                    if (ui.slider(id_base + id_offset, row_x, cy, row_w, 26, label, &value, lo, hi) &&
                        std::fabs(value - current) > 1e-6f) {
                        apply(value);
                    }
                    const bool differs = has_default && std::fabs(current - default_value) > 1e-3f;
                    drawRevertArrow(id_base + revert_id, cy + 4, differs, [&]() { reset_default(default_value); });
                }
                cy += 28;
            };
            const bool has_default = default_collider != nullptr;
            const float default_density = has_default ? default_collider->density() : 0.0f;
            const float default_friction_static = has_default ? default_collider->frictionStatic() : 0.0f;
            const float default_friction_dynamic = has_default ? default_collider->frictionDynamic() : 0.0f;
            const float default_restitution = has_default ? default_collider->restitution() : 0.0f;
            slider_row(kCompDensity, kCompRevertDensity, tr(Str::ColliderDensity), 0.0f, 5000.0f,
                       collider->density(), [&](float value) { collider->setDensity(value); }, has_default,
                       default_density, [&](float value) { collider->setDensity(value); });
            slider_row(kCompFrictionStatic, kCompRevertFrictionStatic, tr(Str::ColliderFrictionStatic), 0.0f, 1.5f,
                       collider->frictionStatic(), [&](float value) { collider->setFrictionStatic(value); },
                       has_default, default_friction_static,
                       [&](float value) { collider->setFrictionStatic(value); });
            slider_row(kCompFrictionDynamic, kCompRevertFrictionDynamic, tr(Str::ColliderFrictionDynamic), 0.0f, 1.5f,
                       collider->frictionDynamic(), [&](float value) { collider->setFrictionDynamic(value); },
                       has_default, default_friction_dynamic,
                       [&](float value) { collider->setFrictionDynamic(value); });
            slider_row(kCompRestitution, kCompRevertRestitution, tr(Str::ColliderRestitution), 0.0f, 1.0f,
                       collider->restitution(), [&](float value) { collider->setRestitution(value); }, has_default,
                       default_restitution, [&](float value) { collider->setRestitution(value); });
        } else if (visible(cy, 18)) {
            ui.text(row_x, cy + 1, type_text.c_str(), theme::palette().text_faint, 10, false, row_w);
            cy += 20;
        }
        cy += 4;

        for (core::Component* child : comp->children()) drawComp(child, depth + 1);
    };

    for (const std::shared_ptr<core::Component>& component : actor->components()) {
        if (!component || component->parent() != nullptr) continue;
        drawComp(component.get(), 0);
    }
    for (const std::shared_ptr<core::Component>& component : actor->components()) {
        if (!component || visited.count(component.get())) continue;
        drawComp(component.get(), 0);
    }
}

void ParamPanel::drawSelf(core::Ui& ui) {
    // 与物体/地形/行政区面板平级：绘制在左侧停靠面板内容区（背景与页签由 LeftDockPanel 提供）。
    const int x = ctx_.layout.left_panel_.x;
    const int y = ctx_.layout.left_panel_.y;
    const int w = ctx_.layout.left_panel_.w;
    const int h = ctx_.layout.left_panel_.h;
    if (w <= 0 || h <= 0) {
        hideObjectWidgets();
        hideRegionWidgets();
        light_panel_->visible = false;
        empty_hint_->visible = false;
        return;
    }

    const int cx = x + 14;
    const int cw = w - 28;
    const int content_top = ctx_.dock.docker_content_y_;
    const int panel_bottom = y + h - 8;

    core::Actor* obj = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
    const bool light_ctx = ctx_.selection.sun_selected_ || ctx_.selection.sky_selected_ || ctx_.selection.selected_light_ >= 0 ||
                           ctx_.tool.object_category_ == ObjectCategory::Light;
    Mode mode = Mode::Empty;
    if (ctx_.tool.tool_ == ToolMode::Region && ctx_.tool.active_region_id_ != 0) mode = Mode::Region;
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
    const int scroll_key = ctx_.selection.selected_object_id_ ^ 0x5f3a;
    if (scroll_key != scroll_key_) {
        scroll_key_ = scroll_key;
        scroll_ = 0.0f;
    }
    if (component_state_actor_id_ != ctx_.selection.selected_object_id_ && !ctx_.ui.popupOpen()) {
        component_state_actor_id_ = ctx_.selection.selected_object_id_;
        component_states_.clear();
    }
    scroll_ = core::UiScroll::update(ctx_.input, x, scroll_top, w, viewport_h, scroll_,
                                     static_cast<float>(content_height_), static_cast<float>(viewport_h), 48.0f);
    int cy = scroll_top - static_cast<int>(scroll_);
    auto label = [&](int lx, int ly, const char* text) {
        if (ly >= scroll_top && ly + 16 <= panel_bottom) ui.text(lx, ly, text, theme::palette().text_dim, 11);
    };

    const core::StaticMeshComponent* mesh_component = obj->getComponent<core::StaticMeshComponent>();
    const int mesh_kind = mesh_component ? static_cast<int>(mesh_component->mesh()) : 0;
    const core::Component* root_component = obj->rootComponent();
    const char* selected_kind_label = primitiveLabel(mesh_kind);
    if (dynamic_cast<const core::SkeletalMeshComponent*>(root_component) != nullptr) {
        selected_kind_label = pick("骨骼网格体", "Skeletal Mesh");
    } else if (dynamic_cast<const core::ColliderComponent*>(root_component) != nullptr &&
        dynamic_cast<const core::StaticMeshComponent*>(root_component) == nullptr) {
        selected_kind_label = tr(Str::PrimitiveCollisionVolume);
    } else if (dynamic_cast<const core::SoundSourceComponent*>(root_component) != nullptr &&
               dynamic_cast<const core::StaticMeshComponent*>(root_component) == nullptr) {
        selected_kind_label = pick("音源", "Sound Source");
    } else if (dynamic_cast<const core::PlayerActor*>(obj) != nullptr) {
        selected_kind_label = pick("主角", "Player");
    } else if (dynamic_cast<const core::CameraActor*>(obj) != nullptr) {
        selected_kind_label = pick("相机", "Camera");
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
        const core::Vec3d rotation = core::axisRotationFromInternalDegrees(axis_mode, obj->rotationDegrees());
        rot_deg_[0] = static_cast<float>(rotation.x);
        rot_deg_[1] = static_cast<float>(rotation.y);
        rot_deg_[2] = static_cast<float>(rotation.z);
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

    class_editor_btn_->visible = true;
    class_editor_btn_->setBounds(cx, cy, cw, 24);
    class_editor_btn_->setLabel(tr(Str::ButtonClassEditor));
    cy += 32;

    // ---- 按对象所属类的组件层级递归展开各组件参数（替代旧颜色/碰撞体/材质重复参数块） ----
    refreshClassDefaults(obj);
    drawComponentTree(ui, obj, cx, cy, cw, scroll_top, panel_bottom);

    // ---- 物理开关与物理参数子面板（Actor 级物理；碰撞体自身参数已在组件树中） ----
    bool has_collider = false;
    for (const std::shared_ptr<core::Component>& component : obj->components()) {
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

    delete_btn_->visible = true;
    delete_btn_->setBounds(cx, cy, cw, 24);
    delete_btn_->setLabel(tr(Str::ButtonDeleteObject));
    cy += 30;
    finishScroll(ui, cy, scroll_top, panel_bottom);
}

}  // namespace editor
}  // namespace cec
