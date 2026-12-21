#include "render/Rasterizer.h"
#include "render/Lighting.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include "diagnostics/Log.h"

namespace cec {
namespace core {

namespace detail_rasterizer {

inline float toneMapChannel(float x) {
    // Narkowicz ACES approximation (x is linear HDR radiance).
    const float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
    float v = (x * (a * x + b)) / (x * (c * x + d) + e);
    return clampf(v, 0.0f, 1.0f);
}

inline unsigned char toByte(float linear) {
    float v = encodeColor(toneMapChannel(linear));
    return static_cast<unsigned char>(clampf(v * 255.0f + 0.5f, 0.0f, 255.0f));
}

// 色调映射 + 伽马预烘焙成查找表：输出阶段每像素要做 3 次，直接算的除法/开方是热点。
struct ToneLut {
    static constexpr int kSteps = 4096;
    static constexpr float kMaxInput = 8.0f;
    unsigned char table[kSteps + 1];

    ToneLut() {
        for (int i = 0; i <= kSteps; ++i) {
            float x = kMaxInput * static_cast<float>(i) / static_cast<float>(kSteps);
            table[i] = (i == kSteps) ? 255 : toByte(x);
        }
    }
};

const ToneLut& toneLut() {
    static const ToneLut lut;
    return lut;
}

inline unsigned char toneLookup(float linear) {
    static constexpr float kScale = static_cast<float>(ToneLut::kSteps) / ToneLut::kMaxInput;
    float x = linear * kScale;
    if (!(x > 0.0f)) return 0;  // 同时挡住 NaN
    if (x >= static_cast<float>(ToneLut::kSteps)) return 255;
    return toneLut().table[static_cast<int>(x)];
}

inline float edgeFunction(float ax, float ay, float bx, float by, float px, float py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

// 地面着色层双线性采样：返回区块色 + 覆盖度 + 到边界的距离。
// out_distance 允许传 nullptr（拉远时整块着色，不需要距离场），所有写入都必须判空。
inline void sampleOverlay(const GroundOverlay& ov, const Vec3& world_pos, Vec3* out_rgb, float* out_alpha,
                          float* out_distance, float* out_highlight) {
    const float u = (world_pos.x - ov.world_origin.x) / ov.world_size.x * static_cast<float>(ov.width) - 0.5f;
    const float v = (world_pos.z - ov.world_origin.z) / ov.world_size.z * static_cast<float>(ov.height) - 0.5f;
    if (u < -0.5f || v < -0.5f || u > static_cast<float>(ov.width) - 0.5f ||
        v > static_cast<float>(ov.height) - 0.5f) {
        *out_rgb = Vec3(0.0f);
        *out_alpha = 0.0f;
        if (out_distance) *out_distance = 400.0f;
        if (out_highlight) *out_highlight = 0.0f;
        return;
    }

    const int x0 = static_cast<int>(std::floor(u));
    const int z0 = static_cast<int>(std::floor(v));
    const float fx = u - static_cast<float>(x0);
    const float fz = v - static_cast<float>(z0);

    const int x0c = std::clamp(x0, 0, ov.width - 1);
    const int x1c = std::clamp(x0 + 1, 0, ov.width - 1);
    const int z0c = std::clamp(z0, 0, ov.height - 1);
    const int z1c = std::clamp(z0 + 1, 0, ov.height - 1);

    const Vec4& t00 = ov.texels[static_cast<size_t>(z0c) * ov.width + x0c];
    const Vec4& t10 = ov.texels[static_cast<size_t>(z0c) * ov.width + x1c];
    const Vec4& t01 = ov.texels[static_cast<size_t>(z1c) * ov.width + x0c];
    const Vec4& t11 = ov.texels[static_cast<size_t>(z1c) * ov.width + x1c];

    auto bilerp = [&](float a00, float a10, float a01, float a11) {
        return lerpf(lerpf(a00, a10, fx), lerpf(a01, a11, fx), fz);
    };
    *out_rgb = Vec3(bilerp(t00.x, t10.x, t01.x, t11.x), bilerp(t00.y, t10.y, t01.y, t11.y),
                    bilerp(t00.z, t10.z, t01.z, t11.z));
    *out_alpha = bilerp(t00.w, t10.w, t01.w, t11.w);

    if (out_distance) {
        float d = 400.0f;
        if (ov.distance) {
            const float d00 = ov.distance[static_cast<size_t>(z0c) * ov.width + x0c];
            const float d10 = ov.distance[static_cast<size_t>(z0c) * ov.width + x1c];
            const float d01 = ov.distance[static_cast<size_t>(z1c) * ov.width + x0c];
            const float d11 = ov.distance[static_cast<size_t>(z1c) * ov.width + x1c];
            d = bilerp(d00, d10, d01, d11);
        }
        *out_distance = d;
    }
    if (out_highlight) {
        float h = 0.0f;
        if (ov.highlight) {
            const float h00 = ov.highlight[static_cast<size_t>(z0c) * ov.width + x0c];
            const float h10 = ov.highlight[static_cast<size_t>(z0c) * ov.width + x1c];
            const float h01 = ov.highlight[static_cast<size_t>(z1c) * ov.width + x0c];
            const float h11 = ov.highlight[static_cast<size_t>(z1c) * ov.width + x1c];
            h = bilerp(h00, h10, h01, h11);
        }
        *out_highlight = h;
    }
}

inline float cloudFrac(float x) { return x - std::floor(x); }

inline float starHash3(float x, float y, float z) {
    x = cloudFrac(x * 0.1031f);
    y = cloudFrac(y * 0.1030f);
    z = cloudFrac(z * 0.0973f);
    const float d = x * (y + 33.33f) + y * (z + 33.33f) + z * (x + 33.33f);
    x += d;
    y += d;
    z += d;
    return cloudFrac((x + y) * z);
}

inline Vec3 starLayer(const Vec3& ray, float scale, float threshold, float radius, float brightness) {
    const float qx = ray.x * scale;
    const float qy = ray.y * scale;
    const float qz = ray.z * scale;
    const float cx = std::floor(qx);
    const float cy = std::floor(qy);
    const float cz = std::floor(qz);
    const float h = starHash3(cx, cy, cz);
    if (h < threshold) return Vec3(0.0f);
    const float fx = qx - cx - 0.5f;
    const float fy = qy - cy - 0.5f;
    const float fz = qz - cz - 0.5f;
    const float jx = (starHash3(cx + 1.7f, cy + 9.2f, cz + 3.4f) - 0.5f) * 0.65f;
    const float jy = (starHash3(cx + 8.3f, cy + 2.8f, cz + 5.1f) - 0.5f) * 0.65f;
    const float jz = (starHash3(cx + 4.6f, cy + 6.9f, cz + 7.7f) - 0.5f) * 0.65f;
    const float dx = fx - jx;
    const float dy = fy - jy;
    const float dz = fz - jz;
    const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float shape = smoothstepf(clampf(1.0f - d / radius, 0.0f, 1.0f));
    const float mag = 0.55f + 0.45f * starHash3(cx + 3.1f, cy + 1.3f, cz + 6.2f);
    return Vec3(0.82f, 0.90f, 1.0f) * (shape * brightness * mag);
}

inline Vec3 starField(const Vec3& ray) {
    return starLayer(ray, 132.0f, 0.978f, 0.18f, 2.2f) + starLayer(ray, 290.0f, 0.964f, 0.20f, 1.5f);
}

// 与 GPU 天空着色器一致的云层噪声：哈希 + 值噪声 + 分形叠加 + 域扭曲。
inline float cloudHash(float px, float py) {
    px = cloudFrac(px * 123.34f);
    py = cloudFrac(py * 456.21f);
    const float d = px * (px + 45.32f) + py * (py + 45.32f);
    px += d;
    py += d;
    return cloudFrac(px * py);
}

inline float cloudValueNoise(float x, float y) {
    const float ix = std::floor(x);
    const float iy = std::floor(y);
    const float fx = x - ix;
    const float fy = y - iy;
    const float sx = fx * fx * (3.0f - 2.0f * fx);
    const float sy = fy * fy * (3.0f - 2.0f * fy);
    const float a = cloudHash(ix, iy);
    const float b = cloudHash(ix + 1.0f, iy);
    const float c = cloudHash(ix, iy + 1.0f);
    const float d = cloudHash(ix + 1.0f, iy + 1.0f);
    return lerpf(lerpf(a, b, sx), lerpf(c, d, sx), sy);
}

inline float cloudFbm(float x, float y, int octaves, float detail_fade) {
    float sum = 0.0f;
    float amp = 0.5f;
    float norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        const float weight = (i < 2) ? 1.0f : detail_fade;
        sum += cloudValueNoise(x, y) * amp * weight;
        norm += amp * weight;
        const float nx = x * 1.62f - y * 1.21f + 17.3f;
        const float ny = x * 1.21f + y * 1.62f + 9.1f;
        x = nx;
        y = ny;
        amp *= 0.5f;
    }
    return sum / std::max(norm, 1e-4f);
}

inline float cloudField(float x, float y, float detail_fade) {
    const float wx = cloudFbm(x * 0.55f + 3.1f, y * 0.55f + 7.7f, 2, 1.0f) - 0.5f;
    const float wy = cloudFbm(x * 0.55f + 11.3f, y * 0.55f + 2.4f, 2, 1.0f) - 0.5f;
    return cloudFbm(x + wx * 0.9f, y + wy * 0.9f, 5, detail_fade);
}

}  // namespace detail_rasterizer
using namespace detail_rasterizer;

void FrameBuffer::resize(int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (w == width && h == height) return;
    width = w;
    height = h;
    color.assign(static_cast<size_t>(w) * h, Vec3(0.0f));
    depth.assign(static_cast<size_t>(w) * h, 1e30f);
}

void FrameBuffer::clear(const Vec3& c) {
    for (auto& px : color) px = c;
    for (auto& d : depth) d = 1e30f;
}

void FrameBuffer::fillSkyGradient(const Vec3& zenith_srgb, const Vec3& horizon_srgb, const Vec3& ground_srgb) {
    // 每帧的背景填充同时清空深度缓冲：否则第二帧起所有不透明几何体都会被上一帧的深度剔除，
    // 只剩天空和半透明覆盖层（表现为「地图一旋转就空了」）。
    std::fill(depth.begin(), depth.end(), 1e30f);

    const Vec3 zenith = decodeColor(zenith_srgb);
    const Vec3 horizon = decodeColor(horizon_srgb);
    const Vec3 ground = decodeColor(ground_srgb);
    const float horizon_t = 0.56f;
    const float inv_rows = 1.0f / static_cast<float>(std::max(1, height - 1));

    const int blocks = std::max(1, std::min(height, TaskPool::instance().threadCount() * 4));
    TaskPool::instance().parallelFor(blocks, [&](int block) {
        const int y0 = height * block / blocks;
        const int y1 = height * (block + 1) / blocks;
        for (int y = y0; y < y1; ++y) {
            float v = static_cast<float>(y) * inv_rows;
            Vec3 row;
            if (v < horizon_t) {
                float t = smoothstepf(v / horizon_t);
                row = lerp(zenith, horizon, t);
            } else {
                float t = smoothstepf((v - horizon_t) / std::max(1e-4f, 1.0f - horizon_t));
                row = lerp(horizon, ground, t);
            }
            Vec3* line = color.data() + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x) line[x] = row;
        }
    });
}

void FrameBuffer::fillSkyDome(const Vec3& zenith_srgb, const Vec3& horizon_srgb, const Vec3& ground_srgb,
                              const Vec3& forward, const Vec3& right, const Vec3& up, float tan_half_fov_y,
                              float aspect, float night) {
    std::fill(depth.begin(), depth.end(), 1e30f);
    if (width <= 0 || height <= 0) return;
    const Vec3 zenith = decodeColor(zenith_srgb);
    const Vec3 horizon = decodeColor(horizon_srgb);
    const Vec3 ground = decodeColor(ground_srgb);
    const float inv_w = 1.0f / static_cast<float>(width);
    const float inv_h = 1.0f / static_cast<float>(height);

    const int blocks = std::max(1, std::min(height, TaskPool::instance().threadCount() * 4));
    TaskPool::instance().parallelFor(blocks, [&](int block) {
        const int y0 = height * block / blocks;
        const int y1 = height * (block + 1) / blocks;
        for (int y = y0; y < y1; ++y) {
            const float ndc_y = 1.0f - (static_cast<float>(y) + 0.5f) * inv_h * 2.0f;
            Vec3* line = color.data() + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x) {
                const float ndc_x = (static_cast<float>(x) + 0.5f) * inv_w * 2.0f - 1.0f;
                Vec3 dir = forward + right * (ndc_x * tan_half_fov_y * aspect) + up * (ndc_y * tan_half_fov_y);
                const float dir_len = length(dir);
                if (dir_len < 1e-5f) {
                    line[x] = horizon;
                    continue;
                }
                dir = dir * (1.0f / dir_len);
                Vec3 c;
                if (dir.y >= 0.0f) {
                    c = lerp(horizon, zenith, smoothstepf(clampf(dir.y / 0.42f, 0.0f, 1.0f)));
                } else {
                    c = lerp(horizon, ground, smoothstepf(clampf(-dir.y / 0.28f, 0.0f, 1.0f)));
                }
                const float band = 1.0f - smoothstepf(clampf(std::fabs(dir.y) / 0.16f, 0.0f, 1.0f));
                c += horizon * (0.08f * band);
                if (night > 0.001f && dir.y > 0.0f) {
                    const float fade = smoothstepf(clampf(dir.y / 0.14f, 0.0f, 1.0f));
                    c += starField(dir) * (night * fade);
                }
                line[x] = c;
            }
        }
    });
}

