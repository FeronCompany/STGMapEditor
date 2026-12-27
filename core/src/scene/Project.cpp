#include "scene/Project.h"
#include "scene/World.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <system_error>

#include "diagnostics/Log.h"

namespace cec {
namespace core {

namespace detail_project {

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string canonicalName(const std::string& name) {
    std::string out = trimText(name);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

std::string sanitizeFileStem(const std::string& name) {
    std::string out = trimText(name);
    for (char& c : out) {
        const unsigned char ch = static_cast<unsigned char>(c);
        if (ch < 32 || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' ||
            c == '?' || c == '*') {
            c = '_';
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    if (out.empty()) out = "map";
    return out;
}

std::string normalizeMapFileStem(const std::string& name) {
    // 将地图名归一化为下划线命名法：ASCII 转小写，空白与符号合并为单个下划线。
    std::string out;
    bool pending_separator = false;
    for (char c : trimText(name)) {
        const unsigned char ch = static_cast<unsigned char>(c);
        const bool word_char = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                               ch >= 0x80;
        if (!word_char) {
            pending_separator = !out.empty();
            continue;
        }
        if (pending_separator) {
            out.push_back('_');
            pending_separator = false;
        }
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        out.push_back(c);
    }
    if (out.empty()) out = "map";
    return out;
}

std::string lowerAscii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

bool readTextFile(const std::filesystem::path& path, std::string* out_text) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (!in.good() && !in.eof()) return false;
    if (out_text) *out_text = buffer.str();
    return true;
}

bool parseQuotedPair(const std::string& text, std::string* first, std::string* second) {
    std::istringstream row(text);
    std::string a;
    std::string b;
    if (!(row >> std::quoted(a))) return false;
    if (second) {
        if (!(row >> std::quoted(b))) return false;
        *second = b;
    }
    if (first) *first = a;
    return true;
}

}  // namespace detail_project
using namespace detail_project;

std::string mapFileStemForName(const std::string& map_name) { return normalizeMapFileStem(map_name); }

void Project::clear() {
    name_.clear();
    resource_dir_.clear();
    cpp_source_dir_ = "cpp_source";
    script_dir_ = "script";
    default_map_.clear();
    runtime_module_.clear();
    axis_mode_ = AxisMode::ZUp;
    opened_tabs_.clear();
    focused_tab_.clear();
    maps_.clear();
    view_state_ = ProjectViewState{};
    player_bindings_.resetDefaults();
    removed_paths_.clear();
    active_map_ = 0;
}

int Project::defaultMapIndex() const {
    if (maps_.empty()) return 0;
    if (!default_map_.empty()) {
        for (int i = 0; i < static_cast<int>(maps_.size()); ++i) {
            if (maps_[static_cast<size_t>(i)].name == default_map_) return i;
        }
    }
    if (active_map_ >= 0 && active_map_ < static_cast<int>(maps_.size())) return active_map_;
    return 0;
}

void Project::setActiveMap(int index) {
    if (maps_.empty()) {
        active_map_ = 0;
        return;
    }
    if (index < 0) index = 0;
    if (index >= static_cast<int>(maps_.size())) index = static_cast<int>(maps_.size()) - 1;
    active_map_ = index;
}

int Project::addMap(const std::string& name, const std::string& scene_text) {
    ProjectMap map;
    map.name = makeUniqueMapName(name);
    map.scene_text = scene_text;
    maps_.push_back(map);
    if (default_map_.empty()) default_map_ = map.name;
    return static_cast<int>(maps_.size()) - 1;
}

void Project::removeMap(int index) {
    if (index < 0 || index >= static_cast<int>(maps_.size())) return;
    const ProjectMap& removed = maps_[static_cast<size_t>(index)];
    if (removed.name == default_map_) default_map_.clear();
    if (!removed.resource_path.empty()) removed_paths_.push_back(removed.resource_path);
    maps_.erase(maps_.begin() + index);
    if (maps_.empty()) active_map_ = 0;
    else if (active_map_ >= static_cast<int>(maps_.size())) active_map_ = static_cast<int>(maps_.size()) - 1;
    else if (active_map_ > index) --active_map_;
}

bool Project::hasMapName(const std::string& name, int ignore_index) const {
    const std::string key = canonicalName(name);
    if (key.empty()) return false;
    for (int i = 0; i < static_cast<int>(maps_.size()); ++i) {
        if (i == ignore_index) continue;
        if (canonicalName(maps_[static_cast<size_t>(i)].name) == key) return true;
    }
    return false;
}

std::string Project::makeUniqueMapName(const std::string& base) const {
    std::string clean = trimText(base);
    if (clean.empty()) clean = "Map";
    if (!hasMapName(clean)) return clean;
    for (int suffix = 2;; ++suffix) {
        const std::string candidate = clean + " " + std::to_string(suffix);
        if (!hasMapName(candidate)) return candidate;
    }
}

std::string Project::saveToString() const {
    std::ostringstream out;
    out << "cec_project 3\n";
    out << "name " << std::quoted(name_) << "\n";
    out << "active " << active_map_ << "\n";
    if (!maps_.empty()) {
        int active = active_map_;
        if (active < 0) active = 0;
        if (active >= static_cast<int>(maps_.size())) active = static_cast<int>(maps_.size()) - 1;
        out << "focused_map " << std::quoted(maps_[static_cast<size_t>(active)].name) << "\n";
    }
    out << "data " << std::quoted(resource_dir_.empty() ? std::string("data") : resource_dir_) << "\n";
    out << "cpp_source " << std::quoted(cpp_source_dir_.empty() ? std::string("cpp_source") : cpp_source_dir_)
        << "\n";
    out << "script " << std::quoted(script_dir_.empty() ? std::string("script") : script_dir_) << "\n";
    if (!default_map_.empty()) out << "default_map " << std::quoted(default_map_) << "\n";
    if (!runtime_module_.empty()) out << "runtime_module " << std::quoted(runtime_module_) << "\n";
    out << "axis_mode " << axisModeKey(axis_mode_) << "\n";
    out << "view_show_regions " << (view_state_.show_regions ? 1 : 0) << "\n";
    out << "view_show_light_gizmos " << (view_state_.show_light_gizmos ? 1 : 0) << "\n";
    out << "opened_tabs " << opened_tabs_.size() << "\n";
    for (const std::string& tab_id : opened_tabs_) {
        out << "tab " << std::quoted(tab_id) << "\n";
    }
    if (!focused_tab_.empty()) out << "focused_tab " << std::quoted(focused_tab_) << "\n";
    for (int i = 0; i < static_cast<int>(PlayerAction::Count); ++i) {
        const PlayerAction action = static_cast<PlayerAction>(i);
        out << "player_bind " << std::quoted(playerActionId(action)) << ' '
            << std::quoted(player_bindings_.get(action).toString()) << "\n";
    }
    out << "maps " << maps_.size() << "\n";
    out << std::setprecision(9);
    for (const ProjectMap& map : maps_) {
        out << "map " << std::quoted(map.name) << " " << std::quoted(map.resource_path) << " " << map.camera_x << " "
            << map.camera_y << " " << map.camera_z << " " << map.camera_distance << " " << map.camera_yaw << " "
            << map.camera_pitch << "\n";
    }
    return out.str();
}

int Project::loadFromString(const std::string& text, const std::string& base_dir, std::string* out_error) {
    auto fail = [out_error](const std::string& message) {
        if (out_error) *out_error = message;
        return -1;
    };
    // 兼容带 UTF-8 BOM 的项目文件（常见于外部编辑器保存后）。
    std::string content = text;
    if (content.size() >= 3 && static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB && static_cast<unsigned char>(content[2]) == 0xBF) {
        content.erase(0, 3);
    }
    std::istringstream in(content);
    std::string line;
    if (!std::getline(in, line)) return fail("project file is empty");
    line = trimText(line);
    const std::string header_prefix = "cec_project";
    if (line.rfind(header_prefix, 0) != 0) {
        return fail("invalid project header (expected 'cec_project <version>')");
    }
    const int version = std::atoi(trimText(line.substr(header_prefix.size())).c_str());
    if (version != 2 && version != 3) {
        return fail("unsupported project version " + std::to_string(version));
    }

    Project loaded;
    loaded.clear();
    int map_count = 0;
    std::string focused_map_name;
    while (std::getline(in, line)) {
        const std::string trimmed = trimText(line);
        if (trimmed.empty()) continue;
        if (trimmed.rfind("name ", 0) == 0) {
            std::istringstream row(trimmed.substr(5));
            row >> std::quoted(loaded.name_);
        } else if (trimmed.rfind("active ", 0) == 0) {
            loaded.active_map_ = std::atoi(trimmed.substr(7).c_str());
        } else if (trimmed.rfind("focused_map ", 0) == 0) {
            std::istringstream row(trimmed.substr(12));
            row >> std::quoted(focused_map_name);
        } else if (trimmed.rfind("data ", 0) == 0) {
            std::istringstream row(trimmed.substr(5));
            row >> std::quoted(loaded.resource_dir_);
        } else if (trimmed.rfind("resources ", 0) == 0) {
            std::istringstream row(trimmed.substr(10));
            row >> std::quoted(loaded.resource_dir_);
        } else if (trimmed.rfind("cpp_source ", 0) == 0) {
            std::istringstream row(trimmed.substr(11));
            row >> std::quoted(loaded.cpp_source_dir_);
        } else if (trimmed.rfind("script ", 0) == 0) {
            std::istringstream row(trimmed.substr(7));
            row >> std::quoted(loaded.script_dir_);
        } else if (trimmed.rfind("default_map ", 0) == 0) {
            std::istringstream row(trimmed.substr(12));
            row >> std::quoted(loaded.default_map_);
        } else if (trimmed.rfind("runtime_module ", 0) == 0) {
            std::istringstream row(trimmed.substr(15));
            row >> std::quoted(loaded.runtime_module_);
        } else if (trimmed.rfind("axis_mode ", 0) == 0) {
            loaded.axis_mode_ = axisModeFromKey(trimmed.substr(10));
        } else if (trimmed.rfind("view_show_regions ", 0) == 0) {
            loaded.view_state_.show_regions = std::atoi(trimmed.substr(18).c_str()) != 0;
        } else if (trimmed.rfind("view_show_light_gizmos ", 0) == 0) {
            loaded.view_state_.show_light_gizmos = std::atoi(trimmed.substr(23).c_str()) != 0;
        } else if (trimmed.rfind("opened_tabs ", 0) == 0) {
            // 页签数量仅作提示，实际以随后的 tab 行为准。
        } else if (trimmed.rfind("tab ", 0) == 0) {
            std::istringstream row(trimmed.substr(4));
            std::string tab_id;
            if (row >> std::quoted(tab_id) && !tab_id.empty()) loaded.opened_tabs_.push_back(tab_id);
        } else if (trimmed.rfind("focused_tab ", 0) == 0) {
            std::istringstream row(trimmed.substr(12));
            row >> std::quoted(loaded.focused_tab_);
        } else if (trimmed.rfind("player_bind ", 0) == 0) {
            std::istringstream row(trimmed.substr(12));
            std::string action_id;
            std::string chord_text;
            if (row >> std::quoted(action_id) >> std::quoted(chord_text)) {
                PlayerAction action;
                KeyChord chord;
                if (playerActionFromId(action_id, &action) && KeyChord::parse(chord_text, &chord)) {
                    loaded.player_bindings_.set(action, chord);
                }
            }
        } else if (trimmed.rfind("maps ", 0) == 0) {
            map_count = std::atoi(trimmed.substr(5).c_str());
            break;
        }
    }
    if (map_count <= 0) return fail("project contains no maps");

    const std::filesystem::path base =
        base_dir.empty() ? std::filesystem::current_path() : std::filesystem::u8path(base_dir);
    std::filesystem::path resource_root = base;
    if (!loaded.resource_dir_.empty()) resource_root /= std::filesystem::u8path(loaded.resource_dir_);

    for (int i = 0; i < map_count; ++i) {
        if (!std::getline(in, line)) return fail("project map list is incomplete");
        const std::string trimmed = trimText(line);
        if (trimmed.rfind("map ", 0) != 0) return fail("malformed map entry #" + std::to_string(i + 1));
        ProjectMap map;
        if (!parseQuotedPair(trimmed.substr(4), &map.name, &map.resource_path)) {
            return fail("malformed map entry #" + std::to_string(i + 1));
        }
        {
            std::istringstream row(trimmed.substr(4));
            std::string ignored_a;
            std::string ignored_b;
            if (row >> std::quoted(ignored_a) >> std::quoted(ignored_b)) {
                float x = map.camera_x, y = map.camera_y, z = map.camera_z;
                float dist = map.camera_distance, yaw = map.camera_yaw, pitch = map.camera_pitch;
                if (row >> x >> y >> z >> dist >> yaw >> pitch) {
                    map.camera_x = x;
                    map.camera_y = y;
                    map.camera_z = z;
                    map.camera_distance = dist;
                    map.camera_yaw = yaw;
                    map.camera_pitch = pitch;
                }
            }
        }
        const std::filesystem::path map_file = resource_root / std::filesystem::u8path(map.resource_path);
        if (!readTextFile(map_file, &map.scene_text)) {
            LOG_FILE_ERROR("cannot read map resource: {}", map_file.u8string());
            return fail("missing or unreadable map resource: " + map_file.u8string());
        }
        loaded.maps_.push_back(map);
    }
    if (!focused_map_name.empty()) {
        for (int i = 0; i < static_cast<int>(loaded.maps_.size()); ++i) {
            if (canonicalName(loaded.maps_[static_cast<size_t>(i)].name) == canonicalName(focused_map_name)) {
                loaded.active_map_ = i;
                break;
            }
        }
    }
    loaded.setActiveMap(loaded.active_map_);
    *this = loaded;
    return 0;
}

int Project::saveToFile(const std::string& path) {
    const std::filesystem::path project_file = std::filesystem::u8path(path);
    const std::filesystem::path base_dir = project_file.parent_path();
    if (resource_dir_.empty()) resource_dir_ = "data";
    if (cpp_source_dir_.empty()) cpp_source_dir_ = "cpp_source";
    if (script_dir_.empty()) script_dir_ = "script";
    const std::filesystem::path resource_root = base_dir / std::filesystem::u8path(resource_dir_);

    std::vector<std::string> previous_paths;
    previous_paths.reserve(maps_.size());
    for (const ProjectMap& map : maps_) previous_paths.push_back(map.resource_path);

    std::set<std::string> used_paths;
    std::vector<std::string> final_paths(maps_.size());
    for (size_t i = 0; i < maps_.size(); ++i) {
        const std::string expected = "maps/" + normalizeMapFileStem(maps_[i].name) + ".stgmap";
        if (!previous_paths[i].empty() && lowerAscii(previous_paths[i]) == lowerAscii(expected)) {
            final_paths[i] = previous_paths[i];
            used_paths.insert(lowerAscii(final_paths[i]));
        }
    }
    for (size_t i = 0; i < maps_.size(); ++i) {
        if (!final_paths[i].empty()) continue;
        const std::string stem = normalizeMapFileStem(maps_[i].name);
        std::string candidate = "maps/" + stem + ".stgmap";
        int suffix = 2;
        while (used_paths.find(lowerAscii(candidate)) != used_paths.end()) {
            candidate = "maps/" + stem + "_" + std::to_string(suffix) + ".stgmap";
            ++suffix;
        }
        final_paths[i] = candidate;
        used_paths.insert(lowerAscii(final_paths[i]));
    }
    for (size_t i = 0; i < maps_.size(); ++i) maps_[i].resource_path = final_paths[i];

    std::error_code ec;
    for (const ProjectMap& map : maps_) {
        if (map.resource_path.empty()) continue;
        const std::filesystem::path map_file = resource_root / std::filesystem::u8path(map.resource_path);
        std::filesystem::create_directories(map_file.parent_path(), ec);
        if (ec) {
            LOG_FILE_ERROR("cannot create resource directory: {}", map_file.parent_path().u8string());
            return -1;
        }
        if (World::saveSceneText(map_file.u8string(), map.scene_text) != 0) {
            LOG_FILE_ERROR("failed to write map resource: {}", map_file.u8string());
            return -1;
        }
    }

    std::ofstream out(project_file, std::ios::binary);
    if (!out.is_open()) {
        LOG_FILE_ERROR("cannot open project for writing: {}", path);
        return -1;
    }
    out << saveToString();
    out.flush();
    if (!out.good()) return -1;

    std::vector<std::string> stale_paths = previous_paths;
    stale_paths.insert(stale_paths.end(), removed_paths_.begin(), removed_paths_.end());
    for (const std::string& old_path : stale_paths) {
        if (old_path.empty()) continue;
        if (used_paths.find(lowerAscii(old_path)) != used_paths.end()) continue;
        const std::filesystem::path stale_file = resource_root / std::filesystem::u8path(old_path);
        std::error_code remove_ec;
        const bool removed = std::filesystem::remove(stale_file, remove_ec);
        if (remove_ec) {
            LOG_FILE_WARN("cannot remove stale map resource: {}", stale_file.u8string());
        } else if (removed) {
            LOG_FILE_INFO("removed stale map resource: {}", stale_file.u8string());
        }
    }
    removed_paths_.clear();

    LOG_FILE_INFO("project saved to {} ({} maps, resources: {})", path, maps_.size(), resource_dir_);
    return 0;
}

int Project::loadFromFile(const std::string& path, std::string* out_error) {
    const std::filesystem::path project_file = std::filesystem::u8path(path);
    std::ifstream in(project_file, std::ios::binary);
    if (!in.is_open()) {
        LOG_FILE_ERROR("cannot open project for reading: {}", path);
        if (out_error) *out_error = "cannot open project file: " + path;
        return -1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const std::string base_dir = project_file.parent_path().u8string();
    std::string detail;
    if (loadFromString(buffer.str(), base_dir, &detail) != 0) {
        LOG_FILE_ERROR("invalid project file: {} ({})", path, detail);
        if (out_error) *out_error = detail.empty() ? ("invalid project file: " + path) : detail;
        return -1;
    }
    LOG_FILE_INFO("project loaded from {} ({} maps)", path, maps_.size());
    return 0;
}

}  // namespace core
}  // namespace cec
