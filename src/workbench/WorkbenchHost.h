#pragma once

#include <string>

#include "editor/EditorPorts.h"

namespace cec {
namespace editor {

struct EditorContext;
class MainWorkbench;
class ClassEditorWorkbench;
class MaterialEditorWorkbench;

// 工作台宿主：负责工作台导航、切换、布局与生命周期钩子。
class WorkbenchHost : public IWorkbenchHost, public IWorkbenchRuntime {
public:
    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    void registerWorkbenches(MainWorkbench* main_workbench, ClassEditorWorkbench* class_editor_workbench,
                             MaterialEditorWorkbench* material_editor_workbench);
    void switchWorkbench(WorkbenchKind kind);
    WorkbenchKind previousWorkbench() const { return previous_workbench_; }
    bool hasPreviousWorkbench() const { return has_previous_workbench_; }

    void openClassEditorForSelectedActor() override;
    void openClassEditorForActor(const core::Actor& actor) override;
    void openClassEditorForClass(const std::string& type_key) override;
    void openMaterialEditor(const std::string& material_id) override;
    void openMaterialBrowser() override;
    void resetMaterialEditorForDeletedMaterial(const std::string& material_id) override;
    void returnToMainWorkbench() override;
    void switchToPreviousWorkbench() override;
    WorkbenchKind activeWorkbench() const override { return active_workbench_; }
    std::string editingMaterialId() const override;

    // IWorkbenchRuntime
    void persistClassEditorData() override;
    void persistWorkbenchDataBeforeSave() override;
    void resetClassEditorTemplate() override;
    ClassEditorWorkbench* classEditorWorkbench() override;
    float classEditorCameraSpeed() const override;
    void setClassEditorCameraSpeed(float speed) override;
    void layoutWorkbenches(int width, int height) override;
    void handleActiveWorkbenchInput() override;
    bool renderActiveWorkbenchViewport() override;
    bool splitterHot() const override;

private:
    EditorContext* ctx_ = nullptr;
    MainWorkbench* main_workbench_ = nullptr;
    ClassEditorWorkbench* class_editor_workbench_ = nullptr;
    MaterialEditorWorkbench* material_editor_workbench_ = nullptr;
    WorkbenchKind active_workbench_ = WorkbenchKind::Main;
    WorkbenchKind previous_workbench_ = WorkbenchKind::Main;
    bool has_previous_workbench_ = false;
};

}  // namespace editor
}  // namespace cec