#pragma once

namespace cec {
namespace core {
  class Ui;
  class Win32Window;
}
}

#include <optional>
#include <string>

#include "app/KeyBindings.h"
#include "render/GraphicsSettings.h"
#include "math/Math.h"

namespace cec {
namespace editor {
  class DockState;
  class EditorDocument;
  struct AppOptions;
  class EditorSession;
  class EditorStatus;
  class ToolState;
  struct EditorViewState;
  class IWorkbenchRuntime;

struct EditorContext;

// 编辑器偏好设置、图形设置、快捷键与语言主题偏好。
class EditorPreferences {
public:
    struct UserSettings {
        bool loaded = false;
        bool maximized = false;
        int window_width = 0;
        int window_height = 0;
        bool has_tool = false;
        int tool = 2;
        int object_category = 0;
        bool primitives_geometry_expanded = true;
        bool primitives_physics_expanded = true;
        bool primitives_audio_expanded = true;
        bool viewport_show_colliders = false;
        bool viewport_show_object_outlines = false;
        bool viewport_show_map_grid = true;
        bool viewport_show_audio_ranges = true;
        bool viewport_show_camera_angle_guides = true;
        bool viewport_show_mesh_wireframe = false;
        bool viewport_show_xray = false;
        bool has_lang = false;
        std::string lang = "zh";
        bool dock_object_browser = true;
        float material_editor_graph_ratio = 0.66f;
        bool overview_expanded = true;
        bool dock_terrain = true;
        bool dock_region = true;
        bool dock_object = true;
        bool dock_material_browser = true;
        int left_panel_width = 272;
        bool right_panel_collapsed = false;
        std::string theme_id = "dark";
        std::string last_project;
        std::string last_import_dir;
        float camera_speed = 1.0f;
        float class_editor_camera_speed = 1.0f;
        float screen_log_lifetime = 3.0f;
        core::Vec3 screen_log_colors[4] = {
            core::Vec3(146.0f / 255.0f, 166.0f / 255.0f, 190.0f / 255.0f),
            core::Vec3(112.0f / 255.0f, 214.0f / 255.0f, 255.0f / 255.0f),
            core::Vec3(255.0f / 255.0f, 204.0f / 255.0f, 102.0f / 255.0f),
            core::Vec3(255.0f / 255.0f, 104.0f / 255.0f, 104.0f / 255.0f),
        };
    };

    UserSettings settings_;
    core::GraphicsSettings graphics_;
    ShortcutBindings shortcuts_;
    bool window_maximized_ = false;
    int window_normal_width_ = 1440;
    int window_normal_height_ = 860;

    void bindContext(EditorContext& ctx);
    core::GraphicsSettings effectiveGraphics() const;
    void setAntialiasEnabled(bool enabled);
    void setViewportShowColliders(bool visible);
    void setViewportShowObjectOutlines(bool visible);
    void setViewportShowMapGrid(bool visible);
    void setViewportShowAudioRanges(bool visible);
    void setViewportShowCameraAngleGuides(bool visible);
    void setViewportShowMeshWireframe(bool visible);
    void setViewportShowXray(bool enabled);
    void loadSettings();
    void saveSettings() const;
    void applyLanguage();

private:
    struct Context {
        DockState& dock;
        EditorDocument& document;
        AppOptions& options;
        EditorSession& session;
        EditorStatus& status;
        ToolState& tool;
        core::Ui& ui;
        EditorViewState& view;
        core::Win32Window& window;
        IWorkbenchRuntime& workbench_runtime;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec
