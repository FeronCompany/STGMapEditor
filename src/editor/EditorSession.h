#pragma once

namespace cec {
namespace core {
  struct InputState;
  class Win32Window;
  struct FrameBuffer;
  class Rasterizer;
  class Ui;
}
}

#include <optional>
#include <memory>
#include <string>
#include <vector>

#include "concurrency/Timer.h"
#include "editor/EditorCamera.h"
#include "editor/PlayerController.h"
#include "platform/Window.h"
#include "render/Rasterizer.h"
#include "render/SceneRenderer.h"
#include "script/MapScript.h"
#include "scene/World.h"
#include "ui/Ui.h"
#include "ui/UiRenderer.h"

namespace cec {
namespace editor {
  class EditorDocument;
  class MaterialService;
  class EditorHistory;
  struct AppOptions;
  class EditorPreferences;
  class ProjectWorkflow;
  class EditorStatus;
  struct EditorViewState;

struct EditorContext;

enum class RunMode { None = 0, Test, Play };

// 编辑器运行会话：测试/播放状态、会话脚本、屏幕日志与独立播放窗口。
class EditorSession {
public:
    struct ScreenLogEntry {
        core::LogLevel level = core::LogLevel::Info;
        std::string text;
        core::TimerId timer_id = 0;
    };
    struct SessionScriptActor {
        core::Actor* actor = nullptr;
        core::ScriptValue instance;
    };

    RunMode run_mode_ = RunMode::None;
    bool session_paused_ = false;
    core::MapScript session_script_;
    std::vector<SessionScriptActor> session_script_actors_;
    std::string session_snapshot_;
    std::vector<ScreenLogEntry> screen_logs_;
    float screen_log_lifetime_ = 3.0f;
    core::Vec3 screen_log_colors_[4] = {
        core::Vec3(146.0f / 255.0f, 166.0f / 255.0f, 190.0f / 255.0f),
        core::Vec3(112.0f / 255.0f, 214.0f / 255.0f, 255.0f / 255.0f),
        core::Vec3(255.0f / 255.0f, 204.0f / 255.0f, 102.0f / 255.0f),
        core::Vec3(255.0f / 255.0f, 104.0f / 255.0f, 104.0f / 255.0f),
    };
    core::Win32Window play_window_;
    core::FrameBuffer play_frame_;
    core::Rasterizer play_rasterizer_;
    core::Ui play_ui_;
    core::UiRenderer play_ui_renderer_;
    core::InputState play_input_;
    EditorCamera play_camera_;
    core::SceneRenderResult play_render_result_;

    void bindContext(EditorContext& ctx);
    void setupScriptBindings();
    int nativeMoveActorSimple(core::ScriptCallContext& context);
    int nativeApplyImpulse(core::ScriptCallContext& context);
    int nativeApplyImpulseWithDirection(core::ScriptCallContext& context);
    int nativeSetMainViewportCamera(core::ScriptCallContext& context);
    int nativeExpandMap(core::ScriptCallContext& context);
    int nativeRemoveMapTile(core::ScriptCallContext& context);

    int startTestSession();
    int startPlaySession();
    void togglePauseSession();
    void endRunSession();
    bool updatePlayWindow();
    void renderPlayWindow();
    void clearScreenLogs();
    core::Rgba screenLogColor(core::LogLevel level) const;
    void resetDebugSettings();
    void bindSessionScriptActors();
    void callSessionActorHook(const char* hook_name);
    void startSessionMapScript();
    void startAutoPlaySounds();
    void syncPlayCameraFromWorld();
    void syncTestViewCamera();
    void restoreSessionSnapshot();
    void renderPlayScene();

private:
    struct Context {
        EditorDocument& document;
        MaterialService& materials;
        EditorHistory& history;
        AppOptions& options;
        EditorPreferences& preferences;
        ProjectWorkflow& project_workflow;
        EditorStatus& status;
        EditorViewState& view;
        core::Win32Window& window;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
    PlayerController player_controller_;
    bool play_mouse_captured_ = false;
    int main_viewport_camera_actor_id_ = 0;
    EditorCamera test_camera_saved_;
    bool test_camera_override_active_ = false;
};

}  // namespace editor
}  // namespace cec
