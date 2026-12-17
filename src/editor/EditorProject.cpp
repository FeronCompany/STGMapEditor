#include "app/EditorApp.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "diagnostics/Log.h"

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

std::string toPascalCase(const std::string& name) {
    // 归一化为大驼峰：按非字母数字分隔，每段首字母大写、其余小写，保留已有大写词边界。
    std::string out;
    bool word_start = true;
    bool prev_upper = false;
    for (char c : trimText(name)) {
        const unsigned char ch = static_cast<unsigned char>(c);
        const bool is_alpha = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        const bool is_digit = (ch >= '0' && ch <= '9');
        const bool word_char = is_alpha || is_digit || ch >= 0x80;
        if (!word_char) {
            word_start = true;
            prev_upper = false;
            continue;
        }
        const bool is_upper = (c >= 'A' && c <= 'Z');
        if (word_start) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        } else if (!(is_upper && !prev_upper)) {
            if (is_upper) c = static_cast<char>(c - 'A' + 'a');
        }
        out.push_back(c);
        word_start = false;
        prev_upper = is_upper;
    }
    if (out.empty()) out = "Project";
    return out;
}

bool pickProjectDirectory(HWND owner, const std::string& initial, std::string* out_dir) {
    // 通过系统文件夹选择器获取一个目录路径。
    const HRESULT init_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool need_uninit = SUCCEEDED(init_hr);
    bool ok = false;
    IFileOpenDialog* dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&dialog)))) {
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options))) {
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        }
        if (!initial.empty()) {
            const std::wstring wide = utf8ToWide(initial);
            IShellItem* folder = nullptr;
            if (!wide.empty() &&
                SUCCEEDED(SHCreateItemFromParsingName(wide.c_str(), nullptr, IID_PPV_ARGS(&folder)))) {
                dialog->SetFolder(folder);
                folder->Release();
            }
        }
        if (SUCCEEDED(dialog->Show(owner))) {
            IShellItem* result = nullptr;
            if (SUCCEEDED(dialog->GetResult(&result))) {
                PWSTR path = nullptr;
                if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    if (out_dir) *out_dir = wideToUtf8(path);
                    CoTaskMemFree(path);
                    ok = true;
                }
                result->Release();
            }
        }
        dialog->Release();
    }
    if (need_uninit) CoUninitialize();
    return ok;
}

const unsigned short kSaveProjectNameId = 1001;
const unsigned short kSaveProjectDirId = 1002;
const unsigned short kSaveProjectBrowseId = 1003;

void appendTemplateU16(std::vector<unsigned char>* buffer, unsigned short value) {
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&value);
    buffer->insert(buffer->end(), bytes, bytes + sizeof(value));
}

void appendTemplateU32(std::vector<unsigned char>* buffer, unsigned int value) {
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&value);
    buffer->insert(buffer->end(), bytes, bytes + sizeof(value));
}

void appendTemplateS16(std::vector<unsigned char>* buffer, short value) {
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&value);
    buffer->insert(buffer->end(), bytes, bytes + sizeof(value));
}

void appendTemplateText(std::vector<unsigned char>* buffer, const std::wstring& text) {
    // 对话框模板中的字符串均为 null 结尾的宽字符串，不能带长度前缀。
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(text.c_str());
    buffer->insert(buffer->end(), bytes, bytes + (text.size() + 1) * sizeof(wchar_t));
}

void alignTemplateDword(std::vector<unsigned char>* buffer) {
    while (buffer->size() % 4 != 0) buffer->push_back(0);
}

void appendTemplateItem(std::vector<unsigned char>* buffer, unsigned int style, short x, short y, short cx,
                        short cy, unsigned short id, unsigned short class_atom, const std::wstring& text) {
    alignTemplateDword(buffer);
    appendTemplateU32(buffer, style);
    appendTemplateU32(buffer, 0);
    appendTemplateS16(buffer, x);
    appendTemplateS16(buffer, y);
    appendTemplateS16(buffer, cx);
    appendTemplateS16(buffer, cy);
    appendTemplateU16(buffer, id);
    appendTemplateU16(buffer, 0xFFFF);
    appendTemplateU16(buffer, class_atom);
    appendTemplateText(buffer, text);
    appendTemplateU16(buffer, 0);
}

