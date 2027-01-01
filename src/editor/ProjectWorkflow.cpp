#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/MaterialService.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/PlacementController.h"
#include "editor/EditorViewState.h"
#include "editor/SunSkyController.h"
#include "editor/InteractionController.h"
#include "editor/EditorSession.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorProjectDetail.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "app/EditorFormat.h"
#include "diagnostics/Log.h"
#include "editor/EditorActors.h"
#include "editor/PdClassStore.h"
#include "editor/ProjectModule.h"
#include "editor/ProjectScaffold.h"
#include "i18n/I18n.h"
#include "scene/ActorClasses.h"
#include "script/MapScript.h"

namespace cec {
namespace editor {

ProjectWorkflow::Context::Context(EditorContext& ctx)
    :       dialogs(ctx.dialogs),
      document(ctx.document),
      history(ctx.history),
      interaction(ctx.interaction),
      materials(ctx.materials),
      placement(ctx.placement),
      selection(ctx.selection),
      session(ctx.session),
      status(ctx.status),
      sun_sky(ctx.sun_sky),
      tool(ctx.tool),
      view(ctx.view),
      workbench_runtime(ctx.workbench_runtime),
      workbenches(ctx.workbenches) {}

void ProjectWorkflow::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

namespace detail_editorproject {
std::string trimText(const std::string& text);
std::string toPascalCase(const std::string& name);
std::string sanitizePackageFileName(const std::string& name);
bool copyPackageFile(const std::filesystem::path& src, const std::filesystem::path& dst, std::string* error);
bool copyPackageDirectory(const std::filesystem::path& src, const std::filesystem::path& dst, std::string* error);
std::filesystem::path resolvePackagedRuntimeModule(const std::filesystem::path& project_dir,
                                                   const core::Project& project, const std::string& project_stem);
double elapsedMs(std::chrono::steady_clock::time_point since) {
    return static_cast<double>(
               std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - since).count()) /
           1000.0;
}
}  // namespace detail_editorproject
using namespace detail_editorproject;

namespace detail_editorproject {

void applyProjectViewStateToEditor(EditorDocument& document, EditorViewState& view) {
    const core::ProjectViewState& view_state = document.project_.viewState();
    view.show_regions_ = view_state.show_regions;
    view.show_light_gizmos_ = view_state.show_light_gizmos;
}

void applyActiveMapCameraToEditor(EditorDocument& document, EditorViewState& view) {
    if (document.project_.maps().empty()) return;
    int active = document.project_.activeMap();
    if (active < 0) active = 0;
    if (active >= static_cast<int>(document.project_.maps().size())) {
        active = static_cast<int>(document.project_.maps().size()) - 1;
    }
    const core::ProjectMap& map = document.project_.maps()[static_cast<size_t>(active)];
    core::OrbitCamera& camera = view.camera_;
    camera.target = core::Vec3(map.camera_x, map.camera_y, map.camera_z);
    camera.distance = std::clamp(map.camera_distance, 1.0f, 20000.0f);
    camera.yaw = map.camera_yaw;
    camera.pitch = std::clamp(map.camera_pitch, -1.5f, 1.5f);
    camera.fov_y_deg = 52.0f;
}

}  // namespace detail_editorproject

void ProjectWorkflow::persistEditorMetadata() {
    if (!ctx_) return;
    const std::string& project_path = ctx_->document.project_path_;
    if (project_path.empty()) return;
    core::Project& project = ctx_->document.project_;
    if (project.maps().empty()) return;
    // 新地图尚未写入资源文件前结构不完整，此时不改写项目文件，等待完整保存。
    for (const core::ProjectMap& map : project.maps()) {
        if (map.resource_path.empty()) return;
    }
    // 写入前同步项目的区域与光源辅助显示以及当前相机视角。
    core::ProjectViewState& view_state = project.viewState();
    view_state.show_regions = ctx_->view.show_regions_;
    view_state.show_light_gizmos = ctx_->view.show_light_gizmos_;
    int active = project.activeMap();
    if (active < 0) active = 0;
    if (active >= static_cast<int>(project.maps().size())) active = static_cast<int>(project.maps().size()) - 1;
    core::ProjectMap& active_map = project.maps()[static_cast<size_t>(active)];
    const EditorCamera& camera = ctx_->view.camera_;
    active_map.camera_x = camera.target.x;
    active_map.camera_y = camera.target.y;
    active_map.camera_z = camera.target.z;
    active_map.camera_distance = camera.distance;
    active_map.camera_yaw = camera.yaw;
    active_map.camera_pitch = camera.pitch;
    std::ofstream out(std::filesystem::u8path(project_path), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        LOG_FILE_WARN("cannot write project editor metadata: {}", project_path);
        return;
    }
    out << project.saveToString();
    out.flush();
    if (!out.good()) LOG_FILE_WARN("failed to write project editor metadata: {}", project_path);
}

bool ProjectWorkflow::loadMapIntoWorld(int index) {
    if (index < 0 || index >= static_cast<int>(ctx_->document.project_.maps().size())) return false;
    const std::string previous_scene = ctx_->document.world_.saveSceneToString();
    ctx_->session.endRunSession();
    if (ctx_->document.world_.loadSceneFromString(
            ctx_->document.project_.maps()[static_cast<size_t>(index)].scene_text) != 0) {
        if (!previous_scene.empty() && ctx_->document.world_.loadSceneFromString(previous_scene) != 0) {
            LOG_FILE_ERROR("failed to restore previous world after map load failure");
        }
        return false;
    }
    ctx_->document.project_.setActiveMap(index);
    resetAfterWorldLoaded();
    return true;
}

void ProjectWorkflow::switchMap(int index) {
    if (index < 0 || index >= static_cast<int>(ctx_->document.project_.maps().size())) {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoadFailed, "invalid map index"), 3.0f);
        return;
    }
    if (index == ctx_->document.project_.activeMap()) return;
    ctx_->document.syncActiveMap();
    const std::string target_name = ctx_->document.project_.maps()[static_cast<size_t>(index)].name;
    if (loadMapIntoWorld(index)) {
        persistEditorMetadata();
        ctx_->status.setStatusTransient(trf(Str::StatusMapSwitched, target_name.c_str()), 3.0f);
    } else {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoadFailed, target_name.c_str()), 4.0f);
    }
}

