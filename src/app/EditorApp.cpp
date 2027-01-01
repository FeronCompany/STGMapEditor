#include "app/EditorApp.h"

#include "editor/DockState.h"
#include "editor/EditorDiagnostics.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorInputRouter.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorSession.h"
#include "editor/EditorStatus.h"
#include "editor/EditorViewState.h"
#include "editor/InteractionController.h"
#include "editor/MaterialService.h"
#include "editor/TextureService.h"
#include "editor/MeshService.h"
#include "editor/AudioService.h"
#include "editor/PlacementController.h"
#include "editor/ProjectWorkflow.h"
#include "editor/ScenePicker.h"
#include "editor/SelectionState.h"
#include "editor/SunSkyController.h"
#include "editor/ToolState.h"
#include "editor/ViewportGizmoOverlay.h"
#include "editor/ViewportOverlayRenderer.h"
#include "workbench/DialogRouter.h"
#include "workbench/WorkbenchHost.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <unordered_set>

#include "app/EditorFormat.h"
#include "diagnostics/Log.h"
#include "i18n/I18n.h"
#include "panels/BottomBarPanel.h"
#include "panels/CanvasOverlayPanel.h"
#include "panels/CreateClassPanel.h"
#include "panels/DialogPanels.h"
#include "panels/AudioPlayerPanel.h"
#include "panels/LeftDockPanel.h"
#include "panels/MaterialBrowserPanel.h"
#include "panels/ObjectListPanel.h"
#include "panels/ObjectSectionPanel.h"
#include "panels/ParamPanel.h"
#include "panels/RegionSectionPanel.h"
#include "panels/RightPanelPanel.h"
#include "panels/TerrainSectionPanel.h"
#include "panels/TopBarPanel.h"
#include "panels/WorkbenchTabBarPanel.h"
#include "scene/ActorClasses.h"
#include "render/MaterialNodeClass.h"
#include "ui/Theme.h"
#include "workbench/ClassEditorWorkbench.h"
#include "workbench/MainWorkbench.h"
#include "workbench/MaterialEditorWorkbench.h"
#include "audio/SoundSystem.h"

#ifndef STG_VERSION
#define STG_VERSION "0.1.0"
#endif

