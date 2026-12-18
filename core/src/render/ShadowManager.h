#pragma once

#include <array>
#include <vector>

#include "render/SceneRenderer.h"

namespace cec {
namespace core {

// 每个 Rasterizer 一份，缓存条目与本视口的物理深度图一一对应。
class ShadowManager {
public:
    static constexpr int kMaxLights = 4096;
    static constexpr int kLayersPerLight = 7;
    static constexpr int kSunMaps = 3;

    void begin(const World& world, const OrbitCamera& camera, ShadeEnv& env, bool force);
    void track(const Mesh& mesh, const std::vector<MeshInstance>& instances);
    void finishCasters();
    bool reuse(int layer, const Mat4& vp, int size);
    bool reused() const { return hit_; }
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
        Vec3 position, rotation, scale;
        Aabb bounds;
        float cutoff;
        std::string mask;
    };
    void dirty(const Aabb& bounds);
    void select(const OrbitCamera& camera, ShadeEnv& env);
    std::array<Entry, kSunMaps + kLocalShadowSlots * kLayersPerLight> entries_{};
    std::array<unsigned long long, kLocalShadowSlots> owners_{};
    std::vector<Caster> casters_;
    std::vector<float> heights_;
    size_t count_ = 0;
    unsigned long long generation_ = 0;
    int terrain_version_ = -1;
    int terrain_revision_ = -1;
    int grid_width_ = 0;
    float cell_size_ = 0.0f;
    int pending_ = -1;
    bool active_ = false, force_ = false, hit_ = false;
    ShadowStats stats_;
};

}  // namespace core
}  // namespace cec