void ProjectWorkflow::createNewMap() {
    ctx_->document.syncActiveMap();
    core::World fresh;
    if (fresh.init(ctx_->document.world_.terrain().cellsX(), ctx_->document.world_.terrain().cellsZ(),
                   ctx_->document.world_.terrain().cellSize()) != 0) {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectSaveFailed, "new map"), 3.0f);
        return;
    }
    const std::string scene_text = fresh.saveSceneToString();
    const std::string base = std::string(tr(Str::MapNamePrefix)) + " " +
                             std::to_string(ctx_->document.project_.maps().size() + 1);
    const std::string name = ctx_->document.project_.makeUniqueMapName(base);
    const int index = ctx_->document.project_.addMap(name, scene_text);
    if (!ctx_->document.project_path_.empty()) {
        std::string script_error;
        if (!core::ensureMapScriptFile(std::filesystem::u8path(ctx_->document.project_path_).parent_path(),
                                 ctx_->document.project_,
                                 ctx_->document.project_.maps()[static_cast<size_t>(index)], &script_error)) {
            LOG_FILE_WARN("failed to create map script for '{}': {}", name, script_error);
        }
    }
    if (loadMapIntoWorld(index)) {
        ctx_->status.setStatusTransient(trf(Str::StatusMapCreated, name.c_str()), 3.0f);
    } else {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoadFailed, name.c_str()), 4.0f);
    }
}

void ProjectWorkflow::deleteActiveMap() {
    if (ctx_->document.project_.maps().size() <= 1) {
        ctx_->status.setStatus(tr(Str::StatusLastMapNotDeletable));
        return;
    }
    const int index = ctx_->document.project_.activeMap();
    const core::ProjectMap removed_map = ctx_->document.project_.maps()[static_cast<size_t>(index)];
    ctx_->session.endRunSession();
    if (!ctx_->document.project_path_.empty()) {
        core::removeMapScriptFile(std::filesystem::u8path(ctx_->document.project_path_).parent_path(),
                            ctx_->document.project_, removed_map);
    }
    ctx_->document.project_.removeMap(index);
    if (!ctx_->document.project_.maps().empty() && ctx_->document.project_.defaultMap().empty()) {
        const int fallback = ctx_->document.project_.defaultMapIndex();
        ctx_->document.project_.setDefaultMap(ctx_->document.project_.maps()[static_cast<size_t>(fallback)].name);
    }
    const int next = std::min(index, static_cast<int>(ctx_->document.project_.maps().size()) - 1);
    const std::string next_name = ctx_->document.project_.maps()[static_cast<size_t>(next)].name;
    if (loadMapIntoWorld(next)) {
        persistEditorMetadata();
        ctx_->status.setStatusTransient(tr(Str::StatusMapDeleted), 3.0f);
    } else {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoadFailed, next_name.c_str()), 4.0f);
    }
}

