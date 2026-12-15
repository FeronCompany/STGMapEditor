#include "ui/Theme.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "cec/core/diagnostics/Log.h"
#include "i18n/I18n.h"

namespace cec {
namespace editor {

namespace detail_theme {

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string lowerAscii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool parseColor(const std::string& raw, Rgba* out_color) {
    std::string text = trimText(raw);
    if (!text.empty() && text[0] == '#') text.erase(0, 1);
    if (text.size() != 6 && text.size() != 8) return false;
    int values[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (size_t i = 0; i < text.size(); ++i) {
        values[i] = hexValue(text[i]);
        if (values[i] < 0) return false;
    }
    Rgba color;
    color.r = static_cast<unsigned char>(values[0] * 16 + values[1]);
    color.g = static_cast<unsigned char>(values[2] * 16 + values[3]);
    color.b = static_cast<unsigned char>(values[4] * 16 + values[5]);
    color.a = static_cast<unsigned char>(text.size() == 8 ? values[6] * 16 + values[7] : 255);
    if (out_color) *out_color = color;
    return true;
}

bool assignColor(ThemePalette& p, const std::string& key, const Rgba& c) {
    if (key == "panel_bg") p.panel_bg = c;
    else if (key == "panel_bg_soft") p.panel_bg_soft = c;
    else if (key == "panel_border") p.panel_border = c;
    else if (key == "bar_bg") p.bar_bg = c;
    else if (key == "text") p.text = c;
    else if (key == "text_dim") p.text_dim = c;
    else if (key == "text_faint") p.text_faint = c;
    else if (key == "text_bright") p.text_bright = c;
    else if (key == "text_on_active") p.text_on_active = c;
    else if (key == "accent") p.accent = c;
    else if (key == "accent_soft") p.accent_soft = c;
    else if (key == "accent_hover") p.accent_hover = c;
    else if (key == "accent_pressed") p.accent_pressed = c;
    else if (key == "button") p.button = c;
    else if (key == "button_hover") p.button_hover = c;
    else if (key == "button_pressed") p.button_pressed = c;
    else if (key == "button_border") p.button_border = c;
    else if (key == "button_active") p.button_active = c;
    else if (key == "button_active_border") p.button_active_border = c;
    else if (key == "tab_bg") p.tab_bg = c;
    else if (key == "tab_bg_active") p.tab_bg_active = c;
    else if (key == "tab_hover") p.tab_hover = c;
    else if (key == "tab_pressed") p.tab_pressed = c;
    else if (key == "tab_border") p.tab_border = c;
    else if (key == "tab_active_border") p.tab_active_border = c;
    else if (key == "list_hover_bg") p.list_hover_bg = c;
    else if (key == "input_bg") p.input_bg = c;
    else if (key == "input_bg_focus") p.input_bg_focus = c;
    else if (key == "input_border") p.input_border = c;
    else if (key == "caret") p.caret = c;
    else if (key == "track_bg") p.track_bg = c;
    else if (key == "knob") p.knob = c;
    else if (key == "knob_outline") p.knob_outline = c;
    else if (key == "check_off") p.check_off = c;
    else if (key == "check_border") p.check_border = c;
    else if (key == "check_mark") p.check_mark = c;
    else if (key == "arrow") p.arrow = c;
    else if (key == "popup_shadow") p.popup_shadow = c;
    else if (key == "popup_hover") p.popup_hover = c;
    else if (key == "swatch_border") p.swatch_border = c;
    else if (key == "palette_hover_outline") p.palette_hover_outline = c;
    else if (key == "palette_selected_outline") p.palette_selected_outline = c;
    else if (key == "marker_stroke") p.marker_stroke = c;
    else if (key == "light_marker_ring") p.light_marker_ring = c;
    else if (key == "canvas_badge_bg") p.canvas_badge_bg = c;
    else if (key == "canvas_badge_text") p.canvas_badge_text = c;
    else if (key == "canvas_text") p.canvas_text = c;
    else if (key == "light_handle_bg") p.light_handle_bg = c;
    else if (key == "light_handle_ring") p.light_handle_ring = c;
    else if (key == "light_handle_fill") p.light_handle_fill = c;
    else if (key == "axis_bg") p.axis_bg = c;
    else if (key == "axis_ring") p.axis_ring = c;
    else if (key == "warning") p.warning = c;
    else if (key == "modal_backdrop") p.modal_backdrop = c;
    else return false;
    return true;
}

ThemePalette makeFallbackPalette() {
    ThemePalette p{};
    p.panel_bg = rgba(20, 24, 30, 255);
    p.panel_bg_soft = rgba(28, 34, 42, 255);
    p.panel_border = rgba(64, 74, 88, 255);
    p.bar_bg = rgba(13, 16, 21, 244);
    p.text = rgba(222, 228, 236, 255);
    p.text_dim = rgba(140, 150, 164, 255);
    p.text_faint = rgba(100, 110, 124, 255);
    p.text_bright = rgba(240, 246, 255, 255);
    p.text_on_active = rgba(240, 246, 255, 255);
    p.accent = rgba(84, 164, 255, 255);
    p.accent_soft = rgba(84, 164, 255, 90);
    p.accent_hover = rgba(70, 124, 198, 255);
    p.accent_pressed = rgba(48, 92, 152, 255);
    p.button = rgba(40, 47, 57, 255);
    p.button_hover = rgba(56, 65, 78, 255);
    p.button_pressed = rgba(46, 54, 66, 255);
    p.button_border = rgba(58, 67, 80, 255);
    p.button_active = rgba(58, 106, 172, 255);
    p.button_active_border = rgba(120, 184, 255, 255);
    p.tab_bg = rgba(27, 33, 41, 255);
    p.tab_bg_active = rgba(38, 48, 62, 255);
    p.tab_hover = rgba(48, 62, 80, 255);
    p.tab_pressed = rgba(42, 76, 122, 255);
    p.tab_border = rgba(52, 61, 74, 255);
    p.tab_active_border = rgba(96, 132, 178, 255);
    p.list_hover_bg = rgba(32, 40, 52, 255);
    p.input_bg = rgba(32, 38, 48, 255);
    p.input_bg_focus = rgba(24, 32, 44, 255);
    p.input_border = rgba(58, 67, 80, 255);
    p.caret = rgba(226, 236, 248, 255);
    p.track_bg = rgba(52, 60, 72, 255);
    p.knob = rgba(226, 236, 248, 255);
    p.knob_outline = rgba(20, 26, 34, 255);
    p.check_off = rgba(48, 56, 68, 255);
    p.check_border = rgba(90, 100, 116, 255);
    p.check_mark = rgba(12, 18, 28, 255);
    p.arrow = rgba(180, 192, 208, 235);
    p.popup_shadow = rgba(0, 0, 0, 90);
    p.popup_hover = rgba(56, 65, 78, 255);
    p.swatch_border = rgba(18, 22, 28, 220);
    p.palette_hover_outline = rgba(255, 255, 255, 235);
    p.palette_selected_outline = rgba(255, 216, 120, 240);
    p.marker_stroke = rgba(10, 12, 16, 200);
    p.light_marker_ring = rgba(236, 224, 174, 220);
    p.canvas_badge_bg = rgba(10, 13, 18, 170);
    p.canvas_badge_text = rgba(216, 226, 240, 235);
    p.canvas_text = rgba(226, 234, 246, 220);
    p.light_handle_bg = rgba(15, 18, 24, 215);
    p.light_handle_ring = rgba(255, 255, 255, 240);
    p.light_handle_fill = rgba(255, 255, 255, 255);
    p.axis_bg = rgba(14, 18, 24, 190);
    p.axis_ring = rgba(74, 86, 104, 170);
    p.warning = rgba(240, 178, 74, 255);
    p.modal_backdrop = rgba(0, 0, 0, 150);
    return p;
}

bool loadThemeFile(const std::filesystem::path& path, ThemeInfo* out_theme) {
    std::ifstream in(path);
    if (!in.is_open()) return false;
    ThemeInfo info;
    info.id = path.stem().string();
    info.name_zh = info.id;
    info.name_en = info.id;
    info.palette = makeFallbackPalette();
    std::string line;
    int line_number = 0;
    while (std::getline(in, line)) {
        ++line_number;
        const std::string trimmed = trimText(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') continue;
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            LOG_FILE_WARN("theme {}:{}: invalid line", path.string(), line_number);
            continue;
        }
        const std::string key = lowerAscii(trimText(trimmed.substr(0, eq)));
        const std::string value = trimText(trimmed.substr(eq + 1));
        if (key == "id") {
            info.id = value;
        } else if (key == "name_zh") {
            info.name_zh = value;
        } else if (key == "name_en") {
            info.name_en = value;
        } else {
            Rgba color;
            if (!parseColor(value, &color)) {
                LOG_FILE_WARN("theme {}:{}: invalid color '{}' for '{}'", path.string(), line_number, value, key);
                continue;
            }
            if (!assignColor(info.palette, key, color)) {
                LOG_FILE_WARN("theme {}:{}: unknown key '{}'", path.string(), line_number, key);
            }
        }
    }
    if (info.id.empty()) return false;
    if (info.name_zh.empty()) info.name_zh = info.id;
    if (info.name_en.empty()) info.name_en = info.id;
    if (out_theme) *out_theme = info;
    return true;
}

std::filesystem::path executableDirectory() {
    wchar_t buffer[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return std::filesystem::path();
    return std::filesystem::path(std::wstring(buffer, len)).parent_path();
}

std::vector<std::filesystem::path> collectThemeFiles(const std::filesystem::path& dir) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return files;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file()) continue;
        const std::string ext = lowerAscii(entry.path().extension().string());
        if (ext == ".theme" || ext == ".ini") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::vector<ThemeInfo> g_themes;
int g_current_index = 0;
bool g_loaded = false;

ThemeInfo makeFallbackTheme() {
    ThemeInfo info;
    info.id = "dark";
    info.name_zh = "深色";
    info.name_en = "Dark";
    info.palette = makeFallbackPalette();
    return info;
}

void loadAllThemes() {
    std::string previous_id;
    if (!g_themes.empty() && g_current_index >= 0 && g_current_index < static_cast<int>(g_themes.size())) {
        previous_id = g_themes[static_cast<size_t>(g_current_index)].id;
    }

    std::vector<std::filesystem::path> files;
    std::filesystem::path used_dir;
    std::vector<std::filesystem::path> candidate_dirs;
    const std::filesystem::path exe_dir = executableDirectory();
    if (!exe_dir.empty()) candidate_dirs.push_back(exe_dir / "themes");
    std::error_code ec;
    const std::filesystem::path cwd = std::filesystem::current_path(ec);
    if (!ec) {
        const std::filesystem::path cwd_themes = cwd / "themes";
        if (candidate_dirs.empty() || cwd_themes != candidate_dirs.front()) candidate_dirs.push_back(cwd_themes);
    }
    for (const auto& dir : candidate_dirs) {
        files = collectThemeFiles(dir);
        if (!files.empty()) {
            used_dir = dir;
            break;
        }
    }

    g_themes.clear();
    for (const auto& file : files) {
        ThemeInfo info;
        if (loadThemeFile(file, &info)) g_themes.push_back(info);
        else LOG_FILE_WARN("theme: failed to load {}", file.string());
    }
    if (g_themes.empty()) {
        g_themes.push_back(makeFallbackTheme());
        LOG_FILE_WARN("theme: no theme configs found, using built-in fallback");
    }
    g_current_index = 0;
    if (!previous_id.empty()) {
        for (int i = 0; i < static_cast<int>(g_themes.size()); ++i) {
            if (g_themes[static_cast<size_t>(i)].id == previous_id) {
                g_current_index = i;
                break;
            }
        }
    }
    g_loaded = true;
    LOG_FILE_INFO("theme: loaded {} theme(s) from {}", g_themes.size(),
                  used_dir.empty() ? std::string("<fallback>") : used_dir.string());
}

void ensureLoaded() {
    if (!g_loaded) loadAllThemes();
}

}  // namespace detail_theme
using namespace detail_theme;

namespace theme {

void reload() { loadAllThemes(); }

int count() {
    ensureLoaded();
    return static_cast<int>(g_themes.size());
}

const ThemeInfo& info(int index) {
    ensureLoaded();
    if (index < 0 || index >= static_cast<int>(g_themes.size())) return g_themes[0];
    return g_themes[static_cast<size_t>(index)];
}

const char* id(int index) { return info(index).id.c_str(); }

const char* name(int index) {
    const ThemeInfo& t = info(index);
    return languageIsChinese() ? t.name_zh.c_str() : t.name_en.c_str();
}

int findById(const std::string& id) {
    ensureLoaded();
    for (int i = 0; i < static_cast<int>(g_themes.size()); ++i) {
        if (g_themes[static_cast<size_t>(i)].id == id) return i;
    }
    return -1;
}

int currentIndex() {
    ensureLoaded();
    return g_current_index;
}

void setIndex(int index) {
    ensureLoaded();
    if (index < 0 || index >= static_cast<int>(g_themes.size())) return;
    g_current_index = index;
}

const ThemePalette& palette() {
    ensureLoaded();
    if (g_current_index < 0 || g_current_index >= static_cast<int>(g_themes.size())) g_current_index = 0;
    return g_themes[static_cast<size_t>(g_current_index)].palette;
}

}  // namespace theme

}  // namespace editor
}  // namespace cec
