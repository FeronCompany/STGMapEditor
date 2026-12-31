#pragma once

namespace cec {
namespace core {
  class Win32Window;
}
}

#include <optional>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "editor/ProjectModule.h"
#include "scene/Project.h"
#include "scene/World.h"

namespace cec {
namespace editor {
  class EditorHistory;
  class ProjectWorkflow;
  class EditorStatus;
  struct EditorViewState;
  class IWorkbenchRuntime;

struct EditorContext;

// 编辑器文档：世界、项目、地图存取、类工厂与类模板覆盖同步。
class EditorDocument {
public:
    core::World world_;
    core::Project project_;
    ProjectModule project_module_;
    std::string project_path_;
    unsigned long long class_definition_revision_ = 0;

    void bindContext(EditorContext& ctx);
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
    void chooseMeshAsset(core::StaticMeshComponent& mesh);
    void chooseSkeletalMeshAsset(core::SkeletalMeshComponent& mesh);
    void chooseAnimationAsset(core::SkeletalMeshComponent& mesh);
    void syncActiveMap();
    bool saveProjectToFile(const std::string& path);
    void loadProjectResourcesFor(const std::filesystem::path& project_dir, const core::Project& project,
                                 std::string* out_error, bool* out_module_registration_failed = nullptr);
    std::shared_ptr<core::Actor> createActorForClass(const std::string& type_key);
    void applyClassTemplateToInstances(const std::string& type_key, const core::Actor& class_template,
                                       bool apply_defaults = true);
    std::shared_ptr<core::Actor> createActorForClassImpl(const std::string& type_key, bool legacy_actor_mapping);
    void syncProjectClassOverridesToInstances(const std::filesystem::path& project_dir, bool apply_defaults);
    std::vector<std::string> collectClassSubclasses(const std::string& type_key) const;
    void deleteClassesByTypeKeys(const std::vector<std::string>& type_keys);

private:
    void finalizeClassDeletion(bool removed_any, bool removed_project_cpp, const std::string& primary_display,
                               std::string error);
    struct Context {
        EditorHistory& history;
        ProjectWorkflow& project_workflow;
        EditorStatus& status;
        EditorViewState& view;
        core::Win32Window& window;
        IWorkbenchRuntime& workbench_runtime;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec
