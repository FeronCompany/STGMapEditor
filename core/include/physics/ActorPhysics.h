#pragma once

#include "Export.h"
#include "math/Math.h"
#include "physics/PhysicsTypes.h"

namespace cec {
namespace core {

// Actor 级物理参数集合：物理开关与刚体级参数集中存放，随 Actor 克隆与场景存档。
struct CEC_CORE_API ActorPhysics {
    bool enabled = false;                              // 是否进入物理世界（需至少一个碰撞体）
    ActorMotionType motion = ActorMotionType::Static;  // 运动类型：静态/动态/运动学
    bool manual_mass = false;                          // false 由碰撞体密度×体积合成质量，true 使用 mass
    float mass = 0.0f;                                 // 手动质量（kg）
    float linear_damping = 0.0f;                       // 线性阻尼
    float angular_damping = 0.05f;                     // 角阻尼
    bool lock_rotation = false;                        // 锁定旋转
    Vec3 initial_velocity = Vec3(0.0f);                // 会话开始时的初始线速度
    Vec3 initial_angular_velocity = Vec3(0.0f);        // 会话开始时的初始角速度
};

}  // namespace core
}  // namespace cec
