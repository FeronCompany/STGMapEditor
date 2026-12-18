#pragma once

#include <string>

#include "Export.h"

namespace cec {
namespace core {

constexpr int kLocalShadowSlots = 4;
enum class AntiAliasing { Off, Fxaa, Msaa2, Msaa4, Taa };
enum class SunShadows { Off, Global, Near, Ground };
enum class Occlusion { Off, Ssao, Gtao };

struct Surface {
    bool pbr = false;
    float metallic = 0.0f;
    float roughness = 0.55f;
    float occlusion = 1.0f;
    float emission = 0.0f;
    bool bake_static = true;
    std::string color_map, normal_map, orm_map;
    float cutoff = 0.0f;
};
enum class GraphicsPreset { Low, Medium, High, Ultra, Custom };

// 用户设备上的画面偏好；不依赖编辑器、窗口或地图格式。
struct CEC_CORE_API GraphicsSettings {
    int scale_percent = 100;
    AntiAliasing aa = AntiAliasing::Msaa4;
    SunShadows sun = SunShadows::Ground;
    int local_shadow_limit = kLocalShadowSlots;
    bool clouds = true;
    bool fog = true;
    bool hdr = false;
    bool bloom = false;
    bool soft_shadows = false;
    bool contact_shadows = false;
    bool indirect = true;
    bool reflections = true;
    Occlusion ao = Occlusion::Off;
    int ao_radius_cm = 120;
    int contact_cm = 60;
    int white_balance = 6500;
    int exposure_quarters = 0;  // 1 单位为 0.25 EV
    bool vsync = true;
    int fps_limit = 60;         // 0 表示不限帧

    void normalize();
    void applyPreset(GraphicsPreset preset);
    GraphicsPreset preset() const;
    bool readOption(const std::string& key, const std::string& value);
    std::string serialize() const;
    static AntiAliasing supportedAA(AntiAliasing requested, bool msaa2, bool msaa4);
};

}  // namespace core
}  // namespace cec