namespace cec {
namespace editor {

namespace detail_editorapp {
double elapsedMs(std::chrono::steady_clock::time_point since) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
}

double averageMs(const std::vector<float>& samples) {
    if (samples.empty()) return 0.0;
    double sum = 0.0;
    for (float v : samples) sum += v;
    return sum / static_cast<double>(samples.size());
}
}  // namespace detail_editorapp
using namespace detail_editorapp;

EditorApp::EditorApp()
    : document_(std::make_unique<EditorDocument>()),
      project_workflow_(std::make_unique<ProjectWorkflow>()),
      materials_(std::make_unique<MaterialService>()),
      textures_(std::make_unique<TextureService>()),
      meshes_(std::make_unique<MeshService>()),
      audios_(std::make_unique<AudioService>()),
      history_(std::make_unique<EditorHistory>()),
      preferences_(std::make_unique<EditorPreferences>()),
      status_(std::make_unique<EditorStatus>()),
      selection_(std::make_unique<SelectionState>()),
      tool_(std::make_unique<ToolState>()),
      placement_(std::make_unique<PlacementController>()),
      view_(std::make_unique<EditorViewState>()),
      sun_sky_(std::make_unique<SunSkyController>()),
      interaction_(std::make_unique<InteractionController>()),
      dock_(std::make_unique<DockState>()),
      session_(std::make_unique<EditorSession>()),
      picker_(std::make_unique<ScenePicker>()),
      gizmo_(std::make_unique<ViewportGizmoOverlay>()),
      overlay_(std::make_unique<ViewportOverlayRenderer>()),
      diagnostics_(std::make_unique<EditorDiagnostics>()),
      workbench_host_(std::make_unique<WorkbenchHost>()),
      dialog_router_(std::make_unique<DialogRouter>()) {}

EditorApp::~EditorApp() = default;

void EditorApp::bindServices() {
    context_ = std::make_unique<EditorContext>(
        options_, ui_, input_, window_, frame_, rasterizer_, layout_, stats_, *document_, *project_workflow_, *materials_,
        *textures_, *meshes_, *audios_, *history_, *preferences_, *status_, *selection_, *tool_, *placement_, *view_,
        *sun_sky_, *interaction_,
        *dock_, *session_, *picker_, *gizmo_, *overlay_, *diagnostics_, *workbench_host_, *workbench_host_,
        *dialog_router_);
    document_->bindContext(*context_);
    project_workflow_->bindContext(*context_);
    materials_->bindContext(*context_);
    textures_->bindContext(*context_);
    meshes_->bindContext(*context_);
    audios_->bindContext(*context_);
    history_->bindContext(*context_);
    preferences_->bindContext(*context_);
    sun_sky_->bindContext(*context_);
    placement_->bindContext(*context_);
    interaction_->bindContext(*context_);
    session_->bindContext(*context_);
    picker_->bindContext(*context_);
    gizmo_->bindContext(*context_);
    overlay_->bindContext(*context_);
    diagnostics_->bindContext(*context_);
    workbench_host_->bindContext(*context_);
    dialog_router_->bindContext(*context_);
    input_router_ = std::make_unique<EditorInputRouter>(*context_);
    session_->setupScriptBindings();
}
void EditorApp::applyLoadedPreferences() {
    interactive_mode_ = options_.screenshot_path.empty() && !options_.hidden && options_.bench_seconds <= 0.0f;
    if (interactive_mode_ && !options_.packaged) preferences_->loadSettings();
    const auto& loaded = preferences_->settings_;
    if (interactive_mode_ && loaded.loaded) {
        if (!options_.width_explicit && loaded.window_width >= 640) options_.width = loaded.window_width;
        if (!options_.height_explicit && loaded.window_height >= 480) options_.height = loaded.window_height;
        if (std::isfinite(loaded.screen_log_lifetime)) {
            session_->screen_log_lifetime_ = std::clamp(loaded.screen_log_lifetime, 0.5f, 30.0f);
        }
        for (int i = 0; i < 4; ++i) session_->screen_log_colors_[i] = loaded.screen_log_colors[i];
    }
    reload();
    const Lang system_lang = detectSystemLanguage();
    Lang start_lang = options_.lang_explicit ? parseLanguage(options_.lang, system_lang) : system_lang;
    if (interactive_mode_ && loaded.loaded && !options_.lang_explicit && loaded.has_lang) {
        start_lang = parseLanguage(loaded.lang, start_lang);
    }
    setLanguage(start_lang);
    theme::reload();
    if (interactive_mode_ && loaded.loaded) {
        const int theme_idx = theme::findById(loaded.theme_id);
        if (theme_idx >= 0) theme::setIndex(theme_idx);
    }
    status_->status_ = tr(Str::StatusReady);
    preferences_->window_normal_width_ = options_.width;
    preferences_->window_normal_height_ = options_.height;
}

int EditorApp::initWindowAndUi() {
    if (window_.init(tr(Str::AppTitle), options_.width, options_.height, nullptr, false) != 0) {
        LOG_FILE_ERROR("failed to create editor window");
        return -1;
    }
    window_created_ = true;
    const auto& loaded = preferences_->settings_;
    if (!options_.hidden && interactive_mode_ && loaded.loaded && loaded.maximized) {
        preferences_->window_maximized_ = true;
    }
    window_.setVSync(options_.bench_seconds <= 0.0f);
    rasterizer_.setSharedDevice(window_.d3dDevice(), window_.d3dContext());
    ui_.init();
    ui_created_ = true;
    ui_.setColorPickerRandomLabel(pick("随机取色", "Random color"));
    buildUiTree();
    if (!options_.ui_gdi && options_.screenshot_path.empty() && window_.backbufferView() &&
        ui_renderer_.init(window_.d3dDevice(), window_.d3dContext())) {
        ui_.setGpuRenderer(&ui_renderer_);
        window_.setUiOverlay(&ui_renderer_);
    }
    if (!options_.hidden) window_.show(preferences_->window_maximized_);
    showLoadingScreen(pick("正在准备编辑器资源...", "Preparing editor resources..."), 0.08f);
    return 0;
}

void EditorApp::showLoadingScreen(const std::string& message, float progress) {
    if (!window_created_ || !ui_created_ || options_.hidden || !window_.handle()) return;
    const int w = window_.width();
    const int h = window_.height();
    if (w <= 0 || h <= 0) return;
    ui_.setStyle(&theme::palette());
    ui_.beginFrame(window_.surface(), w, h, input_, window_.deviceContext());
    const auto& palette = theme::palette();
    ui_.fill(0, 0, w, h, palette.panel_bg);
    const int card_w = std::min(460, std::max(280, w - 48));
    const int card_h = 176;
    const int card_x = (w - card_w) / 2;
    const int card_y = (h - card_h) / 2;
    ui_.roundedRect(card_x, card_y, card_w, card_h, 12, palette.panel_border);
    ui_.roundedRect(card_x + 1, card_y + 1, card_w - 2, card_h - 2, 11, palette.panel_bg_soft);
    const char* title = tr(Str::AppTitle);
    const int title_w = ui_.textWidth(title, 24, true);
    ui_.text(card_x + (card_w - title_w) / 2, card_y + 26, title, palette.text, 24, true);
    const char* subtitle = tr(Str::AppSubtitle);
    const int subtitle_w = ui_.textWidth(subtitle, 12, false);
    ui_.text(card_x + (card_w - subtitle_w) / 2, card_y + 62, subtitle, palette.text_dim, 12, false);
    const int message_w = ui_.textWidth(message.c_str(), 13, false);
    ui_.text(card_x + (card_w - message_w) / 2, card_y + 98, message.c_str(), palette.text, 13, false);
    const int bar_x = card_x + 48;
    const int bar_w = card_w - 96;
    const int bar_y = card_y + card_h - 38;
    ui_.fill(bar_x, bar_y, bar_w, 6, palette.panel_border);
    const int fill_w = static_cast<int>(static_cast<float>(bar_w) * std::clamp(progress, 0.0f, 1.0f));
    if (fill_w > 0) ui_.fill(bar_x, bar_y, fill_w, 6, palette.accent);
    ui_.endFrame();
    window_.present(false, false);
}

int EditorApp::initWorldAndProject() {
    const auto t_world = std::chrono::steady_clock::now();
    if (document_->world_.init(128, 128, 4.0f) != 0) return -1;
    world_initialized_ = true;
    document_->world_.setActorFactory([this](const std::string& type_key) {
        return document_->createActorForClass(type_key);
    });
    LOG_FILE_INFO("startup timing: world_init {} ms", formatString("%.1f", elapsedMs(t_world)));

    const auto& loaded = preferences_->settings_;
    const bool try_last = interactive_mode_ && loaded.loaded && !loaded.last_project.empty();
    const bool try_cli = !options_.project_path.empty();
    bool project_loaded = false;
    if (try_last) {
        const auto t_load = std::chrono::steady_clock::now();
        if (project_workflow_->loadProjectFromFile(loaded.last_project)) {
            project_loaded = true;
            const int active = document_->project_.activeMap();
            const std::string active_name =
                active >= 0 && active < static_cast<int>(document_->project_.maps().size())
                    ? document_->project_.maps()[static_cast<size_t>(active)].name
                    : std::string();
            LOG_FILE_INFO("auto-loaded last project {} (map {})", loaded.last_project, active_name);
        } else {
            LOG_FILE_WARN("failed to auto-load last project {}", loaded.last_project);
        }
        LOG_FILE_INFO("startup timing: load_last_project {} ms", formatString("%.1f", elapsedMs(t_load)));
    }
    if (try_cli) {
        const auto t_load = std::chrono::steady_clock::now();
        if (project_workflow_->loadProjectFromFile(options_.project_path)) {
            project_loaded = true;
            LOG_FILE_INFO("loaded project from command line: {}", options_.project_path);
        } else {
            LOG_FILE_WARN("failed to load project from command line: {}", options_.project_path);
        }
        LOG_FILE_INFO("startup timing: load_cli_project {} ms", formatString("%.1f", elapsedMs(t_load)));
    }
    if (!project_loaded) {
        const auto t_demo = std::chrono::steady_clock::now();
        document_->world_.buildDemoScene(options_.seed);
        LOG_FILE_INFO("startup timing: demo_scene {} ms", formatString("%.1f", elapsedMs(t_demo)));
        const auto t_default = std::chrono::steady_clock::now();
        document_->initDefaultProject();
        LOG_FILE_INFO("startup timing: default_project {} ms", formatString("%.1f", elapsedMs(t_default)));
        const auto t_materials = std::chrono::steady_clock::now();
        materials_->reloadMaterials();
        LOG_FILE_INFO("startup timing: materials_reload {} ms", formatString("%.1f", elapsedMs(t_materials)));
    }
    return 0;
}

void EditorApp::prewarmMaterialShaders() {
    if (!materials_) return;
    if (!interactive_mode_ && !options_.material_editor) return;
    std::vector<const core::MaterialAsset*> candidates;
    const auto add_batch = [&](const std::vector<const core::MaterialAsset*>& list) {
        for (const core::MaterialAsset* material : list) {
            if (material && !material->id.empty()) candidates.push_back(material);
        }
    };
    add_batch(materials_->materials_.builtinMaterials());
    add_batch(materials_->materials_.projectMaterials());
    add_batch(materials_->materials_.instanceMaterials());
    std::vector<const core::MaterialAsset*> unique;
    std::unordered_set<std::string> seen;
    for (const core::MaterialAsset* material : candidates) {
        const std::string key = material->id + ":" + core::materialGraphKey(*material);
        if (seen.insert(key).second) unique.push_back(material);
    }
    if (unique.empty()) return;
    core::ensureBuiltinMaterialNodeClasses();

    // 收集工程中每张地图的地形多材质混合着色器组合（按槽位材质），与单材质着色器一起后台预编译：
    // 载入/切换地图时直接命中磁盘缓存，材质遮罩立即出现，不必等待数秒的首次 D3DCompile。
    struct TerrainBlendRecipe {
        std::string signature;
        std::vector<const core::MaterialAsset*> layers;
    };
    std::vector<TerrainBlendRecipe> terrain_recipes;
    {
        std::unordered_set<std::string> seen_recipes;
        for (const core::ProjectMap& map : document_->project_.maps()) {
            const std::vector<std::string> ids = core::parseTerrainMaterialIdsFromScene(map.scene_text);
            if (ids.empty()) continue;
            if (ids.size() <= 1) continue;  // 仅底色槽时单材质路径即可，无需混合着色器。
            TerrainBlendRecipe recipe;
            recipe.signature = "terrain_blend";
            for (size_t i = 0; i < ids.size(); ++i) {
                std::string id = ids[i].empty() ? std::string("builtin:terrain_default") : ids[i];
                const core::MaterialAsset* asset = materials_->materials_.find(id);
                if (!asset) asset = materials_->materials_.find("builtin:terrain_default");
                if (!asset) asset = materials_->materials_.find("builtin:default");
                if (!asset) {
                    recipe.layers.clear();
                    break;
                }
                recipe.layers.push_back(asset);
                recipe.signature += "|" + asset->id + ":" + core::materialGraphKey(*asset);
            }
            if (recipe.layers.size() <= 1) continue;
            if (seen_recipes.insert(recipe.signature).second) terrain_recipes.push_back(std::move(recipe));
        }
    }

    const auto t_total = std::chrono::steady_clock::now();
    const size_t count = unique.size() + terrain_recipes.size();
    showLoadingScreen(pick("正在准备材质着色器...", "Preparing material shaders..."), 0.55f);
    const unsigned hw = std::thread::hardware_concurrency();
    const size_t worker_count = std::min(count, static_cast<size_t>(std::clamp<unsigned>(hw == 0 ? 4 : hw, 1, 8)));
    std::atomic<size_t> next_index{0};
    std::atomic<size_t> finished{0};
    std::vector<std::thread> workers;
    workers.reserve(worker_count);
    for (size_t worker = 0; worker < worker_count; ++worker) {
        workers.emplace_back([&]() {
            for (;;) {
                const size_t index = next_index.fetch_add(1);
                if (index >= count) break;
                std::string error;
                if (index < unique.size()) {
                    if (!core::precompileMaterialFullShaderToDisk(*unique[index], &error)) {
                        LOG_FILE_WARN("material shader precompile failed: {} ({})", unique[index]->id, error);
                    }
                } else {
                    const TerrainBlendRecipe& recipe = terrain_recipes[index - unique.size()];
                    if (!core::precompileTerrainBlendShaderToDisk(recipe.layers, &error)) {
                        LOG_FILE_WARN("terrain blend shader precompile failed ({})", error);
                    }
                }
                finished.fetch_add(1);
            }
        });
    }
    while (finished.load() < count) {
        if (window_created_ && !options_.hidden) window_.pump(&input_);
        const size_t done = finished.load();
        const std::string message =
            formatString(pick("正在准备材质着色器 (%d/%d)...", "Preparing material shaders (%d/%d)..."),
                         static_cast<int>(done), static_cast<int>(count));
        const float progress = 0.55f + 0.24f * (static_cast<float>(done) / static_cast<float>(count));
        showLoadingScreen(message, progress);
        if (done < count) std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    for (std::thread& worker : workers) {
        if (worker.joinable()) worker.join();
    }
    LOG_FILE_INFO("startup timing: material_compile_cache {} ms", formatString("%.1f", elapsedMs(t_total)));
    const auto t_pipeline = std::chrono::steady_clock::now();
    for (size_t i = 0; i < unique.size(); ++i) {
        showLoadingScreen(pick("正在准备材质预览...", "Preparing material previews..."),
                          0.80f + 0.07f * (static_cast<float>(i) / static_cast<float>(unique.size())));
        rasterizer_.prewarmMaterial(*unique[i]);
    }
    LOG_FILE_INFO("startup timing: material_prewarm_pipelines {} ms", formatString("%.1f", elapsedMs(t_pipeline)));
    LOG_FILE_INFO("startup timing: material_prewarm total {} ms", formatString("%.1f", elapsedMs(t_total)));
}

void EditorApp::initCameraState() {
    const auto& loaded = preferences_->settings_;
    core::OrbitCamera& camera = view_->camera_;
    camera.focus(core::Vec3(0.0f, 20.0f, 0.0f), 305.0f);
    camera.yaw = -2.35f;
    camera.pitch = 0.34f;
    camera.fov_y_deg = 52.0f;
    if (!document_->project_.maps().empty()) {
        int active = document_->project_.activeMap();
        if (active < 0) active = 0;
        if (active >= static_cast<int>(document_->project_.maps().size())) {
            active = static_cast<int>(document_->project_.maps().size()) - 1;
        }
        const core::ProjectMap& map = document_->project_.maps()[static_cast<size_t>(active)];
        if (std::isfinite(map.camera_x) && std::isfinite(map.camera_y) && std::isfinite(map.camera_z) &&
            std::isfinite(map.camera_distance) && std::isfinite(map.camera_yaw) && std::isfinite(map.camera_pitch)) {
            camera.target = core::Vec3(map.camera_x, map.camera_y, map.camera_z);
            camera.distance = std::clamp(map.camera_distance, 1.0f, 20000.0f);
            camera.yaw = map.camera_yaw;
            camera.pitch = std::clamp(map.camera_pitch, -1.5f, 1.5f);
        }
    }
    if (options_.camera_distance > 1.0f) camera.distance = options_.camera_distance;
    if (options_.camera_target_set) {
        camera.target = core::Vec3(options_.camera_target[0], options_.camera_target[1], options_.camera_target[2]);
    }
    if (options_.camera_pitch >= 0.0f) camera.pitch = options_.camera_pitch;
    if (interactive_mode_ && loaded.loaded && std::isfinite(loaded.camera_speed)) {
        view_->camera_move_speed_ = std::clamp(loaded.camera_speed, 0.1f, 50.0f);
    }
    if (interactive_mode_ && loaded.loaded && std::isfinite(loaded.class_editor_camera_speed)) {
        workbench_host_->setClassEditorCameraSpeed(std::clamp(loaded.class_editor_camera_speed, 0.1f, 50.0f));
    }
}

void EditorApp::initToolAndDockState() {
    const auto& loaded = preferences_->settings_;
    sun_sky_->syncSunAngles();
    sun_sky_->sun_last_state_ = document_->world_.sun();
    sun_sky_->sun_change_active_ = false;
    sun_sky_->sky_last_state_ = document_->world_.sky();
    sun_sky_->sky_change_active_ = false;
    const auto& regions = document_->world_.regions().regions();
    tool_->active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
    int initial_tool = options_.tool;
    if (!options_.tool_explicit && interactive_mode_ && loaded.loaded && loaded.has_tool) {
        initial_tool = loaded.tool;
    }
    initial_tool = initial_tool < 0 ? 0 : (initial_tool > 2 ? 2 : initial_tool);
    tool_->tool_ = static_cast<ToolMode>(initial_tool);
    dock_->active_dock_panel_ = static_cast<int>(tool_->tool_);
    {
        const core::ProjectViewState& view_state = document_->project_.viewState();
        view_->show_regions_ = view_state.show_regions;
        view_->show_light_gizmos_ = view_state.show_light_gizmos;
    }
    if (interactive_mode_ && loaded.loaded) {
        view_->show_colliders_ = loaded.viewport_show_colliders;
        view_->show_object_outlines_ = loaded.viewport_show_object_outlines;
        view_->show_contours_ = loaded.viewport_show_map_grid;
        view_->show_audio_ranges_ = loaded.viewport_show_audio_ranges;
        view_->show_camera_angle_guides_ = loaded.viewport_show_camera_angle_guides;
        view_->show_mesh_wireframe_ = loaded.viewport_show_mesh_wireframe;
        view_->show_xray_ = loaded.viewport_show_xray;
        tool_->object_category_ = static_cast<ObjectCategory>(std::clamp(loaded.object_category, 0, 2));
        dock_->dock_open_[static_cast<int>(ToolMode::Terrain)] = loaded.dock_terrain;
        dock_->dock_open_[static_cast<int>(ToolMode::Region)] = loaded.dock_region;
        dock_->dock_open_[static_cast<int>(ToolMode::Object)] = loaded.dock_object;
        dock_->dock_open_[3] = loaded.dock_object_browser;
        dock_->dock_open_[4] = loaded.dock_material_browser;
        dock_->left_panel_width_ = std::max(272, loaded.left_panel_width);
        dock_->right_panel_collapsed_ = loaded.right_panel_collapsed;
    }
    if (options_.tool_explicit) {
        dock_->dock_open_[static_cast<int>(tool_->tool_)] = true;
    } else {
        dock_->normalizeDockPanels();
    }
    if (options_.object_category >= 0) {
        tool_->object_category_ = static_cast<ObjectCategory>(std::clamp(options_.object_category, 0, 2));
    }
    if (options_.vegetation_browser) {
        tool_->tool_ = ToolMode::Terrain;
        tool_->vegetation_browser_ = true;
        tool_->vegetation_paint_ = false;
        tool_->vegetation_erase_ = false;
        dock_->dock_open_[static_cast<int>(ToolMode::Terrain)] = true;
        dock_->active_dock_panel_ = static_cast<int>(ToolMode::Terrain);
    }
}

void EditorApp::initLayoutAndStartupModes() {
    layout();
    frame_.resize(std::max(1, layout_.canvas_.w), std::max(1, layout_.canvas_.h));
    view_->camera_.setViewport(std::max(1, layout_.canvas_.w), std::max(1, layout_.canvas_.h));
    if (options_.class_editor) {
        const std::vector<std::shared_ptr<core::Actor>>& actors = document_->world_.actors();
        if (!actors.empty() && actors[0]) {
            selection_->selected_object_id_ = actors[0]->id();
            workbench_host_->openClassEditorForActor(*actors[0]);
        }
    }
    if (options_.material_editor) {
        LOG_FILE_INFO("opening material editor (QA mode), builtins={} project={}",
                      materials_->materials_.builtinMaterials().size(),
                      materials_->materials_.projectMaterials().size());
        std::string material_id = "builtin:pbr";
        const std::vector<const core::MaterialAsset*> project_materials = materials_->materials_.projectMaterials();
        if (!project_materials.empty() && project_materials[0]) material_id = project_materials[0]->id;
        workbench_host_->openMaterialEditor(material_id);
    }
    if (options_.everything_editor) workbench_host_->openEverythingEditor();
    if (options_.create_class_dialog) dialog_router_->openCreateClass();
    LOG_FILE_INFO("editor ready ({}x{})", options_.width, options_.height);
}

int EditorApp::init(const AppOptions& options) {
    const auto startup_begin = std::chrono::steady_clock::now();
    options_ = options;
    core::Logger::instance().setLogFile("stg_editor_log.txt");
    auto stage_begin = std::chrono::steady_clock::now();
    bindServices();
    LOG_FILE_INFO("startup timing: bind_services {} ms", formatString("%.1f", elapsedMs(stage_begin)));

    stage_begin = std::chrono::steady_clock::now();
    applyLoadedPreferences();
    LOG_FILE_INFO("startup timing: preferences {} ms", formatString("%.1f", elapsedMs(stage_begin)));

    stage_begin = std::chrono::steady_clock::now();
    if (initWindowAndUi() != 0) return -1;
    LOG_FILE_INFO("startup timing: window_and_ui {} ms", formatString("%.1f", elapsedMs(stage_begin)));

    showLoadingScreen(pick("正在加载世界与项目...", "Loading world and project..."), 0.35f);
    stage_begin = std::chrono::steady_clock::now();
    if (initWorldAndProject() != 0) return -1;
    LOG_FILE_INFO("startup timing: world_and_project {} ms", formatString("%.1f", elapsedMs(stage_begin)));

    stage_begin = std::chrono::steady_clock::now();
    prewarmMaterialShaders();
    LOG_FILE_INFO("startup timing: material_prewarm {} ms", formatString("%.1f", elapsedMs(stage_begin)));

    stage_begin = std::chrono::steady_clock::now();
    initCameraState();
    initToolAndDockState();
    LOG_FILE_INFO("startup timing: camera_and_tool {} ms", formatString("%.1f", elapsedMs(stage_begin)));

    showLoadingScreen(pick("正在初始化编辑器界面...", "Preparing editor interface..."), 0.90f);
    stage_begin = std::chrono::steady_clock::now();
    initLayoutAndStartupModes();
    LOG_FILE_INFO("startup timing: layout_and_startup_modes {} ms", formatString("%.1f", elapsedMs(stage_begin)));
    LOG_FILE_INFO("startup timing: total {} ms", formatString("%.1f", elapsedMs(startup_begin)));
    return 0;
}

int EditorApp::destroy() {
    core::shutdownMaterialShaderCompileWorker();
    if (workbench_host_) workbench_host_->persistWorkbenchDataBeforeSave();
    if (project_workflow_) project_workflow_->persistEditorMetadata();
    if (interactive_mode_ && !options_.packaged && preferences_ && context_) preferences_->saveSettings();
    if (status_) status_->cancelStatusTimer();
    if (session_) {
        session_->endRunSession();
        session_->clearScreenLogs();
    }
    if (workbench_host_) workbench_host_->releaseWorkbenches();
    ui_background_.reset();
    ui_popups_.reset();
    ui_modal_.reset();
    if (ui_created_) {
        ui_.setGpuRenderer(nullptr);
        ui_renderer_.shutdown();
        ui_.destroy();
        ui_created_ = false;
    }
    if (world_initialized_) {
        document_->world_.destroy();
        world_initialized_ = false;
    }
    if (window_created_) {
        window_.setUiOverlay(nullptr);
        window_.destroy();
        window_created_ = false;
    }
    return 0;
}

void EditorApp::throttleToFrameLimit() {
    const auto graphics = preferences_->effectiveGraphics();
    window_.setVSync(graphics.vsync);
    if (graphics.fps_limit != previous_limit_) {
        next_frame_ = std::chrono::steady_clock::now();
        previous_limit_ = graphics.fps_limit;
    }
    if (graphics.fps_limit <= 0) return;
    const double target_frame_ms = 1000.0 / graphics.fps_limit;
    const auto now = std::chrono::steady_clock::now();
    if (next_frame_ > now) {
        const double remain_ms =
            static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(next_frame_ - now).count()) /
            1000.0;
        if (remain_ms > 2.0) Sleep(static_cast<DWORD>(remain_ms - 1.5));
        while (std::chrono::steady_clock::now() < next_frame_) std::this_thread::yield();
    } else if (now - next_frame_ > std::chrono::milliseconds(100)) {
        next_frame_ = now;
    }
    next_frame_ += std::chrono::microseconds(static_cast<long long>(target_frame_ms * 1000.0));
}

bool EditorApp::stepFrame(bool screenshot_mode, bool bench_mode) {
    frame_start_ = std::chrono::steady_clock::now();
    const bool play_active_before = session_ && session_->run_mode_ == RunMode::Play;
    if (!window_.pump(&input_, play_active_before)) return false;
    core::Timer::instance().pump();
    if (ui_.usingGpu() && !window_.backbufferView()) {
        ui_.setGpuRenderer(nullptr);
        window_.setUiOverlay(nullptr);
        ui_renderer_.shutdown();
    }
    const float frame_dt = core::clampf(input_.delta_time, 0.0f, 0.1f);
    updateWorldAndSession(frame_dt);
    // 游玩窗体已经独立渲染；主编辑器此时暂停重复渲染，避免与游玩窗口抢占帧时间。
    if (session_ && session_->run_mode_ == RunMode::Play && !screenshot_mode && !bench_mode) return true;
    updateWindowState();
    layoutViewportFrame();
    auto t_ui_input = std::chrono::steady_clock::now();
    updateUi();
    // UI 输入帧遍历（含节点 update 与 inputSelf）单独计时，供评估双遍遍历成本。
    if (bench_mode) bench_ms_ui_input_.push_back(static_cast<float>(elapsedMs(t_ui_input)));
    const bool first_frame = frames_drawn_ == 0;
    auto t_stage = std::chrono::steady_clock::now();
    handleInput();
    if (session_ && session_->run_mode_ == RunMode::Test) session_->syncTestViewCamera();
    updateCursor();
    renderActiveViewport();
    const bool rendered_direct = workbench_host_->activeWorkbench() == WorkbenchKind::Main && view_->render_result_.direct;
    if (first_frame) {
        LOG_FILE_INFO("frame timing: first_render {} ms", formatString("%.1f", elapsedMs(t_stage)));
    }
    if (bench_mode) bench_ms_render_.push_back(static_cast<float>(elapsedMs(t_stage)));
    t_stage = std::chrono::steady_clock::now();
    drawFrame(bench_mode);
    presentFrame(rendered_direct, bench_mode);
    if (first_frame) {
        LOG_FILE_INFO("frame timing: first_draw_present {} ms", formatString("%.1f", elapsedMs(t_stage)));
    }
    updateFrameStats();
    if (screenshot_mode) {
        t_stage = std::chrono::steady_clock::now();
        diagnostics_->exportScreenshot(options_.screenshot_path);
        LOG_FILE_INFO("frame timing: screenshot_export {} ms", formatString("%.1f", elapsedMs(t_stage)));
        return false;
    }
    return true;
}

void EditorApp::updateWorldAndSession(float frame_dt) {
    if (session_->run_mode_ == RunMode::Play) {
        if (!session_->updatePlayWindow()) return;
        core::SoundSystem::instance().setListener(session_->play_camera_.position(), session_->play_camera_.right());
        document_->world_.update(frame_dt);
    } else if (session_->run_mode_ == RunMode::Test) {
        core::SoundSystem::instance().setListener(view_->camera_.position(), view_->camera_.right());
        document_->world_.update(frame_dt);
    } else {
        document_->world_.advanceVegetation(frame_dt);
    }
    if (document_->world_.probes.baking) document_->world_.probes.advance(document_->world_, 2);
    if (session_->run_mode_ == RunMode::Play) session_->renderPlayWindow();
}

void EditorApp::updateWindowState() {
    if (!interactive_mode_) return;
    HWND hwnd = static_cast<HWND>(window_.handle());
    if (!hwnd) return;
    preferences_->window_maximized_ = IsZoomed(hwnd) != 0;
    if (!preferences_->window_maximized_) {
        preferences_->window_normal_width_ = std::max(640, window_.width());
        preferences_->window_normal_height_ = std::max(480, window_.height());
    }
}

void EditorApp::layoutViewportFrame() {
    layout();
    if (workbench_host_->activeWorkbench() != WorkbenchKind::Main) return;
    const int cw = std::max(1, layout_.canvas_.w);
    const int ch = std::max(1, layout_.canvas_.h);
    if (frame_.width != cw || frame_.height != ch) frame_.resize(cw, ch);
    view_->camera_.setViewport(cw, ch);
}

void EditorApp::updateCursor() {
    const WorkbenchKind active_kind = workbench_host_->activeWorkbench();
    const bool resize_cursor =
        active_kind == WorkbenchKind::Main && (dock_->resizing_left_panel_ || dock_->left_panel_resize_hover_);
    const bool splitter_cursor = active_kind == WorkbenchKind::MaterialEditor && workbench_host_->splitterHot();
    core::CursorKind kind = core::CursorKind::Arrow;
    if (resize_cursor || splitter_cursor) {
        kind = core::CursorKind::SizeWE;
    } else {
        switch (ui_.cursorShape()) {
            case core::UiCursor::Hand: kind = core::CursorKind::Hand; break;
            case core::UiCursor::SizeWE: kind = core::CursorKind::SizeWE; break;
            case core::UiCursor::SizeNS: kind = core::CursorKind::SizeNS; break;
            case core::UiCursor::SizeNWSE: kind = core::CursorKind::SizeNWSE; break;
            case core::UiCursor::SizeNESW: kind = core::CursorKind::SizeNESW; break;
            case core::UiCursor::SizeAll: kind = core::CursorKind::SizeAll; break;
            default: kind = core::CursorKind::Arrow; break;
        }
    }
    window_.setCursorKind(kind);
}

void EditorApp::renderActiveViewport() {
    if (!workbench_host_->renderActiveWorkbenchViewport()) overlay_->renderScene();
}

void EditorApp::drawFrame(bool bench_mode) {
    auto t_stage = std::chrono::steady_clock::now();
    ui_.setStyle(&theme::palette());
    ui_.beginDrawPass();
    drawUi();
    ui_.endFrame();
    if (bench_mode) bench_ms_ui_.push_back(static_cast<float>(elapsedMs(t_stage)));
}

void EditorApp::presentFrame(bool rendered_direct, bool bench_mode) {
    auto t_stage = std::chrono::steady_clock::now();
    view_->render_ms_ = static_cast<float>(elapsedMs(frame_start_));
    const bool presented = window_.present(rendered_direct, !view_->pending_screenshot_.empty());
    if (!view_->pending_screenshot_.empty()) {
        if (presented) diagnostics_->exportScreenshot(view_->pending_screenshot_);
        else LOG_FILE_ERROR("Screenshot capture failed");
        view_->pending_screenshot_.clear();
    }
    if (bench_mode) bench_ms_present_.push_back(static_cast<float>(elapsedMs(t_stage)));
}

void EditorApp::updateFrameStats() {
    auto frame_end = std::chrono::steady_clock::now();
    stats_.last_frame_ms_ =
        static_cast<float>(std::chrono::duration_cast<std::chrono::microseconds>(frame_end - frame_start_).count()) /
        1000.0f;
    stats_.fps_accum_ += input_.delta_time;
    if (ui_.usingGpu() && ui_renderer_.presentCount() == 0 && frames_drawn_ > 30) {
        ui_.setGpuRenderer(nullptr);
        window_.setUiOverlay(nullptr);
        LOG_FILE_INFO("GPU UI produced no frames; falling back to GDI UI");
    }
    ++frames_drawn_;
    ++stats_.fps_frames_;
    if (stats_.fps_accum_ >= 0.5f) {
        stats_.fps_ = static_cast<float>(stats_.fps_frames_) / stats_.fps_accum_;
        stats_.fps_accum_ = 0.0f;
        stats_.fps_frames_ = 0;
    }
}

bool EditorApp::reportBenchIfDone() {
    bench_samples_.push_back(stats_.last_frame_ms_ + 1e-4f);
    const double elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - bench_start_).count();
    if (elapsed < options_.bench_seconds) return false;
    std::sort(bench_samples_.begin(), bench_samples_.end());
    const size_t n = bench_samples_.size();
    float sum = 0.0f;
    for (float v : bench_samples_) sum += v;
    const float avg = n ? sum / static_cast<float>(n) : 0.0f;
    const float p50 = n ? bench_samples_[n / 2] : 0.0f;
    const float p95 = n ? bench_samples_[static_cast<size_t>(n * 95 / 100)] : 0.0f;
    const float worst = n ? bench_samples_.back() : 0.0f;
    std::printf("[bench] frames=%zu avg=%.2fms p50=%.2f p95=%.2f max=%.2f fps=%.1f\n", n,
                static_cast<double>(avg), static_cast<double>(p50), static_cast<double>(p95),
                static_cast<double>(worst), static_cast<double>(1000.0f / std::max(0.001f, avg)));
    std::printf("[bench] stage: scene=%.2fms ui=%.2fms present=%.2fms\n", averageMs(bench_ms_render_),
                averageMs(bench_ms_ui_), averageMs(bench_ms_present_));
    const double ui_input_ms = averageMs(bench_ms_ui_input_);
    const double ui_draw_ms = averageMs(bench_ms_ui_);
    std::printf("[bench] ui traversal: input=%.2fms draw=%.2fms total=%.2fms\n", ui_input_ms, ui_draw_ms,
                ui_input_ms + ui_draw_ms);
    LOG_FILE_INFO("bench: frames={} avg={}ms p50={} p95={} max={} scene={}ms ui={}ms present={}ms", n, avg, p50, p95,
                  worst, averageMs(bench_ms_render_), averageMs(bench_ms_ui_), averageMs(bench_ms_present_));
    LOG_FILE_INFO("bench ui traversal: input={}ms draw={}ms total={}ms", ui_input_ms, ui_draw_ms,
                  ui_input_ms + ui_draw_ms);
    return true;
}

