#include "render/GraphicsSettings.h"

#include <algorithm>
#include <charconv>
#include <locale>
#include <sstream>

namespace cec {
namespace core {

void GraphicsSettings::normalize() {
    scale_percent = std::clamp(scale_percent, 50, 150);
    if (aa < AntiAliasing::Off || aa > AntiAliasing::Taa) aa = AntiAliasing::Msaa4;
    if (ao < Occlusion::Off || ao > Occlusion::Gtao) ao = Occlusion::Off;
    ao_radius_cm = std::clamp(ao_radius_cm, 10, 500);
    contact_cm = std::clamp(contact_cm, 5, 300);
    white_balance = std::clamp(white_balance, 2500, 10000);
    if (sun < SunShadows::Off || sun > SunShadows::Ground) sun = SunShadows::Ground;
    local_shadow_limit = std::clamp(local_shadow_limit, 0, kLocalShadowSlots);
    exposure_quarters = std::clamp(exposure_quarters, -8, 8);
    if (fps_limit != 0) fps_limit = std::clamp(fps_limit, 30, 360);
}

void GraphicsSettings::applyPreset(GraphicsPreset level) {
    if (level < GraphicsPreset::Low || level >= GraphicsPreset::Custom) return;
    // 同步、帧率上限和个人曝光偏好不属于画质档位。
    const bool low = level == GraphicsPreset::Low;
    const bool medium = level == GraphicsPreset::Medium;
    scale_percent = low ? 75 : level == GraphicsPreset::Ultra ? 125 : 100;
    aa = low ? AntiAliasing::Fxaa : medium ? AntiAliasing::Msaa2 : AntiAliasing::Msaa4;
    sun = low ? SunShadows::Global : medium ? SunShadows::Near : SunShadows::Ground;
    local_shadow_limit = low ? 0 : medium ? 2 : kLocalShadowSlots;
    clouds = !low;
    fog = true;
    hdr = bloom = soft_shadows = contact_shadows = level == GraphicsPreset::Ultra;
    ao = level == GraphicsPreset::Ultra ? Occlusion::Gtao : Occlusion::Off;
    indirect = reflections = !low;
    if (level == GraphicsPreset::Ultra) aa = AntiAliasing::Taa;
}

GraphicsPreset GraphicsSettings::preset() const {
    for (auto level : {GraphicsPreset::Low, GraphicsPreset::Medium, GraphicsPreset::High, GraphicsPreset::Ultra}) {
        GraphicsSettings candidate;
        candidate.applyPreset(level);
        if (scale_percent == candidate.scale_percent && aa == candidate.aa && sun == candidate.sun &&
            local_shadow_limit == candidate.local_shadow_limit && clouds == candidate.clouds && fog == candidate.fog &&
            hdr == candidate.hdr && bloom == candidate.bloom && soft_shadows == candidate.soft_shadows &&
            contact_shadows == candidate.contact_shadows && ao == candidate.ao && indirect == candidate.indirect &&
            reflections == candidate.reflections && ao_radius_cm == candidate.ao_radius_cm &&
            contact_cm == candidate.contact_cm && white_balance == candidate.white_balance)
            return level;
    }
    return GraphicsPreset::Custom;
}

AntiAliasing GraphicsSettings::supportedAA(AntiAliasing requested, bool msaa2, bool msaa4) {
    if (requested == AntiAliasing::Msaa4 && !msaa4) requested = AntiAliasing::Msaa2;
    if (requested == AntiAliasing::Msaa2 && !msaa2) requested = AntiAliasing::Fxaa;
    return requested;
}

bool GraphicsSettings::readOption(const std::string& key, const std::string& value) {
    int n = 0;
    const char* end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, n);
    if (parsed.ec != std::errc() || parsed.ptr != end) return false;
    if (key == "graphics.scale_percent" && n >= 50 && n <= 150) scale_percent = n;
    else if (key == "graphics.aa" && n >= 0 && n <= 4) aa = static_cast<AntiAliasing>(n);
    else if (key == "graphics.ao" && n >= 0 && n <= 2) ao = static_cast<Occlusion>(n);
    else if (key == "graphics.hdr" && (n == 0 || n == 1)) hdr = n != 0;
    else if (key == "graphics.bloom" && (n == 0 || n == 1)) bloom = n != 0;
    else if (key == "graphics.pcss" && (n == 0 || n == 1)) soft_shadows = n != 0;
    else if (key == "graphics.contact" && (n == 0 || n == 1)) contact_shadows = n != 0;
    else if (key == "graphics.indirect" && (n == 0 || n == 1)) indirect = n != 0;
    else if (key == "graphics.reflections" && (n == 0 || n == 1)) reflections = n != 0;
    else if (key == "graphics.ao_radius_cm" && n >= 10 && n <= 500) ao_radius_cm = n;
    else if (key == "graphics.contact_cm" && n >= 5 && n <= 300) contact_cm = n;
    else if (key == "graphics.white_balance" && n >= 2500 && n <= 10000) white_balance = n;
    else if (key == "graphics.sun" && n >= 0 && n <= 3) sun = static_cast<SunShadows>(n);
    else if (key == "graphics.local_shadows" && n >= 0 && n <= kLocalShadowSlots) local_shadow_limit = n;
    else if (key == "graphics.clouds" && (n == 0 || n == 1)) clouds = n != 0;
    else if (key == "graphics.fog" && (n == 0 || n == 1)) fog = n != 0;
    else if (key == "graphics.exposure_quarters" && n >= -8 && n <= 8) exposure_quarters = n;
    else if (key == "graphics.vsync" && (n == 0 || n == 1)) vsync = n != 0;
    else if (key == "graphics.fps" && (n == 0 || (n >= 30 && n <= 360))) fps_limit = n;
    else return false;
    return true;
}

std::string GraphicsSettings::serialize() const {
    auto s = *this;
    s.normalize();
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "graphics.scale_percent " << s.scale_percent << '\n'
        << "graphics.aa " << static_cast<int>(s.aa) << '\n'
        << "graphics.sun " << static_cast<int>(s.sun) << '\n'
        << "graphics.local_shadows " << s.local_shadow_limit << '\n'
        << "graphics.clouds " << s.clouds << '\n'
        << "graphics.fog " << s.fog << '\n'
        << "graphics.exposure_quarters " << s.exposure_quarters << '\n'
        << "graphics.vsync " << s.vsync << '\n'
        << "graphics.fps " << s.fps_limit << '\n'
        << "graphics.hdr " << s.hdr << '\n' << "graphics.bloom " << s.bloom << '\n'
        << "graphics.ao " << static_cast<int>(s.ao) << '\n' << "graphics.pcss " << s.soft_shadows << '\n'
        << "graphics.contact " << s.contact_shadows << '\n' << "graphics.indirect " << s.indirect << '\n'
        << "graphics.reflections " << s.reflections << '\n' << "graphics.ao_radius_cm " << s.ao_radius_cm << '\n'
        << "graphics.contact_cm " << s.contact_cm << '\n' << "graphics.white_balance " << s.white_balance << '\n';
    return out.str();
}

}  // namespace core
}  // namespace cec
