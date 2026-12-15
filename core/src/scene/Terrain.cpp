#include "cec/core/scene/Terrain.h"

#include <cmath>
#include <cstdint>

#include "cec/core/diagnostics/Log.h"

namespace cec {
namespace core {

namespace detail_terrain {

// Palette used to derive terrain vertex colours from height and slope.
const Vec3 kSand(0.72f, 0.64f, 0.45f);
const Vec3 kGrass(0.30f, 0.44f, 0.21f);
const Vec3 kDryGrass(0.46f, 0.46f, 0.26f);
const Vec3 kRock(0.42f, 0.40f, 0.38f);
const Vec3 kSnow(0.90f, 0.92f, 0.95f);

inline Vec3 terrainColor(float height, float slope) {
    const float beach = -18.0f;
    const float meadow = 10.0f;
    const float rocky = 32.0f;
    const float snowy = 52.0f;

    Vec3 color = kSand;
    if (height < beach) {
        color = kSand;
    } else if (height < meadow) {
        color = lerp(kSand, kGrass, smoothstepf((height - beach) / (meadow - beach)));
    } else if (height < rocky) {
        color = lerp(kGrass, kDryGrass, smoothstepf((height - meadow) / (rocky - meadow)));
    } else if (height < snowy) {
        color = lerp(kDryGrass, kRock, smoothstepf((height - rocky) / (snowy - rocky)));
    } else {
        color = lerp(kRock, kSnow, smoothstepf((height - snowy) / 12.0f));
    }

    // Steep faces turn into exposed rock.
    float rockiness = smoothstepf((slope - 0.35f) / 0.45f);
    color = lerp(color, kRock, rockiness);
    return color;
}

}  // namespace detail_terrain
using namespace detail_terrain;

const char* sculptModeName(SculptMode mode) {
    switch (mode) {
        case SculptMode::Raise: return "Raise";
        case SculptMode::Lower: return "Lower";
        case SculptMode::Smooth: return "Smooth";
        case SculptMode::Flatten: return "Flatten";
        case SculptMode::Noise: return "Noise";
    }
    return "Unknown";
}

Terrain::Terrain() = default;

Terrain::~Terrain() { destroy(); }

int Terrain::init(int cells_x, int cells_z, float cell_size) {
    if (cells_x < 2 || cells_z < 2) {
        LOG_FILE_ERROR("terrain init failed, invalid grid {}x{}", cells_x, cells_z);
        return -1;
    }
    cells_x_ = cells_x;
    cells_z_ = cells_z;
    cell_size_ = (cell_size > 0.01f) ? cell_size : 1.0f;
    heights_.assign(static_cast<size_t>(vertsX()) * vertsZ(), 0.0f);
    dirty_ = true;
    ++version_;
    rebuildIfDirty();
    LOG_FILE_INFO("terrain ready {}x{} verts, {}m cells", vertsX(), vertsZ(), cell_size_);
    return 0;
}

int Terrain::destroy() {
    heights_.clear();
    mesh_.clear();
    cells_x_ = 0;
    cells_z_ = 0;
    return 0;
}

void Terrain::reset(float height) {
    std::fill(heights_.begin(), heights_.end(), height);
    dirty_ = true;
    ++version_;
}

void Terrain::generateHills(float amplitude, int seed) {
    uint32_t state = static_cast<uint32_t>(seed) * 747796405u + 2891336453u;
    auto nextFloat = [&state]() {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>((state >> 8) & 0xFFFFFF) / 16777215.0f;
    };

    // A few octaves of value noise sampled on a coarse lattice, bilinearly interpolated.
    const int lattice = 8;
    std::vector<float> layers[3];
    const float frequencies[3] = {1.0f, 2.3f, 4.9f};
    const float amplitudes[3] = {1.0f, 0.45f, 0.2f};

    for (size_t octave = 0; octave < 3; ++octave) {
        int n = lattice * static_cast<int>(frequencies[octave] + 0.5f) + 2;
        layers[octave].resize(static_cast<size_t>(n) * n);
        for (auto& v : layers[octave]) v = nextFloat() * 2.0f - 1.0f;
    }

    auto sampleLayer = [&](size_t octave, float u, float v) {
        int freq = static_cast<int>(frequencies[octave] + 0.5f);
        int n = lattice * freq + 2;
        float fx = u * static_cast<float>(lattice * freq);
        float fz = v * static_cast<float>(lattice * freq);
        int x0 = static_cast<int>(std::floor(fx));
        int z0 = static_cast<int>(std::floor(fz));
        float tx = fx - static_cast<float>(x0);
        float tz = fz - static_cast<float>(z0);
        auto at = [&](int x, int z) {
            x = std::clamp(x, 0, n - 1);
            z = std::clamp(z, 0, n - 1);
            return layers[octave][static_cast<size_t>(z) * n + x];
        };
        float a = lerpf(at(x0, z0), at(x0 + 1, z0), tx);
        float b = lerpf(at(x0, z0 + 1), at(x0 + 1, z0 + 1), tx);
        return lerpf(a, b, tz);
    };

    for (int z = 0; z < vertsZ(); ++z) {
        for (int x = 0; x < vertsX(); ++x) {
            float u = static_cast<float>(x) / static_cast<float>(vertsX() - 1);
            float v = static_cast<float>(z) / static_cast<float>(vertsZ() - 1);
            float h = 0.0f;
            for (size_t o = 0; o < 3; ++o) h += sampleLayer(o, u, v) * amplitudes[o];
            // Flatten the borders a bit so the map has a coastline.
            float edge = std::min(std::min(u, 1.0f - u), std::min(v, 1.0f - v));
            float mask = smoothstepf(edge / 0.12f);
            h = h * amplitude * (0.35f + 0.65f * mask);
            heights_[static_cast<size_t>(z) * vertsX() + x] = h;
        }
    }
    dirty_ = true;
    ++version_;
}

float Terrain::heightAt(int vx, int vz) const {
    vx = std::clamp(vx, 0, vertsX() - 1);
    vz = std::clamp(vz, 0, vertsZ() - 1);
    return heights_[static_cast<size_t>(vz) * vertsX() + vx];
}

void Terrain::setHeightAt(int vx, int vz, float h) {
    if (vx < 0 || vz < 0 || vx >= vertsX() || vz >= vertsZ()) return;
    heights_[static_cast<size_t>(vz) * vertsX() + vx] = h;
    dirty_ = true;
    ++version_;
}

float Terrain::worldHeight(float wx, float wz) const {
    if (heights_.empty()) return 0.0f;
    float gx = (wx + sizeX() * 0.5f) / cell_size_;
    float gz = (wz + sizeZ() * 0.5f) / cell_size_;
    gx = clampf(gx, 0.0f, static_cast<float>(vertsX() - 1) - 1e-4f);
    gz = clampf(gz, 0.0f, static_cast<float>(vertsZ() - 1) - 1e-4f);

    int x0 = static_cast<int>(gx);
    int z0 = static_cast<int>(gz);
    float tx = gx - static_cast<float>(x0);
    float tz = gz - static_cast<float>(z0);
    float h00 = heightAt(x0, z0);
    float h10 = heightAt(x0 + 1, z0);
    float h01 = heightAt(x0, z0 + 1);
    float h11 = heightAt(x0 + 1, z0 + 1);
    // 必须与渲染网格的三角化一致：每格被拆成 (i00,i01,i11) 与 (i00,i11,i10) 两个平面三角形。
    // 之前用双线性插值，陡峭格子上与真正画出来的平面差出好几米，
    // 贴地的覆盖层就会「切进」地形里（穿模）。
    if (tz >= tx) {
        return h00 + (h01 - h00) * tz + (h11 - h01) * tx;
    }
    return h00 + (h10 - h00) * tx + (h11 - h10) * tz;
}

Vec3 Terrain::normalAt(int vx, int vz) const {
    float hl = heightAt(vx - 1, vz);
    float hr = heightAt(vx + 1, vz);
    float hd = heightAt(vx, vz - 1);
    float hu = heightAt(vx, vz + 1);
    return normalize(Vec3(hl - hr, 2.0f * cell_size_, hd - hu));
}

// 任意位置的法线：对顶点法线做双线性插值（渲染网格正是这样逐像素插值的）。
// 直接用最近的网格顶点法线会让贴地物体出现 4 m 见方的明暗块，看起来像折纸。
Vec3 Terrain::normalAtWorld(float wx, float wz) const {
    const float gx = (wx + sizeX() * 0.5f) / cell_size_;
    const float gz = (wz + sizeZ() * 0.5f) / cell_size_;
    const int x0 = static_cast<int>(std::floor(gx));
    const int z0 = static_cast<int>(std::floor(gz));
    const float tx = gx - static_cast<float>(x0);
    const float tz = gz - static_cast<float>(z0);

    const Vec3 n00 = normalAt(x0, z0);
    const Vec3 n10 = normalAt(x0 + 1, z0);
    const Vec3 n01 = normalAt(x0, z0 + 1);
    const Vec3 n11 = normalAt(x0 + 1, z0 + 1);
    return normalize(lerp(lerp(n00, n10, tx), lerp(n01, n11, tx), tz));
}

bool Terrain::raycast(const Ray& ray, Vec3* out_hit) const {
    if (heights_.empty()) return false;

    const float max_distance = std::max(sizeX(), sizeZ()) * 4.0f + 200.0f;
    const float step = cell_size_ * 0.5f;

    float prev_t = 0.0f;
    float prev_diff = ray.origin.y - worldHeight(ray.origin.x, ray.origin.z);

    for (float t = step; t < max_distance; t += step) {
        Vec3 p = ray.origin + ray.dir * t;
        float h = worldHeight(p.x, p.z);
        float diff = p.y - h;
        if (diff <= 0.0f && prev_diff > 0.0f) {
            // Refine with a few bisection steps.
            float lo = prev_t;
            float hi = t;
            for (int i = 0; i < 16; ++i) {
                float mid = (lo + hi) * 0.5f;
                Vec3 pm = ray.origin + ray.dir * mid;
                if (pm.y - worldHeight(pm.x, pm.z) > 0.0f) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
            if (out_hit) *out_hit = ray.origin + ray.dir * hi;
            return true;
        }
        prev_t = t;
        prev_diff = diff;
    }
    return false;
}

int Terrain::sculpt(const Vec3& center, float radius, float strength, SculptMode mode, float flatten_target) {
    if (heights_.empty() || radius <= 0.0f) return 0;

    float gx = (center.x + sizeX() * 0.5f) / cell_size_;
    float gz = (center.z + sizeZ() * 0.5f) / cell_size_;
    float gr = radius / cell_size_;

    int x0 = std::max(0, static_cast<int>(std::floor(gx - gr)));
    int x1 = std::min(vertsX() - 1, static_cast<int>(std::ceil(gx + gr)));
    int z0 = std::max(0, static_cast<int>(std::floor(gz - gr)));
    int z1 = std::min(vertsZ() - 1, static_cast<int>(std::ceil(gz + gr)));

    int modified = 0;
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            float dx = static_cast<float>(x) - gx;
            float dz = static_cast<float>(z) - gz;
            float dist = std::sqrt(dx * dx + dz * dz);
            if (dist > gr) continue;

            float falloff = smoothstepf(1.0f - dist / gr);
            float& h = heights_[static_cast<size_t>(z) * vertsX() + x];

            switch (mode) {
                case SculptMode::Raise:
                    h += strength * falloff;
                    break;
                case SculptMode::Lower:
                    h -= strength * falloff;
                    break;
                case SculptMode::Smooth: {
                    float avg = 0.0f;
                    int nsamples = 0;
                    for (int oz = -1; oz <= 1; ++oz) {
                        for (int ox = -1; ox <= 1; ++ox) {
                            if (ox == 0 && oz == 0) continue;
                            avg += heightAt(x + ox, z + oz);
                            ++nsamples;
                        }
                    }
                    avg /= static_cast<float>(nsamples);
                    float t = clampf(strength * falloff, 0.0f, 1.0f);
                    h = lerpf(h, avg, t);
                    break;
                }
                case SculptMode::Flatten: {
                    float t = clampf(strength * 0.35f * falloff, 0.0f, 1.0f);
                    h = lerpf(h, flatten_target, t);
                    break;
                }
                case SculptMode::Noise: {
                    uint32_t bits = static_cast<uint32_t>(x * 73856093) ^ static_cast<uint32_t>(z * 19349663);
                    bits = bits * 1664525u + 1013904223u;
                    float r = static_cast<float>((bits >> 9) & 0xFFFF) / 65535.0f - 0.5f;
                    h += strength * falloff * r * 2.0f;
                    break;
                }
            }
            ++modified;
        }
    }

    dirty_ = true;
    ++version_;
    return modified;
}

void Terrain::rebuildIfDirty() {
    if (dirty_) rebuild();
}

void Terrain::rebuild() {
    mesh_.clear();
    if (heights_.empty()) {
        dirty_ = false;
        return;
    }

    const int nx = vertsX();
    const int nz = vertsZ();
    const float ox = -sizeX() * 0.5f;
    const float oz = -sizeZ() * 0.5f;

    mesh_.vertices.reserve(static_cast<size_t>(nx) * nz);
    for (int z = 0; z < nz; ++z) {
        for (int x = 0; x < nx; ++x) {
            Vec3 p(ox + static_cast<float>(x) * cell_size_, heights_[static_cast<size_t>(z) * nx + x],
                   oz + static_cast<float>(z) * cell_size_);
            Vec3 n = normalAt(x, z);
            float slope = 1.0f - clampf(n.y, 0.0f, 1.0f);
            mesh_.vertices.push_back(Vertex(p, n, decodeColor(terrainColor(p.y, slope))));
        }
    }

    mesh_.indices.reserve(static_cast<size_t>(cells_x_) * cells_z_ * 6);
    for (int z = 0; z < cells_z_; ++z) {
        for (int x = 0; x < cells_x_; ++x) {
            unsigned int i00 = static_cast<unsigned int>(z * nx + x);
            unsigned int i10 = i00 + 1;
            unsigned int i01 = i00 + static_cast<unsigned int>(nx);
            unsigned int i11 = i01 + 1;
            mesh_.indices.push_back(i00);
            mesh_.indices.push_back(i01);
            mesh_.indices.push_back(i11);
            mesh_.indices.push_back(i00);
            mesh_.indices.push_back(i11);
            mesh_.indices.push_back(i10);
        }
    }

    dirty_ = false;
}

void Terrain::setHeights(const std::vector<float>& heights) {
    if (heights.size() != heights_.size()) return;
    heights_ = heights;
    dirty_ = true;
    ++version_;
}

float Terrain::maxHeight() const {
    float best = 0.0f;
    if (heights_.empty()) return best;
    best = heights_[0];
    for (float h : heights_) best = std::max(best, h);
    return best;
}

float Terrain::minHeight() const {
    float best = 0.0f;
    if (heights_.empty()) return best;
    best = heights_[0];
    for (float h : heights_) best = std::min(best, h);
    return best;
}

}  // namespace core
}  // namespace cec
