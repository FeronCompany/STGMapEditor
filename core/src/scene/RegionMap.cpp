#include "scene/RegionMap.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "diagnostics/Log.h"
#include "scene/Terrain.h"

namespace cec {
namespace core {

namespace detail_regionmap {

struct ContourSegment {
    Vec3 a;
    Vec3 b;
};

// 0.02 m 量化，用来把 marching squares 的共享端点合并成同一条折线。
uint64_t pointKey(float x, float z) {
    const int64_t ix = static_cast<int64_t>(std::llround(x * 50.0f)) + (1 << 24);
    const int64_t iz = static_cast<int64_t>(std::llround(z * 50.0f)) + (1 << 24);
    return (static_cast<uint64_t>(ix) << 32) | static_cast<uint64_t>(iz);
}

// 在「格子中心」网格上跑 marching squares，得到沿格子边界的等值线片段。
// 采样网格向外多扩一圈（越界视为「非本行政区」），这样贴着地图边缘的行政区
// 也能得到闭合轮廓，而不是一条开口折线。
void buildContourSegments(const std::vector<int>& cells, int cx, int cz, int id, float ox, float oz, float cell,
                          std::vector<ContourSegment>* out) {
    auto cellId = [&](int x, int z) -> int {
        if (x < 0 || z < 0 || x >= cx || z >= cz) return 0;
        return cells[static_cast<size_t>(z) * cx + x];
    };

    for (int z = -1; z < cz; ++z) {
        for (int x = -1; x < cx; ++x) {
            const bool tl = cellId(x, z) == id;
            const bool tr = cellId(x + 1, z) == id;
            const bool br = cellId(x + 1, z + 1) == id;
            const bool bl = cellId(x, z + 1) == id;
            const int code = (tl ? 1 : 0) | (tr ? 2 : 0) | (br ? 4 : 0) | (bl ? 8 : 0);
            if (code == 0 || code == 15) continue;

            const float x0 = ox + (static_cast<float>(x) + 0.5f) * cell;
            const float z0 = oz + (static_cast<float>(z) + 0.5f) * cell;
            const float x1 = x0 + cell;
            const float z1 = z0 + cell;
            const Vec3 top((x0 + x1) * 0.5f, 0.0f, z0);
            const Vec3 right(x1, 0.0f, (z0 + z1) * 0.5f);
            const Vec3 bottom((x0 + x1) * 0.5f, 0.0f, z1);
            const Vec3 left(x0, 0.0f, (z0 + z1) * 0.5f);

            auto add = [&](const Vec3& s, const Vec3& e) { out->push_back(ContourSegment{s, e}); };

            switch (code) {
                case 1: add(left, top); break;
                case 2: add(top, right); break;
                case 3: add(left, right); break;
                case 4: add(right, bottom); break;
                case 5: add(left, top); add(right, bottom); break;
                case 6: add(top, bottom); break;
                case 7: add(left, bottom); break;
                case 8: add(bottom, left); break;
                case 9: add(top, bottom); break;
                case 10: add(top, right); add(bottom, left); break;
                case 11: add(right, bottom); break;
                case 12: add(left, right); break;
                case 13: add(top, right); break;
                case 14: add(left, top); break;
                default: break;
            }
        }
    }
}

// 把散乱片段连成折线，返回折线列表与「是否闭合」标记。
void linkSegments(const std::vector<ContourSegment>& segs, std::vector<std::vector<Vec3>>* loops,
                  std::vector<bool>* closed_flags) {
    std::unordered_map<uint64_t, std::vector<std::pair<int, int>>> adj;
    adj.reserve(segs.size() * 2);
    for (int i = 0; i < static_cast<int>(segs.size()); ++i) {
        adj[pointKey(segs[i].a.x, segs[i].a.z)].push_back({i, 0});
        adj[pointKey(segs[i].b.x, segs[i].b.z)].push_back({i, 1});
    }

    std::vector<bool> used(segs.size(), false);
    for (int i = 0; i < static_cast<int>(segs.size()); ++i) {
        if (used[i]) continue;
        used[i] = true;
        std::vector<Vec3> poly{segs[i].a, segs[i].b};

        auto extend = [&](bool forward) {
            bool grew = true;
            while (grew) {
                grew = false;
                const Vec3& end = forward ? poly.back() : poly.front();
                auto it = adj.find(pointKey(end.x, end.z));
                if (it == adj.end()) return;
                for (const auto& entry : it->second) {
                    int seg_index = entry.first;
                    if (used[seg_index]) continue;
                    used[seg_index] = true;
                    const Vec3& other = (entry.second == 0) ? segs[seg_index].b : segs[seg_index].a;
                    if (forward) {
                        poly.push_back(other);
                    } else {
                        poly.insert(poly.begin(), other);
                    }
                    grew = true;
                    break;
                }
            }
        };
        extend(true);
        extend(false);

        bool closed = poly.size() > 3 && pointKey(poly.front().x, poly.front().z) == pointKey(poly.back().x, poly.back().z);
        if (closed) poly.pop_back();
        loops->push_back(std::move(poly));
        closed_flags->push_back(closed);
    }
}

// 均匀抽稀：平滑后的曲线点很密（每 0.2~0.3 m 一个），填充/边框都不需要这么高的采样率。
// 保留最小间距 min_dist，既减少三角形数量，又不会看出折线感。
std::vector<Vec3> decimateLoop(const std::vector<Vec3>& pts, float min_dist) {
    if (pts.size() < 4) return pts;
    const float min2 = min_dist * min_dist;
    std::vector<Vec3> out;
    out.reserve(pts.size());
    out.push_back(pts.front());
    for (size_t i = 1; i < pts.size(); ++i) {
        Vec3 d = pts[i] - out.back();
        if (dot(d, d) >= min2) out.push_back(pts[i]);
    }
    if (out.size() > 3) {
        Vec3 d = out.front() - out.back();
        if (dot(d, d) < min2 * 0.25f) out.pop_back();
    }
    return out;
}

// Chaikin 角点切割：把格子网格产生的直角锯齿磨成平滑曲线。
std::vector<Vec3> chaikin(const std::vector<Vec3>& pts, bool closed, int iterations) {
    std::vector<Vec3> current = pts;
    for (int pass = 0; pass < iterations; ++pass) {
        const size_t n = current.size();
        if (n < 3) break;
        std::vector<Vec3> next;
        next.reserve(n * 2);
        if (closed) {
            for (size_t i = 0; i < n; ++i) {
                const Vec3& p = current[i];
                const Vec3& q = current[(i + 1) % n];
                next.push_back(p * 0.75f + q * 0.25f);
                next.push_back(p * 0.25f + q * 0.75f);
            }
        } else {
            next.push_back(current.front());
            for (size_t i = 0; i + 1 < n; ++i) {
                const Vec3& p = current[i];
                const Vec3& q = current[i + 1];
                next.push_back(p * 0.75f + q * 0.25f);
                next.push_back(p * 0.25f + q * 0.75f);
            }
            next.push_back(current.back());
        }
        current.swap(next);
    }
    return current;
}

}  // namespace detail_regionmap
using namespace detail_regionmap;

RegionMap::RegionMap() = default;

RegionMap::~RegionMap() { destroy(); }

Vec3 RegionMap::paletteColor(int index) {
    static const Vec3 kPalette[10] = {
        Vec3(0.91f, 0.36f, 0.34f), Vec3(0.34f, 0.62f, 0.92f), Vec3(0.96f, 0.74f, 0.28f),
        Vec3(0.42f, 0.80f, 0.45f), Vec3(0.76f, 0.46f, 0.90f), Vec3(0.30f, 0.82f, 0.80f),
        Vec3(0.95f, 0.55f, 0.72f), Vec3(0.62f, 0.72f, 0.36f), Vec3(0.85f, 0.62f, 0.40f),
        Vec3(0.55f, 0.60f, 0.78f)};
    return kPalette[((index % 10) + 10) % 10];
}

int RegionMap::init(int cells_x, int cells_z) {
    if (cells_x < 2 || cells_z < 2) return -1;
    cells_x_ = cells_x;
    cells_z_ = cells_z;
    cells_.assign(static_cast<size_t>(cells_x) * cells_z, 0);
    regions_.clear();
    regions_.push_back(RegionInfo{0, "None", Vec3(0.0f), true});
    border_loops_.clear();
    region_border_loops_.clear();
    group_internal_border_loops_.clear();
    border_mesh_.clear();
    group_internal_border_mesh_.clear();
    group_colors_.clear();
    edge_mode_ = RegionEdgeMode::Region;
    dirty_ = true;
    LOG_FILE_INFO("region map ready {}x{} cells", cells_x, cells_z);
    return 0;
}

bool RegionMap::expand(int left, int right, int top, int bottom) {
    if (cells_x_ <= 0 || cells_z_ <= 0 || left < 0 || right < 0 || top < 0 || bottom < 0) return false;
    if (left == 0 && right == 0 && top == 0 && bottom == 0) return true;
    const int old_cells_x = cells_x_;
    const int old_cells_z = cells_z_;
    const int new_cells_x = old_cells_x + left + right;
    const int new_cells_z = old_cells_z + top + bottom;
    std::vector<int> next(static_cast<size_t>(new_cells_x) * static_cast<size_t>(new_cells_z), 0);
    for (int z = 0; z < new_cells_z; ++z) {
        const int oz = std::clamp(z - top, 0, old_cells_z - 1);
        for (int x = 0; x < new_cells_x; ++x) {
            const int ox = std::clamp(x - left, 0, old_cells_x - 1);
            next[static_cast<size_t>(z) * static_cast<size_t>(new_cells_x) + static_cast<size_t>(x)] =
                cells_[static_cast<size_t>(oz) * static_cast<size_t>(old_cells_x) + static_cast<size_t>(ox)];
        }
    }
    cells_x_ = new_cells_x;
    cells_z_ = new_cells_z;
    cells_ = std::move(next);
    dirty_ = true;
    return true;
}

bool RegionMap::shrink(int left, int right, int top, int bottom) {
    if (cells_x_ <= 0 || cells_z_ <= 0 || left < 0 || right < 0 || top < 0 || bottom < 0) return false;
    if (left == 0 && right == 0 && top == 0 && bottom == 0) return true;
    const long long new_cells_x = static_cast<long long>(cells_x_) - left - right;
    const long long new_cells_z = static_cast<long long>(cells_z_) - top - bottom;
    if (new_cells_x < 2 || new_cells_z < 2) return false;
    const int old_cells_x = cells_x_;
    const int new_x = static_cast<int>(new_cells_x);
    const int new_z = static_cast<int>(new_cells_z);
    std::vector<int> next(static_cast<size_t>(new_x) * static_cast<size_t>(new_z), 0);
    std::unordered_set<int> present;
    for (int z = 0; z < new_z; ++z) {
        const int oz = z + top;
        for (int x = 0; x < new_x; ++x) {
            const int ox = x + left;
            const int id = cells_[static_cast<size_t>(oz) * static_cast<size_t>(old_cells_x) + static_cast<size_t>(ox)];
            next[static_cast<size_t>(z) * static_cast<size_t>(new_x) + static_cast<size_t>(x)] = id;
            if (id > 0) present.insert(id);
        }
    }
    cells_x_ = new_x;
    cells_z_ = new_z;
    cells_ = std::move(next);
    regions_.erase(std::remove_if(regions_.begin(), regions_.end(),
                                  [&](const RegionInfo& info) { return info.id > 0 && present.count(info.id) == 0; }),
                   regions_.end());
    if (highlight_region_ > 0 && present.count(highlight_region_) == 0) {
        highlight_region_ = 0;
        highlight_built_region_ = -1;
        highlight_mask_.clear();
        ++highlight_revision_;
    }
    dirty_ = true;
    return true;
}

void RegionMap::clearCellsRect(int x0, int z0, int x1, int z1) {
    if (cells_x_ <= 0 || cells_z_ <= 0) return;
    x0 = std::clamp(x0, 0, cells_x_);
    x1 = std::clamp(x1, 0, cells_x_);
    z0 = std::clamp(z0, 0, cells_z_);
    z1 = std::clamp(z1, 0, cells_z_);
    if (x0 >= x1 || z0 >= z1) return;
    for (int z = z0; z < z1; ++z) {
        for (int x = x0; x < x1; ++x) {
            cells_[static_cast<size_t>(z) * static_cast<size_t>(cells_x_) + static_cast<size_t>(x)] = 0;
        }
    }
    std::unordered_set<int> present;
    for (int id : cells_) {
        if (id > 0) present.insert(id);
    }
    regions_.erase(std::remove_if(regions_.begin(), regions_.end(),
                                  [&](const RegionInfo& info) { return info.id > 0 && present.count(info.id) == 0; }),
                   regions_.end());
    if (highlight_region_ > 0 && present.count(highlight_region_) == 0) {
        highlight_region_ = 0;
        highlight_built_region_ = -1;
        highlight_mask_.clear();
        ++highlight_revision_;
    }
    dirty_ = true;
}

int RegionMap::destroy() {
    cells_.clear();
    regions_.clear();
    border_loops_.clear();
    region_border_loops_.clear();
    group_internal_border_loops_.clear();
    border_mesh_.clear();
    group_internal_border_mesh_.clear();
    group_colors_.clear();
    return 0;
}

int RegionMap::createRegion(const std::string& name, const Vec3& color) {
    int id = 1;
    for (const RegionInfo& r : regions_) id = std::max(id, r.id + 1);
    RegionInfo info;
    info.id = id;
    info.name = name;
    info.color = color;
    regions_.push_back(info);
    markDirty();
    return id;
}

namespace detail_regionmap {

Vec3 autoColorFromHue(float hue_deg, float saturation, float value) {
    float h = std::fmod(hue_deg, 360.0f);
    if (h < 0.0f) h += 360.0f;
    const float c = value * saturation;
    const float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
    const float m = value - c;
    float r = 0.0f, g = 0.0f, b = 0.0f;
    if (h < 60.0f) {
        r = c; g = x;
    } else if (h < 120.0f) {
        r = x; g = c;
    } else if (h < 180.0f) {
        g = c; b = x;
    } else if (h < 240.0f) {
        g = x; b = c;
    } else if (h < 300.0f) {
        r = x; b = c;
    } else {
        r = c; b = x;
    }
    return Vec3(r + m, g + m, b + m);
}

}  // namespace detail_regionmap

int RegionMap::createRegionAuto(const std::string& name) {
    auto used = [&](const Vec3& color) {
        for (const RegionInfo& r : regions_) {
            if (r.id == 0) continue;
            if (length(r.color - color) < 0.06f) return true;
        }
        return false;
    };

    const int next_index = static_cast<int>(regions_.size()) - 1;
    for (int k = 0; k < 10; ++k) {
        const Vec3 candidate = paletteColor(next_index + k);
        if (!used(candidate)) return createRegion(name, candidate);
    }
    for (int k = 0; k < 96; ++k) {
        const float hue = std::fmod(37.0f * static_cast<float>(next_index + k) + 17.0f, 360.0f);
        const Vec3 candidate = autoColorFromHue(hue, 0.62f + 0.05f * static_cast<float>(k % 3), 0.88f);
        if (!used(candidate)) return createRegion(name, candidate);
    }
    return createRegion(name, paletteColor(next_index));
}

bool RegionMap::removeRegion(int id) {
    if (id == 0) return false;
    auto it = std::find_if(regions_.begin(), regions_.end(),
                           [id](const RegionInfo& r) { return r.id == id; });
    if (it == regions_.end()) return false;
    regions_.erase(it);
    for (int& cell : cells_) {
        if (cell == id) cell = 0;
    }
    if (highlight_region_ == id) highlight_region_ = 0;
    markDirty();
    return true;
}

const RegionInfo* RegionMap::find(int id) const {
    for (const RegionInfo& r : regions_) {
        if (r.id == id) return &r;
    }
    return nullptr;
}

int RegionMap::regionAt(int cx, int cz) const {
    if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) return 0;
    return cells_[static_cast<size_t>(cz) * cells_x_ + cx];
}

int RegionMap::paintWorld(const Terrain& terrain, const Vec3& center, float radius, int region_id) {
    if (cells_.empty() || radius <= 0.0f) return 0;

    float gx = (center.x - terrain.originX()) / terrain.cellSize();
    float gz = (center.z - terrain.originZ()) / terrain.cellSize();
    float gr = radius / terrain.cellSize();

    int x0 = std::max(0, static_cast<int>(std::floor(gx - gr)));
    int x1 = std::min(cells_x_ - 1, static_cast<int>(std::ceil(gx + gr)));
    int z0 = std::max(0, static_cast<int>(std::floor(gz - gr)));
    int z1 = std::min(cells_z_ - 1, static_cast<int>(std::ceil(gz + gr)));

    int painted = 0;
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            float dx = (static_cast<float>(x) + 0.5f) - gx;
            float dz = (static_cast<float>(z) + 0.5f) - gz;
            if (dx * dx + dz * dz > gr * gr) continue;
            int& cell = cells_[static_cast<size_t>(z) * cells_x_ + x];
            if (cell != region_id) {
                cell = region_id;
                ++painted;
            }
        }
    }
    if (painted > 0) dirty_ = true;
    return painted;
}

