#include "editor/EditorDocument.h"
#include "editor/EditorProjectDetail.h"
#include "editor/EditorContext.h"
#include "editor/EditorHistory.h"
#include "editor/EditorViewState.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorStatus.h"
#include "editor/ProjectModule.h"
#include "editor/ProjectScaffold.h"
#include "editor/EditorActors.h"
#include "editor/PdClassStore.h"
#include "scene/ActorClasses.h"
#include "scene/ColliderComponent.h"
#include "scene/MaterialSlot.h"
#include "scene/StaticMeshComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/SoundSourceComponent.h"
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

EditorDocument::Context::Context(EditorContext& ctx)
    :       history(ctx.history),
      project_workflow(ctx.project_workflow),
      status(ctx.status),
      view(ctx.view),
      window(ctx.window),
      workbench_runtime(ctx.workbench_runtime) {}

void EditorDocument::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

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

bool pickDocumentFile(HWND owner, bool save, const std::string& initial, std::string* out_path,
                      const wchar_t* filter, const wchar_t* extension, const wchar_t* directory) {
    wchar_t buffer[1024] = {};
    if (!initial.empty()) {
        const std::wstring wide = utf8ToWide(initial);
        const size_t copy_len = std::min(wide.size(), static_cast<size_t>(1023));
        std::memcpy(buffer, wide.c_str(), copy_len * sizeof(wchar_t));
        buffer[copy_len] = L'\0';
    }
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrInitialDir = directory;
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = buffer;
    ofn.nMaxFile = 1024;
    ofn.lpstrDefExt = extension;
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    ofn.Flags |= save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST;
    const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (!ok) return false;
    if (out_path) *out_path = wideToUtf8(buffer);
    return true;
}

