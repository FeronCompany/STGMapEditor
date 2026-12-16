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

#include "cec/core/render/Image.h"
#include "cec/core/diagnostics/Log.h"
#include "ui/Logo.h"

#ifndef STG_VERSION
#define STG_VERSION "0.1.0"
#endif

namespace cec {
namespace editor {

void textf(Ui& ui, int x, int y, Rgba color, int size, const char* fmt, ...) {
    char buffer[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    ui.text(x, y, buffer, color, size);
}

std::string formatString(const char* fmt, ...) {
    char buffer[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    return std::string(buffer);
}

namespace detail_editorapp {

std::string wideToUtf8(const wchar_t* text) {
    if (!text || !*text) return std::string();
    const int len = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &out[0], len, nullptr, nullptr);
    out.resize(static_cast<size_t>(len - 1));
    return out;
}

std::filesystem::path documentsRoot() {
    PWSTR docs = nullptr;
    std::filesystem::path base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_CREATE, nullptr, &docs)) && docs) {
        const std::string utf8 = wideToUtf8(docs);
        CoTaskMemFree(docs);
        if (!utf8.empty()) base = std::filesystem::u8path(utf8);
    }
    if (base.empty()) {
        wchar_t buffer[MAX_PATH] = {};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL | CSIDL_FLAG_CREATE, nullptr, 0, buffer)) &&
            buffer[0] != L'\0') {
            const std::string utf8 = wideToUtf8(buffer);
            if (!utf8.empty()) base = std::filesystem::u8path(utf8);
        }
    }
    if (base.empty()) {
        const char* profile = std::getenv("USERPROFILE");
        if (profile && *profile) base = std::filesystem::u8path(profile) / "Documents";
    }
    if (base.empty()) {
        std::error_code ec;
        base = std::filesystem::current_path(ec);
    }
    return base;
}

std::filesystem::path documentsDirectory() {
    return documentsRoot() / "PDCreator";
}

std::filesystem::path settingsFilePath() {
    return documentsDirectory() / "stg_editor_settings.txt";
}

std::filesystem::path legacySettingsFilePath() {
    return documentsRoot() / "STGMapEditor" / "stg_editor_settings.txt";
}

std::string trimSpaces(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

}  // namespace detail_editorapp
using namespace detail_editorapp;

void EditorApp::loadSettings() {
    std::ifstream in(settingsFilePath());
    if (!in.is_open()) in.open(legacySettingsFilePath());
    if (!in.is_open()) return;
    UserSettings s;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string key;
        if (!(ss >> key)) continue;
        std::string raw;
        std::getline(ss, raw);
        std::string val = trimSpaces(raw);
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"') {
            std::istringstream quoted_stream(val);
            std::string unquoted;
            if (quoted_stream >> std::quoted(unquoted)) val = unquoted;
        }
        if (key == "maximized") {
            s.maximized = (val == "1");
        } else if (key == "window_width") {
            s.window_width = std::atoi(val.c_str());
        } else if (key == "window_height") {
            s.window_height = std::atoi(val.c_str());
        } else if (key == "tool") {
            s.has_tool = true;
            s.tool = std::atoi(val.c_str());
        } else if (key == "object_category") {
            s.object_category = std::atoi(val.c_str());
        } else if (key == "lang") {
            s.has_lang = true;
            if (val == "0") s.lang = "zh";
            else if (val == "1") s.lang = "en";
            else s.lang = val;
        } else if (key == "show_regions") {
            s.show_regions = (val == "1");
        } else if (key == "show_contours") {
            s.show_contours = (val == "1");
        } else if (key == "show_light_gizmos") {
            s.show_light_gizmos = (val == "1");
        } else if (key == "overview_expanded") {
            s.overview_expanded = (val == "1");
        } else if (key == "dock_terrain") {
            s.dock_terrain = (val == "1");
        } else if (key == "dock_region") {
            s.dock_region = (val == "1");
        } else if (key == "dock_object") {
            s.dock_object = (val == "1");
        } else if (key == "left_panel_width") {
            s.left_panel_width = std::atoi(val.c_str());
        } else if (key == "right_panel_collapsed") {
            s.right_panel_collapsed = (val == "1");
        } else if (key == "theme") {
            s.theme_id = val;
        } else if (key == "last_project") {
            s.last_project = val;
        } else if (key == "last_map") {
            s.last_map = val;
        }
    }
    s.loaded = true;
    settings_ = s;
}

void EditorApp::saveSettings() const {
    const std::filesystem::path path = settingsFilePath();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    if (!out.is_open()) {
        LOG_FILE_WARN("cannot write editor preferences: {}", path.u8string());
        return;
    }
    out << "maximized " << (window_maximized_ ? 1 : 0) << "\n";
    out << "window_width " << window_normal_width_ << "\n";
    out << "window_height " << window_normal_height_ << "\n";
    out << "tool " << static_cast<int>(tool_) << "\n";
    out << "object_category " << static_cast<int>(object_category_) << "\n";
    out << "lang " << std::quoted(languageCode(language())) << "\n";
    out << "show_regions " << (show_regions_ ? 1 : 0) << "\n";
    out << "show_contours " << (show_contours_ ? 1 : 0) << "\n";
    out << "show_light_gizmos " << (show_light_gizmos_ ? 1 : 0) << "\n";
    out << "overview_expanded " << (scene_overview_expanded_ ? 1 : 0) << "\n";
    out << "dock_terrain " << (dock_open_[static_cast<int>(ToolMode::Terrain)] ? 1 : 0) << "\n";
    out << "dock_region " << (dock_open_[static_cast<int>(ToolMode::Region)] ? 1 : 0) << "\n";
    out << "dock_object " << (dock_open_[static_cast<int>(ToolMode::Object)] ? 1 : 0) << "\n";
    out << "left_panel_width " << left_panel_width_ << "\n";
    out << "right_panel_collapsed " << (right_panel_collapsed_ ? 1 : 0) << "\n";
    out << "theme " << theme::id(theme::currentIndex()) << "\n";
    out << "last_project " << std::quoted(project_path_) << "\n";
    std::string active_map_name;
    if (!project_.maps().empty()) {
        int active = project_.activeMap();
        if (active < 0) active = 0;
        if (active >= static_cast<int>(project_.maps().size())) active = static_cast<int>(project_.maps().size()) - 1;
        active_map_name = project_.maps()[static_cast<size_t>(active)].name;
    }
    out << "last_map " << std::quoted(active_map_name) << "\n";
    out.flush();
    if (out.good()) LOG_FILE_INFO("editor preferences saved to {}", path.u8string());
}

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
            setStatus(tr(Str::StatusReady));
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
    world_.removeObject(selected_object_id_);
    selected_object_id_ = 0;
    setStatus(tr(Str::StatusObjectDeleted));
}

void EditorApp::deleteSelectedLight() {
    if (selected_light_ < 0 || selected_light_ >= static_cast<int>(world_.pointLights().size())) return;
    pushUndo(Str::UndoDeleteLight);
    world_.removePointLight(selected_light_);
    selected_light_ = -1;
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

void EditorApp::handleInput() {
    left_panel_resize_hover_ = false;
    if (status_ttl_ > 0.0f) {
        status_ttl_ -= core::clampf(input_.delta_time, 0.0f, 0.1f);
        if (status_ttl_ <= 0.0f) {
            status_ttl_ = 0.0f;
            status_ = tr(Str::StatusReady);
        }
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
    if (over_canvas && m.wheel != 0 && !wheel_rotate) camera_.dolly(static_cast<float>(m.wheel));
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

    if (!typing) {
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
        if (input_.key_pressed['1']) openDockPanel(ToolMode::Terrain);
        if (input_.key_pressed['2']) openDockPanel(ToolMode::Region);
        if (input_.key_pressed['3']) openDockPanel(ToolMode::Object);
        if (input_.key_pressed['G']) show_regions_ = !show_regions_;
        if (input_.key_pressed['R']) show_light_gizmos_ = !show_light_gizmos_;
        if (input_.key_pressed['H']) show_contours_ = !show_contours_;
        if (input_.key_pressed['[']) brush_radius_ = std::max(2.0f, brush_radius_ - 3.0f);
        if (input_.key_pressed[']']) brush_radius_ = std::min(120.0f, brush_radius_ + 3.0f);
        if (input_.key_pressed['F'] && hover_valid_) camera_.focus(hover_point_, camera_.distance);
        if (input_.key_pressed[VK_F12]) exportScreenshot("screenshot.png");
        if (input_.key_pressed[VK_F2]) {
            const int count = languageCount();
            if (count > 0) {
                setLanguageByIndex((currentLanguageIndex() + 1) % count);
                applyLanguage();
            }
        }
    }

    if (!typing && input_.ctrl && input_.key_pressed['Z']) undo();
    if (!typing && input_.ctrl && input_.key_pressed['S']) saveProject();
    if (!typing && input_.ctrl && input_.key_pressed['O']) loadProjectWithDialog();

    if (!typing && input_.key_pressed[VK_DELETE]) {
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
    const float az = sun_azimuth_ * core::kDegToRad;
    const float el = sun_elevation_ * core::kDegToRad;
    core::Vec3 to_sun(std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az));
    world_.sun().direction = core::normalize(-to_sun);
    pollSunUndo();
    if (confirm_action_ != ConfirmAction::None || about_open_) {
        ui_.suppressInputForBackground();
        drawCanvasOverlays();
        drawTopBar();
        drawLeftPanel();
        drawRightPanel();
        drawBottomBar();
        ui_.restoreInputAfterBackground();
        if (confirm_action_ != ConfirmAction::None) {
            drawConfirmDialog();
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
