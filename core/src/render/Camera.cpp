#include "render/Camera.h"

#include <algorithm>
#include <cmath>

namespace cec {
namespace core {

void Camera::setViewport(int width, int height) {
    viewport_width = (width > 0) ? width : 1;
    viewport_height = (height > 0) ? height : 1;
}

void Camera::setAspect(float aspect) {
    if (aspect <= 0.0f) return;
    viewport_width = static_cast<int>(aspect * 1000.0f);
    viewport_height = 1000;
}

Mat4 Camera::projection() const {
    const float aspect = static_cast<float>(viewport_width) / static_cast<float>(viewport_height);
    return Mat4::perspective(fov_y_deg * kDegToRad, aspect, near_plane, far_plane);
}

Vec3 OrbitCamera::position() const {
    float cp = std::cos(pitch);
    Vec3 offset(std::sin(yaw) * cp, std::sin(pitch), std::cos(yaw) * cp);
    return target + offset * distance;
}

Mat4 OrbitCamera::view() const {
    return Mat4::lookAt(position(), target, Vec3(0.0f, 1.0f, 0.0f));
}

Vec3 OrbitCamera::forward() const {
    const Vec3 direction = target - position();
    const float direction_length = length(direction);
    if (direction_length <= 1e-6f) return Vec3(0.0f, 0.0f, -1.0f);
    return direction * (1.0f / direction_length);
}

Vec3 OrbitCamera::right() const {
    const Vec3 direction = forward();
    Vec3 side = cross(direction, Vec3(0.0f, 1.0f, 0.0f));
    const float side_length = length(side);
    if (side_length > 1e-5f) return side * (1.0f / side_length);
    return Vec3(-std::cos(yaw), 0.0f, std::sin(yaw));
}

void OrbitCamera::orbit(float dx_pixels, float dy_pixels) {
    yaw -= dx_pixels * 0.006f;
    pitch += dy_pixels * 0.005f;
    // 自由视角：俯仰可向下俯视也可向上抬头（负值 = 相机低于焦点向上看）。
    // 仅避开 ±90° 附近（up 向量与视线共线会导致 lookAt 退化），相机可自由穿过地形。
    pitch = clampf(pitch, -1.5f, 1.5f);
}

void OrbitCamera::pan(float dx_pixels, float dy_pixels) {
    Vec3 forward = normalize(target - position());
    Vec3 right = normalize(cross(forward, Vec3(0.0f, 1.0f, 0.0f)));
    Vec3 up = normalize(cross(right, forward));
    // Scale pan speed with distance so it feels constant on screen.
    float scale = distance * 0.0016f;
    target -= right * (dx_pixels * scale);
    target += up * (dy_pixels * scale);
}

void OrbitCamera::dolly(float amount) {
    distance *= std::exp(-amount * 0.12f);
    distance = clampf(distance, 1.0f, 20000.0f);
}

void OrbitCamera::focus(const Vec3& new_target, float new_distance) {
    target = new_target;
    distance = std::max(1.0f, new_distance);
}

Ray OrbitCamera::rayFromScreen(int px, int py) const {
    float aspect = static_cast<float>(viewport_width) / static_cast<float>(viewport_height);
    float tan_half = std::tan(fov_y_deg * kDegToRad * 0.5f);

    float ndc_x = (2.0f * static_cast<float>(px) / static_cast<float>(viewport_width)) - 1.0f;
    float ndc_y = 1.0f - (2.0f * static_cast<float>(py) / static_cast<float>(viewport_height));

    Vec3 eye = position();
    Vec3 forward = normalize(target - eye);
    Vec3 right = normalize(cross(forward, Vec3(0.0f, 1.0f, 0.0f)));
    Vec3 up = normalize(cross(right, forward));

    Vec3 dir = normalize(forward + right * (ndc_x * aspect * tan_half) + up * (ndc_y * tan_half));
    Ray ray;
    ray.origin = eye;
    ray.dir = dir;
    return ray;
}

}  // namespace core
}  // namespace cec
