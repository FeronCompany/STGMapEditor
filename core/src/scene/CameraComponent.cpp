#include "scene/CameraComponent.h"

#include <algorithm>
#include <cmath>

#include "render/Camera.h"
#include "scene/Actor.h"

namespace cec {
namespace core {

CameraComponent::CameraComponent() = default;
CameraComponent::~CameraComponent() = default;

const char* CameraComponent::typeKey() const { return "camera"; }

std::shared_ptr<Component> CameraComponent::clone() const {
    auto copy = std::make_shared<CameraComponent>();
    copyBaseInto(*copy);
    copy->fov_degrees_ = fov_degrees_;
    copy->near_plane_ = near_plane_;
    copy->far_plane_ = far_plane_;
    return copy;
}

void CameraComponent::setFovDegrees(float degrees) { fov_degrees_ = std::clamp(degrees, 10.0f, 170.0f); }

void CameraComponent::setNearPlane(float distance) {
    near_plane_ = std::max(0.001f, distance);
    if (far_plane_ < near_plane_ + 0.1f) far_plane_ = near_plane_ + 0.1f;
}

void CameraComponent::setFarPlane(float distance) { far_plane_ = std::max(near_plane_ + 0.1f, distance); }

Vec3 CameraComponent::worldPosition(const Actor& actor) const {
    return worldTransformMatrix(actor).transformPoint(Vec3(0.0f));
}

Vec3 CameraComponent::worldForward(const Actor& actor) const {
    const Vec3 direction = worldTransformMatrix(actor).transformVector(Vec3(0.0f, 0.0f, 1.0f));
    const float len = length(direction);
    if (len <= 1e-6f) return Vec3(0.0f, 0.0f, 1.0f);
    return direction * (1.0f / len);
}

Vec3 CameraComponent::worldUp(const Actor& actor) const {
    const Vec3 direction = worldTransformMatrix(actor).transformVector(Vec3(0.0f, 1.0f, 0.0f));
    const float len = length(direction);
    if (len <= 1e-6f) return Vec3(0.0f, 1.0f, 0.0f);
    return direction * (1.0f / len);
}

Mat4 CameraComponent::viewMatrix(const Actor& actor) const {
    const Vec3 eye = worldPosition(actor);
    return Mat4::lookAt(eye, eye + worldForward(actor), worldUp(actor));
}

Mat4 CameraComponent::projectionMatrix(float aspect) const {
    return Mat4::perspective(fov_degrees_ * kDegToRad, aspect > 0.0f ? aspect : 1.0f, near_plane_, far_plane_);
}

void CameraComponent::applyTo(OrbitCamera& camera, const Actor& actor) const {
    const Vec3 eye = worldPosition(actor);
    const Vec3 forward = worldForward(actor);
    const float forward_y = std::clamp(forward.y, -1.0f, 1.0f);
    camera.fov_y_deg = fov_degrees_;
    camera.near_plane = near_plane_;
    camera.far_plane = far_plane_;
    camera.distance = 10.0f;
    camera.yaw = std::atan2(forward.x, forward.z) + kPi;
    camera.pitch = std::asin(-forward_y);
    camera.target = eye + forward * camera.distance;
}

}  // namespace core
}  // namespace cec
