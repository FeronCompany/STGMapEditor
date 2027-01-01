#include "editor/EditorSession.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/ProjectWorkflow.h"
#include "editor/MaterialService.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/EditorViewState.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <string>

#include <memory>
#include "diagnostics/Log.h"
#include "audio/SoundSystem.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/SoundSourceComponent.h"
#include "ui/Theme.h"
#include "editor/ProjectModule.h"

namespace cec {
namespace editor {

EditorSession::Context::Context(EditorContext& ctx)
    :       document(ctx.document),
      materials(ctx.materials),
      history(ctx.history),
      options(ctx.options),
      preferences(ctx.preferences),
      project_workflow(ctx.project_workflow),
      status(ctx.status),
      view(ctx.view),
      window(ctx.window) {}

void EditorSession::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

namespace detail_editor_session {
constexpr int kVirtualKeyAlt = 0x12;
}

int EditorSession::nativeMoveActorSimple(core::ScriptCallContext& context) {
    return scriptMoveActorSimple(ctx_->document.world_, ctx_->document.axisMode(), context);
}
int EditorSession::nativeApplyImpulse(core::ScriptCallContext& context) {
    return scriptApplyImpulse(ctx_->document.world_, ctx_->document.axisMode(), context);
}

int EditorSession::nativeApplyImpulseWithDirection(core::ScriptCallContext& context) {
    return scriptApplyImpulseWithDirection(ctx_->document.world_, ctx_->document.axisMode(), context);
}

int EditorSession::nativeSetMainViewportCamera(core::ScriptCallContext& context) {
    int target = main_viewport_camera_actor_id_;
    const int result = scriptSetMainViewportCamera(ctx_->document.world_, context, &target);
    if (result != 0) return result;
    main_viewport_camera_actor_id_ = target;
    if (run_mode_ == RunMode::Test) {
        if (target != 0) {
            if (!test_camera_override_active_) {
                test_camera_saved_ = ctx_->view.camera_;
                test_camera_override_active_ = true;
            }
            syncTestViewCamera();
        } else if (test_camera_override_active_) {
            ctx_->view.camera_ = test_camera_saved_;
            test_camera_override_active_ = false;
        }
    } else if (run_mode_ == RunMode::Play) {
        syncPlayCameraFromWorld();
    }
    return 0;
}

int EditorSession::nativeExpandMap(core::ScriptCallContext& context) {
    return scriptExpandMap(ctx_->document.world_, context);
}

int EditorSession::nativeRemoveMapTile(core::ScriptCallContext& context) {
    return scriptRemoveMapTile(ctx_->document.world_, context);
}

int EditorSession::startPlaySession() {
    if (run_mode_ != RunMode::None) endRunSession();
    player_controller_.reset();
    main_viewport_camera_actor_id_ = 0;
    test_camera_override_active_ = false;
    play_mouse_captured_ = false;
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
    play_window_.activate();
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
    ctx_->status.setStatusTransient(pick("游玩中：按 Alt+X 退出", "Playing: press Alt+X to exit"), 5.0f);
    ctx_->document.world_.setPaused(false);
    core::SoundSystem::instance().setAssetRoot(ctx_->document.world_.asset_root);
    core::SoundSystem::instance().setEnabled(true);
    syncPlayCameraFromWorld();
    core::SoundSystem::instance().setListener(play_camera_.position(), play_camera_.right());
    startSessionMapScript();
    syncPlayCameraFromWorld();
    core::SoundSystem::instance().setListener(play_camera_.position(), play_camera_.right());
    startAutoPlaySounds();
    return 0;
}

int EditorSession::startTestSession() {
    if (run_mode_ != RunMode::None) endRunSession();
    clearScreenLogs();
    session_snapshot_ = ctx_->document.world_.saveSceneToString();
    run_mode_ = RunMode::Test;
    session_paused_ = false;
    main_viewport_camera_actor_id_ = 0;
    test_camera_override_active_ = false;
    ctx_->document.world_.setPaused(false);
    core::SoundSystem::instance().setAssetRoot(ctx_->document.world_.asset_root);
    core::SoundSystem::instance().setEnabled(true);
    core::SoundSystem::instance().setListener(ctx_->view.camera_.position(), ctx_->view.camera_.right());
    startSessionMapScript();
    startAutoPlaySounds();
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
        if (play_mouse_captured_) {
            play_window_.setMouseCaptured(false);
            play_mouse_captured_ = false;
        }
        play_ui_.setGpuRenderer(nullptr);
        play_window_.setUiOverlay(nullptr);
        play_ui_renderer_.shutdown();
        play_render_result_ = {};
        play_window_.destroy();
    }
    player_controller_.reset();
    if (previous_mode == RunMode::Test && test_camera_override_active_) {
        ctx_->view.camera_ = test_camera_saved_;
        test_camera_override_active_ = false;
    }
    main_viewport_camera_actor_id_ = 0;
    restoreSessionSnapshot();
    core::SoundSystem::instance().setEnabled(false);
    ctx_->document.world_.setPaused(false);
    run_mode_ = RunMode::None;
    session_paused_ = false;
    session_snapshot_.clear();
    clearScreenLogs();
    LOG_FILE_INFO("run session ended");
}

bool EditorSession::updatePlayWindow() {
    if (run_mode_ != RunMode::Play) return false;
    if (!play_window_.pump(&play_input_, true)) {
        endRunSession();
        return false;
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
    const bool foreground = play_window_.isForeground();
    if (foreground != play_mouse_captured_) {
        play_window_.setMouseCaptured(foreground);
        play_mouse_captured_ = foreground;
        if (foreground) {
            play_input_.mouse.delta_x = 0;
            play_input_.mouse.delta_y = 0;
        }
    }
    if (play_input_.key_pressed[0x1B] ||
        ((play_input_.alt || play_input_.key_down[detail_editor_session::kVirtualKeyAlt]) &&
         play_input_.key_pressed['X'])) {
        endRunSession();
        return false;
    }
    if (!session_paused_ && foreground) {
        player_controller_.update(ctx_->document.world_, play_input_,
                                  std::clamp(play_input_.delta_time, 0.0f, 0.1f),
                                  ctx_->document.project_.playerBindings());
    }
    syncPlayCameraFromWorld();
    if (play_mouse_captured_) {
        play_window_.centerMouse();
        play_input_.mouse.x = pw / 2;
        play_input_.mouse.y = ph / 2;
    }
    return true;
}

void EditorSession::renderPlayWindow() {
    if (run_mode_ != RunMode::Play) return;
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

void EditorSession::startAutoPlaySounds() {
    core::SoundSystem& sound_system = core::SoundSystem::instance();
    size_t started = 0;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            const auto* sound = dynamic_cast<const core::SoundSourceComponent*>(component.get());
            if (sound && sound->autoPlay() && sound_system.play(*sound, sound->loop())) ++started;
        }
    }
    if (started > 0) LOG_FILE_INFO("auto-play sounds started: {}", started);
}

void EditorSession::syncPlayCameraFromWorld() {
    const core::CameraComponent* chosen = nullptr;
    const core::Actor* owner = nullptr;
    if (main_viewport_camera_actor_id_ != 0) {
        core::Actor* override_actor = ctx_->document.world_.findActor(main_viewport_camera_actor_id_);
        const core::CameraComponent* override_camera =
            override_actor ? override_actor->getComponent<core::CameraComponent>() : nullptr;
        if (override_camera) {
            chosen = override_camera;
            owner = override_actor;
        } else {
            main_viewport_camera_actor_id_ = 0;
        }
    }
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (chosen) break;
        if (!actor) continue;
        const core::CameraComponent* camera = actor->getComponent<core::CameraComponent>();
        if (!camera) continue;
        if (dynamic_cast<const core::PlayerActor*>(actor.get())) {
            chosen = camera;
            owner = actor.get();
            break;
        }
        if (!chosen) {
            chosen = camera;
            owner = actor.get();
        }
    }
    if (chosen && owner) chosen->applyTo(play_camera_, *owner);
}

