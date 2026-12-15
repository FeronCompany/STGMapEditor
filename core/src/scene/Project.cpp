#include "cec/core/scene/Project.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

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

}  // namespace detail_project
using namespace detail_project;

void Project::clear() {
    name_.clear();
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
    out << "cec_project 1\n";
    out << "name " << std::quoted(name_) << "\n";
    out << "active " << active_map_ << "\n";
    out << "maps " << maps_.size() << "\n";
    for (const ProjectMap& map : maps_) {
        out << "map " << std::quoted(map.name) << "\n";
        out << "scene_begin\n";
        out << map.scene_text;
        if (!map.scene_text.empty() && map.scene_text.back() != '\n') out << "\n";
        out << "scene_end\n";
    }
    return out.str();
}

int Project::loadFromString(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line)) return -1;
    line = trimText(line);
    if (line.rfind("cec_project", 0) != 0) return -1;

    Project loaded;
    loaded.clear();
    if (std::getline(in, line)) {
        const std::string trimmed = trimText(line);
        const std::string prefix = "name ";
        if (trimmed.rfind(prefix, 0) == 0) {
            std::istringstream row(trimmed.substr(prefix.size()));
            row >> std::quoted(loaded.name_);
        }
    }
    int map_count = 0;
    while (std::getline(in, line)) {
        const std::string trimmed = trimText(line);
        if (trimmed.empty()) continue;
        if (trimmed.rfind("active ", 0) == 0) {
            loaded.active_map_ = std::atoi(trimmed.substr(7).c_str());
        } else if (trimmed.rfind("maps ", 0) == 0) {
            map_count = std::atoi(trimmed.substr(5).c_str());
            break;
        }
    }
    if (map_count <= 0) return -1;
    for (int i = 0; i < map_count; ++i) {
        if (!std::getline(in, line)) return -1;
        const std::string trimmed = trimText(line);
        if (trimmed.rfind("map ", 0) != 0) return -1;
        ProjectMap map;
        std::istringstream row(trimmed.substr(4));
        row >> std::quoted(map.name);
        if (!std::getline(in, line)) return -1;
        if (trimText(line) != "scene_begin") return -1;
        std::string scene_text;
        bool closed = false;
        while (std::getline(in, line)) {
            if (trimText(line) == "scene_end") {
                closed = true;
                break;
            }
            scene_text += line;
            scene_text.push_back('\n');
        }
        if (!closed) return -1;
        map.scene_text = scene_text;
        loaded.maps_.push_back(map);
    }
    loaded.setActiveMap(loaded.active_map_);
    *this = loaded;
    return 0;
}

int Project::saveToFile(const std::string& path) const {
    std::ofstream out(std::filesystem::u8path(path), std::ios::binary);
    if (!out.is_open()) {
        LOG_FILE_ERROR("cannot open project for writing: {}", path);
        return -1;
    }
    out << saveToString();
    out.flush();
    if (!out.good()) return -1;
    LOG_FILE_INFO("project saved to {} ({} maps)", path, maps_.size());
    return 0;
}

int Project::loadFromFile(const std::string& path) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in.is_open()) {
        LOG_FILE_ERROR("cannot open project for reading: {}", path);
        return -1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (loadFromString(buffer.str()) != 0) {
        LOG_FILE_ERROR("invalid project file: {}", path);
        return -1;
    }
    LOG_FILE_INFO("project loaded from {} ({} maps)", path, maps_.size());
    return 0;
}

}  // namespace core
}  // namespace cec
