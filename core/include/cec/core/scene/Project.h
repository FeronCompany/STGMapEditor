#pragma once

#include <string>
#include <vector>

#include "cec/core/Export.h"

namespace cec {
namespace core {

struct CEC_CORE_API ProjectMap {
    std::string name;
    std::string scene_text;
};

class CEC_CORE_API Project {
public:
    void clear();
    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    const std::vector<ProjectMap>& maps() const { return maps_; }
    std::vector<ProjectMap>& maps() { return maps_; }
    int activeMap() const { return active_map_; }
    void setActiveMap(int index);

    int addMap(const std::string& name, const std::string& scene_text);
    void removeMap(int index);
    bool hasMapName(const std::string& name, int ignore_index = -1) const;
    std::string makeUniqueMapName(const std::string& base) const;

    std::string saveToString() const;
    int loadFromString(const std::string& text);
    int saveToFile(const std::string& path) const;
    int loadFromFile(const std::string& path);

private:
    std::string name_;
    std::vector<ProjectMap> maps_;
    int active_map_ = 0;
};

}  // namespace core
}  // namespace cec
