#pragma once

#include <string>
#include <vector>

#include "cec/core/Export.h"

namespace cec {
namespace core {

struct CEC_CORE_API ProjectMap {
    std::string name;
    std::string scene_text;
    // 地图资源文件路径（相对于项目资源目录，使用正斜杠）。
    std::string resource_path;
};

class CEC_CORE_API Project {
public:
    void clear();
    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    // 资源目录（相对于项目文件所在目录；为空时保存阶段按项目名生成默认目录）。
    const std::string& resourceDirectory() const { return resource_dir_; }
    void setResourceDirectory(const std::string& dir) { resource_dir_ = dir; }

    const std::vector<ProjectMap>& maps() const { return maps_; }
    std::vector<ProjectMap>& maps() { return maps_; }
    int activeMap() const { return active_map_; }
    void setActiveMap(int index);

    int addMap(const std::string& name, const std::string& scene_text);
    void removeMap(int index);
    bool hasMapName(const std::string& name, int ignore_index = -1) const;
    std::string makeUniqueMapName(const std::string& base) const;

    std::string saveToString() const;
    // 读取项目文本；base_dir 为项目文件所在目录，用于解析外部资源文件。
    int loadFromString(const std::string& text, const std::string& base_dir = std::string());
    // 保存项目文件，并把地图场景写入资源目录下的独立资源文件。
    int saveToFile(const std::string& path);
    int loadFromFile(const std::string& path);

private:
    std::string name_;
    std::string resource_dir_;
    std::vector<ProjectMap> maps_;
    // 已被删除地图遗留的资源文件路径，保存阶段统一清理。
    std::vector<std::string> removed_paths_;
    int active_map_ = 0;
};

}  // namespace core
}  // namespace cec
