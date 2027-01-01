#pragma once

#include <optional>
#include <string>

#include "render/MaterialLibrary.h"

namespace cec {
namespace editor {
  class EditorDocument;
  class EditorStatus;
  class IWorkbenchHost;

struct EditorContext;

// 材质库与项目材质增删改、引用同步。
class MaterialService {
public:
    core::MaterialLibrary materials_;

    void bindContext(EditorContext& ctx);
    core::MaterialLibrary& library() { return materials_; }
    const core::MaterialLibrary& library() const { return materials_; }

    std::string materialResourceDir() const;
    void reloadMaterials();
    void createProjectMaterial();
    // 以默认地形材质为模板创建继承自地形材质类的项目材质。
    void createProjectTerrainMaterial();
    std::string duplicateMaterialToProject(const std::string& source_id);
    // 基于基础材质创建材质实例并保存到项目材质实例目录，返回实例 id（失败为空）。
    std::string createMaterialInstance(const std::string& source_material_id);
    void deleteProjectMaterial(const std::string& material_id);
    // 统计当前地图中引用该材质的材质槽数量（组件全部槽位与地形多材质槽）。
    int referenceCountInCurrentMap(const std::string& material_id) const;
    void renameMaterialReferences(const std::string& old_id, const std::string& new_id);

private:
    struct Context {
        EditorDocument& document;
        EditorStatus& status;
        IWorkbenchHost& workbenches;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec
