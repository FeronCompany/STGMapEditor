#include "physics/ColliderDecomposition.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <string>
#include <utility>
#include <vector>

#include "physics/ColliderBuilder.h"

namespace cec {
namespace core {
namespace detail_colliderdecomposition {

struct Grid {
    int nx = 1;
    int ny = 1;
    int nz = 1;
    Vec3 origin;
    float cell = 1.0f;

    int index(int x, int y, int z) const { return (z * ny + y) * nx + x; }
    Vec3 center(int x, int y, int z) const {
        return Vec3(origin.x + (static_cast<float>(x) + 0.5f) * cell, origin.y + (static_cast<float>(y) + 0.5f) * cell,
                    origin.z + (static_cast<float>(z) + 0.5f) * cell);
    }
    Vec3 minCorner(int x, int y, int z) const {
        return Vec3(origin.x + static_cast<float>(x) * cell, origin.y + static_cast<float>(y) * cell,
                    origin.z + static_cast<float>(z) * cell);
    }
};

bool triangleBoxOverlap(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& center, float half) {
    const Vec3 v0 = a - center;
    const Vec3 v1 = b - center;
    const Vec3 v2 = c - center;
    if (std::max({v0.x, v1.x, v2.x}) < -half || std::min({v0.x, v1.x, v2.x}) > half) return false;
    if (std::max({v0.y, v1.y, v2.y}) < -half || std::min({v0.y, v1.y, v2.y}) > half) return false;
    if (std::max({v0.z, v1.z, v2.z}) < -half || std::min({v0.z, v1.z, v2.z}) > half) return false;
    const Vec3 f0 = v1 - v0;
    const Vec3 f1 = v2 - v1;
    const Vec3 f2 = v0 - v2;
    const Vec3 normal = cross(f0, v1 - v0);
    if (std::fabs(dot(normal, v0)) > half * (std::fabs(normal.x) + std::fabs(normal.y) + std::fabs(normal.z)))
        return false;
    const Vec3 edges[3] = {f0, f1, f2};
    const Vec3 axes[3] = {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)};
    for (const Vec3& edge : edges) {
        for (const Vec3& axis : axes) {
            const Vec3 cross_axis = cross(edge, axis);
            const float p0 = dot(v0, cross_axis);
            const float p1 = dot(v1, cross_axis);
            const float p2 = dot(v2, cross_axis);
            const float extent = half * (std::fabs(cross_axis.x) + std::fabs(cross_axis.y) + std::fabs(cross_axis.z));
            if (std::max({p0, p1, p2}) < -extent || std::min({p0, p1, p2}) > extent) return false;
        }
    }
    return true;
}

void rasterizeTriangle(const Grid& grid, const Vec3& a, const Vec3& b, const Vec3& c, std::vector<unsigned char>* surface) {
    const Vec3 triangle_min(std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::min({a.z, b.z, c.z}));
    const Vec3 triangle_max(std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y}), std::max({a.z, b.z, c.z}));
    const int x0 = std::clamp(static_cast<int>(std::floor((triangle_min.x - grid.origin.x) / grid.cell)), 0, grid.nx - 1);
    const int x1 = std::clamp(static_cast<int>(std::floor((triangle_max.x - grid.origin.x) / grid.cell)), 0, grid.nx - 1);
    const int y0 = std::clamp(static_cast<int>(std::floor((triangle_min.y - grid.origin.y) / grid.cell)), 0, grid.ny - 1);
    const int y1 = std::clamp(static_cast<int>(std::floor((triangle_max.y - grid.origin.y) / grid.cell)), 0, grid.ny - 1);
    const int z0 = std::clamp(static_cast<int>(std::floor((triangle_min.z - grid.origin.z) / grid.cell)), 0, grid.nz - 1);
    const int z1 = std::clamp(static_cast<int>(std::floor((triangle_max.z - grid.origin.z) / grid.cell)), 0, grid.nz - 1);
    const float half = grid.cell * 0.5f;
    for (int z = z0; z <= z1; ++z) {
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const Vec3 center = grid.center(x, y, z);
                if (!triangleBoxOverlap(a, b, c, center, half)) continue;
                (*surface)[static_cast<size_t>(grid.index(x, y, z))] = 1;
            }
        }
    }
}

