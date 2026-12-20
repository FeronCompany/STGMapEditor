#include "app/EditorApp.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <thread>

#include "render/Image.h"
#include "diagnostics/Log.h"
#include "ui/Logo.h"
#include "app/EditorFormat.h"
#include "editor/EditorActors.h"
#include "panels/TerrainSectionPanel.h"
#include "panels/RegionSectionPanel.h"
#include "panels/ObjectSectionPanel.h"
#include "panels/RightPanelPanel.h"
#include "panels/TopBarPanel.h"
#include "panels/BottomBarPanel.h"
#include "panels/CanvasOverlayPanel.h"
#include "panels/LeftDockPanel.h"
#include "panels/ParamPanel.h"
#include "panels/DialogPanels.h"
#include "panels/CreateClassPanel.h"
#include "editor/PdClassStore.h"
#include "workbench/MainWorkbench.h"
#include "workbench/ClassEditorWorkbench.h"
#include "workbench/MaterialEditorWorkbench.h"

#ifndef STG_VERSION
#define STG_VERSION "0.1.0"
#endif

namespace cec {
namespace editor {

int EditorApp::init(const AppOptions& options) {
    options_ = options;
    core::Logger::instance().setLogFile("stg_editor_log.txt");
    session_script_.interpreter().setScreenLogCallback([this](core::LogLevel level, const std::string& message) {
        auto id_box = std::make_shared<core::TimerId>(0);
        const core::TimerId timer_id = core::Timer::instance().delay(
            std::max(0.05f, screen_log_lifetime_), [this, id_box]() {
                const core::TimerId expired = *id_box;
                for (auto it = screen_logs_.begin(); it != screen_logs_.end(); ++it) {
                    if (it->timer_id == expired) {
                        screen_logs_.erase(it);
                        break;
                    }
                }
            });
        *id_box = timer_id;
        ScreenLogEntry entry;
        entry.level = level;
        entry.text = message;
        entry.timer_id = timer_id;
        screen_logs_.push_back(std::move(entry));
        if (screen_logs_.size() > 8) {
            core::Timer::instance().cancel(screen_logs_.front().timer_id);
            screen_logs_.erase(screen_logs_.begin());
        }
    });
    session_script_.interpreter().registerNative("moveActorSimple",
                                                [this](core::ScriptCallContext& context) -> int {
                                                    return nativeMoveActorSimple(context);
                                                });
    session_script_.interpreter().registerNative("applyImpulse",
                                                [this](core::ScriptCallContext& context) -> int {
                                                    return nativeApplyImpulse(context);
                                                });
    session_script_.interpreter().registerNative("applyImpulseWithDirection",
                                                [this](core::ScriptCallContext& context) -> int {
                                                    return nativeApplyImpulseWithDirection(context);
                                                });

    interactive_mode_ = options_.screenshot_path.empty() && !options_.hidden && options_.bench_seconds <= 0.0f;
    if (interactive_mode_ && !options_.packaged) loadSettings();
    if (interactive_mode_ && settings_.loaded) {
        if (!options_.width_explicit && settings_.window_width >= 640) options_.width = settings_.window_width;
        if (!options_.height_explicit && settings_.window_height >= 480) options_.height = settings_.window_height;
        if (std::isfinite(settings_.screen_log_lifetime)) {
            screen_log_lifetime_ = std::clamp(settings_.screen_log_lifetime, 0.5f, 30.0f);
        }
        for (int i = 0; i < 4; ++i) screen_log_colors_[i] = settings_.screen_log_colors[i];
    }

    reload();
    const Lang system_lang = detectSystemLanguage();
    Lang start_lang = options_.lang_explicit ? parseLanguage(options_.lang, system_lang) : system_lang;
    if (interactive_mode_ && settings_.loaded && !options_.lang_explicit && settings_.has_lang) {
        start_lang = parseLanguage(settings_.lang, start_lang);
    }
    setLanguage(start_lang);
    lang_index_ = currentLanguageIndex();
    theme::reload();
    if (interactive_mode_ && settings_.loaded) {
        const int theme_idx = theme::findById(settings_.theme_id);
        if (theme_idx >= 0) theme::setIndex(theme_idx);
    }
    theme_index_ = theme::currentIndex();
    status_ = tr(Str::StatusReady);

    window_normal_width_ = options_.width;
    window_normal_height_ = options_.height;
    if (window_.init(tr(Str::AppTitle), options_.width, options_.height) != 0) {
        LOG_FILE_ERROR("failed to create editor window");
        return -1;
    }
    if (options_.hidden) {
        ShowWindow(static_cast<HWND>(window_.handle()), SW_HIDE);
    } else if (interactive_mode_ && settings_.loaded && settings_.maximized) {
        window_maximized_ = true;
        ShowWindow(static_cast<HWND>(window_.handle()), SW_MAXIMIZE);
    }

    // 基准测试要测真实渲染耗时，不能被垂直同步的等待污染；交互与截图模式则对齐合成器消除撕裂。
    window_.setVSync(options_.bench_seconds <= 0.0f);

    ui_.init();
    ui_.setColorPickerRandomLabel(pick("随机取色", "Random color"));
    buildUiTree();

    // UI 也交给显卡画：字形预先栅格化成图集，每帧只是一个批次 + 一次 Draw。
    // 截图模式仍走 GDI（导出的是 CPU 侧的窗口位图，GPU UI 不在其中）。
    // 必须同时具备后台缓冲 RTV，否则 UI 四边形无处可画（界面会整体消失）。
    if (!options.ui_gdi && options.screenshot_path.empty() && window_.backbufferView() &&
        ui_renderer_.init(window_.d3dDevice(), window_.d3dContext())) {
        ui_.setGpuRenderer(&ui_renderer_);
        window_.setUiOverlay(&ui_renderer_);
    }

    if (world_.init(128, 128, 4.0f) != 0) return -1;
    world_.setActorFactory([this](const std::string& type_key) { return createActorForClass(type_key); });
    world_.buildDemoScene(options.seed);
    initDefaultProject();
    if (interactive_mode_ && settings_.loaded && !settings_.last_project.empty()) {
        if (loadProjectFromFile(settings_.last_project, settings_.last_map)) {
            LOG_FILE_INFO("auto-loaded last project {} (map {})", settings_.last_project, settings_.last_map);
        } else {
            LOG_FILE_WARN("failed to auto-load last project {}", settings_.last_project);
        }
    }
    if (!options_.project_path.empty()) {
        if (loadProjectFromFile(options_.project_path)) {
            LOG_FILE_INFO("loaded project from command line: {}", options_.project_path);
        } else {
            LOG_FILE_WARN("failed to load project from command line: {}", options_.project_path);
        }
    }
    axis_mode_index_ = static_cast<int>(project_.axisMode());
    default_map_index_ = project_.defaultMapIndex();
    reloadMaterials();

    camera_.focus(core::Vec3(0.0f, 20.0f, 0.0f), 305.0f);
    camera_.yaw = -2.35f;
    camera_.pitch = 0.34f;
    camera_.fov_y_deg = 52.0f;
    if (interactive_mode_ && settings_.loaded && settings_.has_camera && std::isfinite(settings_.camera_distance) &&
        std::isfinite(settings_.camera_yaw) && std::isfinite(settings_.camera_pitch) &&
        std::isfinite(settings_.camera_x) && std::isfinite(settings_.camera_y) &&
        std::isfinite(settings_.camera_z)) {
        camera_.target = core::Vec3(settings_.camera_x, settings_.camera_y, settings_.camera_z);
        camera_.distance = std::clamp(settings_.camera_distance, 1.0f, 20000.0f);
        camera_.yaw = settings_.camera_yaw;
        camera_.pitch = std::clamp(settings_.camera_pitch, -1.5f, 1.5f);
    }
    if (options_.camera_distance > 1.0f) camera_.distance = options_.camera_distance;
    if (options_.camera_target_set) camera_.target = core::Vec3(options_.camera_target[0], options_.camera_target[1], options_.camera_target[2]);
    if (options_.camera_pitch >= 0.0f) camera_.pitch = options_.camera_pitch;
    if (interactive_mode_ && settings_.loaded && std::isfinite(settings_.camera_speed)) {
        camera_move_speed_ = std::clamp(settings_.camera_speed, 0.1f, 50.0f);
    }
    if (interactive_mode_ && settings_.loaded && std::isfinite(settings_.class_editor_camera_speed)) {
        class_editor_camera_speed_ = std::clamp(settings_.class_editor_camera_speed, 0.1f, 50.0f);
    }

    syncSunAngles();
    sun_last_state_ = world_.sun();
    sun_change_active_ = false;
    sky_last_state_ = world_.sky();
    sky_change_active_ = false;

    const auto& regions = world_.regions().regions();
    active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
    int initial_tool = options_.tool;
    if (!options_.tool_explicit && interactive_mode_ && settings_.loaded && settings_.has_tool) {
        initial_tool = settings_.tool;
    }
    initial_tool = initial_tool < 0 ? 0 : (initial_tool > 2 ? 2 : initial_tool);
    tool_ = static_cast<ToolMode>(initial_tool);
    active_dock_panel_ = static_cast<int>(tool_);
    if (interactive_mode_ && settings_.loaded) {
        object_category_ = static_cast<ObjectCategory>(std::clamp(settings_.object_category, 0, 2));
        basic_geometry_expanded_ = settings_.primitives_geometry_expanded;
        basic_physics_expanded_ = settings_.primitives_physics_expanded;
        show_regions_ = settings_.show_regions;
        show_contours_ = settings_.show_contours;
        show_light_gizmos_ = settings_.show_light_gizmos;
        show_colliders_ = settings_.show_colliders;
        show_object_outlines_ = settings_.show_object_outlines;
        scene_overview_expanded_ = settings_.overview_expanded;
        dock_open_[static_cast<int>(ToolMode::Terrain)] = settings_.dock_terrain;
        dock_open_[static_cast<int>(ToolMode::Region)] = settings_.dock_region;
        dock_open_[static_cast<int>(ToolMode::Object)] = settings_.dock_object;
        dock_open_[3] = settings_.param_panel_open;
        dock_open_[4] = settings_.dock_material_browser;
        left_panel_width_ = std::max(272, settings_.left_panel_width);
        right_panel_collapsed_ = settings_.right_panel_collapsed;
    }
    if (options_.tool_explicit) {
        dock_open_[static_cast<int>(tool_)] = true;
    } else {
        normalizeDockPanels();
    }
    if (options_.object_category >= 0) {
        object_category_ = static_cast<ObjectCategory>(std::clamp(options_.object_category, 0, 2));
    }

    layout();
    frame_.resize(std::max(1, canvas_.w), std::max(1, canvas_.h));
    camera_.setViewport(std::max(1, canvas_.w), std::max(1, canvas_.h));
    if (options_.class_editor) {
        const std::vector<std::shared_ptr<core::Actor>>& actors = world_.actors();
        if (!actors.empty() && actors[0]) {
            selected_object_id_ = actors[0]->id();
            openClassEditorForActor(*actors[0]);
        }
    }
    if (options_.material_editor) {
        LOG_FILE_INFO("opening material editor (QA mode), builtins={} project={}", materials_.builtinMaterials().size(),
                      materials_.projectMaterials().size());
        std::string material_id = "builtin:pbr";
        const std::vector<const core::MaterialAsset*> project_materials = materials_.projectMaterials();
        if (!project_materials.empty() && project_materials[0]) material_id = project_materials[0]->id;
        openMaterialEditor(material_id);
    }
    if (options_.create_class_dialog) openCreateClassDialog();

    LOG_FILE_INFO("editor ready ({}x{})", options_.width, options_.height);
    return 0;
}

int EditorApp::destroy() {
    if (active_workbench_ == WorkbenchKind::ClassEditor && class_editor_workbench_) {
        class_editor_workbench_->persistClassData();
    }
    if (material_editor_workbench_) material_editor_workbench_->persistMaterialData();
    if (interactive_mode_ && !options_.packaged) saveSettings();
    cancelStatusTimer();
    endRunSession();
    clearScreenLogs();
    ui_.setGpuRenderer(nullptr);
    window_.setUiOverlay(nullptr);
    ui_renderer_.shutdown();
    ui_.destroy();
    world_.destroy();
    window_.destroy();
    return 0;
}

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

int EditorApp::run() {
    const bool screenshot_mode = !options_.screenshot_path.empty();
    const bool bench_mode = options_.bench_seconds > 0.0f;
    auto next_frame = std::chrono::steady_clock::now();
    int previous_limit = -1;
    std::vector<float> bench_samples;
    auto bench_start = std::chrono::steady_clock::now();
    if (bench_mode) bench_samples.reserve(4096);

    while (true) {
        const auto graphics = effectiveGraphics();
        window_.setVSync(graphics.vsync);
        if (graphics.fps_limit != previous_limit) {
            next_frame = std::chrono::steady_clock::now();
            previous_limit = graphics.fps_limit;
        }
        if (graphics.fps_limit > 0) {
            const double target_frame_ms = 1000.0 / graphics.fps_limit;
            const auto now = std::chrono::steady_clock::now();
            if (next_frame > now) {
                const double remain_ms =
                    static_cast<double>(
                        std::chrono::duration_cast<std::chrono::microseconds>(next_frame - now).count()) /
                    1000.0;
                if (remain_ms > 2.0) {
                    Sleep(static_cast<DWORD>(remain_ms - 1.5));
                }
                while (std::chrono::steady_clock::now() < next_frame) std::this_thread::yield();
            } else if (now - next_frame > std::chrono::milliseconds(100)) {
                next_frame = now;  // 落后太多（拖窗、系统卡顿）就不补帧
            }
            next_frame += std::chrono::microseconds(static_cast<long long>(target_frame_ms * 1000.0));
        }
        auto frame_start = std::chrono::steady_clock::now();
        if (!window_.pump(&input_)) break;
        core::Timer::instance().pump();
        if (ui_.usingGpu() && !window_.backbufferView()) {
            ui_.setGpuRenderer(nullptr);
            window_.setUiOverlay(nullptr);
            ui_renderer_.shutdown();
        }
        const float frame_dt = core::clampf(input_.delta_time, 0.0f, 0.1f);
        if (run_mode_ != RunMode::None) world_.update(frame_dt);
        if (world_.probes.baking) world_.probes.advance(world_, 2);
        if (run_mode_ == RunMode::Play) updatePlayWindow();

        if (interactive_mode_) {
            HWND hwnd = static_cast<HWND>(window_.handle());
            if (hwnd) {
                window_maximized_ = IsZoomed(hwnd) != 0;
                if (!window_maximized_) {
                    window_normal_width_ = std::max(640, window_.width());
                    window_normal_height_ = std::max(480, window_.height());
                }
            }
        }

        layout();
        if (active_workbench_ == WorkbenchKind::Main) {
            int cw = std::max(1, canvas_.w);
            int ch = std::max(1, canvas_.h);
            if (frame_.width != cw || frame_.height != ch) frame_.resize(cw, ch);
            camera_.setViewport(cw, ch);
        }

        auto t_stage = std::chrono::steady_clock::now();
        handleInput();
        // 拖拽左侧面板右边界时切换为水平双向箭头，提示可以左右调整宽度。
        const bool resize_cursor = active_workbench_ == WorkbenchKind::Main &&
                                   (resizing_left_panel_ || left_panel_resize_hover_);
        const bool splitter_cursor = active_workbench_ == WorkbenchKind::MaterialEditor && material_editor_workbench_ &&
                                     material_editor_workbench_->splitterHot();
        window_.setCursorKind(resize_cursor || splitter_cursor ? core::CursorKind::SizeWE : core::CursorKind::Arrow);
        if (active_workbench_ == WorkbenchKind::ClassEditor && class_editor_workbench_) {
            class_editor_workbench_->renderViewport();
        } else if (active_workbench_ == WorkbenchKind::MaterialEditor && material_editor_workbench_) {
            material_editor_workbench_->renderViewport();
        } else {
            renderScene();
        }
        // 记录本帧实际的渲染上屏路径（供帧末上屏使用，避免绘制期间切换工作台干扰上屏方式）。
        const bool rendered_direct = active_workbench_ == WorkbenchKind::Main && render_result_.direct;
        if (bench_mode) bench_ms_render_.push_back(static_cast<float>(elapsedMs(t_stage)));

        t_stage = std::chrono::steady_clock::now();
        ui_.setStyle(&theme::palette());
        ui_.beginFrame(window_.surface(), window_.width(), window_.height(), input_, window_.deviceContext());
        drawUi();
        ui_.endFrame();
        if (bench_mode) bench_ms_ui_.push_back(static_cast<float>(elapsedMs(t_stage)));

        t_stage = std::chrono::steady_clock::now();
        render_ms_ = static_cast<float>(elapsedMs(frame_start));
        // 类编辑器把独立视口写入 CPU 表面，必须走离屏上屏路径；主工作台在 GPU 直出时保持 direct 上屏。
        const bool presented = window_.present(rendered_direct, !pending_screenshot_.empty());
        if (!pending_screenshot_.empty()) {
            if (presented) exportScreenshot(pending_screenshot_);
            else LOG_FILE_ERROR("Screenshot capture failed");
            pending_screenshot_.clear();
        }
        if (bench_mode) bench_ms_present_.push_back(static_cast<float>(elapsedMs(t_stage)));

        // 本帧 CPU 耗时（含渲染 + UI + 呈现），基准与节奏控制都用这个值。
        auto frame_end = std::chrono::steady_clock::now();
        last_frame_ms_ =
            static_cast<float>(std::chrono::duration_cast<std::chrono::microseconds>(frame_end - frame_start).count()) /
            1000.0f;

        fps_accum_ += input_.delta_time;

    // 保险：GPU UI 若一帧都没成功上屏（某些环境的交换链路径不同），自动退回 GDI，
    // 否则界面会整体空白、背景发黑。
    if (ui_.usingGpu() && ui_renderer_.presentCount() == 0 && frames_drawn_ > 30) {
        ui_.setGpuRenderer(nullptr);
        window_.setUiOverlay(nullptr);
        LOG_FILE_INFO("GPU UI produced no frames; falling back to GDI UI");
    }
    ++frames_drawn_;
        ++fps_frames_;
        if (fps_accum_ >= 0.5f) {
            fps_ = static_cast<float>(fps_frames_) / fps_accum_;
            fps_accum_ = 0.0f;
            fps_frames_ = 0;
        }

        if (screenshot_mode) {
            exportScreenshot(options_.screenshot_path);
            break;
        }

        if (bench_mode) {
            bench_samples.push_back(last_frame_ms_ + 1e-4f);
            double elapsed =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - bench_start).count();
            if (elapsed >= options_.bench_seconds) {
                std::sort(bench_samples.begin(), bench_samples.end());
                size_t n = bench_samples.size();
                float sum = 0.0f;
                for (float v : bench_samples) sum += v;
                float avg = n ? sum / static_cast<float>(n) : 0.0f;
                float p50 = n ? bench_samples[n / 2] : 0.0f;
                float p95 = n ? bench_samples[static_cast<size_t>(n * 95 / 100)] : 0.0f;
                float worst = n ? bench_samples.back() : 0.0f;
                std::printf("[bench] frames=%zu avg=%.2fms p50=%.2f p95=%.2f max=%.2f fps=%.1f\n", n,
                            static_cast<double>(avg), static_cast<double>(p50), static_cast<double>(p95),
                            static_cast<double>(worst), static_cast<double>(1000.0f / std::max(0.001f, avg)));
                std::printf("[bench] stage: scene=%.2fms ui=%.2fms present=%.2fms\n", averageMs(bench_ms_render_),
                            averageMs(bench_ms_ui_), averageMs(bench_ms_present_));
                LOG_FILE_INFO("bench: frames={} avg={}ms p50={} p95={} max={} scene={}ms ui={}ms present={}ms", n, avg,
                              p50, p95, worst, averageMs(bench_ms_render_), averageMs(bench_ms_ui_),
                              averageMs(bench_ms_present_));
                break;
            }
            continue;  // 基准模式不做帧率限制
        }
    }
    return 0;
}

void EditorApp::cancelStatusTimer() {
    if (status_timer_id_ == 0) return;
    core::Timer::instance().cancel(status_timer_id_);
    status_timer_id_ = 0;
}

void EditorApp::setStatus(const std::string& message) {
    cancelStatusTimer();
    status_ = message;
}

void EditorApp::setStatusTransient(const std::string& message, float seconds) {
    cancelStatusTimer();
    status_ = message;
    const double delay_seconds = std::max(0.05f, seconds);
    status_timer_id_ = core::Timer::instance().delay(delay_seconds, [this]() {
        status_timer_id_ = 0;
        status_ = tr(Str::StatusReady);
    });
}

void EditorApp::layout() {
    const int w = window_.width();
    const int h = window_.height();
    const int top_h = 46;
    const int bottom_h = 30;
    const int right_full_w = 296;
    const int right_w = right_panel_collapsed_ ? 28 : right_full_w;
    const int min_left_w = 272;
    const int max_left_w = std::max(min_left_w, w / 2);
    left_panel_width_ = std::clamp(std::max(min_left_w, left_panel_width_), min_left_w, max_left_w);
    const int left_w = left_panel_width_;

    top_bar_ = Rect{0, 0, w, top_h};
    bottom_bar_ = Rect{0, h - bottom_h, w, bottom_h};
    left_panel_ = Rect{0, top_h, left_w, h - top_h - bottom_h};
    right_panel_ = Rect{w - right_w, top_h, right_w, h - top_h - bottom_h};
    int cw = w - left_w - right_w;
    canvas_ = Rect{left_w, top_h, cw > 40 ? cw : 40, h - top_h - bottom_h};
    // 相机速度滑条缩短为原来的一半（230 → 115），右侧并排放置视口显示下拉框。
    const int speed_w = 115;
    const int menu_w = 118;
    const int gap = 8;
    const int speed_h = 34;
    const int group_w = speed_w + gap + menu_w;
    const int group_x = canvas_.x + (canvas_.w - group_w) / 2;
    camera_speed_rect_ = Rect{group_x, canvas_.y + 10, speed_w, speed_h};
    viewport_menu_rect_ = Rect{group_x + speed_w + gap, canvas_.y + 10, menu_w, speed_h};
    const int workbench_h = bottom_bar_.y;
    if (main_workbench_) main_workbench_->layoutWorkbench(w, workbench_h);
    if (class_editor_workbench_) class_editor_workbench_->layoutWorkbench(w, workbench_h);
    if (material_editor_workbench_) material_editor_workbench_->layoutWorkbench(w, workbench_h);
}

void EditorApp::openClassEditorForSelectedActor() {
    core::Actor* actor = world_.findActor(selected_object_id_);
    if (!actor) return;
    openClassEditorForActor(*actor);
}

void EditorApp::openClassEditorForActor(const core::Actor& actor) {
    if (!class_editor_workbench_) return;
    if (class_editor_workbench_->openForActor(actor) != 0) return;
    switchWorkbench(WorkbenchKind::ClassEditor);
}

void EditorApp::openClassEditorForClass(const std::string& type_key) {
    if (!class_editor_workbench_ || type_key.empty()) return;
    core::ensureBuiltinActorClasses();
    if (!core::findActorClass(type_key)) return;
    // 仅用类型键构造占位 Actor；openForActor 会按类来源重新创建真实类模板。
    core::Actor probe;
    probe.setRuntimeTypeKey(type_key);
    openClassEditorForActor(probe);
}

void EditorApp::returnToMainWorkbench() {
    if (active_workbench_ == WorkbenchKind::Main) return;
    switchWorkbench(WorkbenchKind::Main);
}

void EditorApp::switchToPreviousWorkbench() {
    if (!has_previous_workbench_ || previous_workbench_ == active_workbench_) return;
    switchWorkbench(previous_workbench_);
}

void EditorApp::switchWorkbench(WorkbenchKind kind) {
    if (active_workbench_ == WorkbenchKind::ClassEditor && kind != WorkbenchKind::ClassEditor &&
        class_editor_workbench_) {
        class_editor_workbench_->persistClassData();
    }
    if (active_workbench_ == WorkbenchKind::MaterialEditor && kind != WorkbenchKind::MaterialEditor &&
        material_editor_workbench_) {
        material_editor_workbench_->persistMaterialData();
    }
    if (kind != active_workbench_) {
        previous_workbench_ = active_workbench_;
        has_previous_workbench_ = true;
    }
    active_workbench_ = kind;
    ui_.closePopup();
    ui_.cancelEditing();
    if (main_workbench_) main_workbench_->visible = (kind == WorkbenchKind::Main);
    if (class_editor_workbench_) class_editor_workbench_->visible = (kind == WorkbenchKind::ClassEditor);
    if (material_editor_workbench_) material_editor_workbench_->visible = (kind == WorkbenchKind::MaterialEditor);
    layout();
}

void EditorApp::openMaterialEditor(const std::string& material_id) {
    if (!material_editor_workbench_) return;
    if (material_editor_workbench_->openForMaterial(material_id) != 0) {
        LOG_FILE_WARN("material editor open failed: {}", material_id);
        setStatusTransient(pick("材质不存在或无法打开", "Material not found"), 3.0f);
        return;
    }
    switchWorkbench(WorkbenchKind::MaterialEditor);
}

std::string EditorApp::editing_material_id() const {
    return material_editor_workbench_ ? material_editor_workbench_->materialId() : std::string();
}

std::string EditorApp::materialResourceDir() const {
    if (project_path_.empty()) return std::string();
    const std::filesystem::path project_dir = std::filesystem::u8path(project_path_).parent_path();
    const std::string res = project_.resourceDirectory().empty() ? std::string("data") : project_.resourceDirectory();
    return (project_dir / std::filesystem::u8path(res)).u8string();
}

void EditorApp::reloadMaterials() {
    const std::string dir = materialResourceDir();
    if (dir.empty()) {
        materials_.clearProject();
    } else {
        materials_.loadProject(dir);
    }
}

void EditorApp::createProjectMaterial() {
    if (project_path_.empty()) {
        setStatusTransient(pick("请先保存项目后再新建材质", "Save the project before creating materials"), 3.0f);
        return;
    }
    std::string name;
    for (int i = 1; i < 10000; ++i) {
        name = "Material" + std::to_string(i);
        if (!materials_.findProject(name)) break;
    }
    const core::MaterialAsset material = core::createDefaultMaterial("project:" + name, name);
    if (materials_.saveProjectMaterial(material, materialResourceDir()) != 0) {
        setStatusTransient(pick("新建材质失败：无法写入材质目录", "Failed to write material file"), 3.0f);
        return;
    }
    openMaterialEditor("project:" + name);
}

std::string EditorApp::duplicateMaterialToProject(const std::string& source_id) {
    if (project_path_.empty()) {
        setStatusTransient(pick("请先保存项目后再复制材质", "Save the project before duplicating materials"), 3.0f);
        return std::string();
    }
    const core::MaterialAsset* source = materials_.find(source_id);
    if (!source) return std::string();
    std::string base = source->name.empty() ? std::string("Material") : source->name;
    if (base.rfind("builtin:", 0) == 0) base = "Material";
    std::string name = base + "_Copy";
    for (int i = 2; i < 10000 && materials_.findProject(name); ++i) {
        name = base + "_Copy" + std::to_string(i);
    }
    core::MaterialAsset copy = *source;
    copy.name = name;
    copy.id = "project:" + name;
    if (materials_.saveProjectMaterial(copy, materialResourceDir()) != 0) return std::string();
    return copy.id;
}

void EditorApp::deleteProjectMaterial(const std::string& material_id) {
    if (materials_.isReadOnly(material_id)) return;
    const core::MaterialAsset* material = materials_.findProject(material_id);
    if (!material) return;
    const std::string name = material->name;
    if (materials_.deleteProjectMaterial(name, materialResourceDir()) != 0) return;
    for (const std::shared_ptr<core::Actor>& actor : world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            if (!component) continue;
            if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component.get())) {
                if (mesh->material.material_id == material_id) {
                    mesh->material.material_id = "builtin:default";
                    mesh->material.clearOverrides();
                }
            }
        }
    }
    if (world_.terrainMaterial().material_id == material_id) {
        world_.terrainMaterial().material_id = "builtin:terrain";
        world_.terrainMaterial().clearOverrides();
    }
    if (material_editor_workbench_ && material_editor_workbench_->materialId() == material_id) {
        material_editor_workbench_->resetMaterial();
        if (active_workbench_ == WorkbenchKind::MaterialEditor) returnToMainWorkbench();
    }
    setStatusTransient(pick("已删除材质", "Material deleted"), 3.0f);
}