int RegionMap::cellCount(int region_id) const {
    int count = 0;
    for (int id : cells_) {
        if (id == region_id) ++count;
    }
    return count;
}

float RegionMap::areaOf(const Terrain& terrain, int region_id) const {
    return static_cast<float>(cellCount(region_id)) * terrain.cellSize() * terrain.cellSize();
}

void RegionMap::setCells(const std::vector<int>& cells) {
    if (cells.size() != cells_.size()) return;
    cells_ = cells;
    dirty_ = true;
}

Vec3 RegionMap::regionDisplayColor(int region_id) const {
    const RegionInfo* info = find(region_id);
    if (!info) return Vec3(1.0f);
    if (edge_mode_ == RegionEdgeMode::Group && info->group_id > 0) {
        const auto it = group_colors_.find(info->group_id);
        if (it != group_colors_.end()) return it->second;
    }
    return info->color;
}

void RegionMap::buildBorderStrip(const Terrain& terrain, float width) {
    border_mesh_.clear();
    if (border_loops_.empty()) return;

    const float band_width = std::max(0.05f, width);
    const float max_step = 0.4f;  // 加密步长（世界单位）

    const float ox = terrain.originX();
    const float oz = terrain.originZ();
    const float cell = terrain.cellSize();

    // 法线用双线性插值的连续法线（渲染网格也是这样插值的），并向「上」压平 35%：
    // 直接取最近网格顶点法线会让色带出现 4 m 见方的明暗块，看起来像折纸；
    // 压平则让整条带的明暗变化更缓和，颜色看起来是统一的。
    const Vec3 up(0.0f, 1.0f, 0.0f);
    auto normalAtWorld = [&](float wx, float wz) {
        return normalize(lerp(terrain.normalAtWorld(wx, wz), up, 0.35f));
    };
    // 世界坐标落在哪个格子（0 = 无归属），用于判断「哪一侧是区内」
    auto cellIdAtWorld = [&](float wx, float wz) {
        const int cx = static_cast<int>(std::floor((wx - ox) / cell));
        const int cz = static_cast<int>(std::floor((wz - oz) / cell));
        if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) return 0;
        return cells_[static_cast<size_t>(cz) * cells_x_ + cx];
    };

    for (const BorderLoop& loop : border_loops_) {
        const std::vector<Vec3>& pts = loop.points;
        const size_t count = pts.size();
        if (count < 2) continue;
        const size_t last = loop.closed ? count : count - 1;

        // 1) 先把折线加密到 max_step
        std::vector<Vec3> dense;
        dense.reserve(count * 2);
        for (size_t i = 0; i < last; ++i) {
            const Vec3& p = pts[i];
            const Vec3& q = pts[(i + 1) % count];
            const float seg = length(Vec3(q.x - p.x, 0.0f, q.z - p.z));
            int steps = static_cast<int>(std::ceil(seg / max_step));
            steps = std::min(std::max(steps, 1), 24);
            for (int k = 0; k < steps; ++k) {
                const float t = static_cast<float>(k) / static_cast<float>(steps);
                dense.push_back(Vec3(lerpf(p.x, q.x, t), 0.0f, lerpf(p.z, q.z, t)));
            }
        }
        if (!loop.closed) dense.push_back(pts.back());
        const size_t n = dense.size();
        if (n < 2) continue;

        // 2) 每个点算一次「沿地表、垂直于走向」的偏移方向（而不是每段各算各的），
        //    这样相邻四边形共用同一条边，拐角处不会裂开，也不会有重叠缝。
        auto pointAt = [&](size_t i) -> const Vec3& {
            if (loop.closed) return dense[i % n];
            return dense[std::min(i, n - 1)];
        };

        // 横向细分：2 m 宽的色带若只由内外两条边组成，跨过地形三角面折线时
        // 平面插值会低于真实地表而穿模；细分到约 0.25 m 后贴合度足够，不再被地形咬穿。
        const int across = std::max(1, static_cast<int>(std::ceil(band_width / 0.25f)));
        std::vector<std::vector<Vec3>> rows(n, std::vector<Vec3>(static_cast<size_t>(across) + 1));
        bool side_sign_set = false;
        float sign = 1.0f;
        for (size_t i = 0; i < n; ++i) {
            const Vec3& p = dense[i];
            Vec3 tangent(pointAt(i + 1).x - pointAt(i == 0 ? 0 : i - 1).x, 0.0f,
                         pointAt(i + 1).z - pointAt(i == 0 ? 0 : i - 1).z);
            if (length(tangent) < 1e-6f) tangent = Vec3(1.0f, 0.0f, 0.0f);
            tangent = normalize(tangent);

            const Vec3 nrm = normalAtWorld(p.x, p.z);
            // 在切平面内、垂直于走向的方向：色带宽度按「地表距离」算，陡坡上不会被压扁
            Vec3 side = cross(nrm, tangent);
            if (length(side) < 1e-5f) side = Vec3(tangent.z, 0.0f, -tangent.x);
            side = normalize(side);

            if (!side_sign_set) {
                // 用探针判断哪一侧属于本区：色带只朝区内铺，相邻两块才能各自露出来
                const float probe = band_width * 0.75f;
                const int probe_id = cellIdAtWorld(p.x + side.x * probe, p.z + side.z * probe);
                bool inside = false;
                if (loop.group_id > 0) {
                    const RegionInfo* probe_region = find(probe_id);
                    inside = probe_region && probe_region->group_id == loop.group_id;
                } else {
                    inside = probe_id == loop.region_id;
                }
                sign = inside ? 1.0f : -1.0f;
                side_sign_set = true;
            }
            side = side * sign;

            for (int k = 0; k <= across; ++k) {
                const float w = band_width * static_cast<float>(k) / static_cast<float>(across);
                const float ex = p.x + side.x * w;
                const float ez = p.z + side.z * w;
                const Vec3 nv = normalAtWorld(ex, ez);
                // 陡坡上多抬一点，避免被地形自身的起伏咬断
                const float lift = 0.18f + 0.34f * (1.0f - clampf(nv.y, 0.0f, 1.0f));
                rows[i][static_cast<size_t>(k)] = Vec3(ex, terrain.worldHeight(ex, ez) + lift, ez);
            }
        }

        // 3) 连续条带：相邻四边形共用顶点，没有裂缝
        const size_t seg_count = loop.closed ? n : n - 1;
        for (size_t i = 0; i < seg_count; ++i) {
            const size_t j = (i + 1) % n;
            const Vec3 n0 = normalAtWorld(dense[i].x, dense[i].z);
            const Vec3 n1 = normalAtWorld(dense[j].x, dense[j].z);
            for (int k = 0; k < across; ++k) {
                const Vec3& a0 = rows[i][static_cast<size_t>(k)];
                const Vec3& a1 = rows[i][static_cast<size_t>(k) + 1];
                const Vec3& b0 = rows[j][static_cast<size_t>(k)];
                const Vec3& b1 = rows[j][static_cast<size_t>(k) + 1];
                border_mesh_.addTriangle(Vertex(a0, n0, loop.color), Vertex(a1, n0, loop.color),
                                         Vertex(b1, n1, loop.color));
                border_mesh_.addTriangle(Vertex(a0, n0, loop.color), Vertex(b1, n1, loop.color),
                                         Vertex(b0, n1, loop.color));
            }
        }
    }
}

