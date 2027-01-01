#pragma once

#include <string>

#include "math/Math.h"

namespace cec {
namespace core {
class Actor;
}
namespace editor {

struct EditorParamContext;

// 对象编辑命令：校验并应用对象参数修改，供参数视图转发操作。
class ObjectEditCommands {
public:
    explicit ObjectEditCommands(EditorParamContext& ctx) : ctx_(ctx) {}

    bool renameActor(core::Actor& actor, const std::string& name);
    void setPosition(core::Actor& actor, const core::Vec3& user_position);
    void setRotation(core::Actor& actor, const core::Vec3d& user_degrees);
    void setScale(core::Actor& actor, const core::Vec3& user_scale);
    void setActorGroup(core::Actor& actor, int group_id);
    void setPhysicsEnabled(core::Actor& actor, bool enabled);
    void setPhysicsMotion(core::Actor& actor, int motion);
    void setPhysicsManualMass(core::Actor& actor, bool manual);
    void setPhysicsMass(core::Actor& actor, float mass);
    void setPhysicsLinearDamping(core::Actor& actor, float value);
    void setPhysicsAngularDamping(core::Actor& actor, float value);
    void setPhysicsLockRotation(core::Actor& actor, bool locked);
    void setPhysicsInitialVelocity(core::Actor& actor, const core::Vec3& user_velocity);
    void setPhysicsInitialAngularVelocity(core::Actor& actor, const core::Vec3& user_angular_velocity);
    float computeAutoMass(const core::Actor& actor) const;

private:
    EditorParamContext& ctx_;
};

}  // namespace editor
}  // namespace cec
