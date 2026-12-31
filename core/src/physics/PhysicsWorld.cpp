#include "physics/PhysicsWorld.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

namespace cec {
namespace core {

namespace detail_physicstypes {

const char* kMotionNames[] = {"Static", "Dynamic", "Kinematic"};
const char* kMotionKeys[] = {"static", "dynamic", "kinematic"};

}  // namespace detail_physicstypes
using namespace detail_physicstypes;

int actorMotionTypeCount() { return static_cast<int>(ActorMotionType::Count); }

const char* actorMotionTypeName(ActorMotionType type) {
    const int index = static_cast<int>(type);
    if (index < 0 || index >= actorMotionTypeCount()) return "Static";
    return kMotionNames[index];
}

const char* actorMotionTypeKey(ActorMotionType type) {
    const int index = static_cast<int>(type);
    if (index < 0 || index >= actorMotionTypeCount()) return "static";
    return kMotionKeys[index];
}

ActorMotionType actorMotionTypeFromKey(const std::string& key) {
    for (int i = 0; i < actorMotionTypeCount(); ++i) {
        if (key == kMotionKeys[i]) return static_cast<ActorMotionType>(i);
    }
    return ActorMotionType::Static;
}

namespace detail_physicsworld {

constexpr float kContactMargin = 0.01f;
constexpr float kBroadMargin = 0.02f;
constexpr float kSlop = 0.005f;
constexpr float kPositionCorrection = 0.8f;
constexpr float kRestitutionThreshold = 0.25f;
constexpr float kSleepLinear = 0.05f;
constexpr float kSleepAngular = 0.05f;
constexpr float kSleepTime = 0.5f;
constexpr float kTerrainFrictionStatic = 0.6f;
constexpr float kTerrainFrictionDynamic = 0.5f;
constexpr float kTerrainRestitution = 0.1f;

// 窄相代理：解析球/盒保持解析，凸包按主轴拟合定向包围盒参与窄相（地形接触仍使用真实特征顶点）。
struct ProxyPart {
    ColliderShapeKind kind = ColliderShapeKind::Box;
    Vec3 half = Vec3(0.5f);
    float radius = 0.5f;
    Vec3 offset = Vec3(0.0f);
    Quat rotation;
};

void extractPrincipalAxes(const std::vector<Vec3>& points, Vec3* center, std::array<Vec3, 3>* axes,
                          std::array<float, 3>* half_extents) {
    Aabb bounds{points.front(), points.front()};
    for (const Vec3& point : points) bounds.grow(point);
    *center = (bounds.min + bounds.max) * 0.5f;
    axes->at(0) = Vec3(1.0f, 0.0f, 0.0f);
    axes->at(1) = Vec3(0.0f, 1.0f, 0.0f);
    axes->at(2) = Vec3(0.0f, 0.0f, 1.0f);
    half_extents->at(0) = (bounds.max.x - bounds.min.x) * 0.5f;
    half_extents->at(1) = (bounds.max.y - bounds.min.y) * 0.5f;
    half_extents->at(2) = (bounds.max.z - bounds.min.z) * 0.5f;
    if (points.size() < 4) return;
    float covariance[6] = {0, 0, 0, 0, 0, 0};
    for (const Vec3& point : points) {
        const Vec3 d = point - *center;
        covariance[0] += d.x * d.x;
        covariance[1] += d.x * d.y;
        covariance[2] += d.x * d.z;
        covariance[3] += d.y * d.y;
        covariance[4] += d.y * d.z;
        covariance[5] += d.z * d.z;
    }
    float matrix[3][3] = {{covariance[0], covariance[1], covariance[2]},
                          {covariance[1], covariance[3], covariance[4]},
                          {covariance[2], covariance[4], covariance[5]}};
    Vec3 eigenvectors[3];
    for (int i = 0; i < 3; ++i) eigenvectors[i] = Vec3(i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f);
    for (int iteration = 0; iteration < 24; ++iteration) {
        int p = 0, q = 1;
        float largest = std::fabs(matrix[0][1]);
        if (std::fabs(matrix[0][2]) > largest) {
            largest = std::fabs(matrix[0][2]);
            p = 0;
            q = 2;
        }
        if (std::fabs(matrix[1][2]) > largest) {
            largest = std::fabs(matrix[1][2]);
            p = 1;
            q = 2;
        }
        if (largest < 1e-9f) break;
        const float app = matrix[p][p];
        const float aqq = matrix[q][q];
        const float apq = matrix[p][q];
        const float angle = 0.5f * std::atan2(2.0f * apq, aqq - app);
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        for (int k = 0; k < 3; ++k) {
            const float pk = matrix[p][k];
            const float qk = matrix[q][k];
            matrix[p][k] = c * pk - s * qk;
            matrix[q][k] = s * pk + c * qk;
        }
        for (int k = 0; k < 3; ++k) {
            const float kp = matrix[k][p];
            const float kq = matrix[k][q];
            matrix[k][p] = c * kp - s * kq;
            matrix[k][q] = s * kp + c * kq;
        }
        for (int k = 0; k < 3; ++k) {
            const Vec3 vp = eigenvectors[p];
            const Vec3 vq = eigenvectors[q];
            eigenvectors[p] = vp * c - vq * s;
            eigenvectors[q] = vp * s + vq * c;
        }
    }
    Vec3 axis_u = normalize(eigenvectors[0]);
    Vec3 axis_v = eigenvectors[1] - axis_u * dot(eigenvectors[1], axis_u);
    if (length(axis_v) < 1e-6f) return;
    axis_v = normalize(axis_v);
    const Vec3 axis_w = cross(axis_u, axis_v);
    Vec3 new_center(0.0f);
    for (const Vec3& point : points) new_center += point;
    new_center = new_center / static_cast<float>(points.size());
    float extent_u = 0.0f, extent_v = 0.0f, extent_w = 0.0f;
    for (const Vec3& point : points) {
        const Vec3 d = point - new_center;
        extent_u = std::max(extent_u, std::fabs(dot(d, axis_u)));
        extent_v = std::max(extent_v, std::fabs(dot(d, axis_v)));
        extent_w = std::max(extent_w, std::fabs(dot(d, axis_w)));
    }
    *center = new_center;
    axes->at(0) = axis_u;
    axes->at(1) = axis_v;
    axes->at(2) = axis_w;
    half_extents->at(0) = std::max(extent_u, 1e-4f);
    half_extents->at(1) = std::max(extent_v, 1e-4f);
    half_extents->at(2) = std::max(extent_w, 1e-4f);
}

ProxyPart makeProxy(const ConvexPart& part) {
    ProxyPart proxy;
    proxy.kind = part.kind;
    proxy.offset = part.offset;
    proxy.rotation = part.rotation;
    if (part.kind == ColliderShapeKind::Sphere) {
        proxy.radius = part.radius;
        return proxy;
    }
    if (part.kind == ColliderShapeKind::Box) {
        proxy.half = part.half;
        return proxy;
    }
    if (part.kind == ColliderShapeKind::Cylinder) {
        proxy.kind = ColliderShapeKind::Box;
        proxy.half = Vec3(std::max(1e-4f, part.radius), std::max(1e-4f, part.half_height),
                          std::max(1e-4f, part.radius));
        return proxy;
    }
    if (part.kind == ColliderShapeKind::ConvexHull && part.verts.size() >= 4) {
        Vec3 center;
        std::array<Vec3, 3> axes;
        std::array<float, 3> half_extents;
        extractPrincipalAxes(part.verts, &center, &axes, &half_extents);
        proxy.kind = ColliderShapeKind::Box;
        proxy.offset = center;
        const float trace = axes.at(0).x + axes.at(1).y + axes.at(2).z;
        proxy.rotation = Quat(0.0f, 0.0f, 0.0f, 1.0f);
        if (trace > 0.0f) {
            const float s = std::sqrt(trace + 1.0f) * 2.0f;
            proxy.rotation = normalizeQuat(
                Quat(0.25f * s, (axes.at(1).z - axes.at(2).y) / s, (axes.at(2).x - axes.at(0).z) / s,
                     (axes.at(0).y - axes.at(1).x) / s));
        } else if (axes.at(0).x > axes.at(1).y && axes.at(0).x > axes.at(2).z) {
            const float s = std::sqrt(1.0f + axes.at(0).x - axes.at(1).y - axes.at(2).z) * 2.0f;
            proxy.rotation = normalizeQuat(
                Quat((axes.at(1).z - axes.at(2).y) / s, 0.25f * s, (axes.at(0).y + axes.at(1).x) / s,
                     (axes.at(0).z + axes.at(2).x) / s));
        } else if (axes.at(1).y > axes.at(2).z) {
            const float s = std::sqrt(1.0f + axes.at(1).y - axes.at(0).x - axes.at(2).z) * 2.0f;
            proxy.rotation = normalizeQuat(
                Quat((axes.at(2).x - axes.at(0).z) / s, (axes.at(0).y + axes.at(1).x) / s, 0.25f * s,
                     (axes.at(1).z + axes.at(2).y) / s));
        } else {
            const float s = std::sqrt(1.0f + axes.at(2).z - axes.at(0).x - axes.at(1).y) * 2.0f;
            proxy.rotation = normalizeQuat(
                Quat((axes.at(0).y - axes.at(1).x) / s, (axes.at(2).x + axes.at(0).z) / s,
                     (axes.at(2).y + axes.at(1).z) / s, 0.25f * s));
        }
        proxy.half = Vec3(std::max(1e-3f, half_extents.at(0)), std::max(1e-3f, half_extents.at(1)),
                          std::max(1e-3f, half_extents.at(2)));
        return proxy;
    }
    const Aabb box = part.localBounds();
    const Vec3 center = (box.min + box.max) * 0.5f;
    const Vec3 half = (box.max - box.min) * 0.5f;
    proxy.kind = ColliderShapeKind::Box;
    proxy.half = Vec3(std::max(1e-3f, half.x), std::max(1e-3f, half.y), std::max(1e-3f, half.z));
    proxy.offset = center;
    proxy.rotation = Quat();
    return proxy;
}

struct BoxWorld {
    Vec3 center = Vec3(0.0f);
    Quat rotation;
    Vec3 half = Vec3(0.5f);
};

BoxWorld toWorldBox(const RigidBody& body, const ProxyPart& proxy) {
    BoxWorld box;
    box.center = body.position + body.rotation.rotate(proxy.offset);
    box.rotation = body.rotation * proxy.rotation;
    box.half = proxy.half;
    return box;
}

Vec3 sphereCenter(const RigidBody& body, const ProxyPart& proxy) {
    return body.position + body.rotation.rotate(proxy.offset);
}

void applyInvInertia(const RigidBody& body, const Vec3& v, Vec3* out) {
    if (!out) return;
    if (body.lock_rotation || body.motion != ActorMotionType::Dynamic) {
        *out = Vec3(0.0f);
        return;
    }
    const Vec3 local = quatConjugate(body.rotation).rotate(v);
    const Vec3 scaled(local.x * body.inv_inertia_local.x, local.y * body.inv_inertia_local.y,
                      local.z * body.inv_inertia_local.z);
    *out = body.rotation.rotate(scaled);
}

Vec3 velocityAt(const RigidBody& body, const Vec3& r) {
    return body.velocity + cross(body.angular_velocity, r);
}

void applyImpulseAtPoint(RigidBody& body, const Vec3& r, const Vec3& impulse) {
    if (body.motion != ActorMotionType::Dynamic) return;
    body.velocity += impulse * body.inv_mass;
    if (body.lock_rotation) return;
    const Vec3 delta_angular_momentum = cross(r, impulse);
    Vec3 delta_omega;
    applyInvInertia(body, delta_angular_momentum, &delta_omega);
    body.angular_velocity += delta_omega;
}

float effectiveMass(const RigidBody* a, const RigidBody* b, const Vec3& rA, const Vec3& rB, const Vec3& dir) {
    float k = 0.0f;
    if (a) {
        k += a->inv_mass;
        const Vec3 rxd = cross(rA, dir);
        Vec3 tmp;
        applyInvInertia(*a, rxd, &tmp);
        k += dot(rxd, tmp);
    }
    if (b) {
        k += b->inv_mass;
        const Vec3 rxd = cross(rB, dir);
        Vec3 tmp;
        applyInvInertia(*b, rxd, &tmp);
        k += dot(rxd, tmp);
    }
    return k;
}

void makeTangents(const Vec3& normal, Vec3* t0, Vec3* t1) {
    const Vec3 ref = (std::fabs(normal.y) > 0.9f) ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
    const Vec3 a = normalize(cross(normal, ref));
    *t0 = a;
    *t1 = normalize(cross(normal, a));
}

bool aabbOverlapMargin(const Aabb& a, const Aabb& b, float margin) {
    if (a.max.x + margin < b.min.x || b.max.x + margin < a.min.x) return false;
    if (a.max.y + margin < b.min.y || b.max.y + margin < a.min.y) return false;
    if (a.max.z + margin < b.min.z || b.max.z + margin < a.min.z) return false;
    return true;
}

// 点到盒的有符号穿入：返回 true 表示点在盒子外扩 margin 内；depth 为实际穿入深度（可在 [-margin, ...]），
// push_dir 为使点离开盒子的世界方向。
bool pointVsBox(const BoxWorld& box, const Vec3& point, float margin, float* out_depth, Vec3* out_push_dir) {
    const Vec3 local = quatConjugate(box.rotation).rotate(point - box.center);
    const float lx = std::fabs(local.x), ly = std::fabs(local.y), lz = std::fabs(local.z);
    const float px = box.half.x + margin - lx;
    const float py = box.half.y + margin - ly;
    const float pz = box.half.z + margin - lz;
    if (px <= 0.0f || py <= 0.0f || pz <= 0.0f) return false;
    int axis = 0;
    float best = px;
    if (py < best) {
        best = py;
        axis = 1;
    }
    if (pz < best) {
        best = pz;
        axis = 2;
    }
    Vec3 local_dir(0.0f, 0.0f, 0.0f);
    if (axis == 0) local_dir.x = (local.x >= 0.0f) ? 1.0f : -1.0f;
    else if (axis == 1) local_dir.y = (local.y >= 0.0f) ? 1.0f : -1.0f;
    else local_dir.z = (local.z >= 0.0f) ? 1.0f : -1.0f;
    if (out_depth) *out_depth = best - margin;
    if (out_push_dir) *out_push_dir = box.rotation.rotate(local_dir);
    return true;
}

struct PairContact {
    Vec3 point;
    Vec3 normal;
    float depth = 0.0f;
};

void appendPairContact(std::vector<PairContact>* list, const Vec3& point, const Vec3& normal, float depth) {
    if (!list) return;
    if (list->size() >= 8) return;
    for (const PairContact& existing : *list) {
        if (length(existing.point - point) < 0.03f && dot(existing.normal, normal) > 0.99f) return;
    }
    PairContact c;
    c.point = point;
    c.normal = normal;
    c.depth = depth;
    list->push_back(c);
}

// 两盒接触：OBB 面轴分离（SAT）求最小穿透轴与深度，再用顶点采样生成接触流形；法线方向为“推 B 离 A”。
void collideBoxBox(const RigidBody& bodyA, const ProxyPart& proxyA, const RigidBody& bodyB, const ProxyPart& proxyB,
                   std::vector<PairContact>* out) {
    const BoxWorld boxA = toWorldBox(bodyA, proxyA);
    const BoxWorld boxB = toWorldBox(bodyB, proxyB);
    const Vec3 axesA[3] = {boxA.rotation.rotate(Vec3(1.0f, 0.0f, 0.0f)), boxA.rotation.rotate(Vec3(0.0f, 1.0f, 0.0f)),
                           boxA.rotation.rotate(Vec3(0.0f, 0.0f, 1.0f))};
    const Vec3 axesB[3] = {boxB.rotation.rotate(Vec3(1.0f, 0.0f, 0.0f)), boxB.rotation.rotate(Vec3(0.0f, 1.0f, 0.0f)),
                           boxB.rotation.rotate(Vec3(0.0f, 0.0f, 1.0f))};
    const float halfA[3] = {boxA.half.x, boxA.half.y, boxA.half.z};
    const float halfB[3] = {boxB.half.x, boxB.half.y, boxB.half.z};
    const Vec3 delta = boxB.center - boxA.center;

    float min_overlap = 1e30f;
    Vec3 best_axis(0.0f, 1.0f, 0.0f);
    auto testAxis = [&](const Vec3& axis) {
        float ra = 0.0f;
        float rb = 0.0f;
        for (int i = 0; i < 3; ++i) {
            ra += std::fabs(dot(axis, axesA[i])) * halfA[i];
            rb += std::fabs(dot(axis, axesB[i])) * halfB[i];
        }
        const float dist = std::fabs(dot(delta, axis));
        const float overlap = ra + rb - dist;
        if (overlap < min_overlap) {
            min_overlap = overlap;
            best_axis = (dot(delta, axis) >= 0.0f) ? axis : -axis;
        }
    };
    for (int i = 0; i < 3; ++i) {
        testAxis(axesA[i]);
        testAxis(axesB[i]);
    }
    if (min_overlap < -kContactMargin) return;
    const Vec3 normal = normalize(best_axis);
    const float depth = min_overlap;

    auto collectBoxVertices = [&](const BoxWorld& source, const BoxWorld& target) {
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner(((i & 1) ? source.half.x : -source.half.x), ((i & 2) ? source.half.y : -source.half.y),
                              ((i & 4) ? source.half.z : -source.half.z));
            const Vec3 world = source.center + source.rotation.rotate(corner);
            float point_depth = 0.0f;
            Vec3 push(0.0f);
            if (!pointVsBox(target, world, kContactMargin, &point_depth, &push)) continue;
            appendPairContact(out, world, normal, depth);
        }
    };
    collectBoxVertices(boxA, boxB);
    collectBoxVertices(boxB, boxA);
    if (out->empty()) {
        appendPairContact(out, (boxA.center + boxB.center) * 0.5f, normal, depth);
    }
}

// 球-盒：法线方向为“推球离盒”。
void collideSphereBox(const RigidBody& sphereBody, const ProxyPart& sphere, const RigidBody& boxBody,
                      const ProxyPart& boxProxy, std::vector<PairContact>* out) {
    const Vec3 center = sphereCenter(sphereBody, sphere);
    const BoxWorld box = toWorldBox(boxBody, boxProxy);
    const Vec3 local = quatConjugate(box.rotation).rotate(center - box.center);
    Vec3 closest(clampf(local.x, -box.half.x, box.half.x), clampf(local.y, -box.half.y, box.half.y),
                 clampf(local.z, -box.half.z, box.half.z));
    Vec3 delta_local = local - closest;
    float dist = length(delta_local);
    float depth = 0.0f;
    Vec3 normal_local;
    Vec3 point_local = closest;
    if (dist > 1e-6f) {
        if (dist >= sphere.radius + kContactMargin) return;
        normal_local = delta_local / dist;
        depth = sphere.radius - dist;
    } else {
        // 球心在盒内：按最近面推出。
        const float dx = box.half.x - std::fabs(local.x);
        const float dy = box.half.y - std::fabs(local.y);
        const float dz = box.half.z - std::fabs(local.z);
        float best = dx;
        normal_local = Vec3(local.x >= 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f);
        if (dy < best) {
            best = dy;
            normal_local = Vec3(0.0f, local.y >= 0.0f ? 1.0f : -1.0f, 0.0f);
        }
        if (dz < best) {
            best = dz;
            normal_local = Vec3(0.0f, 0.0f, local.z >= 0.0f ? 1.0f : -1.0f);
        }
        if (best >= sphere.radius + kContactMargin) return;
        depth = sphere.radius + best;
        point_local = local - normal_local * best;
    }
    const Vec3 normal = box.rotation.rotate(normal_local);
    const Vec3 point = box.center + box.rotation.rotate(point_local);
    appendPairContact(out, point, normalize(normal), depth);
}

void collideSphereSphere(const RigidBody& bodyA, const ProxyPart& a, const RigidBody& bodyB, const ProxyPart& b,
                         std::vector<PairContact>* out) {
    const Vec3 ca = sphereCenter(bodyA, a);
    const Vec3 cb = sphereCenter(bodyB, b);
    const Vec3 delta = cb - ca;
    const float dist = length(delta);
    if (dist >= a.radius + b.radius + kContactMargin) return;
    const Vec3 normal = (dist > 1e-6f) ? (delta / dist) : Vec3(0.0f, 1.0f, 0.0f);
    const float depth = a.radius + b.radius - dist;
    const Vec3 point = ca + normal * (a.radius - depth * 0.5f);
    appendPairContact(out, point, normal, depth);
}

}  // namespace detail_physicsworld
using namespace detail_physicsworld;

PhysicsWorld::PhysicsWorld() = default;
PhysicsWorld::~PhysicsWorld() = default;

void PhysicsWorld::clear() {
    bodies_.clear();
    contacts_.clear();
    accumulator_ = 0.0f;
    last_substeps_ = 0;
    last_step_seconds_ = 0.0f;
}

void PhysicsWorld::setFixedStep(float seconds) {
    fixed_dt_ = (seconds > 1e-5f) ? seconds : (1.0f / 60.0f);
    step_fixed_dt_ = fixed_dt_;
}

void PhysicsWorld::setSolverIterations(int iterations) {
    solver_iterations_ = std::max(1, std::min(64, iterations));
}

void PhysicsWorld::setTerrain(std::function<float(float, float)> height, std::function<Vec3(float, float)> normal) {
    terrain_height_ = std::move(height);
    terrain_normal_ = std::move(normal);
}

int PhysicsWorld::addBody(const RigidBody& body) {
    bodies_.push_back(body);
    updateWorldBounds(bodies_.back());
    return static_cast<int>(bodies_.size()) - 1;
}

const RigidBody* PhysicsWorld::findBody(int actor_id) const {
    for (const RigidBody& body : bodies_) {
        if (body.actor_id == actor_id) return &body;
    }
    return nullptr;
}

RigidBody* PhysicsWorld::findBody(int actor_id) {
    for (RigidBody& body : bodies_) {
        if (body.actor_id == actor_id) return &body;
    }
    return nullptr;
}

void PhysicsWorld::wakeBody(int index) {
    if (index < 0 || index >= static_cast<int>(bodies_.size())) return;
    RigidBody& body = bodies_[static_cast<size_t>(index)];
    if (body.motion == ActorMotionType::Dynamic) {
        body.awake = true;
        body.sleep_time = 0.0f;
    }
}

bool PhysicsWorld::applyImpulse(int body_index, const Vec3& impulse) {
    if (body_index < 0 || body_index >= static_cast<int>(bodies_.size())) return false;
    RigidBody& body = bodies_[static_cast<size_t>(body_index)];
    if (body.motion != ActorMotionType::Dynamic || body.inv_mass <= 0.0f) return false;
    if (!std::isfinite(impulse.x) || !std::isfinite(impulse.y) || !std::isfinite(impulse.z)) return false;
    body.velocity += impulse * body.inv_mass;
    body.awake = true;
    body.sleep_time = 0.0f;
    return true;
}

bool PhysicsWorld::applyImpulseToActor(int actor_id, const Vec3& impulse) {
    for (int i = 0; i < static_cast<int>(bodies_.size()); ++i) {
        if (bodies_[static_cast<size_t>(i)].actor_id == actor_id) return applyImpulse(i, impulse);
    }
    return false;
}

void PhysicsWorld::updateWorldBounds(RigidBody& body) const {
    Aabb bounds;
    bounds.min = Vec3(1e30f);
    bounds.max = Vec3(-1e30f);
    for (const ConvexPart& part : body.parts) {
        const Aabb local = part.localBounds();
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                              ((i & 4) ? local.max.z : local.min.z));
            const Vec3 world = body.position + body.rotation.rotate(corner);
            bounds.grow(world);
        }
    }
    if (body.parts.empty()) {
        bounds.min = body.position;
        bounds.max = body.position;
    }
    body.world_bounds = bounds;
}