int EditorApp::run() {
    const bool screenshot_mode = !options_.screenshot_path.empty();
    const bool bench_mode = options_.bench_seconds > 0.0f;
    next_frame_ = std::chrono::steady_clock::now();
    previous_limit_ = -1;
    bench_start_ = std::chrono::steady_clock::now();
    bench_samples_.clear();
    if (bench_mode) bench_samples_.reserve(4096);
    while (true) {
        throttleToFrameLimit();
        if (!stepFrame(screenshot_mode, bench_mode)) break;
        if (bench_mode) {
            if (reportBenchIfDone()) break;
            continue;
        }
    }
    return 0;
}

void EditorApp::layout() {
    const int w = window_.width();
    const int h = window_.height();
    const int top_h = 46;
    const int tabs_h = 30;
    const int bottom_h = 30;
    const int right_full_w = 296;
    const int right_w = dock_->right_panel_collapsed_ ? 28 : right_full_w;
    const int min_left_w = 272;
    const int max_left_w = std::max(min_left_w, w / 2);
    dock_->left_panel_width_ = std::clamp(std::max(min_left_w, dock_->left_panel_width_), min_left_w, max_left_w);
    const int left_w = dock_->left_panel_width_;
    const int content_top = top_h + tabs_h;
    const int area_h = h - content_top - bottom_h;
    layout_.top_bar_ = EditorRect{0, 0, w, top_h};
    layout_.workbench_tabs_ = EditorRect{0, top_h, w, tabs_h};
    layout_.bottom_bar_ = EditorRect{0, h - bottom_h, w, bottom_h};
    layout_.left_panel_ = EditorRect{0, content_top, left_w, area_h};
    layout_.right_panel_ = EditorRect{w - right_w, content_top, right_w, area_h};
    int cw = w - left_w - right_w;
    layout_.canvas_ = EditorRect{left_w, content_top, cw > 40 ? cw : 40, area_h};
    const int speed_w = 115;
    const int menu_w = 118;
    const int gap = 8;
    const int speed_h = 34;
    const int group_w = speed_w + gap + menu_w;
    const int group_x = layout_.canvas_.x + (layout_.canvas_.w - group_w) / 2;
    layout_.camera_speed_rect_ = EditorRect{group_x, layout_.canvas_.y + 10, speed_w, speed_h};
    layout_.viewport_menu_rect_ = EditorRect{group_x + speed_w + gap, layout_.canvas_.y + 10, menu_w, speed_h};
    const int workbench_h = layout_.bottom_bar_.y;
    workbench_host_->layoutWorkbenches(w, workbench_h);
    if (ui_background_) ui_background_->layout();
}