bool pickProjectFile(HWND owner, bool save, const std::string& initial, std::string* out_path) {
    const wchar_t kFilter[] = L"PDCreator Project (*.stgproj)\0*.stgproj\0All Files (*.*)\0*.*\0\0";
    return pickDocumentFile(owner, save, initial, out_path, kFilter, L"stgproj", nullptr);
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

void EditorDocument::chooseMeshAsset(core::StaticMeshComponent& mesh) {
    if (world_.asset_root.empty()) {
        ctx_->status.setStatus(pick("请先保存工程再选择网格。", "Save the project before choosing a mesh."));
        return;
    }
    namespace fs = std::filesystem;
    const fs::path root = fs::u8path(world_.asset_root);
    const std::string resource_dir =
        project_.resourceDirectory().empty() ? std::string("data") : project_.resourceDirectory();
    fs::path initial_dir = root / fs::u8path(resource_dir) / "meshes";
    std::error_code ec;
    if (!fs::is_directory(initial_dir, ec)) initial_dir = root;
    std::string selected;
    if (!pickDocumentFile(static_cast<HWND>(ctx_->window.handle()), false, {}, &selected,
                          L"Static Mesh (*.pdmesh;*.glb)\0*.pdmesh;*.glb\0All Files (*.*)\0*.*\0\0", L"pdmesh",
                          initial_dir.c_str()))
        return;

    const fs::path relative = fs::relative(fs::u8path(selected), root, ec);
    if (ec || relative.empty() || relative.is_absolute() || *relative.begin() == ".." ||
        (_wcsicmp(relative.extension().c_str(), L".glb") != 0 &&
         _wcsicmp(relative.extension().c_str(), L".pdmesh") != 0)) {
        ctx_->status.setStatus(pick("请选择工程目录内的 .pdmesh 或 .glb 文件。",
                                    "Choose a .pdmesh or .glb file inside the project."));
        return;
    }
    const std::string path = relative.generic_u8string();
    std::string error;
    if (!ctx_->history.setMeshAsset(mesh, path, &error)) {
        ctx_->status.setStatus(std::string(pick("网格加载失败：", "Mesh load failed: ")) + error);
        return;
    }
    ctx_->status.setStatusTransient(std::string(pick("已引用网格：", "Mesh assigned: ")) + path);
}

void EditorDocument::chooseSkeletalMeshAsset(core::SkeletalMeshComponent& mesh) {
    if (world_.asset_root.empty()) {
        ctx_->status.setStatus(pick("请先保存工程再选择骨骼网格体。", "Save the project before choosing a skeletal mesh."));
        return;
    }
    namespace fs = std::filesystem;
    const fs::path root = fs::u8path(world_.asset_root);
    const std::string resource_dir =
        project_.resourceDirectory().empty() ? std::string("data") : project_.resourceDirectory();
    fs::path initial_dir = root / fs::u8path(resource_dir) / "skeletal_meshes";
    std::error_code ec;
    if (!fs::is_directory(initial_dir, ec)) initial_dir = root;
    std::string selected;
    if (!pickDocumentFile(static_cast<HWND>(ctx_->window.handle()), false, {}, &selected,
                          L"Skeletal Mesh (*.pdskel)\0*.pdskel\0All Files (*.*)\0*.*\0\0", L"pdskel",
                          initial_dir.c_str()))
        return;
    const fs::path relative = fs::relative(fs::u8path(selected), root, ec);
    if (ec || relative.empty() || relative.is_absolute() || *relative.begin() == ".." ||
        _wcsicmp(relative.extension().c_str(), L".pdskel") != 0) {
        ctx_->status.setStatus(pick("请选择工程目录内的 .pdskel 文件。",
                                    "Choose a .pdskel file inside the project."));
        return;
    }
    const std::string path = relative.generic_u8string();
    std::string error;
    if (!ctx_->history.setSkeletalMeshAsset(mesh, path, &error)) {
        ctx_->status.setStatus(std::string(pick("骨骼网格体加载失败：", "Skeletal mesh load failed: ")) + error);
        return;
    }
    ctx_->status.setStatusTransient(std::string(pick("已引用骨骼网格体：", "Skeletal mesh assigned: ")) + path);
}

void EditorDocument::chooseAnimationAsset(core::SkeletalMeshComponent& mesh) {
    if (world_.asset_root.empty()) {
        ctx_->status.setStatus(pick("请先保存工程再选择骨骼动作。", "Save the project before choosing an animation."));
        return;
    }
    namespace fs = std::filesystem;
    const fs::path root = fs::u8path(world_.asset_root);
    const std::string resource_dir =
        project_.resourceDirectory().empty() ? std::string("data") : project_.resourceDirectory();
    fs::path initial_dir = root / fs::u8path(resource_dir) / "animations";
    std::error_code ec;
    if (!fs::is_directory(initial_dir, ec)) initial_dir = root;
    std::string selected;
    if (!pickDocumentFile(static_cast<HWND>(ctx_->window.handle()), false, {}, &selected,
                          L"Skeletal Animation (*.pdanim)\0*.pdanim\0All Files (*.*)\0*.*\0\0", L"pdanim",
                          initial_dir.c_str()))
        return;
    const fs::path relative = fs::relative(fs::u8path(selected), root, ec);
    if (ec || relative.empty() || relative.is_absolute() || *relative.begin() == ".." ||
        _wcsicmp(relative.extension().c_str(), L".pdanim") != 0) {
        ctx_->status.setStatus(pick("请选择工程目录内的 .pdanim 文件。",
                                    "Choose a .pdanim file inside the project."));
        return;
    }
    const std::string path = relative.generic_u8string();
    std::string error;
    if (!ctx_->history.setAnimationAsset(mesh, path, &error)) {
        ctx_->status.setStatus(std::string(pick("骨骼动作加载失败：", "Animation load failed: ")) + error);
        return;
    }
    ctx_->status.setStatusTransient(std::string(pick("已引用骨骼动作：", "Animation assigned: ")) + path);
}

void EditorDocument::initDefaultProject() {
    project_.clear();
    project_.setName(tr(Str::DefaultProjectName));
    // PD 编辑器默认使用 Z 轴向上（项目设置项，随项目文件保存）。
    project_.setAxisMode(core::AxisMode::ZUp);

    project_.addMap(tr(Str::DefaultMapName), world_.saveSceneToString());
    project_.setActiveMap(0);
    project_.setDefaultMap(project_.maps()[0].name);

    project_path_.clear();

}

void EditorDocument::syncActiveMap() {
    if (project_.maps().empty()) return;
    int index = project_.activeMap();
    if (index < 0) index = 0;
    if (index >= static_cast<int>(project_.maps().size())) index = static_cast<int>(project_.maps().size()) - 1;
    core::ProjectMap& map = project_.maps()[static_cast<size_t>(index)];
    map.scene_text = world_.saveSceneToString();
    if (!ctx_) return;
    // 项目保存只记录区域与光源辅助显示；视口显示开关属于用户偏好，相机视角属于地图级状态。
    core::ProjectViewState& view_state = project_.viewState();
    view_state.show_regions = ctx_->view.show_regions_;
    view_state.show_light_gizmos = ctx_->view.show_light_gizmos_;
    const EditorCamera& camera = ctx_->view.camera_;
    map.camera_x = camera.target.x;
    map.camera_y = camera.target.y;
    map.camera_z = camera.target.z;
    map.camera_distance = camera.distance;
    map.camera_yaw = camera.yaw;
    map.camera_pitch = camera.pitch;
}







bool EditorDocument::saveProjectToFile(const std::string& path) {
    if (ctx_) ctx_->workbench_runtime.syncWorkbenchTabsToProject();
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
        world_.asset_root = project_file.parent_path().u8string();
        // 为尚无绑定脚本的地图补齐默认地图脚本（如新项目默认地图、另存为后的地图）。
        for (const core::ProjectMap& map : project_.maps()) {
            std::string script_error;
            if (!core::ensureMapScriptFile(project_file.parent_path(), project_, map, &script_error)) {
                LOG_FILE_WARN("failed to create map script for '{}': {}", map.name, script_error);
            }
        }
        ctx_->status.setStatusTransient(trf(Str::StatusProjectSaved, path.c_str()), 3.0f);
        return true;
    }
    ctx_->status.setStatusTransient(trf(Str::StatusProjectSaveFailed, path.c_str()), 3.0f);
    return false;
}