void FrameBuffer::drawSkySun(const Vec3& forward, const Vec3& right, const Vec3& up, float tan_half_fov_y,
                             float aspect, const Vec3& to_sun, const Vec3& disc_color, const Vec3& halo_color,
                             float brightness, float disc_scale, float halo_scale, float halo_alpha, float rays,
                             float ray_length, float ray_density) {
    if (width <= 0 || height <= 0 || brightness <= 0.001f) return;
    const float inv_w = 1.0f / static_cast<float>(width);
    const float inv_h = 1.0f / static_cast<float>(height);
    const float disc_ang = 0.022f * std::max(0.05f, disc_scale);
    const float halo_sigma = 0.09f * std::max(0.05f, halo_scale);
    const float halo_core = halo_sigma * 0.28f;
    const float sun_above = clampf((to_sun.y + 0.02f) / 0.08f, 0.0f, 1.0f);
    // 光芒：强度/长度/密度分别可调；圆盘保持正圆，光芒靠近太阳模糊、向外渐清晰。
    const float ray_amount = clampf(rays, 0.0f, 1.0f);
    const float ray_len = clampf(ray_length, 0.0f, 1.0f);
    const float ray_dens = clampf(ray_density, 0.0f, 1.0f);
    const float ray_len_factor = std::sqrt(ray_len);  // 长度为 0 时完全无光芒
    const float ray_sigma = 0.03f + 0.22f * ray_len;  // 光芒径向长度（弧度）
    const float ray_exponent = 1.2f + 3.0f * ray_dens;  // 密度越高，光芒越细密
    const float ray_freq = 5.0f + 10.0f * ray_dens;     // 绕太阳的光芒数量频率
    const float blur_range =
        std::max(0.02f, (disc_ang * 1.8f + 0.10f * ray_len) * (1.0f + 1.0f * ray_amount));
    const float base_blur = 0.32f + 0.58f * ray_amount;  // 强度越高，光芒边缘越柔化
    // 太阳方向的正交基，用于计算绕太阳的方位角。
    const Vec3 ref_up = (std::fabs(to_sun.y) < 0.99f) ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
    const Vec3 sun_u = normalize(cross(ref_up, to_sun));
    const Vec3 sun_v = cross(to_sun, sun_u);

    const int blocks = std::max(1, std::min(height, TaskPool::instance().threadCount() * 4));
    TaskPool::instance().parallelFor(blocks, [&](int block) {
        const int y0 = height * block / blocks;
        const int y1 = height * (block + 1) / blocks;
        for (int y = y0; y < y1; ++y) {
            const float ndc_y = 1.0f - (static_cast<float>(y) + 0.5f) * inv_h * 2.0f;
            Vec3* line = color.data() + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x) {
                const float ndc_x = (static_cast<float>(x) + 0.5f) * inv_w * 2.0f - 1.0f;
                Vec3 dir = forward + right * (ndc_x * tan_half_fov_y * aspect) + up * (ndc_y * tan_half_fov_y);
                const float dir_len = length(dir);
                if (dir_len < 1e-5f) continue;
                dir = dir * (1.0f / dir_len);
                const float sky_mask = smoothstepf(clampf((dir.y + 0.03f) / 0.06f, 0.0f, 1.0f)) * sun_above;
                if (sky_mask <= 0.0f) continue;
                const float ang = std::acos(clampf(dot(dir, to_sun), -1.0f, 1.0f));
                const float az = std::atan2(dot(dir, sun_v), dot(dir, sun_u));
                float spikes = 0.55f * std::cos(az * ray_freq) +
                               0.30f * std::cos(az * (ray_freq * 1.6f + 2.0f) + 1.7f) +
                               0.15f * std::cos(az * (ray_freq * 2.4f + 1.0f) + 0.4f);
                spikes = clampf(spikes, 0.0f, 1.0f);
                // 正圆太阳：边缘更柔化（宽过渡），并且更亮。
                const float disc =
                    1.0f - smoothstepf(clampf((ang - disc_ang * 0.68f) / (disc_ang * 0.42f), 0.0f, 1.0f));
                // 近太阳处模糊：在平滑宽轮廓与清晰细光芒之间过渡；强度越高越偏向柔化轮廓。
                const float ray_d = std::max(0.0f, ang - disc_ang);
                const float near_blur = clampf(1.0f - ray_d / blur_range, 0.0f, 1.0f);
                const float sharp = std::pow(spikes, ray_exponent);
                const float soft = 0.30f + 0.55f * spikes;
                const float blur_mix = clampf(std::max(near_blur, base_blur), 0.0f, 1.0f);
                const float profile = sharp + (soft - sharp) * blur_mix;
                const float ray_falloff =
                    profile * std::exp(-ray_d / std::max(1e-4f, ray_sigma)) *
                    smoothstepf(clampf((ang - disc_ang * 0.72f) / (disc_ang * 0.40f), 0.0f, 1.0f));
                const float ray_term = ray_falloff * ray_amount * ray_len_factor;
                const float glow = std::exp(-ang / std::max(1e-4f, halo_sigma)) * halo_alpha * 0.9f;
                const float core = std::exp(-ang / std::max(1e-4f, halo_core)) * halo_alpha * 1.5f;
                const Vec3 sun = disc_color * (disc * 6.5f + core * 1.2f + ray_term * 1.6f) +
                                 halo_color * (glow + ray_term * halo_alpha * 2.4f);
                line[x] += sun * (brightness * sky_mask);
            }
        }
    });
}

