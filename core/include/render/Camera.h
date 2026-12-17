#pragma once

#include "Export.h"
#include "math/Math.h"

namespace cec {
namespace core {

// 相机基类：保存投影参数与视口，提供投影矩阵等公共逻辑，具体取景由子类实现。
class CEC_CORE_API Camera {
public:
    virtual ~Camera() = default;

    void setViewport(int width, int height);
    void setAspect(float aspect);

    // 相机在世界空间中的位置。
    virtual Vec3 position() const = 0;
    // 视图矩阵；默认由 position() 与 look-at 目标构造，具体相机可覆写。
    virtual Mat4 view() const = 0;
    // 投影矩阵；默认使用视口、视场角与近远裁剪面，子类可定制（如动态远裁剪面）。
    virtual Mat4 projection() const;

    float fov_y_deg = 52.0f;
    float near_plane = 0.5f;
    float far_plane = 4000.0f;

    int viewport_width = 1280;
    int viewport_height = 720;
};

// 轨道相机：绕目标点旋转、平移，可缩放视距，供编辑器等交互场景使用。
class CEC_CORE_API OrbitCamera : public Camera {
public:
    Vec3 position() const override;
    Mat4 view() const override;

    void orbit(float dx_pixels, float dy_pixels);
    void pan(float dx_pixels, float dy_pixels);
    void dolly(float amount);
    void focus(const Vec3& new_target, float new_distance);

    Ray rayFromScreen(int px, int py) const;

    Vec3 target = Vec3(0.0f, 4.0f, 0.0f);
    // 临时碰撞抬升量（仅本帧有效，由编辑器根据地形约束设置），不修改 target 本身，
    // 避免反复旋转时 target.y 被永久抬高而累积。
    float collision_lift = 0.0f;
    float distance = 120.0f;
    float yaw = -2.4f;    // radians, around Y
    float pitch = 0.62f;  // radians, 0 = level, positive looks down
};

}  // namespace core
}  // namespace cec