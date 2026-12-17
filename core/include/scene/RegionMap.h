#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "render/Mesh.h"

namespace cec {
namespace core {

class Terrain;

struct RegionInfo {
    int id = 0;
    std::string name;
    Vec3 color = Vec3(1.0f);
    bool visible = true;
};

// Administrative division layer painted on top of the terrain grid.
class CEC_CORE_API RegionMap {
public:
    RegionMap();
    ~RegionMap();

    int init(int cells_x, int cells_z);
    int destroy();

    int cellsX() const { return cells_x_; }
    int cellsZ() const { return cells_z_; }

    int createRegion(const std::string& name, const Vec3& color);
    int createRegionAuto(const std::string& name);
    // 删除指定行政区（id=0 保留）；划归该区域的格子重置为 0。返回是否删除成功。
    bool removeRegion(int id);
    const std::vector<RegionInfo>& regions() const { return regions_; }
    std::vector<RegionInfo>& regions() { return regions_; }
    const RegionInfo* find(int id) const;

    int regionAt(int cx, int cz) const;
    int paintWorld(const Terrain& terrain, const Vec3& center, float radius, int region_id);

    int cellCount(int region_id) const;
    float areaOf(const Terrain& terrain, int region_id) const;

    void markDirty() { dirty_ = true; }
    void rebuildIfDirty(const Terrain& terrain);
    // 鼠标悬停高亮的行政区（0 表示不高亮），高亮蒙版在 rebuildIfDirty 中按需生成。
    void setHighlightRegion(int region_id);
    int highlightRegion() const { return highlight_region_; }
    const float* highlightMask() const { return highlight_mask_.empty() ? nullptr : highlight_mask_.data(); }
    int highlightRevision() const { return highlight_revision_; }
    // 地面着色层：预乘 RGBA 的覆盖图（已做边界模糊）。
    // 渲染时由着色器逐像素采样，直接调制地表反照率——不存在独立几何，
    // 因此无论地形多陡、地图多大都**不可能穿模**，代价也与边界复杂度无关。
    const Vec4* overlayTexels() const { return overlay_.empty() ? nullptr : overlay_.data(); }
    // 到本区边界的距离场（世界单位，0 = 正好在边界上）。
    // 用于「拉近时只在边界带内着色，越靠近边界越浓」的渐变。
    const float* overlayDistance() const { return overlay_distance_.empty() ? nullptr : overlay_distance_.data(); }
    int overlayWidth() const { return overlay_w_; }
    int overlayHeight() const { return overlay_h_; }
    // 边界折线（已平滑、已贴地采样）：由渲染端按屏幕空间等宽线绘制。
    struct BorderLoop {
        std::vector<Vec3> points;
        bool closed = true;
        Vec3 color = Vec3(1.0f);
        int region_id = 0;  // 用于判断哪一侧是区内（色带只向区内铺开）
    };
    const std::vector<BorderLoop>& borderLoops() const { return border_loops_; }
    // 边界光带（宽 2 m、贴地、与区块同色）
    const Mesh& borderMesh() const { return border_mesh_; }
    static constexpr float kBorderWidth = 2.0f;

    const std::vector<int>& cells() const { return cells_; }
    void setCells(const std::vector<int>& cells);

    static Vec3 paletteColor(int index);

private:
    void rebuild(const Terrain& terrain);
    // 把格子归属烘焙成「预乘 RGBA 覆盖图」，并做两次盒式模糊让边界平滑。
    void buildOverlay(float origin_x, float origin_z, float cell_size);
    void buildBorderStrip(const Terrain& terrain, float width);
    void overlayBlur(int radius);
    void buildOverlayDistance(float origin_x, float origin_z, float cell_size);
    void buildHighlightMask();
    void blurHighlightMask(int radius);

    int cells_x_ = 0;
    int cells_z_ = 0;
    std::vector<int> cells_;
    std::vector<RegionInfo> regions_;
    std::vector<Vec4> overlay_;            // RGB = 区块色，A = 覆盖度（已平滑）
    std::vector<float> overlay_distance_;  // 到最近边界的距离（世界单位）
    int overlay_w_ = 0;
    int overlay_h_ = 0;

    std::vector<BorderLoop> border_loops_;
    Mesh border_mesh_;
    bool dirty_ = true;
    int built_terrain_version_ = -1;  // 上次建模时的地形版本（地形变了必须重建，否则覆盖层会穿模/悬空）
    int highlight_region_ = 0;
    int highlight_built_region_ = -1;
    int highlight_revision_ = 0;
    std::vector<float> highlight_mask_;
};

}  // namespace core
}  // namespace cec
