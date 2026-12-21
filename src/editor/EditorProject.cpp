#include "app/EditorApp.h"
#include "editor/ProjectModule.h"
#include "editor/ProjectScaffold.h"
#include "editor/EditorActors.h"
#include "editor/PdClassStore.h"
#include "scene/ActorClasses.h"
#include "scene/ColliderComponent.h"
#include "scene/MaterialSlot.h"
#include "scene/StaticMeshComponent.h"
#include "script/MapScript.h"
#include "workbench/ClassEditorWorkbench.h"
#include "workbench/MaterialEditorWorkbench.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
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

namespace detail_editorproject {
std::filesystem::path mapScriptPathFor(const std::filesystem::path& project_dir, const core::Project& project,
                                       const core::ProjectMap& map);
bool ensureMapScriptFile(const std::filesystem::path& project_dir, const core::Project& project,
                         const core::ProjectMap& map, std::string* error);
void removeMapScriptFile(const std::filesystem::path& project_dir, const core::Project& project,
                         const core::ProjectMap& map);
}  // namespace detail_editorproject

void EditorApp::initDefaultProject() {
    project_.clear();
    project_.setName(tr(Str::DefaultProjectName));
    // PD 编辑器默认使用 Z 轴向上（项目设置项，随项目文件保存）。
    project_.setAxisMode(core::AxisMode::ZUp);
    axis_mode_index_ = static_cast<int>(core::AxisMode::ZUp);
    project_.addMap(tr(Str::DefaultMapName), world_.saveSceneToString());
    project_.setActiveMap(0);
    project_.setDefaultMap(project_.maps()[0].name);
    default_map_index_ = 0;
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
    world_.asset_root = project_path_.empty() ? std::string()
        : std::filesystem::u8path(project_path_).parent_path().u8string();
    world_.probes.validate(world_);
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
    redo_stack_.clear();
    dragging_object_ = false;
    dragging_light_ = false;
    light_drag_active_ = false;
    light_drag_undo_ = false;
    dragging_light_radius_ = false;
    light_radius_undo_ = false;
    light_direction_drag_ = false;
    light_direction_drag_moved_ = false;
    light_direction_drag_undo_ = false;
    light_axes_hidden_ = false;
    gizmo_drag_direction_ = false;
    sun_direction_active_ = false;
    sun_drag_ring_ = -1;
    sun_hover_ring_ = -1;
    sun_drag_angle_valid_ = false;
    gizmo_drag_axis_ = -1;
    place_enabled_ = false;
    place_collision_volume_ = false;
    place_custom_class_key_.clear();
    camera_.focus(core::Vec3(0.0f, 20.0f, 0.0f), 305.0f);
    camera_.yaw = -2.35f;
    camera_.pitch = 0.34f;
    camera_.fov_y_deg = 52.0f;
}

bool EditorApp::loadMapIntoWorld(int index) {
    if (index < 0 || index >= static_cast<int>(project_.maps().size())) return false;
    endRunSession();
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
    const std::string scene_text = fresh.saveSceneToString();
    const std::string base = std::string(tr(Str::MapNamePrefix)) + " " +
                             std::to_string(project_.maps().size() + 1);
    const std::string name = project_.makeUniqueMapName(base);
    const int index = project_.addMap(name, scene_text);
    default_map_index_ = project_.defaultMapIndex();
    if (!project_path_.empty()) {
        // 地图脚本与地图文件绑定：新建地图时同步创建默认地图脚本。
        std::string script_error;
        if (!ensureMapScriptFile(std::filesystem::u8path(project_path_).parent_path(), project_,
                                 project_.maps()[static_cast<size_t>(index)], &script_error)) {
            LOG_FILE_WARN("failed to create map script for '{}': {}", name, script_error);
        }
    }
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
    const core::ProjectMap removed_map = project_.maps()[static_cast<size_t>(index)];
    endRunSession();
    if (!project_path_.empty()) {
        // 地图脚本与地图文件绑定：删除地图时同步清理对应的 map_xxxx.pdscript。
        removeMapScriptFile(std::filesystem::u8path(project_path_).parent_path(), project_, removed_map);
    }
    project_.removeMap(index);
    if (!project_.maps().empty() && project_.defaultMap().empty()) {
        const int fallback = project_.defaultMapIndex();
        project_.setDefaultMap(project_.maps()[static_cast<size_t>(fallback)].name);
    }
    default_map_index_ = project_.defaultMapIndex();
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
    const std::string old_name = project_.maps()[static_cast<size_t>(index)].name;
    if (old_name == trimmed) return;
    project_.maps()[static_cast<size_t>(index)].name = trimmed;
    if (project_.defaultMap() == old_name) project_.setDefaultMap(trimmed);
    default_map_index_ = project_.defaultMapIndex();
    refreshMapLabels();
    setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
}

bool EditorApp::saveProjectToFile(const std::string& path) {
    syncActiveMap();
    if (!project_.maps().empty() && project_.defaultMap().empty()) {
        project_.setDefaultMap(project_.maps()[static_cast<size_t>(project_.defaultMapIndex())].name);
    }
    const std::filesystem::path project_file = std::filesystem::u8path(path);
    const std::string stem = project_file.stem().u8string();
    const bool same_file =
        !project_path_.empty() &&
        std::filesystem::u8path(project_path_).lexically_normal() == project_file.lexically_normal();
    if (!same_file || project_.resourceDirectory().empty()) {
        project_.setResourceDirectory("data");
    }
    if (project_.cppSourceDirectory().empty()) project_.setCppSourceDirectory("cpp_source");
    if (project_.scriptDirectory().empty()) project_.setScriptDirectory("script");
    if (project_.runtimeModule().empty()) {
        const std::string clean_stem = stem.empty() ? std::string("project") : stem;
        project_.setRuntimeModule("build/" + projectTypeKeyFromName(clean_stem) + "_runtime.dll");
    }
    std::string scaffold_error;
    if (!ensureProjectLayout(project_file.parent_path(), project_.name().empty() ? stem : project_.name(),
                             &scaffold_error)) {
        LOG_FILE_WARN("project scaffold failed: {}", scaffold_error);
    }
    if (project_.saveToFile(path) == 0) {
        project_path_ = path;
        // 为尚无绑定脚本的地图补齐默认地图脚本（如新项目默认地图、另存为后的地图）。
        for (const core::ProjectMap& map : project_.maps()) {
            std::string script_error;
            if (!ensureMapScriptFile(project_file.parent_path(), project_, map, &script_error)) {
                LOG_FILE_WARN("failed to create map script for '{}': {}", map.name, script_error);
            }
        }
        setStatusTransient(trf(Str::StatusProjectSaved, path.c_str()), 3.0f);
        return true;
    }
    setStatusTransient(trf(Str::StatusProjectSaveFailed, path.c_str()), 3.0f);
    return false;
}

