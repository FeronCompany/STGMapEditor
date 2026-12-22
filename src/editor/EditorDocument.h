#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "editor/ProjectModule.h"
#include "scene/Project.h"
#include "scene/World.h"

namespace cec {
namespace editor {

struct EditorContext;

// 编辑器文档：世界、项目、地图存取、类工厂与类模板覆盖同步。
class EditorDocument {
public:
    core::World world_;
    core::Project project_;
    ProjectModule project_module_;
    std::string project_path_;
    unsigned long long class_definition_revision_ = 0;

    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    core::World& world() { return world_; }
    const core::World& world() const { return world_; }
    core::Project& project() { return project_; }
    const core::Project& project() const { return project_; }
    std::string& projectPath() { return project_path_; }
    const std::string& projectPath() const { return project_path_; }
    core::AxisMode axisMode() const { return project_.axisMode(); }
    void setAxisModeIndex(int index);
    void setDefaultMapIndex(int index);

    void initDefaultProject();
    void syncActiveMap();
    void resetAfterWorldLoaded();
    bool loadMapIntoWorld(int index);
    void switchMap(int index);
    void createNewMap();
    void deleteActiveMap();
    void renameActiveMap(const std::string& name);
    bool saveProjectToFile(const std::string& path);
    void loadProjectResourcesFor(const std::filesystem::path& project_dir, const core::Project& project,
                                 std::string* out_error);
    std::shared_ptr<core::Actor> createActorForClass(const std::string& type_key);
    void applyClassTemplateToInstances(const std::string& type_key, const core::Actor& class_template,
                                       bool apply_defaults = true);
    std::shared_ptr<core::Actor> createActorForClassImpl(const std::string& type_key, bool legacy_actor_mapping);
    void syncProjectClassOverridesToInstances(const std::filesystem::path& project_dir, bool apply_defaults);
    std::vector<std::string> collectClassSubclasses(const std::string& type_key) const;
    void deleteClassesByTypeKeys(const std::vector<std::string>& type_keys);
    void packageProject();
    void reloadProjectResources();
    bool loadProjectFromFile(const std::string& path, const std::string& preferred_map = std::string());
    void saveProject();
    bool saveProjectAsName(const std::string& parent_dir, const std::string& name);
    void newProject();

private:
    EditorContext* ctx_ = nullptr;
};

}  // namespace editor
}  // namespace cec