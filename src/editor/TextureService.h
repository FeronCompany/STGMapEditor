#pragma once

#include <optional>
#include <filesystem>
#include <string>
#include <vector>

#include "render/TextureAsset.h"

namespace cec {
namespace editor {
  class EditorDocument;
  class MaterialService;
  class IWorkbenchHost;

struct EditorContext;

// 已导入纹理条目：路径相对工程根目录，display_name 为不含后缀的纹理名。
struct TextureAssetEntry {
    std::string relative_path;
    std::string display_name;
    int width = 0;
    int height = 0;
    bool has_normal = false;
    bool has_roughness = false;
};

// 纹理导入模式：压缩模式自动拉伸为正方形可直接保存；裁剪模式保留原比例，需手动裁剪为正方形后才能保存。
enum class TextureImportMode { CompressSquare = 0, ManualCrop = 1 };

// 纹理资产服务：导入图片为固定 .pdtexture、枚举纹理、生成法线/粗糙度贴图、改名并同步下游引用。
class TextureService {
public:
    void bindContext(EditorContext& ctx);

    // 纹理目录（相对工程根目录，如 data/textures）与绝对目录。
    std::string textureRelativeDir() const;
    std::string textureResourceDir() const;
    std::filesystem::path absolutePath(const std::string& relative_path) const;
    bool exists(const std::string& relative_path) const;

    // 解码导入图片：压缩模式会立即把非正方形拉伸为正方形；裁剪模式保留原始比例。
    bool decodeImportImage(const std::string& source_path, TextureImportMode mode, core::TextureAssetData* out_data,
                           std::string* error) const;
    // 为导入图片生成不冲突的目标相对路径（不写文件）。
    std::string makeUniqueTexturePath(const std::string& source_path) const;
    // 写入/覆盖纹理资产文件并刷新纹理版本与材质。
    bool commitAsset(const std::string& relative_path, const core::TextureAssetData& data, std::string* error);
    // 删除未完成保存的纹理文件（用于撤回裁剪模式下的待保存导入）。
    void discardTextureFile(const std::string& relative_path);
    // 导入图片文件并转为固定 .pdtexture，返回相对路径（失败返回空并写 error）。
    std::string importTexture(const std::string& source_path, TextureImportMode mode, std::string* error);
    // 列出工程纹理目录下全部 .pdtexture。
    std::vector<TextureAssetEntry> listTextures() const;
    bool loadAsset(const std::string& relative_path, core::TextureAssetData* out, std::string* error) const;
    bool saveAsset(const std::string& relative_path, const core::TextureAssetData& data, std::string* error) const;
    // 统计材质库中引用该纹理的材质数量（项目材质与材质实例）。
    int referenceCountInMaterials(const std::string& relative_path) const;
    // 删除纹理文件并清除材质库中的贴图引用、关闭对应纹理编辑器。
    bool deleteAsset(const std::string& relative_path, std::string* error);

    // 自动生成法线贴图/粗糙度贴图并写回所属 .pdtexture。
    bool generateNormalMap(const std::string& relative_path, float strength, std::string* error);
    bool generateRoughnessMap(const std::string& relative_path, std::string* error);
    // 调整纹理尺寸（从原始像素母版重采样，缩小后再放大不丢失细节）。
    bool resizeTexture(const std::string& relative_path, int width, int height, std::string* error);
    // 非正方形纹理处理：crop=true 居中裁剪为正方形，false 非等比拉伸变形为正方形。
    bool makeTextureSquare(const std::string& relative_path, bool crop, std::string* error);
    // 按归一化选区裁剪纹理并写回所属 .pdtexture。
    bool cropTexture(const std::string& relative_path, float u0, float v0, float u1, float v1, std::string* error);
    // 重新导入图片并覆盖已有纹理文件（保持原路径与名称）。
    bool reimportTexture(const std::string& relative_path, const std::string& source_path, TextureImportMode mode,
                         std::string* error);
    // 纹理改名：重命名文件并更新材质文件、场景/项目/脚本中的全部下游引用。
    bool renameTexture(const std::string& relative_path, const std::string& new_name, std::string* error);
    // 纹理列表版本：导入/改名/生成贴图后递增，供浏览器刷新列表。
    unsigned long long revision() const { return revision_; }

private:
    std::string projectRoot() const;
    std::string resourceDirName() const;
    void replaceWorldReferences(const std::string& old_path, const std::string& new_path);
    void rewriteProjectTextFiles(const std::string& old_path, const std::string& new_path) const;

    struct Context {
        EditorDocument& document;
        MaterialService& materials;
        IWorkbenchHost& workbenches;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
    unsigned long long revision_ = 1;
};

}  // namespace editor
}  // namespace cec
