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

#ifndef STG_VERSION
#define STG_VERSION "0.1.0"
#endif

namespace cec {
namespace editor {

int EditorApp::init(const AppOptions& options) {
    options_ = options;
    core::Logger::instance().setLogFile("stg_editor_log.txt");

    interactive_mode_ = options_.screenshot_path.empty() && !options_.hidden && options_.bench_seconds <= 0.0f;
    if (interactive_mode_) loadSettings();
    if (interactive_mode_ && settings_.loaded) {
        if (!options_.width_explicit && settings_.window_width >= 640) options_.width = settings_.window_width;
        if (!options_.height_explicit && settings_.window_height >= 480) options_.height = settings_.window_height;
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

    // UI 也交给显卡画：字形预先栅格化成图集，每帧只是一个批次 + 一次 Draw。
    // 截图模式仍走 GDI（导出的是 CPU 侧的窗口位图，GPU UI 不在其中）。
    // 必须同时具备后台缓冲 RTV，否则 UI 四边形无处可画（界面会整体消失）。
    if (!options.ui_gdi && options.screenshot_path.empty() && window_.backbufferView() &&
        ui_renderer_.init(window_.d3dDevice(), window_.d3dContext())) {
        ui_.setGpuRenderer(&ui_renderer_);
        window_.setUiOverlay(&ui_renderer_);
    }

    if (world_.init(128, 128, 4.0f) != 0) return -1;
    world_.buildDemoScene(options.seed);
    initDefaultProject();
    if (interactive_mode_ && settings_.loaded && !settings_.last_project.empty()) {
        if (loadProjectFromFile(settings_.last_project, settings_.last_map)) {
            LOG_FILE_INFO("auto-loaded last project {} (map {})", settings_.last_project, settings_.last_map);
        } else {
            LOG_FILE_WARN("failed to auto-load last project {}", settings_.last_project);
        }
    }

    camera_.focus(core::Vec3(0.0f, 20.0f, 0.0f), 305.0f);
    camera_.yaw = -2.35f;
    camera_.pitch = 0.34f;
    camera_.fov_y_deg = 52.0f;
    if (options_.camera_distance > 1.0f) camera_.distance = options_.camera_distance;
    if (options_.camera_target_set) camera_.target = core::Vec3(options_.camera_target[0], options_.camera_target[1], options_.camera_target[2]);
    if (options_.camera_pitch >= 0.0f) camera_.pitch = options_.camera_pitch;

    syncSunAngles();
    sun_last_state_ = world_.sun();
    sun_change_active_ = false;

    const auto& regions = world_.regions().regions();
    active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
    int initial_tool = options_.tool;
    if (!options_.tool_explicit && interactive_mode_ && settings_.loaded && settings_.has_tool) {
        initial_tool = settings_.tool;
    }
    initial_tool = initial_tool < 0 ? 0 : (initial_tool > 2 ? 2 : initial_tool);
    tool_ = static_cast<ToolMode>(initial_tool);
    show_antialias_ = options_.antialias != 0;
    if (interactive_mode_ && settings_.loaded) {
        object_category_ = static_cast<ObjectCategory>(std::clamp(settings_.object_category, 0, 2));
        show_regions_ = settings_.show_regions;
        show_contours_ = settings_.show_contours;
        show_light_gizmos_ = settings_.show_light_gizmos;
        scene_overview_expanded_ = settings_.overview_expanded;
        dock_open_[static_cast<int>(ToolMode::Terrain)] = settings_.dock_terrain;
        dock_open_[static_cast<int>(ToolMode::Region)] = settings_.dock_region;
        dock_open_[static_cast<int>(ToolMode::Object)] = settings_.dock_object;
        left_panel_width_ = std::max(272, settings_.left_panel_width);
        right_panel_collapsed_ = settings_.right_panel_collapsed;
    }
    if (options_.tool_explicit) {
        dock_open_[static_cast<int>(tool_)] = true;
    } else {
        normalizeDockPanels();
    }

    layout();
    frame_.resize(std::max(1, canvas_.w), std::max(1, canvas_.h));
    camera_.setViewport(std::max(1, canvas_.w), std::max(1, canvas_.h));

    LOG_FILE_INFO("editor ready ({}x{})", options_.width, options_.height);
    return 0;
}

int EditorApp::destroy() {
    if (interactive_mode_) saveSettings();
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
    const double target_frame_ms = 1000.0 / std::max(30.0f, options_.target_fps);
    auto next_frame = std::chrono::steady_clock::now();

    std::vector<float> bench_samples;
    auto bench_start = std::chrono::steady_clock::now();
    if (bench_mode) bench_samples.reserve(4096);

    while (true) {
        auto frame_start = std::chrono::steady_clock::now();
        if (!window_.pump(&input_)) break;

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
        int cw = std::max(1, canvas_.w);
        int ch = std::max(1, canvas_.h);
        if (frame_.width != cw || frame_.height != ch) frame_.resize(cw, ch);
        camera_.setViewport(cw, ch);

        auto t_stage = std::chrono::steady_clock::now();
        handleInput();
        // 拖拽左侧面板右边界时切换为水平双向箭头，提示可以左右调整宽度。
        const bool resize_cursor = resizing_left_panel_ || left_panel_resize_hover_;
        window_.setCursorKind(resize_cursor ? core::CursorKind::SizeWE : core::CursorKind::Arrow);
        renderScene();
        if (bench_mode) bench_ms_render_.push_back(static_cast<float>(elapsedMs(t_stage)));

        t_stage = std::chrono::steady_clock::now();
        ui_.setStyle(&theme::palette());
        ui_.beginFrame(window_.surface(), window_.width(), window_.height(), input_, window_.deviceContext());
        drawUi();
        ui_.endFrame();
        if (bench_mode) bench_ms_ui_.push_back(static_cast<float>(elapsedMs(t_stage)));

        t_stage = std::chrono::steady_clock::now();
        render_ms_ = static_cast<float>(elapsedMs(frame_start));
        window_.present();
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

        // 帧节奏：开启 vsync 时 present() 里的 DwmFlush 已经按刷新率节流，主循环不再叠加等待
        // （叠加只会多出一次 16 ms 的 Sleep 延迟）。关掉 vsync（基准测试）时才用这套自旋补帧。
        if (window_.vsync()) {
            next_frame = frame_end;
            continue;
        }

        next_frame += std::chrono::microseconds(static_cast<long long>(target_frame_ms * 1000.0));
        if (next_frame > frame_end) {
            double remain_ms =
                static_cast<double>(
                    std::chrono::duration_cast<std::chrono::microseconds>(next_frame - frame_end).count()) /
                1000.0;
            if (remain_ms > 2.0) {
                Sleep(static_cast<DWORD>(remain_ms - 1.5));
            }
            while (std::chrono::steady_clock::now() < next_frame) std::this_thread::yield();
        } else if (frame_end - next_frame > std::chrono::milliseconds(100)) {
            next_frame = frame_end;  // 落后太多（拖窗、系统卡顿）就不补帧
        }
    }
    return 0;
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
}

void EditorApp::openDockPanel(ToolMode mode) {
    const int index = static_cast<int>(mode);
    if (index < 0 || index >= 3) return;
    dock_open_[index] = true;
    tool_ = mode;
}

void EditorApp::closeDockPanel(ToolMode mode) {
    const int index = static_cast<int>(mode);
    if (index < 0 || index >= 3 || !dock_open_[index]) return;
    dock_open_[index] = false;
    if (tool_ != mode) return;
    for (int step = 1; step <= 3; ++step) {
        const int candidate = (index + step) % 3;
        if (dock_open_[candidate]) {
            tool_ = static_cast<ToolMode>(candidate);
            return;
        }
    }
}

void EditorApp::normalizeDockPanels() {
    if (dock_open_[static_cast<int>(tool_)]) return;
    for (int i = 0; i < 3; ++i) {
        if (dock_open_[i]) {
            tool_ = static_cast<ToolMode>(i);
            return;
        }
    }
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
    confirm_message_ = trf(Str::ConfirmDeleteMap, project_.maps()[static_cast<size_t>(active)].name.c_str());
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::confirmPendingDelete() {
    const ConfirmAction action = confirm_action_;
    confirm_action_ = ConfirmAction::None;
    confirm_message_.clear();
    if (action == ConfirmAction::DeleteMap) deleteActiveMap();
}

void EditorApp::cancelPendingDelete() {
    confirm_action_ = ConfirmAction::None;
    confirm_message_.clear();
}

void EditorApp::drawConfirmDialog() {
    const int w = window_.width();
    const int h = window_.height();
    ui_.fill(0, 0, w, h, theme::palette().modal_backdrop);
    ui_.blockRect(0, 0, w, h);

    const int box_w = 460;
    const int box_h = 190;
    const int bx = (w - box_w) / 2;
    const int by = (h - box_h) / 2;
    ui_.fill(bx + 4, by + 4, box_w, box_h, theme::palette().popup_shadow);
    ui_.fill(bx, by, box_w, box_h, theme::palette().panel_bg_soft);
    ui_.stroke(bx, by, box_w, box_h, theme::palette().panel_border);
    ui_.blockRect(bx, by, box_w, box_h);

    ui_.text(bx + 20, by + 18, tr(Str::ConfirmDeleteTitle), theme::palette().text, 15, true, box_w - 40);
    ui_.text(bx + 20, by + 56, confirm_message_.c_str(), theme::palette().text, 13, false, box_w - 40);
    ui_.text(bx + 20, by + 84, tr(Str::ConfirmNoUndoHint), theme::palette().text_dim, 12, false, box_w - 40);

    const int btn_w = 112;
    const int btn_h = 28;
    const int btn_y = by + box_h - 46;
    const int delete_x = bx + box_w - 20 - btn_w;
    const int cancel_x = delete_x - 12 - btn_w;
    if (ui_.button(6200, cancel_x, btn_y, btn_w, btn_h, tr(Str::ConfirmCancel))) {
        cancelPendingDelete();
        return;
    }
    if (ui_.button(6201, delete_x, btn_y, btn_w, btn_h, tr(Str::ConfirmDelete))) {
        confirmPendingDelete();
    }
}

void EditorApp::showErrorDialog(const std::string& path) {
    error_dialog_path_ = path;
    error_dialog_open_ = true;
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::drawErrorDialog() {
    const int w = window_.width();
    const int h = window_.height();
    ui_.fill(0, 0, w, h, theme::palette().modal_backdrop);
    ui_.blockRect(0, 0, w, h);

    const int box_w = 520;
    const int box_h = 204;
    const int bx = (w - box_w) / 2;
    const int by = (h - box_h) / 2;
    ui_.fill(bx + 4, by + 4, box_w, box_h, theme::palette().popup_shadow);
    ui_.fill(bx, by, box_w, box_h, theme::palette().panel_bg_soft);
    ui_.stroke(bx, by, box_w, box_h, theme::palette().panel_border);
    ui_.blockRect(bx, by, box_w, box_h);

    ui_.text(bx + 20, by + 18, tr(Str::DialogLoadFailedTitle), theme::palette().text, 15, true, box_w - 40);
    ui_.text(bx + 20, by + 56, trf(Str::DialogLoadFailedPath, error_dialog_path_.c_str()).c_str(),
             theme::palette().text, 13, false, box_w - 40);
    ui_.text(bx + 20, by + 84, tr(Str::DialogLoadFailedHint), theme::palette().text_dim, 12, false, box_w - 40);

    const int btn_w = 108;
    const int btn_h = 28;
    if (ui_.button(6400, bx + box_w - 20 - btn_w, by + box_h - 46, btn_w, btn_h, tr(Str::ButtonOk))) {
        error_dialog_open_ = false;
    }
}

void EditorApp::openAboutDialog() {
    about_open_ = true;
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::drawAboutDialog() {
    const int w = window_.width();
    const int h = window_.height();
    ui_.fill(0, 0, w, h, theme::palette().modal_backdrop);
    ui_.blockRect(0, 0, w, h);

    const int box_w = 500;
    const int box_h = 310;
    const int bx = (w - box_w) / 2;
    const int by = (h - box_h) / 2;
    ui_.fill(bx + 4, by + 4, box_w, box_h, theme::palette().popup_shadow);
    ui_.fill(bx, by, box_w, box_h, theme::palette().panel_bg_soft);
    ui_.stroke(bx, by, box_w, box_h, theme::palette().panel_border);
    ui_.blockRect(bx, by, box_w, box_h);

    drawLogoIcon(ui_, bx + 24, by + 20, 52);
    ui_.text(bx + 92, by + 34, tr(Str::AboutTitle), theme::palette().text, 16, true, box_w - 116);
    ui_.fill(bx + 24, by + 84, box_w - 48, 1, theme::palette().panel_border);

    struct AboutRow {
        Str label;
        std::string value;
    };
    const std::string product = "PDCreator";
    const std::string version = std::string("v") + STG_VERSION;
    const std::string developer = "FeronCompany";
    const std::string engine = "CreatorEngineCore";
    const AboutRow rows[] = {
        {Str::AboutProductLabel, product},
        {Str::AboutVersionLabel, version},
        {Str::AboutDeveloperLabel, developer},
        {Str::AboutEngineLabel, engine},
    };
    int y = by + 100;
    for (const AboutRow& row : rows) {
        ui_.text(bx + 24, y, tr(row.label), theme::palette().text_dim, 12);
        ui_.text(bx + 116, y, row.value.c_str(), theme::palette().text, 13, false, box_w - 140);
        y += 30;
    }
    ui_.text(bx + 24, y + 6, tr(Str::AboutDescription), theme::palette().text_dim, 12, false, box_w - 48);

    const int btn_w = 108;
    const int btn_h = 28;
    if (ui_.button(6300, bx + box_w - 24 - btn_w, by + box_h - 46, btn_w, btn_h, tr(Str::ButtonClose))) {
        about_open_ = false;
    }
}

void EditorApp::openSettings() {
    settings_open_ = true;
    capture_action_ = -1;
    ui_.closePopup();
    ui_.cancelEditing();
}

void EditorApp::drawSettingsPanel() {
    const int w = window_.width();
    const int h = window_.height();
    ui_.fill(0, 0, w, h, theme::palette().modal_backdrop);
    ui_.blockRect(0, 0, w, h);

    const int box_w = 760;
    const int box_h = 560;
    const int bx = (w - box_w) / 2;
    const int by = (h - box_h) / 2;
    ui_.fill(bx + 4, by + 4, box_w, box_h, theme::palette().popup_shadow);
    ui_.fill(bx, by, box_w, box_h, theme::palette().panel_bg_soft);
    ui_.stroke(bx, by, box_w, box_h, theme::palette().panel_border);
    ui_.blockRect(bx, by, box_w, box_h);

    ui_.text(bx + 24, by + 18, tr(Str::SettingsTitle), theme::palette().text, 16, true, box_w - 48);
    ui_.fill(bx + 24, by + 50, box_w - 48, 1, theme::palette().panel_border);

    // 左侧纵向页面列表（可滚动）。
    const int nav_x = bx + 16;
    const int nav_y = by + 64;
    const int nav_w = 168;
    const int nav_h = box_h - 64 - 68;
    ui_.fill(nav_x, nav_y, nav_w, nav_h, theme::palette().panel_bg);
    ui_.stroke(nav_x, nav_y, nav_w, nav_h, theme::palette().panel_border);

    const Str page_labels[2] = {Str::SettingsGeneral, Str::SettingsShortcuts};
    const int page_count = 2;
    const int nav_row_h = 34;
    const int nav_inner_h = nav_h - 8;
    const float nav_max = std::max(0.0f, static_cast<float>(page_count * nav_row_h - nav_inner_h));
    if (input_.mouse.wheel != 0 && input_.mouse.x >= nav_x && input_.mouse.x < nav_x + nav_w &&
        input_.mouse.y >= nav_y && input_.mouse.y < nav_y + nav_h) {
        settings_nav_scroll_ -= static_cast<float>(input_.mouse.wheel) * nav_row_h;
    }
    settings_nav_scroll_ = std::max(0.0f, std::min(settings_nav_scroll_, nav_max));
    for (int i = 0; i < page_count; ++i) {
        const int ry = nav_y + 4 + i * nav_row_h - static_cast<int>(settings_nav_scroll_);
        if (ry + nav_row_h <= nav_y + 4 || ry >= nav_y + nav_h - 4) continue;
        if (ui_.button(7200 + i, nav_x + 4, ry, nav_w - 8, nav_row_h - 4, tr(page_labels[i]), settings_page_ == i)) {
            settings_page_ = i;
            capture_action_ = -1;
        }
    }

    const int content_x = nav_x + nav_w + 16;
    const int content_w = bx + box_w - 24 - content_x;
    const int content_y = by + 64;
    const int content_h = box_h - 64 - 68;

    if (settings_page_ == 0) {
        bool aa = show_antialias_;
        const int cb_w = ui_.textWidth(tr(Str::SettingsAntialias), 12) + 26;
        if (ui_.checkbox(7300, content_x + 4, content_y + 10, cb_w, tr(Str::SettingsAntialias), &aa)) {
            show_antialias_ = aa;
            saveSettings();
        }
    } else {
        const int total = static_cast<int>(ShortcutAction::Count);
        const int row_h = 36;
        const int inner_h = content_h - 8;
        const float max_scroll = std::max(0.0f, static_cast<float>(total * row_h - inner_h));
        if (input_.mouse.wheel != 0 && input_.mouse.x >= content_x && input_.mouse.x < content_x + content_w &&
            input_.mouse.y >= content_y && input_.mouse.y < content_y + content_h) {
            settings_shortcut_scroll_ -= static_cast<float>(input_.mouse.wheel) * row_h;
        }
        settings_shortcut_scroll_ = std::max(0.0f, std::min(settings_shortcut_scroll_, max_scroll));

        ui_.fill(content_x, content_y, content_w, content_h, theme::palette().panel_bg);
        ui_.stroke(content_x, content_y, content_w, content_h, theme::palette().panel_border);
        ui_.blockRect(content_x, content_y, content_w, content_h);

        const int row_x = content_x + 8;
        const int row_w = content_w - 8 - 14;
        const int btn_w = 132;
        for (int i = 0; i < total; ++i) {
            const int ry = content_y + 6 + i * row_h - static_cast<int>(settings_shortcut_scroll_);
            if (ry + row_h - 6 <= content_y + 4 || ry >= content_y + content_h - 4) continue;
            const ShortcutAction action = static_cast<ShortcutAction>(i);
            ui_.fill(row_x, ry, row_w, row_h - 6,
                     (i % 2 == 0) ? theme::palette().panel_bg_soft : theme::palette().panel_bg);
            ui_.text(row_x + 12, ry + (row_h - 6 - 16) / 2, tr(ShortcutBindings::label(action)), theme::palette().text,
                     12, false, row_w - btn_w - 40);
            const int btn_h = row_h - 12;
            const int bxx = row_x + row_w - btn_w - 8;
            const int byy = ry + (row_h - 6 - btn_h) / 2;
            if (capture_action_ == i) {
                if (ui_.button(7500 + i, bxx, byy, btn_w, btn_h, tr(Str::SettingsPressKey))) {
                    capture_action_ = -1;
                }
                if (ui_.button(7600 + i, bxx - 84, byy, 76, btn_h, tr(Str::ConfirmCancel))) {
                    capture_action_ = -1;
                }
            } else {
                const std::string chord = shortcuts_.get(action).toString();
                if (ui_.button(7400 + i, bxx, byy, btn_w, btn_h, chord.c_str())) {
                    capture_action_ = i;
                }
            }
        }
        if (max_scroll > 0.0f) {
            const int track_x = content_x + content_w - 10;
            const int track_y = content_y + 6;
            const int track_h = content_h - 12;
            const int thumb_h = std::max(24, static_cast<int>(track_h * (static_cast<float>(inner_h) /
                                                                        static_cast<float>(total * row_h))));
            const int thumb_y =
                track_y + static_cast<int>((track_h - thumb_h) * (settings_shortcut_scroll_ / max_scroll));
            ui_.fill(track_x, track_y, 4, track_h, theme::palette().panel_border);
            ui_.fill(track_x, thumb_y, 4, thumb_h, theme::palette().text_dim);
        }
    }

    const int footer_y = by + box_h - 46;
    if (ui_.button(7100, bx + 24, footer_y, 150, 30, tr(Str::SettingsResetDefaults))) {
        shortcuts_.resetDefaults();
        capture_action_ = -1;
        saveSettings();
    }
    const int cw = 108;
    if (ui_.button(7101, bx + box_w - 24 - cw, footer_y, cw, 30, tr(Str::ButtonClose))) {
        settings_open_ = false;
        capture_action_ = -1;
    }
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

void EditorApp::drawProjectDialog() {
    const int w = window_.width();
    const int h = window_.height();
    ui_.fill(0, 0, w, h, theme::palette().modal_backdrop);
    ui_.blockRect(0, 0, w, h);

    const int box_w = 680;
    const int box_h = 560;
    const int bx = (w - box_w) / 2;
    const int by = (h - box_h) / 2;
    ui_.fill(bx + 4, by + 4, box_w, box_h, theme::palette().popup_shadow);
    ui_.fill(bx, by, box_w, box_h, theme::palette().panel_bg_soft);
    ui_.stroke(bx, by, box_w, box_h, theme::palette().panel_border);
    ui_.blockRect(bx, by, box_w, box_h);

    const bool save = (project_dialog_mode_ == ProjectDialogMode::Save);
    ui_.text(bx + 24, by + 18, save ? tr(Str::MenuSaveAs) : tr(Str::ButtonLoad), theme::palette().text, 16, true,
             box_w - 48);
    ui_.fill(bx + 24, by + 50, box_w - 48, 1, theme::palette().panel_border);

    const int tpc_w = 76;
    const int up_w = 44;
    const int path_w = box_w - 48 - tpc_w - up_w - 16;
    if (ui_.button(8052, bx + 24, by + 56, tpc_w, 26, pick("此电脑", "This PC"))) {
        project_dialog_dir_.clear();
        refreshProjectDialog();
    }
    const int path_x = bx + 24 + tpc_w + 8;
    // 路径栏可直接编辑：输入任意绝对路径后回车即可跳转。
    if (ui_.textField(8101, path_x, by + 56, path_w, 26, &project_dialog_path_input_)) {
        std::error_code ec;
        if (project_dialog_path_input_.empty()) {
            project_dialog_dir_.clear();
            refreshProjectDialog();
        } else {
            const std::filesystem::path typed = std::filesystem::u8path(project_dialog_path_input_);
            if (std::filesystem::is_directory(typed, ec)) {
                project_dialog_dir_ = typed;
                refreshProjectDialog();
            }
        }
    }
    if (ui_.button(8050, path_x + path_w + 8, by + 56, up_w, 26, "..")) {
        if (!project_dialog_dir_.empty()) {
            const std::filesystem::path parent = project_dialog_dir_.parent_path();
            if (parent.empty() || parent == project_dialog_dir_) {
                project_dialog_dir_.clear();  // 盘符根 → 此电脑
            } else {
                project_dialog_dir_ = parent;
            }
            refreshProjectDialog();
        }
    }

    const int list_x = bx + 24;
    const int list_y = by + 92;
    const int list_w = box_w - 48;
    const int list_h = 300;
    ui_.fill(list_x, list_y, list_w, list_h, theme::palette().panel_bg);
    ui_.stroke(list_x, list_y, list_w, list_h, theme::palette().panel_border);
    ui_.blockRect(list_x, list_y, list_w, list_h);

    const int row_h = 28;
    const int total = static_cast<int>(project_dialog_entries_.size());
    const int inner_h = list_h - 8;
    const float max_scroll = std::max(0.0f, static_cast<float>(total * row_h - inner_h));
    if (input_.mouse.wheel != 0 && input_.mouse.x >= list_x && input_.mouse.x < list_x + list_w &&
        input_.mouse.y >= list_y && input_.mouse.y < list_y + list_h) {
        project_dialog_scroll_ -= static_cast<float>(input_.mouse.wheel) * row_h;
    }
    project_dialog_scroll_ = std::max(0.0f, std::min(project_dialog_scroll_, max_scroll));

    if (total == 0) {
        ui_.text(list_x + 12, list_y + 10, tr(Str::DialogEmptyHint), theme::palette().text_faint, 12);
    }
    for (int i = 0; i < total; ++i) {
        const int ry = list_y + 4 + i * row_h - static_cast<int>(project_dialog_scroll_);
        if (ry + row_h <= list_y + 4 || ry >= list_y + list_h - 4) continue;
        const auto& entry = project_dialog_entries_[static_cast<size_t>(i)];
        std::string label = entry.second ? (entry.first + "/") : entry.first;
        if (ui_.button(8000 + i, list_x + 6, ry, list_w - 12, row_h - 4, label.c_str(),
                       project_dialog_selected_ == i)) {
            if (entry.second) {
                project_dialog_dir_ = project_dialog_dir_ / std::filesystem::u8path(entry.first);
                refreshProjectDialog();
            } else {
                project_dialog_selected_ = i;
            }
        }
    }
    if (max_scroll > 0.0f) {
        const int track_x = list_x + list_w - 10;
        const int track_y = list_y + 6;
        const int track_h = list_h - 12;
        const int thumb_h = std::max(24, static_cast<int>(track_h * (static_cast<float>(inner_h) /
                                                                    static_cast<float>(total * row_h))));
        const int thumb_y = track_y + static_cast<int>((track_h - thumb_h) * (project_dialog_scroll_ / max_scroll));
        ui_.fill(track_x, track_y, 4, track_h, theme::palette().panel_border);
        ui_.fill(track_x, thumb_y, 4, thumb_h, theme::palette().text_dim);
    }

    int footer_y = by + box_h - 46;
    if (save) {
        ui_.text(bx + 24, list_y + list_h + 10, tr(Str::ProjectNameLabel), theme::palette().text_dim, 12);
        ui_.textField(8100, bx + 114, list_y + list_h + 6, box_w - 48 - 90, 26, &project_dialog_name_);
    } else {
        footer_y = by + box_h - 46;
    }

    const int cw = 108;
    if (ui_.button(8061, bx + box_w - 24 - cw, footer_y, cw, 30, tr(Str::ConfirmCancel))) {
        project_dialog_mode_ = ProjectDialogMode::None;
    }
    if (ui_.button(8060, bx + box_w - 24 - cw - 116, footer_y, cw, 30, tr(Str::ButtonOk))) {
        confirmProjectDialog();
    }
}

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
    if (status_ttl_ > 0.0f) {
        status_ttl_ -= core::clampf(input_.delta_time, 0.0f, 0.1f);
        if (status_ttl_ <= 0.0f) {
            status_ttl_ = 0.0f;
            status_ = tr(Str::StatusReady);
        }
    }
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

    // 下拉浮层展开时，浮层区域内的点击不能被画布工具吃掉；面板右边缘拖拽区同理。
    const bool over_popup = ui_.popupOpen() && ui_.popupContains(m.x, m.y);
    const bool over_canvas = canvas_.contains(m.x, m.y) && !over_popup && !over_resize_handle;

    // ---- camera navigation -------------------------------------------------
    // 鼠标消息频率（~125Hz）与渲染帧率不一致，直接用 delta 会在画面上出现一帧大、一帧小的台阶。
    // 这里把增量先累积，再按时间常数摊平到多帧，手感明显更顺。
    const float dt = core::clampf(input_.delta_time, 0.001f, 0.05f);
    if (m.right) {
        orbit_pending_x_ += static_cast<float>(m.delta_x);
        orbit_pending_y_ += static_cast<float>(m.delta_y);
        orbiting_ = true;
    } else {
        orbiting_ = false;
    }
    float orbit_x = 0.0f, orbit_y = 0.0f;
    drainSmoothed(dt, &orbit_pending_x_, &orbit_pending_y_, &orbit_x, &orbit_y);
    if (orbit_x != 0.0f || orbit_y != 0.0f) camera_.orbit(orbit_x, orbit_y);

    // 放置模式 + Shift：鼠标中键滑动/滚轮用于水平旋转待放置物体，不触发相机平移/缩放。
    const bool place_rotate_mode =
        tool_ == ToolMode::Object && place_enabled_ && input_.shift && over_canvas && !ui_.isEditingText();
    const bool middle_rotate = place_rotate_mode && m.middle;

    if ((m.middle && !middle_rotate) || (m.left && input_.alt)) {
        pan_pending_x_ += static_cast<float>(m.delta_x);
        pan_pending_y_ += static_cast<float>(m.delta_y);
        panning_ = true;
    } else {
        panning_ = false;
    }
    float pan_x = 0.0f, pan_y = 0.0f;
    drainSmoothed(dt, &pan_pending_x_, &pan_pending_y_, &pan_x, &pan_y);
    if (pan_x != 0.0f || pan_y != 0.0f) camera_.pan(pan_x, pan_y);

    const bool wheel_rotate = place_rotate_mode && m.wheel != 0;
    if (over_canvas && m.wheel != 0 && !wheel_rotate) camera_.advance(static_cast<float>(m.wheel));
    if (place_rotate_mode && (middle_rotate || wheel_rotate)) {
        float delta_angle = 0.0f;
        if (middle_rotate) delta_angle += static_cast<float>(m.delta_x) * 0.012f;
        if (wheel_rotate) delta_angle += static_cast<float>(m.wheel) * (15.0f * core::kDegToRad);
        if (delta_angle != 0.0f) {
            place_rotation_y_ += delta_angle;
            while (place_rotation_y_ > core::kPi) place_rotation_y_ -= 2.0f * core::kPi;
            while (place_rotation_y_ < -core::kPi) place_rotation_y_ += 2.0f * core::kPi;
            float deg = place_rotation_y_ * core::kRadToDeg;
            if (deg < 0.0f) deg += 360.0f;
            setStatus(trf(Str::StatusPlaceRotate, static_cast<double>(deg)));
        }
    }

    // 正在数值输入框里打字时，屏蔽所有快捷键与相机移动，避免输入 "3" 反而切了工具。
    const bool typing = ui_.isEditingText();

    // 按住 Ctrl 时（如 Ctrl+S 保存）暂时屏蔽 WASD/QE 的相机移动，避免组合键顺带把视角推走。
    if (!typing && !input_.ctrl) {
        core::Vec3 forward = camera_.target - camera_.position();
        forward.y = 0.0f;
        forward = core::normalize(forward);
        core::Vec3 right = core::normalize(core::cross(forward, core::Vec3(0.0f, 1.0f, 0.0f)));
        float speed = camera_.distance * 0.9f * input_.delta_time;
        core::Vec3 move(0.0f);
        if (input_.key_down['W']) move += forward;
        if (input_.key_down['S']) move -= forward;
        if (input_.key_down['A']) move -= right;
        if (input_.key_down['D']) move += right;
        if (input_.key_down['E']) move.y += 1.0f;
        if (input_.key_down['Q']) move.y -= 1.0f;
        if (core::length(move) > 0.0f) camera_.target += move * speed;
    }

    // 旋转/平移/缩放之后统一做一次约束，避免相机钻进地形或贴到地平线以下。
    clampCamera();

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
        if (shortcuts_.pressed(ShortcutAction::Screenshot, input_)) exportScreenshot("screenshot.png");
        if (shortcuts_.pressed(ShortcutAction::ToggleLanguage, input_)) {
            const int count = languageCount();
            if (count > 0) {
                setLanguageByIndex((currentLanguageIndex() + 1) % count);
                applyLanguage();
            }
        }
    }

    if (!typing && shortcuts_.pressed(ShortcutAction::Undo, input_)) undo();
    if (!typing && shortcuts_.pressed(ShortcutAction::Save, input_)) saveProject();
    if (!typing && shortcuts_.pressed(ShortcutAction::Load, input_)) loadProjectWithDialog();

    if (!typing && shortcuts_.pressed(ShortcutAction::Delete, input_)) {
        if (tool_ == ToolMode::Object && selected_light_ >= 0) {
            deleteSelectedLight();
        } else if (tool_ == ToolMode::Object && selected_object_id_ != 0) {
            deleteSelectedObject();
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

void EditorApp::drawUi() {
    if (theme_index_ != theme::currentIndex()) theme::setIndex(theme_index_);
    world_.sun().direction = sunDirectionFromAngles(sun_north_south_, sun_elevation_);
    pollSunUndo();
    if (confirm_action_ != ConfirmAction::None || about_open_ || settings_open_ || error_dialog_open_ ||
        project_dialog_mode_ != ProjectDialogMode::None) {
        ui_.suppressInputForBackground();
        drawCanvasOverlays();
        drawTopBar();
        drawLeftPanel();
        drawRightPanel();
        drawBottomBar();
        ui_.restoreInputAfterBackground();
        if (confirm_action_ != ConfirmAction::None) {
            drawConfirmDialog();
        } else if (error_dialog_open_) {
            drawErrorDialog();
        } else if (project_dialog_mode_ != ProjectDialogMode::None) {
            drawProjectDialog();
        } else if (settings_open_) {
            drawSettingsPanel();
        } else {
            drawAboutDialog();
        }
        return;
    }
    drawCanvasOverlays();
    drawTopBar();
    drawLeftPanel();
    drawRightPanel();
    drawBottomBar();
    ui_.drawPopups();  // 浮层最后画，保证压在面板与画布之上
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

void EditorApp::clampCamera() {
    // 俯仰角下限已保证相机在焦点之上；这里再兜底：视点不得低于其所在地表。
    // 只设置本帧临时抬升量，不累加到 target.y，否则反复旋转会让焦点越抬越高。
    camera_.collision_lift = 0.0f;
    const float margin = 10.0f;
    for (int guard = 0; guard < 4; ++guard) {
        core::Vec3 eye = camera_.position();
        float ground = world_.terrain().worldHeight(eye.x, eye.z);
        float needed = ground + margin;
        if (eye.y >= needed) return;
        camera_.collision_lift += (needed - eye.y);
    }
}

}  // namespace editor
}  // namespace cec