void ProjectWorkflow::renameActiveMap(const std::string& name) {
    if (ctx_->document.project_.maps().empty()) return;
    const int index = ctx_->document.project_.activeMap();
    const std::string trimmed = trimText(name);
    if (trimmed.empty()) {
        ctx_->status.setStatus(tr(Str::StatusNameEmpty));
        return;
    }
    if (ctx_->document.project_.hasMapName(trimmed, index)) {
        ctx_->status.setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
        return;
    }
    core::Project& project = ctx_->document.project_;
    const core::ProjectMap old_map = project.maps()[static_cast<size_t>(index)];
    if (old_map.name == trimmed) return;

    // 重命名后地图资源路径跟随新名（与 Project::saveToFile 的命名规则一致），
    // 绑定的地图脚本也随之迁移到新资源名对应的脚本文件，避免旧脚本残留、新脚本被重建。
    // 尚未保存过的地图（resource_path 为空）不改资源路径，脚本按名称派生迁移即可。
    const bool has_resource = !old_map.resource_path.empty();
    std::string new_resource = old_map.resource_path;
    auto lowerText = [](std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return text;
    };
    if (has_resource) {
        new_resource = "maps/" + core::mapFileStemForName(trimmed) + ".stgmap";
        auto resource_used = [&](const std::string& path) {
            const std::string key = lowerText(path);
            for (int i = 0; i < static_cast<int>(project.maps().size()); ++i) {
                if (i == index) continue;
                const std::string& other = project.maps()[static_cast<size_t>(i)].resource_path;
                if (!other.empty() && lowerText(other) == key) return true;
            }
            return false;
        };
        if (resource_used(new_resource)) {
            const std::string stem = core::mapFileStemForName(trimmed);
            for (int suffix = 2;; ++suffix) {
                const std::string candidate = "maps/" + stem + "_" + std::to_string(suffix) + ".stgmap";
                if (!resource_used(candidate)) {
                    new_resource = candidate;
                    break;
                }
            }
        }
    }
    core::ProjectMap& map = project.maps()[static_cast<size_t>(index)];
    map.name = trimmed;
    map.resource_path = new_resource;
    if (project.defaultMap() == old_map.name) project.setDefaultMap(trimmed);

    const std::string& project_path = ctx_->document.project_path_;
    if (!project_path.empty()) {
        const std::filesystem::path project_dir = std::filesystem::u8path(project_path).parent_path();
        const std::string resource_dir = project.resourceDirectory().empty() ? std::string("data")
                                                                              : project.resourceDirectory();
        // 1. 地图资源文件改名（磁盘上同步，项目文件中 resource_path 才与磁盘一致）。
        if (has_resource && lowerText(old_map.resource_path) != lowerText(new_resource)) {
            const std::filesystem::path old_file = project_dir / std::filesystem::u8path(resource_dir) /
                                                   std::filesystem::u8path(old_map.resource_path);
            const std::filesystem::path new_file = project_dir / std::filesystem::u8path(resource_dir) /
                                                   std::filesystem::u8path(new_resource);
            std::error_code ec;
            if (std::filesystem::is_regular_file(old_file, ec)) {
                std::filesystem::create_directories(new_file.parent_path(), ec);
                if (std::filesystem::is_regular_file(new_file, ec)) std::filesystem::remove(new_file, ec);
                std::filesystem::rename(old_file, new_file, ec);
                if (ec) {
                    LOG_FILE_WARN("failed to rename map resource '{}' -> '{}': {}", old_file.u8string(),
                                  new_file.u8string(), ec.message());
                } else {
                    LOG_FILE_INFO("renamed map resource: {} -> {}", old_file.u8string(), new_file.u8string());
                }
            }
        }
        // 2. 绑定的地图脚本随资源名迁移，保留用户内容并更新 package 声明。
        std::string script_error;
        if (!core::renameMapScriptFile(project_dir, project, old_map, map)) {
            LOG_FILE_WARN("failed to rename map script for '{}'", trimmed);
        }
        // 3. 迁移后若新脚本仍不存在（例如旧脚本从未生成），立即补齐默认脚本。
        if (!core::ensureMapScriptFile(project_dir, project, map, &script_error)) {
            LOG_FILE_WARN("failed to create map script for '{}': {}", trimmed, script_error);
        }
    }
    persistEditorMetadata();

    ctx_->status.setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
}