void RegionMap::buildBorderStripFor(const Terrain& terrain, const std::vector<BorderLoop>& loops, float width,
                                    float dash_length, float gap_length, Mesh* out) {
    if (!out) return;
    out->clear();
    if (loops.empty()) return;
    const float band_width = std::max(0.05f, width);
    const float max_step = 0.4f;
    const float ox = terrain.originX();
    const float oz = terrain.originZ();
    const float cell = terrain.cellSize();
    const Vec3 up(0.0f, 1.0f, 0.0f);
    auto normalAtWorld = [&](float wx, float wz) {
        return normalize(lerp(terrain.normalAtWorld(wx, wz), up, 0.35f));
    };
    auto cellIdAtWorld = [&](float wx, float wz) {
        const int cx = static_cast<int>(std::floor((wx - ox) / cell));
        const int cz = static_cast<int>(std::floor((wz - oz) / cell));
        if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) return 0;
        return cells_[static_cast<size_t>(cz) * cells_x_ + cx];
    };
    const bool dashed = dash_length > 1e-4f && gap_length > 1e-4f;
    const float period = dashed ? dash_length + gap_length : 0.0f;

    for (const BorderLoop& loop : loops) {
        const std::vector<Vec3>& pts = loop.points;
        const size_t count = pts.size();
        if (count < 2) continue;
        const size_t last = loop.closed ? count : count - 1;
        std::vector<Vec3> dense;
        dense.reserve(count * 2);
        for (size_t i = 0; i < last; ++i) {
            const Vec3& p = pts[i];
            const Vec3& q = pts[(i + 1) % count];
            const float seg = length(Vec3(q.x - p.x, 0.0f, q.z - p.z));
            int steps = static_cast<int>(std::ceil(seg / max_step));
            steps = std::min(std::max(steps, 1), 24);
            for (int k = 0; k < steps; ++k) {
                const float t = static_cast<float>(k) / static_cast<float>(steps);
                dense.push_back(Vec3(lerpf(p.x, q.x, t), 0.0f, lerpf(p.z, q.z, t)));
            }
        }
        if (!loop.closed) dense.push_back(pts.back());
        const size_t n = dense.size();
        if (n < 2) continue;
        std::vector<float> arclen(n, 0.0f);
        for (size_t i = 1; i < n; ++i) {
            arclen[i] = arclen[i - 1] + length(Vec3(dense[i].x - dense[i - 1].x, 0.0f, dense[i].z - dense[i - 1].z));
        }

        auto pointAt = [&](size_t i) -> const Vec3& {
            if (loop.closed) return dense[i % n];
            return dense[std::min(i, n - 1)];
        };
        const int across = std::max(1, static_cast<int>(std::ceil(band_width / 0.25f)));
        std::vector<std::vector<Vec3>> rows(n, std::vector<Vec3>(static_cast<size_t>(across) + 1));
        bool side_sign_set = false;
        float sign = 1.0f;
        for (size_t i = 0; i < n; ++i) {
            const Vec3& p = dense[i];
            Vec3 tangent(pointAt(i + 1).x - pointAt(i == 0 ? 0 : i - 1).x, 0.0f,
                         pointAt(i + 1).z - pointAt(i == 0 ? 0 : i - 1).z);
            if (length(tangent) < 1e-6f) tangent = Vec3(1.0f, 0.0f, 0.0f);
            tangent = normalize(tangent);
            const Vec3 nrm = normalAtWorld(p.x, p.z);
            Vec3 side = cross(nrm, tangent);
            if (length(side) < 1e-5f) side = Vec3(tangent.z, 0.0f, -tangent.x);
            side = normalize(side);
            if (!side_sign_set) {
                const float probe = band_width * 0.75f;
                const int probe_id = cellIdAtWorld(p.x + side.x * probe, p.z + side.z * probe);
                bool inside = false;
                if (loop.group_id > 0) {
                    const RegionInfo* probe_region = find(probe_id);
                    inside = probe_region && probe_region->group_id == loop.group_id;
                } else {
                    inside = probe_id == loop.region_id;
                }
                sign = inside ? 1.0f : -1.0f;
                side_sign_set = true;
            }
            side = side * sign;
            for (int k = 0; k <= across; ++k) {
                const float w = band_width * static_cast<float>(k) / static_cast<float>(across);
                const float ex = p.x + side.x * w;
                const float ez = p.z + side.z * w;
                const Vec3 nv = normalAtWorld(ex, ez);
                const float lift = 0.10f + 0.30f * (1.0f - clampf(nv.y, 0.0f, 1.0f));
                rows[i][static_cast<size_t>(k)] = Vec3(ex, terrain.worldHeight(ex, ez) + lift, ez);
            }
        }

        const size_t seg_count = loop.closed ? n : n - 1;
        for (size_t i = 0; i < seg_count; ++i) {
            const size_t j = (i + 1) % n;
            if (dashed) {
                const float seg_len = length(Vec3(dense[j].x - dense[i].x, 0.0f, dense[j].z - dense[i].z));
                const float phase = std::fmod(arclen[i] + seg_len * 0.5f, period);
                if (phase >= dash_length) continue;
            }
            const Vec3 n0 = normalAtWorld(dense[i].x, dense[i].z);
            const Vec3 n1 = normalAtWorld(dense[j].x, dense[j].z);
            for (int k = 0; k < across; ++k) {
                const Vec3& a0 = rows[i][static_cast<size_t>(k)];
                const Vec3& a1 = rows[i][static_cast<size_t>(k) + 1];
                const Vec3& b0 = rows[j][static_cast<size_t>(k)];
                const Vec3& b1 = rows[j][static_cast<size_t>(k) + 1];
                out->addTriangle(Vertex(a0, n0, loop.color), Vertex(a1, n0, loop.color),
                                 Vertex(b1, n1, loop.color));
                out->addTriangle(Vertex(a0, n0, loop.color), Vertex(b1, n1, loop.color),
                                 Vertex(b0, n1, loop.color));
            }
        }
    }
}

