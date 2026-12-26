#pragma once

#include <filesystem>
#include <string>

#include "Export.h"
#include "script/ScriptInterpreter.h"

namespace cec {
namespace core {

class Project;
struct ProjectMap;

// PD Script 地图专属脚本：script/map_{地图文件名}.pdscript，管理 initMap/gameStart/destroy 生命周期钩子。
class CEC_CORE_API MapScript {
public:
    MapScript();
    ~MapScript();

    MapScript(const MapScript&) = delete;
    MapScript& operator=(const MapScript&) = delete;

    // 由地图资源文件名推导专属脚本名：maps/physics_simulation.stgmap -> map_physics_simulation.pdscript。
    static std::string scriptFileNameForMap(const std::string& map_file_name);

    // 设置地图脚本所在目录（通常为项目根目录下的 script 目录）。
    int setScriptDirectory(const std::string& directory);
    const std::string& scriptDirectory() const { return script_directory_; }

    // 加载地图专属脚本；脚本文件不存在时返回 0 且 hasScript() 为 false。
    int loadForMap(const std::string& map_file_name);
    // 执行地图初始化钩子 initMap()，缺失该函数时直接成功。
    int initMap();
    // 在 initMap() 完成后执行 gameStart()，缺失该函数时直接成功。
    int gameStart();
    // 执行地图析构钩子 destroy() 并卸载当前地图脚本。
    int destroy();
    // 依次加载脚本、执行 initMap() 与 gameStart()，用于一次完成地图启动。
    int startMap(const std::string& map_file_name);

    // 暂停/恢复脚本执行；暂停期间钩子与函数调用不执行，destroy() 仍会执行清理钩子。
    int setPaused(bool paused);
    bool isPaused() const { return paused_; }

    bool hasScript() const { return active_; }
    bool isInitialized() const { return initialized_; }
    bool isStarted() const { return started_; }
    const std::string& mapFileName() const { return map_file_name_; }
    const std::string& scriptPath() const { return script_path_; }
    const std::string& lastError() const { return last_error_; }
    bool hasFunction(const std::string& name) const;
    // 访问底层解释器以注册宿主函数或读写全局变量。
    ScriptInterpreter& interpreter() { return interpreter_; }
    const ScriptInterpreter& interpreter() const { return interpreter_; }

private:
    int runHook(const char* hook_name);
    int fail(const std::string& message);
    void resetLoadedState();

    ScriptInterpreter interpreter_;
    std::string script_directory_;
    std::string map_file_name_;
    std::string script_path_;
    std::string last_error_;
    bool active_ = false;
    bool initialized_ = false;
    bool started_ = false;
    bool paused_ = false;
};

// ---- 地图脚本文件管理（编辑器/运行时共用）----
// 由地图绑定的资源路径（maps/xxx.stgmap -> script/map_xxx.pdscript）解析脚本文件路径。
// 脚本文件名与 package 声明均取自地图资源文件名（而非显示名），与 MapScript::loadForMap 的校验一致。
CEC_CORE_API std::filesystem::path mapScriptPathFor(const std::filesystem::path& project_dir, const Project& project,
                                                    const ProjectMap& map);
// 地图脚本不存在时创建默认模板（initMap/gameStart/destroy）。
CEC_CORE_API bool ensureMapScriptFile(const std::filesystem::path& project_dir, const Project& project,
                                      const ProjectMap& map, std::string* error);
// 删除地图绑定的脚本文件（不存在时忽略）。
CEC_CORE_API void removeMapScriptFile(const std::filesystem::path& project_dir, const Project& project,
                                      const ProjectMap& map);
// 地图重命名后把绑定的地图脚本迁移到新资源名对应的脚本文件，保留用户内容并更新 package 声明。
CEC_CORE_API bool renameMapScriptFile(const std::filesystem::path& project_dir, const Project& project,
                                      const ProjectMap& old_map, const ProjectMap& new_map);

}  // namespace core
}  // namespace cec