// 表面体素化后从边界外泛洪，未被泛洪且非表面的格子视为封闭实体内。
void voxelizeSolid(const Mesh& mesh, float resolution, Grid* out_grid, std::vector<unsigned char>* out_occupied) {
    Aabb bounds = mesh.bounds();
    const Vec3 extent = bounds.max - bounds.min;
    const float max_extent = std::max({extent.x, extent.y, extent.z, 1e-4f});
    const float cell = max_extent / std::max(4.0f, resolution);
    Grid grid;
    grid.cell = cell;
    grid.origin = bounds.min - Vec3(cell, cell, cell);
    grid.nx = std::max(1, static_cast<int>(std::ceil((extent.x + 2.0f * cell) / cell)));
    grid.ny = std::max(1, static_cast<int>(std::ceil((extent.y + 2.0f * cell) / cell)));
    grid.nz = std::max(1, static_cast<int>(std::ceil((extent.z + 2.0f * cell) / cell)));
    const size_t cell_count = static_cast<size_t>(grid.nx) * static_cast<size_t>(grid.ny) * static_cast<size_t>(grid.nz);
    std::vector<unsigned char> surface(cell_count, 0);
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const unsigned i0 = mesh.indices[i], i1 = mesh.indices[i + 1], i2 = mesh.indices[i + 2];
        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) continue;
        rasterizeTriangle(grid, mesh.vertices[i0].position, mesh.vertices[i1].position, mesh.vertices[i2].position,
                          &surface);
    }
    std::vector<unsigned char> exterior(cell_count, 0);
    std::queue<int> frontier;
    auto push = [&](int x, int y, int z) {
        const int id = grid.index(x, y, z);
        if (surface[static_cast<size_t>(id)] || exterior[static_cast<size_t>(id)]) return;
        exterior[static_cast<size_t>(id)] = 1;
        frontier.push(id);
    };
    for (int z = 0; z < grid.nz; ++z) {
        for (int y = 0; y < grid.ny; ++y) {
            push(0, y, z);
            push(grid.nx - 1, y, z);
        }
    }
    for (int z = 0; z < grid.nz; ++z) {
        for (int x = 0; x < grid.nx; ++x) {
            push(x, 0, z);
            push(x, grid.ny - 1, z);
        }
    }
    for (int y = 0; y < grid.ny; ++y) {
        for (int x = 0; x < grid.nx; ++x) {
            push(x, y, 0);
            push(x, y, grid.nz - 1);
        }
    }
    while (!frontier.empty()) {
        const int id = frontier.front();
        frontier.pop();
        const int x = id % grid.nx;
        const int y = (id / grid.nx) % grid.ny;
        const int z = id / (grid.nx * grid.ny);
        if (x > 0) push(x - 1, y, z);
        if (x + 1 < grid.nx) push(x + 1, y, z);
        if (y > 0) push(x, y - 1, z);
        if (y + 1 < grid.ny) push(x, y + 1, z);
        if (z > 0) push(x, y, z - 1);
        if (z + 1 < grid.nz) push(x, y, z + 1);
    }
    std::vector<unsigned char> occupied(cell_count, 0);
    for (size_t i = 0; i < cell_count; ++i) {
        occupied[i] = (surface[i] || !exterior[i]) ? 1 : 0;
    }
    *out_grid = grid;
    *out_occupied = std::move(occupied);
}

float hullVolume(const std::vector<Vec3>& vertices, const std::vector<unsigned>& triangles, Vec3* out_centroid) {
    double volume6 = 0.0;
    Vec3 centroid_sum(0.0f);
    double weight_sum = 0.0;
    for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
        const Vec3& a = vertices[triangles[i]];
        const Vec3& b = vertices[triangles[i + 1]];
        const Vec3& c = vertices[triangles[i + 2]];
        const double v6 = static_cast<double>(dot(a, cross(b, c)));
        volume6 += v6;
        const double weight = v6 / 24.0;
        centroid_sum = centroid_sum + (a + b + c) * static_cast<float>(weight);
        weight_sum += weight;
    }
    if (out_centroid) {
        *out_centroid = weight_sum > 1e-12 ? centroid_sum / static_cast<float>(weight_sum) : Vec3(0.0f);
    }
    return static_cast<float>(std::fabs(volume6) / 6.0);
}

float meshVolume(const Mesh& mesh) {
    double volume6 = 0.0;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const unsigned i0 = mesh.indices[i], i1 = mesh.indices[i + 1], i2 = mesh.indices[i + 2];
        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) continue;
        volume6 += static_cast<double>(dot(mesh.vertices[i0].position,
                                           cross(mesh.vertices[i1].position, mesh.vertices[i2].position)));
    }
    return static_cast<float>(std::fabs(volume6) / 6.0);
}

void sampleExtremePoints(const std::vector<Vec3>& points, int budget, std::vector<Vec3>* out) {
    if (!out) return;
    out->clear();
    if (points.empty()) return;
    const int target = std::max(4, budget);
    Vec3 bounds_min = points[0];
    Vec3 bounds_max = points[0];
    for (const Vec3& point : points) {
        bounds_min.x = std::min(bounds_min.x, point.x);
        bounds_min.y = std::min(bounds_min.y, point.y);
        bounds_min.z = std::min(bounds_min.z, point.z);
        bounds_max.x = std::max(bounds_max.x, point.x);
        bounds_max.y = std::max(bounds_max.y, point.y);
        bounds_max.z = std::max(bounds_max.z, point.z);
    }
    const float tolerance = std::max(1e-6f, length(bounds_max - bounds_min) * 1e-5f);
    auto addExtreme = [&](const Vec3& direction) {
        if (static_cast<int>(out->size()) >= target) return;
        size_t best = 0;
        float best_dot = dot(points[0], direction);
        for (size_t i = 1; i < points.size(); ++i) {
            const float value = dot(points[i], direction);
            if (value > best_dot) {
                best_dot = value;
                best = i;
            }
        }
        const Vec3& candidate = points[best];
        for (const Vec3& existing : *out) {
            if (std::fabs(existing.x - candidate.x) <= tolerance && std::fabs(existing.y - candidate.y) <= tolerance &&
                std::fabs(existing.z - candidate.z) <= tolerance) {
                return;
            }
        }
        out->push_back(candidate);
    };
    const Vec3 axes[6] = {Vec3(1, 0, 0),  Vec3(-1, 0, 0), Vec3(0, 1, 0),
                          Vec3(0, -1, 0), Vec3(0, 0, 1),  Vec3(0, 0, -1)};
    for (const Vec3& axis : axes) addExtreme(axis);
    const int direction_count = std::max(64, target * 4);
    for (int i = 0; i < direction_count && static_cast<int>(out->size()) < target; ++i) {
        const float y = 1.0f - (static_cast<float>(i) + 0.5f) / static_cast<float>(direction_count) * 2.0f;
        const float radius = std::sqrt(std::max(0.0f, 1.0f - y * y));
        const float theta = 2.39996323f * static_cast<float>(i);
        addExtreme(normalize(Vec3(std::cos(theta) * radius, y, std::sin(theta) * radius)));
    }
}

