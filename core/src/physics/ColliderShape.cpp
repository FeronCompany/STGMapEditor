#include "physics/ColliderShape.h"

#include <algorithm>
#include <cmath>

namespace cec {
namespace core {

namespace detail_collidershape {

const char* kShapeNames[] = {"Box", "Sphere", "Capsule", "Cylinder", "ConvexHull", "Compound", "TriangleMesh", "HeightField"};
const char* kShapeKeys[] = {"box", "sphere", "capsule", "cylinder", "convex", "compound", "trimesh", "heightfield"};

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

}  // namespace core
}  // namespace cec
