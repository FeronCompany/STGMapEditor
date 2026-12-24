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

namespace detail_axismode {

// 双精度四元数：欧拉角基变换全程使用双精度，避免 float 中间量在 90° 附近产生精度损失。
struct QuatD {
    double w = 1.0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

inline QuatD quatMulD(const QuatD& a, const QuatD& b) {
    return QuatD{a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                 a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}

inline QuatD quatConjD(const QuatD& q) { return QuatD{q.w, -q.x, -q.y, -q.z}; }

inline QuatD quatAxisAngleD(double ax, double ay, double az, double rad) {
    const double half = rad * 0.5;
    const double s = std::sin(half);
    const double c = std::cos(half);
    return QuatD{c, ax * s, ay * s, az * s};
}

// 与 Mat4::rotationEuler 相同顺序：RY(y) * RX(x) * RZ(z)。
inline QuatD quatFromEulerD(const Vec3d& euler) {
    const QuatD qx = quatAxisAngleD(1.0, 0.0, 0.0, euler.x);
    const QuatD qy = quatAxisAngleD(0.0, 1.0, 0.0, euler.y);
    const QuatD qz = quatAxisAngleD(0.0, 0.0, 1.0, euler.z);
    return quatMulD(quatMulD(qy, qx), qz);
}

inline Vec3d eulerFromQuatD(const QuatD& q_in) {
    const double len = std::sqrt(q_in.w * q_in.w + q_in.x * q_in.x + q_in.y * q_in.y + q_in.z * q_in.z);
    const double inv = len > 1e-12 ? 1.0 / len : 0.0;
    const double w = q_in.w * inv, x = q_in.x * inv, y = q_in.y * inv, z = q_in.z * inv;
    const double r00 = 1.0 - 2.0 * (y * y + z * z);
    const double r10 = 2.0 * (x * y + w * z);
    const double r11 = 1.0 - 2.0 * (x * x + z * z);
    const double r12 = 2.0 * (y * z - w * x);
    const double r02 = 2.0 * (x * z + w * y);
    const double r20 = 2.0 * (x * z - w * y);
    const double r22 = 1.0 - 2.0 * (x * x + y * y);
    const double cx = std::sqrt(r02 * r02 + r22 * r22);
    const double px = std::atan2(-r12, cx);
    double py = 0.0;
    double pz = 0.0;
    if (cx > 1e-12) {
        py = std::atan2(r02, r22);
        pz = std::atan2(r10, r11);
    } else {
        py = std::atan2(-r20, r00);
    }
    return Vec3d(px, py, pz);
}

inline Vec3d snapDegrees(const Vec3d& angles) {
    return Vec3d(snapNearWholeDegree(angles.x), snapNearWholeDegree(angles.y), snapNearWholeDegree(angles.z));
}

}  // namespace detail_axismode

// 角度制（度）欧拉角在用户坐标与内部规范坐标间互转：整数角度精确保持。
inline Vec3d axisRotationToInternalDegrees(AxisMode mode, const Vec3d& user_deg) {
    const Vec3d user = detail_axismode::snapDegrees(user_deg);
    if (mode == AxisMode::YUp) return user;
    const detail_axismode::QuatD qm = detail_axismode::quatAxisAngleD(1.0, 0.0, 0.0, -kPiD * 0.5);
    const Vec3d user_rad = user * kDegToRadD;
    const auto qi = detail_axismode::quatMulD(
        detail_axismode::quatMulD(qm, detail_axismode::quatFromEulerD(user_rad)), detail_axismode::quatConjD(qm));
    return detail_axismode::snapDegrees(detail_axismode::eulerFromQuatD(qi) * kRadToDegD);
}

inline Vec3d axisRotationFromInternalDegrees(AxisMode mode, const Vec3d& internal_deg) {
    const Vec3d internal = detail_axismode::snapDegrees(internal_deg);
    if (mode == AxisMode::YUp) return internal;
    const detail_axismode::QuatD qm = detail_axismode::quatAxisAngleD(1.0, 0.0, 0.0, -kPiD * 0.5);
    const Vec3d internal_rad = internal * kDegToRadD;
    const auto qu = detail_axismode::quatMulD(
        detail_axismode::quatMulD(detail_axismode::quatConjD(qm), detail_axismode::quatFromEulerD(internal_rad)), qm);
    return detail_axismode::snapDegrees(detail_axismode::eulerFromQuatD(qu) * kRadToDegD);
}

inline Vec3 axisRotationToInternal(AxisMode mode, const Vec3& user_euler) {
    if (mode == AxisMode::YUp) return user_euler;
    const Vec3d user_deg(user_euler.x * kRadToDegD, user_euler.y * kRadToDegD, user_euler.z * kRadToDegD);
    const Vec3d internal_deg = axisRotationToInternalDegrees(mode, user_deg);
    return Vec3(static_cast<float>(internal_deg.x * kDegToRadD), static_cast<float>(internal_deg.y * kDegToRadD),
                static_cast<float>(internal_deg.z * kDegToRadD));
}

inline Vec3 axisRotationFromInternal(AxisMode mode, const Vec3& internal_euler) {
    if (mode == AxisMode::YUp) return internal_euler;
    const Vec3d internal_deg(internal_euler.x * kRadToDegD, internal_euler.y * kRadToDegD,
                            internal_euler.z * kRadToDegD);
    const Vec3d user_deg = axisRotationFromInternalDegrees(mode, internal_deg);
    return Vec3(static_cast<float>(user_deg.x * kDegToRadD), static_cast<float>(user_deg.y * kDegToRadD),
                static_cast<float>(user_deg.z * kDegToRadD));
}

}  // namespace core
}  // namespace cec