void FrameBuffer::drawSkyClouds(const ShadeEnv& env, const Vec3& forward, const Vec3& right, const Vec3& up,
                                float tan_half_fov_y, float aspect) {
    if (width <= 0 || height <= 0) return;
    const float density = clampf(env.cloud_density, 0.0f, 1.0f);
    if (density <= 0.001f) return;

    const float size = clampf(env.cloud_size, 0.15f, 4.0f);
    const float thickness = clampf(env.cloud_thickness, 0.0f, 1.0f);
    const float clarity = clampf(env.cloud_clarity, 0.0f, 1.0f);
    const Vec3 to_sun = normalize(-env.sun.direction);
    Vec3 sun_xz(to_sun.x, 0.0f, to_sun.z);
    const float sun_xz_len = length(sun_xz);
    if (sun_xz_len > 1e-4f) {
        sun_xz = sun_xz / sun_xz_len;
    } else {
        sun_xz = Vec3(0.0f);
    }
    const float threshold = lerpf(0.80f, 0.32f, density);
    const float softness = lerpf(0.24f, 0.035f, clarity) * lerpf(1.30f, 0.85f, thickness);
    const float inv_softness = 1.0f / std::max(softness * 2.0f, 1e-5f);
    const float sun_elev = clampf(to_sun.y * 1.4f + 0.08f, 0.0f, 1.0f);
    const float inv_w = 1.0f / static_cast<float>(width);
    const float inv_h = 1.0f / static_cast<float>(height);
    const Vec3 sky_ambient = lerp(env.fog_color, env.sky_zenith, 0.55f) * 0.58f + Vec3(0.02f);
    const Vec3 cloud_albedo = env.cloud_color;
    const Vec3 sun_tint = env.sun_disc_color;
    const float inv_scale = 1.0f / (400.0f * size);
    // 云层位于穹顶球壳上（等效行星半径 + 云层高度）：视线与球壳求交，
    // 云带在远处随天穹弯曲并汇聚到地平线。
    const float planet_radius = 12000.0f;
    const float cloud_altitude = 2600.0f;
    const float shell_radius = planet_radius + cloud_altitude;
    const Vec3 sphere_o(env.eye.x, env.eye.y + planet_radius, env.eye.z);
    const float sphere_q = dot(sphere_o, sphere_o) - shell_radius * shell_radius;

    const int blocks = std::max(1, std::min(height, TaskPool::instance().threadCount() * 4));
    TaskPool::instance().parallelFor(blocks, [&](int block) {
        const int y0 = height * block / blocks;
        const int y1 = height * (block + 1) / blocks;
        for (int y = y0; y < y1; ++y) {
            const float ndc_y = 1.0f - (static_cast<float>(y) + 0.5f) * inv_h * 2.0f;
            Vec3* line = color.data() + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x) {
                const float ndc_x = (static_cast<float>(x) + 0.5f) * inv_w * 2.0f - 1.0f;
                Vec3 dir = forward + right * (ndc_x * tan_half_fov_y * aspect) + up * (ndc_y * tan_half_fov_y);
                const float dir_len = length(dir);
                if (dir_len < 1e-5f) continue;
                dir = dir * (1.0f / dir_len);
                if (dir.y <= -0.002f) continue;
                const float bterm = dot(sphere_o, dir);
                const float disc = bterm * bterm - sphere_q;
                if (disc <= 0.0f) continue;
                const float t_hit = -bterm + std::sqrt(disc);
                if (t_hit <= 1.0f) continue;
                const float hit_x = env.eye.x + dir.x * t_hit;
                const float hit_z = env.eye.z + dir.z * t_hit;
                const float px = hit_x * inv_scale;
                const float py = hit_z * inv_scale;
                const float detail_fade = clampf(dir.y * 8.0f, 0.0f, 1.0f);
                const float field = cloudField(px, py, detail_fade);
                const float d = smoothstepf((field - (threshold - softness)) * inv_softness);
                if (d <= 0.001f) continue;

                const float lit_field = cloudFbm(px + sun_xz.x * 0.16f, py + sun_xz.z * 0.16f, 3, detail_fade);
                const float lit_cover = smoothstepf((lit_field - (threshold - softness)) * inv_softness);
                const float self_shadow = std::exp(-lit_cover * (0.9f + 2.6f * thickness));
                const float depth_term =
                    smoothstepf((field - threshold) / std::max(softness * 2.0f + 0.35f, 1e-4f));
                const float ambient_factor = 1.0f - 0.34f * depth_term * thickness;
                const Vec3 direct = sun_tint * (env.cloud_light * 0.62f * sun_elev * (0.25f + 0.75f * self_shadow));
                Vec3 cloud_col = cloud_albedo * (sky_ambient * ambient_factor + direct);
                const float forward_scatter =
                    std::pow(clampf(dot(dir, to_sun), 0.0f, 1.0f), 10.0f);
                cloud_col += sun_tint * (forward_scatter * env.sun_brightness * (0.5f + 0.8f * (1.0f - d)));

                float alpha = 1.0f - std::exp(-d * (0.7f + 3.8f * thickness));
                alpha *= smoothstepf(dir.y / 0.045f);
                if (alpha <= 0.001f) continue;
                const float haze = 1.0f - smoothstepf(dir.y / 0.32f);
                cloud_col = lerp(cloud_col, env.fog_color, haze * 0.85f);
                line[x] = lerp(line[x], cloud_col, alpha);
            }
        }
    });
}

void FrameBuffer::applyAntiAlias(float threshold) {
    if (width < 3 || height < 3) return;
    const size_t count = color.size();
    if (scratch.size() != count) scratch.resize(count);
    if (luma.size() != count) luma.resize(count);

    scratch = color;

    const int w = width;
    const int h = height;
    const int blocks = std::max(1, std::min(h, TaskPool::instance().threadCount() * 4));

    // 感知亮度：先线性转近似 sRGB（开方），让对比度阈值符合人眼感受。
    TaskPool::instance().parallelFor(blocks, [&](int block) {
        const int y0 = h * block / blocks;
        const int y1 = h * (block + 1) / blocks;
        for (int y = y0; y < y1; ++y) {
            for (int x = 0; x < w; ++x) {
                const size_t i = static_cast<size_t>(y) * w + x;
                const Vec3& c = color[i];
                float l = 0.299f * c.x + 0.587f * c.y + 0.114f * c.z;
                luma[i] = std::sqrt(std::max(0.0f, l));
            }
        }
    });
    auto lumaAt = [&](int x, int y) { return luma[static_cast<size_t>(y) * w + x]; };
    auto sampleAt = [&](int x, int y) -> const Vec3& { return scratch[static_cast<size_t>(y) * w + x]; };
    auto lumaOf = [](const Vec3& c) {
        float l = 0.299f * c.x + 0.587f * c.y + 0.114f * c.z;
        return std::sqrt(std::max(0.0f, l));
    };

    TaskPool::instance().parallelFor(blocks, [&](int block) {
        const int y0 = std::max(1, h * block / blocks);
        const int y1 = std::max(y0, std::min(h - 1, h * (block + 1) / blocks));
        for (int y = y0; y < y1; ++y) {
        for (int x = 1; x + 1 < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const float luma_m = luma[i];
            const float luma_n = luma[i - w];
            const float luma_s = luma[i + w];
            const float luma_e = luma[i + 1];
            const float luma_w = luma[i - 1];
            const float luma_min = std::min(std::min(luma_n, luma_s), std::min(std::min(luma_e, luma_w), luma_m));
            const float luma_max = std::max(std::max(luma_n, luma_s), std::max(std::max(luma_e, luma_w), luma_m));
            const float contrast = luma_max - luma_min;
            if (contrast < std::max(threshold, luma_max * 0.14f)) continue;

            const float luma_nw = lumaAt(x - 1, y - 1);
            const float luma_ne = lumaAt(x + 1, y - 1);
            const float luma_sw = lumaAt(x - 1, y + 1);
            const float luma_se = lumaAt(x + 1, y + 1);

            float dir_x = -((luma_nw + luma_ne) - (luma_sw + luma_se));
            float dir_y = (luma_nw + luma_sw) - (luma_ne + luma_se);
            const float reduce = std::max((luma_nw + luma_ne + luma_sw + luma_se) * 0.03125f, 1.0f / 128.0f);
            const float rcp_min = 1.0f / (std::min(std::fabs(dir_x), std::fabs(dir_y)) + reduce);
            dir_x = clampf(dir_x * rcp_min, -8.0f, 8.0f);
            dir_y = clampf(dir_y * rcp_min, -8.0f, 8.0f);

            auto tap = [&](float k) -> const Vec3& {
                int sx = static_cast<int>(std::lround(static_cast<float>(x) + dir_x * k));
                int sy = static_cast<int>(std::lround(static_cast<float>(y) + dir_y * k));
                sx = std::clamp(sx, 0, w - 1);
                sy = std::clamp(sy, 0, h - 1);
                return sampleAt(sx, sy);
            };

            const Vec3 rgb_a = (tap(-1.0f / 6.0f) + tap(1.0f / 6.0f)) * 0.5f;
            const Vec3 rgb_b = rgb_a * 0.5f + (tap(-0.5f) + tap(0.5f)) * 0.25f;

            const float luma_b = lumaOf(rgb_b);
            color[i] = (luma_b < luma_min || luma_b > luma_max) ? rgb_a : rgb_b;
        }
        }
    });
}

void FrameBuffer::resolveToBgra(unsigned char* out_bgra, int dst_width, int dst_height, int offset_x,
                                int offset_y) const {
    if (!out_bgra || dst_width <= 0 || dst_height <= 0) return;

    const int blocks = std::max(1, std::min(height, TaskPool::instance().threadCount() * 4));
    TaskPool::instance().parallelFor(blocks, [&](int block) {
        const int y0 = height * block / blocks;
        const int y1 = height * (block + 1) / blocks;
        for (int y = y0; y < y1; ++y) {
        int dy = offset_y + y;
        if (dy < 0 || dy >= dst_height) continue;
        const Vec3* src = color.data() + static_cast<size_t>(y) * width;
        unsigned char* dst = out_bgra + (static_cast<size_t>(dy) * dst_width + offset_x) * 4;
        for (int x = 0; x < width; ++x) {
            int dx = offset_x + x;
            if (dx < 0 || dx >= dst_width) {
                dst += 4;
                continue;
            }
            const Vec3& c = src[x];
            dst[0] = toneLookup(c.z * exposure);
            dst[1] = toneLookup(c.y * exposure);
            dst[2] = toneLookup(c.x * exposure);
            dst[3] = 255;
            dst += 4;
        }
        }
    });
}

void Rasterizer::begin(FrameBuffer& fb, const ShadeEnv& env, const Mat4& view, const Mat4& projection) {
    fb_ = &fb;
    env_ = env;
    view_ = view;
    projection_ = projection;
    view_projection_ = projection_ * view_;
    sun_to_light_ = normalize(-env_.sun.direction);
    // GPU 后端：首次使用时初始化，之后每帧按画布尺寸准备渲染目标
    gpu_ready_ = gpuBegin(fb.width, fb.height, env_, view_, projection_);
}

void Rasterizer::end() {
    if (gpu_ready_) gpuEnd();
    fb_ = nullptr;
}

Vec3 Rasterizer::shade(const Vec3& world_pos, const Vec3& normal, const Vec3& albedo_in, const Material& material,
                       float view_distance) const {
    // 地面着色层：直接调制反照率（与地形同一表面，不可能穿模）。
    // 拉近时只在边界带内着色、越靠边界越浓；拉远时过渡为整块着色。
    Vec3 albedo = albedo_in;
    if (material.ground_overlay && env_.overlay.texels && env_.overlay.strength > 0.0f) {
        Vec3 overlay_rgb;
        float coverage = 0.0f;
        float distance = 400.0f;
        float highlight = 0.0f;
        // 拉远时（far_blend≈1）整块着色，用不到距离场 → 省掉一次双线性采样。
        const bool need_distance = env_.overlay.far_blend < 0.995f;
        sampleOverlay(env_.overlay, world_pos, &overlay_rgb, &coverage, need_distance ? &distance : nullptr,
                      env_.overlay.highlight ? &highlight : nullptr);
        if (coverage > 0.002f) {
            // 距离场是有符号的：区内为正、区外为负，0 即边界线。
            // 轮廓内侧 0.5 m 平滑收口，保证叠加层外沿与边界线对齐且不越界。
            const float inside_w = clampf(distance * 2.0f, 0.0f, 1.0f);
            if (inside_w > 0.002f) {
                // 陡坡上按坡度换算成近似的表面距离：d_surface ≈ d_xz / n.y。
                const float slope = std::max(0.30f, std::fabs(normal.y));
                const float surface_distance = std::max(distance, 0.0f) / slope;

                const float band = env_.overlay.band_width > 1e-3f ? env_.overlay.band_width : 1e-3f;
                const float t = clampf(surface_distance / band, 0.0f, 1.0f);
                const float band_w = 1.0f - smoothstepf(t);  // 边界处 1 → 带外 0
                // 覆盖图是预乘 RGBA：RGB 已乘过覆盖度，必须反解出纯色，否则边界处颜色会被
                // 覆盖度的平方稀释（比条带内侧还淡）。透明度由覆盖度与距离场直接决定。
                const Vec3 tint = overlay_rgb * (1.0f / coverage);
                // 靠边界（band_w → 1）时把覆盖度补满：条带最外侧不透明，与边界色带同色无缝。
                const float edge_coverage = coverage + band_w * (1.0f - coverage);
                const float weight = lerpf(band_w, 1.0f, clampf(env_.overlay.far_blend, 0.0f, 1.0f));
                const float k = edge_coverage * inside_w * weight * env_.overlay.strength;
                if (k > 0.002f) albedo = albedo * (1.0f - k) + tint * k;
            }
        }
        if (env_.overlay.highlight && highlight > 0.002f) {
            const float h = clampf(highlight, 0.0f, 1.0f) * 0.55f;
            const Vec3 lit = albedo * 1.45f + env_.overlay.highlight_color * 0.12f;
            const Vec3 clamped(std::min(lit.x, 1.0f), std::min(lit.y, 1.0f), std::min(lit.z, 1.0f));
            albedo = lerp(albedo, clamped, h);
        }
    }

    Vec3 eye_delta = env_.eye - world_pos;
    float dist_to_eye = (view_distance > 0.0f) ? view_distance : length(eye_delta);

    // 距离雾：用有理式近似 1 - exp(-x)（x/(1+x)），误差 < 2%，但省掉每像素一次 expf。
    // 无光照材质也走这段，否则远处覆盖层和地形的雾对不上。
    auto applyFog = [&](const Vec3& c) {
        float fog_x = dist_to_eye * env_.fog_density * 1.13f;
        float fog = fog_x / (1.0f + fog_x);
        return lerp(c, env_.fog_color, clampf(fog, 0.0f, 0.85f));
    };
    if (material.unlit) return applyFog(albedo);

    // 顶点法线都是单位向量，透视插值后的长度误差只有 1~2%，这里直接用插值结果，
    // 省掉软光栅里最贵的每像素 normalize（sqrt + 3 次除法）。
    Vec3 n = normal;
    if (dot(n, eye_delta) < 0.0f) n = -n;  // 双面着色：翻转与否只看符号

    const bool want_specular = material.specular > 0.0f;
    Vec3 to_eye = want_specular ? eye_delta * (1.0f / std::max(length(eye_delta), 1e-5f)) : Vec3(0.0f);

    // Hemispheric ambient.
    Vec3 ambient = lerp(env_.ambient_ground, env_.ambient_sky, n.y * 0.5f + 0.5f);
    Vec3 lighting = ambient;

    const float raw_ndl = dot(n, sun_to_light_);
    const float ndl = clampf((raw_ndl + 0.25f) / 1.25f, 0.0f, 1.0f);
    lighting += env_.sun.color * (env_.sun.intensity * ndl);

    Vec3 specular(0.0f);
    if (want_specular && raw_ndl > 0.0f) {
        Vec3 half_vec = normalize(sun_to_light_ + to_eye);
        float spec = std::pow(std::max(0.0f, dot(n, half_vec)), material.shininess);
        specular += env_.sun.color * (spec * material.specular * env_.sun.intensity);
    }

    for (size_t i = 0; i < env_.lights.size(); ++i) {
        const Light& light = env_.lights[i];
        const float radius = std::max(light.radius, 1e-3f);
        const float atten = std::max(light.attenuation, 0.05f);
        Vec3 delta = light.position - world_pos;
        Vec3 l(0.0f, 1.0f, 0.0f);
        float falloff = 0.0f;
        float spot_factor = 1.0f;
        if (light.type == LightType::Directional) {
            // 定向光源：有效范围为沿传播方向的胶囊体，距离取到胶囊轴线的最近距离。
            const float dir_len = length(light.direction);
            const Vec3 dir = dir_len > 1e-5f ? light.direction * (1.0f / dir_len) : Vec3(0.0f, -1.0f, 0.0f);
            const float cap_radius = directionalLightCapRadius(radius);
            const float axis_len = std::max(0.0f, radius - cap_radius);
            const float proj = clampf(dot(world_pos - light.position, dir), 0.0f, axis_len);
            const Vec3 closest = light.position + dir * proj;
            const float cap_dist = length(world_pos - closest);
            if (cap_dist >= cap_radius) continue;
            falloff = std::pow(std::max(0.0f, 1.0f - cap_dist / cap_radius), atten);
            l = dir * -1.0f;
        } else {
            // 先用平方距离筛掉范围外的光源，避免每个像素都做一次 sqrt。
            float dist2 = dot(delta, delta);
            if (dist2 > radius * radius || dist2 < 1e-10f) continue;
            float dist = std::sqrt(dist2);
            l = delta * (1.0f / dist);
            falloff = light.physical ? physicalIlluminance(1.0f, dist, radius, light.source_radius)
                                     : std::pow(std::max(0.0f, 1.0f - dist / radius), atten);
            if (light.type == LightType::Spot) {
                const float dir_len = length(light.direction);
                const Vec3 dir = dir_len > 1e-5f ? light.direction * (1.0f / dir_len) : Vec3(0.0f, -1.0f, 0.0f);
                const float half_angle = clampf(light.cone_angle, 1.0f, 89.0f) * kDegToRad;
                const float cos_outer = std::cos(half_angle);
                const float cos_inner = std::cos(light.physical ? std::min(half_angle - 0.001f, light.inner_cone * kDegToRad) : half_angle * 0.75f);
                const float cos_theta = dot(-l, dir);
                spot_factor = smoothstepf((cos_theta - cos_outer) / std::max(1e-4f, cos_inner - cos_outer));
            }
        }
        float lambert = clampf((dot(n, l) + 0.25f) / 1.25f, 0.0f, 1.0f);
        const float weight = light.intensity * falloff * spot_factor;
        lighting += light.color * (weight * lambert);
        if (want_specular && weight > 0.0f) {
            Vec3 half_vec = normalize(l + to_eye);
            float spec = std::pow(std::max(0.0f, dot(n, half_vec)), material.shininess);
            specular += light.color * (spec * material.specular * weight);
        }
    }

    Vec3 result = applyFog(albedo * lighting + specular);
    return result;
}

Rasterizer::ClipVertex Rasterizer::makeClipVertex(const Vec3& p, const Vec3& n, const Vec3& c) const {
    ClipVertex v;
    v.clip = view_projection_ * Vec4(p, 1.0f);
    v.world_pos = p;
    v.world_normal = n;
    v.color = c;
    return v;
}

