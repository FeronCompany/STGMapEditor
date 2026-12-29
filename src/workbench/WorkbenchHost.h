#pragma once

#include <memory>
#include <string>
#include <vector>

#include "editor/EditorPorts.h"
#include "workbench/Workbench.h"

namespace cec {
namespace core {
class Ui;
}
namespace editor {

struct EditorContext;
class MainWorkbench;
class ClassEditorWorkbench;
class MaterialEditorWorkbench;
class TextureEditorWorkbench;
class AudioEditorWorkbench;
class EverythingEditorWorkbench;
class StaticMeshEditorWorkbench;

// 工作台宿主：维护工作台页签列表、导航、切换、布局与生命周期钩子。
class WorkbenchHost : public IWorkbenchHost, public IWorkbenchRuntime {
public:
    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    void registerMainWorkbench(MainWorkbench* main_workbench);
    void releaseWorkbenches();
    void switchWorkbench(WorkbenchKind kind);
    WorkbenchKind previousWorkbench() const;

    void openClassEditorForSelectedActor() override;
    void openClassEditorForActor(const core::Actor& actor) override;
    void openClassEditorForClass(const std::string& type_key) override;
    void openMaterialEditor(const std::string& material_id) override;
    void openMaterialBrowser() override;
    void openTextureEditor(const std::string& relative_path) override;
    void openAudioEditor(const std::string& relative_path) override;
    void openEverythingEditor() override;
    void openStaticMeshEditor(const std::string& relative_path) override;
    void openPendingTextureEditor(const std::string& relative_path, core::TextureAssetData data) override;
    void notifyTexturePathRenamed(const std::string& old_path, const std::string& new_path) override;
    void resetMaterialEditorForDeletedMaterial(const std::string& material_id) override;
    void resetAudioEditorForDeletedAudio(const std::string& relative_path) override;
    void resetTextureEditorForDeletedTexture(const std::string& relative_path) override;
    void resetStaticMeshEditorForDeletedMesh(const std::string& relative_path) override;
    void returnToMainWorkbench() override;
    void switchToPreviousWorkbench() override;
    WorkbenchKind activeWorkbench() const override;
    std::string editingMaterialId() const override;
    std::string editingTexturePath() const override;
    std::string editingAudioPath() const override;
    void notifyMaterialEditorIdChanged(const std::string& old_id, const std::string& new_id) override;
    int workbenchTabCount() const override { return static_cast<int>(tabs_.size()); }
    WorkbenchTabInfo workbenchTabAt(int index) const override;
    void activateWorkbenchTab(const std::string& tab_id) override;
    void closeWorkbenchTab(const std::string& tab_id) override;

    // IWorkbenchRuntime
    void persistClassEditorData() override;
    void persistWorkbenchDataBeforeSave() override;
    void syncWorkbenchTabsToProject() override;
    void resetClassEditorTemplate() override;
    void restoreWorkbenchTabs(const std::vector<std::string>& tab_ids, const std::string& focused_id) override;
    void closeClassEditorTabs(const std::vector<std::string>& type_keys) override;
    ClassEditorWorkbench* classEditorWorkbench() override;
    ClassEditorWorkbench* classEditorWorkbenchForClass(const std::string& type_key) override;
    float classEditorCameraSpeed() const override;
    void setClassEditorCameraSpeed(float speed) override;
    void layoutWorkbenches(int width, int height) override;
    void handleActiveWorkbenchInput() override;
    bool handleActiveWorkbenchSave() override;
    bool handleActiveWorkbenchUndo() override;
    bool renderActiveWorkbenchViewport() override;
    bool splitterHot() const override;

    // 绘制当前活动工作台（主工作台由 UI 树绘制，其余工作台由宿主统一持有与绘制）。
    void drawActiveWorkbench(core::Ui& ui);

private:
    struct TabEntry {
        std::string id;
        WorkbenchKind kind = WorkbenchKind::Main;
        std::string key;
        Workbench* workbench = nullptr;
        ClassEditorWorkbench* class_editor = nullptr;
        MaterialEditorWorkbench* material_editor = nullptr;
        TextureEditorWorkbench* texture_editor = nullptr;
        AudioEditorWorkbench* audio_editor = nullptr;
        EverythingEditorWorkbench* everything_editor = nullptr;
        StaticMeshEditorWorkbench* static_mesh_editor = nullptr;
        std::unique_ptr<Workbench> owned;
    };

    int findTabIndex(const std::string& tab_id) const;
    int createClassEditorTab(const core::Actor& actor);
    int createMaterialEditorTab(const std::string& material_id);
    int createTextureEditorTab(const std::string& relative_path, core::TextureAssetData* pending_data = nullptr);
    int createAudioEditorTab(const std::string& relative_path);
    int createEverythingEditorTab();
    int createStaticMeshEditorTab(const std::string& relative_path);
    void prepareTab(int index);
    void activateTabIndex(int index);
    void removeTabAt(int index, bool persist);
    void clearNonMainTabs();
    void syncTabVisibility();
    void syncProjectTabs();
    TabEntry* activeTab();

    EditorContext* ctx_ = nullptr;
    MainWorkbench* main_workbench_ = nullptr;
    std::vector<TabEntry> tabs_;
    int active_tab_index_ = 0;
    std::string previous_tab_id_;
    bool has_previous_tab_ = false;
    float class_editor_camera_speed_ = 1.0f;
};

}  // namespace editor
}  // namespace cec