void ProjectWorkflow::resetAfterWorldLoaded() {
    ctx_->document.world_.asset_root = ctx_->document.project_path_.empty() ? std::string()
        : std::filesystem::u8path(ctx_->document.project_path_).parent_path().u8string();
    ctx_->document.world_.probes.validate(ctx_->document.world_);
    ctx_->sun_sky.syncSunAngles();
    ctx_->sun_sky.sun_last_state_ = ctx_->document.world_.sun();
    ctx_->sun_sky.sun_change_active_ = false;
    ctx_->sun_sky.sky_last_state_ = ctx_->document.world_.sky();
    ctx_->sun_sky.sky_change_active_ = false;
    ctx_->selection.sky_selected_ = false;
    const auto& regions = ctx_->document.world_.regions().regions();
    ctx_->tool.active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
    ctx_->tool.vegetation_browser_ = false;
    ctx_->tool.vegetation_paint_ = false;
    ctx_->tool.vegetation_erase_ = false;
    ctx_->tool.vegetation_stroke_armed_ = false;
    ctx_->tool.vegetation_type_id_ = 0;
    ctx_->selection.selected_object_id_ = 0;
    ctx_->selection.selected_light_ = -1;
    ctx_->selection.sun_selected_ = false;
    ctx_->history.clear();
    ctx_->interaction.reset();
    ctx_->sun_sky.sun_direction_active_ = false;
    ctx_->sun_sky.sun_drag_ring_ = -1;
    ctx_->sun_sky.sun_hover_ring_ = -1;
    ctx_->sun_sky.sun_drag_angle_valid_ = false;
    ctx_->placement.cancelPlacement();
    applyProjectViewStateToEditor(ctx_->document, ctx_->view);
    applyActiveMapCameraToEditor(ctx_->document, ctx_->view);
}

void ProjectWorkflow::saveProject() {
    ctx_->workbench_runtime.persistWorkbenchDataBeforeSave();
    if (!ctx_->document.project_path_.empty()) {
        ctx_->document.saveProjectToFile(ctx_->document.project_path_);
        return;
    }
    ctx_->dialogs.openProject(ProjectDialogMode::Save);
}

bool ProjectWorkflow::saveProjectAsName(const std::string& parent_dir, const std::string& name) {
    const std::string trimmed = trimText(name);
    if (trimmed.empty()) {
        ctx_->status.setStatus(tr(Str::StatusNameEmpty));
        return false;
    }
    if (parent_dir.empty()) return false;
    ctx_->document.project_.setName(trimmed);
    const std::string folder_name = toPascalCase(trimmed);
    const std::filesystem::path project_dir =
        std::filesystem::u8path(parent_dir) / std::filesystem::u8path(folder_name);
    const std::filesystem::path project_file = project_dir / std::filesystem::u8path(folder_name + ".stgproj");
    std::error_code ec;
    std::filesystem::create_directories(project_dir, ec);
    const std::string path = project_file.u8string();
    if (ec) {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectSaveFailed, path.c_str()), 3.0f);
        return false;
    }
    ctx_->workbench_runtime.persistWorkbenchDataBeforeSave();
    const bool saved = ctx_->document.saveProjectToFile(path);
    if (saved) ctx_->workbench_runtime.persistWorkbenchDataBeforeSave();
    return saved;
}

void ProjectWorkflow::newProject() {
    ctx_->session.endRunSession();
    ctx_->workbench_runtime.resetClassEditorTemplate();
    ctx_->workbenches.returnToMainWorkbench();
    ctx_->document.world_.actors().clear();
    ctx_->document.project_module_.unload();
    clearProjectScriptClasses();
    core::World fresh;
    if (fresh.init(ctx_->document.world_.terrain().cellsX(), ctx_->document.world_.terrain().cellsZ(), ctx_->document.world_.terrain().cellSize()) != 0) {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectSaveFailed, "new project"), 3.0f);
        return;
    }
    const std::string scene_text = fresh.saveSceneToString();
    ctx_->document.project_.clear();
    ctx_->document.project_.setName(tr(Str::DefaultProjectName));
    ctx_->document.project_.setAxisMode(core::AxisMode::ZUp);

    ctx_->document.project_.addMap(tr(Str::DefaultMapName), scene_text);
    ctx_->document.project_.setActiveMap(0);
    ctx_->document.project_.setDefaultMap(ctx_->document.project_.maps()[0].name);

    ctx_->document.project_path_.clear();
    ctx_->document.world_.asset_root.clear();

    ctx_->materials.reloadMaterials();
    if (ctx_->document.world_.loadSceneFromString(scene_text) != 0) {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoadFailed, "new project"), 3.0f);
        return;
    }
    resetAfterWorldLoaded();
    ctx_->status.setStatusTransient(tr(Str::StatusProjectCreated), 3.0f);
}

void ProjectWorkflow::packageProject() {
    auto fail = [this](const std::string& message) {
        LOG_FILE_WARN("package project failed: {}", message);
        ctx_->status.setStatusTransient(trf(Str::StatusPackageFailed, message.c_str()), 6.0f);
    };
    if (ctx_->document.project_path_.empty()) {
        ctx_->status.setStatusTransient(tr(Str::StatusPackageNoProject), 4.0f);
        return;
    }
    ctx_->workbench_runtime.persistWorkbenchDataBeforeSave();
    if (!ctx_->document.saveProjectToFile(ctx_->document.project_path_)) {
        fail("failed to save project");
        return;
    }
    const std::filesystem::path project_file = std::filesystem::u8path(ctx_->document.project_path_);
    const std::filesystem::path project_dir = project_file.parent_path();
    const std::string project_stem = project_file.stem().u8string();
    const std::string package_name = sanitizePackageFileName(project_stem);
    std::string error;
    if (!packageBuildProjectRuntime(project_dir, &error)) {
        fail(error);
        return;
    }
    const std::filesystem::path runtime_src =
        resolvePackagedRuntimeModule(project_dir, ctx_->document.project_, project_stem);
    if (runtime_src.empty()) {
        fail("project runtime module not found");
        return;
    }
    if (ctx_->document.project_.maps().empty()) {
        fail("project has no maps");
        return;
    }
    const core::ProjectMap& default_map =
        ctx_->document.project_.maps()[static_cast<size_t>(ctx_->document.project_.defaultMapIndex())];
    if (default_map.resource_path.empty()) {
        fail("default scene resource path is empty");
        return;
    }
    std::error_code ec;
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
    wchar_t module_path[MAX_PATH] = {};
    const DWORD module_length = GetModuleFileNameW(nullptr, module_path, MAX_PATH);
    if (module_length == 0 || module_length >= MAX_PATH) {
        fail("cannot locate executable");
        return;
    }
    const std::filesystem::path exe_dir = std::filesystem::path(module_path).parent_path();
    if (!packageCopyRuntimeFiles(exe_dir, out_dir, package_name, runtime_src, &error) ||
        !packageCopyProjectContent(project_dir, out_dir, &error) ||
        !packageWriteRuntimeConfig(out_dir, runtime_src, project_stem, &error)) {
        fail(error);
        return;
    }
    LOG_FILE_INFO("project packaged to {}", out_dir.u8string());
    ctx_->status.setStatusTransient(trf(Str::StatusPackageComplete, out_dir.u8string().c_str()), 6.0f);
}

bool ProjectWorkflow::packageBuildProjectRuntime(const std::filesystem::path& project_dir, std::string* error) {
    std::error_code ec;
    const std::filesystem::path init_env = project_dir / "InitEnv.bat";
    if (!std::filesystem::is_regular_file(init_env, ec)) return true;
    const std::filesystem::path build_log = project_dir / "build" / "package_build.log";
    std::filesystem::create_directories(build_log.parent_path(), ec);
    const std::wstring command = L"cmd.exe /c \"\"" + init_env.wstring() + L"\" build Release > \"" +
                                 build_log.wstring() + L"\" 2>&1\"";
    const int code = _wsystem(command.c_str());
    if (code != 0) {
        if (error) *error = "project build failed (exit code " + std::to_string(code) + ")";
        return false;
    }
    return true;
}