void Rasterizer::drawMesh(const Mesh& world_mesh, const Material& material) {
    if (!fb_ || world_mesh.indices.empty()) return;

    if (gpu_ready_) {
        gpuDrawMesh(world_mesh, material);
        return;
    }

    if (material.wireframe) {
        for (size_t i = 0; i + 2 < world_mesh.indices.size(); i += 3) {
            const Vertex& a = world_mesh.vertices[world_mesh.indices[i]];
            const Vertex& b = world_mesh.vertices[world_mesh.indices[i + 1]];
            const Vertex& c = world_mesh.vertices[world_mesh.indices[i + 2]];
            drawLine(a.position, b.position, material.albedo, material.alpha);
            drawLine(b.position, c.position, material.albedo, material.alpha);
            drawLine(c.position, a.position, material.albedo, material.alpha);
        }
        return;
    }

    const size_t triangle_count = world_mesh.indices.size() / 3;
    queue_.clear();
    queue_.reserve(triangle_count);

    // 1) 顶点变换 + 裁剪，把结果登记进队列（附带屏幕 y 范围用于条带剔除）。
    //    大地形有 3 万个三角形，这一步在重负载视角下能占好几毫秒，因此按三角形分块并行；
    //    各线程写自己的队列再按顺序拼接，绘制顺序与串行完全一致（半透明混合结果不变）。
    const int threads = TaskPool::instance().threadCount();
    if (threads > 1 && triangle_count >= 4096) {
        if (static_cast<int>(thread_queues_.size()) < threads) thread_queues_.resize(static_cast<size_t>(threads));
        for (int t = 0; t < threads; ++t) {
            thread_queues_[static_cast<size_t>(t)].clear();
            thread_queues_[static_cast<size_t>(t)].reserve(triangle_count / static_cast<size_t>(threads) + 64);
        }

        TaskPool::instance().parallelFor(threads, [&](int thread) {
            const size_t begin = triangle_count * static_cast<size_t>(thread) / static_cast<size_t>(threads);
            const size_t end = triangle_count * static_cast<size_t>(thread + 1) / static_cast<size_t>(threads);
            std::vector<QueuedTriangle>& out = thread_queues_[static_cast<size_t>(thread)];
            for (size_t tri = begin; tri < end; ++tri) {
                const size_t i = tri * 3;
                const Vertex& a = world_mesh.vertices[world_mesh.indices[i]];
                const Vertex& b = world_mesh.vertices[world_mesh.indices[i + 1]];
                const Vertex& c = world_mesh.vertices[world_mesh.indices[i + 2]];
                Vec3 ca = material.use_vertex_color ? a.color : material.albedo;
                Vec3 cb = material.use_vertex_color ? b.color : material.albedo;
                Vec3 cc = material.use_vertex_color ? c.color : material.albedo;
                clipTriangle(makeClipVertex(a.position, a.normal, ca), makeClipVertex(b.position, b.normal, cb),
                             makeClipVertex(c.position, c.normal, cc), out);
            }
        });

        for (int t = 0; t < threads; ++t) {
            const auto& part = thread_queues_[static_cast<size_t>(t)];
            queue_.insert(queue_.end(), part.begin(), part.end());
        }
    } else {
        for (size_t i = 0; i + 2 < world_mesh.indices.size(); i += 3) {
            const Vertex& a = world_mesh.vertices[world_mesh.indices[i]];
            const Vertex& b = world_mesh.vertices[world_mesh.indices[i + 1]];
            const Vertex& c = world_mesh.vertices[world_mesh.indices[i + 2]];
            Vec3 ca = material.use_vertex_color ? a.color : material.albedo;
            Vec3 cb = material.use_vertex_color ? b.color : material.albedo;
            Vec3 cc = material.use_vertex_color ? c.color : material.albedo;
            clipTriangle(makeClipVertex(a.position, a.normal, ca), makeClipVertex(b.position, b.normal, cb),
                         makeClipVertex(c.position, c.normal, cc), queue_);
        }
    }

    if (queue_.empty()) return;

    // 2) 多线程：按屏幕水平条带光栅化。条带互不重叠，因此不需要任何锁。
    const int bands = std::max(1, std::min(fb_->height, TaskPool::instance().threadCount() * 2));
    if (bands <= 1 || queue_.size() < 512) {
        for (const QueuedTriangle& tri : queue_) {
            rasterizeTriangle(tri.v[0], tri.v[1], tri.v[2], material);
        }
        return;
    }

    TaskPool::instance().parallelFor(bands, [this, bands, &material](int band) {
        const int y0 = fb_->height * band / bands;
        const int y1 = fb_->height * (band + 1) / bands;
        for (const QueuedTriangle& tri : queue_) {
            if (tri.y_max < y0 || tri.y_min >= y1) continue;
            rasterizeTriangle(tri.v[0], tri.v[1], tri.v[2], material, y0, y1);
        }
    });
}

void Rasterizer::drawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    if (!fb_ || base_mesh.indices.empty() || instances.empty()) return;
    if (gpu_ready_) {
        gpuDrawInstancedMesh(base_mesh, instances);
        return;
    }
    // CPU 回退路径：逐实例烘焙顶点后按常规网格绘制。
    for (const MeshInstance& inst : instances) {
        Mesh transformed;
        if (inst.use_model_matrix) {
            transformed.vertices.resize(base_mesh.vertices.size());
            transformed.indices = base_mesh.indices;
            transformed.revision = base_mesh.revision;
            for (size_t v = 0; v < base_mesh.vertices.size(); ++v) {
                Vertex vertex = base_mesh.vertices[v];
                vertex.position = inst.model_matrix.transformPoint(base_mesh.vertices[v].position);
                vertex.normal = core::normalize(inst.model_matrix.transformVector(base_mesh.vertices[v].normal));
                transformed.vertices[v] = vertex;
            }
        } else {
            transformed = base_mesh.transformed(inst.position, inst.rotation, inst.scale);
        }
        Material mat;
        mat.albedo = inst.albedo;
        mat.specular = inst.specular;
        mat.shininess = inst.shininess;
        mat.unlit = inst.unlit;
        mat.use_vertex_color = false;
        mat.double_sided = true;
        drawMesh(transformed, mat);
    }
}

