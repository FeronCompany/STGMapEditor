#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "render/Rasterizer.h"

namespace cec {
namespace core {
struct Mesh;
}
namespace editor {

struct EditorViewContext;

// 内容浏览器缩略图缓存：生成并保存材质、纹理的小图，控制每帧生成预算。
class AssetThumbnailService {
public:
    struct Cache {
        int image_id = 0;
        unsigned long long signature = 0;
        unsigned int version = 0;
        std::vector<unsigned char> bgra;
    };

    void bindContext(const EditorViewContext& ctx) { ctx_ = &ctx; }

    // 按每帧预算取得材质缩略图；首次或内容变化时生成，预算不足时返回空。
    const Cache* materialThumbnail(const std::string& material_id, int* budget);
    // 按每帧预算取得纹理缩略图；首次生成，预算不足时返回空。
    const Cache* textureThumbnail(const std::string& relative_path, const std::string& absolute_path, int* budget);
    // 清理已不存在资产对应的缩略图缓存。
    void pruneMaterials(const std::vector<std::string>& live_ids);
    void pruneTextures(const std::vector<std::string>& live_paths);
    void clearTextureCache();

private:
    bool renderMaterial(const std::string& material_id, std::vector<unsigned char>* out_bgra);

    const EditorViewContext* ctx_ = nullptr;
    std::map<std::string, Cache> material_caches_;
    std::map<std::string, int> material_image_ids_;
    int next_material_image_id_ = 1;
    std::map<std::string, Cache> texture_caches_;
    std::map<std::string, int> texture_image_ids_;
    int next_texture_image_id_ = 100000;
    std::unique_ptr<core::Rasterizer> rasterizer_;
    core::FrameBuffer frame_;
    const core::Mesh* mesh_ = nullptr;
};

}  // namespace editor
}  // namespace cec
