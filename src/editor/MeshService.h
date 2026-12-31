#pragma once

#include <optional>
#include <filesystem>
#include <string>
#include <vector>

#include "render/MeshAsset.h"
#include "render/SkeletalAnimationAsset.h"
#include "render/SkeletalMeshAsset.h"

namespace cec {
namespace editor {
  class EditorDocument;

struct EditorContext;

// 已导入静态网格体条目：路径相对工程根目录，display_name 为不含后缀的网格名。
struct MeshAssetEntry {
    std::string relative_path;
    std::string display_name;
    unsigned int vertex_count = 0;
    unsigned int index_count = 0;
    unsigned int triangle_count = 0;
    unsigned int part_count = 0;
    unsigned int material_count = 0;
};

// 已导入骨骼网格体条目。
struct SkeletalMeshAssetEntry {
    std::string relative_path;
    std::string display_name;
    unsigned int vertex_count = 0;
    unsigned int triangle_count = 0;
    unsigned int joint_count = 0;
};

// 已导入骨骼动作条目：一个资产可包含多个动作片段。
struct AnimationAssetEntry {
    std::string relative_path;
    std::string display_name;
    unsigned int clip_count = 0;
    unsigned int joint_count = 0;
    float total_duration = 0.0f;
};

// 模型导入结果：GLB 只产生静态网格体，FBX 可同时产生静态网格体、骨骼网格体与骨骼动作。
struct ModelImportResult {
    std::vector<std::string> static_meshes;
    std::vector<std::string> skeletal_meshes;
    std::vector<std::string> animations;
    std::vector<std::string> warnings;
};

// 网格体资产服务：把 GLB / FBX 导入为统一的静态网格体、骨骼网格体与骨骼动作资产并枚举。
class MeshService {
public:
    void bindContext(EditorContext& ctx);

    // 网格体目录（相对工程根目录，如 data/meshes）与绝对目录。
    std::string meshRelativeDir() const;
    std::string meshResourceDir() const;
    std::string skeletalMeshRelativeDir() const;
    std::string skeletalMeshResourceDir() const;
    std::string animationRelativeDir() const;
    std::string animationResourceDir() const;
    std::filesystem::path absolutePath(const std::string& relative_path) const;
    bool exists(const std::string& relative_path) const;

    // 解码并校验 GLB 静态网格源文件。
    bool decodeImportMesh(const std::string& source_path, core::MeshAsset* out_data, std::string* error) const;
    // 为导入网格生成不冲突的目标相对路径（不写文件）。
    std::string makeUniqueMeshPath(const std::string& source_path) const;
    // 写入统一 .pdmesh 文件并递增网格列表版本。
    bool commitAsset(const std::string& relative_path, const core::MeshAsset& data, std::string* error);
    // 导入 GLB 文件并转为固定 .pdmesh，返回相对路径（失败返回空并写 error）。
    std::string importMesh(const std::string& source_path, std::string* error);
    // 导入 GLB 或 FBX 模型，返回首个产物路径并填充全部产物列表（失败返回空并写 error）。
    std::string importModel(const std::string& source_path, ModelImportResult* out, std::string* error);
    // 导入 FBX，拆分为 .pdmesh / .pdskel / .pdanim 资产（失败返回空并写 error）。
    std::string importFbxModel(const std::string& source_path, ModelImportResult* out, std::string* error);
    // 将程序化生成的网格体写入工程网格目录，返回不冲突的项目相对路径（失败返回空并写 error）。
    std::string createGeneratedMesh(const std::string& base_name, const core::MeshAsset& data, std::string* error);
    // 保存静态网格体编辑器对默认碰撞体/默认材质等资产设置的修改，并刷新已加载的引用组件。
    bool saveEditedMesh(const std::string& relative_path, const core::MeshAsset& data, std::string* error);
    // 列出工程网格目录下全部 .pdmesh。
    std::vector<MeshAssetEntry> listMeshes() const;
    std::vector<SkeletalMeshAssetEntry> listSkeletalMeshes() const;
    std::vector<AnimationAssetEntry> listAnimations() const;
    bool loadAsset(const std::string& relative_path, core::MeshAsset* out, std::string* error) const;
    bool loadSkeletalAsset(const std::string& relative_path, core::SkeletalMeshData* out,
                           std::string* error) const;
    bool loadAnimationAsset(const std::string& relative_path, core::SkeletalAnimationAsset* out,
                            std::string* error) const;
    // 统计当前地图中引用该静态网格体/骨骼网格体/骨骼动作的组件数量。
    int staticMeshReferenceCount(const std::string& relative_path) const;
    int skeletalMeshReferenceCount(const std::string& relative_path) const;
    int animationReferenceCount(const std::string& relative_path) const;
    // 删除项目网格体/骨骼网格体/骨骼动作文件，并清理当前地图中的对应引用。
    bool deleteMeshAsset(const std::string& relative_path, std::string* error);
    bool deleteSkeletalMeshAsset(const std::string& relative_path, std::string* error);
    bool deleteAnimationAsset(const std::string& relative_path, std::string* error);
    // 网格列表版本：导入后递增，供浏览器刷新列表。
    unsigned long long revision() const { return revision_; }

private:
    std::string projectRoot() const;
    std::string resourceDirName() const;
    // 为指定资源目录生成不冲突的目标相对路径（不写文件）。
    std::string makeUniquePath(const std::string& relative_dir, const std::string& resource_dir,
                               const std::string& extension, const std::string& source_stem) const;

    struct Context {
        EditorDocument& document;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
    unsigned long long revision_ = 1;
};

}  // namespace editor
}  // namespace cec
