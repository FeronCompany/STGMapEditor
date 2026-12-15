#pragma once

#include "cec/core/Export.h"
#include "cec/core/math/Math.h"

namespace cec {
namespace core {

// Orbit camera aimed at a focus point; the terrain editor only ever needs this.
class CEC_CORE_API OrbitCamera {
public:
    void setViewport(int width, int height);
    void setAspect(float aspect);

    Mat4 view() const;
    Mat4 projection() const;
    Vec3 position() const;

    void orbit(float dx_pixels, float dy_pixels);
    void pan(float dx_pixels, float dy_pixels);
    void dolly(float amount);
    void focus(const Vec3& target, float distance);

    Ray rayFromScreen(int px, int py) const;

    Vec3 target = Vec3(0.0f, 4.0f, 0.0f);
    // 临时碰撞抬升量（仅本帧有效，由编辑器根据地形约束设置），不修改 target 本身，
    // 避免反复旋转时 target.y 被永久抬高而累积。
    float collision_lift = 0.0f;
    float distance = 120.0f;
    float yaw = -2.4f;    // radians, around Y
    float pitch = 0.62f;  // radians, 0 = level, positive looks down
    float fov_y_deg = 52.0f;
    float near_plane = 0.5f;
    float far_plane = 4000.0f;

    int viewport_width = 1280;
    int viewport_height = 720;
};

}  // namespace core
}  // namespace cec
