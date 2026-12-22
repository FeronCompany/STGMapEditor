#include "workbench/WorkbenchHost.h"

#include <string>

#include "diagnostics/Log.h"
#include "editor/DockState.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "i18n/I18n.h"
#include "scene/ActorClasses.h"
#include "workbench/ClassEditorWorkbench.h"
#include "workbench/MainWorkbench.h"
#include "workbench/MaterialEditorWorkbench.h"

namespace cec {
namespace editor {

void WorkbenchHost::registerWorkbenches(MainWorkbench* main_workbench, ClassEditorWorkbench* class_editor_workbench,
                                        MaterialEditorWorkbench* material_editor_workbench) {
    main_workbench_ = main_workbench;
    class_editor_workbench_ = class_editor_workbench;
    material_editor_workbench_ = material_editor_workbench;
}

void WorkbenchHost::switchWorkbench(WorkbenchKind kind) {
    const WorkbenchKind old_kind = active_workbench_;
    const bool changed = kind != old_kind;
    if (changed) {
        if (old_kind == WorkbenchKind::ClassEditor && class_editor_workbench_) {
            class_editor_workbench_->onDeactivated();
        } else if (old_kind == WorkbenchKind::MaterialEditor && material_editor_workbench_) {
            material_editor_workbench_->onDeactivated();
        }
        previous_workbench_ = old_kind;
        has_previous_workbench_ = true;
    }
    active_workbench_ = kind;
    if (ctx_) {
        ctx_->ui.closePopup();
        ctx_->ui.cancelEditing();
    }
    if (main_workbench_) main_workbench_->visible = (kind == WorkbenchKind::Main);
    if (class_editor_workbench_) class_editor_workbench_->visible = (kind == WorkbenchKind::ClassEditor);
    if (material_editor_workbench_) material_editor_workbench_->visible = (kind == WorkbenchKind::MaterialEditor);
    if (changed) {
        if (kind == WorkbenchKind::ClassEditor && class_editor_workbench_) class_editor_workbench_->onActivated();
        if (kind == WorkbenchKind::MaterialEditor && material_editor_workbench_) material_editor_workbench_->onActivated();
    }
}

void WorkbenchHost::openClassEditorForSelectedActor() {
    if (!ctx_) return;
    core::Actor* actor = ctx_->document.world_.findActor(ctx_->selection.selected_object_id_);
    if (!actor) return;
    openClassEditorForActor(*actor);
}

void WorkbenchHost::openClassEditorForActor(const core::Actor& actor) {
    if (!class_editor_workbench_) return;
    if (class_editor_workbench_->openForActor(actor) != 0) return;
    switchWorkbench(WorkbenchKind::ClassEditor);
}

void WorkbenchHost::openClassEditorForClass(const std::string& type_key) {
    if (!class_editor_workbench_ || type_key.empty()) return;
    core::ensureBuiltinActorClasses();
    if (!core::findActorClass(type_key)) return;
    core::Actor probe;
    probe.setRuntimeTypeKey(type_key);
    openClassEditorForActor(probe);
}

void WorkbenchHost::openMaterialEditor(const std::string& material_id) {
    if (!material_editor_workbench_) return;
    if (material_editor_workbench_->openForMaterial(material_id) != 0) {
        LOG_FILE_WARN("material editor open failed: {}", material_id);
        if (ctx_) {
            ctx_->status.setStatusTransient(pick("材质不存在或无法打开", "Material not found"), 3.0f);
        }
        return;
    }
    switchWorkbench(WorkbenchKind::MaterialEditor);
}

void WorkbenchHost::openMaterialBrowser() {
    if (ctx_) ctx_->dock.openMaterialBrowser();
}

void WorkbenchHost::resetMaterialEditorForDeletedMaterial(const std::string& material_id) {
    if (!material_editor_workbench_) return;
    if (material_editor_workbench_->materialId() != material_id) return;
    material_editor_workbench_->resetMaterial();
    if (active_workbench_ == WorkbenchKind::MaterialEditor) returnToMainWorkbench();
}

void WorkbenchHost::returnToMainWorkbench() {
    if (active_workbench_ == WorkbenchKind::Main) return;
    switchWorkbench(WorkbenchKind::Main);
}

void WorkbenchHost::switchToPreviousWorkbench() {
    if (!has_previous_workbench_ || previous_workbench_ == active_workbench_) return;
    switchWorkbench(previous_workbench_);
}

std::string WorkbenchHost::editingMaterialId() const {
    return material_editor_workbench_ ? material_editor_workbench_->materialId() : std::string();
}

void WorkbenchHost::persistClassEditorData() {
    if (class_editor_workbench_) class_editor_workbench_->persistData();
}

void WorkbenchHost::persistWorkbenchDataBeforeSave() {
    if (active_workbench_ == WorkbenchKind::ClassEditor && class_editor_workbench_) {
        class_editor_workbench_->persistData();
    }
    if (material_editor_workbench_) material_editor_workbench_->persistMaterialData();
}

void WorkbenchHost::resetClassEditorTemplate() {
    if (class_editor_workbench_) class_editor_workbench_->resetTemplate();
}

ClassEditorWorkbench* WorkbenchHost::classEditorWorkbench() {
    return class_editor_workbench_;
}

float WorkbenchHost::classEditorCameraSpeed() const {
    return class_editor_workbench_ ? class_editor_workbench_->classEditorCameraSpeed() : 1.0f;
}

void WorkbenchHost::setClassEditorCameraSpeed(float speed) {
    if (class_editor_workbench_) class_editor_workbench_->setClassEditorCameraSpeed(speed);
}

void WorkbenchHost::layoutWorkbenches(int width, int height) {
    if (main_workbench_) main_workbench_->layoutWorkbench(width, height);
    if (class_editor_workbench_) class_editor_workbench_->layoutWorkbench(width, height);
    if (material_editor_workbench_) material_editor_workbench_->layoutWorkbench(width, height);
}

void WorkbenchHost::handleActiveWorkbenchInput() {
    if (active_workbench_ == WorkbenchKind::ClassEditor && class_editor_workbench_) {
        class_editor_workbench_->handleInput();
    } else if (active_workbench_ == WorkbenchKind::MaterialEditor && material_editor_workbench_) {
        material_editor_workbench_->handleInput();
    }
}

bool WorkbenchHost::renderActiveWorkbenchViewport() {
    if (active_workbench_ == WorkbenchKind::ClassEditor && class_editor_workbench_) {
        class_editor_workbench_->renderViewport();
        return true;
    }
    if (active_workbench_ == WorkbenchKind::MaterialEditor && material_editor_workbench_) {
        material_editor_workbench_->renderViewport();
        return true;
    }
    return false;
}

bool WorkbenchHost::splitterHot() const {
    return material_editor_workbench_ && material_editor_workbench_->splitterHot();
}

}  // namespace editor
}  // namespace cec
