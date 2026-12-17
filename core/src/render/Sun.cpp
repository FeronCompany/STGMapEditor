#include "render/Sun.h"

#include <algorithm>
#include <cmath>

namespace cec {
namespace core {

Vec3 sunDirectionFromArcAngles(float north_south_deg, float arc_deg) {
    const float e = arc_deg * kDegToRad;
    const float n = north_south_deg * kDegToRad;
    const Vec3 to_sun(std::cos(e), std::sin(e) * std::sin(n), -std::sin(e) * std::cos(n));
    const float len = length(to_sun);
    if (len < 1e-6f) return Vec3(0.0f, -1.0f, 0.0f);
    return to_sun * (-1.0f / len);
}

Vec3 sunDirectionFromSolar(float latitude_deg, float longitude_deg, float time_hours) {
    const float ns = clampf(90.0f + latitude_deg, 0.0f, 180.0f);
    const float local_time = time_hours + longitude_deg / 15.0f;
    const float arc = 90.0f + 15.0f * (local_time - 12.0f);
    return sunDirectionFromArcAngles(ns, arc);
}

void solarArcAnglesFromDirection(const Vec3& direction, float* out_north_south_deg, float* out_arc_deg) {
    Vec3 to_sun = direction * -1.0f;
    const float len = length(to_sun);
    if (len < 1e-5f) {
        to_sun = Vec3(0.0f, 1.0f, 0.0f);
    } else {
        to_sun = to_sun * (1.0f / len);
    }
    const float yz = std::sqrt(std::max(0.0f, to_sun.y * to_sun.y + to_sun.z * to_sun.z));
    float ns_deg = 90.0f;
    float arc_deg = 90.0f;
    if (yz > 1e-4f) {
        const float sin_e = to_sun.y < -1e-4f ? -yz : yz;
        const float sin_n = clampf(to_sun.y / sin_e, -1.0f, 1.0f);
        const float cos_n = clampf(-to_sun.z / sin_e, -1.0f, 1.0f);
        ns_deg = clampf(std::atan2(sin_n, cos_n) * kRadToDeg, 0.0f, 180.0f);
        arc_deg = std::atan2(sin_e, to_sun.x) * kRadToDeg;
        arc_deg = std::fmod(arc_deg, 360.0f);
        if (arc_deg < -90.0f) arc_deg += 360.0f;
        if (arc_deg >= 270.0f) arc_deg -= 360.0f;
    }
    if (out_north_south_deg) *out_north_south_deg = ns_deg;
    if (out_arc_deg) *out_arc_deg = arc_deg;
}

float sunLatitudeFromArcAngle(float north_south_deg) { return north_south_deg - 90.0f; }

float sunTimeFromArcAngle(float arc_deg, float longitude_deg) {
    float t = 12.0f + (arc_deg - 90.0f) / 15.0f - longitude_deg / 15.0f;
    t = std::fmod(t, 24.0f);
    if (t < 0.0f) t += 24.0f;
    return t;
}

SunAppearance computeSunAppearance(const Vec3& tint, float elevation_deg, float scatter) {
    SunAppearance a;
    const float h = std::sin(elevation_deg * kDegToRad);
    const float s = clampf(scatter, 0.0f, 1.0f);

    // 太阳越低越偏暖红，越高越接近日光白；与自定义色调相乘后按亮度归一化。
    const float warm_t = smoothstepf(clampf((h + 0.05f) / 0.55f, 0.0f, 1.0f));
    const Vec3 warm(1.0f, 0.42f, 0.16f);
    const Vec3 day(1.0f, 0.97f, 0.90f);
    const Vec3 atmos = lerp(warm, day, warm_t);
    Vec3 c(tint.x * atmos.x, tint.y * atmos.y, tint.z * atmos.z);
    const float lum = std::max(0.05f, c.x * 0.299f + c.y * 0.587f + c.z * 0.114f);
    c = c * (0.85f / lum);
    a.disc_color = c;

    const Vec3 halo_low(1.0f, 0.55f, 0.25f);
    const Vec3 halo_high(1.0f, 0.86f, 0.58f);
    const Vec3 halo_base = lerp(halo_low, halo_high, warm_t);
    a.halo_color = Vec3(halo_base.x * tint.x, halo_base.y * tint.y, halo_base.z * tint.z);

    a.brightness = clampf((h + 0.12f) / 0.35f, 0.0f, 1.0f);
    a.disc_scale = 1.0f + s * 0.25f;
    a.halo_scale = 1.0f + s * 2.5f;
    a.halo_alpha = clampf(0.12f + s * 0.65f, 0.0f, 0.9f);
    return a;
}

}  // namespace core
}  // namespace cec