void EditorApp::renameMaterialReferences(const std::string& old_id, const std::string& new_id) {
    for (const std::shared_ptr<core::Actor>& actor : world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            if (!component) continue;
            if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component.get())) {
                if (mesh->material.material_id == old_id) mesh->material.material_id = new_id;
            }
        }
    }
    if (world_.terrainMaterial().material_id == old_id) world_.terrainMaterial().material_id = new_id;
}

void EditorApp::openMaterialBrowser() {
    dock_open_[4] = true;
    active_dock_panel_ = 4;
}

void EditorApp::openDockPanel(ToolMode mode) {
    const int index = static_cast<int>(mode);
    if (index < 0 || index >= 3) return;
    dock_open_[index] = true;
    tool_ = mode;
    active_dock_panel_ = index;
}

void EditorApp::openParamPanel() {
    dock_open_[3] = true;
    active_dock_panel_ = 3;  // 仅切换面板页签，不改变当前画布工具
}

void EditorApp::setAxisModeIndex(int index) {
    index = std::clamp(index, 0, 1);
    const core::AxisMode mode = static_cast<core::AxisMode>(index);
    axis_mode_index_ = index;
    project_.setAxisMode(mode);
    if (!project_path_.empty()) saveProjectToFile(project_path_);
    const char* mode_name = tr(mode == core::AxisMode::ZUp ? Str::AxisModeZUp : Str::AxisModeYUp);
    setStatus(trf(Str::StatusAxisModeChanged, mode_name));
}