void EditorApp::buildUiTree() {
    ui_background_ = std::make_unique<core::UiGroupNode>();
    ui_background_->addChild(std::make_unique<TopBarPanel>(*context_));
    ui_background_->addChild(std::make_unique<WorkbenchTabBarPanel>(*context_));
    std::unique_ptr<LeftDockPanel> left_dock = std::make_unique<LeftDockPanel>(*context_);
    left_dock->addContent(static_cast<int>(ToolMode::Terrain), std::make_unique<TerrainSectionPanel>(*context_));
    left_dock->addContent(static_cast<int>(ToolMode::Region), std::make_unique<RegionSectionPanel>(*context_));
    left_dock->addContent(static_cast<int>(ToolMode::Object), std::make_unique<ObjectSectionPanel>(*context_));
    left_dock->addContent(3, std::make_unique<ObjectListPanel>(*context_));
    left_dock->addContent(4, std::make_unique<MaterialBrowserPanel>(*context_));
    auto right_panel = std::make_unique<RightPanelPanel>(*context_, std::make_unique<ParamPanel>(*context_));
    MainWorkbench* main_workbench = static_cast<MainWorkbench*>(ui_background_->addChild(std::make_unique<MainWorkbench>(
        *context_, std::make_unique<CanvasOverlayPanel>(*context_), std::move(left_dock),
        std::move(right_panel))));
    core::UiGroupNode* workbench_layer =
        static_cast<core::UiGroupNode*>(ui_background_->addChild(std::make_unique<core::UiGroupNode>()));
    workbench_host_->setLayer(workbench_layer);
    ui_background_->addChild(std::make_unique<BottomBarPanel>(*context_));
    workbench_host_->registerMainWorkbench(main_workbench);
    ui_popups_ = std::make_unique<core::UiGroupNode>();
    ui_popups_->addChild(std::make_unique<core::UiFunctionNode>([this](core::Ui&) { ui_.drawPopups(); }));
    ui_modal_ = std::make_unique<core::UiGroupNode>();
    ConfirmDialogPanel* confirm =
        static_cast<ConfirmDialogPanel*>(ui_modal_->addChild(std::make_unique<ConfirmDialogPanel>(*context_)));
    ErrorDialogPanel* error =
        static_cast<ErrorDialogPanel*>(ui_modal_->addChild(std::make_unique<ErrorDialogPanel>(*context_)));
    ProjectDialogPanel* project =
        static_cast<ProjectDialogPanel*>(ui_modal_->addChild(std::make_unique<ProjectDialogPanel>(*context_)));
    SettingsDialogPanel* settings =
        static_cast<SettingsDialogPanel*>(ui_modal_->addChild(std::make_unique<SettingsDialogPanel>(*context_)));
    AboutDialogPanel* about =
        static_cast<AboutDialogPanel*>(ui_modal_->addChild(std::make_unique<AboutDialogPanel>(*context_)));
    CreateClassDialogPanel* create_class =
        static_cast<CreateClassDialogPanel*>(ui_modal_->addChild(std::make_unique<CreateClassDialogPanel>(*context_)));
    TextureImportDialogPanel* texture_import =
        static_cast<TextureImportDialogPanel*>(ui_modal_->addChild(std::make_unique<TextureImportDialogPanel>(*context_)));
    AssetImportDialogPanel* asset_import =
        static_cast<AssetImportDialogPanel*>(ui_modal_->addChild(std::make_unique<AssetImportDialogPanel>(*context_)));
    AudioPlayerDialogPanel* audio_player =
        static_cast<AudioPlayerDialogPanel*>(ui_modal_->addChild(std::make_unique<AudioPlayerDialogPanel>(*context_)));
    dialog_router_->registerDialogs(confirm, error, about, settings, project, create_class, texture_import,
                                    asset_import, audio_player);
}

