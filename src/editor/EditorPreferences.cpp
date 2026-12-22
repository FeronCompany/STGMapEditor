#include "editor/EditorPreferences.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/ToolState.h"
#include "editor/DockState.h"
#include "editor/EditorViewState.h"
#include "editor/EditorSession.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <system_error>

#include "diagnostics/Log.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_editorsettings {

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

std::filesystem::path documentsDirectory() { return documentsRoot() / "PDCreator"; }

std::filesystem::path settingsFilePath() { return documentsDirectory() / "stg_editor_settings.txt"; }

std::filesystem::path legacySettingsFilePath() {
    return documentsRoot() / "STGMapEditor" / "stg_editor_settings.txt";
}

std::string trimSpaces(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

bool parseColorValue(const std::string& text, core::Vec3* out_color) {
    std::istringstream in(text);
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    if (!(in >> r >> g >> b)) return false;
    *out_color = core::Vec3(std::clamp(r, 0.0f, 1.0f), std::clamp(g, 0.0f, 1.0f), std::clamp(b, 0.0f, 1.0f));
    return true;
}

}  // namespace detail_editorsettings
using namespace detail_editorsettings;

core::GraphicsSettings EditorPreferences::effectiveGraphics() const {
    auto value = graphics_;
    if (ctx_->options.antialias == 0) value.aa = core::AntiAliasing::Off;
    else if (ctx_->options.antialias > 0 && value.aa == core::AntiAliasing::Off) value.aa = core::AntiAliasing::Msaa4;
    if (ctx_->options.target_fps >= 0.0f) value.fps_limit = static_cast<int>(std::min(360.0f, ctx_->options.target_fps));
    if (ctx_->options.bench_seconds > 0.0f) {
        value.vsync = false;
        value.fps_limit = 0;
    }
    value.normalize();
    return value;
}

void EditorPreferences::setAntialiasEnabled(bool enabled) {
    ctx_->options.antialias = -1;
    if (!enabled) graphics_.aa = core::AntiAliasing::Off;
    else if (graphics_.aa == core::AntiAliasing::Off) graphics_.aa = core::AntiAliasing::Msaa4;
    saveSettings();
}

void EditorPreferences::loadSettings() {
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
        if (key.rfind("graphics.", 0) == 0) {
            graphics_.readOption(key, val);
        } else if (key == "maximized") {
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
        } else if (key == "primitives_geometry_expanded") {
            s.primitives_geometry_expanded = (val == "1");
        } else if (key == "primitives_physics_expanded") {
            s.primitives_physics_expanded = (val == "1");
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
        } else if (key == "show_colliders") {
            s.show_colliders = (val == "1");
        } else if (key == "show_object_outlines") {
            s.show_object_outlines = (val == "1");
        } else if (key == "param_panel_open") {
            s.param_panel_open = (val == "1");
        } else if (key == "material_editor_graph_ratio") {
            s.material_editor_graph_ratio = static_cast<float>(std::clamp(std::atof(val.c_str()), 0.50, 0.80));
        } else if (key == "overview_expanded") {
            s.overview_expanded = (val == "1");
        } else if (key == "dock_terrain") {
            s.dock_terrain = (val == "1");
        } else if (key == "dock_region") {
            s.dock_region = (val == "1");
        } else if (key == "dock_object") {
            s.dock_object = (val == "1");
        } else if (key == "dock_material_browser") {
            s.dock_material_browser = (val == "1");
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
        } else if (key == "camera_x") {
            s.camera_x = std::strtof(val.c_str(), nullptr);
            s.has_camera = true;
        } else if (key == "camera_y") {
            s.camera_y = std::strtof(val.c_str(), nullptr);
            s.has_camera = true;
        } else if (key == "camera_z") {
            s.camera_z = std::strtof(val.c_str(), nullptr);
            s.has_camera = true;
        } else if (key == "camera_distance") {
            s.camera_distance = std::strtof(val.c_str(), nullptr);
            s.has_camera = true;
        } else if (key == "camera_yaw") {
            s.camera_yaw = std::strtof(val.c_str(), nullptr);
            s.has_camera = true;
        } else if (key == "camera_pitch") {
            s.camera_pitch = std::strtof(val.c_str(), nullptr);
            s.has_camera = true;
        } else if (key == "camera_speed") {
            s.camera_speed = std::strtof(val.c_str(), nullptr);
        } else if (key == "class_editor_camera_speed") {
            s.class_editor_camera_speed = std::strtof(val.c_str(), nullptr);
        } else if (key == "screen_log_lifetime") {
            s.screen_log_lifetime = std::strtof(val.c_str(), nullptr);
        } else if (key == "screen_log_color_debug") {
            parseColorValue(val, &s.screen_log_colors[0]);
        } else if (key == "screen_log_color_info") {
            parseColorValue(val, &s.screen_log_colors[1]);
        } else if (key == "screen_log_color_warn") {
            parseColorValue(val, &s.screen_log_colors[2]);
        } else if (key == "screen_log_color_error") {
            parseColorValue(val, &s.screen_log_colors[3]);
        } else if (key.rfind("shortcut.", 0) == 0) {
            ShortcutAction action;
            if (ShortcutBindings::fromId(key.substr(9), &action)) {
                KeyChord chord;
                if (KeyChord::parse(val, &chord)) shortcuts_.set(action, chord);
            }
        }
    }
    s.loaded = true;
    settings_ = s;
}