void EditorApp::loadProjectResourcesFor(const std::filesystem::path& project_dir, const core::Project& project,
                                        std::string* out_error) {
    clearProjectScriptClasses();
    std::string module_error;
    std::string script_error;
    const bool module_ok = project_module_.load(project_dir, project, &module_error);
    if (!module_ok) {
        LOG_FILE_WARN("project module load failed: {}", module_error);
    }
    const bool scripts_ok = loadProjectScriptClasses(project_dir, project, &script_error);
    if (!scripts_ok) LOG_FILE_WARN("project script classes load warning/error: {}", script_error);
    std::string material_script_error;
    if (!loadProjectMaterialNodeScripts(project_dir, project, &material_script_error) &&
        !material_script_error.empty()) {
        LOG_FILE_WARN("project material node scripts load warning: {}", material_script_error);
    }
    reloadProjectClassOverrides(project_dir, project);
    std::string combined;
    if (!module_error.empty()) combined = module_error;
    if (!script_error.empty()) {
        if (!combined.empty()) combined += "; ";
        combined += script_error;
    }
    if (out_error) *out_error = combined;
}

std::shared_ptr<core::Actor> EditorApp::createActorForClass(const std::string& type_key) {
    return createActorForClassImpl(type_key, true);
}

namespace detail_editorproject {

bool scriptValueToVec3(const core::ScriptValue& value, core::Vec3* out) {
    if (!out || !value.isArray()) return false;
    const std::vector<core::ScriptValue>& items = value.asArray();
    if (items.size() < 3) return false;
    if (!items[0].isNumber() || !items[1].isNumber() || !items[2].isNumber()) return false;
    *out = core::Vec3(static_cast<float>(items[0].asDouble()), static_cast<float>(items[1].asDouble()),
                      static_cast<float>(items[2].asDouble()));
    return true;
}

bool readScriptVec3Field(const core::ScriptInterpreter& interpreter, const core::ScriptValue& instance,
                         std::initializer_list<const char*> names, core::Vec3* out) {
    for (const char* name : names) {
        core::ScriptValue value;
        if (!name || !interpreter.getInstanceField(instance, name, &value)) continue;
        if (scriptValueToVec3(value, out)) return true;
    }
    return false;
}

bool readScriptVec3FieldName(const core::ScriptInterpreter& interpreter, const core::ScriptValue& instance,
                             const std::string& name, core::Vec3* out) {
    core::ScriptValue value;
    if (!interpreter.getInstanceField(instance, name, &value)) return false;
    return scriptValueToVec3(value, out);
}

// 兼容旧字段名（<component>_offset 等）与新字段名（<component>.offset）。
bool readScriptVec3ComponentField(const core::ScriptInterpreter& interpreter, const core::ScriptValue& instance,
                                  const std::string& component_name, const std::string& field,
                                  core::Vec3* out) {
    return readScriptVec3FieldName(interpreter, instance, component_name + "." + field, out) ||
           readScriptVec3FieldName(interpreter, instance, component_name + "_" + field, out);
}

// 将类编辑器中保存的组件参数（<component>.offset/.rotation/.scale/.mesh）应用到脚本类 Actor。
void applyScriptComponentParams(const core::ScriptInterpreter& interpreter, const core::ScriptValue& instance,
                                core::Actor& actor) {
    if (!instance.isObject()) return;
    for (const std::shared_ptr<core::Component>& component_ptr : actor.components()) {
        core::Component* component = component_ptr.get();
        if (!component || component->name().empty()) continue;
        const std::string& name = component->name();
        core::Vec3 value;
        if (readScriptVec3ComponentField(interpreter, instance, name, "offset", &value)) {
            component->setLocalOffset(value);
        }
        if (readScriptVec3ComponentField(interpreter, instance, name, "rotation", &value)) {
            component->setLocalRotation(value);
        }
        if (readScriptVec3ComponentField(interpreter, instance, name, "scale", &value)) {
            component->setLocalScale(value);
        }
        core::ScriptValue mesh_value;
        if ((interpreter.getInstanceField(instance, name + ".mesh", &mesh_value) ||
             interpreter.getInstanceField(instance, name + "_mesh", &mesh_value)) &&
            mesh_value.isNumber()) {
            if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
                int kind = static_cast<int>(mesh_value.asInt());
                kind = std::clamp(kind, 0, core::primitiveKindCount() - 1);
                mesh->setMesh(static_cast<core::PrimitiveKind>(kind));
            }
        }
        core::ScriptValue material_value;
        if ((interpreter.getInstanceField(instance, name + ".material", &material_value) ||
             interpreter.getInstanceField(instance, name + "_material", &material_value)) &&
            material_value.isString()) {
            if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
                mesh->material.material_id = material_value.asString();
                mesh->material.clearOverrides();
            }
        }
    }
}

