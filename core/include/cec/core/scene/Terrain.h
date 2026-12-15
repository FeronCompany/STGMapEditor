#pragma once

#include <string>
#include <vector>

#include "cec/core/Export.h"
#include "cec/core/math/Math.h"
#include "cec/core/render/Mesh.h"

namespace cec {
namespace core {

enum class SculptMode { Raise = 0, Lower, Smooth, Flatten, Noise };

CEC_CORE_API const char* sculptModeName(SculptMode mode);

// Height field terrain on the XZ plane, centred on the world origin.
class CEC_CORE_API Terrain {
public:
    Terrain();
    ~Terrain();

    int init(int cells_x, int cells_z, float cell_size);
    int destroy();

    int cellsX() const { return cells_x_; }
    int cellsZ() const { return cells_z_; }
    int vertsX() const { return cells_x_ + 1; }
    int vertsZ() const { return cells_z_ + 1; }
    float cellSize() const { return cell_size_; }
    float sizeX() const { return cells_x_ * cell_size_; }
    float sizeZ() const { return cells_z_ * cell_size_; }

    void reset(float height = 0.0f);
    void generateHills(float amplitude, int seed);

    float heightAt(int vx, int vz) const;
    void setHeightAt(int vx, int vz, float h);

    // Bilinear sample of the height field at a world position.
    float worldHeight(float wx, float wz) const;
    Vec3 normalAt(int vx, int vz) const;
    // 任意世界位置的法线。
    Vec3 normalAtWorld(float wx, float wz) const;

    bool raycast(const Ray& ray, Vec3* out_hit) const;

    // Applies a brush stroke. Returns the number of modified vertices.
    int sculpt(const Vec3& center, float radius, float strength, SculptMode mode, float flatten_target = 0.0f);

    const Mesh& renderMesh() const { return mesh_; }
    void markDirty() { dirty_ = true; }
    bool dirty() const { return dirty_; }
    void rebuildIfDirty();

    const std::vector<float>& heights() const { return heights_; }
    void setHeights(const std::vector<float>& heights);
    float maxHeight() const;
    float minHeight() const;

    // 每次高度变化都会 +1：依赖地形形状的派生数据（如行政区覆盖层）据此判断是否需要重建。
    int version() const { return version_; }

private:
    void rebuild();

    int cells_x_ = 0;
    int cells_z_ = 0;
    float cell_size_ = 1.0f;
    std::vector<float> heights_;
    Mesh mesh_;
    bool dirty_ = true;
    int version_ = 0;
};

}  // namespace core
}  // namespace cec
