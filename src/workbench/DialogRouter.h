#pragma once

#include <optional>
#include <string>

#include "editor/EditorDialogContext.h"
#include "editor/EditorPorts.h"

namespace cec {
namespace editor {

struct EditorContext;
class ConfirmDialogPanel;
class ErrorDialogPanel;
class AboutDialogPanel;
class SettingsDialogPanel;
class ProjectDialogPanel;
class CreateClassDialogPanel;
class TextureImportDialogPanel;
class AssetImportDialogPanel;
class AudioPlayerDialogPanel;

// 模态对话框路由：唯一的模态来源与确认/错误流程入口。
class DialogRouter : public IDialogHost {
public:
    void bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }
    void registerDialogs(ConfirmDialogPanel* confirm, ErrorDialogPanel* error, AboutDialogPanel* about,
                         SettingsDialogPanel* settings, ProjectDialogPanel* project,
                         CreateClassDialogPanel* create_class, TextureImportDialogPanel* texture_import,
                         AssetImportDialogPanel* asset_import, AudioPlayerDialogPanel* audio_player);

    void openSettings() override;
    void openAbout() override;
    void openCreateClass() override;
    void openProject(ProjectDialogMode mode) override;
    void openTextureImport() override;
    void openTextureReimport(const std::string& relative_path) override;
    void openMeshImport() override;
    void openAudioImport() override;
    void openAudioPlayer(const std::string& relative_path) override;
    void showError(const std::string& path, const std::string& reason) override;
    void showModuleIncompatible(const std::string& project_path) override;
    void requestDeleteMap() override;
    void requestDeleteClass(const std::string& type_key) override;
    void requestConfirm(ConfirmRequest request) override;
    bool modalOpen() const override { return active_modal_ != ModalKind::None; }
    ModalKind activeModal() const override { return active_modal_; }
    void closeActive() override;
    void handleModalInput() override;

private:
    void setActive(ModalKind kind);
    std::optional<EditorDialogContext> ctx_;
    ModalKind active_modal_ = ModalKind::None;
    ConfirmDialogPanel* confirm_panel_ = nullptr;
    ErrorDialogPanel* error_panel_ = nullptr;
    AboutDialogPanel* about_panel_ = nullptr;
    SettingsDialogPanel* settings_panel_ = nullptr;
    ProjectDialogPanel* project_panel_ = nullptr;
    CreateClassDialogPanel* create_class_panel_ = nullptr;
    TextureImportDialogPanel* texture_import_panel_ = nullptr;
    AssetImportDialogPanel* asset_import_panel_ = nullptr;
    AudioPlayerDialogPanel* audio_player_panel_ = nullptr;
};

}  // namespace editor
}  // namespace cec
