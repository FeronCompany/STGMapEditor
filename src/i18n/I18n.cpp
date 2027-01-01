#include "i18n/I18n.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <vector>

#include "diagnostics/Log.h"
#include "scene/World.h"

namespace cec {
namespace editor {

namespace detail_i18n {

constexpr int kStrCount = static_cast<int>(Str::Count);
#include "LocaleKeys.inc"

struct LocaleInfo {
    std::string id;
    std::string name;
    int order = 999;
    std::vector<std::string> values;
};

std::vector<LocaleInfo> g_locales;
int g_current_index = 0;
int g_fallback_index = 0;
bool g_loaded = false;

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

std::string unescapeValue(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size()) {
            const char next = raw[i + 1];
            if (next == 'n') out.push_back('\n');
            else if (next == 't') out.push_back('\t');
            else if (next == 'r') out.push_back('\r');
            else if (next == '\\') out.push_back('\\');
            else if (next == '"') out.push_back('"');
            else out.push_back(next);
            ++i;
        } else {
            out.push_back(raw[i]);
        }
    }
    return out;
}

std::filesystem::path executableDirectory() {
    wchar_t buffer[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return std::filesystem::path();
    return std::filesystem::path(std::wstring(buffer, len)).parent_path();
}

std::vector<std::filesystem::path> collectLocaleFiles(const std::filesystem::path& dir) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return files;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        const std::string ext = lowerAscii(it->path().extension().string());
        if (ext == ".lang" || ext == ".ini") files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

bool loadLocaleFile(const std::filesystem::path& path, LocaleInfo* out) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    LocaleInfo info;
    info.values.assign(static_cast<size_t>(kStrCount), std::string());
    std::map<std::string, std::string> entries;
    std::string line;
    int line_number = 0;
    while (std::getline(in, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string trimmed = trimText(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') continue;
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            LOG_FILE_WARN("locale {}:{}: invalid line", path.string(), line_number);
            continue;
        }
        const std::string key = trimText(trimmed.substr(0, eq));
        const std::string value = unescapeValue(trimText(trimmed.substr(eq + 1)));
        if (key.empty()) continue;
        if (key == "id") info.id = lowerAscii(value);
        else if (key == "name") info.name = value;
        else if (key == "order") info.order = std::atoi(value.c_str());
        else entries[key] = value;
    }
    if (info.id.empty()) info.id = lowerAscii(path.stem().string());
    if (info.name.empty()) info.name = info.id;
    int missing = 0;
    for (int i = 0; i < kStrCount; ++i) {
        const auto it = entries.find(kStrKeys[i]);
        if (it != entries.end()) info.values[static_cast<size_t>(i)] = it->second;
        else ++missing;
    }
    if (missing > 0) {
        LOG_FILE_WARN("locale {}: {} missing key(s), fallback values will be used", info.id, missing);
    }
    if (out) *out = info;
    return true;
}

std::string primaryCode(const std::string& code) {
    const std::string lower = lowerAscii(code);
    const size_t sep = lower.find_first_of("-_");
    return sep == std::string::npos ? lower : lower.substr(0, sep);
}

int findLocaleByCode(const std::string& raw) {
    const std::string normalized = lowerAscii(trimText(raw));
    if (normalized.empty()) return -1;
    const std::string primary = primaryCode(normalized);
    for (int i = 0; i < static_cast<int>(g_locales.size()); ++i) {
        if (g_locales[static_cast<size_t>(i)].id == normalized) return i;
    }
    for (int i = 0; i < static_cast<int>(g_locales.size()); ++i) {
        if (primaryCode(g_locales[static_cast<size_t>(i)].id) == primary) return i;
    }
    return -1;
}

void loadAllLocales() {
    std::string previous_id;
    if (!g_locales.empty() && g_current_index >= 0 && g_current_index < static_cast<int>(g_locales.size())) {
        previous_id = g_locales[static_cast<size_t>(g_current_index)].id;
    }

    std::vector<std::filesystem::path> files;
    std::filesystem::path used_dir;
    std::vector<std::filesystem::path> candidate_dirs;
    const std::filesystem::path exe_dir = executableDirectory();
    if (!exe_dir.empty()) candidate_dirs.push_back(exe_dir / "locales");
    std::error_code ec;
    const std::filesystem::path cwd = std::filesystem::current_path(ec);
    if (!ec) {
        const std::filesystem::path cwd_locales = cwd / "locales";
        if (candidate_dirs.empty() || cwd_locales != candidate_dirs.front()) candidate_dirs.push_back(cwd_locales);
    }
    for (const auto& dir : candidate_dirs) {
        files = collectLocaleFiles(dir);
        if (!files.empty()) {
            used_dir = dir;
            break;
        }
    }

    g_locales.clear();
    for (const auto& file : files) {
        LocaleInfo info;
        if (!loadLocaleFile(file, &info)) {
            LOG_FILE_WARN("locale: failed to load {}", file.string());
            continue;
        }
        bool duplicate = false;
        for (const LocaleInfo& existing : g_locales) {
            if (existing.id == info.id) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            LOG_FILE_WARN("locale: duplicate language id '{}' ignored ({})", info.id, file.string());
            continue;
        }
        g_locales.push_back(info);
    }
    if (g_locales.empty()) {
        LocaleInfo fallback;
        fallback.id = "en";
        fallback.name = "English";
        fallback.values.assign(static_cast<size_t>(kStrCount), std::string());
        g_locales.push_back(fallback);
        LOG_FILE_WARN("locale: no language files found, using key names as fallback");
    }
    std::stable_sort(g_locales.begin(), g_locales.end(), [](const LocaleInfo& a, const LocaleInfo& b) {
        if (a.order != b.order) return a.order < b.order;
        return a.id < b.id;
    });

    g_fallback_index = findLocaleByCode("en");
    if (g_fallback_index < 0) g_fallback_index = 0;
    int current = findLocaleByCode(previous_id);
    if (current < 0) current = 0;
    g_current_index = current;
    g_loaded = true;
    LOG_FILE_INFO("locale: loaded {} language(s) from {}", g_locales.size(),
                  used_dir.empty() ? std::string("<fallback>") : used_dir.string());
}

void ensureLoaded() {
    if (!g_loaded) loadAllLocales();
}

const char* resolveText(int index) {
    if (index < 0 || index >= kStrCount) return "";
    if (g_current_index >= 0 && g_current_index < static_cast<int>(g_locales.size())) {
        const std::string& value = g_locales[static_cast<size_t>(g_current_index)].values[static_cast<size_t>(index)];
        if (!value.empty()) return value.c_str();
    }
    if (g_fallback_index >= 0 && g_fallback_index < static_cast<int>(g_locales.size())) {
        const std::string& value = g_locales[static_cast<size_t>(g_fallback_index)].values[static_cast<size_t>(index)];
        if (!value.empty()) return value.c_str();
    }
    return kStrKeys[index];
}

}  // namespace detail_i18n
using namespace detail_i18n;

void reload() { loadAllLocales(); }

int languageCount() {
    ensureLoaded();
    return static_cast<int>(g_locales.size());
}

const char* languageId(int index) {
    ensureLoaded();
    if (index < 0 || index >= static_cast<int>(g_locales.size())) return "";
    return g_locales[static_cast<size_t>(index)].id.c_str();
}

const char* languageName(int index) {
    ensureLoaded();
    if (index < 0 || index >= static_cast<int>(g_locales.size())) return "";
    return g_locales[static_cast<size_t>(index)].name.c_str();
}

int currentLanguageIndex() {
    ensureLoaded();
    return g_current_index;
}

void setLanguageByIndex(int index) {
    ensureLoaded();
    if (index < 0 || index >= static_cast<int>(g_locales.size())) return;
    g_current_index = index;
}

void setLanguage(const Lang& lang) {
    ensureLoaded();
    const int index = findLocaleByCode(lang);
    if (index >= 0) g_current_index = index;
}

const Lang& language() {
    ensureLoaded();
    if (g_current_index < 0 || g_current_index >= static_cast<int>(g_locales.size())) g_current_index = 0;
    return g_locales[static_cast<size_t>(g_current_index)].id;
}

std::string languageCode(const Lang& lang) { return lowerAscii(lang); }

bool languageIsChinese() {
    ensureLoaded();
    return primaryCode(language()) == "zh";
}

Lang parseLanguage(const std::string& code, const Lang& fallback) {
    ensureLoaded();
    const int index = findLocaleByCode(code);
    if (index >= 0) return g_locales[static_cast<size_t>(index)].id;
    const int fallback_index = findLocaleByCode(fallback);
    if (fallback_index >= 0) return g_locales[static_cast<size_t>(fallback_index)].id;
    return g_locales.empty() ? Lang("en") : g_locales[0].id;
}

Lang detectSystemLanguage() {
    ensureLoaded();
    wchar_t buffer[LOCALE_NAME_MAX_LENGTH] = {};
    std::string system_code;
    const int len = GetUserDefaultLocaleName(buffer, LOCALE_NAME_MAX_LENGTH);
    if (len > 0) {
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, buffer, -1, nullptr, 0, nullptr, nullptr);
        if (bytes > 0) {
            std::string utf8(static_cast<size_t>(bytes), '\0');
            WideCharToMultiByte(CP_UTF8, 0, buffer, -1, &utf8[0], bytes, nullptr, nullptr);
            utf8.resize(static_cast<size_t>(bytes - 1));
            system_code = utf8;
        }
    }
    const int index = findLocaleByCode(system_code);
    if (index >= 0) return g_locales[static_cast<size_t>(index)].id;
    const int en_index = findLocaleByCode("en");
    if (en_index >= 0) return g_locales[static_cast<size_t>(en_index)].id;
    return g_locales.empty() ? Lang("en") : g_locales[0].id;
}