// 将脚本类成员参数初始化（如 default_scale = { 1, 1, 1 };）应用到新建的脚本类 Actor。
void applyScriptActorInitParams(const core::ScriptInterpreter& interpreter, const core::ScriptValue& instance,
                                core::Actor& actor) {
    if (!instance.isObject()) return;
    core::Vec3 value;
    if (readScriptVec3Field(interpreter, instance, {"default_position", "default_positions", "position", "positions"},
                            &value)) {
        actor.setPosition(value);
    }
    if (readScriptVec3Field(interpreter, instance, {"default_rotation", "default_rotations", "rotation", "rotations"},
                            &value)) {
        actor.setRotation(value);
    }
    if (readScriptVec3Field(interpreter, instance, {"default_scale", "default_scales", "scale", "scales"}, &value)) {
        actor.setScale(value);
    }
}

void copyComponentParams(const core::Component& src, core::Component& dst) {
    dst.setLocalOffset(src.localOffset());
    dst.setLocalRotation(src.localRotation());
    dst.setLocalScale(src.localScale());
    if (const auto* src_mesh = dynamic_cast<const core::StaticMeshComponent*>(&src)) {
        if (auto* dst_mesh = dynamic_cast<core::StaticMeshComponent*>(&dst)) {
            dst_mesh->setMesh(src_mesh->mesh());
            dst_mesh->material = src_mesh->material;
            dst_mesh->surface = src_mesh->surface;
        }
    } else if (const auto* src_collider = dynamic_cast<const core::ColliderComponent*>(&src)) {
        if (auto* dst_collider = dynamic_cast<core::ColliderComponent*>(&dst)) {
            dst_collider->setGenerationMode(src_collider->generationMode());
            if (src_collider->hasSourcePrimitive()) dst_collider->setSourcePrimitive(src_collider->sourcePrimitive());
            dst_collider->setLodLevel(src_collider->lodLevel());
            dst_collider->setHullVertexBudget(src_collider->hullVertexBudget());
            dst_collider->setMaxParts(src_collider->maxParts());
            dst_collider->setOverrideVertices(src_collider->overrideVertices());
            dst_collider->setLocalOffset(src_collider->localOffset());
            dst_collider->setLocalRotation(src_collider->localRotation());
            dst_collider->setLocalScale(src_collider->localScale());
            dst_collider->setTrigger(src_collider->trigger());
            dst_collider->setDensity(src_collider->density());
            dst_collider->setFrictionStatic(src_collider->frictionStatic());
            dst_collider->setFrictionDynamic(src_collider->frictionDynamic());
            dst_collider->setRestitution(src_collider->restitution());
            dst_collider->setLayer(src_collider->layer());
            dst_collider->setMask(src_collider->mask());
        }
    }
}

void replaceComponentsFromTemplate(core::Actor& target, const core::Actor& class_template, bool preserve_values) {
    const std::vector<std::shared_ptr<core::Component>>& source_components = class_template.components();
    std::vector<const core::Component*> source_ptrs;
    source_ptrs.reserve(source_components.size());
    for (const std::shared_ptr<core::Component>& component : source_components) {
        source_ptrs.push_back(component.get());
    }
    // 保留旧组件实例以按名称/类型匹配并继承其实例参数。
    const std::vector<std::shared_ptr<core::Component>> old_components = target.components();
    std::vector<bool> old_used(old_components.size(), false);
    auto sameType = [](const core::Component* a, const core::Component* b) {
        if (!a || !b) return false;
        const char* ta = a->typeKey();
        const char* tb = b->typeKey();
        return ta && tb && std::string(ta) == std::string(tb);
    };
    auto findOld = [&](const core::Component* source, size_t source_index) -> const core::Component* {
        if (!source) return nullptr;
        if (!source->name().empty()) {
            for (size_t i = 0; i < old_components.size(); ++i) {
                if (old_used[i] || !old_components[i]) continue;
                if (old_components[i]->name() == source->name() && sameType(old_components[i].get(), source)) {
                    old_used[i] = true;
                    return old_components[i].get();
                }
            }
        }
        if (source_index < old_components.size() && old_components[source_index] &&
            !old_used[source_index] && sameType(old_components[source_index].get(), source)) {
            old_used[source_index] = true;
            return old_components[source_index].get();
        }
        for (size_t i = 0; i < old_components.size(); ++i) {
            if (old_used[i] || !old_components[i]) continue;
            if (sameType(old_components[i].get(), source)) {
                old_used[i] = true;
                return old_components[i].get();
            }
        }
        return nullptr;
    };

    target.clearComponents();
    std::vector<core::Component*> added(source_components.size(), nullptr);
    for (size_t i = 0; i < source_components.size(); ++i) {
        if (!source_components[i]) continue;
        std::shared_ptr<core::Component> copy = source_components[i]->clone();
        if (!copy) continue;
        if (preserve_values) {
            if (const core::Component* old = findOld(source_components[i].get(), i)) {
                copyComponentParams(*old, *copy);
            }
        }
        added[i] = target.addComponent(copy);
    }
    for (size_t i = 0; i < source_components.size(); ++i) {
        if (!added[i] || !source_components[i]) continue;
        const core::Component* parent = source_components[i]->parent();
        if (!parent) continue;
        for (size_t j = 0; j < source_ptrs.size(); ++j) {
            if (source_ptrs[j] != parent) continue;
            if (added[j]) target.attachComponent(added[i], added[j], false);
            break;
        }
    }
}

bool syncActorToClassTemplate(core::Actor& actor, const core::Actor& class_template, const std::string& type_key,
                              bool apply_defaults) {
    if (actor.effectiveTypeKey() != type_key) return false;
    if (apply_defaults) {
        actor.setScale(class_template.scale());
        actor.physics() = class_template.physics();
    }
    replaceComponentsFromTemplate(actor, class_template, !apply_defaults);
    return true;
}

std::string sanitizePackageFileName(const std::string& name) {
    std::string out = name.empty() ? std::string("project") : name;
    for (char& c : out) {
        const unsigned char ch = static_cast<unsigned char>(c);
        if (ch < 32 || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' ||
            c == '?' || c == '*') {
            c = '_';
        }
    }
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    if (out.empty()) out = "project";
    return out;
}

