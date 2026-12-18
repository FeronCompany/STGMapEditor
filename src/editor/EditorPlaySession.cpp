#include "app/EditorApp.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <string>

#include "diagnostics/Log.h"

namespace cec {
namespace editor {

namespace detail_editorsession {

bool parseCoordinate(const std::string& text, core::Vec3* out_coordinate) {
    std::string normalized = text;
    for (char& c : normalized) {
        if (c == ',' || c == ';') c = ' ';
    }
    std::istringstream in(normalized);
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    if (!(in >> x >> y >> z)) return false;
    std::string extra;
    if (in >> extra) return false;
    *out_coordinate = core::Vec3(x, y, z);
    return true;
}

}  // namespace detail_editorsession
using namespace detail_editorsession;

int EditorApp::nativeMoveActorSimple(core::ScriptCallContext& context) {
    const std::vector<core::ScriptValue>& args = context.arguments;
    if (args.size() < 3) return context.fail("MoveActorSimple expects at least 3 arguments");
    const size_t prefix_count = args.size() - 2;
    if (!args[args.size() - 2].isNumber()) return context.fail("MoveActorSimple speed must be a number");
    const float speed = static_cast<float>(args[args.size() - 2].asDouble());
    if (!std::isfinite(speed) || speed < 0.0f) return context.fail("MoveActorSimple speed must be >= 0");
    const bool stop_on_obstacle = args[args.size() - 1].asBool();

    auto findActorBySelector = [this](const core::ScriptValue& selector) -> core::Actor* {
        if (selector.isString()) {
            for (const std::shared_ptr<core::Actor>& actor : world_.actors()) {
                if (actor && actor->name() == selector.asString()) return actor.get();
            }
            return nullptr;
        }
        if (selector.isNumber()) return world_.findActor(static_cast<int>(selector.asInt()));
        return nullptr;
    };
    auto defaultActor = [this]() -> core::Actor* {
        if (selected_object_id_ != 0) {
            core::Actor* selected = world_.findActor(selected_object_id_);
            if (selected) return selected;
        }
        for (const std::shared_ptr<core::Actor>& actor : world_.actors()) {
            if (actor) return actor.get();
        }
        return nullptr;
    };

    core::Vec3 target;
    core::Actor* actor = nullptr;
    if (prefix_count == 1) {
        if (!args[0].isString() || !parseCoordinate(args[0].asString(), &target)) {
            return context.fail("MoveActorSimple target coordinate must be a 'x,y,z' string");
        }
        actor = defaultActor();
    } else if (prefix_count == 2) {
        actor = findActorBySelector(args[0]);
        if (!actor) return context.fail("MoveActorSimple actor not found");
        if (!args[1].isString() || !parseCoordinate(args[1].asString(), &target)) {
            return context.fail("MoveActorSimple target coordinate must be a 'x,y,z' string");
        }
    } else if (prefix_count == 3) {
        if (!args[0].isNumber() || !args[1].isNumber() || !args[2].isNumber()) {
            return context.fail("MoveActorSimple coordinate components must be numbers");
        }
        target = core::Vec3(static_cast<float>(args[0].asDouble()), static_cast<float>(args[1].asDouble()),
                            static_cast<float>(args[2].asDouble()));
        actor = defaultActor();
    } else if (prefix_count == 4) {
        actor = findActorBySelector(args[0]);
        if (!actor) return context.fail("MoveActorSimple actor not found");
        if (!args[1].isNumber() || !args[2].isNumber() || !args[3].isNumber()) {
            return context.fail("MoveActorSimple coordinate components must be numbers");
        }
        target = core::Vec3(static_cast<float>(args[1].asDouble()), static_cast<float>(args[2].asDouble()),
                            static_cast<float>(args[3].asDouble()));
    } else {
        return context.fail("MoveActorSimple argument count is invalid");
    }
    if (!actor) return context.fail("MoveActorSimple has no actor to move");
    if (world_.moveActorSimple(actor->id(), target, speed, stop_on_obstacle) != 0) {
        return context.fail("MoveActorSimple failed to start movement");
    }
    context.result = core::ScriptValue(true);
    return 0;
}

int EditorApp::startPlaySession() {
    if (run_mode_ != RunMode::None) endRunSession();
    std::string title = tr(Str::AppTitle);
    if (!project_.maps().empty()) {
        const int active = std::max(
            0, std::min(project_.activeMap(), static_cast<int>(project_.maps().size()) - 1));
        title += " - " + project_.maps()[static_cast<size_t>(active)].name;
    }
    const int width = 1280;
    const int height = 720;
    play_window_.destroy();
    play_input_ = core::InputState();
    if (play_window_.init(title.c_str(), width, height, window_.d3dDevice()) != 0) {
        LOG_FILE_ERROR("failed to create play window");
        return -1;
    }
    // 主窗口负责等待垂直同步，预览不能再阻塞同一帧。
    play_window_.setVSync(false);
    if (!options_.ui_gdi && play_window_.backbufferView() &&
        play_ui_renderer_.init(play_window_.d3dDevice(), play_window_.d3dContext())) {
        play_ui_.setGpuRenderer(&play_ui_renderer_);
        play_window_.setUiOverlay(&play_ui_renderer_);
    }
    play_camera_ = camera_;
    play_camera_.setViewport(width, height);
    play_frame_.resize(std::max(1, width), std::max(1, height));
    screen_logs_.clear();
    session_snapshot_ = world_.saveSceneToString();
    run_mode_ = RunMode::Play;
    session_paused_ = false;
    world_.setPaused(false);
    startSessionMapScript();
    return 0;
}

int EditorApp::startTestSession() {
    if (run_mode_ != RunMode::None) endRunSession();
    screen_logs_.clear();
    session_snapshot_ = world_.saveSceneToString();
    run_mode_ = RunMode::Test;
    session_paused_ = false;
    world_.setPaused(false);
    startSessionMapScript();
    return 0;
}

void EditorApp::togglePauseSession() {
    if (run_mode_ == RunMode::None) return;
    session_paused_ = !session_paused_;
    world_.setPaused(session_paused_);
    session_script_.setPaused(session_paused_);
    LOG_FILE_INFO("run session {} ({})", session_paused_ ? "paused" : "resumed",
                  run_mode_ == RunMode::Play ? "play" : "test");
}

void EditorApp::endRunSession() {
    if (run_mode_ == RunMode::None) return;
    const RunMode previous_mode = run_mode_;
    session_script_.setPaused(false);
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
    world_.setPaused(false);
    run_mode_ = RunMode::None;
    session_paused_ = false;
    session_snapshot_.clear();
    screen_logs_.clear();
    LOG_FILE_INFO("run session ended");
}

void EditorApp::updatePlayWindow() {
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

void EditorApp::updateScreenLogs(float dt) {
    if (screen_logs_.empty() || dt <= 0.0f) return;
    for (ScreenLogEntry& entry : screen_logs_) entry.remaining -= dt;
    screen_logs_.erase(
        std::remove_if(screen_logs_.begin(), screen_logs_.end(),
                       [](const ScreenLogEntry& entry) { return entry.remaining <= 0.0f; }),
        screen_logs_.end());
}

core::Rgba EditorApp::screenLogColor(core::LogLevel level) const {
    const int index = std::clamp(static_cast<int>(level), 0, 3);
    return core::toRgba(screen_log_colors_[index]);
}

void EditorApp::resetDebugSettings() {
    render_mode_ = 0;
    effect_view_ = 0;
    show_render_stats_ = false;
    screen_log_lifetime_ = 3.0f;
    screen_log_colors_[0] = core::Vec3(146.0f / 255.0f, 166.0f / 255.0f, 190.0f / 255.0f);
    screen_log_colors_[1] = core::Vec3(112.0f / 255.0f, 214.0f / 255.0f, 255.0f / 255.0f);
    screen_log_colors_[2] = core::Vec3(255.0f / 255.0f, 204.0f / 255.0f, 102.0f / 255.0f);
    screen_log_colors_[3] = core::Vec3(255.0f / 255.0f, 104.0f / 255.0f, 104.0f / 255.0f);
}

void EditorApp::startSessionMapScript() {
    if (project_path_.empty() || project_.maps().empty()) return;
    const int index = std::max(
        0, std::min(project_.activeMap(), static_cast<int>(project_.maps().size()) - 1));
    const std::string map_file = project_.maps()[static_cast<size_t>(index)].resource_path;
    if (map_file.empty()) return;
    const std::filesystem::path script_dir = std::filesystem::u8path(project_path_).parent_path() / "script";
    if (session_script_.setScriptDirectory(script_dir.u8string()) != 0) {
        LOG_FILE_ERROR("map script setup failed: {}", session_script_.lastError());
        return;
    }
    if (session_script_.startMap(map_file) != 0) {
        LOG_FILE_ERROR("map script failed: {}", session_script_.lastError());
    }
}

void EditorApp::restoreSessionSnapshot() {
    if (session_snapshot_.empty()) return;
    if (world_.loadSceneFromString(session_snapshot_) != 0) {
        LOG_FILE_ERROR("failed to restore map snapshot");
        return;
    }
    const EditorCamera saved_camera = camera_;
    resetAfterWorldLoaded();
    camera_ = saved_camera;
}

}  // namespace editor
}  // namespace cec
