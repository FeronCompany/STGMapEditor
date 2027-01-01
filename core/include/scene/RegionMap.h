#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "render/Mesh.h"
#include "scene/Group.h"

namespace cec {
namespace core {

class Terrain;

struct RegionInfo {
    int id = 0;
    std::string name;
    Vec3 color = Vec3(1.0f);
    bool visible = true;
    int group_id = 0;  // 所属组 ID；0 表示未分组。
};

// 行政区边缘线显示方式：按行政区逐一绘制，或把同组行政区合并后只绘制组边界（如国家边界）。
enum class RegionEdgeMode { Region = 0, Group = 1 };

// Administrative division layer painted on top of the terrain grid.
class CEC_CORE_API RegionMap {
public:
    RegionMap();
    ~RegionMap();

    int init(int cells_x, int cells_z);
    // 向四个方向扩充行政区格网，新增格继承相邻边界格的归属。
    bool expand(int left, int right, int top, int bottom);
    // 从四个方向裁掉行政区格网边条；裁切后不再包含任何格子的行政区会被彻底移除，跨边界行政区保留剩余部分。
    bool shrink(int left, int right, int top, int bottom);
    // 清除单元格矩形 [x0,x1) × [z0,z1) 的行政区归属；失去全部格子的行政区会被彻底移除。
    void clearCellsRect(int x0, int z0, int x1, int z1);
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
    // groups 为当前的组定义（用于按组边缘线的组颜色）；旧调用可传空。
    void rebuildIfDirty(const Terrain& terrain, const std::vector<GroupInfo>* groups = nullptr);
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
        int region_id = 0;  // 按行政区绘制时用于判断哪一侧是区内（色带只向区内铺开）
        int group_id = 0;   // 按组绘制时为组 ID，用于判断哪一侧属于该组
    };
    const std::vector<BorderLoop>& borderLoops() const { return border_loops_; }
    // 按组显示时，同组行政区之间的窄虚线内部边界网格（仅组模式生成）。
    const Mesh& groupInternalBorderMesh() const { return group_internal_border_mesh_; }
    // 逐行政区轮廓（始终按行政区拆分），用于悬停高亮及覆盖层距离场，不受边缘线显示模式影响。
    const std::vector<BorderLoop>& regionBorderLoops() const { return region_border_loops_; }
    RegionEdgeMode edgeMode() const { return edge_mode_; }
    void setEdgeMode(RegionEdgeMode mode) {
        if (edge_mode_ == mode) return;
        edge_mode_ = mode;
        markDirty();
    }
    // 当前显示模式下行政区的显示色：组模式使用所属组颜色，否则使用行政区自身颜色。
    Vec3 regionDisplayColor(int region_id) const;
    // 边界光带（宽 2 m、贴地、与区块同色）
    const Mesh& borderMesh() const { return border_mesh_; }
    static constexpr float kBorderWidth = 2.0f;

    const std::vector<int>& cells() const { return cells_; }
    void setCells(const std::vector<int>& cells);

    static Vec3 paletteColor(int index);

private:
    void rebuild(const Terrain& terrain, const std::vector<GroupInfo>* groups);
    // 把格子归属烘焙成「预乘 RGBA 覆盖图」，并做两次盒式模糊让边界平滑。
    void buildOverlay(float origin_x, float origin_z, float cell_size);
    void buildBorderStrip(const Terrain& terrain, float width);
    void buildBorderStripFor(const Terrain& terrain, const std::vector<BorderLoop>& loops, float width,
                             float dash_length, float gap_length, Mesh* out);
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
    std::vector<BorderLoop> region_border_loops_;
    std::vector<BorderLoop> group_internal_border_loops_;
    Mesh border_mesh_;
    Mesh group_internal_border_mesh_;
    std::unordered_map<int, Vec3> group_colors_;
    RegionEdgeMode edge_mode_ = RegionEdgeMode::Region;
    bool dirty_ = true;
    int built_terrain_version_ = -1;  // 上次建模时的地形版本（地形变了必须重建，否则覆盖层会穿模/悬空）
    int highlight_region_ = 0;
    int highlight_built_region_ = -1;
    int highlight_revision_ = 0;
    std::vector<float> highlight_mask_;
};

}  // namespace core
}  // namespace cec