void sampleExtremePointsWithRequired(const std::vector<Vec3>& points, int budget,
                                     const std::vector<Vec3>& required, std::vector<Vec3>* out) {
    if (!out) return;
    out->clear();
    std::vector<Vec3> all = points;
    all.insert(all.end(), required.begin(), required.end());
    if (all.empty()) return;
    const int target = std::max({4, budget, static_cast<int>(required.size())});
    Vec3 bounds_min = all[0];
    Vec3 bounds_max = all[0];
    for (const Vec3& point : all) {
        bounds_min.x = std::min(bounds_min.x, point.x);
        bounds_min.y = std::min(bounds_min.y, point.y);
        bounds_min.z = std::min(bounds_min.z, point.z);
        bounds_max.x = std::max(bounds_max.x, point.x);
        bounds_max.y = std::max(bounds_max.y, point.y);
        bounds_max.z = std::max(bounds_max.z, point.z);
    }
    const float tolerance = std::max(1e-6f, length(bounds_max - bounds_min) * 1e-5f);
    auto addUnique = [&](const Vec3& candidate) {
        if (static_cast<int>(out->size()) >= target) return;
        for (const Vec3& existing : *out) {
            if (std::fabs(existing.x - candidate.x) <= tolerance &&
                std::fabs(existing.y - candidate.y) <= tolerance &&
                std::fabs(existing.z - candidate.z) <= tolerance) {
                return;
            }
        }
        out->push_back(candidate);
    };
    for (const Vec3& point : required) {
        if (static_cast<int>(out->size()) >= target) break;
        bool exists = false;
        for (const Vec3& existing : *out) {
            if (std::fabs(existing.x - point.x) <= tolerance && std::fabs(existing.y - point.y) <= tolerance &&
                std::fabs(existing.z - point.z) <= tolerance) {
                exists = true;
                break;
            }
        }
        if (!exists) out->push_back(point);
    }
    if (points.empty()) return;
    auto addExtreme = [&](const Vec3& direction) {
        if (static_cast<int>(out->size()) >= target) return;
        size_t best = 0;
        float best_dot = dot(points[0], direction);
        for (size_t i = 1; i < points.size(); ++i) {
            const float value = dot(points[i], direction);
            if (value > best_dot) {
                best_dot = value;
                best = i;
            }
        }
        addUnique(points[best]);
    };
    const Vec3 axes[6] = {Vec3(1, 0, 0),  Vec3(-1, 0, 0), Vec3(0, 1, 0),
                          Vec3(0, -1, 0), Vec3(0, 0, 1),  Vec3(0, 0, -1)};
    for (const Vec3& axis : axes) addExtreme(axis);
    const int direction_count = std::max(64, target * 4);
    for (int i = 0; i < direction_count && static_cast<int>(out->size()) < target; ++i) {
        const float y = 1.0f - (static_cast<float>(i) + 0.5f) / static_cast<float>(direction_count) * 2.0f;
        const float radius = std::sqrt(std::max(0.0f, 1.0f - y * y));
        const float theta = 2.39996323f * static_cast<float>(i);
        addExtreme(normalize(Vec3(std::cos(theta) * radius, y, std::sin(theta) * radius)));
    }
}

float hullMeshVolume(const std::vector<Vec3>& points) {
    std::vector<Vec3> vertices;
    std::vector<unsigned> triangles;
    if (!buildConvexHullMesh(points, &vertices, &triangles) || triangles.empty()) return 0.0f;
    return hullVolume(vertices, triangles, nullptr);
}

struct Region {
    std::vector<int> voxels;
    Aabb bounds;
    std::vector<Vec3> hull_points;
    std::vector<unsigned> hull_triangles;
    float hull_volume = 0.0f;
    float solid_volume = 0.0f;
    float concavity = 0.0f;
    int depth = 0;
    bool splittable = true;
};

