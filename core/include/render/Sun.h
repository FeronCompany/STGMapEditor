#pragma once

#include "Export.h"
#include "math/Math.h"

namespace cec {
namespace core {

// 太阳位置与外观的共享模型（编辑器与其它项目可复用）。
// 采用「轨道倾角 + 轨道弧角」表示：
//   north_south_deg = 90 + 纬度（决定太阳运行轨道的南北倾斜）
//   arc_deg = 90 + 15 * (地方太阳时 - 12)（决定沿东升西落弧线的位置，0=东升、90=正午、180=西落）
//   to_sun = east * cos(arc) + up_tilt(north_south) * sin(arc)
// 其中 east = +X，up_tilt = (0, sin(ns), -cos(ns))，返回的光线传播方向 direction = -to_sun。

CEC_CORE_API Vec3 sunDirectionFromArcAngles(float north_south_deg, float arc_deg);

// 由纬度（北纬为正）、经度（东经为正）与太阳时间（UTC 小时，0~24）计算太阳光线方向。
// 经度用于把 UTC 时间换算为地方太阳时：local_time = time + longitude / 15。
CEC_CORE_API Vec3 sunDirectionFromSolar(float latitude_deg, float longitude_deg, float time_hours);

// 由太阳光线方向反推轨道倾角（0~180°）与轨道弧角（归一到 [-90, 270°)）。
CEC_CORE_API void solarArcAnglesFromDirection(const Vec3& direction, float* out_north_south_deg,
                                              float* out_arc_deg);

// 由轨道参数换算纬度（量）与太阳时间（0~24 小时）。
CEC_CORE_API float sunLatitudeFromArcAngle(float north_south_deg);
CEC_CORE_API float sunTimeFromArcAngle(float arc_deg, float longitude_deg);

// 太阳展示外观：受太阳高度、色调与散光度影响。
struct SunAppearance {
    Vec3 disc_color = Vec3(0.85f, 0.80f, 0.72f);  // 圆盘主色
    Vec3 halo_color = Vec3(0.90f, 0.65f, 0.38f);  // 光晕 / 光芒色
    float brightness = 1.0f;                      // 0..1，地平线以下趋近 0
    float disc_scale = 1.0f;                      // 圆盘尺寸系数
    float halo_scale = 1.0f;                      // 光晕扩散系数（散光度）
    float halo_alpha = 0.35f;                     // 光晕浓度 0..1
};

// elevation_deg 为太阳真实高度角（度，地平线以下为负）；scatter 为散光度 0..1。
CEC_CORE_API SunAppearance computeSunAppearance(const Vec3& tint, float elevation_deg, float scatter);

}  // namespace core
}  // namespace cec