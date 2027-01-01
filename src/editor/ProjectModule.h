#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "math/AxisMode.h"
#include "scene/ActorClasses.h"
#include "script/ScriptInterpreter.h"

namespace cec {
namespace core {
class Project;
class World;
}
namespace editor {

// 项目 C++ 运行动态库加载器：加载 <project>_runtime.dll，调用 C ABI 注册入口。
class ProjectModule {
public:
    ProjectModule() = default;
    ~ProjectModule();
    ProjectModule(const ProjectModule&) = delete;
    ProjectModule& operator=(const ProjectModule&) = delete;

    // 按项目文件与项目配置加载项目运行库；失败时写入 error。
    bool load(const std::filesystem::path& project_dir, const core::Project& project, std::string* out_error,
              bool* out_registration_failed = nullptr);
    // 卸载模块并清理其登记到内核的 ProjectCpp 类。
    void unload();
    bool loaded() const { return handle_ != nullptr; }
    const std::string& loadedPath() const { return loaded_path_; }
    const std::string& moduleName() const { return module_name_; }

private:
    void* handle_ = nullptr;
    std::string loaded_path_;
    std::string module_name_;
};

// 脚本类记录（供类视图/创建窗口展示使用）。
struct ScriptClassRecord {
    std::string name;
    std::string package;
    std::string base_name;
    std::string base_qualifier;
    std::string source_path;
    bool cpp_derived = false;
    bool placeable = false;
    bool read_only = false;
    std::string root_actor_type_key;
    std::string display_parent_key;
    std::vector<std::string> references;  // 脚本代码中实际使用到的其它类（依赖关系）
};

// 扫描项目 script/ 下的 .pdscript 类并登记为 PdScript 来源的 Actor 类。
// 仅重新加载脚本类与脚本定义（不卸载项目 DLL）。
bool loadProjectScriptClasses(const std::filesystem::path& project_dir, const core::Project& project,
                              std::string* out_error);
// 清理已登记的 PdScript 类与脚本类记录。
void clearProjectScriptClasses();
// 扫描项目 script/material_nodes 下的 .pdscript 材质节点类并登记为 PdScript 来源。
bool loadProjectMaterialNodeScripts(const std::filesystem::path& project_dir, const core::Project& project,
                                    std::string* out_error);
// 删除项目材质节点脚本文件并重新加载节点类；返回是否完成文件删除，重载错误写入 out_error。
bool deleteProjectMaterialNodeScript(const std::filesystem::path& project_dir, const core::Project& project,
                                     const std::string& source_path, std::string* out_error);
// 当前已加载的脚本类列表。
const std::vector<ScriptClassRecord>& projectScriptClasses();
// 编辑器侧常驻脚本解释器：已加载项目脚本类，用于创建脚本类 Actor 时执行字段/init 初始化。
core::ScriptInterpreter* projectScriptInterpreter();
// 保留重载钩子；pdclass 数据现已内嵌在 .pdscript 的 class 中，随脚本类重新加载。
void reloadProjectClassOverrides(const std::filesystem::path& project_dir, const core::Project& project);

// 在类注册表中按类型键或显示名（大小写不敏感）查找 Actor 类。
const core::ActorClassInfo* findActorClassByName(const std::string& name);
// 判断名字是否属于 Component 家族基类（脚本类继承时为非 Actor 脚本类）。
bool isComponentBaseClassName(const std::string& name);

// 供编辑器游玩会话与独立运行时共用的脚本原生函数：
// applyImpulse：
// - applyImpulse(actor, x, y, z)：施加指定方向的冲量（项目坐标轴，单位 N·s）；
// - applyImpulse(actor, x, y, z, strength)：沿指定方向施加大小为 strength 的冲量；
// - applyImpulse(actor, target_actor, strength)：朝目标 Actor 方向施加冲量。
int scriptApplyImpulse(core::World& world, core::AxisMode axis_mode, core::ScriptCallContext& context);
// applyImpulseWithDirection：
// - applyImpulseWithDirection(actor, { x, y, z }, strength)：朝三维向量方向施加冲量；
// - applyImpulseWithDirection(actor, { x, y, z })：直接把该向量作为冲量施加。
int scriptApplyImpulseWithDirection(core::World& world, core::AxisMode axis_mode,
                                    core::ScriptCallContext& context);
// moveActorSimple：目标对象为必传参数（Actor 名称或 ID），编辑器与运行时参数顺序统一：
// - moveActorSimple(actor, "x,y,z", speed, stopOnObstacle)；
// - moveActorSimple(actor, x, y, z, speed, stopOnObstacle)。
int scriptMoveActorSimple(core::World& world, core::AxisMode axis_mode, core::ScriptCallContext& context);
// setMainViewportCamera：按 Actor 名称或 ID 切换主视口到目标相机；0 或空字符串恢复默认视角规则。
int scriptSetMainViewportCamera(core::World& world, core::ScriptCallContext& context,
                                int* active_camera_actor_id);
// 组操作：createGroup(name) 返回组 ID；getGroupName/getGroupColor 查询组信息。
int scriptCreateGroup(core::World& world, core::ScriptCallContext& context);
int scriptGetGroupName(core::World& world, core::ScriptCallContext& context);
int scriptGetGroupColor(core::World& world, core::ScriptCallContext& context);
// setActorGroup(actor, group)：按 Actor 名称或 ID 设置所属组；group 可为组 ID、组名，0 或空字符串表示清除。
int scriptSetActorGroup(core::World& world, core::ScriptCallContext& context);
// getActorGroup(actor)：返回 Actor 所属组 ID（未分组为 0）。
int scriptGetActorGroup(core::World& world, core::ScriptCallContext& context);
// setRegionGroup(region, group)：按行政区 ID 或名称设置所属组；group 语义同 setActorGroup。
int scriptSetRegionGroup(core::World& world, core::ScriptCallContext& context);
// getRegionGroup(region)：返回行政区所属组 ID（未分组为 0）。
int scriptGetRegionGroup(core::World& world, core::ScriptCallContext& context);
// expandMap(direction[, tiles])：向 left/right/top/bottom 方向动态加载指定数量的地块。
int scriptExpandMap(core::World& world, core::ScriptCallContext& context);
// removeMapTile(direction[, tiles])：从 left/right/top/bottom 外圈删除地块，至少保留一行/列地块。
int scriptRemoveMapTile(core::World& world, core::ScriptCallContext& context);
// getMapSize() 返回 [cellsX, cellsZ]；getMapBounds() 返回 [originX, originZ, sizeX, sizeZ]；
// getMapTiles() 返回 [tilesX, tilesZ]；getMapTileSize() 返回 [tileCellsX, tileCellsZ]。
int scriptGetMapSize(core::World& world, core::ScriptCallContext& context);
int scriptGetMapBounds(core::World& world, core::ScriptCallContext& context);
int scriptGetMapTiles(core::World& world, core::ScriptCallContext& context);
int scriptGetMapTileSize(core::World& world, core::ScriptCallContext& context);

}  // namespace editor
}  // namespace cec
