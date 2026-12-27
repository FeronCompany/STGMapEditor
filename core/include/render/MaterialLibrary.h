#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "render/Material.h"

namespace cec {
namespace core {

// 材质库：内置只读材质（随 DLL 内嵌）+ 项目材质（<资源目录>/materials/*.mat）。
class CEC_CORE_API MaterialLibrary {
public:
    MaterialLibrary();

    void ensureBuiltins();
    void clearProject();
    // 扫描并加载项目材质目录；缺失目录视为空库并返回 0。
    int loadProject(const std::string& resource_dir);
    // 保存/创建项目材质文本文件；成功返回 0。
    int saveProjectMaterial(const MaterialAsset& material, const std::string& resource_dir);
    int deleteProjectMaterial(const std::string& name, const std::string& resource_dir);
    int renameProjectMaterial(const std::string& old_name, const std::string& new_name,
                              const std::string& resource_dir);
    int renameProjectInstance(const std::string& old_name, const std::string& new_name,
                              const std::string& resource_dir);
    // 项目材质重命名后同步更新基于它创建的材质实例引用。
    void updateInstanceBaseIds(const std::string& old_id, const std::string& new_id,
                               const std::string& resource_dir);
    // 纹理改名后批量替换材质/实例中的贴图引用（保留 #normal/#roughness 层后缀），写回变更材质并返回替换数量。
    int replaceTextureReferences(const std::string& old_path, const std::string& new_path,
                                 const std::string& resource_dir);
    // 清除材质/实例中对指定纹理资产的贴图引用（节点贴图清空、实例贴图覆盖项移除），写回变更材质并返回清理数量。
    int clearTextureReferences(const std::string& old_path, const std::string& resource_dir);

    const MaterialAsset* find(const std::string& id) const;
    const MaterialAsset* findBuiltin(const std::string& key) const;
    const MaterialAsset* findProject(const std::string& name) const;
    const MaterialAsset* findInstance(const std::string& name) const;
    MaterialAsset* findMutable(const std::string& id);
    std::vector<const MaterialAsset*> builtinMaterials() const;
    std::vector<const MaterialAsset*> projectMaterials() const;
    std::vector<const MaterialAsset*> instanceMaterials() const;
    std::vector<std::string> projectMaterialNames() const;

    bool isBuiltin(const std::string& id) const;
    bool isInstance(const std::string& id) const;
    bool isReadOnly(const std::string& id) const;
    // 材质内容编辑后调用，通知依赖方（渲染缓存/浏览器）刷新。
    void touch() { ++revision_; }
    unsigned long long revision() const { return revision_; }
    const std::string& resourceDir() const { return resource_dir_; }
    static std::string materialsDir(const std::string& resource_dir);

private:
    std::vector<MaterialAsset> builtins_;
    std::vector<MaterialAsset> project_;
    std::vector<MaterialAsset> instances_;
    std::string resource_dir_;
    unsigned long long revision_ = 1;
};

// 内置材质常量单例（无项目库时渲染器回退使用）。
CEC_CORE_API const MaterialLibrary& builtinMaterialLibrary();

}  // namespace core
}  // namespace cec
