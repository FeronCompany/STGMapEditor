#include "editor/AssetThumbnailService.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "editor/EditorContext.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorDocument.h"
#include "editor/MaterialService.h"
#include "editor/TextureService.h"
#include "render/Camera.h"
#include "render/MaterialLibrary.h"
#include "render/Mesh.h"
#include "render/TextureAsset.h"
#include "scene/World.h"

namespace cec {
namespace editor {

namespace detail_asset_thumbnail {

unsigned long long hashBytes(unsigned long long seed, const void* data, size_t size) {
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) seed = (seed ^ bytes[i]) * 1099511628211ull;
    return seed;
}

unsigned long long hashString(unsigned long long seed, const std::string& text) {
    return hashBytes(seed, text.data(), text.size());
}

unsigned long long materialSignature(const core::MaterialAsset& material) {
    unsigned long long h = 1469598103934665603ull;
    h = hashString(h, material.name);
    const int blend = static_cast<int>(material.blend);
    const int shading = static_cast<int>(material.shading);
    h = hashBytes(h, &blend, sizeof(blend));
    h = hashBytes(h, &shading, sizeof(shading));
    h = hashBytes(h, &material.two_sided, sizeof(material.two_sided));
    h = hashBytes(h, &material.classic, sizeof(material.classic));
    for (const core::MaterialNode& node : material.graph.nodes) {
        h = hashBytes(h, &node.id, sizeof(node.id));
        h = hashString(h, node.type);
        h = hashString(h, node.name);
        const float value[4] = {node.value.x, node.value.y, node.value.z, node.value.w};
        h = hashBytes(h, value, sizeof(value));
        h = hashString(h, node.texture);
        h = hashBytes(h, &node.srgb, sizeof(node.srgb));
        h = hashBytes(h, &node.normal_map, sizeof(node.normal_map));
        h = hashBytes(h, &node.channel, sizeof(node.channel));
    }
    for (const core::MaterialLink& link : material.graph.links) {
        h = hashBytes(h, &link.from_node, sizeof(link.from_node));
        h = hashBytes(h, &link.from_pin, sizeof(link.from_pin));
        h = hashBytes(h, &link.to_node, sizeof(link.to_node));
        h = hashBytes(h, &link.to_pin, sizeof(link.to_pin));
        for (const core::Vec2& point : link.points) {
            const float xy[2] = {point.x, point.y};
            h = hashBytes(h, xy, sizeof(xy));
        }
    }
    return h;
}

}  // namespace detail_asset_thumbnail
using namespace detail_asset_thumbnail;

bool AssetThumbnailService::renderMaterial(const std::string& material_id, std::vector<unsigned char>* out_bgra) {
    if (!ctx_ || !out_bgra) return false;
    if (!rasterizer_) {
        rasterizer_ = std::make_unique<core::Rasterizer>();
        rasterizer_->setSharedDevice(ctx_->window.d3dDevice(), ctx_->window.d3dContext());
        rasterizer_->setMaterialPreviewMode(true);
        static const core::Mesh sphere = core::MeshBuilder::sphere(16, 10);
        mesh_ = &sphere;
    }
    if (!mesh_) return false;
    constexpr int kThumbSize = 24;
    constexpr int kThumbRender = 48;
    const core::Vec3 background(0.085f, 0.095f, 0.115f);
    frame_.resize(kThumbRender, kThumbRender);
    frame_.clear(background);
    core::OrbitCamera camera;
    camera.fov_y_deg = 38.0f;
    camera.yaw = -2.35f;
    camera.pitch = 0.35f;
    camera.focus(core::Vec3(0.0f, 0.85f, 0.0f), 2.6f);
    camera.setViewport(kThumbRender, kThumbRender);
    core::GraphicsSettings gfx;
    gfx.scale_percent = 100;
    gfx.aa = core::AntiAliasing::Off;
    gfx.sun = core::SunShadows::Off;
    gfx.local_shadow_limit = 0;
    gfx.fog = false;
    gfx.clouds = false;
    gfx.hdr = false;
    gfx.bloom = false;
    gfx.contact_shadows = false;
    gfx.indirect = false;
    gfx.reflections = false;
    core::ShadeEnv env;
    env.graphics = gfx;
    env.mode = core::RenderMode::Lit;
    env.eye = camera.position();
    env.material_library = &ctx_->materials.materials_;
    env.asset_root = ctx_->document.world_.asset_root;
    env.sun.enabled = true;
    env.sun.direction = core::normalize(core::Vec3(-0.45f, -0.85f, -0.35f));
    env.sun.color = core::Vec3(1.0f, 0.98f, 0.95f);
    env.sun.intensity = 1.8f;
    env.ambient_sky = core::Vec3(0.52f, 0.55f, 0.60f);
    env.ambient_ground = core::Vec3(0.32f, 0.33f, 0.36f);
    env.fog_color = background;
    env.fog_density = 0.0f;
    env.sky_zenith = background;
    env.sky_ground = background;
    env.sky_visible = false;
    env.sun_brightness = 0.0f;
    env.sun_disc_scale = 0.0f;
    env.sun_halo_scale = 0.0f;
    env.sun_halo_alpha = 0.0f;
    env.sun_rays = 0.0f;
    env.cloud_density = 0.0f;
    env.debug_light = -1;
    rasterizer_->begin(frame_, env, camera.view(), camera.projection());
    core::MeshInstance inst;
    inst.position = core::Vec3(0.0f, 0.85f, 0.0f);
    inst.scale = core::Vec3(1.6f);
    inst.albedo = core::Vec3(0.8f, 0.8f, 0.8f);
    inst.material.material_id = material_id;
    rasterizer_->drawInstancedMesh(*mesh_, std::vector<core::MeshInstance>{inst});
    rasterizer_->end();
    std::vector<unsigned char> big(static_cast<size_t>(kThumbRender) * kThumbRender * 4u, 255);
    if (rasterizer_->usingGpu()) {
        if (!rasterizer_->copyGpuCanvasTo(big.data(), kThumbRender, kThumbRender, 0, 0)) return false;
    } else {
        frame_.resolveToBgra(big.data(), kThumbRender, kThumbRender, 0, 0);
    }
    out_bgra->assign(static_cast<size_t>(kThumbSize) * kThumbSize * 4u, 0);
    const float radius = 4.0f;
    for (int y = 0; y < kThumbSize; ++y) {
        for (int x = 0; x < kThumbSize; ++x) {
            unsigned int sum[4] = {0, 0, 0, 0};
            for (int sy = 0; sy < 2; ++sy) {
                for (int sx = 0; sx < 2; ++sx) {
                    const unsigned char* p =
                        big.data() + (static_cast<size_t>(y * 2 + sy) * kThumbRender + (x * 2 + sx)) * 4u;
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                }
            }
            unsigned char* dst = out_bgra->data() + (static_cast<size_t>(y) * kThumbSize + x) * 4u;
            for (int c = 0; c < 4; ++c) dst[c] = static_cast<unsigned char>(sum[c] / 4u);
            const float fx = static_cast<float>(x) + 0.5f;
            const float fy = static_cast<float>(y) + 0.5f;
            const float dx = std::max(0.0f, std::max(radius - fx, fx - (static_cast<float>(kThumbSize) - radius)));
            const float dy = std::max(0.0f, std::max(radius - fy, fy - (static_cast<float>(kThumbSize) - radius)));
            if (dx * dx + dy * dy > radius * radius) dst[3] = 0;
        }
    }
    return true;
}

const AssetThumbnailService::Cache* AssetThumbnailService::materialThumbnail(const std::string& material_id,
                                                                             int* budget) {
    if (!ctx_) return nullptr;
    const core::MaterialAsset* asset = ctx_->materials.materials_.find(material_id);
    if (!asset) return nullptr;
    const unsigned long long signature = materialSignature(*asset);
    auto it = material_caches_.find(material_id);
    if (it == material_caches_.end() || it->second.signature != signature || it->second.bgra.empty()) {
        if (!budget || *budget <= 0) return nullptr;
        int image_id = 0;
        auto id_it = material_image_ids_.find(material_id);
        if (id_it != material_image_ids_.end()) {
            image_id = id_it->second;
        } else {
            image_id = next_material_image_id_++;
            material_image_ids_[material_id] = image_id;
        }
        const unsigned int old_version = it != material_caches_.end() ? it->second.version : 0u;
        std::vector<unsigned char> bgra;
        if (!renderMaterial(asset->id, &bgra)) return nullptr;
        Cache& cache = material_caches_[material_id];
        cache.image_id = image_id;
        cache.signature = signature;
        cache.version = old_version + 1u;
        cache.bgra = std::move(bgra);
        --(*budget);
        return &cache;
    }
    return &it->second;
}

const AssetThumbnailService::Cache* AssetThumbnailService::textureThumbnail(const std::string& relative_path,
                                                                            const std::string& absolute_path,
                                                                            int* budget) {
    auto it = texture_caches_.find(relative_path);
    if (it != texture_caches_.end()) {
        if (it->second.bgra.empty()) return nullptr;
        return &it->second;
    }
    if (!budget || *budget <= 0) return nullptr;
    Cache& cache = texture_caches_[relative_path];
    cache.version = 1;
    int image_id = 0;
    auto id_it = texture_image_ids_.find(relative_path);
    if (id_it != texture_image_ids_.end()) {
        image_id = id_it->second;
    } else {
        image_id = next_texture_image_id_++;
        texture_image_ids_[relative_path] = image_id;
    }
    cache.image_id = image_id;
    std::vector<unsigned char> rgba;
    int width = 0;
    int height = 0;
    std::string error;
    if (!core::loadTextureLayer(absolute_path, core::kTextureLayerColor, &rgba, &width, &height, &error) || width <= 0 ||
        height <= 0 || rgba.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 4u) {
        --(*budget);
        return nullptr;
    }
    constexpr int kTexThumb = 24;
    cache.bgra.assign(kTexThumb * kTexThumb * 4, 0);
    for (int y = 0; y < kTexThumb; ++y) {
        const int sy = std::min(height - 1, (y * height) / kTexThumb);
        for (int x = 0; x < kTexThumb; ++x) {
            const int sx = std::min(width - 1, (x * width) / kTexThumb);
            const unsigned char* src = rgba.data() + (static_cast<size_t>(sy) * static_cast<size_t>(width) + sx) * 4u;
            unsigned char* dst = cache.bgra.data() + (static_cast<size_t>(y) * kTexThumb + x) * 4u;
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = src[3];
        }
    }
    --(*budget);
    return &cache;
}

void AssetThumbnailService::pruneMaterials(const std::vector<std::string>& live_ids) {
    for (auto it = material_caches_.begin(); it != material_caches_.end();) {
        if (std::find(live_ids.begin(), live_ids.end(), it->first) == live_ids.end()) {
            it = material_caches_.erase(it);
        } else {
            ++it;
        }
    }
}

void AssetThumbnailService::pruneTextures(const std::vector<std::string>& live_paths) {
    for (auto it = texture_caches_.begin(); it != texture_caches_.end();) {
        if (std::find(live_paths.begin(), live_paths.end(), it->first) == live_paths.end()) {
            it = texture_caches_.erase(it);
        } else {
            ++it;
        }
    }
}

void AssetThumbnailService::clearTextureCache() { texture_caches_.clear(); }

}  // namespace editor
}  // namespace cec