void Rasterizer::clipTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                              std::vector<QueuedTriangle>& out) {
    // 快速剔除：整个三角形都在某个裁剪面外侧时直接丢掉，
    // 免去逐面 Sutherland-Hodgman（掠射视角下大部分三角形都是这种情况）。
    const float eps = 1e-4f;
    if (a.clip.w <= eps && b.clip.w <= eps && c.clip.w <= eps) return;
    if (a.clip.x - a.clip.w > 0.0f && b.clip.x - b.clip.w > 0.0f && c.clip.x - c.clip.w > 0.0f) return;
    if (a.clip.x + a.clip.w < 0.0f && b.clip.x + b.clip.w < 0.0f && c.clip.x + c.clip.w < 0.0f) return;
    if (a.clip.y - a.clip.w > 0.0f && b.clip.y - b.clip.w > 0.0f && c.clip.y - c.clip.w > 0.0f) return;
    if (a.clip.y + a.clip.w < 0.0f && b.clip.y + b.clip.w < 0.0f && c.clip.y + c.clip.w < 0.0f) return;
    if (a.clip.z + a.clip.w < 0.0f && b.clip.z + b.clip.w < 0.0f && c.clip.z + c.clip.w < 0.0f) return;

    ClipVertex buf0[8];
    ClipVertex buf1[8];
    buf0[0] = a;
    buf0[1] = b;
    buf0[2] = c;
    int count = 3;

    auto lerpVertex = [](const ClipVertex& v0, const ClipVertex& v1, float t) {
        ClipVertex r;
        r.clip = Vec4(lerpf(v0.clip.x, v1.clip.x, t), lerpf(v0.clip.y, v1.clip.y, t),
                      lerpf(v0.clip.z, v1.clip.z, t), lerpf(v0.clip.w, v1.clip.w, t));
        r.world_pos = lerp(v0.world_pos, v1.world_pos, t);
        r.world_normal = lerp(v0.world_normal, v1.world_normal, t);
        r.color = lerp(v0.color, v1.color, t);
        return r;
    };

    // plane_index 0: w > epsilon (points behind the eye stay out)
    // plane_index 1: z + w > 0 (near plane)
    auto clipPlane = [&](ClipVertex* in, int in_count, ClipVertex* out, int plane_index) {
        int out_count = 0;
        auto distance = [plane_index](const ClipVertex& v) {
            return (plane_index == 0) ? (v.clip.w - 1e-4f) : (v.clip.z + v.clip.w);
        };
        for (int i = 0; i < in_count; ++i) {
            const ClipVertex& cur = in[i];
            const ClipVertex& nxt = in[(i + 1) % in_count];
            float d0 = distance(cur);
            float d1 = distance(nxt);
            bool in0 = d0 > 0.0f;
            bool in1 = d1 > 0.0f;
            if (in0) out[out_count++] = cur;
            if (in0 != in1 && out_count < 8) {
                float t = (std::fabs(d0 - d1) < 1e-9f) ? 0.0f : d0 / (d0 - d1);
                out[out_count++] = lerpVertex(cur, nxt, clampf(t, 0.0f, 1.0f));
            }
        }
        return out_count;
    };

    count = clipPlane(buf0, count, buf1, 0);
    if (count < 3) return;
    count = clipPlane(buf1, count, buf0, 1);
    if (count < 3) return;

    for (int i = 1; i + 1 < count; ++i) {
        queueTriangle(buf0[0], buf0[i], buf0[i + 1], out);
    }
}

void Rasterizer::queueTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                               std::vector<QueuedTriangle>& out) {
    QueuedTriangle tri;
    tri.v[0] = a;
    tri.v[1] = b;
    tri.v[2] = c;

    float y_min = 1e30f;
    float y_max = -1e30f;
    for (int i = 0; i < 3; ++i) {
        const float inv_w = 1.0f / tri.v[i].clip.w;
        const float ndc_y = tri.v[i].clip.y * inv_w;
        const float sy = (0.5f - ndc_y * 0.5f) * static_cast<float>(fb_->height);
        y_min = std::min(y_min, sy);
        y_max = std::max(y_max, sy);
    }
    tri.y_min = static_cast<int>(std::floor(y_min));
    tri.y_max = static_cast<int>(std::ceil(y_max));
    out.push_back(tri);
}

void Rasterizer::writePixel(int x, int y, float depth, const Vec3& color, const Material& material) {
    if (x < 0 || y < 0 || x >= fb_->width || y >= fb_->height) return;
    size_t index = static_cast<size_t>(y) * fb_->width + x;
    if (material.depth_test && depth - material.depth_bias >= fb_->depth[index]) return;

    const bool opaque = material.alpha >= 0.999f;
    if (opaque) {
        fb_->color[index] = color;
        if (material.depth_test) fb_->depth[index] = depth;
    } else {
        Vec3& dst = fb_->color[index];
        dst = lerp(dst, color, clampf(material.alpha, 0.0f, 1.0f));
    }
}

void Rasterizer::rasterizeTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                                   const Material& material, int band_y0, int band_y1) {
    float invw[3] = {1.0f / a.clip.w, 1.0f / b.clip.w, 1.0f / c.clip.w};

    float sx[3], sy[3];
    const ClipVertex* verts[3] = {&a, &b, &c};
    for (int i = 0; i < 3; ++i) {
        float ndc_x = verts[i]->clip.x * invw[i];
        float ndc_y = verts[i]->clip.y * invw[i];
        sx[i] = (ndc_x * 0.5f + 0.5f) * fb_->width;
        sy[i] = (0.5f - ndc_y * 0.5f) * fb_->height;
    }

    float area = edgeFunction(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]);
    if (std::fabs(area) < 0.75f) return;  // 不足 1 像素的碎三角形：对画面无贡献，直接丢
    if (!material.double_sided && area > 0.0f) return;  // 单面材质：背面直接剔除（本管线的正面 area<0）
    float inv_area = 1.0f / area;

    int min_x = static_cast<int>(std::floor(std::min(sx[0], std::min(sx[1], sx[2]))));
    int max_x = static_cast<int>(std::ceil(std::max(sx[0], std::max(sx[1], sx[2]))));
    int min_y = static_cast<int>(std::floor(std::min(sy[0], std::min(sy[1], sy[2]))));
    int max_y = static_cast<int>(std::ceil(std::max(sy[0], std::max(sy[1], sy[2]))));
    min_x = std::max(min_x, 0);
    min_y = std::max(min_y, 0);
    max_x = std::min(max_x, fb_->width - 1);
    max_y = std::min(max_y, fb_->height - 1);
    // 并行时每个线程只处理自己那条屏幕带，保证像素不重叠写入。
    if (band_y0 >= 0) min_y = std::max(min_y, band_y0);
    if (band_y1 >= 0) max_y = std::min(max_y, band_y1 - 1);
    if (min_x > max_x || min_y > max_y) return;

    for (int y = min_y; y <= max_y; ++y) {
        float py = static_cast<float>(y) + 0.5f;

        // 先算出这一行真正被三角形覆盖的 x 区间。
        // 掠射视角下（近处地形被拉成细长条）三角形的包围盒可能比它本身大十几倍，
        // 直接按包围盒扫会浪费大量像素测试，这里是软光栅的主要热点。
        float span[3];
        int span_count = 0;
        for (int e = 0; e < 3; ++e) {
            const int i0 = e;
            const int i1 = (e + 1) % 3;
            const float y0 = sy[i0];
            const float y1 = sy[i1];
            if ((py < y0 && py < y1) || (py > y0 && py > y1)) continue;
            const float dy = y1 - y0;
            const float t = (std::fabs(dy) < 1e-6f) ? 0.0f : (py - y0) / dy;
            float x_hit = sx[i0] + (sx[i1] - sx[i0]) * t;
            if (span_count < 3) span[span_count++] = x_hit;
        }
        if (span_count < 2) continue;
        float row_min = span[0];
        float row_max = span[0];
        for (int i = 1; i < span_count; ++i) {
            row_min = std::min(row_min, span[i]);
            row_max = std::max(row_max, span[i]);
        }
        const int row_x0 = std::max(min_x, static_cast<int>(std::floor(row_min)));
        const int row_x1 = std::min(max_x, static_cast<int>(std::ceil(row_max)));
        if (row_x0 > row_x1) continue;

        for (int x = row_x0; x <= row_x1; ++x) {
            float px = static_cast<float>(x) + 0.5f;

            float w0 = edgeFunction(sx[1], sy[1], sx[2], sy[2], px, py) * inv_area;
            float w1 = edgeFunction(sx[2], sy[2], sx[0], sy[0], px, py) * inv_area;
            float w2 = 1.0f - w0 - w1;
            if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f) continue;

            float inv_w_pix = w0 * invw[0] + w1 * invw[1] + w2 * invw[2];
            if (inv_w_pix <= 1e-9f) continue;
            float depth = 1.0f / inv_w_pix;

            size_t index = static_cast<size_t>(y) * fb_->width + x;
            if (material.depth_test && depth - material.depth_bias >= fb_->depth[index]) continue;

            float scale = 1.0f / inv_w_pix;
            Vec3 world_pos = (a.world_pos * (w0 * invw[0]) + b.world_pos * (w1 * invw[1]) +
                              c.world_pos * (w2 * invw[2])) * scale;
            Vec3 normal = (a.world_normal * (w0 * invw[0]) + b.world_normal * (w1 * invw[1]) +
                           c.world_normal * (w2 * invw[2])) * scale;
            Vec3 albedo = (a.color * (w0 * invw[0]) + b.color * (w1 * invw[1]) + c.color * (w2 * invw[2])) * scale;

            Vec3 shaded = shade(world_pos, normal, albedo, material, depth);
            writePixel(x, y, depth, shaded, material);
        }
    }
}

void Rasterizer::drawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha, bool depth_test,
                          float offset_x, float offset_y, float depth_bias, int width_px) {
    if (!fb_) return;
    if (width_px > 1) {
        float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
        if (!projectToScreen(a, &ax, &ay) || !projectToScreen(b, &bx, &by)) {
            drawLine(a, b, color, alpha, depth_test, offset_x, offset_y, depth_bias, 1);
            return;
        }
        const float dx = bx - ax;
        const float dy = by - ay;
        const float len = std::sqrt(dx * dx + dy * dy);
        const float nx = (len > 1e-4f) ? -dy / len : 0.0f;
        const float ny = (len > 1e-4f) ? dx / len : 1.0f;
        for (int k = 0; k < width_px; ++k) {
            const float t = static_cast<float>(k) - static_cast<float>(width_px - 1) * 0.5f;
            drawLine(a, b, color, alpha, depth_test, offset_x + nx * t, offset_y + ny * t, depth_bias, 1);
        }
        return;
    }
    if (gpu_ready_) {
        const float gx = (fb_->width > 0) ? offset_x * 2.0f / static_cast<float>(fb_->width) : 0.0f;
        const float gy = (fb_->height > 0) ? -offset_y * 2.0f / static_cast<float>(fb_->height) : 0.0f;
        gpuDrawLine(a, b, color, alpha, depth_test, gx, gy);
        return;
    }
    ClipVertex va = makeClipVertex(a, Vec3(0.0f, 1.0f, 0.0f), color);
    ClipVertex vb = makeClipVertex(b, Vec3(0.0f, 1.0f, 0.0f), color);

    // Clip the segment against w > eps and z + w > 0 so nothing behind the eye is drawn.
    const Vec4 ca = va.clip;
    const Vec4 cb = vb.clip;
    float t_min = 0.0f;
    float t_max = 1.0f;
    auto clipLinear = [&](float v0, float v1) {
        float delta = v1 - v0;
        if (std::fabs(delta) < 1e-9f) {
            if (v0 <= 0.0f) {
                t_min = 1.0f;
                t_max = 0.0f;
            }
            return;
        }
        float t = -v0 / delta;  // point where the value crosses zero
        if (delta > 0.0f) {
            t_min = std::max(t_min, t);
        } else {
            t_max = std::min(t_max, t);
        }
    };
    clipLinear(ca.w - 1e-4f, cb.w - 1e-4f);
    clipLinear(ca.z + ca.w, cb.z + cb.w);
    if (t_min >= t_max) return;

    auto lerpClip = [&](float t) {
        return Vec4(lerpf(ca.x, cb.x, t), lerpf(ca.y, cb.y, t), lerpf(ca.z, cb.z, t), lerpf(ca.w, cb.w, t));
    };
    va.clip = lerpClip(t_min);
    vb.clip = lerpClip(t_max);

    float inv_a = 1.0f / va.clip.w;
    float inv_b = 1.0f / vb.clip.w;
    float ax = (va.clip.x * inv_a * 0.5f + 0.5f) * fb_->width;
    float ay = (0.5f - va.clip.y * inv_a * 0.5f) * fb_->height;
    float bx = (vb.clip.x * inv_b * 0.5f + 0.5f) * fb_->width;
    float by = (0.5f - vb.clip.y * inv_b * 0.5f) * fb_->height;
    ax += offset_x;
    ay += offset_y;
    bx += offset_x;
    by += offset_y;

    int x0 = static_cast<int>(ax), y0 = static_cast<int>(ay);
    int x1 = static_cast<int>(bx), y1 = static_cast<int>(by);
    int dx = std::abs(x1 - x0), sx_step = (x0 < x1) ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy_step = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0)) + 1;
    int step = 0;

    while (true) {
        float t = (steps > 1) ? static_cast<float>(step) / static_cast<float>(steps - 1) : 0.0f;
        float inv_w = lerpf(inv_a, inv_b, t);
        float depth = (inv_w > 1e-9f) ? 1.0f / inv_w : 1e30f;
        if (x0 >= 0 && y0 >= 0 && x0 < fb_->width && y0 < fb_->height) {
            size_t index = static_cast<size_t>(y0) * fb_->width + x0;
            if (!depth_test || depth - depth_bias < fb_->depth[index]) {
                Vec3& dst = fb_->color[index];
                dst = lerp(dst, color, clampf(alpha, 0.0f, 1.0f));
            }
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx_step; }
        if (e2 <= dx) { err += dx; y0 += sy_step; }
        ++step;
        if (step > steps + 2) break;
    }
}

void Rasterizer::drawPolyline(const std::vector<Vec3>& points, bool closed, const Vec3& color, float alpha,
                              int width_px, float depth_bias) {
    if (!fb_ || points.size() < 2) return;
    if (width_px < 1) width_px = 1;

    const size_t count = points.size();
    const size_t last = closed ? count : count - 1;
    for (size_t i = 0; i < last; ++i) {
        const Vec3& p = points[i];
        const Vec3& q = points[(i + 1) % count];

        // 屏幕空间垂直方向：宽度按像素恒定，不受坡度/朝向影响，远看近看都一样清楚。
        float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
        if (!projectToScreen(p, &ax, &ay) || !projectToScreen(q, &bx, &by)) continue;
        float dx = bx - ax;
        float dy = by - ay;
        float len = std::sqrt(dx * dx + dy * dy);
        if (len < 1e-4f) continue;
        const float nx = -dy / len;
        const float ny = dx / len;

        for (int k = 0; k < width_px; ++k) {
            const float t = static_cast<float>(k) - static_cast<float>(width_px - 1) * 0.5f;
            drawLine(p, q, color, alpha, true, nx * t, ny * t, depth_bias);
        }
    }
}

bool Rasterizer::projectToScreen(const Vec3& world, float* out_x, float* out_y) const {
    Vec4 clip = view_projection_ * Vec4(world, 1.0f);
    if (clip.w <= 1e-4f) return false;
    *out_x = (clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(fb_->width);
    *out_y = (0.5f - clip.y / clip.w * 0.5f) * static_cast<float>(fb_->height);
    return true;
}

void Rasterizer::drawCircleXZ(const Vec3& center, float radius, const Vec3& color, float alpha, int segments,
                              int width_px) {
    if (segments < 3) segments = 3;
    Vec3 prev = center + Vec3(radius, 0.0f, 0.0f);
    for (int i = 1; i <= segments; ++i) {
        float a = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(segments);
        Vec3 cur = center + Vec3(std::cos(a) * radius, 0.0f, std::sin(a) * radius);
        drawLine(prev, cur, color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
        prev = cur;
    }
}

void Rasterizer::drawAabbWire(const Aabb& box, const Vec3& color, float alpha, int width_px) {
    Vec3 c[8] = {
        Vec3(box.min.x, box.min.y, box.min.z), Vec3(box.max.x, box.min.y, box.min.z),
        Vec3(box.max.x, box.min.y, box.max.z), Vec3(box.min.x, box.min.y, box.max.z),
        Vec3(box.min.x, box.max.y, box.min.z), Vec3(box.max.x, box.max.y, box.min.z),
        Vec3(box.max.x, box.max.y, box.max.z), Vec3(box.min.x, box.max.y, box.max.z)};
    const int edges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
                              {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (int i = 0; i < 12; ++i) drawLine(c[edges[i][0]], c[edges[i][1]], color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
}

}  // namespace core
}  // namespace cec
