#pragma once

#include <string>

#include "render/MaterialLibrary.h"

namespace cec {
namespace editor {

struct EditorContext;

// 材质库与项目材质增删改、引用同步。
class MaterialService {
public:
    core::MaterialLibrary materials_;

    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    core::MaterialLibrary& library() { return materials_; }
    const core::MaterialLibrary& library() const { return materials_; }

    std::string materialResourceDir() const;
    void reloadMaterials();
    void createProjectMaterial();
    std::string duplicateMaterialToProject(const std::string& source_id);
    // 基于基础材质创建材质实例并保存到项目材质实例目录，返回实例 id（失败为空）。
    std::string createMaterialInstance(const std::string& source_material_id);
    void deleteProjectMaterial(const std::string& material_id);
    void renameMaterialReferences(const std::string& old_id, const std::string& new_id);

private:
    EditorContext* ctx_ = nullptr;
};

}  // namespace editor
}  // namespace cec