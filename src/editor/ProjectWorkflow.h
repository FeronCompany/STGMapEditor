#pragma once

#include <optional>
#include <filesystem>
#include <string>

namespace cec {
namespace editor {
  class IDialogHost;
  class EditorDocument;
  class EditorHistory;
  class InteractionController;
  class MaterialService;
  class PlacementController;
  class SelectionState;
  class EditorSession;
  class EditorStatus;
  class SunSkyController;
  class ToolState;
  struct EditorViewState;
  class IWorkbenchRuntime;
  class IWorkbenchHost;

struct EditorContext;

// 项目工作流：跨服务编排项目打开/保存/新建/打包/资源重载与地图切换。
class ProjectWorkflow {
public:
    void bindContext(EditorContext& ctx);
    bool loadMapIntoWorld(int index);
    void switchMap(int index);
    void createNewMap();
    void deleteActiveMap();
    void renameActiveMap(const std::string& name);
    void resetAfterWorldLoaded();
    void saveProject();
    bool saveProjectAsName(const std::string& parent_dir, const std::string& name);
    void newProject();
    void packageProject();
    void reloadProjectResources();
    bool loadProjectFromFile(const std::string& path);
    // 仅更新项目文件中的焦点地图、视口显示状态和相机等元数据，不写地图场景资源。
    void persistEditorMetadata();

private:
    bool packageBuildProjectRuntime(const std::filesystem::path& project_dir, std::string* error);
    void packageCopyVcRuntime(const std::filesystem::path& exe_dir, const std::filesystem::path& out_dir, bool* ok,
                              std::string* error);
    bool packageCopyRuntimeFiles(const std::filesystem::path& exe_dir, const std::filesystem::path& out_dir,
                                 const std::filesystem::path& package_name,
                                 const std::filesystem::path& runtime_src, std::string* error);
    bool packageCopyProjectContent(const std::filesystem::path& project_dir, const std::filesystem::path& out_dir,
                                   std::string* error);
    bool packageWriteRuntimeConfig(const std::filesystem::path& out_dir, const std::filesystem::path& runtime_src,
                                   const std::string& project_stem, std::string* error);
    struct Context {
        IDialogHost& dialogs;
        EditorDocument& document;
        EditorHistory& history;
        InteractionController& interaction;
        MaterialService& materials;
        PlacementController& placement;
        SelectionState& selection;
        EditorSession& session;
        EditorStatus& status;
        SunSkyController& sun_sky;
        ToolState& tool;
        EditorViewState& view;
        IWorkbenchRuntime& workbench_runtime;
        IWorkbenchHost& workbenches;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec