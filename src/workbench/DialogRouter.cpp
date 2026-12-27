#include "workbench/DialogRouter.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorPreferences.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorStatus.h"
#include "i18n/I18n.h"
#include "panels/CreateClassPanel.h"
#include "panels/DialogPanels.h"
#include "panels/AudioPlayerPanel.h"
#include "scene/ActorClasses.h"

namespace cec {
namespace editor {

void DialogRouter::registerDialogs(ConfirmDialogPanel* confirm, ErrorDialogPanel* error, AboutDialogPanel* about,
                                   SettingsDialogPanel* settings, ProjectDialogPanel* project,
                                   CreateClassDialogPanel* create_class, TextureImportDialogPanel* texture_import,
                                   AssetImportDialogPanel* asset_import, AudioPlayerDialogPanel* audio_player) {
    confirm_panel_ = confirm;
    error_panel_ = error;
    about_panel_ = about;
    settings_panel_ = settings;
    project_panel_ = project;
    create_class_panel_ = create_class;
    texture_import_panel_ = texture_import;
    asset_import_panel_ = asset_import;
    audio_player_panel_ = audio_player;
    if (confirm_panel_) confirm_panel_->visible = false;
    if (error_panel_) error_panel_->visible = false;
    if (about_panel_) about_panel_->visible = false;
    if (settings_panel_) settings_panel_->visible = false;
    if (project_panel_) project_panel_->visible = false;
    if (create_class_panel_) create_class_panel_->visible = false;
    if (texture_import_panel_) texture_import_panel_->visible = false;
    if (asset_import_panel_) asset_import_panel_->visible = false;
    if (audio_player_panel_) audio_player_panel_->visible = false;
}

void DialogRouter::setActive(ModalKind kind) {
    active_modal_ = kind;
    if (confirm_panel_) confirm_panel_->visible = (kind == ModalKind::Confirm);
    if (error_panel_) error_panel_->visible = (kind == ModalKind::Error);
    if (about_panel_) about_panel_->visible = (kind == ModalKind::About);
    if (settings_panel_) settings_panel_->visible = (kind == ModalKind::Settings);
    if (project_panel_) project_panel_->visible = (kind == ModalKind::Project);
    if (create_class_panel_) create_class_panel_->visible = (kind == ModalKind::CreateClass);
    if (texture_import_panel_) texture_import_panel_->visible = (kind == ModalKind::TextureImport);
    if (asset_import_panel_) asset_import_panel_->visible = (kind == ModalKind::AssetImport);
    if (audio_player_panel_) audio_player_panel_->visible = (kind == ModalKind::AudioPlayer);
}

void DialogRouter::openSettings() {
    if (!ctx_ || !settings_panel_) return;
    settings_panel_->open();
    setActive(ModalKind::Settings);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::openAbout() {
    if (!ctx_) return;
    setActive(ModalKind::About);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::openCreateClass() {
    if (!ctx_ || !create_class_panel_) return;
    if (active_modal_ == ModalKind::CreateClass) return;
    create_class_panel_->prepareOpen();
    setActive(ModalKind::CreateClass);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::openProject(ProjectDialogMode mode) {
    if (!ctx_ || !project_panel_) return;
    std::error_code ec;
    std::filesystem::path dir;
    if (!ctx_->document.project_path_.empty()) {
        dir = std::filesystem::u8path(ctx_->document.project_path_).parent_path();
    }
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) dir = std::filesystem::current_path(ec);
    const std::string default_name = ctx_->document.project_.name().empty()
                                         ? std::string(tr(Str::DefaultProjectName))
                                         : ctx_->document.project_.name();
    project_panel_->open(mode, dir, default_name);
    setActive(ModalKind::Project);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::openTextureImport() {
    if (!ctx_ || !texture_import_panel_) return;
    if (active_modal_ == ModalKind::TextureImport) return;
    std::error_code ec;
    std::filesystem::path dir;
    const std::string& last_dir = ctx_->preferences.settings_.last_import_dir;
    if (!last_dir.empty()) {
        const std::filesystem::path remembered = std::filesystem::u8path(last_dir);
        if (std::filesystem::is_directory(remembered, ec)) dir = remembered;
    }
    if (dir.empty() && !ctx_->document.project_path_.empty()) {
        dir = std::filesystem::u8path(ctx_->document.project_path_).parent_path();
    }
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) dir = std::filesystem::current_path(ec);
    texture_import_panel_->open(dir);
    setActive(ModalKind::TextureImport);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::openTextureReimport(const std::string& relative_path) {
    if (!ctx_ || !texture_import_panel_ || relative_path.empty()) return;
    if (active_modal_ == ModalKind::TextureImport) return;
    std::error_code ec;
    std::filesystem::path dir;
    const std::string& last_dir = ctx_->preferences.settings_.last_import_dir;
    if (!last_dir.empty()) {
        const std::filesystem::path remembered = std::filesystem::u8path(last_dir);
        if (std::filesystem::is_directory(remembered, ec)) dir = remembered;
    }
    if (dir.empty() && !ctx_->document.project_path_.empty()) {
        dir = std::filesystem::u8path(ctx_->document.project_path_).parent_path();
    }
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) dir = std::filesystem::current_path(ec);
    texture_import_panel_->openForReplace(relative_path, dir);
    setActive(ModalKind::TextureImport);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::openMeshImport() {
    if (!ctx_ || !asset_import_panel_) return;
    if (active_modal_ == ModalKind::AssetImport) return;
    std::error_code ec;
    std::filesystem::path dir;
    const std::string& last_dir = ctx_->preferences.settings_.last_import_dir;
    if (!last_dir.empty()) {
        const std::filesystem::path remembered = std::filesystem::u8path(last_dir);
        if (std::filesystem::is_directory(remembered, ec)) dir = remembered;
    }
    if (dir.empty() && !ctx_->document.project_path_.empty()) {
        dir = std::filesystem::u8path(ctx_->document.project_path_).parent_path();
    }
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) dir = std::filesystem::current_path(ec);
    asset_import_panel_->open(AssetImportKind::StaticMesh, dir);
    setActive(ModalKind::AssetImport);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::openAudioImport() {
    if (!ctx_ || !asset_import_panel_) return;
    if (active_modal_ == ModalKind::AssetImport) return;
    std::error_code ec;
    std::filesystem::path dir;
    const std::string& last_dir = ctx_->preferences.settings_.last_import_dir;
    if (!last_dir.empty()) {
        const std::filesystem::path remembered = std::filesystem::u8path(last_dir);
        if (std::filesystem::is_directory(remembered, ec)) dir = remembered;
    }
    if (dir.empty() && !ctx_->document.project_path_.empty()) {
        dir = std::filesystem::u8path(ctx_->document.project_path_).parent_path();
    }
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) dir = std::filesystem::current_path(ec);
    asset_import_panel_->open(AssetImportKind::Audio, dir);
    setActive(ModalKind::AssetImport);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::openAudioPlayer(const std::string& relative_path) {
    if (!ctx_ || !audio_player_panel_ || relative_path.empty()) return;
    if (active_modal_ == ModalKind::AudioPlayer) {
        audio_player_panel_->open(relative_path);
        return;
    }
    audio_player_panel_->open(relative_path);
    setActive(ModalKind::AudioPlayer);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::showError(const std::string& path, const std::string& reason) {
    if (!ctx_ || !error_panel_) return;
    error_panel_->open(path, reason);
    setActive(ModalKind::Error);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::showModuleIncompatible(const std::string& project_path) {
    if (!ctx_ || !error_panel_) return;
    error_panel_->openModuleIncompatible(project_path);
    setActive(ModalKind::Error);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::requestConfirm(ConfirmRequest request) {
    if (!ctx_ || !confirm_panel_) return;
    confirm_panel_->open(std::move(request));
    setActive(ModalKind::Confirm);
    ctx_->ui.closePopup();
    ctx_->ui.cancelEditing();
}

void DialogRouter::requestDeleteMap() {
    if (!ctx_) return;
    core::Project& project = ctx_->document.project_;
    if (project.maps().size() <= 1) {
        ctx_->status.setStatus(tr(Str::StatusLastMapNotDeletable));
        return;
    }
    int active = project.activeMap();
    if (active < 0) active = 0;
    if (active >= static_cast<int>(project.maps().size())) {
        active = static_cast<int>(project.maps().size()) - 1;
    }
    ConfirmRequest request;
    request.message = trf(Str::ConfirmDeleteMap, project.maps()[static_cast<size_t>(active)].name.c_str());
    request.allow_recursive = false;
    request.on_confirm = [this](bool) {
        if (ctx_) ctx_->project_workflow.deleteActiveMap();
    };
    requestConfirm(std::move(request));
}

void DialogRouter::requestDeleteClass(const std::string& type_key) {
    if (!ctx_) return;
    core::ensureBuiltinActorClasses();
    const core::ActorClassInfo* info = core::findActorClass(type_key);
    if (!info) return;
    if (info->source == core::ActorClassSource::EngineCpp || info->source == core::ActorClassSource::EditorCpp) {
        ctx_->status.setStatus(trf(Str::StatusClassDeleteFailed, tr(Str::ClassEditorReadOnlyTag)));
        return;
    }
    const std::string display_name = info->display_name.empty() ? info->type_key : info->display_name;
    const std::vector<std::string> subclasses = ctx_->document.collectClassSubclasses(type_key);
    ConfirmRequest request;
    request.message = trf(Str::ConfirmDeleteClass, display_name.c_str());
    request.allow_recursive = true;
    request.subclass_count = static_cast<int>(subclasses.size());
    request.on_confirm = [this, type_key, subclasses](bool recursive) {
        if (!ctx_) return;
        std::vector<std::string> type_keys;
        type_keys.push_back(type_key);
        if (recursive) type_keys.insert(type_keys.end(), subclasses.begin(), subclasses.end());
        ctx_->document.deleteClassesByTypeKeys(type_keys);
    };
    requestConfirm(std::move(request));
}

void DialogRouter::closeActive() {
    if (active_modal_ == ModalKind::None) return;
    if (active_modal_ == ModalKind::CreateClass && create_class_panel_ && create_class_panel_->isBusy()) return;
    if (active_modal_ == ModalKind::Confirm && confirm_panel_) confirm_panel_->close();
    if (active_modal_ == ModalKind::Settings && settings_panel_) settings_panel_->close();
    if (active_modal_ == ModalKind::AudioPlayer && audio_player_panel_) audio_player_panel_->close();
    setActive(ModalKind::None);
    if (ctx_) ctx_->ui.cancelEditing();
}

void DialogRouter::handleModalInput() {
    switch (active_modal_) {
        case ModalKind::Confirm:
            if (confirm_panel_) confirm_panel_->handleModalInput();
            break;
        case ModalKind::Error:
            if (error_panel_) error_panel_->handleModalInput();
            break;
        case ModalKind::About:
            if (about_panel_) about_panel_->handleModalInput();
            break;
        case ModalKind::Settings:
            if (settings_panel_) settings_panel_->handleModalInput();
            break;
        case ModalKind::Project:
            if (project_panel_) project_panel_->handleModalInput();
            break;
        case ModalKind::CreateClass:
            if (create_class_panel_) create_class_panel_->handleModalInput();
            break;
        case ModalKind::TextureImport:
            if (texture_import_panel_) texture_import_panel_->handleModalInput();
            break;
        case ModalKind::AssetImport:
            if (asset_import_panel_) asset_import_panel_->handleModalInput();
            break;
        case ModalKind::AudioPlayer:
            if (audio_player_panel_) audio_player_panel_->handleModalInput();
            break;
        default:
            break;
    }
}

}  // namespace editor
}  // namespace cec