std::vector<unsigned char> buildSaveProjectTemplate() {
    // 动态构造对话框模板，避免额外的 .rc 资源与中文编码问题。
    std::vector<unsigned char> buffer;
    appendTemplateU32(&buffer, DS_MODALFRAME | DS_SETFONT | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU);
    appendTemplateU32(&buffer, 0);
    appendTemplateU16(&buffer, 7);
    appendTemplateS16(&buffer, 0);
    appendTemplateS16(&buffer, 0);
    appendTemplateS16(&buffer, 226);
    appendTemplateS16(&buffer, 104);
    appendTemplateU16(&buffer, 0);
    appendTemplateU16(&buffer, 0);
    appendTemplateText(&buffer, L"保存项目");
    appendTemplateU16(&buffer, 9);
    appendTemplateText(&buffer, L"Microsoft YaHei UI");
    alignTemplateDword(&buffer);

    const unsigned int child = WS_CHILD | WS_VISIBLE;
    const unsigned short static_class = 0x0082;
    const unsigned short edit_class = 0x0081;
    const unsigned short button_class = 0x0080;
    appendTemplateItem(&buffer, child | SS_LEFT, 10, 12, 50, 12, 1004, static_class, L"项目名");
    appendTemplateItem(&buffer, child | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, 66, 10, 148, 15,
                       kSaveProjectNameId, edit_class, L"");
    appendTemplateItem(&buffer, child | SS_LEFT, 10, 40, 50, 12, 1005, static_class, L"保存位置");
    appendTemplateItem(&buffer, child | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, 66, 38, 108, 15,
                       kSaveProjectDirId, edit_class, L"");
    appendTemplateItem(&buffer, child | WS_TABSTOP | BS_PUSHBUTTON, 180, 38, 34, 15, kSaveProjectBrowseId,
                       button_class, L"浏览...");
    appendTemplateItem(&buffer, child | WS_TABSTOP | BS_DEFPUSHBUTTON, 66, 68, 54, 18, IDOK, button_class, L"确定");
    appendTemplateItem(&buffer, child | WS_TABSTOP | BS_PUSHBUTTON, 126, 68, 54, 18, IDCANCEL, button_class, L"取消");
    return buffer;
}

struct SaveProjectDialogParams {
    std::string initial_name;
    std::string initial_dir;
    std::string name;
    std::string dir;
};

INT_PTR CALLBACK saveProjectDialogProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    SaveProjectDialogParams* params =
        reinterpret_cast<SaveProjectDialogParams*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_INITDIALOG: {
            params = reinterpret_cast<SaveProjectDialogParams*>(lparam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(params));
            SetDlgItemTextW(hwnd, kSaveProjectNameId, utf8ToWide(params->initial_name).c_str());
            SetDlgItemTextW(hwnd, kSaveProjectDirId, utf8ToWide(params->initial_dir).c_str());
            SetFocus(GetDlgItem(hwnd, kSaveProjectNameId));
            return TRUE;
        }
        case WM_COMMAND:
            switch (LOWORD(wparam)) {
                case IDOK: {
                    wchar_t name[512] = {};
                    wchar_t dir[1024] = {};
                    GetDlgItemTextW(hwnd, kSaveProjectNameId, name, 512);
                    GetDlgItemTextW(hwnd, kSaveProjectDirId, dir, 1024);
                    params->name = wideToUtf8(name);
                    params->dir = wideToUtf8(dir);
                    EndDialog(hwnd, IDOK);
                    return TRUE;
                }
                case IDCANCEL:
                    EndDialog(hwnd, IDCANCEL);
                    return TRUE;
                case kSaveProjectBrowseId: {
                    wchar_t dir[1024] = {};
                    GetDlgItemTextW(hwnd, kSaveProjectDirId, dir, 1024);
                    std::string chosen;
                    if (pickProjectDirectory(hwnd, wideToUtf8(dir), &chosen)) {
                        SetDlgItemTextW(hwnd, kSaveProjectDirId, utf8ToWide(chosen).c_str());
                    }
                    return TRUE;
                }
                default:
                    break;
            }
            return FALSE;
        case WM_CLOSE:
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        default:
            break;
    }
    return FALSE;
}