void EditorSession::syncTestViewCamera() {
    if (run_mode_ != RunMode::Test || main_viewport_camera_actor_id_ == 0) return;
    core::Actor* actor = ctx_->document.world_.findActor(main_viewport_camera_actor_id_);
    const core::CameraComponent* camera =
        actor ? actor->getComponent<core::CameraComponent>() : nullptr;
    if (!camera) {
        main_viewport_camera_actor_id_ = 0;
        if (test_camera_override_active_) {
            ctx_->view.camera_ = test_camera_saved_;
            test_camera_override_active_ = false;
        }
        return;
    }
    camera->applyTo(ctx_->view.camera_, *actor);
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
    session_script_.interpreter().registerNative("setMainViewportCamera",
                                                 [this](core::ScriptCallContext& context) -> int {
                                                     return nativeSetMainViewportCamera(context);
                                                 });
    session_script_.interpreter().registerNative("createGroup", [this](core::ScriptCallContext& context) -> int {
        return scriptCreateGroup(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("getGroupName", [this](core::ScriptCallContext& context) -> int {
        return scriptGetGroupName(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("getGroupColor", [this](core::ScriptCallContext& context) -> int {
        return scriptGetGroupColor(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("setActorGroup", [this](core::ScriptCallContext& context) -> int {
        return scriptSetActorGroup(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("getActorGroup", [this](core::ScriptCallContext& context) -> int {
        return scriptGetActorGroup(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("setRegionGroup", [this](core::ScriptCallContext& context) -> int {
        return scriptSetRegionGroup(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("getRegionGroup", [this](core::ScriptCallContext& context) -> int {
        return scriptGetRegionGroup(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("expandMap", [this](core::ScriptCallContext& context) -> int {
        return nativeExpandMap(context);
    });
    session_script_.interpreter().registerNative("addTerrainTile", [this](core::ScriptCallContext& context) -> int {
        return nativeExpandMap(context);
    });
    session_script_.interpreter().registerNative("loadTerrainTile", [this](core::ScriptCallContext& context) -> int {
        return nativeExpandMap(context);
    });
    session_script_.interpreter().registerNative("removeMapTile", [this](core::ScriptCallContext& context) -> int {
        return nativeRemoveMapTile(context);
    });
    session_script_.interpreter().registerNative("removeTerrainTile", [this](core::ScriptCallContext& context) -> int {
        return nativeRemoveMapTile(context);
    });
    session_script_.interpreter().registerNative("deleteTerrainTile", [this](core::ScriptCallContext& context) -> int {
        return nativeRemoveMapTile(context);
    });
    session_script_.interpreter().registerNative("getMapSize", [this](core::ScriptCallContext& context) -> int {
        return scriptGetMapSize(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("getMapBounds", [this](core::ScriptCallContext& context) -> int {
        return scriptGetMapBounds(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("getMapTiles", [this](core::ScriptCallContext& context) -> int {
        return scriptGetMapTiles(ctx_->document.world_, context);
    });
    session_script_.interpreter().registerNative("getMapTileSize", [this](core::ScriptCallContext& context) -> int {
        return scriptGetMapTileSize(ctx_->document.world_, context);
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
    const char* exit_hint = pick("Alt+X 退出游玩", "Alt+X: Exit Play");
    const int hint_font = 12;
    const int hint_w = play_ui_.textWidth(exit_hint, hint_font) + 20;
    const int hint_h = 26;
    const int hint_x = std::max(12, pw - hint_w - 12);
    const int hint_y = 12;
    play_ui_.fill(hint_x, hint_y, hint_w, hint_h, theme::palette().canvas_badge_bg);
    play_ui_.text(hint_x + 10, hint_y + 4, exit_hint, theme::palette().text, hint_font);
    play_ui_.endFrame();
}
}  // namespace editor
}  // namespace cec
