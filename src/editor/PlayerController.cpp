#include "editor/PlayerController.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "platform/Window.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/World.h"

namespace cec {
namespace editor {

namespace detail_player_controller {
constexpr float kMouseSensitivity = 0.0024f;
constexpr float kPitchLimit = 1.45f;
constexpr float kWalkSpeed = 4.0f;
constexpr float kSprintSpeed = 7.0f;
}  // namespace detail_player_controller
using namespace detail_player_controller;

void PlayerController::reset() {
    actor_id_ = 0;
    yaw_ = 0.0f;
    pitch_ = 0.0f;
}

bool PlayerController::update(core::World& world, const core::InputState& input, float dt,
                              const core::PlayerKeyBindings& bindings) {
    core::Actor* actor = actor_id_ != 0 ? world.findActor(actor_id_) : nullptr;
    core::CameraComponent* camera = actor ? actor->getComponent<core::CameraComponent>() : nullptr;
    if (!actor || !camera) {
        core::Actor* fallback = nullptr;
        actor = nullptr;
        for (const std::shared_ptr<core::Actor>& candidate : world.actors()) {
            if (!candidate || !candidate->getComponent<core::CameraComponent>()) continue;
            if (dynamic_cast<core::PlayerActor*>(candidate.get())) {
                actor = candidate.get();
                break;
            }
            if (!fallback) fallback = candidate.get();
        }
        if (!actor) actor = fallback;
        actor_id_ = actor ? actor->id() : 0;
        camera = actor ? actor->getComponent<core::CameraComponent>() : nullptr;
        if (!actor || !camera) {
            return false;
        }
        yaw_ = actor->rotation().y;
        pitch_ = camera->localRotation().x;
    }

    yaw_ -= static_cast<float>(input.mouse.delta_x) * kMouseSensitivity;
    pitch_ += static_cast<float>(input.mouse.delta_y) * kMouseSensitivity;
    pitch_ = std::clamp(pitch_, -kPitchLimit, kPitchLimit);
    if (yaw_ > core::kPi) {
        yaw_ -= 2.0f * core::kPi;
    } else if (yaw_ < -core::kPi) {
        yaw_ += 2.0f * core::kPi;
    }
    actor->setRotation(core::Vec3(0.0f, yaw_, 0.0f));
    camera->setLocalRotation(core::Vec3(pitch_, 0.0f, 0.0f));

    const core::Vec3 forward(std::sin(yaw_), 0.0f, std::cos(yaw_));
    const core::Vec3 right = core::cross(forward, core::Vec3(0.0f, 1.0f, 0.0f));
    core::Vec3 move(0.0f);
    if (bindings.held(core::PlayerAction::Forward, input)) move += forward;
    if (bindings.held(core::PlayerAction::Backward, input)) move -= forward;
    if (bindings.held(core::PlayerAction::Right, input)) move += right;
    if (bindings.held(core::PlayerAction::Left, input)) move -= right;
    if (dt > 0.0f && core::length(move) > 1e-6f) {
        move = core::normalize(move);
        const float speed = bindings.held(core::PlayerAction::Sprint, input) ? kSprintSpeed : kWalkSpeed;
        actor->setPosition(actor->position() + move * (speed * dt));
    }
    return true;
}

}  // namespace editor
}  // namespace cec
