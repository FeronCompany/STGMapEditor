#include "cec/core/scene/Project.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <system_error>

#include "cec/core/diagnostics/Log.h"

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

void Project::clear() {
    name_.clear();
    resource_dir_.clear();
    maps_.clear();
    active_map_ = 0;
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
    return static_cast<int>(maps_.size()) - 1;
}

void Project::removeMap(int index) {
    if (index < 0 || index >= static_cast<int>(maps_.size())) return;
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
    out << "cec_project 2\n";
    out << "name " << std::quoted(name_) << "\n";
    out << "active " << active_map_ << "\n";
    out << "resources " << std::quoted(resource_dir_) << "\n";
    out << "maps " << maps_.size() << "\n";
    for (const ProjectMap& map : maps_) {
        out << "map " << std::quoted(map.name) << " " << std::quoted(map.resource_path) << "\n";
    }
    return out.str();
}

int Project::loadFromString(const std::string& text, const std::string& base_dir) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line)) return -1;
    line = trimText(line);
    const std::string header_prefix = "cec_project";
    if (line.rfind(header_prefix, 0) != 0) return -1;
    const int version = std::atoi(trimText(line.substr(header_prefix.size())).c_str());
    if (version != 2) return -1;

    Project loaded;
    loaded.clear();
    int map_count = 0;
    while (std::getline(in, line)) {
        const std::string trimmed = trimText(line);
        if (trimmed.empty()) continue;
        if (trimmed.rfind("name ", 0) == 0) {
            std::istringstream row(trimmed.substr(5));
            row >> std::quoted(loaded.name_);
        } else if (trimmed.rfind("active ", 0) == 0) {
            loaded.active_map_ = std::atoi(trimmed.substr(7).c_str());
        } else if (trimmed.rfind("resources ", 0) == 0) {
            std::istringstream row(trimmed.substr(10));
            row >> std::quoted(loaded.resource_dir_);
        } else if (trimmed.rfind("maps ", 0) == 0) {
            map_count = std::atoi(trimmed.substr(5).c_str());
            break;
        }
    }
    if (map_count <= 0) return -1;

    const std::filesystem::path base =
        base_dir.empty() ? std::filesystem::current_path() : std::filesystem::u8path(base_dir);
    std::filesystem::path resource_root = base;
    if (!loaded.resource_dir_.empty()) resource_root /= std::filesystem::u8path(loaded.resource_dir_);

    for (int i = 0; i < map_count; ++i) {
        if (!std::getline(in, line)) return -1;
        const std::string trimmed = trimText(line);
        if (trimmed.rfind("map ", 0) != 0) return -1;
        ProjectMap map;
        if (!parseQuotedPair(trimmed.substr(4), &map.name, &map.resource_path)) return -1;
        const std::filesystem::path map_file = resource_root / std::filesystem::u8path(map.resource_path);
        if (!readTextFile(map_file, &map.scene_text)) {
            LOG_FILE_ERROR("cannot read map resource: {}", map_file.u8string());
            return -1;
        }
        loaded.maps_.push_back(map);
    }
    loaded.setActiveMap(loaded.active_map_);
    *this = loaded;
    return 0;
}

int Project::saveToFile(const std::string& path) {
    const std::filesystem::path project_file = std::filesystem::u8path(path);
    const std::filesystem::path base_dir = project_file.parent_path();
    if (resource_dir_.empty()) {
        std::string stem = project_file.stem().u8string();
        if (stem.empty()) stem = "project";
        resource_dir_ = sanitizeFileStem(stem) + "_data";
    }
    const std::filesystem::path resource_root = base_dir / std::filesystem::u8path(resource_dir_);

    std::set<std::string> used_paths;
    for (const ProjectMap& map : maps_) {
        if (!map.resource_path.empty()) used_paths.insert(lowerAscii(map.resource_path));
    }
    for (ProjectMap& map : maps_) {
        if (!map.resource_path.empty()) continue;
        const std::string stem = sanitizeFileStem(map.name);
        std::string candidate = "maps/" + stem + ".stgmap";
        int suffix = 2;
        while (used_paths.find(lowerAscii(candidate)) != used_paths.end()) {
            candidate = "maps/" + stem + "_" + std::to_string(suffix) + ".stgmap";
            ++suffix;
        }
        map.resource_path = candidate;
        used_paths.insert(lowerAscii(candidate));
    }

    std::error_code ec;
    for (const ProjectMap& map : maps_) {
        if (map.resource_path.empty()) continue;
        const std::filesystem::path map_file = resource_root / std::filesystem::u8path(map.resource_path);
        std::filesystem::create_directories(map_file.parent_path(), ec);
        if (ec) {
            LOG_FILE_ERROR("cannot create resource directory: {}", map_file.parent_path().u8string());
            return -1;
        }
        std::ofstream out(map_file, std::ios::binary);
        if (!out.is_open()) {
            LOG_FILE_ERROR("cannot open map resource for writing: {}", map_file.u8string());
            return -1;
        }
        out << map.scene_text;
        out.flush();
        if (!out.good()) {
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
    LOG_FILE_INFO("project saved to {} ({} maps, resources: {})", path, maps_.size(), resource_dir_);
    return 0;
}

int Project::loadFromFile(const std::string& path) {
    const std::filesystem::path project_file = std::filesystem::u8path(path);
    std::ifstream in(project_file, std::ios::binary);
    if (!in.is_open()) {
        LOG_FILE_ERROR("cannot open project for reading: {}", path);
        return -1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const std::string base_dir = project_file.parent_path().u8string();
    if (loadFromString(buffer.str(), base_dir) != 0) {
        LOG_FILE_ERROR("invalid project file: {}", path);
        return -1;
    }
    LOG_FILE_INFO("project loaded from {} ({} maps)", path, maps_.size());
    return 0;
}

}  // namespace core
}  // namespace cec