bool showSaveProjectDialog(HWND owner, const std::string& initial_name, const std::string& initial_dir,
                           std::string* out_name, std::string* out_dir) {
    // 弹出「项目名 + 保存位置」模态对话框；返回是否确认。
    SaveProjectDialogParams params;
    params.initial_name = initial_name;
    params.initial_dir = initial_dir;
    const std::vector<unsigned char> tmpl = buildSaveProjectTemplate();
    const INT_PTR result = DialogBoxIndirectParamW(
        GetModuleHandleW(nullptr), reinterpret_cast<LPCDLGTEMPLATEW>(const_cast<unsigned char*>(tmpl.data())),
        owner, saveProjectDialogProc, reinterpret_cast<LPARAM>(&params));
    if (result == -1) {
        LOG_FILE_WARN("save project dialog creation failed: {}", static_cast<int>(GetLastError()));
        return false;
    }
    if (result != IDOK) return false;
    if (out_name) *out_name = params.name;
    if (out_dir) *out_dir = params.dir;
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
    sky_last_state_ = world_.sky();
    sky_change_active_ = false;
    sky_selected_ = false;
    sky_icon_hover_ = false;
    const auto& regions = world_.regions().regions();
    active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
    selected_object_id_ = 0;
    selected_light_ = -1;
    sun_selected_ = false;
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

void EditorApp::unloadMapScript() {
    if (map_script_.destroy() != 0) {
        LOG_FILE_ERROR("map script destroy failed: {}", map_script_.lastError());
    }
}

void EditorApp::startMapScriptForActiveMap() {
    if (project_path_.empty() || project_.maps().empty()) return;
    const int index = project_.activeMap();
    if (index < 0 || index >= static_cast<int>(project_.maps().size())) return;
    const std::string map_file = project_.maps()[static_cast<size_t>(index)].resource_path;
    if (map_file.empty()) return;
    const std::filesystem::path script_dir = std::filesystem::u8path(project_path_).parent_path() / "script";
    if (map_script_.setScriptDirectory(script_dir.u8string()) != 0) {
        LOG_FILE_ERROR("map script setup failed: {}", map_script_.lastError());
        return;
    }
    if (map_script_.startMap(map_file) != 0) {
        LOG_FILE_ERROR("map script failed: {}", map_script_.lastError());
    }
}

bool EditorApp::loadMapIntoWorld(int index) {
    if (index < 0 || index >= static_cast<int>(project_.maps().size())) return false;
    unloadMapScript();
    if (world_.loadSceneFromString(project_.maps()[static_cast<size_t>(index)].scene_text) != 0) return false;
    project_.setActiveMap(index);
    map_selector_index_ = index;
    resetAfterWorldLoaded();
    startMapScriptForActiveMap();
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
    unloadMapScript();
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
    unloadMapScript();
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
    startMapScriptForActiveMap();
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

void EditorApp::saveProjectWithDialog() { openProjectDialog(ProjectDialogMode::Save); }

bool EditorApp::saveProjectAsName(const std::string& parent_dir, const std::string& name) {
    const std::string trimmed = trimText(name);
    if (trimmed.empty()) {
        setStatus(tr(Str::StatusNameEmpty));
        return false;
    }
    if (parent_dir.empty()) return false;
    project_.setName(trimmed);
    const std::string folder_name = toPascalCase(trimmed);
    const std::filesystem::path project_dir =
        std::filesystem::u8path(parent_dir) / std::filesystem::u8path(folder_name);
    const std::filesystem::path project_file = project_dir / std::filesystem::u8path(folder_name + ".stgproj");
    std::error_code ec;
    std::filesystem::create_directories(project_dir, ec);
    const std::string path = project_file.u8string();
    if (ec) {
        setStatusTransient(trf(Str::StatusProjectSaveFailed, path.c_str()), 3.0f);
        return false;
    }
    return saveProjectToFile(path);
}

void EditorApp::newProject() {
    unloadMapScript();
    core::World fresh;
    if (fresh.init(world_.terrain().cellsX(), world_.terrain().cellsZ(), world_.terrain().cellSize()) != 0) {
        setStatusTransient(trf(Str::StatusProjectSaveFailed, "new project"), 3.0f);
        return;
    }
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

void EditorApp::loadProjectWithDialog() { openProjectDialog(ProjectDialogMode::Load); }

}  // namespace editor
}  // namespace cec