bool copyPackageFile(const std::filesystem::path& src, const std::filesystem::path& dst, std::string* error) {
    std::error_code ec;
    if (!dst.parent_path().empty()) std::filesystem::create_directories(dst.parent_path(), ec);
    if (ec) {
        if (error) *error = "cannot create directory: " + ec.message();
        return false;
    }
    std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        if (error) *error = "cannot copy '" + src.u8string() + "': " + ec.message();
        return false;
    }
    return true;
}

bool copyPackageDirectory(const std::filesystem::path& src, const std::filesystem::path& dst, std::string* error) {
    std::error_code ec;
    if (!std::filesystem::is_directory(src, ec)) return true;
    std::filesystem::create_directories(dst, ec);
    if (ec) {
        if (error) *error = "cannot create directory: " + ec.message();
        return false;
    }
    for (std::filesystem::recursive_directory_iterator it(
             src, std::filesystem::directory_options::skip_permission_denied, ec),
         end;
         !ec && it != end; it.increment(ec)) {
        const std::filesystem::path relative = it->path().lexically_relative(src);
        if (relative.empty()) continue;
        const std::filesystem::path target = dst / relative;
        std::error_code entry_ec;
        if (it->is_directory(entry_ec)) {
            std::filesystem::create_directories(target, entry_ec);
        } else if (it->is_regular_file(entry_ec)) {
            std::filesystem::create_directories(target.parent_path(), entry_ec);
            if (!entry_ec) {
                std::filesystem::copy_file(it->path(), target, std::filesystem::copy_options::overwrite_existing,
                                           entry_ec);
            }
        }
        if (entry_ec) {
            if (error) *error = "cannot copy '" + it->path().u8string() + "': " + entry_ec.message();
            return false;
        }
    }
    if (ec) {
        if (error) *error = ec.message();
        return false;
    }
    return true;
}

std::filesystem::path mapScriptPathFor(const std::filesystem::path& project_dir, const core::Project& project,
                                       const core::ProjectMap& map) {
    if (project_dir.empty()) return std::filesystem::path();
    std::string script_resource = map.resource_path;
    if (script_resource.empty()) {
        script_resource = "maps/" + core::mapFileStemForName(map.name) + ".stgmap";
    }
    const std::string script_dir = project.scriptDirectory().empty() ? std::string("script")
                                                                     : project.scriptDirectory();
    return project_dir / std::filesystem::u8path(script_dir) /
           std::filesystem::u8path(core::MapScript::scriptFileNameForMap(script_resource));
}

bool ensureMapScriptFile(const std::filesystem::path& project_dir, const core::Project& project,
                         const core::ProjectMap& map, std::string* error) {
    const std::filesystem::path script_path = mapScriptPathFor(project_dir, project, map);
    if (script_path.empty()) return true;
    std::error_code ec;
    if (std::filesystem::is_regular_file(script_path, ec)) return true;
    std::filesystem::create_directories(script_path.parent_path(), ec);
    if (ec) {
        if (error) *error = "cannot create script directory: " + ec.message();
        return false;
    }
    std::ofstream out(script_path, std::ios::binary);
    if (!out.is_open()) {
        if (error) *error = "cannot write map script: " + script_path.u8string();
        return false;
    }
    out << "# Generated by PD Creator\n";
    out << "# Map script for \"" << map.name << "\"\n\n";
    out << "package " << core::normalizeScriptPackageName(map.name) << ";\n\n";
    out << "void initMap() {\n}\n\n";
    out << "void gameStart() {\n}\n\n";
    out << "void destroy() {\n}\n";
    if (!out.good()) {
        if (error) *error = "failed to write map script: " + script_path.u8string();
        return false;
    }
    return true;
}

void removeMapScriptFile(const std::filesystem::path& project_dir, const core::Project& project,
                         const core::ProjectMap& map) {
    const std::filesystem::path script_path = mapScriptPathFor(project_dir, project, map);
    if (script_path.empty()) return;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(script_path, ec)) return;
    if (!std::filesystem::remove(script_path, ec) || ec) {
        LOG_FILE_WARN("failed to remove map script '{}': {}", script_path.u8string(), ec.message());
        return;
    }
    LOG_FILE_INFO("removed map script: {}", script_path.u8string());
}

std::filesystem::path resolvePackagedRuntimeModule(const std::filesystem::path& project_dir,
                                                   const core::Project& project, const std::string& project_stem) {
    std::error_code ec;
    if (!project.runtimeModule().empty()) {
        const std::filesystem::path rel = std::filesystem::u8path(project.runtimeModule());
        const std::filesystem::path candidate = rel.is_absolute() ? rel : project_dir / rel;
        if (std::filesystem::is_regular_file(candidate, ec)) return candidate;
    }
    const std::string type_stem = projectTypeKeyFromName(project_stem);
    const std::string names[] = {type_stem + "_runtime.dll", project_stem + "_runtime.dll"};
    for (const std::string& name : names) {
        const std::filesystem::path candidates[] = {
            project_dir / "build" / "Release" / std::filesystem::u8path(name),
            project_dir / "build" / std::filesystem::u8path(name),
            project_dir / "build" / "Debug" / std::filesystem::u8path(name),
        };
        for (const std::filesystem::path& candidate : candidates) {
            if (std::filesystem::is_regular_file(candidate, ec)) return candidate;
        }
    }
    return std::filesystem::path();
}

}  // namespace detail_editorproject
using namespace detail_editorproject;

