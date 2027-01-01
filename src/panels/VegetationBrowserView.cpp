#include "panels/VegetationBrowserView.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

#include "app/EditorFormat.h"
#include "editor/DockState.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorPorts.h"
#include "editor/EditorStatus.h"
#include "editor/MeshService.h"
#include "editor/ToolState.h"
#include "i18n/I18n.h"
#include "panels/EditorSectionShared.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_vegetation_browser {

template <typename T, typename... Args>
T* addHiddenNode(core::UiNode& owner, Args&&... args) {
    auto node = std::make_unique<T>(std::forward<Args>(args)...);
    T* raw = node.get();
    raw->visible = false;
    owner.addChild(std::move(node));
    return raw;
}

float readParam(const core::VegetationType& type, int kind) {
    switch (kind) {
        case 0: return type.display_distance;
        case 1: return type.density;
        case 2: return type.min_scale;
        case 3: return type.max_scale;
        case 4: return type.animation_speed;
        case 5: return type.wind_strength;
        case 6: return type.animation_trigger_distance;
        case 7: return type.sparse_distance;
        default: return 0.0f;
    }
}

void writeParam(core::VegetationType& type, int kind, float value) {
    switch (kind) {
        case 0: type.display_distance = value; break;
        case 1: type.density = value; break;
        case 2: type.min_scale = value; break;
        case 3: type.max_scale = value; break;
        case 4: type.animation_speed = value; break;
        case 5: type.wind_strength = value; break;
        case 6: type.animation_trigger_distance = value; break;
        case 7: type.sparse_distance = value; break;
        default: break;
    }
}

float paramMin(int kind) {
    switch (kind) {
        case 0: return 10.0f;
        case 1: return 0.05f;
        case 2: return 0.2f;
        case 3: return 0.2f;
        case 4: return 0.1f;
        case 5: return 0.0f;
        case 6: return 5.0f;
        case 7: return 0.0f;
        default: return 0.0f;
    }
}

float paramMax(int kind) {
    switch (kind) {
        case 0: return 500.0f;
        case 1: return 8.0f;
        case 2: return 4.0f;
        case 3: return 5.0f;
        case 4: return 3.0f;
        case 5: return 1.0f;
        case 6: return 200.0f;
        case 7: return 400.0f;
        default: return 1.0f;
    }
}

const char* paramLabel(int kind) {
    switch (kind) {
        case 0: return pick("完整显示距离", "Full-density distance");
        case 1: return pick("铺设密度", "Density");
        case 2: return pick("最小缩放", "Min scale");
        case 3: return pick("最大缩放", "Max scale");
        case 4: return pick("动画速度", "Animation speed");
        case 5: return pick("风力", "Wind strength");
        case 6: return pick("触发距离", "Trigger distance");
        case 7: return pick("稀疏过渡距离", "Sparse transition");
        default: return "";
    }
}

const char* paramSuffix(int kind) {
    switch (kind) {
        case 0: return " m";
        case 1: return pick(" /m²", " /m²");
        case 2: return "x";
        case 3: return "x";
        case 4: return "x";
        case 5: return "";
        case 6: return " m";
        case 7: return " m";
        default: return "";
    }
}

core::VegetationAnimationTrigger triggerFromIndex(int index) {
    if (index == 0) return core::VegetationAnimationTrigger::Always;
    if (index == 1) return core::VegetationAnimationTrigger::Proximity;
    return core::VegetationAnimationTrigger::Gust;
}

int triggerToIndex(core::VegetationAnimationTrigger trigger) {
    if (trigger == core::VegetationAnimationTrigger::Always) return 0;
    if (trigger == core::VegetationAnimationTrigger::Proximity) return 1;
    return 2;
}

}  // namespace detail_vegetation_browser
using namespace detail_vegetation_browser;

