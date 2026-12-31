#include "render/MeshLod.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <queue>
#include <utility>

namespace cec {
namespace core {
namespace detail_meshlod {

struct Quadric {
    double a00 = 0.0, a01 = 0.0, a02 = 0.0, a03 = 0.0;
    double a11 = 0.0, a12 = 0.0, a13 = 0.0;
    double a22 = 0.0, a23 = 0.0;
    double a33 = 0.0;

    void addPlane(const Vec3& normal, double distance) {
        const double a = normal.x, b = normal.y, c = normal.z, d = distance;
        a00 += a * a;
        a01 += a * b;
        a02 += a * c;
        a03 += a * d;
        a11 += b * b;
        a12 += b * c;
        a13 += b * d;
        a22 += c * c;
        a23 += c * d;
        a33 += d * d;
    }

    void addQuadric(const Quadric& other) {
        a00 += other.a00;
        a01 += other.a01;
        a02 += other.a02;
        a03 += other.a03;
        a11 += other.a11;
        a12 += other.a12;
        a13 += other.a13;
        a22 += other.a22;
        a23 += other.a23;
        a33 += other.a33;
    }

    double evaluate(const Vec3& p) const {
        const double x = p.x, y = p.y, z = p.z;
        return a00 * x * x + 2.0 * a01 * x * y + 2.0 * a02 * x * z + 2.0 * a03 * x + a11 * y * y +
               2.0 * a12 * y * z + 2.0 * a13 * y + a22 * z * z + 2.0 * a23 * z + a33;
    }

    bool solveOptimal(Vec3* out) const {
        const double det = a00 * (a11 * a22 - a12 * a12) - a01 * (a01 * a22 - a12 * a02) +
                           a02 * (a01 * a12 - a11 * a02);
        if (std::fabs(det) <= 1e-12) return false;
        const double x = (-a03 * (a11 * a22 - a12 * a12) + a01 * (a13 * a22 - a12 * a23) -
                          a02 * (a13 * a12 - a11 * a23)) / det;
        const double y = (-a00 * (a13 * a22 - a12 * a23) + a03 * (a01 * a22 - a12 * a02) -
                          a02 * (a01 * a23 - a13 * a02)) / det;
        const double z = (-a00 * (a11 * a23 - a13 * a12) + a01 * (a01 * a23 - a13 * a02) -
                          a03 * (a01 * a12 - a11 * a02)) / det;
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
        *out = Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
        return true;
    }
};

struct EdgeKey {
    int a = 0;
    int b = 0;