bool buildRegion(const Grid& grid, const std::vector<std::vector<Vec3>>* cell_points, float solid_volume_scale,
                 std::vector<int> voxels, int depth, int hull_budget, Region* out) {
    if (!out || voxels.empty()) return false;
    Region region;
    region.depth = depth;
    region.voxels = std::move(voxels);
    std::vector<Vec3> centers;
    centers.reserve(region.voxels.size());
    region.bounds.min = Vec3(1e30f);
    region.bounds.max = Vec3(-1e30f);
    for (int id : region.voxels) {
        const int x = id % grid.nx;
        const int y = (id / grid.nx) % grid.ny;
        const int z = id / (grid.nx * grid.ny);
        const Vec3 p = grid.center(x, y, z);
        centers.push_back(p);
        region.bounds.grow(grid.minCorner(x, y, z));
        region.bounds.grow(grid.minCorner(x + 1, y + 1, z + 1));
    }
    region.solid_volume =
        static_cast<float>(region.voxels.size()) * grid.cell * grid.cell * grid.cell * solid_volume_scale;
    const Vec3 region_extent = region.bounds.max - region.bounds.min;
    const float min_extent = std::min({region_extent.x, region_extent.y, region_extent.z});
    const bool flat_region = min_extent <= grid.cell * 1.5f;
    if (flat_region) {
        const int axis = region_extent.x <= region_extent.y && region_extent.x <= region_extent.z
                             ? 0
                             : (region_extent.y <= region_extent.z ? 1 : 2);
        const Vec3 flat_center = (region.bounds.min + region.bounds.max) * 0.5f;
        std::vector<Vec3> projected;
        projected.reserve(region.voxels.size());
        for (int id : region.voxels) {
            const int x = id % grid.nx;
            const int y = (id / grid.nx) % grid.ny;
            const int z = id / (grid.nx * grid.ny);
            const Vec3 p = grid.center(x, y, z);
            projected.push_back(axis == 0 ? Vec3(flat_center.x, p.y, p.z)
                                          : (axis == 1 ? Vec3(p.x, flat_center.y, p.z)
                                                       : Vec3(p.x, p.y, flat_center.z)));
        }
        std::vector<Vec3> planar_hull;
        extractHullVertices(projected, std::max(4, hull_budget), &planar_hull);
        if (planar_hull.size() >= 3) {
            region.hull_points = std::move(planar_hull);
            region.hull_triangles.clear();
            region.hull_volume = 0.0f;
            region.concavity = 0.0f;
            region.splittable = false;
            *out = std::move(region);
            return true;
        }
    }
    const size_t grid_cell_count =
        static_cast<size_t>(grid.nx) * static_cast<size_t>(grid.ny) * static_cast<size_t>(grid.nz);
    std::vector<unsigned char> occupied(grid_cell_count, 0);
    for (int id : region.voxels) occupied[static_cast<size_t>(id)] = 1;
    std::vector<Vec3> hull_samples;
    hull_samples.reserve(region.voxels.size());
    for (int id : region.voxels) {
        const int x = id % grid.nx;
        const int y = (id / grid.nx) % grid.ny;
        const int z = id / (grid.nx * grid.ny);
        const int neighbor_offsets[6][3] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
        bool boundary = false;
        for (const auto& offset : neighbor_offsets) {
            const int nx = x + offset[0];
            const int ny = y + offset[1];
            const int nz = z + offset[2];
            if (nx < 0 || nx >= grid.nx || ny < 0 || ny >= grid.ny || nz < 0 || nz >= grid.nz ||
                !occupied[static_cast<size_t>(grid.index(nx, ny, nz))]) {
                boundary = true;
                break;
            }
        }
        if (!boundary) continue;
        for (int corner = 0; corner < 8; ++corner) {
            hull_samples.push_back(grid.minCorner(x + ((corner & 1) ? 1 : 0), y + ((corner & 2) ? 1 : 0),
                                                  z + ((corner & 4) ? 1 : 0)));
        }
    }
    const int fit_budget = std::max(128, hull_budget);
    auto fitHull = [&](const std::vector<Vec3>& samples, std::vector<Vec3>* out_points) {
        out_points->clear();
        if (samples.size() < 4) return 0.0f;
        std::vector<Vec3> reduced;
        sampleExtremePoints(samples, fit_budget, &reduced);
        if (reduced.size() < 4) return 0.0f;
        std::vector<Vec3> hull_vertices;
        std::vector<unsigned> hull_triangles;
        if (!buildConvexHullMesh(reduced, &hull_vertices, &hull_triangles) || hull_triangles.empty()) return 0.0f;
        const float volume = hullVolume(hull_vertices, hull_triangles, nullptr);
        if (volume <= 1e-12f) return 0.0f;
        *out_points = std::move(reduced);
        return volume;
    };
    region.hull_volume = 0.0f;
    if (cell_points) {
        std::vector<Vec3> vertex_samples;
        for (int id : region.voxels) {
            const std::vector<Vec3>& points = (*cell_points)[static_cast<size_t>(id)];
            vertex_samples.insert(vertex_samples.end(), points.begin(), points.end());
        }
        if (vertex_samples.size() >= 4) {
            std::vector<Vec3> fitted_points;
            const float fitted_volume = fitHull(vertex_samples, &fitted_points);
            if (fitted_volume > 1e-12f && fitted_volume >= region.solid_volume * 0.85f) {
                region.hull_points = std::move(fitted_points);
                region.hull_volume = fitted_volume;
            }
        }
    }
    if (region.hull_volume <= 1e-12f) {
        std::vector<Vec3> fitted_points;
        region.hull_volume = fitHull(hull_samples, &fitted_points);
        region.hull_points = std::move(fitted_points);
    }
    if (region.hull_volume <= 1e-12f) {
        region.splittable = false;
        region.concavity = 0.0f;
    } else {
        region.concavity = std::max(0.0f, (region.hull_volume - region.solid_volume) / region.hull_volume);
    }
    *out = std::move(region);
    return true;
}