void EditorApp::setDefaultMapIndex(int index) {
    if (project_.maps().empty()) {
        default_map_index_ = 0;
        return;
    }
    index = std::clamp(index, 0, static_cast<int>(project_.maps().size()) - 1);
    default_map_index_ = index;
    const std::string& map_name = project_.maps()[static_cast<size_t>(index)].name;
    project_.setDefaultMap(map_name);
    if (!project_path_.empty()) saveProjectToFile(project_path_);
    setStatus(trf(Str::StatusDefaultSceneChanged, map_name.c_str()));
}

void EditorApp::closeDockPanel(ToolMode mode) { closeDockPanelAt(static_cast<int>(mode)); }

void EditorApp::closeDockPanelAt(int index) {
    if (index < 0 || index >= 5 || !dock_open_[index]) return;
    dock_open_[index] = false;
    if (active_dock_panel_ != index) return;
    if (dock_open_[static_cast<int>(tool_)]) {
        active_dock_panel_ = static_cast<int>(tool_);
        return;
    }
    for (int i = 0; i < 5; ++i) {
        if (!dock_open_[i]) continue;
        active_dock_panel_ = i;
        if (i < 3) tool_ = static_cast<ToolMode>(i);
        return;
    }
    active_dock_panel_ = static_cast<int>(tool_);
}

