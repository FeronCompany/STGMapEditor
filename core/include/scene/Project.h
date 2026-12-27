#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "input/KeyBindings.h"
#include "math/AxisMode.h"

namespace cec {
namespace core {

struct CEC_CORE_API ProjectMap {
    std::string name;
    std::string scene_text;
    // 地图资源文件路径（相对于项目资源目录，使用正斜杠）。
    std::string resource_path;
    // 每个地图独立保存的编辑器视角状态。
    float camera_x = 0.0f;
    float camera_y = 20.0f;
    float camera_z = 0.0f;
    float camera_distance = 305.0f;
    float camera_yaw = -2.35f;
    float camera_pitch = 0.34f;
};

// 项目级编辑器辅助显示配置；「视口显示」菜单开关由用户偏好保存。
struct CEC_CORE_API ProjectViewState {
    bool show_regions = true;
    bool show_light_gizmos = true;
};

// 由地图名生成地图资源文件名主干（与 Project::saveToFile 的命名规则一致）。
CEC_CORE_API std::string mapFileStemForName(const std::string& map_name);

class CEC_CORE_API Project {
public:
    void clear();
    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    // 资源目录（相对于项目文件所在目录；v3 默认/约定为 data）。
    const std::string& resourceDirectory() const { return resource_dir_; }
    void setResourceDirectory(const std::string& dir) { resource_dir_ = dir; }
    // 项目 C++ 源码目录（相对项目根目录，默认 cpp_source）。
    const std::string& cppSourceDirectory() const { return cpp_source_dir_; }
    void setCppSourceDirectory(const std::string& dir) { cpp_source_dir_ = dir; }
    // 项目脚本目录（相对项目根目录，默认 script）。
    const std::string& scriptDirectory() const { return script_dir_; }
    void setScriptDirectory(const std::string& dir) { script_dir_ = dir; }
    // 默认启动场景（地图名）；为空时回退当前激活地图/首张地图。
    const std::string& defaultMap() const { return default_map_; }
    void setDefaultMap(const std::string& name) { default_map_ = name; }
    // 解析默认场景在地图列表中的下标；未设置或名称失效时回退激活地图/首张地图。
    int defaultMapIndex() const;
    // 项目运行库相对路径（如 build/Release/<project>_runtime.dll）。
    const std::string& runtimeModule() const { return runtime_module_; }
    void setRuntimeModule(const std::string& path) { runtime_module_ = path; }

    // 项目坐标轴模式：缺省为 Y 轴向上（历史项目兼容默认值）。
    AxisMode axisMode() const { return axis_mode_; }
    void setAxisMode(AxisMode mode) { axis_mode_ = mode; }

    const std::vector<ProjectMap>& maps() const { return maps_; }
    std::vector<ProjectMap>& maps() { return maps_; }
    int activeMap() const { return active_map_; }
    void setActiveMap(int index);

    const ProjectViewState& viewState() const { return view_state_; }
    ProjectViewState& viewState() { return view_state_; }
    // 项目级玩家键位绑定（随项目文件保存，运行时打包到 runtime_config.txt）。
    const PlayerKeyBindings& playerBindings() const { return player_bindings_; }
    PlayerKeyBindings& playerBindings() { return player_bindings_; }

    // 编辑器工作台打开过的页签标识与焦点页签标识（随项目文件保存）。
    const std::vector<std::string>& openedTabs() const { return opened_tabs_; }
    std::vector<std::string>& openedTabs() { return opened_tabs_; }
    const std::string& focusedTab() const { return focused_tab_; }
    void setFocusedTab(const std::string& tab_id) { focused_tab_ = tab_id; }

    int addMap(const std::string& name, const std::string& scene_text);
    void removeMap(int index);
    bool hasMapName(const std::string& name, int ignore_index = -1) const;
    std::string makeUniqueMapName(const std::string& base) const;

    std::string saveToString() const;
    // 读取项目文本；base_dir 为项目文件所在目录，用于解析外部资源文件。
    // out_error 可选，失败时写入具体原因（如缺少地图资源文件）。
    int loadFromString(const std::string& text, const std::string& base_dir = std::string(),
                       std::string* out_error = nullptr);
    // 保存项目文件，并把地图场景写入资源目录下的独立资源文件。
    int saveToFile(const std::string& path);
    int loadFromFile(const std::string& path, std::string* out_error = nullptr);

private:
    std::string name_;
    std::string resource_dir_;
    std::string cpp_source_dir_ = "cpp_source";
    std::string script_dir_ = "script";
    std::string default_map_;
    std::string runtime_module_;
    AxisMode axis_mode_ = AxisMode::ZUp;
    std::vector<std::string> opened_tabs_;
    std::string focused_tab_;
    std::vector<ProjectMap> maps_;
    ProjectViewState view_state_;
    PlayerKeyBindings player_bindings_;
    // 已被删除地图遗留的资源文件路径，保存阶段统一清理。
    std::vector<std::string> removed_paths_;
    int active_map_ = 0;
};

}  // namespace core
}  // namespace cec
