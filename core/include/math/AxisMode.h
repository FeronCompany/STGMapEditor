#pragma once

#include <string>

#include "math/Math.h"

namespace cec {
namespace core {

// 坐标轴约定：
// - YUp：引擎内部规范坐标（右手系，Y 轴向上，XZ 为地面平面），历史默认模式；
// - ZUp：编辑器/脚本对用户暴露的坐标约定（右手系，Z 轴向上，XY 为地面平面）。
// 引擎内部数据（地形高度、渲染、物理）始终使用 YUp 规范坐标；ZUp 模式在编辑/显示/脚本
// 边界通过下面的转换函数与规范坐标互转（等价于绕 X 轴旋转 -90°）。
enum class AxisMode { YUp = 0, ZUp = 1 };

inline const char* axisModeKey(AxisMode mode) { return mode == AxisMode::ZUp ? "z_up" : "y_up"; }

inline AxisMode axisModeFromKey(const std::string& key) {
    if (key == "z_up" || key == "zup" || key == "Z" || key == "z" || key == "1") return AxisMode::ZUp;
    return AxisMode::YUp;
}

// 用户坐标(位置/方向/速度) -> 内部规范坐标
inline Vec3 axisVectorToInternal(AxisMode mode, const Vec3& v) {
    if (mode == AxisMode::YUp) return v;
    return Vec3(v.x, v.z, -v.y);
}

// 内部规范坐标 -> 用户坐标
inline Vec3 axisVectorFromInternal(AxisMode mode, const Vec3& v) {
    if (mode == AxisMode::YUp) return v;
    return Vec3(v.x, -v.z, v.y);
}

// 用户局部缩放 -> 内部局部缩放（Z 向上时局部 Y/Z 轴互换）
inline Vec3 axisScaleToInternal(AxisMode mode, const Vec3& s) {
    if (mode == AxisMode::YUp) return s;
    return Vec3(s.x, s.z, s.y);
}

inline Vec3 axisScaleFromInternal(AxisMode mode, const Vec3& s) {
    if (mode == AxisMode::YUp) return s;
    return Vec3(s.x, s.z, s.y);
}

// 欧拉角：内部与用户朝向满足 R_user = M^-1 * R_internal * M，
// 其中 M 为绕 X 轴 -90° 的基变换（用户 Z -> 内部 Y）。
inline Quat axisFrameRotation() { return quatFromAxisAngle(Vec3(1.0f, 0.0f, 0.0f), -1.5707963267948966f); }

inline Vec3 axisRotationToInternal(AxisMode mode, const Vec3& user_euler) {
    if (mode == AxisMode::YUp) return user_euler;
    const Quat qm = axisFrameRotation();
    const Quat qi = qm * quatFromEuler(user_euler) * quatConjugate(qm);
    return eulerFromQuat(qi);
}

inline Vec3 axisRotationFromInternal(AxisMode mode, const Vec3& internal_euler) {
    if (mode == AxisMode::YUp) return internal_euler;
    const Quat qm = axisFrameRotation();
    const Quat qu = quatConjugate(qm) * quatFromEuler(internal_euler) * qm;
    return eulerFromQuat(qu);
}

}  // namespace core
}  // namespace cec