void EditorPreferences::saveSettings() const {
    const std::filesystem::path path = settingsFilePath();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    if (!out.is_open()) {
        LOG_FILE_WARN("cannot write editor preferences: {}", path.u8string());
        return;
    }
    out << graphics_.serialize();
    out << "maximized " << (window_maximized_ ? 1 : 0) << "\n";
    out << "window_width " << window_normal_width_ << "\n";
    out << "window_height " << window_normal_height_ << "\n";
    out << "tool " << static_cast<int>(ctx_->tool.tool_) << "\n";
    out << "object_category " << static_cast<int>(ctx_->tool.object_category_) << "\n";
    out << "primitives_geometry_expanded " << (settings_.primitives_geometry_expanded ? 1 : 0) << "\n";
    out << "primitives_physics_expanded " << (settings_.primitives_physics_expanded ? 1 : 0) << "\n";
    out << "lang " << std::quoted(languageCode(language())) << "\n";
    out << "show_regions " << (ctx_->view.show_regions_ ? 1 : 0) << "\n";
    out << "show_contours " << (ctx_->view.show_contours_ ? 1 : 0) << "\n";
    out << "show_light_gizmos " << (ctx_->view.show_light_gizmos_ ? 1 : 0) << "\n";
    out << "show_colliders " << (ctx_->view.show_colliders_ ? 1 : 0) << "\n";
    out << "show_object_outlines " << (ctx_->view.show_object_outlines_ ? 1 : 0) << "\n";
    out << "param_panel_open " << (ctx_->dock.dock_open_[3] ? 1 : 0) << "\n";
    out << "material_editor_graph_ratio " << settings_.material_editor_graph_ratio << "\n";
    out << "overview_expanded " << (settings_.overview_expanded ? 1 : 0) << "\n";
    out << "dock_terrain " << (ctx_->dock.dock_open_[static_cast<int>(ToolMode::Terrain)] ? 1 : 0) << "\n";
    out << "dock_region " << (ctx_->dock.dock_open_[static_cast<int>(ToolMode::Region)] ? 1 : 0) << "\n";
    out << "dock_object " << (ctx_->dock.dock_open_[static_cast<int>(ToolMode::Object)] ? 1 : 0) << "\n";
    out << "dock_material_browser " << (ctx_->dock.dock_open_[4] ? 1 : 0) << "\n";
    out << "left_panel_width " << ctx_->dock.left_panel_width_ << "\n";
    out << "right_panel_collapsed " << (ctx_->dock.right_panel_collapsed_ ? 1 : 0) << "\n";
    out << "theme " << theme::id(theme::currentIndex()) << "\n";
    out << "last_project " << std::quoted(ctx_->document.project_path_) << "\n";
    std::string active_map_name;
    if (!ctx_->document.project_.maps().empty()) {
        int active = ctx_->document.project_.activeMap();
        if (active < 0) active = 0;
        if (active >= static_cast<int>(ctx_->document.project_.maps().size())) active = static_cast<int>(ctx_->document.project_.maps().size()) - 1;
        active_map_name = ctx_->document.project_.maps()[static_cast<size_t>(active)].name;
    }
    out << "last_map " << std::quoted(active_map_name) << "\n";
    out << std::setprecision(9);
    out << "camera_x " << ctx_->view.camera_.target.x << "\n";
    out << "camera_y " << ctx_->view.camera_.target.y << "\n";
    out << "camera_z " << ctx_->view.camera_.target.z << "\n";
    out << "camera_distance " << ctx_->view.camera_.distance << "\n";
    out << "camera_yaw " << ctx_->view.camera_.yaw << "\n";
    out << "camera_pitch " << ctx_->view.camera_.pitch << "\n";
    out << "camera_speed " << ctx_->view.camera_move_speed_ << "\n";
    out << "class_editor_camera_speed " << ctx_->workbench_runtime.classEditorCameraSpeed() << "\n";
    out << "screen_log_lifetime " << ctx_->session.screen_log_lifetime_ << "\n";
    const char* color_keys[4] = {"screen_log_color_debug", "screen_log_color_info", "screen_log_color_warn",
                                 "screen_log_color_error"};
    for (int i = 0; i < 4; ++i) {
        out << color_keys[i] << ' ' << ctx_->session.screen_log_colors_[i].x << ' ' << ctx_->session.screen_log_colors_[i].y << ' '
            << ctx_->session.screen_log_colors_[i].z << "\n";
    }
    for (int i = 0; i < static_cast<int>(ShortcutAction::Count); ++i) {
        const ShortcutAction action = static_cast<ShortcutAction>(i);
        out << "shortcut." << ShortcutBindings::id(action) << " " << shortcuts_.get(action).toString() << "\n";
    }
    out.flush();
    if (out.good()) LOG_FILE_INFO("editor preferences saved to {}", path.u8string());
}

void EditorPreferences::applyLanguage() {
    ctx_->window.setTitle(tr(Str::AppTitle));
    ctx_->status.status_ = tr(Str::StatusReady);
    ctx_->ui.setColorPickerRandomLabel(pick("随机取色", "Random color"));
    LOG_FILE_INFO("language switched to {}", languageCode(language()));
}

}  // namespace editor
}  // namespace cec