#include "render/MeshTopology.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <unordered_map>

namespace cec {
namespace core {
namespace detail_topology {

struct Edge {
    unsigned first = 0, second = 0, count = 0;
};

struct Fans {
    std::vector<unsigned> parent;
    explicit Fans(size_t n) : parent(n) { std::iota(parent.begin(), parent.end(), 0u); }
    unsigned root(unsigned x) {
        while (x != parent[x]) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    }
    void join(unsigned a, unsigned b) { parent[root(a)] = root(b); }
};

bool finite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
unsigned next(unsigned c) { return c - c % 3 + (c + 1) % 3; }
unsigned prev(unsigned c) { return c - c % 3 + (c + 2) % 3; }

}  // namespace detail_topology

bool prepareMesh(Mesh& mesh, MeshTopology* topology, std::string* error, bool has_uv) {
    using namespace detail_topology;
    if (error) error->clear();
    auto reject = [&](const std::string& reason) {
        if (error) *error = reason;
        return false;
    };
    const auto& ids = mesh.indices;
    if (ids.empty() || ids.size() % 3 || ids.size() > 12000000 || mesh.vertices.size() > 4000000)
        return reject("Invalid triangle list or geometry budget exceeded");
    for (const auto& v : mesh.vertices) {
        if (!finite(v.position) || !finite(v.color) || !std::isfinite(v.uv.x) || !std::isfinite(v.uv.y))
            return reject("Non-finite vertex or UV");
    }
    MeshTopology result;
    result.triangles.resize(ids.size() / 3);
    std::vector<Vec3> normals(ids.size() / 3), tangent(normals.size());
    std::vector<int> uv_sign(normals.size());
    std::unordered_map<std::uint64_t, Edge> edges;
    for (unsigned t = 0; t < normals.size(); ++t) {
        const auto* tri = ids.data() + t * 3;
        if (std::max({tri[0], tri[1], tri[2]}) >= mesh.vertices.size())
            return reject("Invalid index in triangle " + std::to_string(t));
        const Vertex& a = mesh.vertices[tri[0]];
        const Vertex& b = mesh.vertices[tri[1]];
        const Vertex& c = mesh.vertices[tri[2]];
        const Vec3 ab = b.position - a.position, ac = c.position - a.position;
        const float scale = std::max(length(ab), length(ac));
        const Vec3 n = scale > 0 ? cross(ab / scale, ac / scale) : Vec3();
        if (!finite(n) || dot(n, n) <= 1e-12f) return reject("Degenerate triangle " + std::to_string(t));
        normals[t] = normalize(n);
        if (has_uv) {
            const float du = b.uv.x - a.uv.x, dv = b.uv.y - a.uv.y;
            const float eu = c.uv.x - a.uv.x, ev = c.uv.y - a.uv.y;
            const float det = du * ev - dv * eu;
            if (std::fabs(det) > 1e-12f && std::isfinite(det)) {
                tangent[t] = (ab * ev - ac * dv) / det;
                uv_sign[t] = det < 0 ? -1 : 1;
            } else ++result.degenerate_uv;
        }
        for (unsigned k = 0; k < 3; ++k) {
            const unsigned i = tri[(k + 1) % 3], j = tri[(k + 2) % 3];
            auto& e = edges[(std::uint64_t(std::min(i, j)) << 32) | std::max(i, j)];
            if (e.count == 0) e.first = t * 3 + k;
            else if (e.count == 1) e.second = t * 3 + k;
            ++e.count;
        }
    }
    Fans fans(ids.size());
    std::vector<int> opposite(ids.size(), -1);
    for (const auto& entry : edges) {
        const Edge& edge = entry.second;
        const unsigned a = edge.first, b = edge.second;
        if (edge.count == 1) { ++result.open_edges; continue; }
        if (edge.count != 2 || ids[next(a)] != ids[prev(b)] || ids[a] == ids[b]) {
            ++result.ambiguous_edges;
            continue;
        }
        if (dot(normals[a / 3], normals[b / 3]) < 0.5f) { ++result.hard_edges; continue; }
        opposite[a] = static_cast<int>(b);
        opposite[b] = static_cast<int>(a);
        fans.join(next(a), prev(b));
        fans.join(prev(a), next(b));
    }
    edges.clear();
    std::vector<Vec3> sums(ids.size());
    for (unsigned i = 0; i < ids.size(); ++i) {
        const Vec3 p = mesh.vertices[ids[i]].position;
        const Vec3 a = mesh.vertices[ids[next(i)]].position - p;
        const Vec3 b = mesh.vertices[ids[prev(i)]].position - p;
        const float angle = std::atan2(length(cross(a, b)), dot(a, b));
        sums[fans.root(i)] += normals[i / 3] * angle;
    }
    // 共享几何的面角可因硬边、镜像 UV 或退化 UV 拆分；邻面仍指向最终顶点。
    auto vertices = mesh.vertices;
    std::vector<unsigned> indices(ids.size());
    std::vector<unsigned char> used(vertices.size());
    std::unordered_map<std::uint64_t, unsigned> corners;
    std::vector<Vec3> tangents(vertices.size());
    for (unsigned i = 0; i < ids.size(); ++i) {
        const unsigned source = ids[i], root = fans.root(i);
        const auto& original = mesh.vertices[source];
        const float normal_length = length(original.normal);
        const bool authored = std::isfinite(normal_length) && normal_length > 1e-8f;
        const Vec3 normal = authored ? original.normal / normal_length : normalize(sums[root]);
        const Vec3 axis = original.tangent.xyz();
        const float projected = length(axis - normal * dot(axis, normal));
        const bool supplied = has_uv && uv_sign[i / 3] != 0 && std::isfinite(projected) &&
                              projected > 1e-6f * length(axis) && std::fabs(original.tangent.w) == 1.0f;
        const auto key = (std::uint64_t(authored ? source : root) << 2) | unsigned(uv_sign[i / 3] + 1);
        const auto tagged = key | (authored ? (1ull << 63) : 0ull);
        auto [it, fresh] = corners.emplace(tagged, source);
        if (fresh) {
            if (used[source]) {
                if (vertices.size() >= 4000000) return reject("Split vertex budget exceeded");
                it->second = static_cast<unsigned>(vertices.size());
                vertices.push_back(original);
                tangents.emplace_back();
            }
            used[source] = 1;
            auto& v = vertices[it->second];
            if (!authored) ++result.repaired_normals;
            v.normal = normal;
            if (supplied) tangents[it->second] = axis;
            else if (has_uv) v.tangent = Vec4(0, 0, 0, uv_sign[i / 3] < 0 ? -1.0f : 1.0f);
            else v.tangent = Vec4();
        }
        indices[i] = it->second;
        if (!supplied && has_uv) tangents[it->second] += tangent[i / 3];
    }
    for (size_t i = 0; i < vertices.size(); ++i) {
        auto& v = vertices[i];
        if (v.tangent.w == 0) continue;
        const Vec3 t = tangents[i] - v.normal * dot(v.normal, tangents[i]);
        v.tangent = finite(t) && length(t) > 1e-8f ? Vec4(normalize(t), v.tangent.w) : Vec4(0, 0, 0, 1);
    }
    // 只有可信且共面的凸四边形才消去内部剖分线，不改变可见三角形或索引。
    std::vector<int> diagonal(normals.size(), -1);
    for (unsigned i = 0; i < opposite.size(); ++i) {
        if (opposite[i] < 0) continue;
        const unsigned j = static_cast<unsigned>(opposite[i]);
        result.triangles[i / 3].opposite[i % 3] = static_cast<int>(indices[j]);
        if (j < i || diagonal[i / 3] >= 0 || diagonal[j / 3] >= 0 ||
            length(normals[i / 3] - normals[j / 3]) > 1e-5f) continue;
        const Vec3 a = vertices[indices[i]].position, b = vertices[indices[j]].position;
        const Vec3 ab = b - a;
        const Vec3 side = cross(normals[i / 3], ab);
        if (dot(side, vertices[indices[next(i)]].position - a) >= 0 ||
            dot(side, vertices[indices[prev(i)]].position - a) <= 0) continue;
        diagonal[i / 3] = static_cast<int>(i);
        diagonal[j / 3] = static_cast<int>(j);
    }
    result.patches.resize(normals.size());
    auto edgeSlot = [&](unsigned corner) {
        const int d = diagonal[corner / 3];
        if (d < 0) return next(corner) % 3;
        return corner == prev(static_cast<unsigned>(d)) ? 0u : 3u;
    };
    for (unsigned t = 0; t < normals.size(); ++t) {
        auto& patch = result.patches[t];
        const auto edge = [&](unsigned slot, unsigned corner) {
            patch.vertices[slot] = indices[next(corner)];
            if (opposite[corner] >= 0) {
                const unsigned neighbor = static_cast<unsigned>(opposite[corner]);
                patch.neighbors[slot] = static_cast<int>(4 * (neighbor / 3) + edgeSlot(neighbor));
                const Vec3 delta = vertices[indices[neighbor]].position - vertices[patch.vertices[slot]].position;
                const float height = dot(normals[corner / 3], delta);
                if (std::fabs(height) > 1e-6f * length(delta))
                    patch.fold_masks |= 1u << (slot + (height < 0.0f ? 4u : 0u));
            }
        };
        if (diagonal[t] < 0) {
            for (unsigned k = 0; k < 3; ++k) edge(k, 3 * t + (k + 2) % 3);
            patch.vertices[3] = patch.vertices[0];
        } else {
            const unsigned a = static_cast<unsigned>(diagonal[t]), b = static_cast<unsigned>(opposite[a]);
            // 沿外边界保持原绕序：a → next(a) → b → prev(a) → a。
            edge(0, prev(a)); edge(1, next(b));
            edge(2, prev(b)); edge(3, next(a));
        }
    }
    mesh.vertices.swap(vertices);
    mesh.indices.swap(indices);
    mesh.markModified();
    if (topology) *topology = std::move(result);
    return true;
}

bool meshOccluded(const Mesh& mesh, const Vec3& origin, const Vec3& direction, float max_distance, int skip_triangle) {
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        if (static_cast<int>(i / 3) == skip_triangle) continue;
        const unsigned* tri = mesh.indices.data() + i;
        if (std::max({tri[0], tri[1], tri[2]}) >= mesh.vertices.size()) continue;
        const Vec3 a = mesh.vertices[tri[0]].position;
        const Vec3 e1 = mesh.vertices[tri[1]].position - a, e2 = mesh.vertices[tri[2]].position - a;
        const Vec3 p = cross(direction, e2), o = origin - a, q = cross(o, e1);
        const float det = dot(e1, p);
        if (std::fabs(det) <= 1e-7f * length(e1) * length(e2)) continue;
        const float u = dot(o, p) / det, v = dot(direction, q) / det;
        if (u < 0 || v < 0 || u + v > 1) continue;
        const float distance = dot(e2, q) / det;
        if (distance > 1e-6f * std::max(length(e1), length(e2)) && distance < max_distance) return true;
    }
    return false;
}

}  // namespace core
}  // namespace cec
