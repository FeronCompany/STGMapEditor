#include "workbench/ViewportCameraController.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>

#include "math/Math.h"
#include "render/Camera.h"

namespace cec {
namespace editor {

void ViewportCameraController::reset() {
    orbit_drag_ = false;
    pan_drag_ = false;
}

void ViewportCameraController::update(core::OrbitCamera& camera, const core::InputState& input,
                                      const ViewportCameraControl& control) {
    const core::MouseState& mouse = input.mouse;
    const float dt = core::clampf(control.dt, 0.001f, 0.05f);
    const float speed = std::max(0.1f, control.speed);

    // 右键旋转：按下时需位于视口内，开始后即使指针移出视口也继续拖拽。
    if (mouse.right_pressed && control.pointer_in_viewport) orbit_drag_ = true;
    if (!mouse.right) orbit_drag_ = false;
    // 中键 / Alt+左键平移同样保持拖拽会话。
    const bool pan_button = mouse.middle || (mouse.left && input.alt);
    if ((mouse.middle && control.pointer_in_viewport) ||
        (mouse.left_pressed && input.alt && control.pointer_in_viewport)) {
        pan_drag_ = true;
    }
    if (!pan_button) pan_drag_ = false;

    const bool orbit_drag = mouse.right && (control.pointer_in_viewport || orbit_drag_);
    const bool pan_drag = pan_button && (control.pointer_in_viewport || pan_drag_);

    if (orbit_drag) {
        camera.orbit(static_cast<float>(mouse.delta_x), static_cast<float>(mouse.delta_y));
        // 与主工作台一致：按住右键时方向键旋转视角，Shift 加速。
        if (control.allow_keyboard && !input.ctrl && !input.alt) {
            const float boost = input.shift ? 2.0f : 1.0f;
            const float yaw_px = 300.0f * boost * dt;
            const float pitch_px = 240.0f * boost * dt;
            float arrow_x = 0.0f;
            float arrow_y = 0.0f;
            if (input.key_down[VK_LEFT]) arrow_x -= yaw_px;
            if (input.key_down[VK_RIGHT]) arrow_x += yaw_px;
            if (input.key_down[VK_UP]) arrow_y -= pitch_px;
            if (input.key_down[VK_DOWN]) arrow_y += pitch_px;
            if (arrow_x != 0.0f || arrow_y != 0.0f) camera.orbit(arrow_x, arrow_y);
        }
    }
    if (pan_drag) {
        camera.pan(static_cast<float>(mouse.delta_x) * speed, static_cast<float>(mouse.delta_y) * speed);
    }
    if (control.pointer_in_viewport && mouse.wheel != 0) {
        camera.dolly(static_cast<float>(mouse.wheel) * speed);
    }
    if (control.allow_keyboard && !input.ctrl) {
        const core::Vec3 view_delta = camera.target - camera.position();
        core::Vec3 forward_h = view_delta;
        forward_h.y = 0.0f;
        forward_h = core::normalize(forward_h);
        const core::Vec3 right = core::normalize(core::cross(forward_h, core::Vec3(0.0f, 1.0f, 0.0f)));
        core::Vec3 forward = forward_h;
        float boost = 1.0f;
        if (mouse.right) {
            if (core::length(view_delta) > 1e-5f) forward = core::normalize(view_delta);
            if (input.shift) boost = 2.5f;
        }
        const float move_speed = camera.distance * 0.9f * dt * speed * boost;
        core::Vec3 move(0.0f);
        if (input.key_down['W']) move += forward;
        if (input.key_down['S']) move -= forward;
        if (input.key_down['A']) move -= right;
        if (input.key_down['D']) move += right;
        if (input.key_down['E']) move.y += 1.0f;
        if (input.key_down['Q']) move.y -= 1.0f;
        if (core::length(move) > 0.0f) camera.target += move * move_speed;
    }
}

}  // namespace editor
}  // namespace cec