    bool operator<(const EdgeKey& other) const { return a != other.a ? a < other.a : b < other.b; }
};

EdgeKey makeEdgeKey(int a, int b) {
    EdgeKey key;
    key.a = std::min(a, b);
    key.b = std::max(a, b);
    return key;
}

struct Face {
    int v[3] = {0, 0, 0};
    bool alive = true;
};

struct Candidate {
    double cost = 0.0;
    int a = 0;
    int b = 0;
    Vec3 target;
    int stamp = 0;
};

struct CandidateCompare {
    bool operator()(const Candidate& lhs, const Candidate& rhs) const { return lhs.cost > rhs.cost; }
};

constexpr float kMinTriangleCrossLength = 1.0e-6f;

Vec3 faceNormal(const Face& face, const std::vector<Vec3>& positions) {
    const Vec3& a = positions[static_cast<size_t>(face.v[0])];
    return cross(positions[static_cast<size_t>(face.v[1])] - a, positions[static_cast<size_t>(face.v[2])] - a);
}

// 以二次误差度量边折叠简化单个子网格；保留边界并拒绝翻面、退化与 UV/材质分区变化。
bool simplifySubMesh(const Mesh& source, const std::vector<unsigned>& indices, int target_triangles, Mesh* out) {
    if (!out) return false;
    const size_t triangle_count = indices.size() / 3;
    out->vertices.clear();
    out->indices.clear();
    if (target_triangles < 1 || static_cast<size_t>(target_triangles) >= triangle_count) {
        std::vector<unsigned> remap(source.vertices.size(), std::numeric_limits<unsigned>::max());
        for (unsigned index : indices) {
            if (index >= remap.size()) {
                out->indices.clear();
                return false;
            }
            if (remap[index] == std::numeric_limits<unsigned>::max()) {
                remap[index] = static_cast<unsigned>(out->vertices.size());
                out->vertices.push_back(source.vertices[index]);
            }
            out->indices.push_back(remap[index]);
        }
        return true;
    }
    struct PointKey {
        int px = 0, py = 0, pz = 0, ux = 0, uy = 0;
        bool operator<(const PointKey& other) const {
            if (px != other.px) return px < other.px;
            if (py != other.py) return py < other.py;
            if (pz != other.pz) return pz < other.pz;
            if (ux != other.ux) return ux < other.ux;
            return uy < other.uy;
        }
    };
    std::vector<unsigned> weld(source.vertices.size(), std::numeric_limits<unsigned>::max());
    std::vector<Vertex> weld_vertices;
    std::map<PointKey, unsigned> weld_lookup;
    for (unsigned index : indices) {
        if (index >= source.vertices.size()) return false;
        const Vertex& vertex = source.vertices[index];
        PointKey key;
        key.px = static_cast<int>(std::lround(vertex.position.x * 1000000.0f));
        key.py = static_cast<int>(std::lround(vertex.position.y * 1000000.0f));
        key.pz = static_cast<int>(std::lround(vertex.position.z * 1000000.0f));
        key.ux = static_cast<int>(std::lround(vertex.uv.x * 1000.0f));
        key.uy = static_cast<int>(std::lround(vertex.uv.y * 1000.0f));
        auto [it, inserted] = weld_lookup.emplace(key, static_cast<unsigned>(weld_vertices.size()));
        if (inserted) weld_vertices.push_back(vertex);
        weld[index] = it->second;
    }
    std::vector<unsigned> welded_indices(indices.size());
    for (size_t i = 0; i < indices.size(); ++i) welded_indices[i] = weld[indices[i]];
    const std::vector<Vertex>& welded_source_vertices = weld_vertices;
    const size_t vertex_count = welded_source_vertices.size();
    std::vector<Vec3> positions(vertex_count);
    for (size_t i = 0; i < vertex_count; ++i) positions[i] = welded_source_vertices[i].position;
    std::vector<Quadric> quadrics(vertex_count);
    std::vector<Face> faces;
    faces.reserve(triangle_count);
    for (size_t t = 0; t < triangle_count; ++t) {
        const int i0 = static_cast<int>(welded_indices[t * 3]);
        const int i1 = static_cast<int>(welded_indices[t * 3 + 1]);
        const int i2 = static_cast<int>(welded_indices[t * 3 + 2]);
        Face face;
        face.v[0] = i0;
        face.v[1] = i1;
        face.v[2] = i2;
        Vec3 normal = faceNormal(face, positions);
        const float normal_length = length(normal);
        if (!(normal_length > 1e-12f)) continue;
        normal = normal / normal_length;
        const double distance = -static_cast<double>(dot(normal, positions[static_cast<size_t>(i0)]));
        Quadric plane;
        plane.addPlane(normal, distance);
        for (int vertex : face.v) quadrics[static_cast<size_t>(vertex)].addQuadric(plane);
        faces.push_back(face);
    }
    const size_t usable_triangle_count = faces.size();
    if (usable_triangle_count == 0) {
        out->vertices = source.vertices;
        out->indices = indices;
        return true;
    }
    std::vector<std::vector<int>> incident(vertex_count);
    for (size_t t = 0; t < usable_triangle_count; ++t) {
        for (int slot = 0; slot < 3; ++slot) incident[static_cast<size_t>(faces[t].v[slot])].push_back(static_cast<int>(t));
    }
    std::vector<char> alive_vertex(vertex_count, 1);
    std::map<EdgeKey, int> stamps;
    int next_stamp = 1;
    std::priority_queue<Candidate, std::vector<Candidate>, CandidateCompare> heap;

    auto edgeFaces = [&](int a, int b, std::vector<int>* list) {
        int count = 0;
        if (list) list->clear();
        for (int t : incident[static_cast<size_t>(a)]) {
            const Face& f = faces[static_cast<size_t>(t)];
            if (!f.alive) continue;
            bool has_b = false;
            bool has_a = false;
            for (int slot = 0; slot < 3; ++slot) {
                if (f.v[slot] == a) has_a = true;
                if (f.v[slot] == b) has_b = true;
            }
            if (has_a && has_b) {
                ++count;
                if (list) list->push_back(t);
            }
        }
        return count;
    };

    auto pushEdge = [&](int a, int b) {
        if (a == b || !alive_vertex[static_cast<size_t>(a)] || !alive_vertex[static_cast<size_t>(b)]) return;
        if (edgeFaces(a, b, nullptr) != 2) return;
        const EdgeKey key = makeEdgeKey(a, b);
        const Quadric total = [&]() {
            Quadric sum = quadrics[static_cast<size_t>(a)];
            sum.addQuadric(quadrics[static_cast<size_t>(b)]);
            return sum;
        }();
        const Vec3& pa = positions[static_cast<size_t>(a)];
        const Vec3& pb = positions[static_cast<size_t>(b)];
        Vec3 best = pa;
        double best_cost = total.evaluate(pa) + 1e-12;
        const double cost_b = total.evaluate(pb) + 1e-12;
        if (cost_b < best_cost) {
            best_cost = cost_b;
            best = pb;
        }
        Vec3 optimal;
        if (total.solveOptimal(&optimal)) {
            const float edge_length = length(pb - pa);
            const float travel = std::max(length(optimal - pa), length(optimal - pb));
            if (travel <= edge_length * 2.0f) {
                const double cost_optimal = total.evaluate(optimal) + 1e-12;
                if (cost_optimal < best_cost) {
                    best_cost = cost_optimal;
                    best = optimal;
                }
            }
        }
        Candidate candidate;
        candidate.a = a;
        candidate.b = b;
        candidate.target = best;
        candidate.cost = std::max(0.0, best_cost) + static_cast<double>(length(pb - pa)) * 1e-5;
        candidate.stamp = next_stamp++;
        stamps[key] = candidate.stamp;
        heap.push(candidate);
    };

    for (size_t t = 0; t < usable_triangle_count; ++t) {
        for (int slot = 0; slot < 3; ++slot) {
            const int a = faces[t].v[slot];
            const int b = faces[t].v[(slot + 1) % 3];
            if (a < b) pushEdge(a, b);
        }
    }

    int remaining = static_cast<int>(usable_triangle_count);
    std::vector<int> shared;
    std::vector<int> affected;
    while (remaining > target_triangles && !heap.empty()) {
        const Candidate candidate = heap.top();
        heap.pop();
        const int a = candidate.a;
        const int b = candidate.b;
        const size_t a_index = static_cast<size_t>(a);
        const size_t b_index = static_cast<size_t>(b);
        if (!alive_vertex[a_index] || !alive_vertex[b_index]) continue;
        const auto stamp_found = stamps.find(makeEdgeKey(a, b));
        if (stamp_found == stamps.end() || stamp_found->second != candidate.stamp) continue;
        const int edge_face_count = edgeFaces(a, b, &shared);
        if (edge_face_count > 2) continue;

        affected.clear();
        for (int t : incident[a_index]) if (faces[static_cast<size_t>(t)].alive) affected.push_back(t);
        for (int t : incident[b_index]) if (faces[static_cast<size_t>(t)].alive) affected.push_back(t);
        std::sort(affected.begin(), affected.end());
        affected.erase(std::unique(affected.begin(), affected.end()), affected.end());

        const Vec3 old_a = positions[a_index];
        const Vec3 old_b = positions[b_index];
        std::vector<Vec3> old_normals(affected.size());
        for (size_t i = 0; i < affected.size(); ++i) old_normals[i] = faceNormal(faces[static_cast<size_t>(affected[i])], positions);
        positions[a_index] = candidate.target;
        bool valid = true;
        int collapsed = 0;
        // 先检查折叠后的几何合法性，再提交修改。
        for (int t : shared) collapsed += faces[static_cast<size_t>(t)].alive ? 1 : 0;
        if (collapsed <= 0) {
            positions[a_index] = old_a;
            positions[b_index] = old_b;
            continue;
        }
        for (size_t affected_index = 0; affected_index < affected.size(); ++affected_index) {
            const int t = affected[affected_index];
            const Face& face = faces[static_cast<size_t>(t)];
            bool is_shared = false;
            bool has_a = false;
            bool has_b = false;
            for (int slot = 0; slot < 3; ++slot) {
                if (face.v[slot] == a) has_a = true;
                if (face.v[slot] == b) has_b = true;
            }
            is_shared = has_a && has_b;
            if (is_shared) continue;
            Vec3 p[3];
            for (int slot = 0; slot < 3; ++slot) {
                int v = face.v[slot];
                if (v == b) v = a;
                p[slot] = (v == a) ? candidate.target : positions[static_cast<size_t>(v)];
            }
            const Vec3 after = cross(p[1] - p[0], p[2] - p[0]);
            const Vec3 before = old_normals[affected_index];
            const float before_len = length(before);
            const float after_len = length(after);
            if (!(before_len > 1e-14f) || !(after_len > kMinTriangleCrossLength) || dot(before, after) <= 0.0f) {
                valid = false;
                break;
            }
            // 防止锐角面翻转或过度抖动。
            if (dot(before, after) < 0.1f * before_len * after_len) {
                valid = false;
                break;
            }
        }
        if (!valid) {
            positions[a_index] = old_a;
            positions[b_index] = old_b;
            stamps[makeEdgeKey(a, b)] = next_stamp++;
            continue;
        }
        std::map<std::pair<int, int>, int> new_edges;
        std::vector<std::array<int, 3>> new_faces;
        for (int t : affected) {
            const Face& face = faces[static_cast<size_t>(t)];
            bool has_a = false;
            bool has_b = false;
            for (int slot = 0; slot < 3; ++slot) {
                if (face.v[slot] == a) has_a = true;
                if (face.v[slot] == b) has_b = true;
            }
            if (has_a && has_b) continue;
            int unified[3] = {face.v[0], face.v[1], face.v[2]};
            for (int& vertex : unified) {
                if (vertex == b) vertex = a;
            }
            std::array<int, 3> sorted = {unified[0], unified[1], unified[2]};
            std::sort(sorted.begin(), sorted.end());
            if (sorted[0] == sorted[1] || sorted[1] == sorted[2] ||
                std::find(new_faces.begin(), new_faces.end(), sorted) != new_faces.end()) {
                valid = false;
                break;
            }
            new_faces.push_back(sorted);
            for (int slot = 0; slot < 3; ++slot) {
                const int first = unified[slot];
                const int second = unified[(slot + 1) % 3];
                if (first != a && second != a) continue;
                const std::pair<int, int> key(std::min(first, second), std::max(first, second));
                if (++new_edges[key] > 2) valid = false;
            }
            if (!valid) break;
        }
        if (!valid) {
            positions[a_index] = old_a;
            positions[b_index] = old_b;
            stamps[makeEdgeKey(a, b)] = next_stamp++;
            continue;
        }
        for (int t : affected) {
            Face& face = faces[static_cast<size_t>(t)];
            bool has_a = false;
            bool has_b = false;
            for (int slot = 0; slot < 3; ++slot) {
                if (face.v[slot] == a) has_a = true;
                if (face.v[slot] == b) has_b = true;
            }
            if (has_a && has_b) continue;
            for (int slot = 0; slot < 3; ++slot) {
                if (face.v[slot] == b) face.v[slot] = a;
            }
        }
        for (int t : shared) faces[static_cast<size_t>(t)].alive = false;
        remaining -= collapsed;
        alive_vertex[b_index] = 0;
        quadrics[a_index].addQuadric(quadrics[b_index]);
        auto& a_faces = incident[a_index];
        for (int t : incident[b_index]) {
            bool has_a = false;
            for (int slot = 0; slot < 3; ++slot) {
                if (faces[static_cast<size_t>(t)].v[slot] == a) has_a = true;
            }
            if (has_a) a_faces.push_back(t);
        }
        incident[b_index].clear();
        std::sort(a_faces.begin(), a_faces.end());
        a_faces.erase(std::unique(a_faces.begin(), a_faces.end()), a_faces.end());
        std::vector<int> neighbors;
        for (int t : a_faces) {
            if (!faces[static_cast<size_t>(t)].alive) continue;
            for (int slot = 0; slot < 3; ++slot) {
                const int v = faces[static_cast<size_t>(t)].v[slot];
                if (v != a) neighbors.push_back(v);
            }
        }
        std::sort(neighbors.begin(), neighbors.end());
        neighbors.erase(std::unique(neighbors.begin(), neighbors.end()), neighbors.end());
        for (int v : neighbors) pushEdge(a, v);
        for (size_t i = 0; i < neighbors.size(); ++i) {
            for (size_t j = i + 1; j < neighbors.size(); ++j) pushEdge(neighbors[i], neighbors[j]);
        }
    }

    std::vector<int> remap(vertex_count, -1);
    for (size_t t = 0; t < usable_triangle_count; ++t) {
        if (!faces[t].alive) continue;
        for (int slot = 0; slot < 3; ++slot) {
            const int v = faces[t].v[slot];
            if (remap[static_cast<size_t>(v)] < 0) {
                remap[static_cast<size_t>(v)] = static_cast<int>(out->vertices.size());
                Vertex vertex = welded_source_vertices[static_cast<size_t>(v)];
                vertex.position = positions[static_cast<size_t>(v)];
                out->vertices.push_back(vertex);
            }
            out->indices.push_back(static_cast<unsigned>(remap[static_cast<size_t>(v)]));
        }
    }
    return !out->indices.empty();
}

}  // namespace detail_meshlod
using namespace detail_meshlod;

bool generateMeshLods(const MeshAsset& source, const MeshLodGenerationSettings& settings, std::vector<MeshLod>* out_lods,
                      std::string* error) {
    if (error) error->clear();
    if (!out_lods) return false;
    out_lods->clear();
    if (source.mesh.vertices.empty() || source.mesh.indices.size() < 3) {
        if (error) *error = "Mesh LOD source geometry is empty";
        return false;
    }
    const int lod_count = std::clamp(settings.lod_count, 1, 6);
    std::vector<SubMesh> parts = source.parts;
    if (parts.empty()) parts.push_back({0, static_cast<unsigned>(source.mesh.indices.size()), 0});
    const int min_triangles = std::max(4, settings.min_triangles);
    float previous_screen = 1.0f;
    float previous_ratio = 1.0f;
    std::string failure;
    for (int lod = 1; lod < lod_count; ++lod) {
        const float ratio = std::clamp(settings.triangle_ratios[static_cast<size_t>(lod - 1)], 0.01f, 0.95f);
        if (ratio >= previous_ratio) break;
        float screen_size = std::clamp(settings.screen_sizes[static_cast<size_t>(lod - 1)], 0.005f, 0.95f);
        screen_size = std::min(screen_size, previous_screen * 0.95f);
        if (screen_size < 0.004f) break;
        MeshLod item;
        item.screen_size = screen_size;
        item.triangle_ratio = ratio;
        item.mesh = source.mesh;
        item.mesh.vertices.clear();
        item.mesh.indices.clear();
        item.parts.clear();
        item.bounds = Aabb{};
        bool usable = true;
        for (size_t part_index = 0; part_index < parts.size(); ++part_index) {
            const SubMesh& part = parts[part_index];
            const int part_triangles = static_cast<int>(part.index_count / 3);
            const int target = (part_triangles <= min_triangles)
                                   ? part_triangles
                                   : std::max(min_triangles, static_cast<int>(part_triangles * ratio));
            std::vector<unsigned> local_indices;
            local_indices.reserve(part.index_count);
            for (unsigned k = 0; k < part.index_count; ++k) local_indices.push_back(source.mesh.indices[part.first_index + k]);
            Mesh simplified;
            if (!simplifySubMesh(source.mesh, local_indices, target, &simplified)) {
                usable = false;
                break;
            }
            SubMesh local_part;
            local_part.first_index = static_cast<unsigned>(item.mesh.indices.size());
            local_part.index_count = static_cast<unsigned>(simplified.indices.size());
            local_part.material_slot = part.material_slot;
            local_part.bounds = Aabb{};
            if (local_part.index_count < 3) {
                usable = false;
                break;
            }
            const unsigned base = static_cast<unsigned>(item.mesh.vertices.size());
            item.mesh.vertices.insert(item.mesh.vertices.end(), simplified.vertices.begin(), simplified.vertices.end());
            for (unsigned index : simplified.indices) item.mesh.indices.push_back(base + index);
            item.parts.push_back(local_part);
            (void)part_index;
        }
        if (!usable) {
            failure = "Mesh LOD simplification produced empty geometry";
            break;
        }
        if (item.mesh.indices.size() >= source.mesh.indices.size()) break;
        if (!out_lods->empty() && item.mesh.indices.size() >= out_lods->back().mesh.indices.size()) break;
        MeshTopology topology;
        std::string topology_error;
        if (!prepareMesh(item.mesh, &topology, &topology_error, source.has_uv)) {
            failure = topology_error.empty() ? std::string("Mesh LOD topology validation failed") : topology_error;
            break;
        }
        item.topology = std::move(topology);
        item.bounds = item.mesh.bounds();
        for (SubMesh& part : item.parts) {
            const Vec3 first = item.mesh.vertices[item.mesh.indices[part.first_index]].position;
            part.bounds = Aabb{first, first};
            for (unsigned k = 0; k < part.index_count; ++k) {
                part.bounds.grow(item.mesh.vertices[item.mesh.indices[part.first_index + k]].position);
            }
        }
        out_lods->push_back(std::move(item));
        previous_screen = screen_size;
        previous_ratio = ratio;
    }
    if (out_lods->empty() && !failure.empty()) {
        if (error) *error = failure;
        return false;
    }
    return true;
}

}  // namespace core
}  // namespace cec
