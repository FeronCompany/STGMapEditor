#include "physics/ColliderBuilder.h"

#include <algorithm>
#include <cmath>
#include <map>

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

}  // namespace detail_colliderbuilder
using namespace detail_colliderbuilder;

void extractHullVertices(const std::vector<Vec3>& points, int budget, std::vector<Vec3>* out) {
    if (!out) return;
    out->clear();
    const std::vector<Vec3> unique = dedupePoints(points);
    if (unique.empty()) return;
    if (budget < 4) budget = 4;
    if (static_cast<int>(unique.size()) <= budget) {
        *out = unique;
        return;
    }
    // 超预算：沿均匀分布的方向取极值点，得到顶点数受限的凸包近似。
    std::vector<Vec3> hull;
    const int target = std::min(budget, static_cast<int>(unique.size()));
    auto addExtreme = [&](const Vec3& dir) {
        if (static_cast<int>(hull.size()) >= target) return;
        Vec3 best = unique[0];
        float best_dot = dot(best, dir);
        for (size_t i = 1; i < unique.size(); ++i) {
            const float d = dot(unique[i], dir);
            if (d > best_dot) {
                best_dot = d;
                best = unique[i];
            }
        }
        for (const Vec3& h : hull) {
            if (std::fabs(h.x - best.x) < 1e-4f && std::fabs(h.y - best.y) < 1e-4f && std::fabs(h.z - best.z) < 1e-4f) return;
        }
        hull.push_back(best);
    };
    const Vec3 axes[6] = {Vec3(1, 0, 0),  Vec3(-1, 0, 0), Vec3(0, 1, 0),
                          Vec3(0, -1, 0), Vec3(0, 0, 1),  Vec3(0, 0, -1)};
    for (const Vec3& a : axes) addExtreme(a);
    const int fibonacci_count = std::max(16, target * 3);
    for (int i = 0; i < fibonacci_count && static_cast<int>(hull.size()) < target; ++i) {
        const float y = 1.0f - (static_cast<float>(i) + 0.5f) / static_cast<float>(fibonacci_count) * 2.0f;
        const float radius = std::sqrt(std::max(0.0f, 1.0f - y * y));
        const float theta = 2.39996323f * static_cast<float>(i);
        addExtreme(normalize(Vec3(std::cos(theta) * radius, y, std::sin(theta) * radius)));
    }
    *out = hull;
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

}  // namespace core
}  // namespace cec