void EditorApp::drawUi() {
    sun_sky_->applySolarDirection();
    sun_sky_->pollSunUndo();
    sun_sky_->pollSkyUndo();
    if (!document_->world_.sun().enabled) {
        selection_->sun_selected_ = false;
        sun_sky_->sun_direction_active_ = false;
        sun_sky_->sun_drag_ring_ = -1;
        sun_sky_->sun_hover_ring_ = -1;
    }
    if (!document_->world_.sky().enabled) {
        selection_->sky_selected_ = false;
        interaction_->sky_icon_hover_ = false;
    }
    if (tool_->tool_ != ToolMode::Object) interaction_->sky_icon_hover_ = false;
    const bool modal_open = dialog_router_->modalOpen();
    if (modal_open) {
        ui_.suppressInputForBackground();
        if (ui_background_) ui_background_->draw(ui_);
        ui_.restoreInputAfterBackground();
        if (ui_modal_) ui_modal_->draw(ui_);
        if (ui_popups_) ui_popups_->draw(ui_);
        return;
    }
    if (ui_background_) ui_background_->draw(ui_);
    if (ui_popups_) ui_popups_->draw(ui_);
}

void EditorApp::updateUi() {
    const float frame_dt = context_->input.delta_time;
    const bool modal_open = dialog_router_->modalOpen();
    if (!modal_open && ui_background_) ui_background_->update(context_->input, frame_dt);
    if (ui_modal_) ui_modal_->update(context_->input, frame_dt);
    if (ui_popups_) ui_popups_->update(context_->input, frame_dt);
    const int ui_w = window_.width();
    const int ui_h = window_.height();
    if (ui_w <= 0 || ui_h <= 0) return;
    ui_.setStyle(&theme::palette());
    ui_.beginInputFrame(window_.surface(), ui_w, ui_h, context_->input, window_.deviceContext());
    if (modal_open) {
        if (ui_modal_) ui_modal_->input(ui_);
        if (ui_popups_) ui_popups_->input(ui_);
    } else {
        if (ui_background_) ui_background_->input(ui_);
        if (ui_popups_) ui_popups_->input(ui_);
    }
}

void EditorApp::handleInput() {
    if (input_router_) input_router_->handleInput();
}

}  // namespace editor
}  // namespace cec