void EditorDocument::loadProjectResourcesFor(const std::filesystem::path& project_dir, const core::Project& project,
                                        std::string* out_error, bool* out_module_registration_failed) {
    clearProjectScriptClasses();
    std::string module_error;
    std::string script_error;
    bool module_registration_failed = false;
    const bool module_ok =
        project_module_.load(project_dir, project, &module_error, &module_registration_failed);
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
    if (out_module_registration_failed) *out_module_registration_failed = module_registration_failed;
}

std::shared_ptr<core::Actor> EditorDocument::createActorForClass(const std::string& type_key) {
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

bool readScriptNumberComponentField(const core::ScriptInterpreter& interpreter, const core::ScriptValue& instance,
                                    const std::string& component_name, const std::string& field, double* out) {
    core::ScriptValue value;
    const bool found = interpreter.getInstanceField(instance, component_name + "." + field, &value) ||
                       interpreter.getInstanceField(instance, component_name + "_" + field, &value);
    if (!found || !value.isNumber()) return false;
    if (out) *out = value.asDouble();
    return true;
}

// 将类编辑器中保存的组件参数（<component>.offset/.rotation/.scale/.mesh 等）应用到脚本类 Actor。
void applyScriptComponentParams(const core::ScriptInterpreter& interpreter, const core::ScriptValue& instance,
                                core::Actor& actor, core::World* mesh_world) {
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
        if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
            core::ScriptValue asset_value;
            if ((interpreter.getInstanceField(instance, name + ".mesh_asset", &asset_value) ||
                 interpreter.getInstanceField(instance, name + "_mesh_asset", &asset_value)) &&
                asset_value.isString()) {
                const std::string& asset_id = asset_value.asString();
                if (asset_id.empty()) {
                    if (!mesh->meshAssetId().empty() || mesh->meshAsset()) mesh->setMesh(mesh->mesh());
                } else if (mesh_world) {
                    std::string error;
                    if (!mesh_world->setMeshAsset(*mesh, asset_id, &error)) {
                        mesh->setMeshResource(nullptr, asset_id);
                        LOG_FILE_WARN("script class mesh asset load failed: {}: {}", asset_id, error);
                    }
                } else {
                    mesh->setMeshResource(nullptr, asset_id);
                }
            }
            std::vector<std::string> material_ids;
            core::ScriptValue materials_value;
            if ((interpreter.getInstanceField(instance, name + ".materials", &materials_value) ||
                 interpreter.getInstanceField(instance, name + "_materials", &materials_value)) &&
                materials_value.isArray()) {
                for (const core::ScriptValue& item : materials_value.asArray()) {
                    if (item.isString()) material_ids.push_back(item.asString());
                }
            }
            if (material_ids.empty()) {
                core::ScriptValue material_value;
                if ((interpreter.getInstanceField(instance, name + ".material", &material_value) ||
                     interpreter.getInstanceField(instance, name + "_material", &material_value)) &&
                    material_value.isString()) {
                    material_ids.push_back(material_value.asString());
                }
            }
            for (size_t i = 0; i < material_ids.size(); ++i) {
                core::MaterialSlot* slot = mesh->materialSlot(static_cast<int>(i));
                if (!slot) break;
                slot->material_id = material_ids[i];
                slot->clearOverrides();
            }
        }
        if (auto* sound = dynamic_cast<core::SoundSourceComponent*>(component)) {
            core::ScriptValue audio_value;
            if ((interpreter.getInstanceField(instance, name + ".audio", &audio_value) ||
                 interpreter.getInstanceField(instance, name + "_audio", &audio_value)) &&
                audio_value.isString()) {
                sound->setAudioAsset(audio_value.asString());
            }
            core::ScriptValue mode_value;
            if ((interpreter.getInstanceField(instance, name + ".mode", &mode_value) ||
                 interpreter.getInstanceField(instance, name + "_mode", &mode_value))) {
                if (mode_value.isString()) {
                    sound->setPlaybackMode(core::soundPlaybackModeFromKey(mode_value.asString()));
                } else if (mode_value.isNumber()) {
                    sound->setPlaybackMode(mode_value.asInt() == 0 ? core::SoundPlaybackMode::Global
                                                                    : core::SoundPlaybackMode::Range);
                }
            }
            double number = 0.0;
            if (readScriptNumberComponentField(interpreter, instance, name, "volume", &number)) {
                sound->setVolume(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "start_offset", &number)) {
                sound->setStartOffset(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "start_delay", &number)) {
                sound->setStartDelay(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "pitch", &number)) {
                sound->setPitch(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "min_distance", &number)) {
                sound->setMinDistance(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "max_distance", &number)) {
                sound->setMaxDistance(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "attenuation", &number)) {
                sound->setAttenuationExponent(static_cast<float>(number));
            }
        } else if (auto* collider = dynamic_cast<core::ColliderComponent*>(component)) {
            double number = 0.0;
            if (readScriptNumberComponentField(interpreter, instance, name, "shape_preset", &number)) {
                collider->setShapePreset(static_cast<core::ColliderShapePreset>(
                    std::clamp(static_cast<int>(number), 0, static_cast<int>(core::ColliderShapePreset::Cylinder))));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "generation_mode", &number)) {
                collider->setGenerationMode(static_cast<core::ColliderGenerationMode>(std::clamp(static_cast<int>(number), 0, 1)));
            }
            double has_source = 0.0;
            double source_primitive = 0.0;
            if (readScriptNumberComponentField(interpreter, instance, name, "has_source_primitive", &has_source) &&
                has_source != 0.0 &&
                readScriptNumberComponentField(interpreter, instance, name, "source_primitive", &source_primitive)) {
                collider->setSourcePrimitive(static_cast<core::PrimitiveKind>(
                    std::clamp(static_cast<int>(source_primitive), 0, core::primitiveKindCount() - 1)));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "lod_level", &number)) {
                collider->setLodLevel(static_cast<int>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "hull_vertex_budget", &number)) {
                collider->setHullVertexBudget(static_cast<int>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "max_parts", &number)) {
                collider->setMaxParts(static_cast<int>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "trigger", &number)) {
                collider->setTrigger(number != 0.0);
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "density", &number)) {
                collider->setDensity(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "friction_static", &number)) {
                collider->setFrictionStatic(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "friction_dynamic", &number)) {
                collider->setFrictionDynamic(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "restitution", &number)) {
                collider->setRestitution(static_cast<float>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "layer", &number)) {
                collider->setLayer(static_cast<unsigned int>(number));
            }
            if (readScriptNumberComponentField(interpreter, instance, name, "mask", &number)) {
                collider->setMask(static_cast<unsigned int>(number));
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
            if (!src_mesh->meshAssetId().empty() || src_mesh->meshAsset()) {
                dst_mesh->setMeshResource(src_mesh->meshAsset(), src_mesh->meshAssetId());
            }
            dst_mesh->surface = src_mesh->surface;
            const int slots = std::min(src_mesh->materialSlotCount(), dst_mesh->materialSlotCount());
            for (int i = 0; i < slots; ++i) {
                const core::MaterialSlot* source_slot = src_mesh->materialSlot(i);
                core::MaterialSlot* destination_slot = dst_mesh->materialSlot(i);
                if (source_slot && destination_slot) *destination_slot = *source_slot;
            }
        }
    } else if (const auto* src_collider = dynamic_cast<const core::ColliderComponent*>(&src)) {
        if (auto* dst_collider = dynamic_cast<core::ColliderComponent*>(&dst)) {
            dst_collider->setGenerationMode(src_collider->generationMode());
            dst_collider->setShapePreset(src_collider->shapePreset());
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
    } else if (const auto* src_sound = dynamic_cast<const core::SoundSourceComponent*>(&src)) {
        if (auto* dst_sound = dynamic_cast<core::SoundSourceComponent*>(&dst)) {
            dst_sound->setAudioAsset(src_sound->audioAsset());
            dst_sound->setPlaybackMode(src_sound->playbackMode());
            dst_sound->setVolume(src_sound->volume());
            dst_sound->setStartOffset(src_sound->startOffset());
            dst_sound->setStartDelay(src_sound->startDelay());
            dst_sound->setPitch(src_sound->pitch());
            dst_sound->setMinDistance(src_sound->minDistance());
            dst_sound->setMaxDistance(src_sound->maxDistance());
            dst_sound->setAttenuationExponent(src_sound->attenuationExponent());
            dst_sound->setAutoPlay(src_sound->autoPlay());
            dst_sound->setLoop(src_sound->loop());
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
                bool mesh_type_changed = false;
                if (const auto* new_mesh = dynamic_cast<const core::StaticMeshComponent*>(source_components[i].get())) {
                    if (const auto* old_mesh = dynamic_cast<const core::StaticMeshComponent*>(old)) {
                        mesh_type_changed = new_mesh->mesh() != old_mesh->mesh() ||
                                            new_mesh->meshAssetId() != old_mesh->meshAssetId();
                    }
                }
                if (mesh_type_changed) {
                    // 类编辑器中修改了组件网格体类型：所有实例都改用新网格体及其默认材质，
                    // 仅保留实例自身的局部变换。
                    copy->setLocalOffset(old->localOffset());
                    copy->setLocalRotation(old->localRotation());
                    copy->setLocalScale(old->localScale());
                } else {
                    copyComponentParams(*old, *copy);
                }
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

void EditorDocument::applyClassTemplateToInstances(const std::string& type_key, const core::Actor& class_template,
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
        temp_world.asset_root = world_.asset_root;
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

std::shared_ptr<core::Actor> EditorDocument::createActorForClassImpl(const std::string& type_key, bool legacy_actor_mapping) {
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
            applyPdClassToActor(*actor, data, &world_);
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
                applyScriptComponentParams(*interpreter, instance, *actor, &world_);
            }
        }
    }
    return actor;
}

void EditorDocument::syncProjectClassOverridesToInstances(const std::filesystem::path& project_dir, bool apply_defaults) {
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

std::vector<std::string> EditorDocument::collectClassSubclasses(const std::string& type_key) const {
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

void EditorDocument::deleteClassesByTypeKeys(const std::vector<std::string>& type_keys) {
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
                if (std::filesystem::remove(script_path, ec)) removed_any = true;
                else if (ec && error.empty()) error = ec.message();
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
    finalizeClassDeletion(removed_any, removed_project_cpp, primary_display, error);
}

void EditorDocument::finalizeClassDeletion(bool removed_any, bool removed_project_cpp,
                                           const std::string& primary_display, std::string error) {
    const std::filesystem::path project_dir =
        project_path_.empty() ? std::filesystem::path() : std::filesystem::u8path(project_path_).parent_path();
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
        if (error.empty()) ctx_->project_workflow.reloadProjectResources();
    }
    if (removed_any && error.empty()) {
        ctx_->status.setStatusTransient(trf(Str::StatusClassDeleted, primary_display.c_str()), 3.0f);
    } else {
        ctx_->status.setStatusTransient(
            trf(Str::StatusClassDeleteFailed, error.empty() ? "unknown error" : error.c_str()), 5.0f);
    }
}












void EditorDocument::setAxisModeIndex(int index) {
    index = std::clamp(index, 0, 1);
    const core::AxisMode mode = static_cast<core::AxisMode>(index);
    project_.setAxisMode(mode);
    if (!project_path_.empty() && !saveProjectToFile(project_path_)) {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectSaveFailed, project_path_.c_str()), 3.0f);
        return;
    }
    const char* mode_name = tr(mode == core::AxisMode::ZUp ? Str::AxisModeZUp : Str::AxisModeYUp);
    ctx_->status.setStatus(trf(Str::StatusAxisModeChanged, mode_name));
}

void EditorDocument::setDefaultMapIndex(int index) {
    if (project_.maps().empty()) return;
    index = std::clamp(index, 0, static_cast<int>(project_.maps().size()) - 1);
    const std::string& map_name = project_.maps()[static_cast<size_t>(index)].name;
    project_.setDefaultMap(map_name);
    if (!project_path_.empty() && !saveProjectToFile(project_path_)) {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectSaveFailed, project_path_.c_str()), 3.0f);
        return;
    }
    ctx_->status.setStatus(trf(Str::StatusDefaultSceneChanged, map_name.c_str()));
}
}  // namespace editor
}  // namespace cec