bool splitRegion(const Grid& grid, const std::vector<std::vector<Vec3>>* cell_points, float solid_volume_scale,
                 const Region& region, int max_depth, int hull_budget, std::vector<Region>* children) {
    if (!children || region.depth >= max_depth) return false;
    const Vec3 extent = region.bounds.max - region.bounds.min;
    int axes[3] = {0, 1, 2};
    std::sort(axes, axes + 3, [&](int lhs, int rhs) {
        const float lhs_value = lhs == 0 ? extent.x : (lhs == 1 ? extent.y : extent.z);
        const float rhs_value = rhs == 0 ? extent.x : (rhs == 1 ? extent.y : extent.z);
        return lhs_value > rhs_value;
    });
    std::vector<Region> best;
    float best_volume = 0.0f;
    for (int axis : axes) {
        std::vector<float> values;
        values.reserve(region.voxels.size());
        for (int id : region.voxels) {
            const int x = id % grid.nx;
            const int y = (id / grid.nx) % grid.ny;
            const int z = id / (grid.nx * grid.ny);
            const Vec3 p = grid.center(x, y, z);
            values.push_back(axis == 0 ? p.x : (axis == 1 ? p.y : p.z));
        }
        std::sort(values.begin(), values.end());
        const float median = values[values.size() / 2];
        std::vector<int> low;
        std::vector<int> high;
        low.reserve(region.voxels.size() / 2);
        high.reserve(region.voxels.size() / 2);
        for (int id : region.voxels) {
            const int x = id % grid.nx;
            const int y = (id / grid.nx) % grid.ny;
            const int z = id / (grid.nx * grid.ny);
            const Vec3 p = grid.center(x, y, z);
            const float value = axis == 0 ? p.x : (axis == 1 ? p.y : p.z);
            if (value <= median) low.push_back(id);
            else high.push_back(id);
        }
        if (low.empty() || high.empty()) continue;
        Region low_region;
        Region high_region;
        if (!buildRegion(grid, cell_points, solid_volume_scale, std::move(low), region.depth + 1, hull_budget,
                         &low_region))
            continue;
        if (!buildRegion(grid, cell_points, solid_volume_scale, std::move(high), region.depth + 1, hull_budget,
                         &high_region))
            continue;
        const float volume = low_region.hull_volume + high_region.hull_volume;
        if (best.empty() || volume < best_volume) {
            best_volume = volume;
            best.clear();
            best.push_back(std::move(low_region));
            best.push_back(std::move(high_region));
        }
    }
    if (best.empty()) return false;
    *children = std::move(best);
    return true;
}

}  // namespace detail_colliderdecomposition
using namespace detail_colliderdecomposition;