namespace detail_regionmap {

// 奇偶射线法判断点是否在该行政区的平滑轮廓内（闭合轮廓取并集的奇偶规则）。
bool pointInBorderLoops(const std::vector<const RegionMap::BorderLoop*>& loops, float x, float z) {
    bool inside = false;
    for (const RegionMap::BorderLoop* loop : loops) {
        if (!loop->closed) continue;
        const std::vector<Vec3>& pts = loop->points;
        const size_t n = pts.size();
        if (n < 3) continue;
        for (size_t i = 0; i < n; ++i) {
            const Vec3& a = pts[i];
            const Vec3& b = pts[(i + 1) % n];
            if (((a.z > z) != (b.z > z)) && (x < (b.x - a.x) * (z - a.z) / (b.z - a.z) + a.x)) {
                inside = !inside;
            }
        }
    }
    return inside;
}

}  // namespace detail_regionmap
using namespace detail_regionmap;

void RegionMap::buildOverlay(float origin_x, float origin_z, float cell_size) {
    overlay_w_ = cells_x_ * 2;
    overlay_h_ = cells_z_ * 2;
    overlay_.assign(static_cast<size_t>(overlay_w_) * overlay_h_, Vec4(0.0f, 0.0f, 0.0f, 0.0f));
    if (cells_.empty()) return;

    // 颜色仍按格子铺底再模糊（保证边缘颜色平滑）；外沿裁剪交给有符号距离场。
    for (int z = 0; z < cells_z_; ++z) {
        for (int x = 0; x < cells_x_; ++x) {
            const int id = cells_[static_cast<size_t>(z) * cells_x_ + x];
            if (id == 0) continue;
            const RegionInfo* info = find(id);
            if (!info || !info->visible) continue;

            // 覆盖层颜色与边界色带完全一致：这样靠近边界时蒙版和色带不会有色差。
            Vec3 base_color = info->color;
            if (edge_mode_ == RegionEdgeMode::Group && info->group_id > 0) {
                const auto group_it = group_colors_.find(info->group_id);
                if (group_it != group_colors_.end()) base_color = group_it->second;
            }
            const Vec3 wash = decodeColor(Vec3(std::min(1.0f, base_color.x * 1.02f + 0.06f),
                                               std::min(1.0f, base_color.y * 1.02f + 0.06f),
                                               std::min(1.0f, base_color.z * 1.02f + 0.06f)));
            for (int tz = 0; tz < 2; ++tz) {
                for (int tx = 0; tx < 2; ++tx) {
                    const size_t index = static_cast<size_t>(z * 2 + tz) * overlay_w_ + (x * 2 + tx);
                    overlay_[index] = Vec4(wash.x, wash.y, wash.z, 1.0f);
                }
            }
        }
    }

    // 有符号距离场按「边界线同源的平滑轮廓」在 1 m 子网格上生成，
    // 外沿由它在着色阶段平滑收口，与边界线严格对齐且无锯齿空洞。
    buildOverlayDistance(origin_x, origin_z, cell_size);

    // 预乘存储 → 直接模糊 4 个通道即可；两次盒式 = 近似高斯，边界自然过渡。
    overlayBlur(3);
    overlayBlur(2);
}