bool ProjectWorkflow::packageCopyRuntimeFiles(const std::filesystem::path& exe_dir, const std::filesystem::path& out_dir,
                                             const std::filesystem::path& package_name,
                                             const std::filesystem::path& runtime_src, std::string* error) {
    std::error_code ec;
    const std::filesystem::path runtime_exe = exe_dir / L"StgRuntime.exe";
    if (!std::filesystem::is_regular_file(runtime_exe, ec)) {
        if (error) *error = "runtime executable not found (StgRuntime.exe)";
        return false;
    }
    const std::filesystem::path core_dll = exe_dir / L"cec_core.dll";
    if (!std::filesystem::is_regular_file(core_dll, ec)) {
        if (error) *error = "cec_core.dll not found next to executable";
        return false;
    }
    if (!copyPackageFile(runtime_exe, out_dir / std::filesystem::u8path(package_name.u8string() + ".exe"), error) ||
        !copyPackageFile(core_dll, out_dir / "cec_core.dll", error)) {
        return false;
    }
    bool ok = true;
    packageCopyVcRuntime(exe_dir, out_dir, &ok, error);
    if (!ok) return false;
    return copyPackageFile(runtime_src, out_dir / runtime_src.filename(), error);
}

void ProjectWorkflow::packageCopyVcRuntime(const std::filesystem::path& exe_dir, const std::filesystem::path& out_dir,
                                          bool* ok, std::string* error) {
    wchar_t system_dir_buffer[MAX_PATH] = {};
    const UINT system_dir_length = GetSystemDirectoryW(system_dir_buffer, MAX_PATH);
    const std::filesystem::path system_dir =
        (system_dir_length > 0 && system_dir_length < MAX_PATH) ? std::filesystem::path(system_dir_buffer)
                                                                : std::filesystem::path();
    const wchar_t* vc_runtime_dlls[] = {L"vcruntime140.dll", L"vcruntime140_1.dll", L"msvcp140.dll",
                                        L"msvcp140_1.dll", L"msvcp140_2.dll", L"msvcp140_atomic_wait.dll",
                                        L"msvcp140_codecvt_ids.dll", L"concrt140.dll"};
    std::error_code ec;
    for (const wchar_t* dll_name : vc_runtime_dlls) {
        std::filesystem::path dll_src = exe_dir / dll_name;
        if (!std::filesystem::is_regular_file(dll_src, ec)) dll_src = system_dir / dll_name;
        if (!std::filesystem::is_regular_file(dll_src, ec)) continue;
        if (!copyPackageFile(dll_src, out_dir / dll_src.filename(), error)) {
            if (ok) *ok = false;
            return;
        }
    }
}

bool ProjectWorkflow::packageCopyProjectContent(const std::filesystem::path& project_dir, const std::filesystem::path& out_dir,
                                               std::string* error) {
    std::error_code ec;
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
            if (!copyPackageDirectory(entry_path, out_dir / entry_path.filename(), error)) return false;
        } else if (it->is_regular_file(entry_ec)) {
            const std::string ext = entry_path.extension().u8string();
            if (entry_name == "InitEnv.bat" || entry_name == "CMakeLists.txt" || entry_name == ".gitignore" ||
                entry_name == "packed_project.txt" || entry_name == "crash_log.txt" || ext == ".stgproj" ||
                ext == ".bak" || ext == ".log") {
                continue;
            }
            if (!copyPackageFile(entry_path, out_dir / entry_path.filename(), error)) return false;
        }
    }
    if (ec) {
        if (error) *error = ec.message();
        return false;
    }
    return true;
}

bool ProjectWorkflow::packageWriteRuntimeConfig(const std::filesystem::path& out_dir, const std::filesystem::path& runtime_src,
                                               const std::string& project_stem, std::string* error) {
    const int default_index = ctx_->document.project_.defaultMapIndex();
    const core::ProjectMap& default_map = ctx_->document.project_.maps()[static_cast<size_t>(default_index)];
    const std::string project_name =
        ctx_->document.project_.name().empty() ? project_stem : ctx_->document.project_.name();
    const std::string data_dir = ctx_->document.project_.resourceDirectory().empty()
                                     ? std::string("data")
                                     : ctx_->document.project_.resourceDirectory();
    const std::string script_dir = ctx_->document.project_.scriptDirectory().empty()
                                       ? std::string("script")
                                       : ctx_->document.project_.scriptDirectory();
    const std::string window_title = project_name + " - " + default_map.name;
    std::ofstream config(out_dir / "runtime_config.txt", std::ios::binary);
    if (!config.is_open()) {
        if (error) *error = "cannot write runtime config";
        return false;
    }
    config << "name " << std::quoted(project_name) << "\n";
    config << "title " << std::quoted(window_title) << "\n";
    config << "data " << std::quoted(data_dir) << "\n";
    config << "script " << std::quoted(script_dir) << "\n";
    config << "runtime_module " << std::quoted(runtime_src.filename().u8string()) << "\n";
    config << "map " << std::quoted(default_map.resource_path) << "\n";
    config << "axis_mode " << std::quoted(core::axisModeKey(ctx_->document.project_.axisMode())) << "\n";
    for (int i = 0; i < static_cast<int>(core::PlayerAction::Count); ++i) {
        const core::PlayerAction action = static_cast<core::PlayerAction>(i);
        config << "player_bind " << core::playerActionId(action) << ' '
               << ctx_->document.project_.playerBindings().get(action).toString() << "\n";
    }
    if (!config.good()) {
        if (error) *error = "cannot write runtime config";
        return false;
    }
    return true;
}

