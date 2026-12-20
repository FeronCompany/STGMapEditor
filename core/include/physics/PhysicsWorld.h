#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "physics/ColliderShape.h"
#include "physics/PhysicsTypes.h"

namespace cec {
namespace core {

// 单个刚体：由场景中启用物理的 Actor 同步而来，形状位于 Actor 局部空间。
struct CEC_CORE_API RigidBody {
    int actor_id = 0;
    ActorMotionType motion = ActorMotionType::Static;
    std::vector<ConvexPart> parts;
    Vec3 position = Vec3(0.0f);
    Quat rotation;
    Vec3 velocity = Vec3(0.0f);
    Vec3 angular_velocity = Vec3(0.0f);
    float mass = 0.0f;
    float inv_mass = 0.0f;
    Vec3 inv_inertia_local = Vec3(0.0f);
    bool lock_rotation = false;
    float linear_damping = 0.0f;
    float angular_damping = 0.05f;
    bool awake = false;
    float sleep_time = 0.0f;
    Aabb world_bounds;
    // 上一次回写/同步的 Actor 变换，用于识别外部移动（编辑器/移动指令）。
    Vec3 last_actor_position = Vec3(0.0f);
    Vec3 last_actor_rotation = Vec3(0.0f);

    bool isDynamic() const { return motion == ActorMotionType::Dynamic; }
    bool isStatic() const { return motion == ActorMotionType::Static; }
};

// 接触点：normal 为“把 B 推离 A”的方向；A 为 -1 表示地形（无限质量）。
struct CEC_CORE_API Contact {
    int body_a = -1;
    int body_b = -1;
    Vec3 point = Vec3(0.0f);
    Vec3 normal = Vec3(0.0f, 1.0f, 0.0f);
    Vec3 tangent0 = Vec3(1.0f, 0.0f, 0.0f);
    Vec3 tangent1 = Vec3(0.0f, 0.0f, 1.0f);
    float depth = 0.0f;
    float friction_static = 0.6f;
    float friction_dynamic = 0.5f;
    float restitution = 0.1f;
    float restitution_target = 0.0f;
    float acc_normal = 0.0f;
    float acc_tangent0 = 0.0f;
    float acc_tangent1 = 0.0f;
};

// 轻量物理世界：固定步长累积器 + 顺序冲量求解，不依赖场景与渲染。
class CEC_CORE_API PhysicsWorld {
public:
    PhysicsWorld();
    ~PhysicsWorld();

    void clear();
    void setGravity(const Vec3& gravity) { gravity_ = gravity; }
    Vec3 gravity() const { return gravity_; }
    void setFixedStep(float seconds);
    float fixedStep() const { return fixed_dt_; }
    void setSolverIterations(int iterations);
    int solverIterations() const { return solver_iterations_; }
    // 地形采样回调（未设置时不生成地形接触）。
    void setTerrain(std::function<float(float, float)> height, std::function<Vec3(float, float)> normal);
    void resetAccumulator() { accumulator_ = 0.0f; }

    int addBody(const RigidBody& body);
    int bodyCount() const { return static_cast<int>(bodies_.size()); }
    const RigidBody& body(int index) const { return bodies_[static_cast<size_t>(index)]; }
    RigidBody& body(int index) { return bodies_[static_cast<size_t>(index)]; }
    const RigidBody* findBody(int actor_id) const;
    RigidBody* findBody(int actor_id);
    const std::vector<RigidBody>& bodies() const { return bodies_; }
    const std::vector<Contact>& contacts() const { return contacts_; }
    int contactCount() const { return static_cast<int>(contacts_.size()); }

    // 以帧间隔推进固定步长子步（最多 4 个子步，超出丢弃）。
    void step(float frame_dt);
    // 直接推进一个固定步长（测试与确定性回放使用）。
    void stepOnce() { stepFixed(step_fixed_dt_); }

    float lastStepSeconds() const { return last_step_seconds_; }
    int lastSubsteps() const { return last_substeps_; }

    // 唤醒刚体（外部施加冲量/修改前调用）。
    void wakeBody(int index);
    // 对指定刚体施加冲量（N·s，内部规范坐标）：动态刚体速度增量 = impulse / mass，并唤醒刚体。
    bool applyImpulse(int body_index, const Vec3& impulse);
    // 按 Actor ID 对对应动态刚体施加冲量。
    bool applyImpulseToActor(int actor_id, const Vec3& impulse);

private:
    void stepFixed(float dt);
    void generateContacts();
    void solveContacts(float dt);
    void integrate(float dt, const std::vector<Vec3>& start_velocity, const std::vector<Vec3>& start_angular);
    void updateSleep(float dt);
    void updateWorldBounds(RigidBody& body) const;

    std::vector<RigidBody> bodies_;
    std::vector<Contact> contacts_;
    Vec3 gravity_ = Vec3(0.0f, -9.81f, 0.0f);
    float fixed_dt_ = 1.0f / 60.0f;
    float step_fixed_dt_ = 1.0f / 60.0f;
    float accumulator_ = 0.0f;
    int solver_iterations_ = 20;
    int last_substeps_ = 0;
    float last_step_seconds_ = 0.0f;
    std::function<float(float, float)> terrain_height_;
    std::function<Vec3(float, float)> terrain_normal_;
};

}  // namespace core
}  // namespace cec
