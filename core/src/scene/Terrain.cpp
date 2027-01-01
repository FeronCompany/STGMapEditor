#include "scene/Terrain.h"

#include <cmath>
#include <cstdint>

#include "diagnostics/Log.h"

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
        case SculptMode::Steepen: return "Steepen";
        case SculptMode::None: return "None";
    }
    return "Unknown";
}

Terrain::Terrain() = default;

Terrain::~Terrain() { destroy(); }

int Terrain::init(int cells_x, int cells_z, float cell_size) {
    const float step = cell_size > 0.01f ? cell_size : 1.0f;
    return initWithOrigin(cells_x, cells_z, cell_size, -static_cast<float>(cells_x) * step * 0.5f,
                          -static_cast<float>(cells_z) * step * 0.5f);
}

int Terrain::initWithOrigin(int cells_x, int cells_z, float cell_size, float origin_x, float origin_z) {
    if (cells_x < 2 || cells_z < 2) {
        LOG_FILE_ERROR("terrain init failed, invalid grid {}x{}", cells_x, cells_z);
        return -1;
    }
    cells_x_ = cells_x;
    cells_z_ = cells_z;
    cell_size_ = (cell_size > 0.01f) ? cell_size : 1.0f;
    origin_x_ = origin_x;
    origin_z_ = origin_z;
    heights_.assign(static_cast<size_t>(vertsX()) * vertsZ(), 0.0f);
    cell_active_.assign(static_cast<size_t>(cells_x_) * cells_z_, 1);
    dirty_ = true;
    ++version_;
    rebuildIfDirty();
    LOG_FILE_INFO("terrain ready {}x{} verts, {}m cells", vertsX(), vertsZ(), cell_size_);
    return 0;
}

void Terrain::setOrigin(float origin_x, float origin_z) {
    if (origin_x_ == origin_x && origin_z_ == origin_z) return;
    origin_x_ = origin_x;
    origin_z_ = origin_z;
    dirty_ = true;
    ++version_;
}

bool Terrain::expand(int left, int right, int top, int bottom) {
    if (heights_.empty() || cells_x_ < 2 || cells_z_ < 2) return false;
    if (left < 0 || right < 0 || top < 0 || bottom < 0) return false;
    if (left == 0 && right == 0 && top == 0 && bottom == 0) return true;
    const int old_verts_x = cells_x_ + 1;
    const int old_verts_z = cells_z_ + 1;
    const int new_cells_x = cells_x_ + left + right;
    const int new_cells_z = cells_z_ + top + bottom;
    const int new_verts_x = new_cells_x + 1;
    std::vector<float> next(static_cast<size_t>(new_verts_x) * static_cast<size_t>(new_cells_z + 1), 0.0f);
    for (int z = 0; z <= new_cells_z; ++z) {
        const int oz = std::clamp(z - top, 0, old_verts_z - 1);
        for (int x = 0; x <= new_cells_x; ++x) {
            const int ox = std::clamp(x - left, 0, old_verts_x - 1);
            next[static_cast<size_t>(z) * static_cast<size_t>(new_verts_x) + static_cast<size_t>(x)] =
                heights_[static_cast<size_t>(oz) * static_cast<size_t>(old_verts_x) + static_cast<size_t>(ox)];
        }
    }
    std::vector<unsigned char> next_active(static_cast<size_t>(new_cells_x) * static_cast<size_t>(new_cells_z), 1);
    for (int z = 0; z < new_cells_z; ++z) {
        const int old_z = z - top;
        if (old_z < 0 || old_z >= cells_z_) continue;
        for (int x = 0; x < new_cells_x; ++x) {
            const int old_x = x - left;
            if (old_x < 0 || old_x >= cells_x_) continue;
            const size_t source = static_cast<size_t>(old_z) * static_cast<size_t>(cells_x_) + static_cast<size_t>(old_x);
            next_active[static_cast<size_t>(z) * static_cast<size_t>(new_cells_x) + static_cast<size_t>(x)] =
                source < cell_active_.size() ? cell_active_[source] : 1;
        }
    }
    origin_x_ -= static_cast<float>(left) * cell_size_;
    origin_z_ -= static_cast<float>(top) * cell_size_;
    cells_x_ = new_cells_x;
    cells_z_ = new_cells_z;
    heights_ = std::move(next);
    cell_active_ = std::move(next_active);
    dirty_ = true;
    ++version_;
    return true;
}

bool Terrain::shrink(int left, int right, int top, int bottom) {
    if (heights_.empty() || cells_x_ < 2 || cells_z_ < 2) return false;
    if (left < 0 || right < 0 || top < 0 || bottom < 0) return false;
    if (left == 0 && right == 0 && top == 0 && bottom == 0) return true;
    const long long new_cells_x = static_cast<long long>(cells_x_) - left - right;
    const long long new_cells_z = static_cast<long long>(cells_z_) - top - bottom;
    if (new_cells_x < 2 || new_cells_z < 2) return false;
    const int old_verts_x = cells_x_ + 1;
    const int new_verts_x = static_cast<int>(new_cells_x) + 1;
    const int new_verts_z = static_cast<int>(new_cells_z) + 1;
    std::vector<float> next(static_cast<size_t>(new_verts_x) * static_cast<size_t>(new_verts_z), 0.0f);
    for (int z = 0; z < new_verts_z; ++z) {
        const int oz = z + top;
        for (int x = 0; x < new_verts_x; ++x) {
            const int ox = x + left;
            next[static_cast<size_t>(z) * static_cast<size_t>(new_verts_x) + static_cast<size_t>(x)] =
                heights_[static_cast<size_t>(oz) * static_cast<size_t>(old_verts_x) + static_cast<size_t>(ox)];
        }
    }
    const int old_cells_x = cells_x_;
    std::vector<unsigned char> next_active(static_cast<size_t>(new_cells_x) * static_cast<size_t>(new_cells_z), 1);
    for (int z = 0; z < static_cast<int>(new_cells_z); ++z) {
        for (int x = 0; x < static_cast<int>(new_cells_x); ++x) {
            const size_t source =
                static_cast<size_t>(z + top) * static_cast<size_t>(old_cells_x) + static_cast<size_t>(x + left);
            next_active[static_cast<size_t>(z) * static_cast<size_t>(new_cells_x) + static_cast<size_t>(x)] =
                source < cell_active_.size() ? cell_active_[source] : 1;
        }
    }
    origin_x_ += static_cast<float>(left) * cell_size_;
    origin_z_ += static_cast<float>(top) * cell_size_;
    cells_x_ = static_cast<int>(new_cells_x);
    cells_z_ = static_cast<int>(new_cells_z);
    heights_ = std::move(next);
    cell_active_ = std::move(next_active);
    dirty_ = true;
    ++version_;
    return true;
}

bool Terrain::cellActiveAt(int cx, int cz) const {
    if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) return false;
    const size_t index = static_cast<size_t>(cz) * static_cast<size_t>(cells_x_) + static_cast<size_t>(cx);
    return index >= cell_active_.size() || cell_active_[index] != 0;
}

bool Terrain::isWorldCellActive(float wx, float wz) const {
    if (cells_x_ <= 0 || cells_z_ <= 0) return false;
    const int cx = static_cast<int>(std::floor((wx - origin_x_) / cell_size_));
    const int cz = static_cast<int>(std::floor((wz - origin_z_) / cell_size_));
    return cellActiveAt(cx, cz);
}

bool Terrain::setCellActiveMask(const std::vector<unsigned char>& mask) {
    if (mask.size() != static_cast<size_t>(cells_x_) * static_cast<size_t>(cells_z_)) return false;
    std::vector<unsigned char> next(mask.size(), 0);
    for (size_t i = 0; i < mask.size(); ++i) next[i] = mask[i] != 0 ? 1 : 0;
    cell_active_ = std::move(next);
    dirty_ = true;
    ++version_;
    return true;
}

void Terrain::setCellsActive(int x0, int z0, int x1, int z1, bool active) {
    if (cells_x_ <= 0 || cells_z_ <= 0) return;
    x0 = std::clamp(x0, 0, cells_x_);
    x1 = std::clamp(x1, 0, cells_x_);
    z0 = std::clamp(z0, 0, cells_z_);
    z1 = std::clamp(z1, 0, cells_z_);
    if (x0 >= x1 || z0 >= z1) return;
    if (cell_active_.size() != static_cast<size_t>(cells_x_) * static_cast<size_t>(cells_z_)) {
        cell_active_.assign(static_cast<size_t>(cells_x_) * static_cast<size_t>(cells_z_), 1);
    }
    const unsigned char value = active ? 1 : 0;
    bool changed = false;
    for (int z = z0; z < z1; ++z) {
        for (int x = x0; x < x1; ++x) {
            unsigned char& cell =
                cell_active_[static_cast<size_t>(z) * static_cast<size_t>(cells_x_) + static_cast<size_t>(x)];
            if (cell == value) continue;
            cell = value;
            changed = true;
        }
    }
    if (!changed) return;
    dirty_ = true;
    ++version_;
}

int Terrain::destroy() {
    heights_.clear();
    cell_active_.clear();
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
    float gx = (wx - origin_x_) / cell_size_;
    float gz = (wz - origin_z_) / cell_size_;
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

// 贴地与物理查询保留双线性插值，不受渲染端的法线滤波影响。
Vec3 Terrain::normalAtWorld(float wx, float wz) const {
    const float gx = (wx - origin_x_) / cell_size_;
    const float gz = (wz - origin_z_) / cell_size_;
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
    bool prev_active = isWorldCellActive(ray.origin.x, ray.origin.z);
    float prev_diff = prev_active ? ray.origin.y - worldHeight(ray.origin.x, ray.origin.z) : 0.0f;

    for (float t = step; t < max_distance; t += step) {
        Vec3 p = ray.origin + ray.dir * t;
        const bool active = isWorldCellActive(p.x, p.z);
        if (!active) {
            prev_active = false;
            prev_t = t;
            continue;
        }
        float h = worldHeight(p.x, p.z);
        float diff = p.y - h;
        if (prev_active && diff <= 0.0f && prev_diff > 0.0f) {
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
        prev_active = true;
        prev_t = t;
        prev_diff = diff;
    }
    return false;
}

int Terrain::sculpt(const Vec3& center, float radius, float strength, SculptMode mode, float flatten_target) {
    if (heights_.empty() || radius <= 0.0f || mode == SculptMode::None) return 0;
    const float anchor_height = mode == SculptMode::Steepen ? worldHeight(center.x, center.z) : 0.0f;

    float gx = (center.x - origin_x_) / cell_size_;
    float gz = (center.z - origin_z_) / cell_size_;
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
                case SculptMode::Steepen: {
                    // 以笔刷中心高度为锚点放大区域内高差，使已有坡面更陡；平坦区域不会被凭空抬高。
                    const float gain = clampf(strength * 0.75f * falloff, 0.0f, 0.12f);
                    h += (h - anchor_height) * gain;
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
    const float ox = origin_x_;
    const float oz = origin_z_;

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
            if (!cellActiveAt(x, z)) continue;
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