void ProjectWorkflow::reloadProjectResources() {
    if (ctx_->document.project_path_.empty()) {
        ctx_->status.setStatus(tr(Str::StatusReloadNoProject));
        return;
    }
    ctx_->document.syncActiveMap();
    const std::string scene_snapshot = ctx_->document.world_.saveSceneToString();
    const std::filesystem::path project_dir = std::filesystem::u8path(ctx_->document.project_path_).parent_path();
    ctx_->session.endRunSession();
    ctx_->workbench_runtime.resetClassEditorTemplate();
    ctx_->workbenches.returnToMainWorkbench();
    // 卸载旧 DLL 前必须销毁可能引用其 vtable/代码的所有 Actor 实例。
    ctx_->document.world_.actors().clear();
    ctx_->document.project_module_.unload();
    clearProjectScriptClasses();
    std::string error;
    bool module_registration_failed = false;
    ctx_->document.loadProjectResourcesFor(project_dir, ctx_->document.project_, &error,
                                           &module_registration_failed);
    if (ctx_->document.world_.loadSceneFromString(scene_snapshot) != 0) {
        LOG_FILE_ERROR("failed to restore scene after reloading project resources");
    }
    ctx_->document.syncProjectClassOverridesToInstances(project_dir, true);
    resetAfterWorldLoaded();
    ctx_->materials.reloadMaterials();
    if (error.empty()) {
        ctx_->status.setStatusTransient(tr(Str::StatusReloaded), 4.0f);
    } else {
        ctx_->status.setStatusTransient(trf(Str::StatusReloadFailed, error.c_str()), 6.0f);
    }
    if (module_registration_failed) {
        ctx_->dialogs.showModuleIncompatible(ctx_->document.project_path_);
    }
}

