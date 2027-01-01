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

MaterialService::Context::Context(EditorContext& ctx)
    :       document(ctx.document),
      status(ctx.status),
      workbenches(ctx.workbenches) {}

void MaterialService::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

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

void MaterialService::createProjectTerrainMaterial() {
    if (ctx_->document.project_path_.empty()) {
        ctx_->status.setStatusTransient(pick("请先保存项目后再新建材质", "Save the project before creating materials"),
                                        3.0f);
        return;
    }
    const core::MaterialAsset* default_terrain = materials_.find("builtin:terrain_default");
    if (!default_terrain) {
        ctx_->status.setStatusTransient(pick("默认地形材质不存在", "Default terrain material is unavailable"), 3.0f);
        return;
    }
    std::string name;
    for (int i = 1; i < 10000; ++i) {
        name = "TerrainMaterial" + std::to_string(i);
        if (!materials_.findProject(name) && !materials_.findInstance(name)) break;
    }
    core::MaterialAsset material = *default_terrain;
    material.id = "project:" + name;
    material.name = name;
    material.is_instance = false;
    material.base_material_id.clear();
    material.instance_overrides.clear();
    material.instance_texture_overrides.clear();
    material.material_class = core::kTerrainMaterialClassKey;
    if (materials_.saveProjectMaterial(material, materialResourceDir()) != 0) {
        ctx_->status.setStatusTransient(pick("新建地形材质失败：无法写入材质目录",
                                             "Failed to write terrain material file"),
                                        3.0f);
        return;
    }
    ctx_->status.setStatusTransient(pick("已参考默认地形材质创建地形材质",
                                         "Terrain material created from the default terrain material"),
                                    3.0f);
    ctx_->workbenches.openMaterialEditor(material.id);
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
    for (int i = 2; i < 10000 && (materials_.findProject(name) || materials_.findInstance(name)); ++i) {
        name = base + "_Copy" + std::to_string(i);
    }
    core::MaterialAsset copy = *source;
    copy.name = name;
    copy.id = "project:" + name;
    copy.is_instance = false;
    copy.base_material_id.clear();
    copy.instance_overrides.clear();
    copy.instance_texture_overrides.clear();
    if (materials_.saveProjectMaterial(copy, materialResourceDir()) != 0) return std::string();
    return copy.id;
}

std::string MaterialService::createMaterialInstance(const std::string& source_material_id) {
    if (ctx_->document.project_path_.empty()) {
        ctx_->status.setStatusTransient(pick("请先保存项目后再创建材质实例", "Save the project before creating instances"),
                                        3.0f);
        return std::string();
    }
    const core::MaterialAsset* source = materials_.find(source_material_id);
    if (!source) {
        ctx_->status.setStatusTransient(pick("基础材质不存在", "Base material not found"), 3.0f);
        return std::string();
    }
    if (source->is_instance) {
        ctx_->status.setStatusTransient(pick("不能基于材质实例再创建实例", "Cannot create an instance from another instance"),
                                        3.0f);
        return std::string();
    }
    std::string name = source->name + "_Inst";
    for (int i = 2; i < 10000 && (materials_.findProject(name) || materials_.findInstance(name)); ++i) {
        name = source->name + "_Inst" + std::to_string(i);
    }
    core::MaterialAsset instance = *source;
    instance.name = name;
    instance.id = "instance:" + name;
    instance.is_instance = true;
    instance.base_material_id = source->id;
    instance.instance_overrides.clear();
    instance.instance_texture_overrides.clear();
    if (materials_.saveProjectMaterial(instance, materialResourceDir()) != 0) {
        ctx_->status.setStatusTransient(pick("创建材质实例失败：无法写入材质目录", "Failed to save material instance"),
                                        3.0f);
        return std::string();
    }
    ctx_->status.setStatusTransient(pick("已创建材质实例", "Material instance created"), 3.0f);
    return instance.id;
}

void MaterialService::deleteProjectMaterial(const std::string& material_id) {
    if (materials_.isReadOnly(material_id)) return;
    const core::MaterialAsset* material = materials_.find(material_id);
    if (!material) return;
    std::vector<std::string> removed_ids;
    std::vector<std::string> derived_instance_names;
    if (!material->is_instance) {
        for (const core::MaterialAsset* instance : materials_.instanceMaterials()) {
            if (instance && instance->base_material_id == material_id) {
                derived_instance_names.push_back(instance->name);
            }
        }
    }
    const std::string material_name = material->name;
    const bool was_instance = material->is_instance;
    const std::string resource_dir = materialResourceDir();
    if (materials_.deleteProjectMaterial(material_name, resource_dir) != 0) return;
    removed_ids.push_back(material_id);
    for (const std::string& instance_name : derived_instance_names) {
        const core::MaterialAsset* instance = materials_.findInstance(instance_name);
        const std::string instance_id = instance ? instance->id : ("instance:" + instance_name);
        materials_.deleteProjectMaterial(instance_name, resource_dir);
        removed_ids.push_back(instance_id);
    }
    core::World& world = ctx_->document.world_;
    for (const std::string& removed_id : removed_ids) {
        for (const std::shared_ptr<core::Actor>& actor : world.actors()) {
            if (!actor) continue;
            for (const std::shared_ptr<core::Component>& component : actor->components()) {
                if (!component) continue;
                if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component.get())) {
                    for (int i = 0; i < mesh->materialSlotCount(); ++i) {
                        core::MaterialSlot* slot = mesh->materialSlot(i);
                        if (slot && slot->material_id == removed_id) {
                            slot->material_id = "builtin:default";
                            slot->clearOverrides();
                        }
                    }
                }
            }
        }
        // 地形多材质槽：被删除材质的槽回退为内置默认材质（底色槽回退为内置地形材质）。
        for (int i = 0; i < world.terrainMaterials().slotCount(); ++i) {
            core::MaterialSlot& slot = world.terrainMaterials().slots()[static_cast<size_t>(i)];
            if (slot.material_id == removed_id) {
                slot.material_id = i == 0 ? "builtin:terrain_default" : "builtin:default";
                slot.clearOverrides();
            }
        }
        ctx_->workbenches.resetMaterialEditorForDeletedMaterial(removed_id);
    }
    ctx_->status.setStatusTransient(was_instance ? pick("已删除材质实例", "Material instance deleted")
                                                 : pick("已删除材质", "Material deleted"),
                                    3.0f);
}

int MaterialService::referenceCountInCurrentMap(const std::string& material_id) const {
    if (!ctx_ || material_id.empty()) return 0;
    int count = 0;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            const auto* mesh = dynamic_cast<const core::StaticMeshComponent*>(component.get());
            if (!mesh) continue;
            for (int i = 0; i < mesh->materialSlotCount(); ++i) {
                const core::MaterialSlot* slot = mesh->materialSlot(i);
                if (slot && slot->material_id == material_id) ++count;
            }
        }
    }
    for (const core::MaterialSlot& slot : ctx_->document.world_.terrainMaterials().slots()) {
        if (slot.material_id == material_id) ++count;
    }
    return count;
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
    // 地形多材质槽：同步更新所有引用旧材质 id 的槽。
    for (core::MaterialSlot& slot : world.terrainMaterials().slots()) {
        if (slot.material_id == old_id) slot.material_id = new_id;
    }
    materials_.updateInstanceBaseIds(old_id, new_id, materialResourceDir());
}

}  // namespace editor
}  // namespace cec