void EditorApp::applyClassTemplateToInstances(const std::string& type_key, const core::Actor& class_template,
                                              bool apply_defaults) {
    if (type_key.empty() || project_.maps().empty()) return;
    syncActiveMap();
    bool active_changed = false;
    for (const std::shared_ptr<core::Actor>& actor : world_.actors()) {
        if (actor && syncActorToClassTemplate(*actor, class_template, type_key, apply_defaults)) active_changed = true;
    }
    if (active_changed) syncActiveMap();
    const int active_index = project_.activeMap();
    for (int i = 0; i < static_cast<int>(project_.maps().size()); ++i) {
        if (i == active_index) continue;
        core::World temp_world;
        if (temp_world.init(world_.terrain().cellsX(), world_.terrain().cellsZ(), world_.terrain().cellSize()) != 0) {
            continue;
        }
        temp_world.setActorFactory([this](const std::string& key) { return createActorForClass(key); });
        if (temp_world.loadSceneFromString(project_.maps()[static_cast<size_t>(i)].scene_text) != 0) continue;
        bool changed = false;
        for (const std::shared_ptr<core::Actor>& actor : temp_world.actors()) {
            if (actor && syncActorToClassTemplate(*actor, class_template, type_key, apply_defaults)) changed = true;
        }
        if (changed) {
            project_.maps()[static_cast<size_t>(i)].scene_text = temp_world.saveSceneToString();
        }
    }
}

std::shared_ptr<core::Actor> EditorApp::createActorForClassImpl(const std::string& type_key, bool legacy_actor_mapping) {
    std::shared_ptr<core::Actor> actor;
    if (legacy_actor_mapping && type_key == "actor") {
        actor = createEditorActorForType(type_key);
    } else {
        core::ensureBuiltinActorClasses();
        if (core::findActorClass(type_key)) actor = core::createDefaultActorForClass(type_key);
        if (!actor) actor = createEditorActorForType(type_key);
    }
    if (!actor || project_path_.empty()) return actor;

    // 从最顶层基类到当前类依次应用 .pdscript 内嵌的 pdclass 数据：父类默认参数与自有组件先应用，再覆盖/追加当前类。
    std::vector<std::string> chain;
    std::set<std::string> visited;
    std::string current = type_key;
    while (!current.empty() && !visited.count(current)) {
        visited.insert(current);
        chain.push_back(current);
        const core::ActorClassInfo* info = core::findActorClass(current);
        if (!info || info->base_type_key.empty()) break;
        std::string next = info->base_type_key;
        if (!core::findActorClass(next)) {
            const core::ActorClassInfo* found = nullptr;
            for (const core::ActorClassInfo& candidate : core::listActorClasses()) {
                if (candidate.display_name == next || candidate.type_key == next) {
                    found = &candidate;
                    break;
                }
            }
            if (!found) break;
            next = found->type_key;
        }
        current = next;
    }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const core::ActorClassInfo* info = core::findActorClass(*it);
        if (!info || info->source != core::ActorClassSource::PdScript || info->source_path.empty()) continue;
        PdClassData data;
        const std::string script_class = info->display_name.empty() ? info->type_key : info->display_name;
        if (readPdScriptClassData(std::filesystem::u8path(info->source_path), script_class, &data)) {
            applyPdClassToActor(*actor, data);
        }
    }

    // 脚本类（新 pdclass 语法）：在编辑器创建/放置/类模板实例化时执行脚本 init()，
    // 让强类型组件字段通过 $::addComponent 挂到 Actor 上（StaticMeshComponent 默认 mesh 为 Cube），
    // 从而使类编辑器与主视口都能看到并预览组件。
    const core::ActorClassInfo* script_info = core::findActorClass(type_key);
    if (script_info && script_info->source == core::ActorClassSource::PdScript && !script_info->source_path.empty()) {
        if (core::ScriptInterpreter* interpreter = projectScriptInterpreter()) {
            core::ScriptValue instance;
            const std::string script_class =
                script_info->display_name.empty() ? script_info->type_key : script_info->display_name;
            if (interpreter->createClassInstance(script_class, actor.get(), "Actor", &instance) != 0) {
                LOG_FILE_WARN("script class '{}' instance create failed: {}", script_class,
                              interpreter->lastError());
            } else {
                applyScriptActorInitParams(*interpreter, instance, *actor);
                if (interpreter->callClassMethod(instance, "init") != 0) {
                    LOG_FILE_WARN("script class '{}' init failed: {}", script_class, interpreter->lastError());
                }
                applyScriptComponentParams(*interpreter, instance, *actor);
            }
        }
    }
    return actor;
}

void EditorApp::syncProjectClassOverridesToInstances(const std::filesystem::path& project_dir, bool apply_defaults) {
    (void)project_dir;
    core::ensureBuiltinActorClasses();
    const std::vector<core::ActorClassInfo> classes = core::listActorClasses();
    for (const core::ActorClassInfo& info : classes) {
        if (info.type_key.empty() || info.source != core::ActorClassSource::PdScript || info.source_path.empty()) {
            continue;
        }
        std::shared_ptr<core::Actor> class_template = createActorForClassImpl(info.type_key, false);
        if (!class_template) continue;
        // 读档时只同步组件结构，保留场景中每实例自定义的位置/缩放/颜色/物理参数；
        // 手动重新加载资源时同时应用类默认参数。
        applyClassTemplateToInstances(info.type_key, *class_template, apply_defaults);
    }
    ++class_definition_revision_;
}

std::vector<std::string> EditorApp::collectClassSubclasses(const std::string& type_key) const {
    std::vector<std::string> result;
    core::ensureBuiltinActorClasses();
    const core::ActorClassInfo* target = core::findActorClass(type_key);
    if (!target) return result;
    const std::string target_name = target->display_name.empty() ? target->type_key : target->display_name;
    const std::vector<core::ActorClassInfo> classes = core::listActorClasses();
    for (const core::ActorClassInfo& info : classes) {
        if (info.type_key == type_key) continue;
        if (info.source == core::ActorClassSource::EngineCpp || info.source == core::ActorClassSource::EditorCpp) {
            continue;
        }
        std::string current = info.base_type_key;
        std::set<std::string> visited;
        bool derives = false;
        while (!current.empty() && !visited.count(current)) {
            visited.insert(current);
            if (current == target->type_key || current == target_name) {
                derives = true;
                break;
            }
            const core::ActorClassInfo* base = core::findActorClass(current);
            if (!base) {
                for (const core::ActorClassInfo& candidate : classes) {
                    if (candidate.type_key == current || candidate.display_name == current) {
                        base = &candidate;
                        break;
                    }
                }
            }
            if (!base) break;
            current = base->base_type_key;
        }
        if (derives) result.push_back(info.type_key);
    }
    std::sort(result.begin(), result.end());
    return result;
}

void EditorApp::deleteClassesByTypeKeys(const std::vector<std::string>& type_keys) {
    core::ensureBuiltinActorClasses();
    if (type_keys.empty()) return;
    const std::filesystem::path project_dir =
        project_path_.empty() ? std::filesystem::path() : std::filesystem::u8path(project_path_).parent_path();
    std::string error;
    bool removed_any = false;
    bool removed_project_cpp = false;
    std::string primary_display;

    for (const std::string& type_key : type_keys) {
        const core::ActorClassInfo* found = core::findActorClass(type_key);
        if (!found) continue;
        const core::ActorClassInfo info = *found;
        const std::string display_name = info.display_name.empty() ? info.type_key : info.display_name;
        if (primary_display.empty()) primary_display = display_name;

        if (info.source == core::ActorClassSource::PdScript) {
            std::filesystem::path script_path = std::filesystem::u8path(info.source_path);
            if (script_path.is_relative() && !project_dir.empty()) script_path = project_dir / script_path;
            std::error_code ec;
            if (!script_path.empty() && std::filesystem::is_regular_file(script_path, ec)) {
                if (std::filesystem::remove(script_path, ec)) {
                    removed_any = true;
                } else if (ec && error.empty()) {
                    error = ec.message();
                }
            } else if (error.empty()) {
                error = "script file not found: " + script_path.u8string();
            }
        } else if (info.source == core::ActorClassSource::ProjectCpp) {
            if (project_dir.empty()) {
                if (error.empty()) error = "no project";
                continue;
            }
            std::filesystem::path header =
                project_dir / "cpp_source" / "include" / std::filesystem::u8path(display_name + ".h");
            std::filesystem::path source =
                project_dir / "cpp_source" / "src" / std::filesystem::u8path(display_name + ".cpp");
            std::error_code ec;
            if (!std::filesystem::is_regular_file(header, ec)) {
                const std::filesystem::path old_header = project_dir / "cpp_source" / "include" / "project" /
                                                         std::filesystem::u8path(display_name + ".h");
                if (std::filesystem::is_regular_file(old_header, ec)) header = old_header;
            }
            bool removed_this = false;
            if (std::filesystem::is_regular_file(header, ec)) {
                if (std::filesystem::remove(header, ec)) removed_this = true;
                else if (ec && error.empty()) error = ec.message();
            }
            if (std::filesystem::is_regular_file(source, ec)) {
                if (std::filesystem::remove(source, ec)) removed_this = true;
                else if (ec && error.empty()) error = ec.message();
            }
            if (removed_this) {
                removed_any = true;
                removed_project_cpp = true;
            } else if (error.empty()) {
                error = "source files not found: " + display_name;
            }
        } else if (error.empty()) {
            error = "unsupported class source";
        }
    }

    if (removed_any && error.empty()) {
        if (removed_project_cpp && !project_dir.empty()) {
            const std::filesystem::path bat = project_dir / "InitEnv.bat";
            std::error_code ec;
            if (std::filesystem::is_regular_file(bat, ec)) {
                const std::filesystem::path build_log = project_dir / "build" / "class_build.log";
                std::filesystem::create_directories(build_log.parent_path(), ec);
                const std::wstring command = L"cmd.exe /c \"\"" + bat.wstring() + L"\" build Release > \"" +
                                             build_log.wstring() + L"\" 2>&1\"";
                const int code = _wsystem(command.c_str());
                if (code != 0) error = "project build failed (exit code " + std::to_string(code) + ")";
            }
        }
        if (error.empty()) reloadProjectResources();
    }

    if (removed_any && error.empty()) {
        setStatusTransient(trf(Str::StatusClassDeleted, primary_display.c_str()), 3.0f);
    } else {
        setStatusTransient(trf(Str::StatusClassDeleteFailed, error.empty() ? "unknown error" : error.c_str()), 5.0f);
    }
}

void EditorApp::packageProject() {
    auto fail = [this](const std::string& message) {
        LOG_FILE_WARN("package project failed: {}", message);
        setStatusTransient(trf(Str::StatusPackageFailed, message.c_str()), 6.0f);
    };
    if (project_path_.empty()) {
        setStatusTransient(tr(Str::StatusPackageNoProject), 4.0f);
        return;
    }
    if (active_workbench_ == WorkbenchKind::ClassEditor && class_editor_workbench_) {
        class_editor_workbench_->persistClassData();
    }
    if (!saveProjectToFile(project_path_)) {
        fail("failed to save project");
        return;
    }

    const std::filesystem::path project_file = std::filesystem::u8path(project_path_);
    const std::filesystem::path project_dir = project_file.parent_path();
    const std::string project_stem = project_file.stem().u8string();
    const std::string package_name = sanitizePackageFileName(project_stem);
    std::error_code ec;

    // 先构建项目 C++ 运行库，确保打包内 DLL 与源码一致。
    const std::filesystem::path init_env = project_dir / "InitEnv.bat";
    if (std::filesystem::is_regular_file(init_env, ec)) {
        const std::filesystem::path build_log = project_dir / "build" / "package_build.log";
        std::filesystem::create_directories(build_log.parent_path(), ec);
        const std::wstring command = L"cmd.exe /c \"\"" + init_env.wstring() + L"\" build Release > \"" +
                                     build_log.wstring() + L"\" 2>&1\"";
        const int code = _wsystem(command.c_str());
        if (code != 0) {
            fail("project build failed (exit code " + std::to_string(code) + ")");
            return;
        }
    }
    const std::filesystem::path runtime_src = resolvePackagedRuntimeModule(project_dir, project_, project_stem);
    if (runtime_src.empty()) {
        fail("project runtime module not found");
        return;
    }
    if (project_.maps().empty()) {
        fail("project has no maps");
        return;
    }
    const int default_index = project_.defaultMapIndex();
    const core::ProjectMap& default_map = project_.maps()[static_cast<size_t>(default_index)];
    const std::string map_resource = default_map.resource_path;
    if (map_resource.empty()) {
        fail("default scene resource path is empty");
        return;
    }

    wchar_t module_path[MAX_PATH] = {};
    const DWORD module_length = GetModuleFileNameW(nullptr, module_path, MAX_PATH);
    if (module_length == 0 || module_length >= MAX_PATH) {
        fail("cannot locate executable");
        return;
    }
    const std::filesystem::path editor_exe = std::filesystem::path(module_path);
    const std::filesystem::path exe_dir = editor_exe.parent_path();
    const std::filesystem::path runtime_exe = exe_dir / L"StgRuntime.exe";
    if (!std::filesystem::is_regular_file(runtime_exe, ec)) {
        fail("runtime executable not found (StgRuntime.exe)");
        return;
    }
    const std::filesystem::path core_dll = exe_dir / L"cec_core.dll";
    if (!std::filesystem::is_regular_file(core_dll, ec)) {
        fail("cec_core.dll not found next to executable");
        return;
    }

    const std::filesystem::path out_dir = project_dir / "package" / (package_name + "_win64");
    std::filesystem::remove_all(out_dir, ec);
    if (ec) {
        fail("cannot clean package directory: " + ec.message());
        return;
    }
    std::filesystem::create_directories(out_dir, ec);
    if (ec) {
        fail("cannot create package directory: " + ec.message());
        return;
    }

    std::string error;
    if (!copyPackageFile(runtime_exe, out_dir / std::filesystem::u8path(package_name + ".exe"), &error) ||
        !copyPackageFile(core_dll, out_dir / "cec_core.dll", &error)) {
        fail(error);
        return;
    }
    // 附带 MSVC 运行库，保证干净机器可直接运行。
    wchar_t system_dir_buffer[MAX_PATH] = {};
    const UINT system_dir_length = GetSystemDirectoryW(system_dir_buffer, MAX_PATH);
    const std::filesystem::path system_dir =
        (system_dir_length > 0 && system_dir_length < MAX_PATH) ? std::filesystem::path(system_dir_buffer)
                                                                : std::filesystem::path();
    const wchar_t* vc_runtime_dlls[] = {L"vcruntime140.dll", L"vcruntime140_1.dll", L"msvcp140.dll",
                                        L"msvcp140_1.dll", L"msvcp140_2.dll", L"msvcp140_atomic_wait.dll",
                                        L"msvcp140_codecvt_ids.dll", L"concrt140.dll"};
    for (const wchar_t* dll_name : vc_runtime_dlls) {
        std::filesystem::path dll_src = exe_dir / dll_name;
        if (!std::filesystem::is_regular_file(dll_src, ec)) {
            dll_src = system_dir / dll_name;
        }
        if (std::filesystem::is_regular_file(dll_src, ec)) {
            if (!copyPackageFile(dll_src, out_dir / dll_src.filename(), &error)) {
                fail(error);
                return;
            }
        }
    }

    // 复制项目资源（跳过编译输出、C++ 源码、日志与项目文件本身）。
    const std::set<std::string> skip_dirs = {"build", "cpp_source", "package", "dist", ".git",
                                             ".vs",    ".vscode",    "CMakeFiles"};
    for (std::filesystem::directory_iterator it(
             project_dir, std::filesystem::directory_options::skip_permission_denied, ec),
         end;
         !ec && it != end; it.increment(ec)) {
        const std::filesystem::path entry_path = it->path();
        const std::string entry_name = entry_path.filename().u8string();
        std::error_code entry_ec;
        if (it->is_directory(entry_ec)) {
            if (skip_dirs.count(entry_name)) continue;
            if (!copyPackageDirectory(entry_path, out_dir / entry_path.filename(), &error)) {
                fail(error);
                return;
            }
        } else if (it->is_regular_file(entry_ec)) {
            const std::string ext = entry_path.extension().u8string();
            if (entry_name == "InitEnv.bat" || entry_name == "CMakeLists.txt" || entry_name == ".gitignore" ||
                entry_name == "packed_project.txt" || entry_name == "crash_log.txt" || ext == ".stgproj" ||
                ext == ".bak" || ext == ".log") {
                continue;
            }
            if (!copyPackageFile(entry_path, out_dir / entry_path.filename(), &error)) {
                fail(error);
                return;
            }
        }
    }
    if (ec) {
        fail(ec.message());
        return;
    }

    const std::filesystem::path runtime_dst = out_dir / runtime_src.filename();
    if (!copyPackageFile(runtime_src, runtime_dst, &error)) {
        fail(error);
        return;
    }

    // 写入运行时配置：默认场景、资源目录、运行库与轴模式；不打包 .stgproj 项目文件。
    const std::string project_name = project_.name().empty() ? project_stem : project_.name();
    const std::string data_dir = project_.resourceDirectory().empty() ? std::string("data")
                                                                     : project_.resourceDirectory();
    const std::string script_dir = project_.scriptDirectory().empty() ? std::string("script")
                                                                     : project_.scriptDirectory();
    const std::string window_title = project_name + " - " + default_map.name;
    {
        std::ofstream config(out_dir / "runtime_config.txt", std::ios::binary);
        if (!config.is_open()) {
            fail("cannot write runtime config");
            return;
        }
        config << "name " << std::quoted(project_name) << "\n";
        config << "title " << std::quoted(window_title) << "\n";
        config << "data " << std::quoted(data_dir) << "\n";
        config << "script " << std::quoted(script_dir) << "\n";
        config << "runtime_module " << std::quoted(runtime_src.filename().u8string()) << "\n";
        config << "map " << std::quoted(map_resource) << "\n";
        config << "axis_mode " << std::quoted(core::axisModeKey(project_.axisMode())) << "\n";
        if (!config.good()) {
            fail("cannot write runtime config");
            return;
        }
    }

    LOG_FILE_INFO("project packaged to {}", out_dir.u8string());
    setStatusTransient(trf(Str::StatusPackageComplete, out_dir.u8string().c_str()), 6.0f);
}

