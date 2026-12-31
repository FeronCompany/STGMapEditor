#include "physics/ColliderShape.h"

#include <algorithm>
#include <cmath>

#include "physics/ColliderBuilder.h"

namespace cec {
namespace core {

namespace detail_collidershape {

const char* kShapeNames[] = {"Box", "Sphere", "Capsule", "Cylinder", "ConvexHull", "Compound", "TriangleMesh", "HeightField"};
const char* kShapeKeys[] = {"box", "sphere", "capsule", "cylinder", "convex", "compound", "trimesh", "heightfield"};

struct HullFacet {
    Vec3 normal;
    float offset = 0.0f;
};

void buildHullFacetPlanes(const std::vector<Vec3>& verts, std::vector<HullFacet>* facets) {
    if (!facets) return;
    facets->clear();
    std::vector<Vec3> hull_vertices;
    std::vector<unsigned> hull_triangles;
    if (!buildConvexHullMesh(verts, &hull_vertices, &hull_triangles) || hull_triangles.size() < 3) return;
    Vec3 center(0.0f);
    Vec3 bounds_min = hull_vertices[0];
    Vec3 bounds_max = hull_vertices[0];
    for (const Vec3& vertex : hull_vertices) {
        center = center + vertex;
        bounds_min.x = std::min(bounds_min.x, vertex.x);
        bounds_min.y = std::min(bounds_min.y, vertex.y);
        bounds_min.z = std::min(bounds_min.z, vertex.z);
        bounds_max.x = std::max(bounds_max.x, vertex.x);
        bounds_max.y = std::max(bounds_max.y, vertex.y);
        bounds_max.z = std::max(bounds_max.z, vertex.z);
    }
    center = center / static_cast<float>(hull_vertices.size());
    const float tolerance = std::max(1e-5f, length(bounds_max - bounds_min) * 1e-4f);
    for (size_t i = 0; i + 2 < hull_triangles.size(); i += 3) {
        const Vec3& a = hull_vertices[hull_triangles[i]];
        const Vec3& b = hull_vertices[hull_triangles[i + 1]];
        const Vec3& c = hull_vertices[hull_triangles[i + 2]];
        Vec3 normal = cross(b - a, c - a);
        const float normal_length = length(normal);
        if (normal_length <= tolerance * tolerance) continue;
        normal = normal / normal_length;
        if (dot(normal, center - a) > 0.0f) normal = normal * -1.0f;
        const float offset = -dot(normal, a);
        bool duplicate = false;
        for (const HullFacet& facet : *facets) {
            if (dot(facet.normal, normal) > 0.9995f && std::fabs(facet.offset - offset) <= tolerance * 4.0f) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) facets->push_back(HullFacet{normal, offset});
    }
}

void appendPartWireSegments(const ConvexPart& part, std::vector<Vec3>* out_segments) {
    if (!out_segments) return;
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3},
                                     {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    if (part.kind == ColliderShapeKind::ConvexHull) {
        std::vector<Vec3> hull_segments;
        buildConvexHullWireSegments(part.verts, &hull_segments);
        out_segments->insert(out_segments->end(), hull_segments.begin(), hull_segments.end());
        return;
    }
    if (part.kind == ColliderShapeKind::Sphere || part.kind == ColliderShapeKind::Capsule ||
        part.kind == ColliderShapeKind::Cylinder) {
        const float radius = std::max(1e-3f, part.radius);
        const float half_height = part.kind == ColliderShapeKind::Sphere ? 0.0f : std::max(0.0f, part.half_height);
        auto emit_local = [&](const Vec3& local) { return part.offset + part.rotation.rotate(local); };
        auto emit_ring = [&](float y, int plane) {
            const int segments = 16;
            Vec3 previous;
            for (int s = 0; s <= segments; ++s) {
                const float angle = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
                Vec3 local;
                if (plane == 0) {
                    local = Vec3(radius * std::cos(angle), y + radius * std::sin(angle), 0.0f);
                } else if (plane == 1) {
                    local = Vec3(radius * std::cos(angle), y, radius * std::sin(angle));
                } else {
                    local = Vec3(0.0f, y + radius * std::cos(angle), radius * std::sin(angle));
                }
                const Vec3 current = emit_local(local);
                if (s > 0) {
                    out_segments->push_back(previous);
                    out_segments->push_back(current);
                }
                previous = current;
            }
        };
        auto emit_cap_arc = [&](int plane, float base_y, float sign) {
            const int segments = 8;
            Vec3 previous;
            for (int s = 0; s <= segments; ++s) {
                const float angle = kPi * static_cast<float>(s) / static_cast<float>(segments);
                const float chord = radius * std::cos(angle);
                const float height = base_y + sign * radius * std::sin(angle);
                const Vec3 local = plane == 0 ? Vec3(chord, height, 0.0f) : Vec3(0.0f, height, chord);
                const Vec3 current = emit_local(local);
                if (s > 0) {
                    out_segments->push_back(previous);
                    out_segments->push_back(current);
                }
                previous = current;
            }
        };
        if (part.kind == ColliderShapeKind::Sphere) {
            emit_ring(0.0f, 0);
            emit_ring(0.0f, 1);
            emit_ring(0.0f, 2);
        } else {
            emit_ring(half_height, 1);
            emit_ring(-half_height, 1);
            for (int s = 0; s < 8; ++s) {
                const float angle = 2.0f * kPi * static_cast<float>(s) / 8.0f;
                const Vec3 low(radius * std::cos(angle), -half_height, radius * std::sin(angle));
                const Vec3 high(radius * std::cos(angle), half_height, radius * std::sin(angle));
                out_segments->push_back(emit_local(low));
                out_segments->push_back(emit_local(high));
            }
            if (part.kind == ColliderShapeKind::Capsule) {
                emit_cap_arc(0, half_height, 1.0f);
                emit_cap_arc(2, half_height, 1.0f);
                emit_cap_arc(0, -half_height, -1.0f);
                emit_cap_arc(2, -half_height, -1.0f);
            }
        }
        return;
    }
    Vec3 corners[8];
    for (int i = 0; i < 8; ++i) {
        Vec3 local;
        if (part.kind == ColliderShapeKind::Box) {
            local = Vec3((i & 1) ? part.half.x : -part.half.x, (i & 2) ? part.half.y : -part.half.y,
                         (i & 4) ? part.half.z : -part.half.z);
            corners[i] = part.rotation.rotate(local) + part.offset;
        } else {
            const Aabb box = part.localBounds();
            local = Vec3((i & 1) ? box.max.x : box.min.x, (i & 2) ? box.max.y : box.min.y,
                         (i & 4) ? box.max.z : box.min.z);
            corners[i] = local;
        }
    }
    for (int i = 0; i < 12; ++i) {
        out_segments->push_back(corners[edges[i][0]]);
        out_segments->push_back(corners[edges[i][1]]);
    }
}

}  // namespace detail_collidershape
using namespace detail_collidershape;

int colliderShapeKindCount() { return static_cast<int>(ColliderShapeKind::Count); }

const char* colliderShapeName(ColliderShapeKind kind) {
    const int index = static_cast<int>(kind);
    if (index < 0 || index >= colliderShapeKindCount()) return "Unknown";
    return kShapeNames[index];
}

const char* colliderShapeKey(ColliderShapeKind kind) {
    const int index = static_cast<int>(kind);
    if (index < 0 || index >= colliderShapeKindCount()) return "box";
    return kShapeKeys[index];
}

ColliderShapeKind colliderShapeFromKey(const std::string& key) {
    for (int i = 0; i < colliderShapeKindCount(); ++i) {
        if (key == kShapeKeys[i]) return static_cast<ColliderShapeKind>(i);
    }
    return ColliderShapeKind::Box;
}

Vec3 ConvexPart::support(const Vec3& dir) const {
    switch (kind) {
        case ColliderShapeKind::Sphere: {
            const float len = length(dir);
            const Vec3 push = (len > 1e-8f) ? (dir * (radius / len)) : Vec3(0.0f);
            return offset + rotation.rotate(push);
        }
        case ColliderShapeKind::Capsule: {
            const float len = length(dir);
            const Vec3 push = (len > 1e-8f) ? (dir * (radius / len)) : Vec3(0.0f);
            const Vec3 axis(0.0f, (dir.y >= 0.0f) ? half_height : -half_height, 0.0f);
            return offset + rotation.rotate(push + axis);
        }
        case ColliderShapeKind::Cylinder: {
            const float radial = std::sqrt(dir.x * dir.x + dir.z * dir.z);
            Vec3 local(0.0f, (dir.y >= 0.0f) ? half_height : -half_height, 0.0f);
            if (radial > 1e-8f) {
                local.x = dir.x / radial * radius;
                local.z = dir.z / radial * radius;
            }
            return offset + rotation.rotate(local);
        }
        case ColliderShapeKind::ConvexHull: {
            if (verts.empty()) return offset;
            Vec3 best = verts[0];
            float best_dot = dot(best, dir);
            for (size_t i = 1; i < verts.size(); ++i) {
                const float d = dot(verts[i], dir);
                if (d > best_dot) {
                    best_dot = d;
                    best = verts[i];
                }
            }
            return best;
        }
        case ColliderShapeKind::Box:
        default: {
            const float sx = (dir.x >= 0.0f) ? half.x : -half.x;
            const float sy = (dir.y >= 0.0f) ? half.y : -half.y;
            const float sz = (dir.z >= 0.0f) ? half.z : -half.z;
            return offset + rotation.rotate(Vec3(sx, sy, sz));
        }
    }
}

Aabb ConvexPart::localBounds() const {
    Aabb box;
    switch (kind) {
        case ColliderShapeKind::Sphere: {
            const Vec3 d(std::fabs(radius), std::fabs(radius), std::fabs(radius));
            box.min = offset - d;
            box.max = offset + d;
            break;
        }
        case ColliderShapeKind::Capsule:
        case ColliderShapeKind::Cylinder: {
            const Vec3 local_min(-radius, -half_height - ((kind == ColliderShapeKind::Capsule) ? radius : 0.0f), -radius);
            const Vec3 local_max(radius, half_height + ((kind == ColliderShapeKind::Capsule) ? radius : 0.0f), radius);
            box.min = Vec3(1e30f);
            box.max = Vec3(-1e30f);
            for (int i = 0; i < 8; ++i) {
                const Vec3 corner((i & 1) ? local_max.x : local_min.x, (i & 2) ? local_max.y : local_min.y,
                                  (i & 4) ? local_max.z : local_min.z);
                box.grow(offset + rotation.rotate(corner));
            }
            break;
        }
        case ColliderShapeKind::ConvexHull: {
            if (verts.empty()) {
                box.min = offset;
                box.max = offset;
                break;
            }
            box.min = verts[0];
            box.max = verts[0];
            for (const Vec3& v : verts) box.grow(v);
            break;
        }
        case ColliderShapeKind::Box:
        default: {
            box.min = Vec3(1e30f);
            box.max = Vec3(-1e30f);
            for (int i = 0; i < 8; ++i) {
                const Vec3 corner(((i & 1) ? half.x : -half.x), ((i & 2) ? half.y : -half.y), ((i & 4) ? half.z : -half.z));
                box.grow(offset + rotation.rotate(corner));
            }
            break;
        }
    }
    return box;
}

float ConvexPart::volume() const {
    switch (kind) {
        case ColliderShapeKind::Box:
            return 8.0f * std::fabs(half.x * half.y * half.z);
        case ColliderShapeKind::Sphere:
            return 4.0f / 3.0f * kPi * radius * radius * radius;
        case ColliderShapeKind::Capsule:
            return kPi * radius * radius * 2.0f * half_height + 4.0f / 3.0f * kPi * radius * radius * radius;
        case ColliderShapeKind::Cylinder:
            return kPi * radius * radius * 2.0f * half_height;
        case ColliderShapeKind::ConvexHull: {
            const Aabb box = localBounds();
            const Vec3 size = box.max - box.min;
            return std::max(0.0f, size.x * size.y * size.z) * 0.5f;
        }
        default:
            return 0.0f;
    }
}

Vec3 ConvexPart::unitInertia() const {
    switch (kind) {
        case ColliderShapeKind::Box: {
            const float dx = 2.0f * half.x, dy = 2.0f * half.y, dz = 2.0f * half.z;
            return Vec3((dy * dy + dz * dz) / 12.0f, (dx * dx + dz * dz) / 12.0f, (dx * dx + dy * dy) / 12.0f);
        }
        case ColliderShapeKind::Sphere: {
            const float i = 0.4f * radius * radius;
            return Vec3(i, i, i);
        }
        case ColliderShapeKind::Capsule: {
            const float r2 = radius * radius;
            const float h = 2.0f * half_height;
            const float iy = 0.5f * r2;
            const float ix = (3.0f * r2 + h * h) / 12.0f;
            return Vec3(ix, iy, ix);
        }
        case ColliderShapeKind::Cylinder: {
            const float r2 = radius * radius;
            const float h = 2.0f * half_height;
            const float iy = 0.5f * r2;
            const float ix = (3.0f * r2 + h * h) / 12.0f;
            return Vec3(ix, iy, ix);
        }
        case ColliderShapeKind::ConvexHull: {
            const Aabb box = localBounds();
            const Vec3 size = box.max - box.min;
            return Vec3((size.y * size.y + size.z * size.z) / 12.0f, (size.x * size.x + size.z * size.z) / 12.0f,
                        (size.x * size.x + size.y * size.y) / 12.0f);
        }
        default:
            return Vec3(0.0f);
    }
}

void ConvexPart::featureVertices(std::vector<Vec3>* out) const {
    if (!out) return;
    switch (kind) {
        case ColliderShapeKind::Box: {
            for (int i = 0; i < 8; ++i) {
                const Vec3 corner(((i & 1) ? half.x : -half.x), ((i & 2) ? half.y : -half.y), ((i & 4) ? half.z : -half.z));
                out->push_back(offset + rotation.rotate(corner));
            }
            break;
        }
        case ColliderShapeKind::Cylinder: {
            const int segments = 8;
            for (int s = 0; s < segments; ++s) {
                const float a = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
                for (int sign = -1; sign <= 1; sign += 2) {
                    const Vec3 p(std::cos(a) * radius, sign * half_height, std::sin(a) * radius);
                    out->push_back(offset + rotation.rotate(p));
                }
            }
            break;
        }
        case ColliderShapeKind::Capsule: {
            for (int sign = -1; sign <= 1; sign += 2) {
                const Vec3 p(0.0f, sign * (half_height + radius), 0.0f);
                out->push_back(offset + rotation.rotate(p));
            }
            break;
        }
        case ColliderShapeKind::Sphere: {
            out->push_back(offset + rotation.rotate(Vec3(0.0f, -radius, 0.0f)));
            break;
        }
        case ColliderShapeKind::ConvexHull:
        default: {
            for (const Vec3& v : verts) out->push_back(v);
            break;
        }
    }
}

void ColliderShape::recomputeBounds() {
    local_bounds.min = Vec3(1e30f);
    local_bounds.max = Vec3(-1e30f);
    for (const ConvexPart& part : parts) {
        const Aabb box = part.localBounds();
        local_bounds.min.x = std::min(local_bounds.min.x, box.min.x);
        local_bounds.min.y = std::min(local_bounds.min.y, box.min.y);
        local_bounds.min.z = std::min(local_bounds.min.z, box.min.z);
        local_bounds.max.x = std::max(local_bounds.max.x, box.max.x);
        local_bounds.max.y = std::max(local_bounds.max.y, box.max.y);
        local_bounds.max.z = std::max(local_bounds.max.z, box.max.z);
    }
    if (parts.empty()) {
        local_bounds.min = Vec3(0.0f);
        local_bounds.max = Vec3(0.0f);
    }
}

int ColliderShape::totalVertexCount() const {
    int total = 0;
    for (const ConvexPart& part : parts) {
        switch (part.kind) {
            case ColliderShapeKind::Box:
                total += 8;
                break;
            case ColliderShapeKind::Sphere:
                total += 1;
                break;
            case ColliderShapeKind::Capsule:
                total += 8;
                break;
            case ColliderShapeKind::Cylinder:
                total += 16;
                break;
            case ColliderShapeKind::ConvexHull:
            default:
                total += static_cast<int>(part.verts.size());
                break;
        }
    }
    return total;
}

void buildConvexHullWireSegments(const std::vector<Vec3>& points, std::vector<Vec3>* out_segments) {
    if (!out_segments) return;
    out_segments->clear();
    const int count = static_cast<int>(points.size());
    if (count < 2) return;
    Vec3 min_point = points[0];
    Vec3 max_point = points[0];
    for (const Vec3& point : points) {
        min_point.x = std::min(min_point.x, point.x);
        min_point.y = std::min(min_point.y, point.y);
        min_point.z = std::min(min_point.z, point.z);
        max_point.x = std::max(max_point.x, point.x);
        max_point.y = std::max(max_point.y, point.y);
        max_point.z = std::max(max_point.z, point.z);
    }
    const float diagonal = length(max_point - min_point);
    const float tolerance = std::max(1e-5f, diagonal * 1e-4f);
    auto add_edge = [&](int a, int b) {
        out_segments->push_back(points[static_cast<size_t>(a)]);
        out_segments->push_back(points[static_cast<size_t>(b)]);
    };
    if (count <= 3) {
        for (int i = 0; i < count; ++i) {
            for (int j = i + 1; j < count; ++j) add_edge(i, j);
        }
        return;
    }
    struct SupportingPlane {
        Vec3 normal;
        float offset = 0.0f;
    };
    std::vector<SupportingPlane> planes;
    for (int i = 0; i < count; ++i) {
        for (int j = i + 1; j < count; ++j) {
            planes.clear();
            for (int k = 0; k < count; ++k) {
                if (k == i || k == j) continue;
                Vec3 normal = cross(points[static_cast<size_t>(j)] - points[static_cast<size_t>(i)],
                                    points[static_cast<size_t>(k)] - points[static_cast<size_t>(i)]);
                const float normal_length = length(normal);
                if (normal_length <= tolerance * tolerance) continue;
                normal = normal / normal_length;
                float min_distance = 0.0f;
                float max_distance = 0.0f;
                bool supported = true;
                for (int l = 0; l < count; ++l) {
                    const float distance =
                        dot(normal, points[static_cast<size_t>(l)] - points[static_cast<size_t>(i)]);
                    min_distance = std::min(min_distance, distance);
                    max_distance = std::max(max_distance, distance);
                    if (min_distance < -tolerance && max_distance > tolerance) {
                        supported = false;
                        break;
                    }
                }
                if (!supported) continue;
                float offset = dot(normal, points[static_cast<size_t>(i)]);
                if (max_distance > tolerance || min_distance < -tolerance) {
                    if (min_distance < -tolerance) {
                        normal = normal * -1.0f;
                        offset = -offset;
                    }
                } else {
                    if (normal.x < -1e-6f || (std::fabs(normal.x) <= 1e-6f && normal.y < -1e-6f) ||
                        (std::fabs(normal.x) <= 1e-6f && std::fabs(normal.y) <= 1e-6f && normal.z < 0.0f)) {
                        normal = normal * -1.0f;
                        offset = -offset;
                    }
                }
                bool duplicate = false;
                for (const SupportingPlane& plane : planes) {
                    if (dot(plane.normal, normal) > 0.9995f && std::fabs(plane.offset - offset) <= tolerance) {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate) continue;
                planes.push_back(SupportingPlane{normal, offset});
                if (planes.size() >= 2) break;
            }
            if (planes.size() >= 2) add_edge(i, j);
        }
    }
}

void buildColliderShapeWireSegments(const ColliderShape& shape, std::vector<Vec3>* out_segments) {
    if (!out_segments) return;
    out_segments->clear();
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3},
                                     {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const ConvexPart& part : shape.parts) {
        if (part.kind == ColliderShapeKind::ConvexHull) {
            std::vector<Vec3> hull_segments;
            buildConvexHullWireSegments(part.verts, &hull_segments);
            out_segments->insert(out_segments->end(), hull_segments.begin(), hull_segments.end());
            continue;
        }
        if (part.kind == ColliderShapeKind::Sphere || part.kind == ColliderShapeKind::Capsule ||
            part.kind == ColliderShapeKind::Cylinder) {
            const float radius = std::max(1e-3f, part.radius);
            const float half_height = part.kind == ColliderShapeKind::Sphere ? 0.0f : std::max(0.0f, part.half_height);
            auto emit_local = [&](const Vec3& local) { return part.offset + part.rotation.rotate(local); };
            auto emit_ring = [&](float y, int plane) {
                const int segments = 16;
                Vec3 previous;
                for (int s = 0; s <= segments; ++s) {
                    const float angle = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
                    Vec3 local;
                    if (plane == 0) {
                        local = Vec3(radius * std::cos(angle), y + radius * std::sin(angle), 0.0f);
                    } else if (plane == 1) {
                        local = Vec3(radius * std::cos(angle), y, radius * std::sin(angle));
                    } else {
                        local = Vec3(0.0f, y + radius * std::cos(angle), radius * std::sin(angle));
                    }
                    const Vec3 current = emit_local(local);
                    if (s > 0) {
                        out_segments->push_back(previous);
                        out_segments->push_back(current);
                    }
                    previous = current;
                }
            };
            auto emit_cap_arc = [&](int plane, float base_y, float sign) {
                const int segments = 8;
                Vec3 previous;
                for (int s = 0; s <= segments; ++s) {
                    const float angle = kPi * static_cast<float>(s) / static_cast<float>(segments);
                    const float chord = radius * std::cos(angle);
                    const float height = base_y + sign * radius * std::sin(angle);
                    const Vec3 local = plane == 0 ? Vec3(chord, height, 0.0f) : Vec3(0.0f, height, chord);
                    const Vec3 current = emit_local(local);
                    if (s > 0) {
                        out_segments->push_back(previous);
                        out_segments->push_back(current);
                    }
                    previous = current;
                }
            };
            if (part.kind == ColliderShapeKind::Sphere) {
                emit_ring(0.0f, 0);
                emit_ring(0.0f, 1);
                emit_ring(0.0f, 2);
            } else {
                emit_ring(half_height, 1);
                emit_ring(-half_height, 1);
                for (int s = 0; s < 8; ++s) {
                    const float angle = 2.0f * kPi * static_cast<float>(s) / 8.0f;
                    const Vec3 low(radius * std::cos(angle), -half_height, radius * std::sin(angle));
                    const Vec3 high(radius * std::cos(angle), half_height, radius * std::sin(angle));
                    out_segments->push_back(emit_local(low));
                    out_segments->push_back(emit_local(high));
                }
                if (part.kind == ColliderShapeKind::Capsule) {
                    emit_cap_arc(0, half_height, 1.0f);
                    emit_cap_arc(2, half_height, 1.0f);
                    emit_cap_arc(0, -half_height, -1.0f);
                    emit_cap_arc(2, -half_height, -1.0f);
                }
            }
            continue;
        }
        Vec3 corners[8];
        for (int i = 0; i < 8; ++i) {
            Vec3 local;
            if (part.kind == ColliderShapeKind::Box) {
                local = Vec3((i & 1) ? part.half.x : -part.half.x, (i & 2) ? part.half.y : -part.half.y,
                             (i & 4) ? part.half.z : -part.half.z);
                corners[i] = part.rotation.rotate(local) + part.offset;
            } else {
                const Aabb box = part.localBounds();
                local = Vec3((i & 1) ? box.max.x : box.min.x, (i & 2) ? box.max.y : box.min.y,
                             (i & 4) ? box.max.z : box.min.z);
                corners[i] = local;
            }
        }
        for (int i = 0; i < 12; ++i) {
            out_segments->push_back(corners[edges[i][0]]);
            out_segments->push_back(corners[edges[i][1]]);
        }
    }
}

void buildColliderShapeVisibleWireSegments(const ColliderShape& shape, const Vec3& eye,
                                           std::vector<Vec3>* out_segments) {
    if (!out_segments) return;
    out_segments->clear();
    if (shape.parts.empty()) return;
    if (shape.parts.size() == 1) {
        buildColliderShapeWireSegments(shape, out_segments);
        return;
    }
    const float diagonal = length(shape.local_bounds.max - shape.local_bounds.min);
    const float tolerance = std::max(1e-5f, diagonal * 1e-4f);
    const size_t part_count = shape.parts.size();
    std::vector<std::vector<HullFacet>> facets(part_count);
    for (size_t i = 0; i < part_count; ++i) {
        if (shape.parts[i].kind == ColliderShapeKind::ConvexHull) {
            buildHullFacetPlanes(shape.parts[i].verts, &facets[i]);
        }
    }
    auto planesContaining = [&](const std::vector<HullFacet>& list, const Vec3& a, const Vec3& b) {
        std::vector<HullFacet> result;
        for (const HullFacet& facet : list) {
            if (std::fabs(dot(facet.normal, a) + facet.offset) <= tolerance &&
                std::fabs(dot(facet.normal, b) + facet.offset) <= tolerance) {
                result.push_back(facet);
            }
        }
        return result;
    };
    auto appendUnique = [&](const Vec3& a, const Vec3& b) {
        for (size_t i = 0; i + 1 < out_segments->size(); i += 2) {
            const Vec3& first = (*out_segments)[i];
            const Vec3& second = (*out_segments)[i + 1];
            const bool same = std::fabs(first.x - a.x) <= tolerance && std::fabs(first.y - a.y) <= tolerance &&
                              std::fabs(first.z - a.z) <= tolerance && std::fabs(second.x - b.x) <= tolerance &&
                              std::fabs(second.y - b.y) <= tolerance && std::fabs(second.z - b.z) <= tolerance;
            const bool reversed = std::fabs(first.x - b.x) <= tolerance && std::fabs(first.y - b.y) <= tolerance &&
                                  std::fabs(first.z - b.z) <= tolerance && std::fabs(second.x - a.x) <= tolerance &&
                                  std::fabs(second.y - a.y) <= tolerance && std::fabs(second.z - a.z) <= tolerance;
            if (same || reversed) return;
        }
        out_segments->push_back(a);
        out_segments->push_back(b);
    };
    for (size_t part_index = 0; part_index < part_count; ++part_index) {
        const ConvexPart& part = shape.parts[part_index];
        if (part.kind != ColliderShapeKind::ConvexHull || facets[part_index].empty()) {
            std::vector<Vec3> part_segments;
            appendPartWireSegments(part, &part_segments);
            for (size_t i = 0; i + 1 < part_segments.size(); i += 2) {
                appendUnique(part_segments[i], part_segments[i + 1]);
            }
            continue;
        }
        std::vector<Vec3> raw_segments;
        buildConvexHullWireSegments(part.verts, &raw_segments);
        for (size_t i = 0; i + 1 < raw_segments.size(); i += 2) {
            const Vec3& a = raw_segments[i];
            const Vec3& b = raw_segments[i + 1];
            const std::vector<HullFacet> own_planes = planesContaining(facets[part_index], a, b);
            bool front_facing = own_planes.empty();
            for (const HullFacet& facet : own_planes) {
                if (dot(facet.normal, eye - a) > 0.0f) {
                    front_facing = true;
                    break;
                }
            }
            if (!front_facing) continue;
            const Vec3 midpoint = (a + b) * 0.5f;
            bool inside_other = false;
            bool shared_seam = false;
            for (size_t other_index = 0; other_index < part_count && !inside_other && !shared_seam; ++other_index) {
                if (other_index == part_index || facets[other_index].empty()) continue;
                bool inside = true;
                for (const HullFacet& facet : facets[other_index]) {
                    if (dot(facet.normal, midpoint) + facet.offset > -tolerance) {
                        inside = false;
                        break;
                    }
                }
                if (inside) {
                    inside_other = true;
                    break;
                }
                const std::vector<HullFacet> other_planes = planesContaining(facets[other_index], a, b);
                if (other_planes.empty()) continue;
                for (const HullFacet& own : own_planes) {
                    for (const HullFacet& other : other_planes) {
                        if (dot(own.normal, other.normal) < -0.99f &&
                            std::fabs(own.offset + other.offset) <= tolerance * 4.0f) {
                            shared_seam = true;
                            break;
                        }
                    }
                    if (shared_seam) break;
                }
            }
            if (inside_other || shared_seam) continue;
            appendUnique(a, b);
        }
    }
}

}  // namespace core
}  // namespace cec