// 有符号距离场：区内为正、区外为负，0 即平滑轮廓（边界线）。
// 在 2 倍纹素分辨率（1 m 子网格）上做倒角距离变换，再降采样回覆盖图分辨率。
void RegionMap::buildOverlayDistance(float origin_x, float origin_z, float cell_size) {
    const int w = overlay_w_;
    const int h = overlay_h_;
    overlay_distance_.assign(static_cast<size_t>(w) * h, -400.0f);
    if (cells_.empty()) return;

    const int hi_scale = 2;
    const int hw = w * hi_scale;
    const int hh = h * hi_scale;
    const float sub_world = cell_size * 0.25f;  // 1 m（4 m 格子的 1/4）
    const int kGroupDisplayKeyBase = 1 << 28;

    auto cellAt = [&](float wx, float wz) -> int {
        const int cx = static_cast<int>(std::floor((wx - origin_x) / cell_size));
        const int cz = static_cast<int>(std::floor((wz - origin_z) / cell_size));
        if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) return 0;
        return cells_[static_cast<size_t>(cz) * cells_x_ + cx];
    };
    auto displayKeyForRegion = [&](int id) -> int {
        if (id == 0) return 0;
        const RegionInfo* info = find(id);
        if (!info || !info->visible) return 0;
        if (edge_mode_ == RegionEdgeMode::Group && info->group_id > 0 &&
            group_colors_.find(info->group_id) != group_colors_.end()) {
            return kGroupDisplayKeyBase + info->group_id;
        }
        return id;
    };
    auto displayKeyAtCell = [&](int cx, int cz) -> int {
        if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) return 0;
        return displayKeyForRegion(cells_[static_cast<size_t>(cz) * cells_x_ + cx]);
    };
    auto cellInterior = [&](int cx, int cz, int key) -> bool {
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int nx = cx + dx;
                const int nz = cz + dz;
                if (nx < 0 || nz < 0 || nx >= cells_x_ || nz >= cells_z_) return false;
                if (displayKeyAtCell(nx, nz) != key) return false;
            }
        }
        return true;
    };
    std::unordered_map<int, std::vector<const RegionMap::BorderLoop*>> loops_by_key;
    for (const BorderLoop& loop : border_loops_) {
        const int key = loop.group_id > 0 ? kGroupDisplayKeyBase + loop.group_id : loop.region_id;
        loops_by_key[key].push_back(&loop);
    }

    // 1) 子网格归属：完全位于区内的格子直接视为区内，只有贴边界的格子做多边形判定。
    std::vector<int> labels(static_cast<size_t>(hw) * hh, 0);
    for (int z = 0; z < hh; ++z) {
        for (int x = 0; x < hw; ++x) {
            const float wx = origin_x + (static_cast<float>(x) + 0.5f) * sub_world;
            const float wz = origin_z + (static_cast<float>(z) + 0.5f) * sub_world;
            const int key = displayKeyForRegion(cellAt(wx, wz));
            if (key == 0) continue;
            const int cx = static_cast<int>(std::floor((wx - origin_x) / cell_size));
            const int cz = static_cast<int>(std::floor((wz - origin_z) / cell_size));
            if (cellInterior(cx, cz, key)) {
                labels[static_cast<size_t>(z) * hw + x] = key;
                continue;
            }
            const auto it = loops_by_key.find(key);
            if (it == loops_by_key.end() || it->second.empty() ||
                pointInBorderLoops(it->second, wx, wz)) {
                labels[static_cast<size_t>(z) * hw + x] = key;
            }
        }
    }

    // 2) 倒角距离变换（区内/区外统一求到轮廓的无符号距离）
    const float kInf = 1e9f;
    std::vector<float> dist(static_cast<size_t>(hw) * hh, kInf);
    auto labelAt = [&](int x, int z) -> int {
        if (x < 0 || z < 0 || x >= hw || z >= hh) return 0;
        return labels[static_cast<size_t>(z) * hw + x];
    };
    for (int z = 0; z < hh; ++z) {
        for (int x = 0; x < hw; ++x) {
            const int id = labels[static_cast<size_t>(z) * hw + x];
            if (id == 0) continue;
            const bool border = labelAt(x - 1, z) != id || labelAt(x + 1, z) != id ||
                                labelAt(x, z - 1) != id || labelAt(x, z + 1) != id;
            if (border) dist[static_cast<size_t>(z) * hw + x] = 0.0f;
        }
    }
    const float d1 = 1.0f;
    const float d2 = 1.41421356f;
    auto at = [&](int x, int z) -> float {
        if (x < 0 || z < 0 || x >= hw || z >= hh) return kInf;
        return dist[static_cast<size_t>(z) * hw + x];
    };
    for (int z = 0; z < hh; ++z) {
        for (int x = 0; x < hw; ++x) {
            size_t index = static_cast<size_t>(z) * hw + x;
            float best = dist[index];
            if (best <= 0.0f) continue;
            best = std::min(best, at(x - 1, z) + d1);
            best = std::min(best, at(x, z - 1) + d1);
            best = std::min(best, at(x - 1, z - 1) + d2);
            best = std::min(best, at(x + 1, z - 1) + d2);
            dist[index] = best;
        }
    }
    for (int z = hh - 1; z >= 0; --z) {
        for (int x = hw - 1; x >= 0; --x) {
            size_t index = static_cast<size_t>(z) * hw + x;
            float best = dist[index];
            if (best <= 0.0f) continue;
            best = std::min(best, at(x + 1, z) + d1);
            best = std::min(best, at(x, z + 1) + d1);
            best = std::min(best, at(x + 1, z + 1) + d2);
            best = std::min(best, at(x - 1, z + 1) + d2);
            dist[index] = best;
        }
    }

    // 3) 带符号并降采样回覆盖图分辨率
    for (int z = 0; z < h; ++z) {
        for (int x = 0; x < w; ++x) {
            float sum = 0.0f;
            for (int dz = 0; dz < hi_scale; ++dz) {
                for (int dx = 0; dx < hi_scale; ++dx) {
                    const int hx = x * hi_scale + dx;
                    const int hz = z * hi_scale + dz;
                    const size_t hi_index = static_cast<size_t>(hz) * hw + hx;
                    const float mag = std::min(dist[hi_index] * sub_world, 400.0f);
                    sum += labels[hi_index] != 0 ? mag : -mag;
                }
            }
            overlay_distance_[static_cast<size_t>(z) * w + x] = sum * (1.0f / float(hi_scale * hi_scale));
        }
    }
}

