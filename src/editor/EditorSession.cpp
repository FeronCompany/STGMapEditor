#include "editor/EditorSession.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/ProjectWorkflow.h"
#include "editor/MaterialService.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorViewState.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <string>

#include <memory>
#include "diagnostics/Log.h"
#include "ui/Theme.h"
#include "editor/ProjectModule.h"

namespace cec {
namespace editor {

int EditorSession::nativeMoveActorSimple(core::ScriptCallContext& context) {
    return scriptMoveActorSimple(ctx_->document.world_, ctx_->document.axisMode(), context);
}
int EditorSession::nativeApplyImpulse(core::ScriptCallContext& context) {
    return scriptApplyImpulse(ctx_->document.world_, ctx_->document.axisMode(), context);
}

int EditorSession::nativeApplyImpulseWithDirection(core::ScriptCallContext& context) {
    return scriptApplyImpulseWithDirection(ctx_->document.world_, ctx_->document.axisMode(), context);
}

int EditorSession::startPlaySession() {
    if (run_mode_ != RunMode::None) endRunSession();
    std::string title = tr(Str::AppTitle);
    if (!ctx_->document.project_.maps().empty()) {
        const int active = std::max(
            0, std::min(ctx_->document.project_.activeMap(), static_cast<int>(ctx_->document.project_.maps().size()) - 1));
        title += " - " + ctx_->document.project_.maps()[static_cast<size_t>(active)].name;
    }
    const int width = 1280;
    const int height = 720;
    play_window_.destroy();
    play_input_ = core::InputState();
    if (play_window_.init(title.c_str(), width, height, ctx_->window.d3dDevice()) != 0) {
        LOG_FILE_ERROR("failed to create play window");
        return -1;
    }
    // 主窗口负责等待垂直同步，预览不能再阻塞同一帧。
    play_window_.setVSync(false);
    if (!ctx_->options.ui_gdi && play_window_.backbufferView() &&
        play_ui_renderer_.init(play_window_.d3dDevice(), play_window_.d3dContext())) {
        play_ui_.setGpuRenderer(&play_ui_renderer_);
        play_window_.setUiOverlay(&play_ui_renderer_);
    }
    play_camera_ = ctx_->view.camera_;
    play_camera_.setViewport(width, height);
    play_frame_.resize(std::max(1, width), std::max(1, height));
    clearScreenLogs();
    session_snapshot_ = ctx_->document.world_.saveSceneToString();
    run_mode_ = RunMode::Play;
    session_paused_ = false;
    ctx_->document.world_.setPaused(false);
    startSessionMapScript();
    return 0;
}

int EditorSession::startTestSession() {
    if (run_mode_ != RunMode::None) endRunSession();
    clearScreenLogs();
    session_snapshot_ = ctx_->document.world_.saveSceneToString();
    run_mode_ = RunMode::Test;
    session_paused_ = false;
    ctx_->document.world_.setPaused(false);
    startSessionMapScript();
    return 0;
}

void EditorSession::togglePauseSession() {
    if (run_mode_ == RunMode::None) return;
    session_paused_ = !session_paused_;
    ctx_->document.world_.setPaused(session_paused_);
    session_script_.setPaused(session_paused_);
    LOG_FILE_INFO("run session {} ({})", session_paused_ ? "paused" : "resumed",
                  run_mode_ == RunMode::Play ? "play" : "test");
}

void EditorSession::endRunSession() {
    if (run_mode_ == RunMode::None) return;
    const RunMode previous_mode = run_mode_;
    session_script_.setPaused(false);
    // 先调用脚本类 Actor 的 destroy()，再销毁地图脚本解释器与恢复场景快照。
    for (const SessionScriptActor& entry : session_script_actors_) {
        if (!entry.instance.isObject()) continue;
        if (session_script_.interpreter().callClassMethod(entry.instance, "destroy") != 0) {
            LOG_FILE_ERROR("script actor destroy failed: {}", session_script_.interpreter().lastError());
        }
    }
    session_script_actors_.clear();
    if (session_script_.destroy() != 0) {
        LOG_FILE_ERROR("map script destroy failed: {}", session_script_.lastError());
    }
    if (previous_mode == RunMode::Play) {
        play_ui_.setGpuRenderer(nullptr);
        play_window_.setUiOverlay(nullptr);
        play_ui_renderer_.shutdown();
        play_render_result_ = {};
        play_window_.destroy();
    }
    restoreSessionSnapshot();
    ctx_->document.world_.setPaused(false);
    run_mode_ = RunMode::None;
    session_paused_ = false;
    session_snapshot_.clear();
    clearScreenLogs();
    LOG_FILE_INFO("run session ended");
}

void EditorSession::updatePlayWindow() {
    if (run_mode_ != RunMode::Play) return;
    if (!play_window_.pump(&play_input_)) {
        endRunSession();
        return;
    }
    const int pw = std::max(1, play_window_.width());
    const int ph = std::max(1, play_window_.height());
    if (play_frame_.width != pw || play_frame_.height != ph) play_frame_.resize(pw, ph);
    play_camera_.setViewport(pw, ph);
    if (play_ui_.usingGpu() && !play_window_.backbufferView()) {
        play_ui_.setGpuRenderer(nullptr);
        play_window_.setUiOverlay(nullptr);
        play_ui_renderer_.shutdown();
    }
    renderPlayScene();
    play_window_.present(play_render_result_.direct);
}

void EditorSession::clearScreenLogs() {
    for (const ScreenLogEntry& entry : screen_logs_) {
        if (entry.timer_id != 0) core::Timer::instance().cancel(entry.timer_id);
    }
    screen_logs_.clear();
}

core::Rgba EditorSession::screenLogColor(core::LogLevel level) const {
    const int index = std::clamp(static_cast<int>(level), 0, 3);
    return core::toRgba(screen_log_colors_[index]);
}

void EditorSession::resetDebugSettings() {
    ctx_->view.render_mode_ = 0;
    ctx_->view.effect_view_ = 0;
    ctx_->view.show_render_stats_ = false;
    screen_log_lifetime_ = 3.0f;
    screen_log_colors_[0] = core::Vec3(146.0f / 255.0f, 166.0f / 255.0f, 190.0f / 255.0f);
    screen_log_colors_[1] = core::Vec3(112.0f / 255.0f, 214.0f / 255.0f, 255.0f / 255.0f);
    screen_log_colors_[2] = core::Vec3(255.0f / 255.0f, 204.0f / 255.0f, 102.0f / 255.0f);
    screen_log_colors_[3] = core::Vec3(255.0f / 255.0f, 104.0f / 255.0f, 104.0f / 255.0f);
}

void EditorSession::bindSessionScriptActors() {
    session_script_actors_.clear();
    core::ScriptInterpreter& interpreter = session_script_.interpreter();
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        const std::string class_name = actor->scriptClassName();
        if (class_name.empty()) continue;
        if (!interpreter.hasClass(class_name)) {
            LOG_FILE_WARN("script class '{}' not loaded for actor '{}'", class_name, actor->name());
            continue;
        }
        core::ScriptValue instance;
        if (interpreter.createClassInstance(class_name, actor.get(), "Actor", &instance) != 0) {
            LOG_FILE_ERROR("script class '{}' bind failed: {}", class_name, interpreter.lastError());
            continue;
        }
        session_script_actors_.push_back(SessionScriptActor{actor.get(), instance});
        // 编辑器侧创建/类模板初始化已执行过 init() 并序列化组件；
        // 场景中已有组件时不再重复 init，否则旧场景（无组件）在运行时补执行 init 生成组件。
        if (actor->components().empty() && interpreter.callClassMethod(instance, "init") != 0) {
            LOG_FILE_ERROR("script class '{}' init failed: {}", class_name, interpreter.lastError());
        }
    }
}

void EditorSession::callSessionActorHook(const char* hook_name) {
    if (!hook_name) return;
    core::ScriptInterpreter& interpreter = session_script_.interpreter();
    for (const SessionScriptActor& entry : session_script_actors_) {
        if (!entry.instance.isObject()) continue;
        if (interpreter.callClassMethod(entry.instance, hook_name) != 0) {
            LOG_FILE_ERROR("script actor hook '{}' failed: {}", hook_name, interpreter.lastError());
        }
    }
}

void EditorSession::startSessionMapScript() {
    if (ctx_->document.project_path_.empty() || ctx_->document.project_.maps().empty()) return;
    const int index = std::max(
        0, std::min(ctx_->document.project_.activeMap(), static_cast<int>(ctx_->document.project_.maps().size()) - 1));
    const std::string map_file = ctx_->document.project_.maps()[static_cast<size_t>(index)].resource_path;
    if (map_file.empty()) return;
    const std::string script_rel = ctx_->document.project_.scriptDirectory().empty() ? std::string("script")
                                                                      : ctx_->document.project_.scriptDirectory();
    const std::filesystem::path script_dir =
        std::filesystem::u8path(ctx_->document.project_path_).parent_path() / std::filesystem::u8path(script_rel);
    if (session_script_.setScriptDirectory(script_dir.u8string()) != 0) {
        LOG_FILE_ERROR("map script setup failed: {}", session_script_.lastError());
        return;
    }
    if (session_script_.loadForMap(map_file) != 0) {
        LOG_FILE_ERROR("map script load failed: {}", session_script_.lastError());
        return;
    }
    // 1. 绑定脚本类 Actor 并执行 init()（父类 C++ 方法可通过 $:: 调用）。
    bindSessionScriptActors();
    // 2. 执行地图脚本 initMap()；3. gameStart()；4. 脚本类 Actor 的 onGameStart()。
    if (session_script_.initMap() != 0) {
        LOG_FILE_ERROR("map script initMap failed: {}", session_script_.lastError());
    } else if (session_script_.gameStart() != 0) {
        LOG_FILE_ERROR("map script gameStart failed: {}", session_script_.lastError());
    }
    callSessionActorHook("onGameStart");
}

void EditorSession::restoreSessionSnapshot() {
    if (session_snapshot_.empty()) return;
    if (ctx_->document.world_.loadSceneFromString(session_snapshot_) != 0) {
        LOG_FILE_ERROR("failed to restore map snapshot");
        return;
    }
    const EditorCamera saved_camera = ctx_->view.camera_;
    ctx_->project_workflow.resetAfterWorldLoaded();
    ctx_->view.camera_ = saved_camera;
}


void EditorSession::setupScriptBindings() {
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
    session_script_.interpreter().registerNative("moveActorSimple", [this](core::ScriptCallContext& context) -> int {
        return nativeMoveActorSimple(context);
    });
    session_script_.interpreter().registerNative("applyImpulse", [this](core::ScriptCallContext& context) -> int {
        return nativeApplyImpulse(context);
    });
    session_script_.interpreter().registerNative("applyImpulseWithDirection",
                                                 [this](core::ScriptCallContext& context) -> int {
                                                     return nativeApplyImpulseWithDirection(context);
                                                 });
}

void EditorSession::renderPlayScene() {
    const int pw = play_window_.width();
    const int ph = play_window_.height();
    if (pw <= 0 || ph <= 0) return;

    core::RenderSettings settings;
    settings.regions = ctx_->view.show_regions_;
    settings.profile = ctx_->view.show_render_stats_;
    settings.materials = &ctx_->materials.materials_;
    const core::Vec3 focus =
        ctx_->document.world_.hasSun() ? play_camera_.terrainFocus(ctx_->document.world_.terrain()) : play_camera_.target;
    settings.graphics = ctx_->preferences.effectiveGraphics();
    settings.effect_view = ctx_->view.effect_view_;
    settings.mesh_shadows = ctx_->view.mesh_shadows_;
    const core::RenderOutput output{play_ui_.usingGpu() ? play_window_.backbufferView() : nullptr};
    const core::RenderView view{play_camera_, play_rasterizer_, play_frame_, focus, output};
    play_render_result_ = core::SceneRenderer::render(ctx_->document.world_, view, settings);

    if (!play_render_result_.direct && !play_rasterizer_.copyGpuCanvasTo(play_window_.surface(), pw, ph, 0, 0)) {
        if (play_render_result_.effective.aa != core::AntiAliasing::Off) play_frame_.applyAntiAlias();
        play_frame_.resolveToBgra(play_window_.surface(), pw, ph, 0, 0);
    }
    if (play_ui_.usingGpu() || !screen_logs_.empty()) {
        play_ui_.setStyle(&theme::palette());
        play_ui_.beginFrame(play_window_.surface(), pw, ph, play_input_, play_window_.deviceContext());
        int log_y = 12;
        for (const ScreenLogEntry& entry : screen_logs_) {
            const core::Rgba color = screenLogColor(entry.level);
            const int text_w = play_ui_.textWidth(entry.text.c_str(), 14);
            play_ui_.fill(12, log_y, text_w + 24, 26, theme::palette().canvas_badge_bg);
            play_ui_.fill(12, log_y, 3, 26, color);
            play_ui_.text(24, log_y + 4, entry.text.c_str(), color, 14);
            log_y += 28;
        }
        play_ui_.endFrame();
    }
}
}  // namespace editor
}  // namespace cec
