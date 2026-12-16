#include "app/EditorApp.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>

#include "cec/core/diagnostics/Log.h"

namespace cec {
namespace editor {

namespace detail_editorproject {

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::wstring utf8ToWide(const std::string& text) {
    if (text.empty()) return std::wstring();
    const int len = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring wide(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &wide[0], len);
    wide.resize(static_cast<size_t>(len - 1));
    return wide;
}

std::string wideToUtf8(const wchar_t* text) {
    if (!text || !*text) return std::string();
    const int len = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &out[0], len, nullptr, nullptr);
    out.resize(static_cast<size_t>(len - 1));
    return out;
}

std::string sanitizeFileStem(const std::string& name) {
    std::string out = trimText(name);
    for (char& c : out) {
        if (c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' || c == '?' ||
            c == '*') {
            c = '_';
        }
    }
    if (out.empty()) out = "project";
    return out;
}

bool pickProjectFile(HWND owner, bool save, const std::string& initial, std::string* out_path) {
    wchar_t buffer[1024] = {};
    if (!initial.empty()) {
        const std::wstring wide = utf8ToWide(initial);
        const size_t copy_len = std::min(wide.size(), static_cast<size_t>(1023));
        std::memcpy(buffer, wide.c_str(), copy_len * sizeof(wchar_t));
        buffer[copy_len] = L'\0';
    }
    const wchar_t kFilter[] = L"PDCreator Project (*.stgproj)\0*.stgproj\0All Files (*.*)\0*.*\0\0";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = kFilter;
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = buffer;
    ofn.nMaxFile = 1024;
    ofn.lpstrDefExt = L"stgproj";
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    ofn.Flags |= save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST;
    const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (!ok) return false;
    if (out_path) *out_path = wideToUtf8(buffer);
    return true;
}

}  // namespace detail_editorproject
using namespace detail_editorproject;

void EditorApp::initDefaultProject() {
    project_.clear();
    project_.setName(tr(Str::DefaultProjectName));
    project_.addMap(tr(Str::DefaultMapName), world_.saveSceneToString());
    project_.setActiveMap(0);
    project_path_.clear();
    map_selector_index_ = 0;
    refreshMapLabels();
}

void EditorApp::refreshMapLabels() {
    const auto& maps = project_.maps();
    map_label_storage_.resize(maps.size());
    for (size_t i = 0; i < maps.size(); ++i) map_label_storage_[i] = maps[i].name;
    map_label_ptrs_.resize(maps.size());
    for (size_t i = 0; i < maps.size(); ++i) map_label_ptrs_[i] = map_label_storage_[i].c_str();
    if (map_label_ptrs_.empty()) map_label_ptrs_.push_back("");
    if (map_selector_index_ < 0 || map_selector_index_ >= static_cast<int>(maps.size())) {
        map_selector_index_ = project_.activeMap();
    }
}

void EditorApp::syncActiveMap() {
    if (project_.maps().empty()) return;
    int index = project_.activeMap();
    if (index < 0) index = 0;
    if (index >= static_cast<int>(project_.maps().size())) index = static_cast<int>(project_.maps().size()) - 1;
    project_.maps()[static_cast<size_t>(index)].scene_text = world_.saveSceneToString();
}

void EditorApp::resetAfterWorldLoaded() {
    syncSunAngles();
    sun_last_state_ = world_.sun();
    sun_change_active_ = false;
    const auto& regions = world_.regions().regions();
    active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
    selected_object_id_ = 0;
    selected_light_ = -1;
    undo_stack_.clear();
    dragging_object_ = false;
    dragging_light_ = false;
    light_drag_active_ = false;
    light_drag_undo_ = false;
    dragging_light_radius_ = false;
    light_radius_undo_ = false;
    light_axes_hidden_ = false;
    gizmo_drag_direction_ = false;
    sun_direction_active_ = false;
    sun_drag_ring_ = -1;
    sun_hover_ring_ = -1;
    sun_drag_angle_valid_ = false;
    gizmo_drag_axis_ = -1;
    place_enabled_ = false;
    camera_.focus(core::Vec3(0.0f, 20.0f, 0.0f), 305.0f);
    camera_.yaw = -2.35f;
    camera_.pitch = 0.34f;
    camera_.fov_y_deg = 52.0f;
}

bool EditorApp::loadMapIntoWorld(int index) {
    if (index < 0 || index >= static_cast<int>(project_.maps().size())) return false;
    if (world_.loadSceneFromString(project_.maps()[static_cast<size_t>(index)].scene_text) != 0) return false;
    project_.setActiveMap(index);
    map_selector_index_ = index;
    resetAfterWorldLoaded();
    return true;
}

void EditorApp::switchMap(int index) {
    if (index < 0 || index >= static_cast<int>(project_.maps().size())) {
        map_selector_index_ = project_.activeMap();
        return;
    }
    if (index == project_.activeMap()) {
        map_selector_index_ = index;
        return;
    }
    syncActiveMap();
    const std::string target_name = project_.maps()[static_cast<size_t>(index)].name;
    if (loadMapIntoWorld(index)) {
        setStatusTransient(trf(Str::StatusMapSwitched, target_name.c_str()), 3.0f);
    } else {
        map_selector_index_ = project_.activeMap();
    }
}

void EditorApp::createNewMap() {
    syncActiveMap();
    core::World fresh;
    if (fresh.init(world_.terrain().cellsX(), world_.terrain().cellsZ(), world_.terrain().cellSize()) != 0) {
        setStatusTransient(trf(Str::StatusProjectSaveFailed, "new map"), 3.0f);
        return;
    }
    fresh.sun() = world_.sun();
    const std::string scene_text = fresh.saveSceneToString();
    const std::string base = std::string(tr(Str::MapNamePrefix)) + " " +
                             std::to_string(project_.maps().size() + 1);
    const std::string name = project_.makeUniqueMapName(base);
    const int index = project_.addMap(name, scene_text);
    if (loadMapIntoWorld(index)) {
        refreshMapLabels();
        setStatusTransient(trf(Str::StatusMapCreated, name.c_str()), 3.0f);
    }
}

void EditorApp::deleteActiveMap() {
    if (project_.maps().size() <= 1) {
        setStatus(tr(Str::StatusLastMapNotDeletable));
        return;
    }
    const int index = project_.activeMap();
    project_.removeMap(index);
    const int next = std::min(index, static_cast<int>(project_.maps().size()) - 1);
    if (loadMapIntoWorld(next)) {
        refreshMapLabels();
        setStatusTransient(tr(Str::StatusMapDeleted), 3.0f);
    }
}

void EditorApp::renameActiveMap(const std::string& name) {
    if (project_.maps().empty()) return;
    const int index = project_.activeMap();
    const std::string trimmed = trimText(name);
    if (trimmed.empty()) {
        setStatus(tr(Str::StatusNameEmpty));
        return;
    }
    if (project_.hasMapName(trimmed, index)) {
        setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
        return;
    }
    if (project_.maps()[static_cast<size_t>(index)].name == trimmed) return;
    project_.maps()[static_cast<size_t>(index)].name = trimmed;
    refreshMapLabels();
    setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
}

bool EditorApp::saveProjectToFile(const std::string& path) {
    syncActiveMap();
    const std::filesystem::path project_file = std::filesystem::u8path(path);
    const std::string stem = project_file.stem().u8string();
    if (!stem.empty()) project_.setName(stem);
    const bool same_file =
        !project_path_.empty() &&
        std::filesystem::u8path(project_path_).lexically_normal() == project_file.lexically_normal();
    if (!same_file || project_.resourceDirectory().empty()) {
        const std::string resource_stem = sanitizeFileStem(stem.empty() ? std::string("project") : stem);
        project_.setResourceDirectory(resource_stem + "_data");
    }
    if (project_.saveToFile(path) == 0) {
        project_path_ = path;
        setStatusTransient(trf(Str::StatusProjectSaved, path.c_str()), 3.0f);
        return true;
    }
    setStatusTransient(trf(Str::StatusProjectSaveFailed, path.c_str()), 3.0f);
    return false;
}

bool EditorApp::loadProjectFromFile(const std::string& path, const std::string& preferred_map) {
    core::Project loaded;
    if (loaded.loadFromFile(path) != 0) {
        setStatusTransient(trf(Str::StatusProjectLoadFailed, path.c_str()), 3.0f);
        showErrorDialog(path);
        return false;
    }
    int active = loaded.activeMap();
    if (active < 0) active = 0;
    if (active >= static_cast<int>(loaded.maps().size())) active = static_cast<int>(loaded.maps().size()) - 1;
    if (!preferred_map.empty()) {
        for (int i = 0; i < static_cast<int>(loaded.maps().size()); ++i) {
            if (loaded.maps()[static_cast<size_t>(i)].name == preferred_map) {
                active = i;
                break;
            }
        }
    }
    if (world_.loadSceneFromString(loaded.maps()[static_cast<size_t>(active)].scene_text) != 0) {
        setStatusTransient(trf(Str::StatusProjectLoadFailed, path.c_str()), 3.0f);
        showErrorDialog(path);
        return false;
    }
    loaded.setActiveMap(active);
    project_ = loaded;
    project_path_ = path;
    map_selector_index_ = active;
    resetAfterWorldLoaded();
    refreshMapLabels();
    setStatusTransient(trf(Str::StatusProjectLoaded, path.c_str()), 3.0f);
    return true;
}

void EditorApp::saveProject() {
    if (!project_path_.empty()) {
        saveProjectToFile(project_path_);
        return;
    }
    saveProjectWithDialog();
}

void EditorApp::saveProjectWithDialog() {
    std::string initial;
    if (!project_path_.empty()) {
        initial = project_path_;
    } else {
        initial = sanitizeFileStem(project_.name().empty() ? tr(Str::DefaultProjectName) : project_.name());
        initial += ".stgproj";
    }
    std::string path;
    if (!pickProjectFile(static_cast<HWND>(window_.handle()), true, initial, &path)) return;
    saveProjectToFile(path);
}

void EditorApp::newProject() {
    core::World fresh;
    if (fresh.init(world_.terrain().cellsX(), world_.terrain().cellsZ(), world_.terrain().cellSize()) != 0) {
        setStatusTransient(trf(Str::StatusProjectSaveFailed, "new project"), 3.0f);
        return;
    }
    fresh.sun() = world_.sun();
    const std::string scene_text = fresh.saveSceneToString();
    project_.clear();
    project_.setName(tr(Str::DefaultProjectName));
    project_.addMap(tr(Str::DefaultMapName), scene_text);
    project_.setActiveMap(0);
    project_path_.clear();
    map_selector_index_ = 0;
    if (world_.loadSceneFromString(scene_text) != 0) {
        setStatusTransient(trf(Str::StatusProjectLoadFailed, "new project"), 3.0f);
        return;
    }
    resetAfterWorldLoaded();
    refreshMapLabels();
    setStatusTransient(tr(Str::StatusProjectCreated), 3.0f);
}

void EditorApp::loadProjectWithDialog() {
    std::string path;
    if (!pickProjectFile(static_cast<HWND>(window_.handle()), false, project_path_, &path)) return;
    loadProjectFromFile(path);
}

}  // namespace editor
}  // namespace cec
