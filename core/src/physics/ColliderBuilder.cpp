#include "physics/ColliderBuilder.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <utility>

#include "physics/ColliderDecomposition.h"
#include "render/MeshAsset.h"

namespace cec {
namespace core {

namespace detail_colliderbuilder {

void transformPoint(const Vec3& p, const Vec3& scale, const Quat& rot, const Vec3& offset, Vec3* out) {
    const Vec3 scaled(p.x * scale.x, p.y * scale.y, p.z * scale.z);
    *out = rot.rotate(scaled) + offset;
}

Vec3 combinedScale(const Vec3& actor_scale, const Vec3& local_scale) {
    return Vec3(actor_scale.x * local_scale.x, actor_scale.y * local_scale.y, actor_scale.z * local_scale.z);
}

bool nearlyEqual(float a, float b, float rel = 1e-4f) {
    const float scale = std::max(std::fabs(a), std::fabs(b));
    return std::fabs(a - b) <= scale * rel + 1e-6f;
}

std::vector<Vec3> dedupePoints(const std::vector<Vec3>& points) {
    std::vector<Vec3> unique;
    unique.reserve(points.size());
    for (const Vec3& p : points) {
        bool duplicate = false;
        for (const Vec3& q : unique) {
            if (std::fabs(p.x - q.x) < 1e-4f && std::fabs(p.y - q.y) < 1e-4f && std::fabs(p.z - q.z) < 1e-4f) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) unique.push_back(p);
    }
    return unique;
}

std::vector<Vec3> dedupePointsSpatial(const std::vector<Vec3>& points, float eps) {
    std::map<std::tuple<long long, long long, long long>, Vec3> buckets;
    const double inverse = 1.0 / static_cast<double>(std::max(1e-7f, eps));
    for (const Vec3& point : points) {
        const std::tuple<long long, long long, long long> key(
            std::llround(static_cast<double>(point.x) * inverse),
            std::llround(static_cast<double>(point.y) * inverse),
            std::llround(static_cast<double>(point.z) * inverse));
        buckets.emplace(key, point);
    }
    std::vector<Vec3> unique;
    unique.reserve(buckets.size());
    for (const auto& entry : buckets) unique.push_back(entry.second);
    return unique;
}

float pointAxis(const Vec3& point, int axis) {
    if (axis == 0) return point.x;
    if (axis == 1) return point.y;
    return point.z;
}

struct HullFace {
    int a = 0;
    int b = 0;
    int c = 0;
    Vec3 normal = Vec3(0.0f, 1.0f, 0.0f);
};

bool addHullFace(const std::vector<Vec3>& points, int a, int b, int c, const Vec3& interior, float eps,
                 std::vector<HullFace>* faces) {
    if (!faces || a == b || b == c || a == c) return false;
    const Vec3& pa = points[static_cast<size_t>(a)];
    Vec3 normal = cross(points[static_cast<size_t>(b)] - pa, points[static_cast<size_t>(c)] - pa);
    const float normal_length = length(normal);
    if (normal_length <= eps * eps) return false;
    normal = normal * (1.0f / normal_length);
    if (dot(normal, interior - pa) > 0.0f) {
        std::swap(b, c);
        normal = normal * -1.0f;
    }
    HullFace face;
    face.a = a;
    face.b = b;
    face.c = c;
    face.normal = normal;
    faces->push_back(face);
    return true;
}

struct ProjectedPoint {
    float x = 0.0f;
    float y = 0.0f;
    Vec3 point;
};

float cross2(const ProjectedPoint& a, const ProjectedPoint& b, const ProjectedPoint& c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

std::vector<Vec3> planarHullVertices(const std::vector<Vec3>& points, const Vec3& normal, float tolerance) {
    const float nx = std::fabs(normal.x);
    const float ny = std::fabs(normal.y);
    const float nz = std::fabs(normal.z);
    const int drop_axis = (nx >= ny && nx >= nz) ? 0 : ((ny >= nz) ? 1 : 2);
    std::vector<ProjectedPoint> projected;
    projected.reserve(points.size());
    for (const Vec3& point : points) {
        ProjectedPoint item;
        if (drop_axis == 0) {
            item.x = point.y;
            item.y = point.z;
        } else if (drop_axis == 1) {
            item.x = point.x;
            item.y = point.z;
        } else {
            item.x = point.x;
            item.y = point.y;
        }
        item.point = point;
        projected.push_back(item);
    }
    std::sort(projected.begin(), projected.end(), [](const ProjectedPoint& a, const ProjectedPoint& b) {
        if (a.x != b.x) return a.x < b.x;
        return a.y < b.y;
    });
    std::vector<ProjectedPoint> unique;
    for (const ProjectedPoint& point : projected) {
        if (unique.empty() || std::fabs(point.x - unique.back().x) > tolerance ||
            std::fabs(point.y - unique.back().y) > tolerance) {
            unique.push_back(point);
        }
    }
    if (unique.size() <= 3) {
        std::vector<Vec3> result;
        for (const ProjectedPoint& item : unique) result.push_back(item.point);
        return result;
    }
    std::vector<ProjectedPoint> lower;
    std::vector<ProjectedPoint> upper;
    for (const ProjectedPoint& point : unique) {
        while (lower.size() >= 2 && cross2(lower[lower.size() - 2], lower.back(), point) <= tolerance) {
            lower.pop_back();
        }
        lower.push_back(point);
    }
    for (auto it = unique.rbegin(); it != unique.rend(); ++it) {
        while (upper.size() >= 2 && cross2(upper[upper.size() - 2], upper.back(), *it) <= tolerance) {
            upper.pop_back();
        }
        upper.push_back(*it);
    }
    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    std::vector<Vec3> result;
    result.reserve(lower.size());
    for (const ProjectedPoint& item : lower) result.push_back(item.point);
    return result;
}

std::vector<Vec3> hullVerticesFromFaces(const std::vector<Vec3>& points, const std::vector<HullFace>& faces, float tick,
                                        float diagonal) {
    struct FaceGroup {
        Vec3 normal;
        float offset = 0.0f;
        std::vector<Vec3> points;
    };
    std::vector<FaceGroup> groups;
    const float offset_tolerance = std::max(tick * 8.0f, diagonal * 1e-5f);
    for (const HullFace& face : faces) {
        const Vec3& a = points[static_cast<size_t>(face.a)];
        const Vec3& b = points[static_cast<size_t>(face.b)];
        const Vec3& c = points[static_cast<size_t>(face.c)];
        const float offset = dot(face.normal, a);
        bool grouped = false;
        for (FaceGroup& group : groups) {
            if (dot(group.normal, face.normal) <= 0.9995f) continue;
            if (std::fabs(offset - group.offset) > offset_tolerance) continue;
            group.points.push_back(a);
            group.points.push_back(b);
            group.points.push_back(c);
            grouped = true;
            break;
        }
        if (grouped) continue;
        FaceGroup group;
        group.normal = face.normal;
        group.offset = offset;
        group.points.push_back(a);
        group.points.push_back(b);
        group.points.push_back(c);
        groups.push_back(std::move(group));
    }
    std::vector<Vec3> result;
    const float planar_tolerance = std::max(tick * tick, diagonal * diagonal * 1e-7f);
    for (const FaceGroup& group : groups) {
        const std::vector<Vec3> corners = planarHullVertices(group.points, group.normal, planar_tolerance);
        result.insert(result.end(), corners.begin(), corners.end());
    }
    return dedupePoints(result);
}

bool buildHullFaces(const std::vector<Vec3>& unique, int i0, int i1, int i2, int i3, float tick,
                    std::vector<HullFace>* out_faces);

// 计算真实凸包外缘顶点；共面/共线冗余点和内部点不会进入结果，退化时返回平面凸包或线段端点。
bool computeHullVertices(const std::vector<Vec3>& points, std::vector<Vec3>* out) {
    if (!out) return false;
    out->clear();
    if (points.empty()) return true;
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
    const float diagonal = length(bounds_max - bounds_min);
    if (diagonal <= 1e-7f) {
        out->push_back(points[0]);
        return true;
    }
    const float tick = std::max(1e-7f, diagonal * 1e-6f);
    const std::vector<Vec3> unique = dedupePointsSpatial(points, tick);
    if (unique.size() <= 3) {
        *out = unique;
        return true;
    }
    const size_t axes_count = 6;
    int extreme_indices[6] = {0, 0, 0, 0, 0, 0};
    Vec3 extreme_points[6] = {unique[0], unique[0], unique[0], unique[0], unique[0], unique[0]};
    for (int axis = 0; axis < 3; ++axis) {
        for (size_t i = 1; i < unique.size(); ++i) {
            const float value = pointAxis(unique[i], axis);
            if (value < pointAxis(extreme_points[axis * 2], axis)) {
                extreme_points[axis * 2] = unique[i];
                extreme_indices[axis * 2] = static_cast<int>(i);
            }
            if (value > pointAxis(extreme_points[axis * 2 + 1], axis)) {
                extreme_points[axis * 2 + 1] = unique[i];
                extreme_indices[axis * 2 + 1] = static_cast<int>(i);
            }
        }
    }
    int i0 = 0;
    int i1 = 1;
    float best_distance = -1.0f;
    for (size_t a = 0; a < axes_count; ++a) {
        for (size_t b = a + 1; b < axes_count; ++b) {
            const float distance = length(extreme_points[b] - extreme_points[a]);
            if (distance > best_distance) {
                best_distance = distance;
                i0 = extreme_indices[a];
                i1 = extreme_indices[b];
            }
        }
    }
    if (best_distance <= tick) {
        out->push_back(unique[static_cast<size_t>(i0)]);
        out->push_back(unique[static_cast<size_t>(i1)]);
        return true;
    }
    const Vec3 line_direction = unique[static_cast<size_t>(i1)] - unique[static_cast<size_t>(i0)];
    const float line_length = length(line_direction);
    int i2 = i0;
    float max_line_distance = -1.0f;
    for (size_t i = 0; i < unique.size(); ++i) {
        const Vec3 offset = unique[i] - unique[static_cast<size_t>(i0)];
        const float distance = length(cross(line_direction, offset)) / line_length;
        if (distance > max_line_distance) {
            max_line_distance = distance;
            i2 = static_cast<int>(i);
        }
    }
    if (max_line_distance <= tick) {
        out->push_back(unique[static_cast<size_t>(i0)]);
        out->push_back(unique[static_cast<size_t>(i1)]);
        return true;
    }
    const Vec3 plane_normal =
        normalize(cross(unique[static_cast<size_t>(i1)] - unique[static_cast<size_t>(i0)],
                        unique[static_cast<size_t>(i2)] - unique[static_cast<size_t>(i0)]));
    int i3 = i0;
    float max_plane_distance = -1.0f;
    for (size_t i = 0; i < unique.size(); ++i) {
        const float distance = std::fabs(dot(plane_normal, unique[i] - unique[static_cast<size_t>(i0)]));
        if (distance > max_plane_distance) {
            max_plane_distance = distance;
            i3 = static_cast<int>(i);
        }
    }
    if (max_plane_distance <= tick) {
        *out = planarHullVertices(unique, plane_normal, tick * tick);
        return true;
    }
    std::vector<HullFace> faces;
    if (!buildHullFaces(unique, i0, i1, i2, i3, tick, &faces) || faces.empty()) return false;
    *out = hullVerticesFromFaces(unique, faces, tick, diagonal);
    return !out->empty();
}

// 在已通过退化检查的点集上执行增量凸包面维护。
bool buildHullFaces(const std::vector<Vec3>& unique, int i0, int i1, int i2, int i3, float tick,
                    std::vector<HullFace>* out_faces) {
    if (!out_faces) return false;
    out_faces->clear();
    const Vec3 interior =
        (unique[static_cast<size_t>(i0)] + unique[static_cast<size_t>(i1)] +
         unique[static_cast<size_t>(i2)] + unique[static_cast<size_t>(i3)]) * 0.25f;
    std::vector<HullFace> faces;
    addHullFace(unique, i0, i1, i2, interior, tick, &faces);
    addHullFace(unique, i0, i3, i1, interior, tick, &faces);
    addHullFace(unique, i0, i2, i3, interior, tick, &faces);
    addHullFace(unique, i1, i3, i2, interior, tick, &faces);
    if (faces.size() < 4) return false;
    for (size_t point_index = 0; point_index < unique.size(); ++point_index) {
        const int index = static_cast<int>(point_index);
        if (index == i0 || index == i1 || index == i2 || index == i3) continue;
        const Vec3& point = unique[point_index];
        std::vector<char> visible(faces.size(), 0);
        int visible_count = 0;
        for (size_t face_index = 0; face_index < faces.size(); ++face_index) {
            const HullFace& face = faces[face_index];
            if (dot(face.normal, point - unique[static_cast<size_t>(face.a)]) > tick) {
                visible[face_index] = 1;
                ++visible_count;
            }
        }
        if (visible_count == 0) continue;
        std::map<std::pair<int, int>, int> edge_use;
        std::map<std::pair<int, int>, std::pair<int, int>> edge_ends;
        std::vector<HullFace> kept;
        kept.reserve(faces.size());
        for (size_t face_index = 0; face_index < faces.size(); ++face_index) {
            const HullFace& face = faces[face_index];
            if (!visible[face_index]) {
                kept.push_back(face);
                continue;
            }
            const int edges[3][2] = {{face.a, face.b}, {face.b, face.c}, {face.c, face.a}};
            for (const auto& edge : edges) {
                const std::pair<int, int> key(std::min(edge[0], edge[1]), std::max(edge[0], edge[1]));
                ++edge_use[key];
                edge_ends[key] = {edge[0], edge[1]};
            }
        }
        std::vector<HullFace> next_faces = kept;
        for (const auto& entry : edge_use) {
            if (entry.second != 1) continue;
            const std::pair<int, int>& ends = edge_ends[entry.first];
            addHullFace(unique, ends.first, ends.second, index, interior, tick, &next_faces);
        }
        if (next_faces.size() <= kept.size()) continue;
        faces = std::move(next_faces);
        if (faces.size() > 65536) return false;
    }
    *out_faces = std::move(faces);
    return true;
}

void sampleExtremeHullVertices(const std::vector<Vec3>& points, int budget, std::vector<Vec3>* out) {
    if (!out) return;
    out->clear();
    if (points.empty()) return;
    const int target = std::min(budget, static_cast<int>(points.size()));
    auto addExtreme = [&](const Vec3& dir) {
        if (static_cast<int>(out->size()) >= target) return;
        Vec3 best = points[0];
        float best_dot = dot(best, dir);
        for (size_t i = 1; i < points.size(); ++i) {
            const float d = dot(points[i], dir);
            if (d > best_dot) {
                best_dot = d;
                best = points[i];
            }
        }
        for (const Vec3& existing : *out) {
            if (std::fabs(existing.x - best.x) < 1e-4f && std::fabs(existing.y - best.y) < 1e-4f &&
                std::fabs(existing.z - best.z) < 1e-4f) {
                return;
            }
        }
        out->push_back(best);
    };
    const Vec3 axes[6] = {Vec3(1, 0, 0),  Vec3(-1, 0, 0), Vec3(0, 1, 0),
                          Vec3(0, -1, 0), Vec3(0, 0, 1),  Vec3(0, 0, -1)};
    for (const Vec3& axis : axes) addExtreme(axis);
    const int fibonacci_count = std::max(16, target * 3);
    for (int i = 0; i < fibonacci_count && static_cast<int>(out->size()) < target; ++i) {
        const float y = 1.0f - (static_cast<float>(i) + 0.5f) / static_cast<float>(fibonacci_count) * 2.0f;
        const float radius = std::sqrt(std::max(0.0f, 1.0f - y * y));
        const float theta = 2.39996323f * static_cast<float>(i);
        addExtreme(normalize(Vec3(std::cos(theta) * radius, y, std::sin(theta) * radius)));
    }
}

// 对变换前的单位网格顶点应用局部缩放/旋转/偏移并乘以 Actor 缩放。
std::vector<Vec3> transformUnitPoints(const std::vector<Vec3>& points, const Vec3& scale, const Quat& rot,
                                      const Vec3& offset) {
    std::vector<Vec3> out;
    out.reserve(points.size());
    for (const Vec3& p : points) {
        Vec3 t;
        transformPoint(p, scale, rot, offset, &t);
        out.push_back(t);
    }
    return out;
}

std::vector<Vec3> meshUniquePoints(const Mesh& mesh) {
    std::vector<Vec3> points;
    points.reserve(mesh.vertices.size());
    for (const Vertex& v : mesh.vertices) points.push_back(v.position);
    return dedupePoints(points);
}

float absExtent(const Aabb& box, int axis) {
    if (axis == 0) return std::max(std::fabs(box.min.x), std::fabs(box.max.x));
    if (axis == 1) return std::max(std::fabs(box.min.y), std::fabs(box.max.y));
    return std::max(std::fabs(box.min.z), std::fabs(box.max.z));
}

ConvexPart makeBoxFromBounds(const Aabb& box, const Quat& rot, const Vec3& offset) {
    ConvexPart part;
    part.kind = ColliderShapeKind::Box;
    const Vec3 center = (box.min + box.max) * 0.5f;
    const Vec3 half = (box.max - box.min) * 0.5f;
    part.half = Vec3(std::max(1e-3f, std::fabs(half.x)), std::max(1e-3f, std::fabs(half.y)),
                     std::max(1e-3f, std::fabs(half.z)));
    part.offset = offset + rot.rotate(center);
    part.rotation = rot;
    return part;
}

ConvexPart makeHullPart(const std::vector<Vec3>& unit_points, const Vec3& scale, const Quat& rot, const Vec3& offset,
                        int budget) {
    ConvexPart part;
    part.kind = ColliderShapeKind::ConvexHull;
    const std::vector<Vec3> transformed = transformUnitPoints(dedupePoints(unit_points), scale, rot, offset);
    std::vector<Vec3> hull;
    extractHullVertices(transformed, std::max(4, budget), &hull);
    if (hull.size() < 4) {
        Aabb box;
        box.min = Vec3(1e30f);
        box.max = Vec3(-1e30f);
        for (const Vec3& p : transformed) box.grow(p);
        if (transformed.empty()) {
            box.min = Vec3(0.0f);
            box.max = Vec3(0.0f);
        }
        return makeBoxFromBounds(box, Quat(), Vec3(0.0f));
    }
    part.verts = std::move(hull);
    part.offset = Vec3(0.0f);
    return part;
}

std::vector<Vec3> sphereSamplePoints() {
    std::vector<Vec3> points;
    const int rings = 6;
    const int segments = 10;
    for (int r = 0; r <= rings; ++r) {
        const float phi = static_cast<float>(r) / static_cast<float>(rings) * kPi;
        for (int s = 0; s < segments; ++s) {
            const float th = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
            points.push_back(Vec3(std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th)) * 0.5f);
        }
    }
    return points;
}

std::vector<Vec3> cylinderSamplePoints() {
    std::vector<Vec3> points;
    const int segments = 12;
    for (int s = 0; s < segments; ++s) {
        const float th = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
        const float cx = std::cos(th) * 0.5f;
        const float cz = std::sin(th) * 0.5f;
        points.push_back(Vec3(cx, 0.5f, cz));
        points.push_back(Vec3(cx, -0.5f, cz));
    }
    return points;
}

std::vector<Vec3> coneSamplePoints() {
    std::vector<Vec3> points;
    points.push_back(Vec3(0.0f, 0.5f, 0.0f));
    const int segments = 12;
    for (int s = 0; s < segments; ++s) {
        const float th = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
        points.push_back(Vec3(std::cos(th) * 0.5f, -0.5f, std::sin(th) * 0.5f));
    }
    return points;
}

void clipPolygonAgainstPlane(std::vector<Vec3>& polygon, int axis, float value, bool keep_greater) {
    if (polygon.empty()) return;
    std::vector<Vec3> clipped;
    clipped.reserve(polygon.size() + 2);
    const size_t count = polygon.size();
    const float tolerance = 1e-6f;
    for (size_t i = 0; i < count; ++i) {
        const Vec3& current = polygon[i];
        const Vec3& next = polygon[(i + 1) % count];
        const float current_value = pointAxis(current, axis);
        const float next_value = pointAxis(next, axis);
        const bool current_inside = keep_greater ? (current_value >= value - tolerance)
                                                 : (current_value <= value + tolerance);
        const bool next_inside = keep_greater ? (next_value >= value - tolerance)
                                              : (next_value <= value + tolerance);
        if (current_inside) clipped.push_back(current);
        if (current_inside == next_inside) continue;
        const float delta = next_value - current_value;
        if (std::fabs(delta) <= 1e-12f) continue;
        const float t = std::clamp((value - current_value) / delta, 0.0f, 1.0f);
        clipped.push_back(current + (next - current) * t);
    }
    polygon = std::move(clipped);
}

void clipTriangleToBox(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& box_min, const Vec3& box_max,
                       std::vector<Vec3>* out) {
    if (!out) return;
    out->clear();
    std::vector<Vec3> polygon{a, b, c};
    for (int axis = 0; axis < 3; ++axis) {
        clipPolygonAgainstPlane(polygon, axis, pointAxis(box_min, axis), true);
        clipPolygonAgainstPlane(polygon, axis, pointAxis(box_max, axis), false);
        if (polygon.size() < 3) {
            polygon.clear();
            break;
        }
    }
    *out = std::move(polygon);
}

}  // namespace detail_colliderbuilder
using namespace detail_colliderbuilder;

void extractHullVertices(const std::vector<Vec3>& points, int budget, std::vector<Vec3>* out) {
    if (!out) return;
    out->clear();
    if (budget < 4) budget = 4;
    if (points.empty()) return;
    std::vector<Vec3> hull;
    if (computeHullVertices(points, &hull) && !hull.empty()) {
        if (static_cast<int>(hull.size()) <= budget) {
            *out = std::move(hull);
            return;
        }
        sampleExtremeHullVertices(hull, budget, out);
        return;
    }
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
    const float tick = std::max(1e-7f, length(bounds_max - bounds_min) * 1e-6f);
    const std::vector<Vec3> unique = dedupePointsSpatial(points, tick);
    if (static_cast<int>(unique.size()) <= budget) {
        *out = unique;
        return;
    }
    sampleExtremeHullVertices(unique, budget, out);
}

bool buildConvexHullMesh(const std::vector<Vec3>& points, std::vector<Vec3>* out_vertices,
                         std::vector<unsigned>* out_triangles) {
    if (!out_vertices || !out_triangles) return false;
    out_vertices->clear();
    out_triangles->clear();
    if (points.size() < 4) return false;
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
    const float diagonal = length(bounds_max - bounds_min);
    if (diagonal <= 1e-7f) return false;
    const float tick = std::max(1e-7f, diagonal * 1e-6f);
    const std::vector<Vec3> unique = dedupePointsSpatial(points, tick);
    if (unique.size() < 4) return false;
    const size_t axes_count = 6;
    int extreme_indices[6] = {0, 0, 0, 0, 0, 0};
    Vec3 extreme_points[6] = {unique[0], unique[0], unique[0], unique[0], unique[0], unique[0]};
    for (int axis = 0; axis < 3; ++axis) {
        for (size_t i = 1; i < unique.size(); ++i) {
            const float value = pointAxis(unique[i], axis);
            if (value < pointAxis(extreme_points[axis * 2], axis)) {
                extreme_points[axis * 2] = unique[i];
                extreme_indices[axis * 2] = static_cast<int>(i);
            }
            if (value > pointAxis(extreme_points[axis * 2 + 1], axis)) {
                extreme_points[axis * 2 + 1] = unique[i];
                extreme_indices[axis * 2 + 1] = static_cast<int>(i);
            }
        }
    }
    int i0 = 0;
    int i1 = 1;
    float best_distance = -1.0f;
    for (size_t a = 0; a < axes_count; ++a) {
        for (size_t b = a + 1; b < axes_count; ++b) {
            const float distance = length(extreme_points[b] - extreme_points[a]);
            if (distance > best_distance) {
                best_distance = distance;
                i0 = extreme_indices[a];
                i1 = extreme_indices[b];
            }
        }
    }
    if (best_distance <= tick) return false;
    const Vec3 line_direction = unique[static_cast<size_t>(i1)] - unique[static_cast<size_t>(i0)];
    const float line_length = length(line_direction);
    int i2 = i0;
    float max_line_distance = -1.0f;
    for (size_t i = 0; i < unique.size(); ++i) {
        const Vec3 offset = unique[i] - unique[static_cast<size_t>(i0)];
        const float distance = length(cross(line_direction, offset)) / line_length;
        if (distance > max_line_distance) {
            max_line_distance = distance;
            i2 = static_cast<int>(i);
        }
    }
    if (max_line_distance <= tick) return false;
    const Vec3 plane_normal = normalize(cross(unique[static_cast<size_t>(i1)] - unique[static_cast<size_t>(i0)],
                                             unique[static_cast<size_t>(i2)] - unique[static_cast<size_t>(i0)]));
    int i3 = i0;
    float max_plane_distance = -1.0f;
    for (size_t i = 0; i < unique.size(); ++i) {
        const float distance = std::fabs(dot(plane_normal, unique[i] - unique[static_cast<size_t>(i0)]));
        if (distance > max_plane_distance) {
            max_plane_distance = distance;
            i3 = static_cast<int>(i);
        }
    }
    if (max_plane_distance <= tick) return false;
    std::vector<HullFace> faces;
    if (!buildHullFaces(unique, i0, i1, i2, i3, tick, &faces) || faces.size() < 4) return false;
    std::vector<int> remap(unique.size(), -1);
    for (const HullFace& face : faces) {
        const int corners[3] = {face.a, face.b, face.c};
        for (int corner : corners) {
            if (remap[static_cast<size_t>(corner)] < 0) {
                remap[static_cast<size_t>(corner)] = static_cast<int>(out_vertices->size());
                out_vertices->push_back(unique[static_cast<size_t>(corner)]);
            }
            out_triangles->push_back(static_cast<unsigned>(remap[static_cast<size_t>(corner)]));
        }
    }
    return !out_triangles->empty();
}

ColliderShape buildPrimitiveColliderShape(PrimitiveKind kind, const ColliderBuildSettings& settings,
                                          const Vec3& actor_scale, const Vec3& local_offset,
                                          const Vec3& local_rotation_euler, const Vec3& local_scale) {
    ColliderShape shape;
    const Vec3 scale = combinedScale(actor_scale, local_scale);
    const Quat rot = quatFromEuler(local_rotation_euler);
    const int budget = settings.hull_vertex_budget > 4 ? settings.hull_vertex_budget : 64;
    const int max_parts = std::max(1, settings.max_parts);
    const int lod = settings.lod;

    switch (kind) {
        case PrimitiveKind::Cube: {
            ConvexPart part;
            part.kind = ColliderShapeKind::Box;
            part.half = Vec3(std::max(1e-3f, std::fabs(scale.x * 0.5f)), std::max(1e-3f, std::fabs(scale.y * 0.5f)),
                             std::max(1e-3f, std::fabs(scale.z * 0.5f)));
            part.offset = local_offset;
            part.rotation = rot;
            shape.kind = ColliderShapeKind::Box;
            shape.parts.push_back(part);
            break;
        }
        case PrimitiveKind::Sphere: {
            const float sx = std::fabs(scale.x), sy = std::fabs(scale.y), sz = std::fabs(scale.z);
            if (nearlyEqual(sx, sy) && nearlyEqual(sx, sz) && lod != 2) {
                ConvexPart part;
                part.kind = ColliderShapeKind::Sphere;
                part.radius = std::max(1e-3f, 0.5f * sx);
                part.offset = local_offset;
                part.rotation = rot;
                shape.kind = ColliderShapeKind::Sphere;
                shape.parts.push_back(part);
            } else {
                ConvexPart part = makeHullPart(sphereSamplePoints(), scale, rot, local_offset, std::min(budget, 32));
                shape.kind = ColliderShapeKind::ConvexHull;
                shape.parts.push_back(part);
            }
            break;
        }
        case PrimitiveKind::Cylinder: {
            const float sx = std::fabs(scale.x), sy = std::fabs(scale.y), sz = std::fabs(scale.z);
            if (nearlyEqual(sx, sz) && lod != 2) {
                ConvexPart part;
                part.kind = ColliderShapeKind::Cylinder;
                part.radius = std::max(1e-3f, 0.5f * sx);
                part.half_height = std::max(1e-3f, 0.5f * sy);
                part.offset = local_offset;
                part.rotation = rot;
                shape.kind = ColliderShapeKind::Cylinder;
                shape.parts.push_back(part);
            } else {
                ConvexPart part = makeHullPart(cylinderSamplePoints(), scale, rot, local_offset, std::min(budget, 32));
                shape.kind = ColliderShapeKind::ConvexHull;
                shape.parts.push_back(part);
            }
            break;
        }
        case PrimitiveKind::Cone: {
            const int cone_budget = (lod == 1) ? std::min(budget, 12) : std::min(budget, 16);
            ConvexPart part = makeHullPart(coneSamplePoints(), scale, rot, local_offset, cone_budget);
            shape.kind = ColliderShapeKind::ConvexHull;
            shape.parts.push_back(part);
            break;
        }
        case PrimitiveKind::Pyramid: {
            const std::vector<Vec3> points = meshUniquePoints(MeshBuilder::pyramid());
            ConvexPart part = makeHullPart(points, scale, rot, local_offset, std::min(budget, 8));
            shape.kind = ColliderShapeKind::ConvexHull;
            shape.parts.push_back(part);
            break;
        }
        case PrimitiveKind::Plane: {
            ConvexPart part;
            part.kind = ColliderShapeKind::Box;
            const float thickness = std::max(0.01f, std::fabs(scale.y) * 0.01f);
            part.half = Vec3(std::max(1e-3f, std::fabs(scale.x * 0.5f)), thickness,
                             std::max(1e-3f, std::fabs(scale.z * 0.5f)));
            part.offset = local_offset;
            part.rotation = rot;
            shape.kind = ColliderShapeKind::Box;
            shape.parts.push_back(part);
            break;
        }
        case PrimitiveKind::Torus:
        default: {
            const std::vector<Vec3> unit_points = meshUniquePoints(MeshBuilder::torus(32, 14));
            if (lod == 2 || max_parts <= 1) {
                if (lod == 2) {
                    Aabb box;
                    box.min = Vec3(1e30f);
                    box.max = Vec3(-1e30f);
                    for (const Vec3& p : unit_points) {
                        Vec3 t;
                        transformPoint(p, scale, rot, local_offset, &t);
                        box.grow(t);
                    }
                    shape.kind = ColliderShapeKind::Box;
                    shape.parts.push_back(makeBoxFromBounds(box, Quat(), Vec3(0.0f)));
                } else {
                    ConvexPart part = makeHullPart(unit_points, scale, rot, local_offset, budget);
                    shape.kind = ColliderShapeKind::ConvexHull;
                    shape.parts.push_back(part);
                }
                break;
            }
            // 环面非凸带孔：沿大圆分区，每区生成一个凸包部件（环向复合，保留中心孔洞）。
            const int sectors = (lod == 1) ? 8 : std::min(12, max_parts);
            std::vector<std::vector<Vec3>> groups(static_cast<size_t>(sectors));
            for (const Vec3& p : unit_points) {
                float angle = std::atan2(p.z, p.x);
                if (angle < 0.0f) angle += 2.0f * kPi;
                int sector = static_cast<int>(angle / (2.0f * kPi) * static_cast<float>(sectors));
                sector = std::max(0, std::min(sectors - 1, sector));
                groups[static_cast<size_t>(sector)].push_back(p);
            }
            shape.kind = ColliderShapeKind::Compound;
            for (const std::vector<Vec3>& group : groups) {
                if (group.empty()) continue;
                ConvexPart part = makeHullPart(group, scale, rot, local_offset, std::min(budget, 32));
                shape.parts.push_back(part);
            }
            if (shape.parts.empty()) {
                ConvexPart part = makeHullPart(unit_points, scale, rot, local_offset, budget);
                shape.parts.push_back(part);
            }
            break;
        }
    }
    shape.recomputeBounds();
    return shape;
}

ColliderShape buildMeshColliderShape(const Mesh& mesh, const ColliderBuildSettings& settings, const Vec3& actor_scale,
                                     const Vec3& local_offset, const Vec3& local_rotation_euler,
                                     const Vec3& local_scale) {
    ColliderShape shape;
    const Vec3 scale = combinedScale(actor_scale, local_scale);
    const Quat rot = quatFromEuler(local_rotation_euler);
    const int budget = settings.hull_vertex_budget > 4 ? settings.hull_vertex_budget : 64;
    const std::vector<Vec3> unit_points = meshUniquePoints(mesh);
    if (unit_points.empty()) {
        ConvexPart part;
        part.kind = ColliderShapeKind::Box;
        part.half = Vec3(std::max(1e-3f, std::fabs(scale.x * 0.5f)), std::max(1e-3f, std::fabs(scale.y * 0.5f)),
                         std::max(1e-3f, std::fabs(scale.z * 0.5f)));
        part.offset = local_offset;
        part.rotation = rot;
        shape.kind = ColliderShapeKind::Box;
        shape.parts.push_back(part);
        shape.recomputeBounds();
        return shape;
    }
    if (settings.lod == 2) {
        Aabb box;
        box.min = Vec3(1e30f);
        box.max = Vec3(-1e30f);
        for (const Vec3& p : unit_points) {
            Vec3 t;
            transformPoint(p, scale, rot, local_offset, &t);
            box.grow(t);
        }
        shape.kind = ColliderShapeKind::Box;
        shape.parts.push_back(makeBoxFromBounds(box, Quat(), Vec3(0.0f)));
        shape.recomputeBounds();
        return shape;
    }
    const int hull_budget = (settings.lod == 1) ? std::min(budget, 32) : budget;
    ConvexPart part = makeHullPart(unit_points, scale, rot, local_offset, hull_budget);
    shape.kind = ColliderShapeKind::ConvexHull;
    shape.parts.push_back(part);
    shape.recomputeBounds();
    return shape;
}

ColliderShape buildComplexPolyhedronColliderShape(const Mesh& mesh, const ColliderBuildSettings& settings,
                                                  const Vec3& actor_scale, const Vec3& local_offset,
                                                  const Vec3& local_rotation_euler, const Vec3& local_scale) {
    ColliderShape shape;
    const Vec3 scale = combinedScale(actor_scale, local_scale);
    const Quat rot = quatFromEuler(local_rotation_euler);
    if (mesh.vertices.empty() || mesh.indices.size() < 3) return shape;
    ColliderDecompositionSettings decomposition;
    decomposition.max_parts = settings.max_parts > 0 ? std::min(settings.max_parts, 64) : 16;
    const int total_vertex_cap =
        std::max(4, static_cast<int>(std::floor(static_cast<float>(mesh.vertices.size()) * 0.6f)));
    decomposition.max_parts = std::min(decomposition.max_parts, std::max(1, total_vertex_cap / 12));
    decomposition.hull_vertex_budget = std::max(64, settings.hull_vertex_budget);
    decomposition.total_vertex_budget = total_vertex_cap;
    ColliderDecompositionResult result;
    std::string decomposition_error;
    if (!decomposeMeshToConvexHulls(mesh, decomposition, &result, &decomposition_error)) {
        return buildMeshColliderShape(mesh, settings, actor_scale, local_offset, local_rotation_euler, local_scale);
    }
    Aabb mesh_bounds;
    mesh_bounds.min = Vec3(1e30f);
    mesh_bounds.max = Vec3(-1e30f);
    for (const Vertex& vertex : mesh.vertices) mesh_bounds.grow(vertex.position);
    for (const std::vector<Vec3>& hull_source : result.hulls) {
        std::vector<Vec3> transformed;
        transformed.reserve(hull_source.size());
        for (const Vec3& point : hull_source) {
            const Vec3 clamped(std::clamp(point.x, mesh_bounds.min.x, mesh_bounds.max.x),
                               std::clamp(point.y, mesh_bounds.min.y, mesh_bounds.max.y),
                               std::clamp(point.z, mesh_bounds.min.z, mesh_bounds.max.z));
            Vec3 local_position;
            transformPoint(clamped, scale, rot, local_offset, &local_position);
            transformed.push_back(local_position);
        }
        if (transformed.size() < 4) continue;
        ConvexPart part;
        part.kind = ColliderShapeKind::ConvexHull;
        part.verts = std::move(transformed);
        part.offset = Vec3(0.0f);
        shape.parts.push_back(std::move(part));
    }
    if (shape.parts.empty()) {
        return buildMeshColliderShape(mesh, settings, actor_scale, local_offset, local_rotation_euler, local_scale);
    }
    if (shape.parts.size() == 1) shape.kind = shape.parts[0].kind;
    else shape.kind = ColliderShapeKind::Compound;
    shape.recomputeBounds();
    return shape;
}

ColliderShape buildDefaultMeshColliderShape(const MeshAsset& asset, const ColliderBuildSettings& settings,
                                            const Vec3& actor_scale, const Vec3& local_offset,
                                            const Vec3& local_rotation_euler, const Vec3& local_scale) {
    ColliderShape shape;
    if (asset.default_collision == MeshDefaultCollision::None) {
        shape.recomputeBounds();
        return shape;
    }
    if (asset.default_collision == MeshDefaultCollision::Box) {
        Mesh bounds_mesh;
        bounds_mesh.vertices.reserve(8);
        for (int corner = 0; corner < 8; ++corner) {
            const Vec3 p((corner & 1) ? asset.bounds.max.x : asset.bounds.min.x,
                         (corner & 2) ? asset.bounds.max.y : asset.bounds.min.y,
                         (corner & 4) ? asset.bounds.max.z : asset.bounds.min.z);
            bounds_mesh.vertices.emplace_back(p, Vec3(0.0f, 1.0f, 0.0f));
        }
        ColliderBuildSettings box_settings = settings;
        box_settings.lod = 2;
        return buildMeshColliderShape(bounds_mesh, box_settings, actor_scale, local_offset, local_rotation_euler,
                                      local_scale);
    }
    if (asset.default_collision == MeshDefaultCollision::ComplexPolyhedron && !asset.mesh.vertices.empty()) {
        return buildComplexPolyhedronColliderShape(asset.mesh, settings, actor_scale, local_offset, local_rotation_euler,
                                                   local_scale);
    }
    shape.recomputeBounds();
    return shape;
}

}  // namespace core
}  // namespace cec
