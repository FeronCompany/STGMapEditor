#include "editor/ObjectEditCommands.h"

#include <algorithm>
#include <memory>

#include "editor/EditorParamContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "panels/EditorSectionShared.h"
#include "scene/Actor.h"
#include "scene/ColliderComponent.h"
#include "scene/Component.h"

namespace cec {
namespace editor {

bool ObjectEditCommands::renameActor(core::Actor& actor, const std::string& name) {
    const std::string trimmed = trimName(name);
    if (trimmed.empty()) {
        ctx_.status.setStatus(tr(Str::StatusNameEmpty));
        return false;
    }
    if (ctx_.document.world_.isNameTaken(trimmed, actor.id(), -1)) {
        ctx_.status.setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
        return false;
    }
    if (trimmed == actor.name()) return true;
    ctx_.history.pushUndo(Str::UndoRenameObject);
    actor.setName(trimmed);
    ctx_.status.setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
    return true;
}

void ObjectEditCommands::setPosition(core::Actor& actor, const core::Vec3& user_position) {
    actor.setPosition(core::axisVectorToInternal(ctx_.document.axisMode(), user_position));
}

void ObjectEditCommands::setRotation(core::Actor& actor, const core::Vec3d& user_degrees) {
    actor.setRotationDegrees(core::axisRotationToInternalDegrees(ctx_.document.axisMode(), user_degrees));
}

void ObjectEditCommands::setScale(core::Actor& actor, const core::Vec3& user_scale) {
    actor.setScale(core::axisScaleToInternal(ctx_.document.axisMode(), user_scale));
}

void ObjectEditCommands::setActorGroup(core::Actor& actor, int group_id) {
    if (actor.groupId() == group_id) return;
    if (group_id != 0 && !ctx_.document.world_.findGroup(group_id)) return;
    ctx_.history.pushUndo(Str::UndoGroupChange);
    actor.setGroupId(group_id);
}

void ObjectEditCommands::setPhysicsEnabled(core::Actor& actor, bool enabled) {
    if (enabled && !actor.getComponent<core::ColliderComponent>()) return;
    actor.physics().enabled = enabled;
}

void ObjectEditCommands::setPhysicsMotion(core::Actor& actor, int motion) {
    actor.physics().motion = static_cast<core::ActorMotionType>(motion);
}

void ObjectEditCommands::setPhysicsManualMass(core::Actor& actor, bool manual) {
    actor.physics().manual_mass = manual;
}

void ObjectEditCommands::setPhysicsMass(core::Actor& actor, float mass) {
    if (!actor.physics().manual_mass) actor.physics().manual_mass = true;
    actor.physics().mass = mass;
    float volume = 0.0f;
    for (const std::shared_ptr<core::Component>& component : actor.components()) {
        core::ColliderComponent* collider =
            component ? dynamic_cast<core::ColliderComponent*>(component.get()) : nullptr;
        if (!collider || collider->trigger()) continue;
        const core::ColliderShape& shape = collider->ensureShape(actor.scale());
        for (const core::ConvexPart& part : shape.parts) volume += part.volume();
    }
    if (volume <= 1e-9f) return;
    const float density = mass / volume;
    for (const std::shared_ptr<core::Component>& component : actor.components()) {
        core::ColliderComponent* collider =
            component ? dynamic_cast<core::ColliderComponent*>(component.get()) : nullptr;
        if (collider && !collider->trigger()) collider->setDensity(density);
    }
}

void ObjectEditCommands::setPhysicsLinearDamping(core::Actor& actor, float value) {
    actor.physics().linear_damping = value;
}

void ObjectEditCommands::setPhysicsAngularDamping(core::Actor& actor, float value) {
    actor.physics().angular_damping = value;
}

void ObjectEditCommands::setPhysicsLockRotation(core::Actor& actor, bool locked) {
    actor.physics().lock_rotation = locked;
}

void ObjectEditCommands::setPhysicsInitialVelocity(core::Actor& actor, const core::Vec3& user_velocity) {
    actor.physics().initial_velocity = core::axisVectorToInternal(ctx_.document.axisMode(), user_velocity);
}

void ObjectEditCommands::setPhysicsInitialAngularVelocity(core::Actor& actor, const core::Vec3& user_angular_velocity) {
    actor.physics().initial_angular_velocity =
        core::axisVectorToInternal(ctx_.document.axisMode(), user_angular_velocity);
}

float ObjectEditCommands::computeAutoMass(const core::Actor& actor) const {
    float total = 0.0f;
    for (const std::shared_ptr<core::Component>& component : actor.components()) {
        core::ColliderComponent* collider =
            component ? dynamic_cast<core::ColliderComponent*>(component.get()) : nullptr;
        if (!collider || collider->trigger()) continue;
        const core::ColliderShape& shape = collider->ensureShape(actor.scale());
        const float density = std::max(0.0f, collider->density());
        for (const core::ConvexPart& part : shape.parts) total += part.volume() * density;
    }
    return total;
}

}  // namespace editor
}  // namespace cec