void RegionMap::overlayBlur(int radius) {
    if (radius <= 0 || overlay_.empty()) return;
    const int w = overlay_w_;
    const int h = overlay_h_;
    std::vector<Vec4> temp(overlay_.size());
    const float inv = 1.0f / static_cast<float>(radius * 2 + 1);

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
            for (int k = -radius; k <= radius; ++k) {
                const int sx = std::clamp(x + k, 0, w - 1);
                const Vec4& t = overlay_[static_cast<size_t>(y) * w + sx];
                r += t.x;
                g += t.y;
                b += t.z;
                a += t.w;
            }
            temp[static_cast<size_t>(y) * w + x] = Vec4(r * inv, g * inv, b * inv, a * inv);
        }
    }

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
            for (int k = -radius; k <= radius; ++k) {
                const int sy = std::clamp(y + k, 0, h - 1);
                const Vec4& t = temp[static_cast<size_t>(sy) * w + x];
                r += t.x;
                g += t.y;
                b += t.z;
                a += t.w;
            }
            overlay_[static_cast<size_t>(y) * w + x] = Vec4(r * inv, g * inv, b * inv, a * inv);
        }
    }
}

void RegionMap::setHighlightRegion(int region_id) {
    if (highlight_region_ == region_id) return;
    highlight_region_ = region_id;
}

void RegionMap::blurHighlightMask(int radius) {
    if (radius <= 0 || highlight_mask_.empty()) return;
    const int w = overlay_w_;
    const int h = overlay_h_;
    std::vector<float> temp(highlight_mask_.size());
    const float inv = 1.0f / static_cast<float>(radius * 2 + 1);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float sum = 0.0f;
            for (int k = -radius; k <= radius; ++k) {
                const int sx = std::clamp(x + k, 0, w - 1);
                sum += highlight_mask_[static_cast<size_t>(y) * w + sx];
            }
            temp[static_cast<size_t>(y) * w + x] = sum * inv;
        }
    }
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float sum = 0.0f;
            for (int k = -radius; k <= radius; ++k) {
                const int sy = std::clamp(y + k, 0, h - 1);
                sum += temp[static_cast<size_t>(sy) * w + x];
            }
            highlight_mask_[static_cast<size_t>(y) * w + x] = sum * inv;
        }
    }
}

