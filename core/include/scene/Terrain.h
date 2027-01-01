#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "render/Mesh.h"

namespace cec {
namespace core {

enum class SculptMode { Raise = 0, Lower, Smooth, Flatten, Noise, Steepen, None = -1 };

CEC_CORE_API const char* sculptModeName(SculptMode mode);

// Height field terrain on the XZ plane; the grid can be offset and expanded in four directions.
class CEC_CORE_API Terrain {
public:
    Terrain();
    ~Terrain();

    int init(int cells_x, int cells_z, float cell_size);
    // 初始化指定网格并在世界空间放置到 (origin_x, origin_z) 起点的位置。
    int initWithOrigin(int cells_x, int cells_z, float cell_size, float origin_x, float origin_z);
    int destroy();

    int cellsX() const { return cells_x_; }
    int cellsZ() const { return cells_z_; }
    int vertsX() const { return cells_x_ + 1; }
    int vertsZ() const { return cells_z_ + 1; }
    float cellSize() const { return cell_size_; }
    float sizeX() const { return cells_x_ * cell_size_; }
    float sizeZ() const { return cells_z_ * cell_size_; }
    float originX() const { return origin_x_; }
    float originZ() const { return origin_z_; }
    // 调整网格在世界空间中的放置，不改变高度数据。
    void setOrigin(float origin_x, float origin_z);
    // 向四个方向扩充网格：左/右沿 X 轴负/正方向，上/下沿 Z 轴负/正方向。
    bool expand(int left, int right, int top, int bottom);
    // 从四个方向裁掉网格边条：左/右沿 X 轴，上/下沿 Z 轴；保留部分的世界坐标不变。
    bool shrink(int left, int right, int top, int bottom);
    // 单个地形单元格是否启用（删除地块后该块单元格为空置状态，不参与渲染与拾取）。
    bool cellActiveAt(int cx, int cz) const;
    bool isWorldCellActive(float wx, float wz) const;
    const std::vector<unsigned char>& cellActiveMask() const { return cell_active_; }
    bool setCellActiveMask(const std::vector<unsigned char>& mask);
    // 设置单元格矩形 [x0,x1) × [z0,z1) 的启用状态；空置单元格不会被构建进地形网格。
    void setCellsActive(int x0, int z0, int x1, int z1, bool active);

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
    float origin_x_ = 0.0f;
    float origin_z_ = 0.0f;
    std::vector<float> heights_;
    std::vector<unsigned char> cell_active_;
    Mesh mesh_;
    bool dirty_ = true;
    int version_ = 0;
};

}  // namespace core
}  // namespace cec
