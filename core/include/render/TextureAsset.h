#pragma once

#include <string>
#include <vector>

#include "Export.h"

namespace cec {
namespace core {

// .pdtexture 内嵌层索引：基础颜色 / 法线 / 粗糙度。
enum TextureLayer { kTextureLayerColor = 0, kTextureLayerNormal = 1, kTextureLayerRoughness = 2 };

// 纹理资产数据：固定 RGBA8、行主序、左上原点；法线/粗糙度层为空表示尚未生成。
struct TextureAssetData {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> pixels;
    std::vector<unsigned char> normal_pixels;
    std::vector<unsigned char> roughness_pixels;

    bool hasNormal() const { return !normal_pixels.empty(); }
    bool hasRoughness() const { return !roughness_pixels.empty(); }
};

// 纹理资产文件头信息（用于列表预览与校验，不读取像素）。
struct TextureAssetHeader {
    int width = 0;
    int height = 0;
    bool has_normal = false;
    bool has_roughness = false;
};

// 导入纹理固定后缀。
CEC_CORE_API const char* textureAssetExtension();

// 使用系统 WIC 解码图片文件为 RGBA8（与材质渲染读取的原始图片格式解耦）。
CEC_CORE_API bool decodeImageFile(const std::string& path, std::vector<unsigned char>* out_rgba, int* out_width,
                                  int* out_height, std::string* error);

// 写入/读取固定格式 .pdtexture 纹理资产（保存成功后自动递增纹理资产内容版本）。
CEC_CORE_API bool saveTextureAsset(const std::string& path, const TextureAssetData& data, std::string* error);
CEC_CORE_API bool loadTextureAsset(const std::string& path, TextureAssetData* out, std::string* error);
CEC_CORE_API bool readTextureAssetHeader(const std::string& path, TextureAssetHeader* out, std::string* error);
// 读取指定层 RGBA8 像素；层不存在、文件无效或尺寸超限返回 false。
CEC_CORE_API bool loadTextureLayer(const std::string& path, int layer, std::vector<unsigned char>* out_rgba,
                                   int* out_width, int* out_height, std::string* error);

// 由基础颜色层自动生成法线贴图/粗糙度贴图（输出 RGBA8，尺寸与基础层一致）。
CEC_CORE_API void generateNormalMapPixels(const unsigned char* rgba, int width, int height, float strength,
                                          std::vector<unsigned char>* out_rgba);
CEC_CORE_API void generateRoughnessMapPixels(const unsigned char* rgba, int width, int height,
                                             std::vector<unsigned char>* out_rgba);

// 解析纹理引用：支持 "xxx.pdtexture#normal" 与 "xxx.pdtexture#roughness" 层后缀。
CEC_CORE_API void splitTextureReference(const std::string& reference, std::string* out_path, int* out_layer);
// 引用是否指向导入后的 .pdtexture 纹理资产。
CEC_CORE_API bool isTextureAssetReference(const std::string& reference);
// 引用路径替换：old_path 匹配时替换路径并保留层后缀；未匹配返回 false。
CEC_CORE_API bool replaceTextureReference(const std::string& reference, const std::string& old_path,
                                          const std::string& new_path, std::string* out_reference);

// 纹理资产内容版本：导入/保存/生成贴图后递增，渲染缓存据此重新加载。
CEC_CORE_API unsigned long long textureAssetRevision();
CEC_CORE_API void invalidateTextureAssets();

}  // namespace core
}  // namespace cec