void RegionMap::buildHighlightMask() {
    highlight_built_region_ = highlight_region_;
    const int w = overlay_w_;
    const int h = overlay_h_;
    if (w <= 0 || h <= 0 || cells_.empty() || highlight_region_ <= 0) {
        highlight_mask_.clear();
        ++highlight_revision_;
        return;
    }
    const RegionInfo* info = find(highlight_region_);
    highlight_mask_.assign(static_cast<size_t>(w) * h, 0.0f);
    if (!info || !info->visible) {
        ++highlight_revision_;
        return;
    }
    for (int z = 0; z < cells_z_; ++z) {
        for (int x = 0; x < cells_x_; ++x) {
            if (cells_[static_cast<size_t>(z) * cells_x_ + x] != highlight_region_) continue;
            for (int tz = 0; tz < 2; ++tz) {
                for (int tx = 0; tx < 2; ++tx) {
                    highlight_mask_[static_cast<size_t>(z * 2 + tz) * w + (x * 2 + tx)] = 1.0f;
                }
            }
        }
    }
    blurHighlightMask(3);
    blurHighlightMask(2);
    ++highlight_revision_;
}

void RegionMap::rebuildIfDirty(const Terrain& terrain, const std::vector<GroupInfo>* groups) {
    // 地形高度一改（雕刻/撤销/读档），覆盖层的顶点高度就过期了，必须重建，否则会穿模或悬空。
    if (dirty_ || built_terrain_version_ != terrain.version()) {
        rebuild(terrain, groups);
        highlight_built_region_ = -1;
    }
    if (highlight_built_region_ != highlight_region_) buildHighlightMask();
}

namespace detail_regionmap {

// 折线扫过的面积（XZ 平面）
double loopArea(const std::vector<Vec3>& pts) {
    double sum = 0.0;
    const size_t n = pts.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec3& a = pts[i];
        const Vec3& b = pts[(i + 1) % n];
        sum += static_cast<double>(a.x) * b.z - static_cast<double>(b.x) * a.z;
    }
    return std::fabs(sum) * 0.5;
}

// 判断能否用「从重心出发的三角扇」填满该闭合折线：
// 星形区域三角扇面积与多边形面积一致；有凹陷/重叠时两者必然对不上（O(n) 校验）。
bool fanCoversLoop(const std::vector<Vec3>& pts, const Vec3& center) {
    if (pts.size() < 3) return false;
    double poly = loopArea(pts);
    if (poly < 1e-4) return false;

    double fan = 0.0;
    const size_t n = pts.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec3& a = pts[i];
        const Vec3& b = pts[(i + 1) % n];
        const double ax = static_cast<double>(a.x - center.x);
        const double az = static_cast<double>(a.z - center.z);
        const double bx = static_cast<double>(b.x - center.x);
        const double bz = static_cast<double>(b.z - center.z);
        fan += std::fabs(ax * bz - bx * az) * 0.5;
    }
    return std::fabs(fan - poly) <= poly * 0.03 + 1e-3;
}

}  // namespace detail_regionmap
using namespace detail_regionmap;