const char* tr(Str id) {
    ensureLoaded();
    return resolveText(static_cast<int>(id));
}

std::string trf(Str id, ...) {
    char buffer[512];
    va_list args;
    va_start(args, id);
    vsnprintf(buffer, sizeof(buffer), tr(id), args);
    va_end(args);
    return std::string(buffer);
}

const char* pick(const char* zh, const char* en) { return languageIsChinese() ? zh : en; }

Str sculptModeLabel(int mode) {
    switch (static_cast<core::SculptMode>(mode)) {
        case core::SculptMode::Raise: return Str::SculptRaise;
        case core::SculptMode::Lower: return Str::SculptLower;
        case core::SculptMode::Smooth: return Str::SculptSmooth;
        case core::SculptMode::Flatten: return Str::SculptFlatten;
        case core::SculptMode::Noise: return Str::SculptNoise;
        case core::SculptMode::Steepen: return Str::SculptSteepen;
        case core::SculptMode::None: return Str::SculptNone;
    }
    return Str::SculptRaise;
}

const char* primitiveLabel(int kind) {
    switch (static_cast<core::PrimitiveKind>(kind)) {
        case core::PrimitiveKind::Cube: return tr(Str::PrimitiveCube);
        case core::PrimitiveKind::Sphere: return tr(Str::PrimitiveSphere);
        case core::PrimitiveKind::Cylinder: return tr(Str::PrimitiveCylinder);
        case core::PrimitiveKind::Cone: return tr(Str::PrimitiveCone);
        case core::PrimitiveKind::Pyramid: return tr(Str::PrimitivePyramid);
        case core::PrimitiveKind::Torus: return tr(Str::PrimitiveTorus);
        case core::PrimitiveKind::Plane: return tr(Str::PrimitivePlane);
    }
    return core::primitiveKindName(static_cast<core::PrimitiveKind>(kind));
}

}  // namespace editor
}  // namespace cec
