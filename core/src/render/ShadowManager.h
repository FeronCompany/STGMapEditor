#pragma once

#include <array>
#include <map>
#include <utility>
#include <vector>

#include "render/SceneRenderer.h"

namespace cec {
namespace core {

struct MaterialAsset;

// 每个 Rasterizer 一份，缓存条目与本视口的物理深度图一一对应。
class ShadowManager {
public:
    static constexpr int kMaxLights = 4096;
    static constexpr int kLayersPerLight = 7;
    static constexpr int kSunMaps = 3;

    static bool usesCutout(const MaterialAsset* material, const MaterialSlot& slot);
    void begin(const World& world, const OrbitCamera& camera, ShadeEnv& env, bool force);
    void track(const Mesh& mesh, const std::vector<MeshInstance>& instances);
    void finishCasters();
    bool reuse(int layer, const Mat4& vp, int size);
    bool reused() const { return hit_; }
    bool isSolidTerrain(const Mesh& mesh) const {
        return active_ && terrain_mesh_ == &mesh && terrain_mask_.empty();
    }
    void commit(bool success);
    ShadowStats finish(const ShadeEnv& env);
    void invalidate();

private:
    struct Entry {
        Mat4 vp;
        unsigned long long owner = 0;
        int size = 0;
        bool valid = false;
        bool dirty = false;
        bool terrain_dirty = false;
        bool touched = false;
    };
    struct Caster {
        const Mesh* mesh;
        int revision;
        Mat4 model;
        Aabb bounds;
        std::string mask;
        Vec3 color;
        unsigned long long mesh_version;
        unsigned first_index;
        unsigned index_count;
        int front_winding;
        bool touched;
    };
    std::string maskKey(const MaterialSlot& slot) const;
    const MaterialLibrary* library_ = nullptr;
    unsigned long long library_revision_ = 0;
    std::string asset_root_;
    std::string terrain_mask_;
    const Mesh* terrain_mesh_ = nullptr;
    void dirty(const Aabb& bounds);
    void select(const OrbitCamera& camera, ShadeEnv& env);
    std::array<Entry, kSunMaps + kLocalShadowSlots * kLayersPerLight> entries_{};
    std::array<unsigned long long, kLocalShadowSlots> owners_{};
    using CasterKey = std::pair<unsigned long long, unsigned long long>;
    std::map<CasterKey, Caster> casters_;
    std::vector<float> heights_;
    size_t count_ = 0;
    unsigned long long generation_ = 0;
    int terrain_version_ = -1;
    int terrain_revision_ = -1;
    int grid_width_ = 0;
    float cell_size_ = 0.0f;
    float grid_origin_x_ = 0.0f;
    float grid_origin_z_ = 0.0f;
    int pending_ = -1;
    bool active_ = false, force_ = false, hit_ = false;
    ShadowStats stats_;
};

}  // namespace core
}  // namespace cec