void RegionMap::rebuild(const Terrain& terrain, const std::vector<GroupInfo>* groups) {
    if (cells_.empty()) {
        border_loops_.clear();
        region_border_loops_.clear();
        group_internal_border_loops_.clear();
        border_mesh_.clear();
        group_internal_border_mesh_.clear();
        group_colors_.clear();
        dirty_ = false;
        return;
    }

    const float cell = terrain.cellSize();
    const float ox = terrain.originX();
    const float oz = terrain.originZ();
    const int smooth_iterations = 3;

    struct RegionOutline {
        const RegionInfo* info = nullptr;
        std::vector<std::vector<Vec3>> loops;  // 平滑后的闭合折线
        std::vector<bool> closed;
        bool smooth_fill = false;              // 能否直接用三角扇填充
    };

    auto extractOutline = [&](const std::vector<int>& label_cells, int target_label) {
        RegionOutline outline;
        outline.smooth_fill = true;
        std::vector<ContourSegment> segments;
        buildContourSegments(label_cells, cells_x_, cells_z_, target_label, ox, oz, cell, &segments);
        if (segments.empty()) return outline;
        std::vector<std::vector<Vec3>> raw_loops;
        std::vector<bool> raw_closed;
        linkSegments(segments, &raw_loops, &raw_closed);
        for (size_t li = 0; li < raw_loops.size(); ++li) {
            std::vector<Vec3> pts = chaikin(raw_loops[li], raw_closed[li], smooth_iterations);
            pts = decimateLoop(pts, cell * 0.40f);
            if (pts.size() < 3 || !raw_closed[li]) {
                outline.smooth_fill = false;  // 有开放的碎线就不冒险，走格子回退
                outline.loops.push_back(std::move(pts));
                outline.closed.push_back(raw_closed[li]);
                continue;
            }
            Vec3 center(0.0f);
            for (const Vec3& p : pts) center += p;
            center = center * (1.0f / static_cast<float>(pts.size()));
            if (!fanCoversLoop(pts, center)) outline.smooth_fill = false;
            outline.loops.push_back(std::move(pts));
            outline.closed.push_back(true);
        }
        return outline;
    };

    auto find_group = [&](int group_id) -> const GroupInfo* {
        if (!groups || group_id <= 0) return nullptr;
        for (const GroupInfo& info : *groups) {
            if (info.id == group_id) return &info;
        }
        return nullptr;
    };
    auto border_color = [](const Vec3& base) {
        return decodeColor(Vec3(std::min(1.0f, base.x * 1.02f + 0.06f), std::min(1.0f, base.y * 1.02f + 0.06f),
                               std::min(1.0f, base.z * 1.02f + 0.06f)));
    };
    group_colors_.clear();
    if (groups) {
        for (const GroupInfo& group : *groups) group_colors_[group.id] = group.color;
    }

    // ---- 1. 每个行政区提取一次平滑轮廓（填充、悬停高亮与按行政区边缘线共用） --------
    std::vector<RegionOutline> outlines;
    for (const RegionInfo& info : regions_) {
        if (info.id == 0 || !info.visible) continue;
        RegionOutline outline = extractOutline(cells_, info.id);
        if (outline.loops.empty()) continue;
        outline.info = &info;
        outlines.push_back(std::move(outline));
    }

    // ---- 2. 逐行政区轮廓（始终保留，不随显示模式变化） ---------------------------
    region_border_loops_.clear();
    for (const RegionOutline& outline : outlines) {
        const RegionInfo* info = outline.info;
        if (!info) continue;
        // 边界与区块同色（略微提亮以保证在深色地表上也能看清）
        const Vec3 color = border_color(info->color);
        for (size_t li = 0; li < outline.loops.size(); ++li) {
            const std::vector<Vec3>& pts = outline.loops[li];
            if (pts.size() < 2) continue;
            BorderLoop loop;
            loop.points = pts;
            loop.closed = outline.closed[li];
            loop.color = color;
            loop.region_id = info->id;
            loop.group_id = 0;
            region_border_loops_.push_back(std::move(loop));
        }
    }

    // ---- 2b. 显示用边缘线：按行政区原样输出，或按组合并同组行政区后只保留组边界 ----
    border_loops_.clear();
    if (edge_mode_ == RegionEdgeMode::Region) {
        border_loops_ = region_border_loops_;
    } else {
        std::vector<int> labels(cells_.size(), 0);
        // 先输出有有效分组的组边界；同组相邻行政区之间的内部边界因标签一致而消失。
        const size_t group_count = groups ? groups->size() : 0;
        for (size_t gi = 0; gi < group_count; ++gi) {
            const GroupInfo& group = (*groups)[gi];
            std::fill(labels.begin(), labels.end(), 0);
            bool any = false;
            for (size_t cell = 0; cell < cells_.size(); ++cell) {
                const RegionInfo* region = find(cells_[cell]);
                if (!region || !region->visible || region->group_id != group.id) continue;
                labels[cell] = group.id;
                any = true;
            }
            if (!any) continue;
            RegionOutline outline = extractOutline(labels, group.id);
            const Vec3 color = border_color(group.color);
            for (size_t li = 0; li < outline.loops.size(); ++li) {
                if (outline.loops[li].size() < 2) continue;
                BorderLoop loop;
                loop.points = outline.loops[li];
                loop.closed = outline.closed[li];
                loop.color = color;
                loop.region_id = 0;
                loop.group_id = group.id;
                border_loops_.push_back(std::move(loop));
            }
        }
        // 未分组（或所属组已不存在）的行政区仍按各自边界显示。
        for (const RegionOutline& outline : outlines) {
            const RegionInfo* info = outline.info;
            if (!info) continue;
            if (find_group(info->group_id) != nullptr) continue;
            const Vec3 color = border_color(info->color);
            for (size_t li = 0; li < outline.loops.size(); ++li) {
                if (outline.loops[li].size() < 2) continue;
                BorderLoop loop;
                loop.points = outline.loops[li];
                loop.closed = outline.closed[li];
                loop.color = color;
                loop.region_id = info->id;
                loop.group_id = 0;
                border_loops_.push_back(std::move(loop));
            }
        }
    }

    // ---- 3. 地面着色层：预乘 RGBA 覆盖图（2x 纹素 + 边界模糊） ----------------
    group_internal_border_loops_.clear();
    if (edge_mode_ == RegionEdgeMode::Group) {
        auto regionAtWorld = [&](float wx, float wz) -> int {
            const int cx = static_cast<int>(std::floor((wx - ox) / cell));
            const int cz = static_cast<int>(std::floor((wz - oz) / cell));
            if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) return 0;
            return cells_[static_cast<size_t>(cz) * cells_x_ + cx];
        };
        for (const RegionOutline& outline : outlines) {
            const RegionInfo* info = outline.info;
            if (!info || !info->visible) continue;
            const GroupInfo* group = find_group(info->group_id);
            if (!group) continue;
            const Vec3 dash_base(std::min(1.0f, group->color.x * 0.75f + 0.25f),
                                 std::min(1.0f, group->color.y * 0.75f + 0.25f),
                                 std::min(1.0f, group->color.z * 0.75f + 0.25f));
            const Vec3 dash_color = border_color(dash_base);
            for (size_t li = 0; li < outline.loops.size(); ++li) {
                if (!outline.closed[li]) continue;
                const std::vector<Vec3>& pts = outline.loops[li];
                const size_t n = pts.size();
                if (n < 3) continue;
                std::vector<bool> internal(n, false);
                bool any_internal = false;
                const float probe = cell * 0.65f;
                for (size_t i = 0; i < n; ++i) {
                    const Vec3& p = pts[i];
                    const Vec3& q = pts[(i + 1) % n];
                    const float dx = q.x - p.x;
                    const float dz = q.z - p.z;
                    const float len = std::sqrt(dx * dx + dz * dz);
                    if (len < 1e-5f) continue;
                    const float nx = -dz / len;
                    const float nz = dx / len;
                    const float mx = (p.x + q.x) * 0.5f;
                    const float mz = (p.z + q.z) * 0.5f;
                    const RegionInfo* side_a = find(regionAtWorld(mx + nx * probe, mz + nz * probe));
                    const RegionInfo* side_b = find(regionAtWorld(mx - nx * probe, mz - nz * probe));
                    if (!side_a || !side_b || !side_a->visible || !side_b->visible) continue;
                    if (side_a->id == side_b->id) continue;
                    const RegionInfo* other = nullptr;
                    if (side_a->id == info->id) other = side_b;
                    else if (side_b->id == info->id) other = side_a;
                    if (!other || other->group_id != group->id) continue;
                    // 只由组内 ID 较小的一侧保留共享边界，避免同一条边界被两侧重复绘制。
                    if (info->id < other->id) {
                        internal[i] = true;
                        any_internal = true;
                    }
                }
                if (!any_internal) continue;
                bool all_internal = true;
                for (bool flag : internal) {
                    if (!flag) {
                        all_internal = false;
                        break;
                    }
                }
                auto push_loop = [&](std::vector<Vec3> points, bool closed) {
                    if (points.size() < 2) return;
                    BorderLoop loop;
                    loop.points = std::move(points);
                    loop.closed = closed;
                    loop.color = dash_color;
                    loop.region_id = 0;
                    loop.group_id = group->id;
                    group_internal_border_loops_.push_back(std::move(loop));
                };
                if (all_internal) {
                    push_loop(pts, true);
                    continue;
                }
                size_t start = 0;
                while (start < n && internal[start]) ++start;
                size_t idx = (start + 1) % n;
                size_t processed = 0;
                while (processed < n) {
                    while (processed < n && !internal[idx]) {
                        idx = (idx + 1) % n;
                        ++processed;
                    }
                    if (processed >= n) break;
                    std::vector<Vec3> run;
                    run.push_back(pts[idx]);
                    while (processed < n && internal[idx]) {
                        run.push_back(pts[(idx + 1) % n]);
                        idx = (idx + 1) % n;
                        ++processed;
                    }
                    push_loop(std::move(run), false);
                }
            }
        }
    }

    // 覆盖层不再是独立几何，改由着色阶段逐像素采样调制地表反照率：
    // 与地形共用同一个表面，因此陡坡/大山都不会穿模，开销也与边界复杂度无关。
    // 用与边界线相同的平滑轮廓栅格化，叠加层外沿才能与边界线严格对齐。
    buildOverlay(ox, oz, cell);

    // ---- 4. 边界光带：2 m 宽的贴地色带，颜色与区块一致 ----
    buildBorderStrip(terrain, kBorderWidth);
    if (edge_mode_ == RegionEdgeMode::Group) {
        buildBorderStripFor(terrain, group_internal_border_loops_, 0.32f, 1.15f, 0.75f,
                            &group_internal_border_mesh_);
    } else {
        group_internal_border_mesh_.clear();
    }

    dirty_ = false;
    built_terrain_version_ = terrain.version();
}

}  // namespace core
}  // namespace cec