bool ProjectWorkflow::loadProjectFromFile(const std::string& path) {
    const auto t_total = std::chrono::steady_clock::now();
    core::Project loaded;
    std::string load_error;
    auto t_stage = std::chrono::steady_clock::now();
    if (loaded.loadFromFile(path, &load_error) != 0) {
        if (load_error.empty()) load_error = "invalid project file: " + path;
        LOG_FILE_ERROR("project load failed: {} ({})", path, load_error);
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoadFailed, load_error.c_str()), 5.0f);
        ctx_->dialogs.showError(path, load_error);
        return false;
    }
    LOG_FILE_INFO("project load timing: project_file {} ms", formatString("%.1f", elapsedMs(t_stage)));
    if (loaded.maps().empty()) {
        const std::string reason = "project has no maps";
        LOG_FILE_ERROR("project load failed: {} ({})", path, reason);
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoadFailed, reason.c_str()), 5.0f);
        ctx_->dialogs.showError(path, reason);
        return false;
    }
    int active = loaded.activeMap();
    if (active < 0) active = 0;
    if (active >= static_cast<int>(loaded.maps().size())) active = static_cast<int>(loaded.maps().size()) - 1;
    const core::Project previous_project = ctx_->document.project_;
    const std::string previous_project_path = ctx_->document.project_path_;
    const std::string previous_scene = ctx_->document.world_.saveSceneToString();
    const EditorCamera previous_camera = ctx_->view.camera_;
    const auto rollback_previous = [&]() {
        ctx_->document.world_.actors().clear();
        ctx_->document.project_module_.unload();
        clearProjectScriptClasses();
        ctx_->document.project_ = previous_project;
        ctx_->document.project_path_ = previous_project_path;
        const std::filesystem::path prev_dir =
            previous_project_path.empty() ? std::filesystem::path()
                                          : std::filesystem::u8path(previous_project_path).parent_path();
        ctx_->document.world_.asset_root = prev_dir.u8string();
        std::string prev_error;
        if (!previous_project_path.empty()) {
            ctx_->document.loadProjectResourcesFor(prev_dir, ctx_->document.project_, &prev_error);
        }
        if (!previous_scene.empty() && ctx_->document.world_.loadSceneFromString(previous_scene) != 0) {
            LOG_FILE_ERROR("failed to restore previous scene after project load failure");
        }
        if (!previous_project_path.empty()) {
            ctx_->document.syncProjectClassOverridesToInstances(prev_dir, true);
        }
        resetAfterWorldLoaded();
        ctx_->view.camera_ = previous_camera;
        ctx_->materials.reloadMaterials();
        ctx_->workbench_runtime.restoreWorkbenchTabs(previous_project.openedTabs(), previous_project.focusedTab());
    };
    ctx_->session.endRunSession();
    ctx_->workbench_runtime.resetClassEditorTemplate();
    ctx_->workbenches.returnToMainWorkbench();
    ctx_->document.world_.actors().clear();
    ctx_->document.project_module_.unload();
    clearProjectScriptClasses();
    loaded.setActiveMap(active);
    if (!loaded.maps().empty() && loaded.defaultMap().empty()) {
        loaded.setDefaultMap(loaded.maps()[static_cast<size_t>(loaded.defaultMapIndex())].name);
    }
    ctx_->document.project_ = loaded;
    ctx_->document.project_path_ = path;
    const std::filesystem::path project_dir = std::filesystem::u8path(path).parent_path();
    ctx_->document.world_.asset_root = project_dir.u8string();
    std::string resource_error;
    bool module_registration_failed = false;
    t_stage = std::chrono::steady_clock::now();
    ctx_->document.loadProjectResourcesFor(project_dir, ctx_->document.project_, &resource_error,
                                           &module_registration_failed);
    LOG_FILE_INFO("project load timing: load_resources {} ms", formatString("%.1f", elapsedMs(t_stage)));
    t_stage = std::chrono::steady_clock::now();
    if (ctx_->document.world_.loadSceneFromString(
            ctx_->document.project_.maps()[static_cast<size_t>(active)].scene_text) != 0) {
        const core::ProjectMap& active_map = ctx_->document.project_.maps()[static_cast<size_t>(active)];
        std::string reason = "active map scene data is incomplete: " + active_map.name;
        if (!active_map.resource_path.empty()) reason += " (" + active_map.resource_path + ")";
        LOG_FILE_ERROR("project active map load failed: {} ({})", path, reason);
        rollback_previous();
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoadFailed, reason.c_str()), 5.0f);
        ctx_->dialogs.showError(path, reason);
        return false;
    }
    LOG_FILE_INFO("project load timing: load_scene {} ms", formatString("%.1f", elapsedMs(t_stage)));
    t_stage = std::chrono::steady_clock::now();
    ctx_->document.syncProjectClassOverridesToInstances(project_dir, false);
    LOG_FILE_INFO("project load timing: sync_classes {} ms", formatString("%.1f", elapsedMs(t_stage)));
    t_stage = std::chrono::steady_clock::now();
    resetAfterWorldLoaded();
    LOG_FILE_INFO("project load timing: reset_world {} ms", formatString("%.1f", elapsedMs(t_stage)));
    t_stage = std::chrono::steady_clock::now();
    ctx_->materials.reloadMaterials();
    LOG_FILE_INFO("project load timing: materials {} ms", formatString("%.1f", elapsedMs(t_stage)));
    t_stage = std::chrono::steady_clock::now();
    ctx_->workbench_runtime.restoreWorkbenchTabs(loaded.openedTabs(), loaded.focusedTab());
    LOG_FILE_INFO("project load timing: restore_tabs {} ms", formatString("%.1f", elapsedMs(t_stage)));
    LOG_FILE_INFO("project load timing: total {} ms", formatString("%.1f", elapsedMs(t_total)));
    if (module_registration_failed) {
        ctx_->status.setStatusTransient(
            pick("项目已读取，但 C++ 模块不兼容，请重新编译项目后重试",
                 "Project loaded, but its C++ module is incompatible; rebuild the project and try again"),
            6.0f);
    } else if (!resource_error.empty()) {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoadedWithWarning, path.c_str(), resource_error.c_str()),
                                        5.0f);
    } else {
        ctx_->status.setStatusTransient(trf(Str::StatusProjectLoaded, path.c_str()), 3.0f);
    }
    persistEditorMetadata();
    if (module_registration_failed) {
        ctx_->dialogs.showModuleIncompatible(path);
    }
    return true;
}
}  // namespace editor
}  // namespace cec