void PhysicsWorld::step(float frame_dt) {
    if (frame_dt <= 0.0f) {
        last_substeps_ = 0;
        last_step_seconds_ = 0.0f;
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    accumulator_ += frame_dt;
    if (accumulator_ > 0.25f) accumulator_ = 0.25f;
    int substeps = 0;
    while (accumulator_ + 1e-6f >= fixed_dt_ && substeps < 4) {
        stepFixed(fixed_dt_);
        accumulator_ -= fixed_dt_;
        if (accumulator_ < 0.0f) accumulator_ = 0.0f;
        ++substeps;
    }
    if (accumulator_ >= fixed_dt_ && substeps == 4) accumulator_ = 0.0f;
    last_substeps_ = substeps;
    const auto end = std::chrono::steady_clock::now();
    last_step_seconds_ = std::chrono::duration<float>(end - start).count();
}

void PhysicsWorld::stepFixed(float dt) {
    const size_t count = bodies_.size();
    std::vector<Vec3> start_velocity(count);
    std::vector<Vec3> start_angular(count);
    for (size_t i = 0; i < count; ++i) {
        RigidBody& body = bodies_[i];
        start_velocity[i] = body.velocity;
        start_angular[i] = body.angular_velocity;
        if (body.motion == ActorMotionType::Dynamic && body.awake) {
            body.velocity += gravity_ * dt;
        }
        updateWorldBounds(body);
    }
    generateContacts();
    solveContacts(dt);
    integrate(dt, start_velocity, start_angular);
    updateSleep(dt);
    for (size_t i = 0; i < count; ++i) updateWorldBounds(bodies_[i]);
}

void PhysicsWorld::generateContacts() {
    contacts_.clear();
    const int count = static_cast<int>(bodies_.size());

    // 地形接触
    if (terrain_height_ && terrain_normal_) {
        for (int i = 0; i < count; ++i) {
            const RigidBody& body = bodies_[static_cast<size_t>(i)];
            if (body.motion == ActorMotionType::Static) continue;
            if (body.motion == ActorMotionType::Dynamic && !body.awake) continue;
            if (body.motion == ActorMotionType::Kinematic) continue;
            for (const ConvexPart& part : body.parts) {
                if (part.trigger) continue;
                struct TerrainCandidate {
                    Vec3 point;
                    Vec3 normal;
                    float depth;
                    float friction_static;
                    float friction_dynamic;
                    float restitution;
                };
                std::vector<TerrainCandidate> candidates;
                auto samplePoint = [&](const Vec3& world_point) {
                    const float h = terrain_height_(world_point.x, world_point.z);
                    if (world_point.y >= h + kContactMargin) return;
                    Vec3 normal = terrain_normal_(world_point.x, world_point.z);
                    if (length(normal) < 1e-4f) normal = Vec3(0.0f, 1.0f, 0.0f);
                    normal = normalize(normal);
                    TerrainCandidate candidate;
                    candidate.point = Vec3(world_point.x, h, world_point.z);
                    candidate.normal = normal;
                    candidate.depth = h - world_point.y;
                    candidate.friction_static = std::sqrt(std::max(0.0f, part.friction_static) * kTerrainFrictionStatic);
                    candidate.friction_dynamic = std::sqrt(std::max(0.0f, part.friction_dynamic) * kTerrainFrictionDynamic);
                    candidate.restitution = std::max(part.restitution, kTerrainRestitution);
                    candidates.push_back(candidate);
                };
                if (part.kind == ColliderShapeKind::Sphere) {
                    const Vec3 center = body.position + body.rotation.rotate(part.offset);
                    samplePoint(Vec3(center.x, center.y - part.radius, center.z));
                } else {
                    std::vector<Vec3> verts;
                    part.featureVertices(&verts);
                    for (const Vec3& v : verts) samplePoint(body.position + body.rotation.rotate(v));
                }
                std::sort(candidates.begin(), candidates.end(),
                          [](const TerrainCandidate& a, const TerrainCandidate& b) { return a.depth > b.depth; });
                if (candidates.size() > 8) candidates.resize(8);
                for (const TerrainCandidate& candidate : candidates) {
                    Contact contact;
                    contact.body_a = -1;
                    contact.body_b = i;
                    contact.point = candidate.point;
                    contact.normal = candidate.normal;
                    contact.depth = candidate.depth;
                    contact.friction_static = candidate.friction_static;
                    contact.friction_dynamic = candidate.friction_dynamic;
                    contact.restitution = candidate.restitution;
                    makeTangents(contact.normal, &contact.tangent0, &contact.tangent1);
                    contacts_.push_back(contact);
                }
            }
        }
    }

    // 物体对（宽相 AABB 过滤 + 窄相代理接触）
    for (int i = 0; i < count; ++i) {
        RigidBody& bodyA = bodies_[static_cast<size_t>(i)];
        for (int j = i + 1; j < count; ++j) {
            RigidBody& bodyB = bodies_[static_cast<size_t>(j)];
            const bool activeA = (bodyA.motion == ActorMotionType::Dynamic && bodyA.awake) ||
                                 bodyA.motion == ActorMotionType::Kinematic;
            const bool activeB = (bodyB.motion == ActorMotionType::Dynamic && bodyB.awake) ||
                                 bodyB.motion == ActorMotionType::Kinematic;
            if (!activeA && !activeB) continue;
            if (bodyA.motion == ActorMotionType::Kinematic && bodyB.motion == ActorMotionType::Kinematic) continue;
            if (bodyA.motion == ActorMotionType::Static && bodyB.motion == ActorMotionType::Static) continue;
            if (!aabbOverlapMargin(bodyA.world_bounds, bodyB.world_bounds, kBroadMargin)) continue;
            for (const ConvexPart& partA : bodyA.parts) {
                if (partA.trigger) continue;
                for (const ConvexPart& partB : bodyB.parts) {
                    if (partB.trigger) continue;
                    const ProxyPart proxyA = makeProxy(partA);
                    const ProxyPart proxyB = makeProxy(partB);
                    std::vector<PairContact> pair_contacts;
                    int contact_body_a = i;
                    int contact_body_b = j;
                    if (proxyA.kind == ColliderShapeKind::Sphere && proxyB.kind == ColliderShapeKind::Sphere) {
                        collideSphereSphere(bodyA, proxyA, bodyB, proxyB, &pair_contacts);
                    } else if (proxyA.kind == ColliderShapeKind::Sphere) {
                        collideSphereBox(bodyA, proxyA, bodyB, proxyB, &pair_contacts);
                        contact_body_a = j;
                        contact_body_b = i;
                    } else if (proxyB.kind == ColliderShapeKind::Sphere) {
                        collideSphereBox(bodyB, proxyB, bodyA, proxyA, &pair_contacts);
                        contact_body_a = i;
                        contact_body_b = j;
                    } else {
                        collideBoxBox(bodyA, proxyA, bodyB, proxyB, &pair_contacts);
                    }
                    if (pair_contacts.empty()) continue;
                    const float friction_static =
                        std::sqrt(std::max(0.0f, partA.friction_static) * std::max(0.0f, partB.friction_static));
                    const float friction_dynamic =
                        std::sqrt(std::max(0.0f, partA.friction_dynamic) * std::max(0.0f, partB.friction_dynamic));
                    const float restitution = std::max(partA.restitution, partB.restitution);
                    for (const PairContact& pc : pair_contacts) {
                        Contact contact;
                        contact.body_a = contact_body_a;
                        contact.body_b = contact_body_b;
                        contact.point = pc.point;
                        contact.normal = pc.normal;
                        contact.depth = pc.depth;
                        contact.friction_static = friction_static;
                        contact.friction_dynamic = friction_dynamic;
                        contact.restitution = restitution;
                        makeTangents(contact.normal, &contact.tangent0, &contact.tangent1);
                        contacts_.push_back(contact);
                    }
                }
            }
        }
    }
}

void PhysicsWorld::solveContacts(float dt) {
    if (contacts_.empty()) return;

    // 唤醒：处于接触中的休眠刚体被活动物体唤醒。
    for (Contact& contact : contacts_) {
        RigidBody* a = (contact.body_a >= 0) ? &bodies_[static_cast<size_t>(contact.body_a)] : nullptr;
        RigidBody* b = (contact.body_b >= 0) ? &bodies_[static_cast<size_t>(contact.body_b)] : nullptr;
        auto active = [](const RigidBody* body) {
            if (!body) return false;
            return (body->motion == ActorMotionType::Dynamic && body->awake) ||
                   body->motion == ActorMotionType::Kinematic;
        };
        if (a && b) {
            if (a->motion == ActorMotionType::Dynamic && !a->awake && active(b)) {
                a->awake = true;
                a->sleep_time = 0.0f;
            }
            if (b->motion == ActorMotionType::Dynamic && !b->awake && active(a)) {
                b->awake = true;
                b->sleep_time = 0.0f;
            }
        }
    }

    // 初始相对速度（恢复系数目标速度）
    for (Contact& contact : contacts_) {
        const RigidBody* a = (contact.body_a >= 0) ? &bodies_[static_cast<size_t>(contact.body_a)] : nullptr;
        const RigidBody* b = (contact.body_b >= 0) ? &bodies_[static_cast<size_t>(contact.body_b)] : nullptr;
        const Vec3 rA = a ? (contact.point - a->position) : Vec3(0.0f);
        const Vec3 rB = b ? (contact.point - b->position) : Vec3(0.0f);
        const Vec3 vA = a ? velocityAt(*a, rA) : Vec3(0.0f);
        const Vec3 vB = b ? velocityAt(*b, rB) : Vec3(0.0f);
        const float vn = dot(vB - vA, contact.normal);
        contact.restitution_target = (vn < -kRestitutionThreshold) ? (-contact.restitution * vn) : 0.0f;
        contact.acc_normal = 0.0f;
        contact.acc_tangent0 = 0.0f;
        contact.acc_tangent1 = 0.0f;
    }

    for (int iteration = 0; iteration < solver_iterations_; ++iteration) {
        for (Contact& contact : contacts_) {
            RigidBody* a = (contact.body_a >= 0) ? &bodies_[static_cast<size_t>(contact.body_a)] : nullptr;
            RigidBody* b = (contact.body_b >= 0) ? &bodies_[static_cast<size_t>(contact.body_b)] : nullptr;
            if (!a && !b) continue;
            const Vec3 rA = a ? (contact.point - a->position) : Vec3(0.0f);
            const Vec3 rB = b ? (contact.point - b->position) : Vec3(0.0f);

            // 法向约束
            {
                const Vec3 vA = a ? velocityAt(*a, rA) : Vec3(0.0f);
                const Vec3 vB = b ? velocityAt(*b, rB) : Vec3(0.0f);
                const float vn = dot(vB - vA, contact.normal);
                const float k = effectiveMass(a, b, rA, rB, contact.normal);
                if (k > 1e-12f) {
                    // 不把穿透量注入速度（避免弹性碰撞能量虚增），穿透由下方位置修正消除。
                    const float delta = -(vn - contact.restitution_target) / k;
                    const float accumulated = std::max(0.0f, contact.acc_normal + delta);
                    const float applied = accumulated - contact.acc_normal;
                    contact.acc_normal = accumulated;
                    if (applied != 0.0f) {
                        if (b) applyImpulseAtPoint(*b, rB, contact.normal * applied);
                        if (a) applyImpulseAtPoint(*a, rA, contact.normal * (-applied));
                    }
                }
            }

            // 切向摩擦约束（两个正交切向轴）
            {
                const Vec3 vA = a ? velocityAt(*a, rA) : Vec3(0.0f);
                const Vec3 vB = b ? velocityAt(*b, rB) : Vec3(0.0f);
                const Vec3 v_rel = vB - vA;
                const Vec3 axes[2] = {contact.tangent0, contact.tangent1};
                float* accum_ptr[2] = {&contact.acc_tangent0, &contact.acc_tangent1};
                for (int axis = 0; axis < 2; ++axis) {
                    const Vec3 d = axes[axis];
                    const float vt = dot(v_rel, d);
                    const float k = effectiveMass(a, b, rA, rB, d);
                    if (k <= 1e-12f) continue;
                    const float mu = (std::fabs(vt) < 0.05f) ? contact.friction_static : contact.friction_dynamic;
                    const float limit = mu * contact.acc_normal;
                    const float delta = -vt / k;
                    const float accumulated = std::max(-limit, std::min(limit, *accum_ptr[axis] + delta));
                    const float applied = accumulated - *accum_ptr[axis];
                    *accum_ptr[axis] = accumulated;
                    if (applied != 0.0f) {
                        if (b) applyImpulseAtPoint(*b, rB, d * applied);
                        if (a) applyImpulseAtPoint(*a, rA, d * (-applied));
                    }
                }
            }
        }
    }

    // 位置修正：直接修正穿透（不注入速度能量），每个接触只修正一次。
    for (Contact& contact : contacts_) {
        if (contact.depth <= kSlop) continue;
        const float amount = (contact.depth - kSlop) * kPositionCorrection;
        float inv_sum = 0.0f;
        RigidBody* a = (contact.body_a >= 0) ? &bodies_[static_cast<size_t>(contact.body_a)] : nullptr;
        RigidBody* b = (contact.body_b >= 0) ? &bodies_[static_cast<size_t>(contact.body_b)] : nullptr;
        if (a) inv_sum += a->inv_mass;
        if (b) inv_sum += b->inv_mass;
        if (inv_sum <= 1e-12f) continue;
        if (b) b->position += contact.normal * (amount * b->inv_mass / inv_sum);
        if (a) a->position -= contact.normal * (amount * a->inv_mass / inv_sum);
        contact.depth = kSlop;
    }
}

void PhysicsWorld::integrate(float dt, const std::vector<Vec3>& start_velocity, const std::vector<Vec3>& start_angular) {
    for (size_t i = 0; i < bodies_.size(); ++i) {
        RigidBody& body = bodies_[i];
        if (body.motion != ActorMotionType::Dynamic || !body.awake) continue;
        if (solver_iterations_ > 0) {
            // damping 在速度求解后施加
            if (body.linear_damping > 0.0f) body.velocity *= std::max(0.0f, 1.0f - body.linear_damping * dt);
            if (body.angular_damping > 0.0f) body.angular_velocity *= std::max(0.0f, 1.0f - body.angular_damping * dt);
        }
        if (body.lock_rotation) body.angular_velocity = Vec3(0.0f);
        const Vec3 v_start = start_velocity[i];
        const Vec3 w_start = body.lock_rotation ? Vec3(0.0f) : start_angular[i];
        body.position += (v_start + body.velocity) * (0.5f * dt);
        if (!body.lock_rotation) {
            const Vec3 w_avg = (w_start + body.angular_velocity) * 0.5f;
            Quat spin(0.0f, w_avg.x, w_avg.y, w_avg.z);
            const Quat dq = spin * body.rotation;
            body.rotation = normalizeQuat(body.rotation + dq * (0.5f * dt));
        }
    }
}

void PhysicsWorld::updateSleep(float dt) {
    for (RigidBody& body : bodies_) {
        if (body.motion != ActorMotionType::Dynamic) continue;
        if (!body.awake) continue;
        const float linear_sq = dot(body.velocity, body.velocity);
        const float angular_sq = dot(body.angular_velocity, body.angular_velocity);
        if (linear_sq < kSleepLinear * kSleepLinear && angular_sq < kSleepAngular * kSleepAngular) {
            body.sleep_time += dt;
            if (body.sleep_time >= kSleepTime) {
                body.awake = false;
                body.velocity = Vec3(0.0f);
                body.angular_velocity = Vec3(0.0f);
                body.sleep_time = 0.0f;
            }
        } else {
            body.sleep_time = 0.0f;
        }
    }
}

}  // namespace core
}  // namespace cec
