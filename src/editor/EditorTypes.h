#pragma once

#include <string>

#include "i18n/I18n.h"

namespace cec {
namespace editor {

struct EditorRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

enum class ToolMode { Terrain = 0, Region, Object };
enum class ObjectCategory { Basic = 0, Light, Custom };
enum class WorkbenchKind {
    Main = 0,
    ClassEditor,
    MaterialEditor,
    TextureEditor,
    AudioEditor,
    EverythingEditor,
    StaticMeshEditor
};
enum class ModalKind { None, Confirm, Error, Project, Settings, About, CreateClass, TextureImport, AssetImport, AudioPlayer };
enum class ProjectDialogMode { None, Save, Load };

struct AppOptions {
    std::string screenshot_path;
    int width = 1440;
    int height = 860;
    int seed = 20261213;
    int tool = 2;
    bool tool_explicit = false;
    bool width_explicit = false;
    bool height_explicit = false;
    Lang lang = "zh";
    bool lang_explicit = false;
    float bench_seconds = 0.0f;
    int antialias = -1;
    float target_fps = -1.0f;
    bool ui_gdi = false;
    float camera_distance = 0.0f;
    float camera_target[3] = {0.0f, 0.0f, 0.0f};
    bool camera_target_set = false;
    float camera_pitch = -1.0f;
    bool hidden = false;
    bool class_editor = false;
    bool material_editor = false;
    bool everything_editor = false;
    bool vegetation_browser = false;
    bool create_class_dialog = false;
    std::string project_path;
    bool packaged = false;
    int object_category = -1;
};

struct FrameStats {
    float fps_ = 0.0f;
    float fps_accum_ = 0.0f;
    int fps_frames_ = 0;
    float last_frame_ms_ = 0.0f;
};

inline const char* toolLabel(ToolMode tool) {
    switch (tool) {
        case ToolMode::Terrain: return tr(Str::ToolTerrain);
        case ToolMode::Region: return tr(Str::ToolRegion);
        case ToolMode::Object: return tr(Str::ToolObject);
    }
    return "?";
}

}  // namespace editor
}  // namespace cec
