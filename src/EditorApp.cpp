#include "EditorApp.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <thread>

#include "cec/core/Image.h"
#include "cec/core/Log.h"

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

int EditorApp::init(const AppOptions& options) {
    options_ = options;
    core::Logger::instance().setLogFile("stg_editor_log.txt");

    setLanguage(options_.lang_explicit ? options_.lang : detectSystemLanguage());
    lang_index_ = (language() == Lang::En) ? 1 : 0;
    status_ = tr(Str::StatusReady);

    if (window_.init(tr(Str::AppTitle), options.width, options.height) != 0) {
        LOG_FILE_ERROR("failed to create editor window");
        return -1;
    }
    if (options.hidden) {
        ShowWindow(static_cast<HWND>(window_.handle()), SW_HIDE);
    }

    // 基准测试要测真实渲染耗时，不能被垂直同步的等待污染；交互与截图模式则对齐合成器消除撕裂。
    window_.setVSync(options.bench_seconds <= 0.0f);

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

    camera_.focus(core::Vec3(0.0f, 20.0f, 0.0f), 305.0f);
    camera_.yaw = -2.35f;
    camera_.pitch = 0.34f;
    camera_.fov_y_deg = 52.0f;
    if (options_.camera_distance > 1.0f) camera_.distance = options_.camera_distance;
    if (options_.camera_target_set) camera_.target = core::Vec3(options_.camera_target[0], options_.camera_target[1], options_.camera_target[2]);
    if (options_.camera_pitch >= 0.0f) camera_.pitch = options_.camera_pitch;

    syncSunAngles();

    const auto& regions = world_.regions().regions();
    active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
    tool_ = static_cast<ToolMode>(options.tool < 0 ? 0 : (options.tool > 3 ? 3 : options.tool));
    show_antialias_ = options.antialias != 0;

    layout();
    frame_.resize(std::max(1, canvas_.w), std::max(1, canvas_.h));
    camera_.setViewport(std::max(1, canvas_.w), std::max(1, canvas_.h));

    LOG_FILE_INFO("editor ready ({}x{})", options.width, options.height);
    return 0;
}

int EditorApp::destroy() {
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

        layout();
        int cw = std::max(1, canvas_.w);
        int ch = std::max(1, canvas_.h);
        if (frame_.width != cw || frame_.height != ch) frame_.resize(cw, ch);
        camera_.setViewport(cw, ch);

        auto t_stage = std::chrono::steady_clock::now();
        handleInput();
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
    const int left_w = 272;
    const int right_w = 296;

    top_bar_ = Rect{0, 0, w, top_h};
    bottom_bar_ = Rect{0, h - bottom_h, w, bottom_h};
    left_panel_ = Rect{0, top_h, left_w, h - top_h - bottom_h};
    right_panel_ = Rect{w - right_w, top_h, right_w, h - top_h - bottom_h};
    int cw = w - left_w - right_w;
    canvas_ = Rect{left_w, top_h, cw > 40 ? cw : 40, h - top_h - bottom_h};
}

void EditorApp::handleInput() {
    const core::MouseState& m = input_.mouse;
    // 下拉浮层展开时，浮层区域内的点击不能被画布工具吃掉。
    const bool over_popup = ui_.popupOpen() && ui_.popupContains(m.x, m.y);
    const bool over_canvas = canvas_.contains(m.x, m.y) && !over_popup;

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

    if (m.middle || (m.left && input_.alt)) {
        pan_pending_x_ += static_cast<float>(m.delta_x);
        pan_pending_y_ += static_cast<float>(m.delta_y);
        panning_ = true;
    } else {
        panning_ = false;
    }
    float pan_x = 0.0f, pan_y = 0.0f;
    drainSmoothed(dt, &pan_pending_x_, &pan_pending_y_, &pan_x, &pan_y);
    if (pan_x != 0.0f || pan_y != 0.0f) camera_.pan(pan_x, pan_y);

    if (over_canvas && m.wheel != 0) camera_.dolly(static_cast<float>(m.wheel));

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
    if (over_canvas) {
        core::Ray ray = camera_.rayFromScreen(m.x - canvas_.x, m.y - canvas_.y);
        hover_valid_ = world_.terrain().raycast(ray, &hover_point_);
    }

    // ---- shortcuts ---------------------------------------------------------
    if (!typing) {
        if (input_.key_pressed['1']) tool_ = ToolMode::Terrain;
        if (input_.key_pressed['2']) tool_ = ToolMode::Region;
        if (input_.key_pressed['3']) tool_ = ToolMode::Object;
        if (input_.key_pressed['4']) tool_ = ToolMode::Light;
        if (input_.key_pressed['G']) show_regions_ = !show_regions_;
        if (input_.key_pressed['R']) show_light_gizmos_ = !show_light_gizmos_;
        if (input_.key_pressed['H']) show_contours_ = !show_contours_;
        if (input_.key_pressed['[']) brush_radius_ = std::max(2.0f, brush_radius_ - 3.0f);
        if (input_.key_pressed[']']) brush_radius_ = std::min(120.0f, brush_radius_ + 3.0f);
        if (input_.key_pressed['F'] && hover_valid_) camera_.focus(hover_point_, camera_.distance);
        if (input_.key_pressed[VK_F12]) exportScreenshot("screenshot.png");
        if (input_.key_pressed[VK_F2]) {
            setLanguage(language() == Lang::Zh ? Lang::En : Lang::Zh);
            applyLanguage();
        }
    }

    if (!typing && input_.ctrl && input_.key_pressed['Z']) undo();
    if (!typing && input_.ctrl && input_.key_pressed['S']) saveScene("stg_demo_map.stgmap");
    if (!typing && input_.ctrl && input_.key_pressed['O']) loadScene("stg_demo_map.stgmap");

    if (!typing && input_.key_pressed[VK_DELETE]) {
        if (tool_ == ToolMode::Object && selected_object_id_ != 0) {
            pushUndo(Str::UndoDeleteObject);
            world_.removeObject(selected_object_id_);
            selected_object_id_ = 0;
            setStatus(tr(Str::StatusSelectionObjectDeleted));
        } else if (tool_ == ToolMode::Light && selected_light_ >= 0) {
            pushUndo(Str::UndoDeleteLight);
            world_.removePointLight(selected_light_);
            selected_light_ = -1;
            setStatus(tr(Str::StatusSelectionLightDeleted));
        }
    }

    // ---- active tool -------------------------------------------------------
    if (!over_popup && !typing) {
        switch (tool_) {
            case ToolMode::Terrain: applyTerrainStroke(); break;
            case ToolMode::Region: applyRegionStroke(); break;
            case ToolMode::Object: handleObjectTool(); break;
            case ToolMode::Light: handleLightTool(); break;
        }
    }
}

void EditorApp::drawUi() {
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
        case ToolMode::Light: return tr(Str::ToolLight);
    }
    return "?";
}

void EditorApp::applyLanguage() {
    window_.setTitle(tr(Str::AppTitle));
    status_ = tr(Str::StatusReady);
    lang_index_ = (language() == Lang::En) ? 1 : 0;
    LOG_FILE_INFO("language switched to {}", languageCode(language()));
}

void EditorApp::syncLanguageFromUi() {
    // 下拉框只是改索引，真正的切换在这里统一完成。
    Lang target = (lang_index_ == 1) ? Lang::En : Lang::Zh;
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