void EditorApp::normalizeDockPanels() {
    if (active_dock_panel_ >= 0 && active_dock_panel_ < 5 && dock_open_[active_dock_panel_]) return;
    if (dock_open_[static_cast<int>(tool_)]) {
        active_dock_panel_ = static_cast<int>(tool_);
        return;
    }
    for (int i = 0; i < 5; ++i) {
        if (!dock_open_[i]) continue;
        active_dock_panel_ = i;
        if (i < 3) tool_ = static_cast<ToolMode>(i);
        return;
    }
    active_dock_panel_ = static_cast<int>(tool_);
}

void EditorApp::deleteSelectedObject() {
    if (selected_object_id_ == 0) return;
    pushUndo(Str::UndoDeleteObject);
    world_.removeActor(selected_object_id_);
    selected_object_id_ = 0;
    setStatus(tr(Str::StatusObjectDeleted));
}

void EditorApp::deleteSelectedLight() {
    if (selected_light_ < 0 || selected_light_ >= static_cast<int>(world_.lights().size())) return;
    pushUndo(Str::UndoDeleteLight);
    world_.removeLight(selected_light_);
    selected_light_ = -1;
    light_axes_hidden_ = false;
    setStatus(tr(Str::StatusLightDeleted));
}

void EditorApp::deleteSun() {
    if (!world_.sun().enabled) return;
    pushUndo(Str::UndoDeleteSun);
    world_.sun().enabled = false;
    sun_selected_ = false;
    sun_direction_active_ = false;
    sun_drag_ring_ = -1;
    sun_hover_ring_ = -1;
    setStatus(tr(Str::StatusSunDeleted));
}