VegetationBrowserView::VegetationBrowserView(EditorLeftSectionContext ctx) : ctx_(ctx) {
    scroll_view_ =
        static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(36.0f);
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int vx, int vy, int vw, int vh, float scroll) { drawContent(ui, vx, vy, vw, vh, scroll); });
    core::UiNode& owner = *scroll_view_;

    type_header_ = addHiddenNode<core::UiHeader>(owner, "");
    for (int i = 0; i < core::kMaxVegetationTypes; ++i) {
        type_rows_[i] = addHiddenNode<core::UiListRow>(owner, "");
        type_rows_[i]->setOnClick([this, i]() { selectType(i, true); });
    }
    new_type_button_ = addHiddenNode<core::UiButton>(owner, "");
    new_type_button_->setOnClick([this]() { createType(); });
    delete_type_button_ = addHiddenNode<core::UiButton>(owner, "");
    delete_type_button_->setOnClick([this]() { requestDeleteType(); });

    name_label_ = addHiddenNode<core::UiLabel>(owner, "", 11);
    name_field_ = addHiddenNode<core::UiTextField>(owner, &name_edit_);
    name_field_->setOnChange([this](const std::string& value) {
        core::VegetationType* type = selectedType();
        if (!type) return;
        const std::string trimmed = trimName(value);
        if (trimmed.empty() || type->name == trimmed) return;
        type->name = trimmed;
        name_synced_ = trimmed;
        ctx_.document.world_.vegetation().markDirty();
    });

    paint_button_ = addHiddenNode<core::UiButton>(owner, "");
    paint_button_->setOnClick([this]() {
        core::VegetationType* type = selectedType();
        if (!type) return;
        if (type->meshes.empty()) {
            ctx_.status.setStatusTransient(
                pick("请先为当前植被类型添加网格体。", "Add a mesh to this vegetation type first."), 3.5f);
            return;
        }
        if (ctx_.tool.vegetation_paint_ && !ctx_.tool.vegetation_erase_) {
            ctx_.tool.vegetation_paint_ = false;
            ctx_.tool.stroke_active_ = false;
            return;
        }
        ctx_.tool.vegetation_paint_ = true;
        ctx_.tool.vegetation_erase_ = false;
        ctx_.tool.stroke_active_ = false;
        ctx_.tool.sculpt_mode_ = core::SculptMode::None;
        ctx_.tool.terrain_material_paint_ = false;
        ctx_.tool.terrain_material_erase_ = false;
    });
    erase_button_ = addHiddenNode<core::UiButton>(owner, "");
    erase_button_->setOnClick([this]() {
        core::VegetationType* type = selectedType();
        if (!type) return;
        if (ctx_.tool.vegetation_paint_ && ctx_.tool.vegetation_erase_) {
            ctx_.tool.vegetation_paint_ = false;
            ctx_.tool.vegetation_erase_ = false;
            ctx_.tool.stroke_active_ = false;
            return;
        }
        ctx_.tool.vegetation_paint_ = true;
        ctx_.tool.vegetation_erase_ = true;
        ctx_.tool.stroke_active_ = false;
        ctx_.tool.sculpt_mode_ = core::SculptMode::None;
        ctx_.tool.terrain_material_paint_ = false;
        ctx_.tool.terrain_material_erase_ = false;
    });
    radius_slider_ = addHiddenNode<core::UiSlider>(owner, &ctx_.tool.brush_radius_, 3.0f, 90.0f);
    brush_hint_ = addHiddenNode<core::UiLabel>(owner, "", 11);

    mesh_header_ = addHiddenNode<core::UiHeader>(owner, "");
    mesh_label_ = addHiddenNode<core::UiLabel>(owner, "", 11);
    mesh_dropdown_ = addHiddenNode<core::UiDropdown>(owner, &mesh_choice_);
    for (int i = 0; i < core::kMaxVegetationMeshesPerType; ++i) {
        mesh_rows_[i] = addHiddenNode<core::UiListRow>(owner, "");
        mesh_remove_buttons_[i] = addHiddenNode<core::UiButton>(owner, "");
        mesh_remove_buttons_[i]->setOnClick([this, i]() { removeMesh(i); });
    }
    mesh_empty_hint_ = addHiddenNode<core::UiLabel>(owner, "", 11);

    params_header_ = addHiddenNode<core::UiHeader>(owner, "");
    params_hint_ = addHiddenNode<core::UiLabel>(owner, "", 11);
    for (int i = 0; i < ParamCount; ++i) {
        param_sliders_[i] = addHiddenNode<core::UiSlider>(owner, &param_values_[i], paramMin(i), paramMax(i));
        param_sliders_[i]->setLabel(paramLabel(i));
        param_sliders_[i]->setSuffix(paramSuffix(i));
        if (i == Density) param_sliders_[i]->setLogScale(true);
        param_sliders_[i]->setOnChange([this, i](float value) { applyParam(i, value); });
    }
    align_checkbox_ = addHiddenNode<core::UiCheckbox>(owner, "", true);
    align_checkbox_->setOnChange([this](bool value) {
        core::VegetationType* type = selectedType();
        if (!type || type->align_to_ground == value) return;
        pushTypeUndo(Str::UndoVegetationType);
        type = selectedType();
        if (!type) return;
        type->align_to_ground = value;
        ctx_.document.world_.vegetation().markDirty();
    });
    shadow_checkbox_ = addHiddenNode<core::UiCheckbox>(owner, "", true);
    shadow_checkbox_->setOnChange([this](bool value) {
        core::VegetationType* type = selectedType();
        if (!type || type->cast_shadow == value) return;
        pushTypeUndo(Str::UndoVegetationType);
        type = selectedType();
        if (!type) return;
        type->cast_shadow = value;
        ctx_.document.world_.vegetation().markDirty();
    });
    collision_checkbox_ = addHiddenNode<core::UiCheckbox>(owner, "", false);
    collision_checkbox_->setOnChange([this](bool value) {
        core::VegetationType* type = selectedType();
        if (!type || type->use_mesh_collision == value) return;
        pushTypeUndo(Str::UndoVegetationType);
        type = selectedType();
        if (!type) return;
        type->use_mesh_collision = value;
        ctx_.document.world_.vegetation().markDirty();
    });
    collision_hint_ = addHiddenNode<core::UiLabel>(owner, "", 11);

    animation_header_ = addHiddenNode<core::UiHeader>(owner, "");
    animation_checkbox_ = addHiddenNode<core::UiCheckbox>(owner, "", false);
    animation_checkbox_->setOnChange([this](bool value) {
        core::VegetationType* type = selectedType();
        if (!type || type->animation_enabled == value) return;
        pushTypeUndo(Str::UndoVegetationType);
        type = selectedType();
        if (!type) return;
        type->animation_enabled = value;
        ctx_.document.world_.vegetation().markDirty();
    });
    animation_label_ = addHiddenNode<core::UiLabel>(owner, "", 11);
    animation_dropdown_ = addHiddenNode<core::UiDropdown>(owner, &animation_choice_);
    trigger_label_ = addHiddenNode<core::UiLabel>(owner, "", 11);
    trigger_dropdown_ = addHiddenNode<core::UiDropdown>(owner, &trigger_choice_);
    animation_speed_slider_ = param_sliders_[AnimSpeed];
    wind_slider_ = param_sliders_[WindStrength];
    trigger_distance_slider_ = param_sliders_[TriggerDistance];
    animation_hint_ = addHiddenNode<core::UiLabel>(owner, "", 11);
    footer_hint_ = addHiddenNode<core::UiLabel>(owner, "", 11);
}

void VegetationBrowserView::refreshAssetChoices() {
    const std::string root = ctx_.document.world_.asset_root;
    const unsigned long long revision = ctx_.meshes.revision();
    if (asset_choices_loaded_ && seen_asset_revision_ == revision && seen_asset_root_ == root) return;
    asset_choices_loaded_ = true;
    seen_asset_revision_ = revision;
    seen_asset_root_ = root;
    asset_choices_.clear();
    for (int i = 0; i < core::vegetationBuiltinMeshCount(); ++i) {
        const core::VegetationBuiltinMesh& builtin = core::vegetationBuiltinMesh(i);
        AssetChoice choice;
        choice.id = builtin.id;
        choice.label = std::string(pick("内置植被", "Built-in")) + " · " + pick(builtin.name_zh, builtin.name_en);
        choice.builtin = true;
        asset_choices_.push_back(std::move(choice));
    }
    for (const MeshAssetEntry& mesh : ctx_.meshes.listMeshes()) {
        AssetChoice choice;
        choice.id = mesh.relative_path;
        choice.label = std::string(pick("项目网格", "Project mesh")) + " · " + mesh.display_name;
        asset_choices_.push_back(std::move(choice));
    }
    for (const SkeletalMeshAssetEntry& mesh : ctx_.meshes.listSkeletalMeshes()) {
        AssetChoice choice;
        choice.id = mesh.relative_path;
        choice.label = std::string(pick("骨骼网格", "Skeletal mesh")) + " · " + mesh.display_name;
        choice.skeletal = true;
        asset_choices_.push_back(std::move(choice));
    }
    mesh_choice_labels_.clear();
    mesh_choice_ptrs_.clear();
    for (const AssetChoice& choice : asset_choices_) mesh_choice_labels_.push_back(choice.label);
    for (const std::string& label : mesh_choice_labels_) mesh_choice_ptrs_.push_back(label.c_str());
    mesh_dropdown_->setRawItems(mesh_choice_ptrs_.data(), static_cast<int>(mesh_choice_ptrs_.size()));
    if (mesh_choice_ < -1 || mesh_choice_ >= static_cast<int>(asset_choices_.size())) mesh_choice_ = -1;

    animation_choices_.clear();
    AnimationChoice none;
    none.label = pick("无", "None");
    animation_choices_.push_back(std::move(none));
    for (const AnimationAssetEntry& animation : ctx_.meshes.listAnimations()) {
        AnimationChoice choice;
        choice.id = animation.relative_path;
        choice.label = std::string(pick("骨骼动作", "Animation")) + " · " + animation.display_name;
        animation_choices_.push_back(std::move(choice));
    }
    animation_choice_labels_.clear();
    animation_choice_ptrs_.clear();
    for (const AnimationChoice& choice : animation_choices_) animation_choice_labels_.push_back(choice.label);
    for (const std::string& label : animation_choice_labels_) animation_choice_ptrs_.push_back(label.c_str());
    animation_dropdown_->setRawItems(animation_choice_ptrs_.data(),
                                     static_cast<int>(animation_choice_ptrs_.size()));
    if (animation_choice_ < 0 || animation_choice_ >= static_cast<int>(animation_choices_.size())) {
        animation_choice_ = 0;
    }
}

void VegetationBrowserView::refreshTriggerChoices() {
    const std::string language_id = languageCode(language());
    if (language_id == seen_trigger_language_ && trigger_choice_ptrs_.size() == 3) return;
    seen_trigger_language_ = language_id;
    trigger_choice_labels_ = {pick("始终播放", "Always"), pick("靠近观察者时触发", "When near camera"),
                              pick("阵风达到阈值时触发", "On wind gust")};
    trigger_choice_ptrs_.clear();
    for (const std::string& label : trigger_choice_labels_) trigger_choice_ptrs_.push_back(label.c_str());
    trigger_dropdown_->setRawItems(trigger_choice_ptrs_.data(), static_cast<int>(trigger_choice_ptrs_.size()));
}

core::VegetationType* VegetationBrowserView::selectedType() {
    return ctx_.document.world_.vegetation().findType(ctx_.tool.vegetation_type_id_);
}

std::string VegetationBrowserView::meshDisplayName(const std::string& id) const {
    if (const core::VegetationBuiltinMesh* builtin = core::findVegetationBuiltinMesh(id)) {
        return pick(builtin->name_zh, builtin->name_en);
    }
    for (const AssetChoice& choice : asset_choices_) {
        if (choice.id == id) return choice.label;
    }
    return id;
}

void VegetationBrowserView::pushTypeUndo(Str label) {
    ctx_.history.pushUndo(label);
}

void VegetationBrowserView::selectType(int index, bool start_paint) {
    core::VegetationType* type = ctx_.document.world_.vegetation().findTypeByIndex(index);
    if (!type) return;
    ctx_.ui.cancelEditing();
    mesh_choice_ = -1;
    ctx_.tool.vegetation_type_id_ = type->id;
    ctx_.tool.vegetation_browser_ = true;
    ctx_.tool.stroke_active_ = false;
    if (!start_paint) return;
    if (type->meshes.empty()) {
        ctx_.tool.vegetation_paint_ = false;
        ctx_.tool.vegetation_erase_ = false;
        ctx_.status.setStatusTransient(
            pick("当前植被类型还没有网格体，请先添加网格体。", "This vegetation type has no meshes yet; add one first."),
            3.5f);
        return;
    }
    ctx_.tool.vegetation_paint_ = true;
    ctx_.tool.vegetation_erase_ = false;
    ctx_.tool.sculpt_mode_ = core::SculptMode::None;
    ctx_.tool.terrain_material_paint_ = false;
    ctx_.tool.terrain_material_erase_ = false;
}

void VegetationBrowserView::createType() {
    core::VegetationSystem& vegetation = ctx_.document.world_.vegetation();
    if (static_cast<int>(vegetation.types().size()) >= core::kMaxVegetationTypes) {
        ctx_.status.setStatusTransient(
            pick("植被类型已达到上限。", "The maximum number of vegetation types has been reached."), 3.5f);
        return;
    }
    ctx_.ui.cancelEditing();
    mesh_choice_ = -1;
    pushTypeUndo(Str::UndoVegetationType);
    const std::string base = pick("新植被", "New Vegetation");
    const int id = vegetation.addType(vegetation.makeUniqueName(base), "builtin:veg_grass_tuft", false);
    if (id == 0) return;
    ctx_.tool.vegetation_type_id_ = id;
    ctx_.tool.vegetation_browser_ = true;
    ctx_.tool.vegetation_paint_ = true;
    ctx_.tool.vegetation_erase_ = false;
    ctx_.tool.sculpt_mode_ = core::SculptMode::None;
    ctx_.tool.terrain_material_paint_ = false;
    ctx_.tool.terrain_material_erase_ = false;
    ctx_.tool.stroke_active_ = false;
    ctx_.status.setStatusTransient(
        std::string(pick("已新建植被类型：", "Vegetation type created: ")) + vegetation.findType(id)->name, 3.0f);
}

void VegetationBrowserView::requestDeleteType() {
    core::VegetationType* type = selectedType();
    if (!type) return;
    const int id = type->id;
    const std::string name = type->name;
    const int painted = ctx_.document.world_.vegetation().paintedCellCount(id);
    ConfirmRequest request;
    request.message =
        std::string(pick("确定删除植被类型 ", "Delete vegetation type ")) + name + pick(" 吗？", "? ") +
        std::to_string(painted) +
        pick(" 个已铺设格子的植被会一并移除，可通过撤销恢复。", " painted cells will be removed; this can be undone.");
    request.on_confirm = [this, id, name](bool) {
        core::VegetationSystem& vegetation = ctx_.document.world_.vegetation();
        if (!vegetation.findType(id)) return;
        pushTypeUndo(Str::UndoVegetationType);
        if (!vegetation.removeType(id)) return;
        if (ctx_.tool.vegetation_type_id_ == id) {
            ctx_.tool.vegetation_type_id_ = vegetation.types().empty() ? 0 : vegetation.types().front().id;
            ctx_.tool.vegetation_paint_ = false;
            ctx_.tool.vegetation_erase_ = false;
            ctx_.tool.stroke_active_ = false;
        }
        ctx_.status.setStatusTransient(
            std::string(pick("已删除植被类型：", "Vegetation type deleted: ")) + name, 3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

void VegetationBrowserView::addMeshFromChoice(int choice) {
    mesh_choice_ = -1;
    core::VegetationType* type = selectedType();
    if (!type || choice < 0 || choice >= static_cast<int>(asset_choices_.size())) return;
    core::VegetationSystem& vegetation = ctx_.document.world_.vegetation();
    if (static_cast<int>(type->meshes.size()) >= core::kMaxVegetationMeshesPerType) {
        ctx_.status.setStatusTransient(
            pick("当前植被类型的网格体数量已达到上限。", "This vegetation type already has the maximum number of meshes."),
            3.5f);
        return;
    }
    const AssetChoice& asset = asset_choices_[static_cast<size_t>(choice)];
    for (const core::VegetationMeshEntry& mesh : type->meshes) {
        if (mesh.mesh_asset_id == asset.id && mesh.skeletal == asset.skeletal) {
            ctx_.status.setStatusTransient(
                pick("该网格体已在当前植被类型中。", "That mesh is already used by this vegetation type."), 3.0f);
            return;
        }
    }
    pushTypeUndo(Str::UndoVegetationType);
    type = selectedType();
    if (!type) return;
    core::VegetationMeshEntry entry;
    entry.mesh_asset_id = asset.id;
    entry.skeletal = asset.skeletal;
    type->meshes.push_back(std::move(entry));
    vegetation.markDirty();
    ctx_.status.setStatusTransient(
        std::string(pick("已添加网格体变体：", "Mesh variant added: ")) + asset.label, 3.0f);
}

void VegetationBrowserView::removeMesh(int index) {
    core::VegetationType* type = selectedType();
    if (!type || index < 0 || index >= static_cast<int>(type->meshes.size())) return;
    pushTypeUndo(Str::UndoVegetationType);
    type = selectedType();
    if (!type || index >= static_cast<int>(type->meshes.size())) return;
    const std::string name = meshDisplayName(type->meshes[static_cast<size_t>(index)].mesh_asset_id);
    type->meshes.erase(type->meshes.begin() + index);
    ctx_.document.world_.vegetation().markDirty();
    if (type->meshes.empty()) {
        ctx_.tool.vegetation_paint_ = false;
        ctx_.tool.vegetation_erase_ = false;
        ctx_.tool.stroke_active_ = false;
    }
    ctx_.status.setStatusTransient(
        std::string(pick("已移除网格体变体：", "Mesh variant removed: ")) + name, 3.0f);
}

void VegetationBrowserView::applyParam(int kind, float value) {
    core::VegetationType* type = selectedType();
    if (!type || kind < 0 || kind >= ParamCount) return;
    const float clamped = std::clamp(value, paramMin(kind), paramMax(kind));
    const float current = readParam(*type, kind);
    if (std::fabs(current - clamped) <= 1e-5f) {
        param_values_[kind] = current;
        return;
    }
    if (!param_dragging_) {
        pushTypeUndo(Str::UndoVegetationType);
        param_dragging_ = true;
    }
    type = selectedType();
    if (!type) return;
    writeParam(*type, kind, clamped);
    if (kind == MinScale && type->max_scale < clamped) {
        type->max_scale = clamped;
        param_values_[MaxScale] = clamped;
        param_synced_[MaxScale] = clamped;
    } else if (kind == MaxScale && type->min_scale > clamped) {
        type->min_scale = clamped;
        param_values_[MinScale] = clamped;
        param_synced_[MinScale] = clamped;
    }
    param_values_[kind] = clamped;
    param_synced_[kind] = clamped;
    ctx_.document.world_.vegetation().markDirty();
}

void VegetationBrowserView::applyAnimationChoice(int index) {
    core::VegetationType* type = selectedType();
    if (!type || index < 0 || index >= static_cast<int>(animation_choices_.size())) return;
    const std::string id = index == 0 ? std::string() : animation_choices_[static_cast<size_t>(index)].id;
    if (type->animation_asset_id == id && (id.empty() || type->animation_enabled)) {
        animation_choice_ = index;
        animation_synced_choice_ = index;
        animation_sync_type_ = type->id;
        return;
    }
    pushTypeUndo(Str::UndoVegetationType);
    type = selectedType();
    if (!type) return;
    type->animation_asset_id = id;
    type->animation_enabled = !id.empty();
    type->animation_clip = 0;
    animation_sync_type_ = type->id;
    animation_choice_ = index;
    animation_synced_choice_ = index;
    ctx_.document.world_.vegetation().markDirty();
}

void VegetationBrowserView::applyTriggerChoice(int index) {
    core::VegetationType* type = selectedType();
    if (!type || index < 0 || index >= 3) return;
    const core::VegetationAnimationTrigger trigger = triggerFromIndex(index);
    if (type->animation_trigger == trigger) {
        trigger_choice_ = index;
        trigger_synced_choice_ = index;
        animation_sync_type_ = type->id;
        return;
    }
    pushTypeUndo(Str::UndoVegetationType);
    type = selectedType();
    if (!type) return;
    type->animation_trigger = trigger;
    animation_sync_type_ = type->id;
    trigger_choice_ = index;
    trigger_synced_choice_ = index;
    ctx_.document.world_.vegetation().markDirty();
}

void VegetationBrowserView::updateStaticText() {
    new_type_button_->setLabel(pick("+ 新建类型", "+ New Type"));
    delete_type_button_->setLabel(pick("删除类型", "Delete Type"));
    name_label_->setText(pick("类型名称", "Type name"));
    name_label_->setColorOverride(true, theme::palette().text_dim);
    paint_button_->setLabel(pick("植被笔刷", "Vegetation Brush"));
    erase_button_->setLabel(pick("删除笔刷", "Erase Brush"));
    radius_slider_->setLabel(pick("笔刷半径", "Brush radius"));
    radius_slider_->setSuffix(" m");
    mesh_empty_hint_->setText(pick("尚未添加网格体，请从上方选择网格体资产。", "No meshes yet; choose a mesh asset above."));
    mesh_empty_hint_->setColorOverride(true, theme::palette().text_faint);
    align_checkbox_->setLabel(pick("贴地（沿地形法线）", "Align to ground"));
    shadow_checkbox_->setLabel(pick("投射阴影", "Cast shadows"));
    collision_checkbox_->setLabel(pick("应用网格体碰撞体", "Use mesh collision"));
    collision_hint_->setText(pick("仅对设置了默认碰撞体的静态网格体生效。", "Applies to static meshes with default collision."));
    collision_hint_->setColorOverride(true, theme::palette().text_faint);
    animation_checkbox_->setLabel(pick("启用骨骼网格体动作（风吹摇摆）", "Enable skeletal animation (wind sway)"));
    animation_label_->setText(pick("骨骼动作资产", "Animation asset"));
    animation_label_->setColorOverride(true, theme::palette().text_dim);
    trigger_label_->setText(pick("触发条件", "Trigger condition"));
    trigger_label_->setColorOverride(true, theme::palette().text_dim);
    params_hint_->setText(pick("超出后逐渐稀疏，到终点才隐藏", "Thinned gradually beyond full distance"));
    params_hint_->setColorOverride(true, theme::palette().text_faint);
    footer_hint_->setColorOverride(true, theme::palette().text_faint);
}

void VegetationBrowserView::drawSelf(core::Ui& ui) {
    (void)ui;
    if (scroll_view_) scroll_view_->setBounds(x(), y(), width(), height());
}

void VegetationBrowserView::drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h,
                                        float scroll) {
    (void)viewport_h;
    const int cx = viewport_x;
    const int cw = viewport_w;
    int cy = viewport_y - static_cast<int>(scroll);
    if (ctx_.ui.isInputPhase() && !ctx_.input.mouse.left) param_dragging_ = false;

    core::VegetationSystem& vegetation = ctx_.document.world_.vegetation();
    if (vegetation.types().empty()) {
        ctx_.tool.vegetation_type_id_ = 0;
        ctx_.tool.vegetation_paint_ = false;
        ctx_.tool.vegetation_erase_ = false;
    } else if (vegetation.findType(ctx_.tool.vegetation_type_id_) == nullptr) {
        ctx_.tool.vegetation_type_id_ = vegetation.types().front().id;
    }
    core::VegetationType* type = selectedType();
    if (type && type->meshes.empty() && ctx_.tool.vegetation_paint_) {
        ctx_.tool.vegetation_paint_ = false;
        ctx_.tool.vegetation_erase_ = false;
    }
    const bool has_type = type != nullptr;

    refreshAssetChoices();
    refreshTriggerChoices();
    updateStaticText();
    if (mesh_choice_ >= 0) {
        const int pending_choice = mesh_choice_;
        addMeshFromChoice(pending_choice);
        type = selectedType();
    }

    type_header_->visible = true;
    type_header_->setBounds(cx, cy, cw, 0);
    type_header_->setText(formatString("%s (%d/%d)", pick("植被类型", "Vegetation Types"),
                                       static_cast<int>(vegetation.types().size()), core::kMaxVegetationTypes));
    cy += 20;
    for (int i = 0; i < core::kMaxVegetationTypes; ++i) {
        core::UiListRow* row = type_rows_[i];
        if (i < static_cast<int>(vegetation.types().size())) {
            const core::VegetationType& item = vegetation.types()[static_cast<size_t>(i)];
            const std::string label = formatString("%d  %s  ·  %d %s", i + 1, item.name.c_str(),
                                                   static_cast<int>(item.meshes.size()), pick("个网格体", "meshes"));
            row->visible = true;
            row->setBounds(cx, cy, cw, 22);
            row->setLabel(label.c_str());
            row->setActive(item.id == ctx_.tool.vegetation_type_id_);
            cy += 24;
        } else {
            row->visible = false;
        }
    }
    const int button_gap = 4;
    const int half = (cw - button_gap) / 2;
    new_type_button_->visible = true;
    new_type_button_->setBounds(cx, cy, half, 24);
    new_type_button_->setEnabled(static_cast<int>(vegetation.types().size()) < core::kMaxVegetationTypes);
    delete_type_button_->visible = true;
    delete_type_button_->setBounds(cx + half + button_gap, cy, half, 24);
    delete_type_button_->setEnabled(has_type);
    cy += 32;

    name_label_->visible = has_type;
    name_field_->visible = has_type;
    paint_button_->visible = has_type;
    erase_button_->visible = has_type;
    radius_slider_->visible = has_type;
    brush_hint_->visible = has_type;
    mesh_header_->visible = has_type;
    mesh_label_->visible = has_type;
    mesh_empty_hint_->visible = has_type;
    params_header_->visible = has_type;
    params_hint_->visible = has_type;
    align_checkbox_->visible = has_type;
    shadow_checkbox_->visible = has_type;
    collision_checkbox_->visible = has_type;
    collision_hint_->visible = has_type && collision_value_;
    animation_header_->visible = has_type;
    animation_checkbox_->visible = has_type;
    footer_hint_->visible = true;
    if (!has_type) {
        mesh_dropdown_->visible = false;
        for (int i = 0; i < core::kMaxVegetationMeshesPerType; ++i) {
            mesh_rows_[i]->visible = false;
            mesh_remove_buttons_[i]->visible = false;
        }
        for (int i = 0; i < ParamCount; ++i) param_sliders_[i]->visible = false;
        params_hint_->visible = false;
    }

    if (has_type) {
        if (type->id != name_type_id_ ||
            (!ctx_.ui.isEditingText() && type->name != name_synced_)) {
            name_type_id_ = type->id;
            name_synced_ = type->name;
            name_edit_ = type->name;
        }
        name_label_->setBounds(cx, cy, cw, 14);
        cy += 16;
        name_field_->setBounds(cx, cy, cw, 20);
        cy += 26;

        paint_button_->setBounds(cx, cy, half, 24);
        paint_button_->setActive(ctx_.tool.vegetation_paint_ && !ctx_.tool.vegetation_erase_);
        paint_button_->setEnabled(!type->meshes.empty());
        erase_button_->setBounds(cx + half + button_gap, cy, half, 24);
        erase_button_->setActive(ctx_.tool.vegetation_paint_ && ctx_.tool.vegetation_erase_);
        cy += 30;

        radius_slider_->setBounds(cx, cy, cw, 30);
        cy += 36;
        if (ctx_.tool.vegetation_paint_) {
            brush_hint_->setText(ctx_.tool.vegetation_erase_
                                     ? pick("删除笔刷：左键拖动移除当前类型 · 右键结束",
                                            "Erase brush: drag to remove this type · right-click to end")
                                     : pick("植被笔刷：左键拖动铺设 · Shift 移除 · 右键结束",
                                            "Vegetation brush: drag to paint · Shift erases · right-click to end"));
            brush_hint_->setColorOverride(true, theme::palette().accent);
        } else {
            brush_hint_->setText(pick("点击植被类型或“植被笔刷”后在视口左键铺设。",
                                      "Select a type or the Vegetation Brush, then paint in the viewport."));
            brush_hint_->setColorOverride(true, theme::palette().text_faint);
        }
        brush_hint_->setBounds(cx, cy, cw, 0);
        cy += 24;

        mesh_header_->setBounds(cx, cy, cw, 0);
        mesh_header_->setText(formatString("%s (%d/%d)", pick("网格体变体", "Mesh Variants"),
                                           static_cast<int>(type->meshes.size()),
                                           core::kMaxVegetationMeshesPerType));
        cy += 18;
        const bool can_add_mesh = type->meshes.size() < static_cast<size_t>(core::kMaxVegetationMeshesPerType);
        mesh_label_->setBounds(cx, cy, cw, 14);
        mesh_label_->setText(can_add_mesh ? pick("添加网格体（内置 / 项目静态 / 骨骼）",
                                                 "Add mesh (built-in / project static / skeletal)")
                                         : pick("网格体变体数量已达上限", "Maximum mesh variants reached"));
        mesh_label_->setColorOverride(true, theme::palette().text_dim);
        cy += 16;
        mesh_dropdown_->visible = can_add_mesh;
        if (can_add_mesh) {
            mesh_dropdown_->setBounds(cx, cy, cw, 24);
            cy += 30;
        } else {
            mesh_choice_ = -1;
        }
        int mesh_row_count = 0;
        for (int i = 0; i < core::kMaxVegetationMeshesPerType; ++i) {
            core::UiListRow* row = mesh_rows_[i];
            core::UiButton* remove = mesh_remove_buttons_[i];
            if (i < static_cast<int>(type->meshes.size())) {
                const core::VegetationMeshEntry& mesh = type->meshes[static_cast<size_t>(i)];
                const std::string label =
                    meshDisplayName(mesh.mesh_asset_id) + (mesh.skeletal ? pick("  ·  骨骼", "  ·  Skeletal")
                                                                          : pick("  ·  静态", "  ·  Static"));
                row->visible = true;
                row->setBounds(cx, cy, cw - 58, 22);
                row->setLabel(label.c_str());
                row->setActive(false);
                remove->visible = true;
                remove->setLabel(pick("移除", "Remove"));
                remove->setBounds(cx + cw - 54, cy, 54, 22);
                cy += 24;
                ++mesh_row_count;
            } else {
                row->visible = false;
                remove->visible = false;
            }
        }
        if (mesh_row_count == 0) {
            mesh_empty_hint_->setBounds(cx, cy, cw, 0);
            cy += 22;
        } else {
            mesh_empty_hint_->visible = false;
        }
        cy += 4;

        if (type->id != param_type_id_) {
            param_type_id_ = type->id;
            param_dragging_ = false;
            for (int k = 0; k < ParamCount; ++k) {
                const float value = readParam(*type, k);
                param_values_[k] = value;
                param_synced_[k] = value;
            }
        } else if (!param_dragging_) {
            for (int k = 0; k < ParamCount; ++k) {
                const float value = readParam(*type, k);
                if (std::fabs(value - param_synced_[k]) > 1e-5f) {
                    param_values_[k] = value;
                    param_synced_[k] = value;
                }
            }
        }

        params_header_->setBounds(cx, cy, cw, 0);
        params_header_->setText(pick("显示与铺设", "Display and Placement"));
        cy += 18;
        static const int kDisplayParams[] = {DisplayDistance, SparseDistance, Density, MinScale, MaxScale};
        for (int k : kDisplayParams) {
            core::UiSlider* slider = param_sliders_[k];
            slider->visible = true;
            slider->setLabel(paramLabel(k));
            slider->setSuffix(paramSuffix(k));
            slider->setBounds(cx, cy, cw, 30);
            cy += 34;
        }
        params_hint_->visible = true;
        params_hint_->setBounds(cx, cy, cw, 0);
        cy += 22;
        align_value_ = type->align_to_ground;
        shadow_value_ = type->cast_shadow;
        collision_value_ = type->use_mesh_collision;
        align_checkbox_->setValue(align_value_);
        align_checkbox_->setBounds(cx, cy, cw, 20);
        cy += 24;
        shadow_checkbox_->setValue(shadow_value_);
        shadow_checkbox_->setBounds(cx, cy, cw, 20);
        cy += 24;
        collision_checkbox_->setValue(collision_value_);
        collision_checkbox_->setBounds(cx, cy, cw, 20);
        cy += 24;
        collision_hint_->visible = collision_value_;
        if (collision_value_) {
            collision_hint_->setBounds(cx, cy, cw, 0);
            cy += 20;
        }
    }

    animation_header_->setBounds(cx, cy, cw, 0);
    animation_header_->setText(pick("骨骼动画（风吹草木）", "Skeletal Animation (Wind Sway)"));
    if (has_type) cy += 18;
    if (has_type) {
        animation_value_ = type->animation_enabled;
        animation_checkbox_->setValue(animation_value_);
        animation_checkbox_->setBounds(cx, cy, cw, 20);
        cy += 24;

        const int max_animation_index = static_cast<int>(animation_choices_.size()) - 1;
        int expected_animation_index = 0;
        for (int i = 1; i <= max_animation_index; ++i) {
            if (animation_choices_[static_cast<size_t>(i)].id == type->animation_asset_id) {
                expected_animation_index = i;
                break;
            }
        }
        const int expected_trigger_index = triggerToIndex(type->animation_trigger);
        if (type->id != animation_sync_type_) {
            animation_choice_ = expected_animation_index;
            animation_synced_choice_ = expected_animation_index;
            trigger_choice_ = expected_trigger_index;
            trigger_synced_choice_ = expected_trigger_index;
            animation_sync_type_ = type->id;
        } else if (!ctx_.ui.popupOpen()) {
            if (animation_choice_ >= 0 && animation_choice_ <= max_animation_index &&
                animation_choice_ != animation_synced_choice_) {
                applyAnimationChoice(animation_choice_);
                type = selectedType();
            } else if (expected_animation_index != animation_synced_choice_) {
                animation_choice_ = expected_animation_index;
                animation_synced_choice_ = expected_animation_index;
            }
            if (trigger_choice_ >= 0 && trigger_choice_ <= 2 && trigger_choice_ != trigger_synced_choice_) {
                applyTriggerChoice(trigger_choice_);
                type = selectedType();
            } else if (expected_trigger_index != trigger_synced_choice_) {
                trigger_choice_ = expected_trigger_index;
                trigger_synced_choice_ = expected_trigger_index;
            }
        }
        if (animation_choice_ < 0 || animation_choice_ > max_animation_index) animation_choice_ = 0;
        if (trigger_choice_ < 0 || trigger_choice_ > 2) trigger_choice_ = 2;

        bool has_skeletal_mesh = false;
        for (const core::VegetationMeshEntry& mesh : type->meshes) {
            if (mesh.skeletal) {
                has_skeletal_mesh = true;
                break;
            }
        }
        if (!type->animation_enabled) {
            animation_label_->visible = false;
            animation_dropdown_->visible = false;
            trigger_label_->visible = false;
            trigger_dropdown_->visible = false;
            param_sliders_[AnimSpeed]->visible = false;
            param_sliders_[WindStrength]->visible = false;
            param_sliders_[TriggerDistance]->visible = false;
            animation_hint_->visible = false;
        } else {
            for (int k = AnimSpeed; k <= TriggerDistance; ++k) {
                param_sliders_[k]->setLabel(paramLabel(k));
                param_sliders_[k]->setSuffix(paramSuffix(k));
            }
            animation_label_->visible = true;
            animation_dropdown_->visible = true;
            animation_label_->setBounds(cx, cy, cw, 14);
            cy += 16;
            animation_dropdown_->setBounds(cx, cy, cw, 24);
            cy += 30;
            trigger_label_->visible = true;
            trigger_dropdown_->visible = true;
            trigger_label_->setBounds(cx, cy, cw, 14);
            cy += 16;
            trigger_dropdown_->setBounds(cx, cy, cw, 24);
            cy += 30;
            if (trigger_choice_ == 2) {
                param_sliders_[WindStrength]->visible = true;
                param_sliders_[WindStrength]->setBounds(cx, cy, cw, 30);
                cy += 34;
                param_sliders_[TriggerDistance]->visible = false;
            } else if (trigger_choice_ == 1) {
                param_sliders_[TriggerDistance]->visible = true;
                param_sliders_[TriggerDistance]->setBounds(cx, cy, cw, 30);
                cy += 34;
                param_sliders_[WindStrength]->visible = false;
            } else {
                param_sliders_[WindStrength]->visible = false;
                param_sliders_[TriggerDistance]->visible = false;
            }
            param_sliders_[AnimSpeed]->visible = true;
            param_sliders_[AnimSpeed]->setBounds(cx, cy, cw, 30);
            cy += 34;
            animation_hint_->visible = true;
            animation_hint_->setBounds(cx, cy, cw, 0);
            if (!has_skeletal_mesh) {
                animation_hint_->setText(pick("请先在网格体变体中添加骨骼网格体。",
                                              "Add a skeletal mesh variant first."));
            } else if (animation_choices_.size() <= 1) {
                animation_hint_->setText(pick("项目中暂无骨骼动作资产，请先导入包含动作的 FBX。",
                                              "No animation assets in the project; import an FBX with animation."));
            } else {
                animation_hint_->setText(
                    pick("风摆触发条件可按类型配置；风力滑条控制阵风触发频率。",
                         "The trigger condition controls when the skeletal mesh plays its action."));
            }
            animation_hint_->setColorOverride(true, theme::palette().text_faint);
            cy += 22;
        }
    } else {
        animation_label_->visible = false;
        animation_dropdown_->visible = false;
        trigger_label_->visible = false;
        trigger_dropdown_->visible = false;
        animation_hint_->visible = false;
    }
    if (!has_type || !type->animation_enabled) {
        param_sliders_[AnimSpeed]->visible = false;
        param_sliders_[WindStrength]->visible = false;
        param_sliders_[TriggerDistance]->visible = false;
    }

    animation_dropdown_->setRawItems(animation_choice_ptrs_.data(),
                                     static_cast<int>(animation_choice_ptrs_.size()));

    cy += 6;
    footer_hint_->setBounds(cx, cy, cw, 0);
    if (has_type) {
        vegetation.rebuildInstancesIfNeeded(ctx_.document.world_.terrain());
        const int cells = vegetation.paintedCellCount(type->id);
        const int instances = vegetation.instanceCountForType(type->id);
        footer_hint_->setText(formatString(
            "%s %d %s · %d %s · %s %.0f-%.0f m", pick("已覆盖", "Covered"), cells, pick("格", "cells"), instances,
            pick("株", "plants"), pick("距离", "Range"), static_cast<double>(type->display_distance),
            static_cast<double>(type->display_distance + type->sparse_distance)));
    } else {
        footer_hint_->setText(pick("点击“+ 新建类型”创建植被类型。", "Click \"+ New Type\" to create a vegetation type."));
    }
    cy += 20;
    if (scroll_view_) scroll_view_->setContentHeight(static_cast<float>(cy + static_cast<int>(scroll) - viewport_y + 8));
}

}  // namespace editor
}  // namespace cec
