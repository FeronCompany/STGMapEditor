#include "editor/EditorHistory.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/SunSkyController.h"
#include "editor/InteractionController.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "diagnostics/Log.h"
#include "workbench/ClassEditorWorkbench.h"

namespace cec {
namespace editor {

EditorHistory::Context::Context(EditorContext& ctx)
    :       document(ctx.document),
      input(ctx.input),
      interaction(ctx.interaction),
      selection(ctx.selection),
      status(ctx.status),
      sun_sky(ctx.sun_sky),
      workbench_runtime(ctx.workbench_runtime),
      workbenches(ctx.workbenches) {}

void EditorHistory::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

namespace detail_history {
constexpr size_t kUndoHistoryLimit = 20;
}  // namespace detail_history
using namespace detail_history;

void EditorHistory::clear() {
    undo_stack_.clear();
    redo_stack_.clear();
}

WorldSnapshot EditorHistory::captureWorldSnapshot(Str label) const {
    WorldSnapshot snapshot;
    const core::World& world = ctx_->document.world_;
    snapshot.heights = world.terrain().heights();
    snapshot.cells = world.regions().cells();
    snapshot.actors = world.cloneActors();
    snapshot.lights = world.lights();
    snapshot.groups = world.groups();
    snapshot.regions = world.regions().regions();
    snapshot.sun = world.sun();
    snapshot.sky = world.sky();
    snapshot.terrain_materials = world.terrainMaterials();
    snapshot.vegetation = world.vegetation();
    snapshot.layout = world.captureLayoutState();
    snapshot.terrain_active = world.terrain().cellActiveMask();
    snapshot.region_edge_mode = world.regions().edgeMode();
    snapshot.tile_ownership = world.tileOwnership();
    snapshot.label = label;
    return snapshot;
}

void EditorHistory::pushSnapshot(HistorySnapshot snapshot) {
    redo_stack_.clear();
    undo_stack_.push_back(std::move(snapshot));
    if (undo_stack_.size() > kUndoHistoryLimit) undo_stack_.erase(undo_stack_.begin());
}

void EditorHistory::pushUndo(Str label) {
    pushSnapshot(captureWorldSnapshot(label));
}

bool EditorHistory::setMeshAsset(core::StaticMeshComponent& mesh, const std::string& relative_path,
                                 std::string* error) {
    WorldSnapshot snapshot = captureWorldSnapshot(Str::UndoClassComponentParam);
    auto& world = ctx_->document.world_;
    if (mesh.meshAssetId() == relative_path) {
        if (!world.reloadMeshAsset(relative_path, error)) return false;
    } else if (!world.setMeshAsset(mesh, relative_path, error)) return false;
    pushSnapshot(std::move(snapshot));
    return true;
}

bool EditorHistory::setSkeletalMeshAsset(core::SkeletalMeshComponent& mesh, const std::string& relative_path,
                                         std::string* error) {
    WorldSnapshot snapshot = captureWorldSnapshot(Str::UndoClassComponentParam);
    auto& world = ctx_->document.world_;
    if (mesh.meshAssetId() == relative_path) {
        if (!world.reloadSkeletalMeshAsset(relative_path, error)) return false;
    } else if (!world.setSkeletalMeshAsset(mesh, relative_path, error)) {
        return false;
    }
    pushSnapshot(std::move(snapshot));
    return true;
}

bool EditorHistory::setAnimationAsset(core::SkeletalMeshComponent& mesh, const std::string& relative_path,
                                      std::string* error) {
    WorldSnapshot snapshot = captureWorldSnapshot(Str::UndoClassComponentParam);
    auto& world = ctx_->document.world_;
    if (mesh.animationAssetId() == relative_path) {
        if (!world.reloadAnimationAsset(relative_path, error)) return false;
    } else if (!world.setAnimationAsset(mesh, relative_path, error)) {
        return false;
    }
    pushSnapshot(std::move(snapshot));
    return true;
}

bool EditorHistory::assignSkeletalMeshAsset(core::Actor& actor, const std::string& relative_path,
                                            std::string* error) {
    WorldSnapshot snapshot = captureWorldSnapshot(Str::UndoClassComponentParam);
    auto& world = ctx_->document.world_;
    core::SkeletalMeshComponent* skeletal = actor.getComponent<core::SkeletalMeshComponent>();
    if (skeletal) {
        if (skeletal->meshAssetId() == relative_path) {
            if (!world.reloadSkeletalMeshAsset(relative_path, error)) return false;
        } else if (!world.setSkeletalMeshAsset(*skeletal, relative_path, error)) {
            return false;
        }
        pushSnapshot(std::move(snapshot));
        return true;
    }
    auto created = std::make_shared<core::SkeletalMeshComponent>();
    if (!world.setSkeletalMeshAsset(*created, relative_path, error)) return false;
    core::Component* old_mesh = nullptr;
    for (const std::shared_ptr<core::Component>& component : actor.components()) {
        auto* static_mesh = component ? dynamic_cast<core::StaticMeshComponent*>(component.get()) : nullptr;
        if (static_mesh) {
            old_mesh = static_mesh;
            break;
        }
    }
    if (old_mesh) {
        created->setName(old_mesh->name());
        created->setLocalOffset(old_mesh->localOffset());
        created->setLocalRotation(old_mesh->localRotation());
        created->setLocalScale(old_mesh->localScale());
        core::StaticMeshComponent* old_static = static_cast<core::StaticMeshComponent*>(
            dynamic_cast<core::StaticMeshComponent*>(old_mesh));
        if (old_static) {
            created->surface = old_static->surface;
            const int slots = std::min(created->materialSlotCount(), old_static->materialSlotCount());
            for (int i = 0; i < slots; ++i) {
                core::MaterialSlot* target = created->materialSlot(i);
                const core::MaterialSlot* source = old_static->materialSlot(i);
                if (target && source) *target = *source;
            }
        }
        core::Component* parent = old_mesh->parent();
        actor.addComponent(created);
        if (parent) actor.attachComponent(created.get(), parent, false);
        const std::vector<core::Component*> children = old_mesh->children();
        for (core::Component* child : children) actor.attachComponent(child, created.get(), false);
        actor.removeComponent(old_mesh);
    } else {
        actor.addComponent(created);
    }
    pushSnapshot(std::move(snapshot));
    return true;
}

void EditorHistory::pushUndoWithSun(Str label, const core::DirectionalLight& sun) {
    WorldSnapshot snapshot = captureWorldSnapshot(label);
    snapshot.sun = sun;
    pushSnapshot(std::move(snapshot));
}

void EditorHistory::pushUndoWithSky(Str label, const core::SkyEffect& sky) {
    WorldSnapshot snapshot = captureWorldSnapshot(label);
    snapshot.sky = sky;
    pushSnapshot(std::move(snapshot));
}

void EditorHistory::pushClassEditorUndo(Str label) {
    ClassEditorWorkbench* wb = ctx_->workbench_runtime.classEditorWorkbench();
    if (!wb) return;
    ClassEditorSnapshot snapshot;
    snapshot.label = label;
    if (!wb->captureClassEditorSnapshot(&snapshot)) return;
    const bool pointer_down = ctx_->input.mouse.left;
    const unsigned long long gesture = pointer_down ? class_undo_gesture_ : 0;
    if (gesture != 0 && !undo_stack_.empty()) {
        const ClassEditorSnapshot* last = std::get_if<ClassEditorSnapshot>(&undo_stack_.back());
        if (last && last->label == label && last->gesture == gesture && last->type_key == snapshot.type_key) {
            return;
        }
    }
    snapshot.gesture = gesture;
    pushSnapshot(std::move(snapshot));
}

bool EditorHistory::restoreWorldSnapshot(const WorldSnapshot& snapshot) {
    core::World& world = ctx_->document.world_;
    const bool layout_changed =
        snapshot.layout.cells_x >= 2 && !(world.captureLayoutState() == snapshot.layout);
    if (layout_changed) {
        if (!world.restoreLayoutState(snapshot.layout)) return false;
        if (!snapshot.terrain_active.empty()) {
            world.terrain().setCellActiveMask(snapshot.terrain_active);
        }
    }
    world.terrain().setHeights(snapshot.heights);
    // 地形材质槽与涂抹权重一并恢复（旧快照无该字段时保留当前值）。
    if (snapshot.terrain_materials.cellCount() == world.terrainMaterials().cellCount()) {
        world.terrainMaterials() = snapshot.terrain_materials;
    }
    const float vegetation_time = world.vegetation().elapsedTime();
    world.vegetation() = snapshot.vegetation;
    world.vegetation().setElapsedTime(vegetation_time);
    world.vegetation().markDirty();
    world.regions().setCells(snapshot.cells);
    if (!snapshot.regions.empty()) world.regions().regions() = snapshot.regions;
    world.regions().setEdgeMode(snapshot.region_edge_mode);
    world.regions().markDirty();
    world.tileOwnership() = snapshot.tile_ownership;
    world.replaceGroups(snapshot.groups);
    world.actors() = snapshot.actors;
    world.lights() = snapshot.lights;
    if (ctx_->selection.selected_object_id_ != 0 &&
        world.findActor(ctx_->selection.selected_object_id_) == nullptr) {
        ctx_->selection.selected_object_id_ = 0;
    }
    if (ctx_->selection.selected_light_ >= static_cast<int>(world.lights().size())) {
        ctx_->selection.selected_light_ = -1;
    }
    ctx_->interaction.light_axes_hidden_ = false;
    world.sun() = snapshot.sun;
    ctx_->sun_sky.syncSunAngles();
    ctx_->sun_sky.sun_last_state_ = world.sun();
    ctx_->sun_sky.sun_change_active_ = false;
    world.sky() = snapshot.sky;
    ctx_->sun_sky.sky_last_state_ = world.sky();
    ctx_->sun_sky.sky_change_active_ = false;
    return true;
}

bool EditorHistory::restoreClassEditorSnapshot(const ClassEditorSnapshot& snapshot) {
    ClassEditorWorkbench* wb = ctx_->workbench_runtime.classEditorWorkbenchForClass(snapshot.type_key);
    if (!wb) return false;
    return wb->restoreClassEditorSnapshot(snapshot);
}

bool EditorHistory::restoreHistorySnapshot(const HistorySnapshot& snapshot) {
    if (const WorldSnapshot* world_snapshot = std::get_if<WorldSnapshot>(&snapshot)) {
        return restoreWorldSnapshot(*world_snapshot);
    }
    if (const ClassEditorSnapshot* class_snapshot = std::get_if<ClassEditorSnapshot>(&snapshot)) {
        return restoreClassEditorSnapshot(*class_snapshot);
    }
    return false;
}

void EditorHistory::undo() {
    if (undo_stack_.empty()) {
        ctx_->status.setStatus(tr(Str::StatusNothingToUndo));
        return;
    }
    HistorySnapshot snapshot = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    Str label = Str::UndoSculpt;
    bool class_snapshot = false;
    if (const WorldSnapshot* ws = std::get_if<WorldSnapshot>(&snapshot)) {
        label = ws->label;
        redo_stack_.push_back(captureWorldSnapshot(label));
    } else if (const ClassEditorSnapshot* cs = std::get_if<ClassEditorSnapshot>(&snapshot)) {
        label = cs->label;
        ClassEditorWorkbench* wb = ctx_->workbench_runtime.classEditorWorkbenchForClass(cs->type_key);
        ClassEditorSnapshot redo;
        redo.label = label;
        if (wb && wb->captureClassEditorSnapshot(&redo)) redo_stack_.push_back(std::move(redo));
        class_snapshot = true;
    }
    if (redo_stack_.size() > kUndoHistoryLimit) redo_stack_.erase(redo_stack_.begin());
    const bool restored_class = restoreHistorySnapshot(snapshot);
    ctx_->status.setStatus(trf(Str::StatusUndone, tr(label)));
    LOG_FILE_INFO("undo {}", tr(label));
    if (restored_class && class_snapshot &&
        ctx_->workbenches.activeWorkbench() != WorkbenchKind::ClassEditor) {
        ctx_->workbench_runtime.persistClassEditorData();
    }
}

void EditorHistory::redo() {
    if (redo_stack_.empty()) {
        ctx_->status.setStatus(tr(Str::StatusNothingToRedo));
        return;
    }
    HistorySnapshot snapshot = std::move(redo_stack_.back());
    redo_stack_.pop_back();
    Str label = Str::UndoSculpt;
    bool class_snapshot = false;
    if (const WorldSnapshot* ws = std::get_if<WorldSnapshot>(&snapshot)) {
        label = ws->label;
        undo_stack_.push_back(captureWorldSnapshot(label));
    } else if (const ClassEditorSnapshot* cs = std::get_if<ClassEditorSnapshot>(&snapshot)) {
        label = cs->label;
        ClassEditorWorkbench* wb = ctx_->workbench_runtime.classEditorWorkbenchForClass(cs->type_key);
        ClassEditorSnapshot undo_snapshot;
        undo_snapshot.label = label;
        if (wb && wb->captureClassEditorSnapshot(&undo_snapshot)) undo_stack_.push_back(std::move(undo_snapshot));
        class_snapshot = true;
    }
    if (undo_stack_.size() > kUndoHistoryLimit) undo_stack_.erase(undo_stack_.begin());
    const bool restored_class = restoreHistorySnapshot(snapshot);
    ctx_->status.setStatus(trf(Str::StatusRedone, tr(label)));
    LOG_FILE_INFO("redo {}", tr(label));
    if (restored_class && class_snapshot &&
        ctx_->workbenches.activeWorkbench() != WorkbenchKind::ClassEditor) {
        ctx_->workbench_runtime.persistClassEditorData();
    }
}

}  // namespace editor
}  // namespace cec