void EditorApp::deleteSky() {
    if (!world_.sky().enabled) return;
    pushUndo(Str::UndoDeleteSky);
    world_.sky().enabled = false;
    sky_last_state_ = world_.sky();
    sky_change_active_ = false;
    sky_selected_ = false;
    sky_icon_hover_ = false;
    setStatus(tr(Str::StatusSkyDeleted));
}

void EditorApp::requestDeleteMap() {
    if (project_.maps().size() <= 1) {
        setStatus(tr(Str::StatusLastMapNotDeletable));
        return;
    }
    int active = project_.activeMap();
    if (active < 0) active = 0;
    if (active >= static_cast<int>(project_.maps().size())) {
        active = static_cast<int>(project_.maps().size()) - 1;
    }
    confirm_action_ = ConfirmAction::DeleteMap;
    pending_delete_class_key_.clear();
    pending_delete_class_subclasses_.clear();
    pending_delete_recursive_ = false;
    confirm_message_ = trf(Str::ConfirmDeleteMap, project_.maps()[static_cast<size_t>(active)].name.c_str());
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::requestDeleteClass(const std::string& type_key) {
    core::ensureBuiltinActorClasses();
    const core::ActorClassInfo* info = core::findActorClass(type_key);
    if (!info) return;
    if (info->source == core::ActorClassSource::EngineCpp || info->source == core::ActorClassSource::EditorCpp) {
        setStatus(trf(Str::StatusClassDeleteFailed, tr(Str::ClassEditorReadOnlyTag)));
        return;
    }
    const std::string display_name = info->display_name.empty() ? info->type_key : info->display_name;
    confirm_action_ = ConfirmAction::DeleteClass;
    pending_delete_class_key_ = type_key;
    pending_delete_class_subclasses_ = collectClassSubclasses(type_key);
    pending_delete_recursive_ = false;
    confirm_message_ = trf(Str::ConfirmDeleteClass, display_name.c_str());
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::confirmPendingDelete() {
    const ConfirmAction action = confirm_action_;
    confirm_action_ = ConfirmAction::None;
    confirm_message_.clear();
    if (action == ConfirmAction::DeleteMap) {
        pending_delete_class_key_.clear();
        pending_delete_class_subclasses_.clear();
        pending_delete_recursive_ = false;
        deleteActiveMap();
    } else if (action == ConfirmAction::DeleteClass) {
        const std::string type_key = pending_delete_class_key_;
        std::vector<std::string> type_keys;
        if (!type_key.empty()) type_keys.push_back(type_key);
        if (pending_delete_recursive_) {
            type_keys.insert(type_keys.end(), pending_delete_class_subclasses_.begin(),
                             pending_delete_class_subclasses_.end());
        }
        pending_delete_class_key_.clear();
        pending_delete_class_subclasses_.clear();
        pending_delete_recursive_ = false;
        if (!type_keys.empty()) deleteClassesByTypeKeys(type_keys);
    }
}

void EditorApp::cancelPendingDelete() {
    confirm_action_ = ConfirmAction::None;
    confirm_message_.clear();
    pending_delete_class_key_.clear();
    pending_delete_class_subclasses_.clear();
    pending_delete_recursive_ = false;
}

void EditorApp::showErrorDialog(const std::string& path, const std::string& reason) {
    error_dialog_path_ = path;
    error_dialog_reason_ = reason;
    error_dialog_open_ = true;
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::openAboutDialog() {
    about_open_ = true;
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::openSettings() {
    settings_open_ = true;
    // 每次打开设置都固定回到“常规”页。
    settings_page_ = 0;
    settings_nav_scroll_ = 0.0f;
    capture_action_ = -1;
    axis_mode_index_ = static_cast<int>(axisMode());
    default_map_index_ = project_.defaultMapIndex();
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::openCreateClassDialog() {
    if (create_class_open_) return;
    create_class_open_ = true;
    if (auto* panel = static_cast<CreateClassDialogPanel*>(modal_create_class_)) panel->prepareOpen();
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::openProjectDialog(ProjectDialogMode mode) {
    project_dialog_mode_ = mode;
    project_dialog_selected_ = -1;
    project_dialog_scroll_ = 0.0f;
    std::error_code ec;
    std::filesystem::path dir;
    if (!project_path_.empty()) dir = std::filesystem::u8path(project_path_).parent_path();
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) dir = std::filesystem::current_path(ec);
    project_dialog_dir_ = dir;
    project_dialog_name_ = project_.name().empty() ? std::string(tr(Str::DefaultProjectName)) : project_.name();
    refreshProjectDialog();
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::refreshProjectDialog() {
    project_dialog_entries_.clear();
    project_dialog_selected_ = -1;
    project_dialog_scroll_ = 0.0f;
    std::error_code ec;
    if (project_dialog_dir_.empty()) {
        // “此电脑”：列出所有盘符，从这里可以进入任意位置。
        project_dialog_path_input_.clear();
        const DWORD drives = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if ((drives & (1u << i)) == 0) continue;
            std::string name;
            name.push_back(static_cast<char>('A' + i));
            name += ":\\";
            project_dialog_entries_.push_back({name, true});
        }
        return;
    }
    project_dialog_path_input_ = project_dialog_dir_.u8string();
    for (std::filesystem::directory_iterator it(project_dialog_dir_, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) {
            const std::string name = it->path().filename().u8string();
            if (name.empty() || name[0] == '.') continue;
            project_dialog_entries_.push_back({name, true});
        } else if (project_dialog_mode_ == ProjectDialogMode::Load && it->is_regular_file(ec)) {
            if (it->path().extension().u8string() == ".stgproj") {
                project_dialog_entries_.push_back({it->path().filename().u8string(), false});
            }
        }
    }
    std::sort(project_dialog_entries_.begin(), project_dialog_entries_.end(),
              [](const std::pair<std::string, bool>& a, const std::pair<std::string, bool>& b) {
                  if (a.second != b.second) return a.second;
                  return a.first < b.first;
              });
}

void EditorApp::confirmProjectDialog() {
    if (project_dialog_mode_ == ProjectDialogMode::Save) {
        const std::string parent = project_dialog_dir_.u8string();
        const std::string name = project_dialog_name_;
        project_dialog_mode_ = ProjectDialogMode::None;
        saveProjectAsName(parent, name);
    } else if (project_dialog_mode_ == ProjectDialogMode::Load) {
        if (project_dialog_selected_ < 0 ||
            project_dialog_selected_ >= static_cast<int>(project_dialog_entries_.size())) {
            return;
        }
        const auto& entry = project_dialog_entries_[static_cast<size_t>(project_dialog_selected_)];
        if (entry.second) return;
        const std::string path = (project_dialog_dir_ / std::filesystem::u8path(entry.first)).u8string();
        project_dialog_mode_ = ProjectDialogMode::None;
        loadProjectFromFile(path);
    }
}

namespace detail_placement {

// 单次滚轮对放置预览的影响：方向 5°/格、尺寸 5%/格，避免调整过快。
constexpr float kWheelRotateStep = 5.0f * core::kDegToRad;
constexpr float kWheelSizeFactor = 1.05f;
constexpr float kMinPlaceSize = 1.0f;
constexpr float kMaxPlaceSize = 24.0f;

}  // namespace detail_placement

namespace detail_input {
bool isModifierKey(int vk) {
    switch (vk) {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:
        case VK_CAPITAL:
        case VK_NUMLOCK:
        case VK_SCROLL:
            return true;
        default:
            return false;
    }
}
}  // namespace detail_input

void EditorApp::handleInput() {
    left_panel_resize_hover_ = false;
    if (input_.mouse.left_pressed) ++class_undo_gesture_;
    if (error_dialog_open_) {
        if (input_.key_pressed[VK_ESCAPE] || input_.key_pressed[VK_RETURN]) error_dialog_open_ = false;
        return;
    }
    if (about_open_) {
        if (input_.key_pressed[VK_ESCAPE] || input_.key_pressed[VK_RETURN]) about_open_ = false;
        return;
    }
    if (confirm_action_ != ConfirmAction::None) {
        if (input_.key_pressed[VK_ESCAPE]) {
            cancelPendingDelete();
        } else if (input_.key_pressed[VK_RETURN]) {
            confirmPendingDelete();
        }
        return;
    }
    if (settings_open_) {
        if (capture_action_ >= 0) {
            if (input_.key_pressed[VK_ESCAPE]) {
                capture_action_ = -1;
                return;
            }
            for (int vk = 1; vk < 256; ++vk) {
                if (detail_input::isModifierKey(vk)) continue;
                if (!input_.key_pressed[vk]) continue;
                KeyChord chord;
                chord.key = vk;
                chord.ctrl = input_.ctrl;
                chord.shift = input_.shift;
                chord.alt = input_.alt;
                shortcuts_.set(static_cast<ShortcutAction>(capture_action_), chord);
                capture_action_ = -1;
                saveSettings();
                break;
            }
            return;
        }
        if (input_.key_pressed[VK_ESCAPE]) settings_open_ = false;
        return;
    }
    if (project_dialog_mode_ != ProjectDialogMode::None) {
        if (input_.key_pressed[VK_ESCAPE] && !ui_.isEditingText()) project_dialog_mode_ = ProjectDialogMode::None;
        return;
    }
    if (create_class_open_) {
        if (input_.key_pressed[VK_ESCAPE] && !ui_.isEditingText()) {
            auto* panel = static_cast<CreateClassDialogPanel*>(modal_create_class_);
            if (!panel || !panel->isBusy()) {
                create_class_open_ = false;
                ui_.cancelEditing();
            }
        }
        return;
    }
    // 保存快捷键在所有工作台下生效；带 Ctrl/Alt 的保存快捷键在文本编辑中也生效。
    if (shortcuts_.pressed(ShortcutAction::Save, input_)) {
        const KeyChord save_chord = shortcuts_.get(ShortcutAction::Save);
        if (save_chord.ctrl || save_chord.alt || save_chord.shift || !ui_.isEditingText()) {
            saveProject();
            return;
        }
    }
    // 上一个工作台切换快捷键在主工作台与类编辑器工作台都生效。
    if (!ui_.isEditingText() && shortcuts_.pressed(ShortcutAction::PreviousWorkbench, input_)) {
        if (ui_.popupOpen()) {
            ui_.closePopup();
            ui_.cancelEditing();
        } else {
            switchToPreviousWorkbench();
            return;
        }
        return;
    }
    // 撤销快捷键在所有工作台下生效，并共享同一份操作记忆栈。
    if (!ui_.isEditingText() && shortcuts_.pressed(ShortcutAction::Undo, input_)) {
        undo();
        return;
    }
    // 类编辑器/材质编辑器工作台独立处理输入（返回主工作台、预览视口相机），不执行主工作台的画布与工具逻辑。
    if (active_workbench_ == WorkbenchKind::ClassEditor) {
        if (class_editor_workbench_) class_editor_workbench_->handleInput();
        return;
    }
    if (active_workbench_ == WorkbenchKind::MaterialEditor) {
        if (material_editor_workbench_) material_editor_workbench_->handleInput();
        return;
    }
    const core::MouseState& m = input_.mouse;

    // 左侧面板右边缘拖动：调整宽度（最小 272，最大窗口宽度的一半）。
    const int resize_x0 = left_panel_.x + left_panel_.w - 5;
    const bool over_resize_handle = m.x >= resize_x0 && m.x < resize_x0 + 10 &&
                                    m.y >= left_panel_.y && m.y < left_panel_.y + left_panel_.h;
    left_panel_resize_hover_ = over_resize_handle;
    if (m.left_pressed && over_resize_handle) resizing_left_panel_ = true;
    if (!m.left) resizing_left_panel_ = false;
    if (resizing_left_panel_) {
        const int max_left_w = std::max(272, window_.width() / 2);
        left_panel_width_ = std::clamp(m.x, 272, max_left_w);
        return;
    }

    // 下拉浮层展开时，浮层区域内的点击不能被画布工具吃掉；面板右边缘拖拽区、相机速度滑条同理。
    const bool over_popup = ui_.popupOpen() && ui_.popupContains(m.x, m.y);
    const bool over_speed_slider = camera_speed_rect_.contains(m.x, m.y);
    const bool over_viewport_menu = viewport_menu_rect_.contains(m.x, m.y);
    const bool over_canvas = canvas_.contains(m.x, m.y) && !over_popup && !over_resize_handle &&
                             !over_speed_slider && !over_viewport_menu;

    // ---- camera navigation -------------------------------------------------
    // 鼠标消息频率（~125Hz）与渲染帧率不一致，直接用 delta 会在画面上出现一帧大、一帧小的台阶。
    // 这里把增量先累积，再按时间常数摊平到多帧，手感明显更顺。
    const float dt = core::clampf(input_.delta_time, 0.001f, 0.05f);
    // 正在数值输入框里打字时，屏蔽所有快捷键与相机移动，避免输入 "3" 反而切了工具。
    const bool typing = ui_.isEditingText();
    // 放置模式下右键结束放置（虚影仍随鼠标显示时），并吞掉本次右键避免顺带转动视角。
    if (m.right_pressed && tool_ == ToolMode::Object && place_enabled_ && over_canvas && !typing) {
        place_enabled_ = false;
        suppress_right_orbit_ = true;
        setStatus(tr(Str::StatusPlacementCancelled));
    }
    if (!m.right) suppress_right_orbit_ = false;
    if (m.right && !suppress_right_orbit_) {
        orbit_pending_x_ += static_cast<float>(m.delta_x);
        orbit_pending_y_ += static_cast<float>(m.delta_y);
        // 类 UE5 运镜：按住右键时方向键转动视角（左右偏航、上下俯仰），Shift 加速。
        // 与鼠标右键拖动共用平滑队列与绕相机自身旋转逻辑，视点位置保持不变。
        if (!typing && !input_.ctrl && !input_.alt) {
            const float boost = input_.shift ? 2.0f : 1.0f;
            const float yaw_px_per_s = 300.0f * boost;    // 300px/s * 0.006 rad/px ≈ 1.8 rad/s
            const float pitch_px_per_s = 240.0f * boost;  // 240px/s * 0.005 rad/px ≈ 1.2 rad/s
            if (input_.key_down[VK_LEFT]) orbit_pending_x_ -= yaw_px_per_s * dt;
            if (input_.key_down[VK_RIGHT]) orbit_pending_x_ += yaw_px_per_s * dt;
            if (input_.key_down[VK_UP]) orbit_pending_y_ -= pitch_px_per_s * dt;
            if (input_.key_down[VK_DOWN]) orbit_pending_y_ += pitch_px_per_s * dt;
        }
        orbiting_ = true;
    } else {
        orbiting_ = false;
    }
    float orbit_x = 0.0f, orbit_y = 0.0f;
    drainSmoothed(dt, &orbit_pending_x_, &orbit_pending_y_, &orbit_x, &orbit_y);
    if (orbit_x != 0.0f || orbit_y != 0.0f) camera_.orbitAroundEye(orbit_x, orbit_y);

    // 放置普通物体（基础图元/碰撞体积）时：滚轮旋转朝向，Alt+滚轮缩放尺寸，均不触发相机缩放；
    // Shift+中键拖动仍保留用于快速水平旋转。
    const bool placing_object = tool_ == ToolMode::Object && place_enabled_ &&
                                object_category_ != ObjectCategory::Light && over_canvas && !ui_.isEditingText();
    const bool place_rotate_mode = placing_object && input_.shift;
    const bool middle_rotate = place_rotate_mode && m.middle;
    const bool wheel_rotate = placing_object && !input_.alt && m.wheel != 0;
    const bool wheel_resize = placing_object && input_.alt && m.wheel != 0;

    if ((m.middle && !middle_rotate) || (m.left && input_.alt)) {
        pan_pending_x_ += static_cast<float>(m.delta_x);
        pan_pending_y_ += static_cast<float>(m.delta_y);
        panning_ = true;
    } else {
        panning_ = false;
    }
    float pan_x = 0.0f, pan_y = 0.0f;
    drainSmoothed(dt, &pan_pending_x_, &pan_pending_y_, &pan_x, &pan_y);
    if (pan_x != 0.0f || pan_y != 0.0f) {
        camera_.pan(pan_x * camera_move_speed_, pan_y * camera_move_speed_);
    }

    if (over_canvas && m.wheel != 0 && !wheel_rotate && !wheel_resize) {
        camera_.advance(static_cast<float>(m.wheel) * camera_move_speed_);
    }
    if (middle_rotate || wheel_rotate) {
        float delta_angle = 0.0f;
        if (middle_rotate) delta_angle += static_cast<float>(m.delta_x) * 0.012f;
        if (wheel_rotate) delta_angle += static_cast<float>(m.wheel) * detail_placement::kWheelRotateStep;
        if (delta_angle != 0.0f) {
            place_rotation_y_ += delta_angle;
            while (place_rotation_y_ > core::kPi) place_rotation_y_ -= 2.0f * core::kPi;
            while (place_rotation_y_ < -core::kPi) place_rotation_y_ += 2.0f * core::kPi;
            float deg = place_rotation_y_ * core::kRadToDeg;
            if (deg < 0.0f) deg += 360.0f;
            setStatus(trf(Str::StatusPlaceRotate, static_cast<double>(deg)));
        }
    }
    if (wheel_resize) {
        const float factor =
            std::pow(detail_placement::kWheelSizeFactor, static_cast<float>(m.wheel));
        place_size_ = std::clamp(place_size_ * factor, detail_placement::kMinPlaceSize,
                                 detail_placement::kMaxPlaceSize);
        setStatus(trf(Str::StatusPlaceSize, static_cast<double>(place_size_)));
    }

    // 按住 Ctrl 时（如 Ctrl+S 保存）暂时屏蔽 WASD/QE 的相机移动，避免组合键顺带把视角推走。
    if (!typing && !input_.ctrl) {
        const core::Vec3 view_delta = camera_.target - camera_.position();
        core::Vec3 forward_h = view_delta;
        forward_h.y = 0.0f;
        forward_h = core::normalize(forward_h);
        core::Vec3 right = core::normalize(core::cross(forward_h, core::Vec3(0.0f, 1.0f, 0.0f)));
        // 类 UE5 飞行：按住右键时 W/S 沿完整视线方向前进/后退（含俯仰），Shift 加速；
        // 未按右键时保持原来的水平移动行为。
        core::Vec3 forward = forward_h;
        float boost = 1.0f;
        if (m.right) {
            if (core::length(view_delta) > 1e-5f) forward = core::normalize(view_delta);
            if (input_.shift) boost = 2.5f;
        }
        float speed = camera_.distance * 0.9f * input_.delta_time * camera_move_speed_ * boost;
        core::Vec3 move(0.0f);
        if (input_.key_down['W']) move += forward;
        if (input_.key_down['S']) move -= forward;
        if (input_.key_down['A']) move -= right;
        if (input_.key_down['D']) move += right;
        if (input_.key_down['E']) move.y += 1.0f;
        if (input_.key_down['Q']) move.y -= 1.0f;
        if (core::length(move) > 0.0f) camera_.target += move * speed;
    }

    // ---- hover picking -----------------------------------------------------
    hover_valid_ = false;
    hover_region_id_ = 0;
    hover_object_id_ = 0;
    if (over_canvas) {
        core::Ray ray = camera_.rayFromScreen(m.x - canvas_.x, m.y - canvas_.y);
        hover_valid_ = world_.terrain().raycast(ray, &hover_point_);
        if (hover_valid_ && show_regions_) {
            const core::Terrain& terrain = world_.terrain();
            const int cx = static_cast<int>(std::floor((hover_point_.x + terrain.sizeX() * 0.5f) / terrain.cellSize()));
            const int cz = static_cast<int>(std::floor((hover_point_.z + terrain.sizeZ() * 0.5f) / terrain.cellSize()));
            hover_region_id_ = world_.regions().regionAt(cx, cz);
        }
        if (!m.left && !m.right && !m.middle) {
            hover_object_id_ = pickHoverObject(m.x - canvas_.x, m.y - canvas_.y);
        }
    }

    // ---- shortcuts ---------------------------------------------------------
    if (!typing) {
        if (shortcuts_.pressed(ShortcutAction::ToolTerrain, input_)) openDockPanel(ToolMode::Terrain);
        if (shortcuts_.pressed(ShortcutAction::ToolRegion, input_)) openDockPanel(ToolMode::Region);
        if (shortcuts_.pressed(ShortcutAction::ToolObject, input_)) openDockPanel(ToolMode::Object);
        if (shortcuts_.pressed(ShortcutAction::ToggleRegions, input_)) show_regions_ = !show_regions_;
        if (shortcuts_.pressed(ShortcutAction::ToggleLightGizmos, input_)) show_light_gizmos_ = !show_light_gizmos_;
        if (shortcuts_.pressed(ShortcutAction::ToggleContours, input_)) show_contours_ = !show_contours_;
        if (shortcuts_.pressed(ShortcutAction::BrushShrink, input_)) brush_radius_ = std::max(2.0f, brush_radius_ - 3.0f);
        if (shortcuts_.pressed(ShortcutAction::BrushGrow, input_)) brush_radius_ = std::min(120.0f, brush_radius_ + 3.0f);
        if (shortcuts_.pressed(ShortcutAction::Focus, input_) && hover_valid_) camera_.focus(hover_point_, camera_.distance);
        if (shortcuts_.pressed(ShortcutAction::Screenshot, input_)) pending_screenshot_ = "screenshot.png";
        if (shortcuts_.pressed(ShortcutAction::ToggleLanguage, input_)) {
            const int count = languageCount();
            if (count > 0) {
                setLanguageByIndex((currentLanguageIndex() + 1) % count);
                applyLanguage();
            }
        }
    }

    if (!typing && shortcuts_.pressed(ShortcutAction::Load, input_)) loadProjectWithDialog();

    if (!typing && shortcuts_.pressed(ShortcutAction::Delete, input_)) {
        if (tool_ == ToolMode::Object && selected_light_ >= 0) {
            deleteSelectedLight();
        } else if (tool_ == ToolMode::Object && selected_object_id_ != 0) {
            deleteSelectedObject();
        } else if (tool_ == ToolMode::Object && sun_selected_) {
            deleteSun();
        } else if (tool_ == ToolMode::Object && sky_selected_) {
            deleteSky();
        }
    }

    // ---- active tool -------------------------------------------------------
    if (!over_popup && !typing) {
        switch (tool_) {
            case ToolMode::Terrain: applyTerrainStroke(); break;
            case ToolMode::Region: applyRegionStroke(); break;
            case ToolMode::Object: handleObjectTool(); break;
        }
    }
}

void EditorApp::buildUiTree() {
    // 顶栏与底部状态栏固定在窗口上下方；中间是按工作台整体切换的内容区。
    ui_background_ = std::make_unique<core::UiGroupNode>();
    ui_background_->addChild(std::make_unique<TopBarPanel>(this));
    main_workbench_ = static_cast<MainWorkbench*>(ui_background_->addChild(std::make_unique<MainWorkbench>(this)));
    class_editor_workbench_ =
        static_cast<ClassEditorWorkbench*>(ui_background_->addChild(std::make_unique<ClassEditorWorkbench>(this)));
    class_editor_workbench_->visible = false;
    material_editor_workbench_ = static_cast<MaterialEditorWorkbench*>(
        ui_background_->addChild(std::make_unique<MaterialEditorWorkbench>(this)));
    material_editor_workbench_->visible = false;
    // 底部状态栏独立于工作台存在，切换工作台时始终显示。
    ui_background_->addChild(std::make_unique<BottomBarPanel>(this));

    // 浮层（下拉 / 菜单 / 调色盘）压在背景之上。
    ui_popups_ = std::make_unique<core::UiGroupNode>();
    ui_popups_->addChild(std::make_unique<core::UiFunctionNode>([this](core::Ui&) { ui_.drawPopups(); }));

    // 模态层：各对话框作为子节点，由可见性控制当前显示哪一个。
    ui_modal_ = std::make_unique<core::UiGroupNode>();
    modal_confirm_ = ui_modal_->addChild(std::make_unique<ConfirmDialogPanel>(this));
    modal_error_ = ui_modal_->addChild(std::make_unique<ErrorDialogPanel>(this));
    modal_project_ = ui_modal_->addChild(std::make_unique<ProjectDialogPanel>(this));
    modal_settings_ = ui_modal_->addChild(std::make_unique<SettingsDialogPanel>(this));
    modal_about_ = ui_modal_->addChild(std::make_unique<AboutDialogPanel>(this));
    modal_create_class_ = ui_modal_->addChild(std::make_unique<CreateClassDialogPanel>(this));
}

void EditorApp::drawUi() {
    if (theme_index_ != theme::currentIndex()) theme::setIndex(theme_index_);
    applySolarDirection();
    pollSunUndo();
    pollSkyUndo();
    // 未布置太阳时退出太阳方向编辑模式，避免残留旋转线/手柄交互。
    if (!world_.sun().enabled) {
        sun_selected_ = false;
        sun_direction_active_ = false;
        sun_drag_ring_ = -1;
        sun_hover_ring_ = -1;
    }
    // 天空效果被删除后退出其选中状态，避免残留云层参数面板。
    if (!world_.sky().enabled) {
        sky_selected_ = false;
        sky_icon_hover_ = false;
    }
    if (tool_ != ToolMode::Object) sky_icon_hover_ = false;

    // 只显示当前激活的工作台；顶栏始终可见。
    if (main_workbench_) main_workbench_->visible = (active_workbench_ == WorkbenchKind::Main);
    if (class_editor_workbench_) class_editor_workbench_->visible = (active_workbench_ == WorkbenchKind::ClassEditor);
    if (material_editor_workbench_) {
        material_editor_workbench_->visible = (active_workbench_ == WorkbenchKind::MaterialEditor);
    }

    const bool modal_open = confirm_action_ != ConfirmAction::None || about_open_ || settings_open_ ||
                            error_dialog_open_ || project_dialog_mode_ != ProjectDialogMode::None || create_class_open_;
    if (modal_confirm_) modal_confirm_->visible = (confirm_action_ != ConfirmAction::None);
    if (modal_error_) modal_error_->visible = error_dialog_open_;
    if (modal_project_) modal_project_->visible = (project_dialog_mode_ != ProjectDialogMode::None);
    if (modal_settings_) modal_settings_->visible = settings_open_;
    if (modal_about_) modal_about_->visible = about_open_;
    if (modal_create_class_) modal_create_class_->visible = create_class_open_;

    if (modal_open) {
        ui_.suppressInputForBackground();
        if (ui_background_) ui_background_->draw(ui_);
        ui_.restoreInputAfterBackground();
        if (ui_modal_) ui_modal_->draw(ui_);
        if (ui_popups_) ui_popups_->draw(ui_);
        return;
    }
    if (ui_background_) ui_background_->draw(ui_);
    if (ui_popups_) ui_popups_->draw(ui_);  // 浮层最后画，保证压在面板与画布之上
    syncLanguageFromUi();
}

const char* EditorApp::toolLabel(ToolMode tool) {
    switch (tool) {
        case ToolMode::Terrain: return tr(Str::ToolTerrain);
        case ToolMode::Region: return tr(Str::ToolRegion);
        case ToolMode::Object: return tr(Str::ToolObject);
    }
    return "?";
}

void EditorApp::applyLanguage() {
    window_.setTitle(tr(Str::AppTitle));
    status_ = tr(Str::StatusReady);
    lang_index_ = currentLanguageIndex();
    ui_.setColorPickerRandomLabel(pick("随机取色", "Random color"));
    LOG_FILE_INFO("language switched to {}", languageCode(language()));
}

void EditorApp::syncLanguageFromUi() {
    // 下拉框只是改索引，真正的切换在这里统一完成。
    const int count = languageCount();
    if (lang_index_ < 0 || lang_index_ >= count) {
        lang_index_ = currentLanguageIndex();
        return;
    }
    const Lang target = languageId(lang_index_);
    if (target != language()) {
        setLanguage(target);
        applyLanguage();
    }
}

void EditorApp::drainSmoothed(float dt, float* pending_x, float* pending_y, float* out_x, float* out_y) {
    *out_x = 0.0f;
    *out_y = 0.0f;
    if (*pending_x == 0.0f && *pending_y == 0.0f) return;

    // 时间常数 30ms：约 3~4 帧内吃掉一笔增量，既跟手又看不出台阶。
    const float alpha = 1.0f - std::exp(-dt / 0.030f);
    *out_x = *pending_x * alpha;
    *out_y = *pending_y * alpha;
    *pending_x -= *out_x;
    *pending_y -= *out_y;

    // 残余小于 0.02 像素就丢弃，避免永远收敛不了的无穷小残留。
    if (std::fabs(*pending_x) < 0.02f) *pending_x = 0.0f;
    if (std::fabs(*pending_y) < 0.02f) *pending_y = 0.0f;
}

}  // namespace editor
}  // namespace cec
