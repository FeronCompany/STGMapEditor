#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "render/TextureAsset.h"

namespace cec {
namespace editor {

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

// 纹理资产服务：导入图片为固定 .pdtexture、枚举纹理、生成法线/粗糙度贴图、改名并同步下游引用。
class TextureService {
public:
    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }

    // 纹理目录（相对工程根目录，如 data/textures）与绝对目录。
    std::string textureRelativeDir() const;
    std::string textureResourceDir() const;
    std::filesystem::path absolutePath(const std::string& relative_path) const;
    bool exists(const std::string& relative_path) const;

    // 导入图片文件并转为固定 .pdtexture，返回相对路径（失败返回空并写 error）。
    std::string importTexture(const std::string& source_path, std::string* error);
    // 列出工程纹理目录下全部 .pdtexture。
    std::vector<TextureAssetEntry> listTextures() const;
    bool loadAsset(const std::string& relative_path, core::TextureAssetData* out, std::string* error) const;
    bool saveAsset(const std::string& relative_path, const core::TextureAssetData& data, std::string* error) const;

    // 自动生成法线贴图/粗糙度贴图并写回所属 .pdtexture。
    bool generateNormalMap(const std::string& relative_path, float strength, std::string* error);
    bool generateRoughnessMap(const std::string& relative_path, std::string* error);
    // 纹理改名：重命名文件并更新材质文件、场景/项目/脚本中的全部下游引用。
    bool renameTexture(const std::string& relative_path, const std::string& new_name, std::string* error);
    // 纹理列表版本：导入/改名/生成贴图后递增，供浏览器刷新列表。
    unsigned long long revision() const { return revision_; }

private:
    std::string projectRoot() const;
    std::string resourceDirName() const;
    void replaceWorldReferences(const std::string& old_path, const std::string& new_path);
    void rewriteProjectTextFiles(const std::string& old_path, const std::string& new_path) const;

    EditorContext* ctx_ = nullptr;
    unsigned long long revision_ = 1;
};

}  // namespace editor
}  // namespace cec