bool decomposeMeshToConvexHulls(const Mesh& mesh, const ColliderDecompositionSettings& settings,
                                ColliderDecompositionResult* out, std::string* error) {
    if (error) error->clear();
    if (!out) return false;
    out->hulls.clear();
    out->shell_count = 0;
    if (mesh.vertices.empty() || mesh.indices.size() < 3) {
        if (error) *error = "Collision decomposition mesh is empty";
        return false;
    }
    const int total_vertex_cap =
        settings.total_vertex_budget > 0 ? std::max(4, settings.total_vertex_budget) : 0;
    int max_parts = std::max(1, settings.max_parts);
    if (total_vertex_cap > 0) max_parts = std::min(max_parts, std::max(1, total_vertex_cap / 12));
    const int max_depth = std::max(0, settings.max_depth);
    const float resolution = settings.voxel_resolution > 0.0f
                                 ? std::clamp(settings.voxel_resolution, 8.0f, 64.0f)
                                 : 0.0f;
    {
        std::vector<Vec3> points;
        points.reserve(mesh.vertices.size());
        for (const Vertex& vertex : mesh.vertices) points.push_back(vertex.position);
        std::vector<Vec3> reduced;
        sampleExtremePoints(points, std::max(128, settings.hull_vertex_budget), &reduced);
        std::vector<Vec3> hull_vertices;
        std::vector<unsigned> hull_triangles;
        if (buildConvexHullMesh(reduced, &hull_vertices, &hull_triangles) && !hull_triangles.empty()) {
            const float hull_volume = hullVolume(hull_vertices, hull_triangles, nullptr);
            const float solid_volume = meshVolume(mesh);
            if (hull_volume > 1e-10f && solid_volume > 0.0f &&
                std::fabs(hull_volume - solid_volume) <= hull_volume * 0.005f) {
                std::vector<Vec3> final_hull;
                int budget = std::max(4, settings.hull_vertex_budget);
                if (total_vertex_cap > 0) budget = std::min(budget, total_vertex_cap);
                sampleExtremePoints(reduced, budget, &final_hull);
                out->shell_count = 1;
                out->hulls.push_back(std::move(final_hull));
                return !out->hulls.empty();
            }
        }
    }
    Grid grid;
    std::vector<unsigned char> occupied;
    voxelizeSolid(mesh, resolution <= 0.0f ? 32.0f : resolution, &grid, &occupied);

    const size_t total = occupied.size();
    size_t occupied_count = 0;
    for (unsigned char value : occupied) occupied_count += value ? 1u : 0u;
    const float voxel_solid_volume =
        static_cast<float>(occupied_count) * grid.cell * grid.cell * grid.cell;
    const float mesh_solid_volume = meshVolume(mesh);
    float solid_volume_scale = 1.0f;
    if (mesh_solid_volume > 1e-9f && voxel_solid_volume > 1e-9f) {
        const float ratio = mesh_solid_volume / voxel_solid_volume;
        if (ratio > 0.5f && ratio < 1.2f) solid_volume_scale = ratio;
    }
    std::vector<std::vector<Vec3>> cell_points(total);
    for (const Vertex& vertex : mesh.vertices) {
        const int x = std::clamp(static_cast<int>(std::floor((vertex.position.x - grid.origin.x) / grid.cell)), 0,
                                 grid.nx - 1);
        const int y = std::clamp(static_cast<int>(std::floor((vertex.position.y - grid.origin.y) / grid.cell)), 0,
                                 grid.ny - 1);
        const int z = std::clamp(static_cast<int>(std::floor((vertex.position.z - grid.origin.z) / grid.cell)), 0,
                                 grid.nz - 1);
        cell_points[static_cast<size_t>(grid.index(x, y, z))].push_back(vertex.position);
    }
    std::vector<char> visited(total, 0);
    std::vector<Region> leaves;
    std::vector<int> stack;
    for (size_t start = 0; start < total; ++start) {
        if (!occupied[start] || visited[start]) continue;
        std::vector<int> component;
        stack.clear();
        stack.push_back(static_cast<int>(start));
        visited[start] = 1;
        while (!stack.empty()) {
            const int id = stack.back();
            stack.pop_back();
            component.push_back(id);
            const int x = id % grid.nx;
            const int y = (id / grid.nx) % grid.ny;
            const int z = id / (grid.nx * grid.ny);
            const int neighbors[6][3] = {{x - 1, y, z}, {x + 1, y, z}, {x, y - 1, z},
                                         {x, y + 1, z}, {x, y, z - 1}, {x, y, z + 1}};
            for (const auto& neighbor : neighbors) {
                if (neighbor[0] < 0 || neighbor[0] >= grid.nx || neighbor[1] < 0 || neighbor[1] >= grid.ny ||
                    neighbor[2] < 0 || neighbor[2] >= grid.nz)
                    continue;
                const int neighbor_id = grid.index(neighbor[0], neighbor[1], neighbor[2]);
                if (!occupied[static_cast<size_t>(neighbor_id)] || visited[static_cast<size_t>(neighbor_id)]) continue;
                visited[static_cast<size_t>(neighbor_id)] = 1;
                stack.push_back(neighbor_id);
            }
        }
        Region region;
        if (buildRegion(grid, &cell_points, solid_volume_scale, std::move(component), 0,
                        std::max(4, settings.hull_vertex_budget), &region))
            leaves.push_back(std::move(region));
    }
    out->shell_count = static_cast<int>(leaves.size());
    while (static_cast<int>(leaves.size()) < max_parts) {
        int worst = -1;
        float worst_excess = 0.0f;
        for (size_t i = 0; i < leaves.size(); ++i) {
            const Region& region = leaves[i];
            if (!region.splittable || region.depth >= max_depth) continue;
            const float hull_excess = region.hull_volume - region.solid_volume;
            const bool underfilled = hull_excess < -region.solid_volume * 0.25f;
            if (!underfilled && region.concavity < settings.concavity_threshold) continue;
            const float excess = underfilled ? -hull_excess : hull_excess;
            if (excess > 0.0f && excess > worst_excess) {
                worst_excess = excess;
                worst = static_cast<int>(i);
            }
        }
        if (worst < 0) break;
        Region source = std::move(leaves[static_cast<size_t>(worst)]);
        leaves.erase(leaves.begin() + worst);
        std::vector<Region> children;
        if (!splitRegion(grid, &cell_points, solid_volume_scale, source, max_depth,
                         std::max(4, settings.hull_vertex_budget), &children) ||
            children.empty()) {
            source.splittable = false;
            leaves.push_back(std::move(source));
            if (static_cast<int>(leaves.size()) >= max_parts) break;
            continue;
        }
        for (Region& child : children) leaves.push_back(std::move(child));
    }
    const int leaf_count = static_cast<int>(leaves.size());
    const int minimum_part_vertices = 4;
    const int part_limit =
        total_vertex_cap > 0
            ? std::max(minimum_part_vertices,
                       total_vertex_cap - minimum_part_vertices * std::max(0, leaf_count - 1))
            : 0;
    const float coverage_target = total_vertex_cap > 0 ? 0.95f : 0.88f;
    std::vector<int> leaf_of(static_cast<size_t>(total), -1);
    for (int i = 0; i < leaf_count; ++i) {
        for (int id : leaves[static_cast<size_t>(i)].voxels) leaf_of[static_cast<size_t>(id)] = i;
    }
    std::vector<std::vector<Vec3>> region_points(static_cast<size_t>(leaf_count));
    for (int i = 0; i < leaf_count; ++i) {
        for (int id : leaves[static_cast<size_t>(i)].voxels) {
            const std::vector<Vec3>& points = cell_points[static_cast<size_t>(id)];
            region_points[static_cast<size_t>(i)].insert(region_points[static_cast<size_t>(i)].end(), points.begin(),
                                                        points.end());
        }
    }
    std::vector<std::vector<Vec3>> required(static_cast<size_t>(leaf_count));
    const float dedup_tolerance = std::max(1e-6f, length(mesh.bounds().max - mesh.bounds().min) * 1e-5f);
    auto addUniquePoint = [&](std::vector<Vec3>* list, const Vec3& point) {
        for (const Vec3& existing : *list) {
            if (std::fabs(existing.x - point.x) <= dedup_tolerance &&
                std::fabs(existing.y - point.y) <= dedup_tolerance &&
                std::fabs(existing.z - point.z) <= dedup_tolerance) {
                return;
            }
        }
        list->push_back(point);
    };
    if (total_vertex_cap > 0) {
        const int offsets[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        const size_t pair_count = static_cast<size_t>(leaf_count) * static_cast<size_t>(leaf_count);
        std::vector<float> best_pair_distance(pair_count, 1e30f);
        std::vector<Vec3> best_pair_a(pair_count);
        std::vector<Vec3> best_pair_b(pair_count);
        std::vector<Vec3> fallback_center(pair_count);
        std::vector<unsigned char> fallback_available(pair_count, 0);
        for (int z = 0; z < grid.nz; ++z) {
            for (int y = 0; y < grid.ny; ++y) {
                for (int x = 0; x < grid.nx; ++x) {
                    const int id = grid.index(x, y, z);
                    if (!occupied[static_cast<size_t>(id)]) continue;
                    const int a = leaf_of[static_cast<size_t>(id)];
                    if (a < 0) continue;
                    for (int axis = 0; axis < 3; ++axis) {
                        const int nx = x + offsets[axis][0];
                        const int ny = y + offsets[axis][1];
                        const int nz = z + offsets[axis][2];
                        if (nx < 0 || nx >= grid.nx || ny < 0 || ny >= grid.ny || nz < 0 || nz >= grid.nz) continue;
                        const int neighbor = grid.index(nx, ny, nz);
                        if (!occupied[static_cast<size_t>(neighbor)]) continue;
                        const int b = leaf_of[static_cast<size_t>(neighbor)];
                        if (b < 0 || b == a) continue;
                        const Vec3 face_center = (grid.center(x, y, z) + grid.center(nx, ny, nz)) * 0.5f;
                        const Vec3* nearest_a = nullptr;
                        const Vec3* nearest_b = nullptr;
                        float distance_a = 1e30f;
                        float distance_b = 1e30f;
                        for (const Vec3& point : region_points[static_cast<size_t>(a)]) {
                            const float d = length(point - face_center);
                            if (d < distance_a) {
                                distance_a = d;
                                nearest_a = &point;
                            }
                        }
                        for (const Vec3& point : region_points[static_cast<size_t>(b)]) {
                            const float d = length(point - face_center);
                            if (d < distance_b) {
                                distance_b = d;
                                nearest_b = &point;
                            }
                        }
                        const int first = std::min(a, b);
                        const int second = std::max(a, b);
                        const size_t pair_key = static_cast<size_t>(first) * static_cast<size_t>(leaf_count) +
                                                static_cast<size_t>(second);
                        if (nearest_a && nearest_b) {
                            const float pair_distance = length(*nearest_a - *nearest_b);
                            if (pair_distance < best_pair_distance[pair_key]) {
                                best_pair_distance[pair_key] = pair_distance;
                                best_pair_a[pair_key] = *nearest_a;
                                best_pair_b[pair_key] = *nearest_b;
                            }
                        } else if (nearest_a) {
                            if (best_pair_distance[pair_key] > 0.0f) {
                                best_pair_distance[pair_key] = 0.0f;
                                best_pair_a[pair_key] = *nearest_a;
                                best_pair_b[pair_key] = *nearest_a;
                            }
                        } else if (nearest_b) {
                            if (best_pair_distance[pair_key] > 0.0f) {
                                best_pair_distance[pair_key] = 0.0f;
                                best_pair_a[pair_key] = *nearest_b;
                                best_pair_b[pair_key] = *nearest_b;
                            }
                        } else {
                            fallback_center[pair_key] = face_center;
                            fallback_available[pair_key] = 1;
                        }
                    }
                }
            }
        }
        for (int first = 0; first < leaf_count; ++first) {
            for (int second = first + 1; second < leaf_count; ++second) {
                const size_t pair_key = static_cast<size_t>(first) * static_cast<size_t>(leaf_count) +
                                        static_cast<size_t>(second);
                if (best_pair_distance[pair_key] < 1e30f) {
                    addUniquePoint(&required[static_cast<size_t>(first)], best_pair_a[pair_key]);
                    addUniquePoint(&required[static_cast<size_t>(first)], best_pair_b[pair_key]);
                    addUniquePoint(&required[static_cast<size_t>(second)], best_pair_a[pair_key]);
                    addUniquePoint(&required[static_cast<size_t>(second)], best_pair_b[pair_key]);
                } else if (fallback_available[pair_key]) {
                    addUniquePoint(&required[static_cast<size_t>(first)], fallback_center[pair_key]);
                    addUniquePoint(&required[static_cast<size_t>(second)], fallback_center[pair_key]);
                }
            }
        }
    }
    std::vector<std::vector<Vec3>> final_samples(static_cast<size_t>(leaf_count));
    std::vector<std::vector<Vec3>> final_required(static_cast<size_t>(leaf_count));
    std::vector<std::vector<Vec3>> final_hulls(static_cast<size_t>(leaf_count));
    for (size_t leaf_index = 0; leaf_index < leaves.size(); ++leaf_index) {
        const Region& region = leaves[leaf_index];
        std::vector<Vec3> samples;
        std::vector<Vec3> leaf_required;
        if (total_vertex_cap > 0) {
            samples = region_points[leaf_index];
            leaf_required = required[leaf_index];
            samples.insert(samples.end(), leaf_required.begin(), leaf_required.end());
            if (samples.size() < 4) samples = region.hull_points;
        } else {
            samples = region.hull_points;
        }
        final_samples[leaf_index] = std::move(samples);
        final_required[leaf_index] = std::move(leaf_required);
        const std::vector<Vec3>& leaf_required_points = final_required[leaf_index];
        const std::vector<Vec3>& source_points = final_samples[leaf_index];
        int budget = std::max(4, settings.hull_vertex_budget);
        if (part_limit > 0) budget = std::min(budget, part_limit);
        budget = std::max(4, budget);
        std::vector<Vec3> hull;
        if (!source_points.empty()) sampleExtremePointsWithRequired(source_points, budget, leaf_required_points, &hull);
        if (region.hull_volume > 1e-12f && hull.size() >= 4 && !source_points.empty()) {
            if (total_vertex_cap > 0) {
                const int adaptive_limit = std::min(part_limit, static_cast<int>(source_points.size()));
                while (budget < adaptive_limit && hullMeshVolume(hull) < region.hull_volume * coverage_target) {
                    budget = std::min(adaptive_limit, budget * 2);
                    sampleExtremePointsWithRequired(source_points, budget, leaf_required_points, &hull);
                }
            } else if (hullMeshVolume(hull) < region.hull_volume * coverage_target) {
                sampleExtremePointsWithRequired(source_points, std::max(128, budget), leaf_required_points, &hull);
            }
        }
        if (hull.size() < 4) {
            const Vec3 center = (region.bounds.min + region.bounds.max) * 0.5f;
            const Vec3 half = (region.bounds.max - region.bounds.min) * 0.5f;
            std::vector<Vec3> corners;
            for (int corner = 0; corner < 8; ++corner) {
                corners.push_back(Vec3(center.x + ((corner & 1) ? half.x : -half.x),
                                       center.y + ((corner & 2) ? half.y : -half.y),
                                       center.z + ((corner & 4) ? half.z : -half.z)));
            }
            extractHullVertices(corners, 8, &hull);
        }
        final_hulls[leaf_index] = std::move(hull);
    }
    if (total_vertex_cap > 0 && leaf_count > 0) {
        int total_vertices = 0;
        for (const std::vector<Vec3>& hull : final_hulls) total_vertices += static_cast<int>(hull.size());
        if (total_vertices > total_vertex_cap) {
            struct PartBudget {
                int index = 0;
                int target = 0;
                int original = 0;
                int required = 0;
                long long remainder = 0;
            };
            const int minimum_total = leaf_count * minimum_part_vertices;
            const int available_extra = std::max(0, total_vertex_cap - minimum_total);
            const int current_extra = std::max(1, total_vertices - minimum_total);
            std::vector<PartBudget> budgets;
            budgets.reserve(final_hulls.size());
            int used = 0;
            for (int i = 0; i < leaf_count; ++i) {
                const int original = static_cast<int>(final_hulls[static_cast<size_t>(i)].size());
                PartBudget part;
                part.index = i;
                part.original = original;
                part.required = std::max(minimum_part_vertices,
                                         static_cast<int>(final_required[static_cast<size_t>(i)].size()));
                part.target = minimum_part_vertices;
                if (original > minimum_part_vertices) {
                    const long long numerator =
                        static_cast<long long>(original - minimum_part_vertices) * available_extra;
                    part.target += static_cast<int>(numerator / current_extra);
                    part.remainder = numerator % current_extra;
                }
                part.target = std::max(part.target, part.required);
                part.target = std::min(part.target, original);
                used += part.target;
                budgets.push_back(part);
            }
            if (used > total_vertex_cap) {
                int overflow = used - total_vertex_cap;
                std::vector<size_t> order(budgets.size());
                for (size_t i = 0; i < order.size(); ++i) order[i] = i;
                std::sort(order.begin(), order.end(), [&](size_t left, size_t right) {
                    const int left_slack = budgets[left].target - budgets[left].required;
                    const int right_slack = budgets[right].target - budgets[right].required;
                    if (left_slack != right_slack) return left_slack > right_slack;
                    return budgets[left].target > budgets[right].target;
                });
                for (size_t position : order) {
                    if (overflow <= 0) break;
                    PartBudget& part = budgets[position];
                    const int reduce = std::min(overflow, part.target - part.required);
                    part.target -= reduce;
                    overflow -= reduce;
                }
                used = total_vertex_cap + overflow;
            }
            int remaining = total_vertex_cap - used;
            std::sort(budgets.begin(), budgets.end(), [](const PartBudget& left, const PartBudget& right) {
                if (left.remainder != right.remainder) return left.remainder > right.remainder;
                if (left.original != right.original) return left.original > right.original;
                return left.index < right.index;
            });
            for (PartBudget& part : budgets) {
                while (remaining > 0 && part.target < part.original) {
                    ++part.target;
                    --remaining;
                }
            }
            for (const PartBudget& part : budgets) {
                if (part.target >= static_cast<int>(final_hulls[static_cast<size_t>(part.index)].size())) continue;
                const std::vector<Vec3>& part_required = final_required[static_cast<size_t>(part.index)];
                std::vector<Vec3> limited;
                sampleExtremePointsWithRequired(final_samples[static_cast<size_t>(part.index)], part.target,
                                                part_required, &limited);
                if (limited.size() < static_cast<size_t>(part.target)) {
                    std::vector<Vec3> fallback;
                    sampleExtremePointsWithRequired(final_hulls[static_cast<size_t>(part.index)], part.target,
                                                    part_required, &fallback);
                    if (fallback.size() > limited.size()) limited = std::move(fallback);
                }
                if (limited.size() < static_cast<size_t>(minimum_part_vertices)) {
                    const std::vector<Vec3>& existing = final_hulls[static_cast<size_t>(part.index)];
                    const size_t take = std::min(existing.size(), static_cast<size_t>(part.target));
                    limited.assign(existing.begin(), existing.begin() + static_cast<long long>(take));
                }
                final_hulls[static_cast<size_t>(part.index)] = std::move(limited);
            }
        }
    }
    out->hulls = std::move(final_hulls);
    if (out->hulls.empty()) {
        if (error) *error = "Collision decomposition produced no convex hulls";
        return false;
    }
    return true;
}

}  // namespace core
}  // namespace cec
