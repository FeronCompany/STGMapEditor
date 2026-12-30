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

bool buildRegion(const Grid& grid, std::vector<int> voxels, int depth, int hull_budget, Region* out) {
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
    region.solid_volume = static_cast<float>(region.voxels.size()) * grid.cell * grid.cell * grid.cell;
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
    std::vector<Vec3> hull_vertices;
    std::vector<unsigned> hull_triangles;
    if (buildConvexHullMesh(centers, &hull_vertices, &hull_triangles) && !hull_triangles.empty()) {
        const Vec3 region_center = (region.bounds.min + region.bounds.max) * 0.5f;
        const Aabb center_bounds = [&]() {
            Vec3 mn = hull_vertices.front();
            Vec3 mx = hull_vertices.front();
            for (const Vec3& p : hull_vertices) {
                mn.x = std::min(mn.x, p.x);
                mn.y = std::min(mn.y, p.y);
                mn.z = std::min(mn.z, p.z);
                mx.x = std::max(mx.x, p.x);
                mx.y = std::max(mx.y, p.y);
                mx.z = std::max(mx.z, p.z);
            }
            return Aabb{mn, mx};
        }();
        const Vec3 region_extent = region.bounds.max - region.bounds.min;
        const Vec3 center_extent = center_bounds.max - center_bounds.min;
        const Vec3 target_extent = region_extent;
        const auto factorFor = [](float target, float have) {
            if (have <= 1e-6f) return 1.0f;
            return target / have;
        };
        const Vec3 factor(factorFor(target_extent.x, center_extent.x), factorFor(target_extent.y, center_extent.y),
                          factorFor(target_extent.z, center_extent.z));
        const Vec3 local_center = (center_bounds.min + center_bounds.max) * 0.5f;
        for (Vec3& p : hull_vertices) {
            const Vec3 local = p - local_center;
            p = region_center + Vec3(local.x * factor.x, local.y * factor.y, local.z * factor.z);
        }
        region.hull_volume = hullVolume(hull_vertices, hull_triangles, nullptr);
        region.hull_points = std::move(hull_vertices);
        region.hull_triangles = std::move(hull_triangles);
    } else {
        region.hull_volume = 0.0f;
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

bool splitRegion(const Grid& grid, const Region& region, int max_depth, int hull_budget,
                 std::vector<Region>* children) {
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
        if (!buildRegion(grid, std::move(low), region.depth + 1, hull_budget, &low_region)) continue;
        if (!buildRegion(grid, std::move(high), region.depth + 1, hull_budget, &high_region)) continue;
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
    const int max_parts = std::max(1, settings.max_parts);
    const int max_depth = std::max(0, settings.max_depth);
    const float resolution = settings.voxel_resolution > 0.0f
                                 ? std::clamp(settings.voxel_resolution, 8.0f, 64.0f)
                                 : 0.0f;
    {
        std::vector<Vec3> points;
        points.reserve(mesh.vertices.size());
        for (const Vertex& vertex : mesh.vertices) points.push_back(vertex.position);
        std::vector<Vec3> hull_vertices;
        std::vector<unsigned> hull_triangles;
        if (buildConvexHullMesh(points, &hull_vertices, &hull_triangles) && !hull_triangles.empty()) {
            const float hull_volume = hullVolume(hull_vertices, hull_triangles, nullptr);
            const float solid_volume = meshVolume(mesh);
            if (hull_volume > 1e-10f && solid_volume > 0.0f &&
                std::fabs(hull_volume - solid_volume) <= hull_volume * 0.005f) {
                std::vector<Vec3> reduced;
                extractHullVertices(hull_vertices, std::max(4, settings.hull_vertex_budget), &reduced);
                out->shell_count = 1;
                out->hulls.push_back(std::move(reduced));
                return !out->hulls.empty();
            }
        }
    }
    Grid grid;
    std::vector<unsigned char> occupied;
    voxelizeSolid(mesh, resolution <= 0.0f ? 32.0f : resolution, &grid, &occupied);

    const size_t total = occupied.size();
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
        if (buildRegion(grid, std::move(component), 0, std::max(4, settings.hull_vertex_budget), &region))
            leaves.push_back(std::move(region));
    }
    out->shell_count = static_cast<int>(leaves.size());
    while (static_cast<int>(leaves.size()) < max_parts) {
        int worst = -1;
        float worst_excess = 0.0f;
        for (size_t i = 0; i < leaves.size(); ++i) {
            const Region& region = leaves[i];
            if (!region.splittable || region.depth >= max_depth) continue;
            if (region.concavity < settings.concavity_threshold) continue;
            const float excess = region.hull_volume - region.solid_volume;
            if (excess > 0.0f && excess > worst_excess) {
                worst_excess = excess;
                worst = static_cast<int>(i);
            }
        }
        if (worst < 0) break;
        Region source = std::move(leaves[static_cast<size_t>(worst)]);
        leaves.erase(leaves.begin() + worst);
        std::vector<Region> children;
        if (!splitRegion(grid, source, max_depth, std::max(4, settings.hull_vertex_budget), &children) ||
            children.empty()) {
            source.splittable = false;
            leaves.push_back(std::move(source));
            if (static_cast<int>(leaves.size()) >= max_parts) break;
            continue;
        }
        for (Region& child : children) leaves.push_back(std::move(child));
    }
    std::vector<Vec3> all_points;
    for (const Region& region : leaves) {
        std::vector<Vec3> hull;
        if (!region.hull_points.empty()) {
            const int budget = std::max(4, settings.hull_vertex_budget);
            extractHullVertices(region.hull_points, budget, &hull);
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
        out->hulls.push_back(std::move(hull));
    }
    if (out->hulls.empty()) {
        if (error) *error = "Collision decomposition produced no convex hulls";
        return false;
    }
    return true;
}

}  // namespace core
}  // namespace cec
