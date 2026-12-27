#pragma once

#include <memory>

#include "Export.h"
#include "math/Math.h"
#include "scene/Component.h"

namespace cec {
namespace core {

class Actor;
class OrbitCamera;

// 摄像头组件：保存视场角与近远裁剪面；相机位置和朝向取自所属 Actor 与组件局部变换。
// 观察方向约定为组件局部 +Z，上方向约定为组件局部 +Y。
class CEC_CORE_API CameraComponent : public Component {
public:
    CameraComponent();
    ~CameraComponent() override;

    const char* typeKey() const override;
    std::shared_ptr<Component> clone() const override;

    float fovDegrees() const { return fov_degrees_; }
    void setFovDegrees(float degrees);
    float nearPlane() const { return near_plane_; }
    void setNearPlane(float distance);
    float farPlane() const { return far_plane_; }
    void setFarPlane(float distance);

    // 世界空间中的相机位置、观察方向与上方向。
    Vec3 worldPosition(const Actor& actor) const;
    Vec3 worldForward(const Actor& actor) const;
    Vec3 worldUp(const Actor& actor) const;
    Mat4 viewMatrix(const Actor& actor) const;
    Mat4 projectionMatrix(float aspect) const;
    // 将本组件的取景写入轨道相机（位置与朝向通过目标点、距离、偏航与俯仰表达）。
    void applyTo(OrbitCamera& camera, const Actor& actor) const;

private:
    float fov_degrees_ = 70.0f;
    float near_plane_ = 0.1f;
    float far_plane_ = 1000.0f;
};

}  // namespace core
}  // namespace cec
