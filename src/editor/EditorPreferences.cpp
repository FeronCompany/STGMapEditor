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
#include <vector>

#include "diagnostics/Log.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

EditorPreferences::Context::Context(EditorContext& ctx)
    :       dock(ctx.dock),
      document(ctx.document),
      options(ctx.options),
      session(ctx.session),
      status(ctx.status),
      tool(ctx.tool),
      ui(ctx.ui),
      view(ctx.view),
      window(ctx.window),
      workbench_runtime(ctx.workbench_runtime) {}

void EditorPreferences::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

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

std::filesystem::path localPreferencesDirectory() {
    PWSTR folder = nullptr;
    std::filesystem::path base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &folder)) && folder) {
        const std::string utf8 = wideToUtf8(folder);
        CoTaskMemFree(folder);
        if (!utf8.empty()) base = std::filesystem::u8path(utf8);
    }
    if (base.empty()) {
        const char* local = std::getenv("LOCALAPPDATA");
        if (local && *local) base = std::filesystem::u8path(local);
    }
    if (base.empty()) return {};
    return base / "PDCreator";
}

std::filesystem::path executableDirectory() {
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) return {};
    buffer.resize(length);
    return std::filesystem::path(buffer).parent_path();
}

std::vector<std::filesystem::path> fallbackSettingsFilePaths() {
    std::vector<std::filesystem::path> paths;
    const std::filesystem::path local = localPreferencesDirectory();
    if (!local.empty()) paths.push_back(local / "stg_editor_settings.txt");
    const std::filesystem::path executable = executableDirectory();
    if (!executable.empty()) paths.push_back(executable / "stg_editor_settings.txt");
    return paths;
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

void EditorPreferences::setViewportShowColliders(bool visible) {
    ctx_->view.show_colliders_ = visible;
    settings_.viewport_show_colliders = visible;
    saveSettings();
}

void EditorPreferences::setViewportShowObjectOutlines(bool visible) {
    ctx_->view.show_object_outlines_ = visible;
    settings_.viewport_show_object_outlines = visible;
    saveSettings();
}

void EditorPreferences::setViewportShowMapGrid(bool visible) {
    ctx_->view.show_contours_ = visible;
    settings_.viewport_show_map_grid = visible;
    saveSettings();
}

void EditorPreferences::setViewportShowAudioRanges(bool visible) {
    ctx_->view.show_audio_ranges_ = visible;
    settings_.viewport_show_audio_ranges = visible;
    saveSettings();
}

void EditorPreferences::setViewportShowCameraAngleGuides(bool visible) {
    ctx_->view.show_camera_angle_guides_ = visible;
    settings_.viewport_show_camera_angle_guides = visible;
    saveSettings();
}

void EditorPreferences::setViewportShowMeshWireframe(bool visible) {
    ctx_->view.show_mesh_wireframe_ = visible;
    settings_.viewport_show_mesh_wireframe = visible;
    saveSettings();
}

void EditorPreferences::setViewportShowXray(bool enabled) {
    ctx_->view.show_xray_ = enabled;
    settings_.viewport_show_xray = enabled;
    saveSettings();
}

void EditorPreferences::loadSettings() {
    std::vector<std::filesystem::path> candidates{settingsFilePath(), legacySettingsFilePath()};
    for (const std::filesystem::path& fallback : fallbackSettingsFilePaths()) candidates.push_back(fallback);
    std::stable_sort(candidates.begin(), candidates.end(), [](const std::filesystem::path& left,
                                                             const std::filesystem::path& right) {
        std::error_code left_ec;
        std::error_code right_ec;
        const auto left_time = std::filesystem::last_write_time(left, left_ec);
        const auto right_time = std::filesystem::last_write_time(right, right_ec);
        if (left_ec != right_ec) return left_ec.value() == 0;
        if (left_ec) return false;
        return left_time > right_time;
    });
    std::ifstream in;
    std::filesystem::path loaded_path;
    for (const std::filesystem::path& candidate : candidates) {
        in.open(candidate);
        if (in.is_open()) {
            loaded_path = candidate;
            break;
        }
        in.clear();
    }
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
        } else if (key == "primitives_audio_expanded") {
            s.primitives_audio_expanded = (val == "1");
        } else if (key == "viewport_show_colliders") {
            s.viewport_show_colliders = (val == "1");
        } else if (key == "viewport_show_object_outlines") {
            s.viewport_show_object_outlines = (val == "1");
        } else if (key == "viewport_show_map_grid") {
            s.viewport_show_map_grid = (val == "1");
        } else if (key == "viewport_show_audio_ranges") {
            s.viewport_show_audio_ranges = (val == "1");
        } else if (key == "viewport_show_camera_angle_guides") {
            s.viewport_show_camera_angle_guides = (val == "1");
        } else if (key == "viewport_show_mesh_wireframe") {
            s.viewport_show_mesh_wireframe = (val == "1");
        } else if (key == "viewport_show_xray") {
            s.viewport_show_xray = (val == "1");
        } else if (key == "lang") {
            s.has_lang = true;
            if (val == "0") s.lang = "zh";
            else if (val == "1") s.lang = "en";
            else s.lang = val;
        } else if (key == "param_panel_open") {
            // 旧布局把页签 3 作为参数面板；新布局同一位置是对象浏览器，沿用开关状态。
            s.dock_object_browser = (val == "1");
        } else if (key == "dock_object_browser") {
            s.dock_object_browser = (val == "1");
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
        } else if (key == "last_import_dir") {
            s.last_import_dir = val;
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
    LOG_FILE_INFO("editor preferences loaded from {}", loaded_path.u8string());
}

void EditorPreferences::saveSettings() const {
    std::ostringstream out;
    out << graphics_.serialize();
    out << "maximized " << (window_maximized_ ? 1 : 0) << "\n";
    out << "window_width " << window_normal_width_ << "\n";
    out << "window_height " << window_normal_height_ << "\n";
    out << "tool " << static_cast<int>(ctx_->tool.tool_) << "\n";
    out << "object_category " << static_cast<int>(ctx_->tool.object_category_) << "\n";
    out << "primitives_geometry_expanded " << (settings_.primitives_geometry_expanded ? 1 : 0) << "\n";
    out << "primitives_physics_expanded " << (settings_.primitives_physics_expanded ? 1 : 0) << "\n";
    out << "primitives_audio_expanded " << (settings_.primitives_audio_expanded ? 1 : 0) << "\n";
    out << "viewport_show_colliders " << (ctx_->view.show_colliders_ ? 1 : 0) << "\n";
    out << "viewport_show_object_outlines " << (ctx_->view.show_object_outlines_ ? 1 : 0) << "\n";
    out << "viewport_show_map_grid " << (ctx_->view.show_contours_ ? 1 : 0) << "\n";
    out << "viewport_show_audio_ranges " << (ctx_->view.show_audio_ranges_ ? 1 : 0) << "\n";
    out << "viewport_show_camera_angle_guides " << (ctx_->view.show_camera_angle_guides_ ? 1 : 0) << "\n";
    out << "viewport_show_mesh_wireframe " << (ctx_->view.show_mesh_wireframe_ ? 1 : 0) << "\n";
    out << "viewport_show_xray " << (ctx_->view.show_xray_ ? 1 : 0) << "\n";
    out << "lang " << std::quoted(languageCode(language())) << "\n";
    out << "dock_object_browser " << (ctx_->dock.dock_open_[3] ? 1 : 0) << "\n";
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
    out << "last_import_dir " << std::quoted(settings_.last_import_dir) << "\n";
    out << std::setprecision(9);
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
    if (!out.good()) {
        LOG_FILE_WARN("cannot prepare editor preferences");
        return;
    }
    const std::filesystem::path primary = settingsFilePath();
    std::vector<std::filesystem::path> targets{primary};
    for (const std::filesystem::path& fallback : fallbackSettingsFilePaths()) targets.push_back(fallback);
    for (size_t i = 0; i < targets.size(); ++i) {
        const std::filesystem::path& path = targets[i];
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) continue;
        file << out.str();
        file.flush();
        if (!file.good()) continue;
        if (i == 0) {
            LOG_FILE_INFO("editor preferences saved to {}", path.u8string());
        } else {
            LOG_FILE_WARN("cannot write editor preferences {}; saved to fallback {}", primary.u8string(),
                          path.u8string());
        }
        return;
    }
    LOG_FILE_WARN("cannot write editor preferences: {}", primary.u8string());
}

void EditorPreferences::applyLanguage() {
    ctx_->window.setTitle(tr(Str::AppTitle));
    ctx_->status.status_ = tr(Str::StatusReady);
    ctx_->ui.setColorPickerRandomLabel(pick("随机取色", "Random color"));
    LOG_FILE_INFO("language switched to {}", languageCode(language()));
}

}  // namespace editor
}  // namespace cec