void EditorApp::reloadProjectResources() {
    if (project_path_.empty()) {
        setStatus(tr(Str::StatusReloadNoProject));
        return;
    }
    syncActiveMap();
    const std::string scene_snapshot = world_.saveSceneToString();
    const std::filesystem::path project_dir = std::filesystem::u8path(project_path_).parent_path();
    endRunSession();
    if (class_editor_workbench_) class_editor_workbench_->resetTemplate();
    if (active_workbench_ != WorkbenchKind::Main) switchWorkbench(WorkbenchKind::Main);
    // 卸载旧 DLL 前必须销毁可能引用其 vtable/代码的所有 Actor 实例。
    world_.actors().clear();
    project_module_.unload();
    clearProjectScriptClasses();
    std::string error;
    loadProjectResourcesFor(project_dir, project_, &error);
    if (world_.loadSceneFromString(scene_snapshot) != 0) {
        LOG_FILE_ERROR("failed to restore scene after reloading project resources");
    }
    syncProjectClassOverridesToInstances(project_dir, true);
    resetAfterWorldLoaded();
    reloadMaterials();
    refreshMapLabels();
    if (error.empty()) {
        setStatusTransient(tr(Str::StatusReloaded), 4.0f);
    } else {
        setStatusTransient(trf(Str::StatusReloadFailed, error.c_str()), 6.0f);
    }
}

bool EditorApp::loadProjectFromFile(const std::string& path, const std::string& preferred_map) {
    core::Project loaded;
    std::string load_error;
    if (loaded.loadFromFile(path, &load_error) != 0) {
        if (load_error.empty()) load_error = "invalid project file: " + path;
        LOG_FILE_ERROR("project load failed: {} ({})", path, load_error);
        setStatusTransient(trf(Str::StatusProjectLoadFailed, load_error.c_str()), 5.0f);
        showErrorDialog(path, load_error);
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
    endRunSession();
    if (class_editor_workbench_) class_editor_workbench_->resetTemplate();
    if (active_workbench_ != WorkbenchKind::Main) switchWorkbench(WorkbenchKind::Main);
    // 卸载/切换项目动态库前先清空旧场景 Actor，避免旧实例引用旧 DLL 代码。
    world_.actors().clear();
    project_module_.unload();
    clearProjectScriptClasses();
    loaded.setActiveMap(active);
    if (!loaded.maps().empty() && loaded.defaultMap().empty()) {
        loaded.setDefaultMap(loaded.maps()[static_cast<size_t>(loaded.defaultMapIndex())].name);
    }
    project_ = loaded;
    project_path_ = path;
    const std::filesystem::path project_dir = std::filesystem::u8path(path).parent_path();
    std::string resource_error;
    loadProjectResourcesFor(project_dir, loaded, &resource_error);
    if (world_.loadSceneFromString(project_.maps()[static_cast<size_t>(active)].scene_text) != 0) {
        const core::ProjectMap& active_map = project_.maps()[static_cast<size_t>(active)];
        std::string reason = "active map scene data is incomplete: " + active_map.name;
        if (!active_map.resource_path.empty()) reason += " (" + active_map.resource_path + ")";
        LOG_FILE_ERROR("project active map load failed: {} ({})", path, reason);
        setStatusTransient(trf(Str::StatusProjectLoadFailed, reason.c_str()), 5.0f);
        showErrorDialog(path, reason);
        return false;
    }
    syncProjectClassOverridesToInstances(project_dir, false);
    axis_mode_index_ = static_cast<int>(project_.axisMode());
    default_map_index_ = project_.defaultMapIndex();
    map_selector_index_ = active;
    resetAfterWorldLoaded();
    reloadMaterials();
    refreshMapLabels();
    if (!resource_error.empty()) {
        setStatusTransient(trf(Str::StatusProjectLoadedWithWarning, path.c_str(), resource_error.c_str()), 5.0f);
    } else {
        setStatusTransient(trf(Str::StatusProjectLoaded, path.c_str()), 3.0f);
    }
    return true;
}

void EditorApp::saveProject() {
    if (active_workbench_ == WorkbenchKind::ClassEditor && class_editor_workbench_) {
        class_editor_workbench_->persistClassData();
    }
    if (material_editor_workbench_) material_editor_workbench_->persistMaterialData();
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
    endRunSession();
    if (class_editor_workbench_) class_editor_workbench_->resetTemplate();
    if (active_workbench_ != WorkbenchKind::Main) switchWorkbench(WorkbenchKind::Main);
    world_.actors().clear();
    project_module_.unload();
    clearProjectScriptClasses();
    core::World fresh;
    if (fresh.init(world_.terrain().cellsX(), world_.terrain().cellsZ(), world_.terrain().cellSize()) != 0) {
        setStatusTransient(trf(Str::StatusProjectSaveFailed, "new project"), 3.0f);
        return;
    }
    const std::string scene_text = fresh.saveSceneToString();
    project_.clear();
    project_.setName(tr(Str::DefaultProjectName));
    project_.setAxisMode(core::AxisMode::ZUp);
    axis_mode_index_ = static_cast<int>(core::AxisMode::ZUp);
    project_.addMap(tr(Str::DefaultMapName), scene_text);
    project_.setActiveMap(0);
    project_.setDefaultMap(project_.maps()[0].name);
    default_map_index_ = 0;
    project_path_.clear();
    map_selector_index_ = 0;
    reloadMaterials();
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
