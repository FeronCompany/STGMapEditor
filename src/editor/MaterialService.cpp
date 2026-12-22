#include "editor/MaterialService.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorStatus.h"

#include <filesystem>
#include <string>
#include <vector>

#include "scene/Actor.h"
#include "scene/MaterialSlot.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace editor {

std::string MaterialService::materialResourceDir() const {
    if (ctx_->document.project_path_.empty()) return std::string();
    const std::filesystem::path project_dir = std::filesystem::u8path(ctx_->document.project_path_).parent_path();
    const std::string res =
        ctx_->document.project_.resourceDirectory().empty() ? std::string("data")
                                                           : ctx_->document.project_.resourceDirectory();
    return (project_dir / std::filesystem::u8path(res)).u8string();
}

void MaterialService::reloadMaterials() {
    const std::string dir = materialResourceDir();
    if (dir.empty()) {
        materials_.clearProject();
    } else {
        materials_.loadProject(dir);
    }
}

void MaterialService::createProjectMaterial() {
    if (ctx_->document.project_path_.empty()) {
        ctx_->status.setStatusTransient(pick("请先保存项目后再新建材质", "Save the project before creating materials"),
                                        3.0f);
        return;
    }
    std::string name;
    for (int i = 1; i < 10000; ++i) {
        name = "Material" + std::to_string(i);
        if (!materials_.findProject(name)) break;
    }
    const core::MaterialAsset material = core::createDefaultMaterial("project:" + name, name);
    if (materials_.saveProjectMaterial(material, materialResourceDir()) != 0) {
        ctx_->status.setStatusTransient(pick("新建材质失败：无法写入材质目录", "Failed to write material file"), 3.0f);
        return;
    }
    ctx_->workbenches.openMaterialEditor("project:" + name);
}

std::string MaterialService::duplicateMaterialToProject(const std::string& source_id) {
    if (ctx_->document.project_path_.empty()) {
        ctx_->status.setStatusTransient(pick("请先保存项目后再复制材质", "Save the project before duplicating materials"),
                                        3.0f);
        return std::string();
    }
    const core::MaterialAsset* source = materials_.find(source_id);
    if (!source) return std::string();
    std::string base = source->name.empty() ? std::string("Material") : source->name;
    if (base.rfind("builtin:", 0) == 0) base = "Material";
    std::string name = base + "_Copy";
    for (int i = 2; i < 10000 && materials_.findProject(name); ++i) {
        name = base + "_Copy" + std::to_string(i);
    }
    core::MaterialAsset copy = *source;
    copy.name = name;
    copy.id = "project:" + name;
    if (materials_.saveProjectMaterial(copy, materialResourceDir()) != 0) return std::string();
    return copy.id;
}

void MaterialService::deleteProjectMaterial(const std::string& material_id) {
    if (materials_.isReadOnly(material_id)) return;
    const core::MaterialAsset* material = materials_.findProject(material_id);
    if (!material) return;
    const std::string name = material->name;
    if (materials_.deleteProjectMaterial(name, materialResourceDir()) != 0) return;
    core::World& world = ctx_->document.world_;
    for (const std::shared_ptr<core::Actor>& actor : world.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            if (!component) continue;
            if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component.get())) {
                if (mesh->material.material_id == material_id) {
                    mesh->material.material_id = "builtin:default";
                    mesh->material.clearOverrides();
                }
            }
        }
    }
    if (world.terrainMaterial().material_id == material_id) {
        world.terrainMaterial().material_id = "builtin:terrain";
        world.terrainMaterial().clearOverrides();
    }
    ctx_->workbenches.resetMaterialEditorForDeletedMaterial(material_id);
    ctx_->status.setStatusTransient(pick("已删除材质", "Material deleted"), 3.0f);
}

void MaterialService::renameMaterialReferences(const std::string& old_id, const std::string& new_id) {
    core::World& world = ctx_->document.world_;
    for (const std::shared_ptr<core::Actor>& actor : world.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            if (!component) continue;
            if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component.get())) {
                if (mesh->material.material_id == old_id) mesh->material.material_id = new_id;
            }
        }
    }
    if (world.terrainMaterial().material_id == old_id) world.terrainMaterial().material_id = new_id;
}

}  // namespace editor
}  // namespace cec