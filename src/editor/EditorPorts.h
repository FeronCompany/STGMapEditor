#pragma once

#include <functional>
#include <string>
#include <vector>

#include "editor/EditorTypes.h"
#include "render/TextureAsset.h"

namespace cec {
namespace core {
class Actor;
}
namespace editor {

class ClassEditorWorkbench;

struct WorkbenchTabInfo {
    std::string id;
    std::string title;
    WorkbenchKind kind = WorkbenchKind::Main;
    bool dirty = false;
    bool closable = false;
    bool active = false;
};

struct ConfirmRequest {
    std::string message;
    bool allow_recursive = false;
    int subclass_count = 0;
    std::function<void(bool recursive)> on_confirm;
};

// 工作台导航端口：由 WorkbenchHost 实现，面板只依赖该接口。
class IWorkbenchHost {
public:
    virtual ~IWorkbenchHost() = default;
    virtual void openClassEditorForSelectedActor() = 0;
    virtual void openClassEditorForActor(const core::Actor& actor) = 0;
    virtual void openClassEditorForClass(const std::string& type_key) = 0;
    virtual void openMaterialEditor(const std::string& material_id) = 0;
    virtual void openMaterialBrowser() = 0;
    virtual void openTextureEditor(const std::string& relative_path) = 0;
    virtual void openAudioEditor(const std::string& relative_path) = 0;
    // 打开处于“待手动裁剪为正方形”状态的纹理编辑器（尚未写入最终文件）。
    virtual void openPendingTextureEditor(const std::string& relative_path, core::TextureAssetData data) = 0;
    virtual void notifyTexturePathRenamed(const std::string& old_path, const std::string& new_path) = 0;
    virtual void resetMaterialEditorForDeletedMaterial(const std::string& material_id) = 0;
    virtual void resetAudioEditorForDeletedAudio(const std::string& relative_path) = 0;
    virtual void returnToMainWorkbench() = 0;
    virtual void switchToPreviousWorkbench() = 0;
    virtual WorkbenchKind activeWorkbench() const = 0;
    virtual std::string editingMaterialId() const = 0;
    virtual std::string editingTexturePath() const = 0;
    virtual std::string editingAudioPath() const = 0;
    virtual void notifyMaterialEditorIdChanged(const std::string& old_id, const std::string& new_id) = 0;
    virtual int workbenchTabCount() const = 0;
    virtual WorkbenchTabInfo workbenchTabAt(int index) const = 0;
    virtual void activateWorkbenchTab(const std::string& tab_id) = 0;
    virtual void closeWorkbenchTab(const std::string& tab_id) = 0;
    // 将非主工作台页签移动到最终槽位；主工作台固定在索引 0。
    virtual void moveWorkbenchTab(const std::string& tab_id, int target_index) = 0;
    // 纹理资产被删除后关闭对应的纹理编辑器工作台。
    virtual void resetTextureEditorForDeletedTexture(const std::string& relative_path) = 0;
    virtual void openEverythingEditor() = 0;
    virtual void openStaticMeshEditor(const std::string& relative_path) = 0;
    // 网格体资产被删除后关闭对应的静态网格体编辑器工作台。
    virtual void resetStaticMeshEditorForDeletedMesh(const std::string& relative_path) = 0;
};

// 工作台运行时端口：仅供壳层与内部服务使用的布局/输入/渲染/持久化能力。
class IWorkbenchRuntime {
public:
    virtual ~IWorkbenchRuntime() = default;
    virtual void persistClassEditorData() = 0;
    virtual void persistWorkbenchDataBeforeSave() = 0;
    virtual void syncWorkbenchTabsToProject() = 0;
    virtual void resetClassEditorTemplate() = 0;
    virtual void restoreWorkbenchTabs(const std::vector<std::string>& tab_ids, const std::string& focused_id) = 0;
    virtual void closeClassEditorTabs(const std::vector<std::string>& type_keys) = 0;
    virtual ClassEditorWorkbench* classEditorWorkbench() = 0;
    virtual ClassEditorWorkbench* classEditorWorkbenchForClass(const std::string& type_key) = 0;
    virtual float classEditorCameraSpeed() const = 0;
    virtual void setClassEditorCameraSpeed(float speed) = 0;
    virtual void layoutWorkbenches(int width, int height) = 0;
    virtual void handleActiveWorkbenchInput() = 0;
    virtual bool handleActiveWorkbenchSave() = 0;
    virtual bool handleActiveWorkbenchUndo() = 0;
    virtual bool renderActiveWorkbenchViewport() = 0;
    virtual bool splitterHot() const = 0;
};

// 模态对话框端口：由 DialogRouter 实现，统一管理模态路由与确认流程。
class IDialogHost {
public:
    virtual ~IDialogHost() = default;
    virtual void openSettings() = 0;
    virtual void openAbout() = 0;
    virtual void openCreateClass() = 0;
    virtual void openProject(ProjectDialogMode mode) = 0;
    virtual void openTextureImport() = 0;
    virtual void openTextureReimport(const std::string& relative_path) = 0;
    virtual void openMeshImport() = 0;
    virtual void openAudioImport() = 0;
    virtual void openAudioPlayer(const std::string& relative_path) = 0;
    virtual void showError(const std::string& path, const std::string& reason) = 0;
    virtual void requestDeleteMap() = 0;
    virtual void requestDeleteClass(const std::string& type_key) = 0;
    virtual void requestConfirm(ConfirmRequest request) = 0;
    virtual bool modalOpen() const = 0;
    virtual ModalKind activeModal() const = 0;
    virtual void closeActive() = 0;
    virtual void handleModalInput() = 0;
    // 项目 C++ 模块 ABI 不兼容：显示带重新编译指引的阻塞式提示。
    // 追加在接口末尾，保持旧调用方的虚表槽位不变。
    virtual void showModuleIncompatible(const std::string& project_path) = 0;
};

}  // namespace editor
}  // namespace cec
