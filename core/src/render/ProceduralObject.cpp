#include "render/ProceduralObject.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "render/Mesh.h"
#include "scene/MaterialSlot.h"

namespace cec {
namespace core {
namespace detail_natural_object {

struct Random {
    unsigned int state = 1;

    explicit Random(unsigned int seed) : state(seed ? seed : 1u) {}

    unsigned int next() {
        unsigned int x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }

    float unit() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
    float range(float lo, float hi) { return lo + (hi - lo) * unit(); }
};

Vec3 clampColor(const Vec3& c) {
    return Vec3(clampf(c.x, 0.0f, 1.0f), clampf(c.y, 0.0f, 1.0f), clampf(c.z, 0.0f, 1.0f));
}

Vec3 linearColor(const Vec3& c) { return decodeColor(clampColor(c)); }

Vec3 shadeColor(const Vec3& c, float factor) { return clampColor(c * factor); }

unsigned int mixHash(unsigned int h) {
    h ^= h >> 16;
    h *= 0x7feb352dU;
    h ^= h >> 15;
    h *= 0x846ca68bU;
    h ^= h >> 16;
    return h;
}

float hash01(int x, int y, int z, unsigned int seed) {
    unsigned int h = seed;
    h ^= static_cast<unsigned int>(x) * 0x9e3779b1U;
    h ^= static_cast<unsigned int>(y) * 0x85ebca77U;
    h ^= static_cast<unsigned int>(z) * 0xc2b2ae3dU;
    return static_cast<float>(mixHash(h) >> 8) * (1.0f / 16777216.0f);
}

float valueNoise(const Vec3& p, unsigned int seed) {
    const int ix = static_cast<int>(std::floor(p.x));
    const int iy = static_cast<int>(std::floor(p.y));
    const int iz = static_cast<int>(std::floor(p.z));
    const float fx = smoothstepf(p.x - static_cast<float>(ix));
    const float fy = smoothstepf(p.y - static_cast<float>(iy));
    const float fz = smoothstepf(p.z - static_cast<float>(iz));
    const float c000 = hash01(ix, iy, iz, seed);
    const float c100 = hash01(ix + 1, iy, iz, seed);
    const float c010 = hash01(ix, iy + 1, iz, seed);
    const float c110 = hash01(ix + 1, iy + 1, iz, seed);
    const float c001 = hash01(ix, iy, iz + 1, seed);
    const float c101 = hash01(ix + 1, iy, iz + 1, seed);
    const float c011 = hash01(ix, iy + 1, iz + 1, seed);
    const float c111 = hash01(ix + 1, iy + 1, iz + 1, seed);
    const float x00 = lerpf(c000, c100, fx);
    const float x10 = lerpf(c010, c110, fx);
    const float x01 = lerpf(c001, c101, fx);
    const float x11 = lerpf(c011, c111, fx);
    return lerpf(lerpf(x00, x10, fy), lerpf(x01, x11, fy), fz);
}

float signedFbm(const Vec3& p, unsigned int seed) {
    float value = valueNoise(p, seed) * 0.56f;
    value += valueNoise(p * 2.03f + Vec3(17.1f, 3.7f, 29.3f), seed + 131u) * 0.28f;
    value += valueNoise(p * 4.07f + Vec3(5.3f, 31.1f, 11.9f), seed + 977u) * 0.14f;
    return value * 2.0f - 1.0f;
}

Vec3 rotateY(const Vec3& v, float angle) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return Vec3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}

void appendFlatTriangle(Mesh& mesh, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& ca, const Vec3& cb,
                        const Vec3& cc) {
    const Vec3 raw = cross(b - a, c - a);
    const float len = length(raw);
    if (!(len > 1e-10f) || !std::isfinite(len)) return;
    const Vec3 n = raw / len;
    mesh.addTriangle(Vertex(a, n, ca), Vertex(b, n, cb), Vertex(c, n, cc));
}

// 生成并追加一个经噪声扰动的椭球体，供岩石、叶团与树冠复用。
void appendEllipsoidBody(Mesh& out, const Vec3& center, const Vec3& radii, int segments, int rings,
                         const Vec3& noise_offset, unsigned int seed, float noise_amp, float noise_freq, bool flat) {
    segments = std::max(3, segments);
    rings = std::max(2, rings);
    Mesh temporary;
    temporary.vertices.reserve(static_cast<size_t>(rings + 1) * segments);
    for (int r = 0; r <= rings; ++r) {
        const float v = static_cast<float>(r) / static_cast<float>(rings);
        const float phi = v * kPi;
        const float sp = std::sin(phi);
        const float cp = std::cos(phi);
        for (int s = 0; s < segments; ++s) {
            const float theta = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
            const Vec3 dir(sp * std::cos(theta), cp, sp * std::sin(theta));
            const float n = signedFbm(dir * noise_freq + noise_offset, seed);
            const float scale = 1.0f + noise_amp * n;
            const Vec3 position = Vec3(dir.x * radii.x, dir.y * radii.y, dir.z * radii.z) * scale + center;
            temporary.vertices.emplace_back(position, dir, Vec3(1.0f));
        }
    }
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < segments; ++s) {
            const unsigned int a = static_cast<unsigned int>(r * segments + s);
            const unsigned int b = static_cast<unsigned int>(r * segments + (s + 1) % segments);
            const unsigned int c = static_cast<unsigned int>((r + 1) * segments + (s + 1) % segments);
            const unsigned int d = static_cast<unsigned int>((r + 1) * segments + s);
            if (r == 0) {
                temporary.indices.insert(temporary.indices.end(), {a, c, d});
            } else if (r == rings - 1) {
                temporary.indices.insert(temporary.indices.end(), {a, b, c});
            } else {
                temporary.indices.insert(temporary.indices.end(), {a, b, c, a, c, d});
            }
        }
    }
    for (Vertex& vertex : temporary.vertices) vertex.normal = Vec3(0.0f);
    for (size_t i = 0; i + 2 < temporary.indices.size(); i += 3) {
        const unsigned int ia = temporary.indices[i];
        const unsigned int ib = temporary.indices[i + 1];
        const unsigned int ic = temporary.indices[i + 2];
        if (ia >= temporary.vertices.size() || ib >= temporary.vertices.size() ||
            ic >= temporary.vertices.size()) {
            continue;
        }
        const Vec3 normal = cross(temporary.vertices[ib].position - temporary.vertices[ia].position,
                                  temporary.vertices[ic].position - temporary.vertices[ia].position);
        temporary.vertices[ia].normal += normal;
        temporary.vertices[ib].normal += normal;
        temporary.vertices[ic].normal += normal;
    }
    for (Vertex& vertex : temporary.vertices) {
        const float len = length(vertex.normal);
        vertex.normal = len > 1e-8f ? vertex.normal / len : Vec3(0.0f, 1.0f, 0.0f);
    }
    if (flat) {
        for (size_t i = 0; i + 2 < temporary.indices.size(); i += 3) {
            const Vertex& a = temporary.vertices[temporary.indices[i]];
            const Vertex& b = temporary.vertices[temporary.indices[i + 1]];
            const Vertex& c = temporary.vertices[temporary.indices[i + 2]];
            appendFlatTriangle(out, a.position, b.position, c.position, Vec3(1.0f), Vec3(1.0f), Vec3(1.0f));
        }
        return;
    }
    const unsigned int base = static_cast<unsigned int>(out.vertices.size());
    for (const Vertex& vertex : temporary.vertices) out.vertices.push_back(vertex);
    for (unsigned int index : temporary.indices) out.indices.push_back(base + index);
}

void colorRockVertices(Mesh& mesh, size_t first_vertex, const NaturalObjectParams& params, unsigned int seed,
                       float brightness) {
    const Vec3 base = linearColor(params.color_a);
    const Vec3 accent = linearColor(params.color_b);
    const Vec3 noise_offset(7.3f, 1.7f, 4.9f);
    for (size_t i = first_vertex; i < mesh.vertices.size(); ++i) {
        Vertex& vertex = mesh.vertices[i];
        const float n = signedFbm(vertex.position * 2.7f + noise_offset, seed);
        Vec3 color = base * (0.82f + 0.24f * clampf(n * 0.5f + 0.5f, 0.0f, 1.0f));
        const float upward = smoothstepf((vertex.normal.y - 0.02f) / 0.78f);
        const float patch = clampf(signedFbm(vertex.position * 3.4f + noise_offset, seed + 313u) * 0.55f + 0.5f,
                                   0.0f, 1.0f);
        const float moss = clampf(upward * params.density * 1.75f * (0.42f + 0.78f * patch), 0.0f, 1.0f);
        color = lerp(color, accent * (0.74f + 0.38f * patch), moss * 0.9f);
        vertex.color = shadeColor(color, brightness);
    }
}

void shiftToGround(Mesh& mesh) {
    if (mesh.vertices.empty()) return;
    float minimum = std::numeric_limits<float>::max();
    for (const Vertex& vertex : mesh.vertices) minimum = std::min(minimum, vertex.position.y);
    if (!std::isfinite(minimum)) return;
    for (Vertex& vertex : mesh.vertices) vertex.position.y -= minimum;
}

void buildRock(Mesh& mesh, const NaturalObjectParams& params, unsigned int seed, Random& rng) {
    if (params.type == NaturalObjectType::RockLayered) {
        const int layers = std::clamp(3 + params.detail / 2, 3, 6);
        const float total_height = 1.42f * params.size * params.height;
        const float half_height =
            total_height / (2.0f + 1.24f * static_cast<float>(std::max(0, layers - 1)));
        const float step = half_height * 1.24f;
        const float base_rx = 0.94f * params.size * params.width;
        const float base_rz = 0.84f * params.size * params.width;
        for (int layer = 0; layer < layers; ++layer) {
            const float t = layers > 1 ? static_cast<float>(layer) / static_cast<float>(layers - 1) : 0.0f;
            const float rx = base_rx * lerpf(1.0f, 0.50f, t) * rng.range(0.92f, 1.07f);
            const float rz = base_rz * lerpf(1.0f, 0.52f, t) * rng.range(0.92f, 1.07f);
            const float ry = half_height * rng.range(0.95f, 1.05f);
            const float cx = rng.range(-1.0f, 1.0f) * base_rx * 0.055f * (0.35f + params.roughness);
            const float cz = rng.range(-1.0f, 1.0f) * base_rz * 0.055f * (0.35f + params.roughness);
            const float cy = half_height + step * static_cast<float>(layer) + rng.range(-0.02f, 0.02f) * half_height;
            const int segments = std::clamp(12 + params.detail * 3, 14, 30);
            const int rings = std::clamp(5 + params.detail / 2, 5, 8);
            const Vec3 offset(rng.range(-24.0f, 24.0f), rng.range(-24.0f, 24.0f), rng.range(-24.0f, 24.0f));
            const size_t first_vertex = mesh.vertices.size();
            appendEllipsoidBody(mesh, Vec3(cx, cy, cz), Vec3(rx, ry, rz), segments, rings, offset, seed + layer * 37u,
                                0.07f + params.roughness * 0.24f, 1.25f + params.roughness * 0.9f, false);
            const float brightness = (layer % 2 == 0 ? 1.0f : 0.88f) * lerpf(0.94f, 1.04f, t);
            colorRockVertices(mesh, first_vertex, params, seed + layer * 53u, brightness);
        }
        shiftToGround(mesh);
        return;
    }
    const bool jagged = params.type == NaturalObjectType::RockJagged;
    const float rx = (jagged ? 0.90f : 0.92f) * params.size * params.width * rng.range(0.90f, 1.08f);
    const float rz = (jagged ? 0.82f : 0.82f) * params.size * params.width * rng.range(0.88f, 1.08f);
    const float ry = (jagged ? 0.68f : 0.58f) * params.size * params.height * rng.range(0.93f, 1.07f);
    const int segments = jagged ? std::clamp(7 + params.detail * 3, 9, 24) : std::clamp(12 + params.detail * 5, 16, 40);
    const int rings = jagged ? std::clamp(5 + params.detail * 2, 7, 14) : std::clamp(6 + params.detail * 3, 8, 24);
    const Vec3 offset(rng.range(-30.0f, 30.0f), rng.range(-30.0f, 30.0f), rng.range(-30.0f, 30.0f));
    const float amp = jagged ? 0.16f + params.roughness * 0.48f : 0.06f + params.roughness * 0.28f;
    const float freq = jagged ? 1.35f + params.roughness * 1.2f : 1.05f + params.roughness * 1.4f;
    const size_t first_vertex = mesh.vertices.size();
    appendEllipsoidBody(mesh, Vec3(0.0f), Vec3(rx, ry, rz), segments, rings, offset, seed, amp, freq, jagged);
    colorRockVertices(mesh, first_vertex, params, seed, 1.0f);
    shiftToGround(mesh);
}

void buildGrass(Mesh& mesh, const NaturalObjectParams& params, unsigned int seed, Random& rng) {
    const bool tall = params.type == NaturalObjectType::GrassTall;
    const int segments = std::clamp(params.detail + 2, 3, 7);
    const int blades = std::max(tall ? 4 : 6, static_cast<int>(std::lround(tall ? 6.0f + 44.0f * params.density
                                                                                 : 12.0f + 58.0f * params.density)));
    const float blade_height = (tall ? 1.04f : 0.62f) * params.height * params.size;
    const float spread = (tall ? 0.24f : 0.42f) * params.width * params.size;
    const float base_width = (tall ? 0.026f : 0.040f) * params.width * params.size;
    const Vec3 root_color = linearColor(params.color_a);
    const Vec3 tip_color = linearColor(params.color_b);
    const Vec3 accent_color = linearColor(params.color_c);
    const float accent_chance = (tall ? 0.10f : 0.07f) + params.density * 0.06f;
    for (int blade = 0; blade < blades; ++blade) {
        const float root_angle = rng.range(0.0f, 2.0f * kPi);
        const float root_radius = spread * std::sqrt(rng.unit());
        const Vec3 root(std::cos(root_angle) * root_radius, 0.0f, std::sin(root_angle) * root_radius);
        const float azimuth = root_angle + rng.range(-0.75f, 0.75f);
        const Vec3 outward(std::cos(azimuth), 0.0f, std::sin(azimuth));
        const Vec3 lateral(-std::sin(azimuth), 0.0f, std::cos(azimuth));
        const float height = blade_height * rng.range(0.62f, tall ? 1.20f : 1.12f);
        const float bend = height * params.roughness * (tall ? 0.66f : 0.56f) * rng.range(0.35f, 0.92f);
        const float width = base_width * rng.range(0.72f, 1.38f);
        const float twist = rng.range(-0.85f, 0.85f);
        const float phase = rng.range(0.0f, 2.0f * kPi);
        const float brightness = rng.range(0.86f, 1.14f);
        const bool accent = rng.unit() < accent_chance;
        std::vector<Vec3> centers(static_cast<size_t>(segments + 1));
        std::vector<Vec3> side_dirs(static_cast<size_t>(segments + 1));
        std::vector<Vec3> colors(static_cast<size_t>(segments + 1));
        std::vector<float> half_widths(static_cast<size_t>(segments + 1));
        for (int s = 0; s <= segments; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(segments);
            const float y = height * t * (1.0f - 0.10f * t);
            const float wave = std::sin(t * kPi * 1.25f + phase) * bend * 0.16f * t;
            centers[static_cast<size_t>(s)] = root + Vec3(0.0f, y, 0.0f) + outward * (bend * t * t) + lateral * wave;
            const Vec3 base_side(-std::sin(azimuth), 0.0f, std::cos(azimuth));
            side_dirs[static_cast<size_t>(s)] = rotateY(base_side, twist * t);
            half_widths[static_cast<size_t>(s)] =
                width * (1.0f - 0.94f * std::pow(t, 1.25f)) * (0.5f + 0.08f * std::sin(t * kPi));
            Vec3 color = lerp(root_color, tip_color, std::pow(t, 0.85f));
            if (accent) color = lerp(color, accent_color, smoothstepf(t * t) * 0.86f);
            colors[static_cast<size_t>(s)] = shadeColor(color, brightness);
        }
        for (int s = 0; s < segments; ++s) {
            const Vec3& c0 = centers[static_cast<size_t>(s)];
            const Vec3& c1 = centers[static_cast<size_t>(s + 1)];
            const Vec3& d0 = side_dirs[static_cast<size_t>(s)];
            const Vec3& d1 = side_dirs[static_cast<size_t>(s + 1)];
            const Vec3 a = c0 - d0 * half_widths[static_cast<size_t>(s)];
            const Vec3 b = c0 + d0 * half_widths[static_cast<size_t>(s)];
            const Vec3 c = c1 + d1 * half_widths[static_cast<size_t>(s + 1)];
            const Vec3 d = c1 - d1 * half_widths[static_cast<size_t>(s + 1)];
            const Vec3& ca = colors[static_cast<size_t>(s)];
            const Vec3& cb = colors[static_cast<size_t>(s + 1)];
            appendFlatTriangle(mesh, a, b, c, ca, ca, cb);
            appendFlatTriangle(mesh, a, c, d, ca, cb, cb);
        }
    }
    (void)seed;
}

void appendTube(Mesh& mesh, const std::vector<Vec3>& points, const std::vector<float>& radii, int sides,
                const Vec3& base_color, const Vec3& tip_color, unsigned int seed) {
    if (points.size() < 2 || points.size() != radii.size()) return;
    sides = std::max(3, sides);
    const size_t count = points.size();
    const unsigned int base_vertex = static_cast<unsigned int>(mesh.vertices.size());
    for (size_t i = 0; i < count; ++i) {
        const size_t prev = i == 0 ? 0 : i - 1;
        const size_t next = i + 1 >= count ? count - 1 : i + 1;
        const Vec3 tangent = normalize(points[next] - points[prev]);
        const Vec3 reference = std::fabs(tangent.y) > 0.92f ? Vec3(0.0f, 0.0f, 1.0f) : Vec3(0.0f, 1.0f, 0.0f);
        const Vec3 u = normalize(cross(reference, tangent));
        const Vec3 v = cross(tangent, u);
        const float t = count > 1 ? static_cast<float>(i) / static_cast<float>(count - 1) : 0.0f;
        const float brightness = 0.86f + 0.22f * valueNoise(points[i] * 4.7f, seed + static_cast<unsigned int>(i));
        const Vec3 color = shadeColor(lerp(base_color, tip_color, t), brightness);
        const float radius = std::max(radii[i], 0.0005f);
        for (int j = 0; j < sides; ++j) {
            const float angle = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(sides);
            const Vec3 normal = normalize(u * std::cos(angle) + v * std::sin(angle));
            mesh.vertices.emplace_back(points[i] + normal * radius, normal, color);
        }
    }
    for (size_t i = 0; i + 1 < count; ++i) {
        for (int j = 0; j < sides; ++j) {
            const unsigned int a = base_vertex + static_cast<unsigned int>(i * sides + j);
            const unsigned int b = base_vertex + static_cast<unsigned int>(i * sides + (j + 1) % sides);
            const unsigned int c = base_vertex + static_cast<unsigned int>((i + 1) * sides + (j + 1) % sides);
            const unsigned int d = base_vertex + static_cast<unsigned int>((i + 1) * sides + j);
            mesh.indices.insert(mesh.indices.end(), {a, b, c, a, c, d});
        }
    }
}

Vec3 samplePolyline(const std::vector<Vec3>& points, float t) {
    if (points.empty()) return Vec3(0.0f);
    if (points.size() == 1) return points.front();
    const float clamped = clampf(t, 0.0f, 1.0f) * static_cast<float>(points.size() - 1);
    const int index = std::min(static_cast<int>(clamped), static_cast<int>(points.size()) - 2);
    const float local = clamped - static_cast<float>(index);
    return lerp(points[static_cast<size_t>(index)], points[static_cast<size_t>(index + 1)], local);
}

void appendFoliageBlob(Mesh& mesh, const Vec3& center, const Vec3& radii, int segments, int rings,
                       const NaturalObjectParams& params, unsigned int seed, float noise_amp, float brightness) {
    const Vec3 leaf_a = linearColor(params.color_a);
    const Vec3 leaf_b = linearColor(params.color_b);
    const Vec3 noise_offset(11.3f, 6.1f, 2.9f);
    const size_t first_vertex = mesh.vertices.size();
    appendEllipsoidBody(mesh, center, radii, segments, rings, noise_offset, seed, noise_amp, 1.85f, true);
    for (size_t i = first_vertex; i < mesh.vertices.size(); ++i) {
        Vertex& vertex = mesh.vertices[i];
        const float n = signedFbm(vertex.position * 2.2f + noise_offset, seed + 71u) * 0.5f + 0.5f;
        const float top = center.y > 0.0f
                              ? clampf((vertex.position.y - (center.y - radii.y)) / std::max(radii.y * 2.0f, 0.001f),
                                       0.0f, 1.0f)
                              : 0.5f;
        const float mix_value = clampf(0.18f + n * 0.38f + top * 0.42f, 0.0f, 1.0f);
        Vec3 color = lerp(leaf_a, leaf_b, mix_value);
        color = shadeColor(color, brightness * (0.84f + 0.26f * top));
        vertex.color = shadeColor(color, 0.96f);
    }
}

void buildBroadleafTree(Mesh& mesh, const NaturalObjectParams& params, unsigned int seed, Random& rng) {
    const float total_height = 3.35f * params.size * params.height;
    const float crown_radius = 1.35f * params.size * params.width;
    const float trunk_radius = 0.145f * params.size * params.width;
    const float trunk_height = total_height * 0.40f;
    const Vec3 bark = linearColor(params.color_c);
    const float lean_angle = rng.range(0.0f, 2.0f * kPi);
    const float lean = trunk_height * 0.055f * params.roughness;
    const int trunk_segments = 3 + params.detail;
    std::vector<Vec3> trunk_points(static_cast<size_t>(trunk_segments + 1));
    std::vector<float> trunk_radii(static_cast<size_t>(trunk_segments + 1));
    const float phase = rng.range(0.0f, 2.0f * kPi);
    for (int i = 0; i <= trunk_segments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(trunk_segments);
        const Vec3 push = Vec3(std::cos(lean_angle), 0.0f, std::sin(lean_angle)) * (lean * t * t);
        const Vec3 sway = Vec3(-std::sin(lean_angle), 0.0f, std::cos(lean_angle)) *
                          (std::sin(t * kPi * 0.9f + phase) * trunk_height * 0.018f * params.roughness);
        trunk_points[static_cast<size_t>(i)] = push + sway + Vec3(0.0f, trunk_height * t, 0.0f);
        trunk_radii[static_cast<size_t>(i)] = lerpf(trunk_radius, trunk_radius * 0.54f, t) *
                                              (i == 0 ? 1.32f : 1.0f);
    }
    appendTube(mesh, trunk_points, trunk_radii, 8 + params.detail * 2, shadeColor(bark, 0.70f), shadeColor(bark, 1.04f),
               seed);
    const int branch_count =
        std::clamp(static_cast<int>(std::lround(3.0f + params.density * 5.0f + params.detail * 0.35f)), 3, 10);
    std::vector<Vec3> tips;
    for (int i = 0; i < branch_count; ++i) {
        const float t0 = clampf(0.56f + 0.38f * (static_cast<float>(i) + 0.5f) / static_cast<float>(branch_count) +
                                    rng.range(-0.04f, 0.04f),
                                0.50f, 0.96f);
        const Vec3 start = samplePolyline(trunk_points, t0);
        const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(branch_count) +
                            rng.range(-0.34f, 0.34f);
        const float length = crown_radius * rng.range(0.58f, 0.94f);
        const float rise = crown_radius * rng.range(0.34f, 0.74f);
        const Vec3 dir = normalize(Vec3(std::cos(angle) * length, rise, std::sin(angle) * length));
        const int branch_segments = 3;
        std::vector<Vec3> branch_points;
        std::vector<float> branch_radii;
        for (int k = 0; k <= branch_segments; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(branch_segments);
            branch_points.push_back(start + dir * (length * t) +
                                    Vec3(0.0f, rise * 0.16f * std::sin(kPi * t), 0.0f));
            branch_radii.push_back(lerpf(trunk_radius * 0.50f, trunk_radius * 0.075f, t));
        }
        appendTube(mesh, branch_points, branch_radii, std::max(5, 5 + params.detail / 2), shadeColor(bark, 0.78f),
                   shadeColor(bark, 0.96f), seed + static_cast<unsigned int>(i * 17 + 3));
        tips.push_back(branch_points.back());
    }
    const int leaf_segments = std::clamp(7 + params.detail, 9, 13);
    const int leaf_rings = std::clamp(4 + params.detail / 2, 5, 7);
    const float leaf_noise = 0.14f + params.roughness * 0.24f;
    appendFoliageBlob(mesh, Vec3(0.0f, trunk_height + crown_radius * 0.72f, 0.0f),
                      Vec3(crown_radius * 0.64f, crown_radius * 0.48f, crown_radius * 0.62f), leaf_segments, leaf_rings,
                      params, seed + 1001u, leaf_noise, 1.04f);
    for (size_t i = 0; i < tips.size(); ++i) {
        const float radius = crown_radius * rng.range(0.37f, 0.52f);
        const Vec3 center = tips[i] + Vec3(0.0f, crown_radius * 0.10f, 0.0f);
        appendFoliageBlob(mesh, center, Vec3(radius, radius * rng.range(0.66f, 0.84f), radius * rng.range(0.85f, 1.06f)),
                          leaf_segments, leaf_rings, params, seed + 1100u + static_cast<unsigned int>(i * 41u),
                          leaf_noise, rng.range(0.93f, 1.08f));
    }
    const int extra_count = std::clamp(1 + params.detail / 2, 1, 4);
    for (int i = 0; i < extra_count; ++i) {
        const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(extra_count) +
                            rng.range(-0.35f, 0.35f);
        const float radial = crown_radius * rng.range(0.28f, 0.54f);
        const Vec3 center(std::cos(angle) * radial, trunk_height + crown_radius * rng.range(0.66f, 0.98f),
                          std::sin(angle) * radial);
        const float radius = crown_radius * rng.range(0.34f, 0.46f);
        appendFoliageBlob(mesh, center, Vec3(radius, radius * rng.range(0.68f, 0.86f), radius * rng.range(0.86f, 1.05f)),
                          leaf_segments, leaf_rings, params, seed + 1500u + static_cast<unsigned int>(i * 59u),
                          leaf_noise, rng.range(0.96f, 1.1f));
    }
}

void buildShrub(Mesh& mesh, const NaturalObjectParams& params, unsigned int seed, Random& rng) {
    const float total_height = 1.38f * params.size * params.height;
    const float crown_radius = 0.98f * params.size * params.width;
    const float trunk_radius = 0.070f * params.size * params.width;
    const float trunk_height = total_height * 0.34f;
    const Vec3 bark = linearColor(params.color_c);
    const float lean_angle = rng.range(0.0f, 2.0f * kPi);
    std::vector<Vec3> trunk_points;
    std::vector<float> trunk_radii;
    const int trunk_segments = 2 + params.detail;
    for (int i = 0; i <= trunk_segments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(trunk_segments);
        const Vec3 lean = Vec3(std::cos(lean_angle), 0.0f, std::sin(lean_angle)) *
                          (trunk_height * 0.08f * params.roughness * t * t);
        trunk_points.push_back(lean + Vec3(0.0f, trunk_height * t, 0.0f));
        trunk_radii.push_back(lerpf(trunk_radius, trunk_radius * 0.45f, t) * (i == 0 ? 1.25f : 1.0f));
    }
    appendTube(mesh, trunk_points, trunk_radii, std::max(6, 6 + params.detail), shadeColor(bark, 0.7f),
               shadeColor(bark, 0.98f), seed);
    const int branch_count = std::clamp(static_cast<int>(std::lround(3.0f + params.density * 2.5f)), 3, 6);
    for (int i = 0; i < branch_count; ++i) {
        const Vec3 start = samplePolyline(trunk_points, 0.55f + 0.35f * static_cast<float>(i) /
                                                                      static_cast<float>(std::max(1, branch_count)));
        const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(branch_count) +
                            rng.range(-0.35f, 0.35f);
        const float length = crown_radius * rng.range(0.38f, 0.58f);
        const float rise = total_height * rng.range(0.18f, 0.32f);
        std::vector<Vec3> points;
        std::vector<float> radii;
        for (int k = 0; k <= 2; ++k) {
            const float t = static_cast<float>(k) / 2.0f;
            points.push_back(start + Vec3(std::cos(angle) * length * t, rise * t, std::sin(angle) * length * t));
            radii.push_back(lerpf(trunk_radius * 0.42f, trunk_radius * 0.10f, t));
        }
        appendTube(mesh, points, radii, 5, shadeColor(bark, 0.76f), shadeColor(bark, 0.94f),
                   seed + static_cast<unsigned int>(i * 19 + 5));
    }
    const int leaf_segments = std::clamp(7 + params.detail, 9, 13);
    const int leaf_rings = std::clamp(4 + params.detail / 2, 5, 7);
    const float leaf_noise = 0.16f + params.roughness * 0.22f;
    appendFoliageBlob(mesh, Vec3(0.0f, total_height * 0.55f, 0.0f),
                      Vec3(crown_radius * 0.55f, total_height * 0.34f, crown_radius * 0.52f), leaf_segments, leaf_rings,
                      params, seed + 2001u, leaf_noise, 1.02f);
    const int clusters =
        std::clamp(static_cast<int>(std::lround(4.0f + params.density * 4.0f + params.detail * 0.3f)), 4, 9);
    for (int i = 0; i < clusters; ++i) {
        const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(clusters) + rng.range(-0.3f, 0.3f);
        const float radial = crown_radius * rng.range(0.24f, 0.56f);
        const float height = total_height * rng.range(0.30f, 0.68f);
        const float radius = crown_radius * rng.range(0.34f, 0.46f);
        const Vec3 center(std::cos(angle) * radial, height, std::sin(angle) * radial);
        appendFoliageBlob(mesh, center, Vec3(radius, radius * rng.range(0.68f, 0.88f), radius * rng.range(0.86f, 1.04f)),
                          leaf_segments, leaf_rings, params, seed + 2100u + static_cast<unsigned int>(i * 43u),
                          leaf_noise, rng.range(0.92f, 1.08f));
    }
}

void buildConiferTree(Mesh& mesh, const NaturalObjectParams& params, unsigned int seed, Random& rng) {
    const float total_height = 5.0f * params.size * params.height;
    const float crown_radius = 1.18f * params.size * params.width;
    const float trunk_radius = 0.112f * params.size * params.width;
    const float trunk_height = total_height * 0.94f;
    const Vec3 bark = linearColor(params.color_c);
    const Vec3 leaf_a = linearColor(params.color_a);
    const Vec3 leaf_b = linearColor(params.color_b);
    const float lean_angle = rng.range(0.0f, 2.0f * kPi);
    const float lean = trunk_height * 0.018f * params.roughness;
    const int trunk_segments = 3 + params.detail;
    std::vector<Vec3> trunk_points(static_cast<size_t>(trunk_segments + 1));
    std::vector<float> trunk_radii(static_cast<size_t>(trunk_segments + 1));
    for (int i = 0; i <= trunk_segments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(trunk_segments);
        const Vec3 push = Vec3(std::cos(lean_angle), 0.0f, std::sin(lean_angle)) * (lean * t * t);
        trunk_points[static_cast<size_t>(i)] = push + Vec3(0.0f, trunk_height * t, 0.0f);
        trunk_radii[static_cast<size_t>(i)] = lerpf(trunk_radius, trunk_radius * 0.20f, t) *
                                              (i == 0 ? 1.28f : 1.0f);
    }
    appendTube(mesh, trunk_points, trunk_radii, 8 + params.detail * 2, shadeColor(bark, 0.68f), shadeColor(bark, 0.98f),
               seed);
    const int tiers = std::clamp(4 + params.detail, 5, 9);
    const int sides = std::clamp(10 + params.detail * 2, 12, 20);
    const float bottom_y = total_height * 0.19f;
    const float top_y = total_height * 0.995f;
    const float tier_height = total_height * 0.30f;
    for (int tier = 0; tier < tiers; ++tier) {
        const float t = tiers > 1 ? static_cast<float>(tier) / static_cast<float>(tiers - 1) : 0.0f;
        const float base_y = bottom_y + (top_y - tier_height - bottom_y) * t;
        const float apex_y = base_y + tier_height * lerpf(1.0f, 0.94f, t);
        const float radius = crown_radius * lerpf(1.0f, 0.30f, t) * rng.range(0.94f, 1.06f);
        const Vec3 center_offset(rng.range(-1.0f, 1.0f) * crown_radius * 0.035f * t, 0.0f,
                                 rng.range(-1.0f, 1.0f) * crown_radius * 0.035f * t);
        const float phase_a = rng.range(0.0f, 2.0f * kPi);
        const float phase_b = rng.range(0.0f, 2.0f * kPi);
        std::vector<Vec3> base_ring(static_cast<size_t>(sides));
        std::vector<Vec3> mid_ring(static_cast<size_t>(sides));
        std::vector<Vec3> top_ring(static_cast<size_t>(sides));
        std::vector<Vec3> colors(static_cast<size_t>(sides * 3));
        for (int j = 0; j < sides; ++j) {
            const float theta = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(sides);
            const float irregular = 1.0f + 0.11f * std::sin(3.0f * theta + phase_a) +
                                    0.07f * std::sin(5.0f * theta + phase_b) +
                                    0.11f * params.roughness *
                                        signedFbm(Vec3(std::cos(theta) * 2.1f, static_cast<float>(tier) * 1.7f,
                                                       std::sin(theta) * 2.1f),
                                                  seed + static_cast<unsigned int>(tier * 29 + 7));
            const float r = radius * irregular;
            const float droop = radius * (0.05f + 0.11f * params.roughness * (0.5f + 0.5f * std::sin(4.0f * theta + phase_a)));
            const float dir_x = std::cos(theta);
            const float dir_z = std::sin(theta);
            base_ring[static_cast<size_t>(j)] =
                center_offset + Vec3(dir_x * r, base_y - droop, dir_z * r);
            mid_ring[static_cast<size_t>(j)] =
                center_offset + Vec3(dir_x * r * 0.54f, lerpf(base_y - droop * 0.3f, apex_y, 0.55f), dir_z * r * 0.54f);
            top_ring[static_cast<size_t>(j)] =
                center_offset + Vec3(dir_x * r * 0.15f, lerpf(base_y - droop * 0.3f, apex_y, 0.86f), dir_z * r * 0.15f);
            const float brightness = 0.86f + 0.24f * hash01(j, tier, 19, seed + 7u);
            const Vec3 c_base = shadeColor(lerp(leaf_a, leaf_b, clampf(0.10f + 0.20f * t + 0.12f * (irregular - 1.0f), 0.0f, 1.0f)), brightness);
            const Vec3 c_mid = shadeColor(lerp(leaf_a, leaf_b, clampf(0.38f + 0.20f * t, 0.0f, 1.0f)), brightness);
            const Vec3 c_top = shadeColor(lerp(leaf_a, leaf_b, clampf(0.68f + 0.22f * t, 0.0f, 1.0f)), brightness);
            colors[static_cast<size_t>(j * 3 + 0)] = c_base;
            colors[static_cast<size_t>(j * 3 + 1)] = c_mid;
            colors[static_cast<size_t>(j * 3 + 2)] = c_top;
        }
        const Vec3 apex = center_offset + Vec3(0.0f, apex_y, 0.0f);
        const Vec3 apex_color = shadeColor(lerp(leaf_a, leaf_b, clampf(0.86f + 0.10f * t, 0.0f, 1.0f)), 1.04f);
        for (int j = 0; j < sides; ++j) {
            const int next = (j + 1) % sides;
            const Vec3& b0 = base_ring[static_cast<size_t>(j)];
            const Vec3& b1 = base_ring[static_cast<size_t>(next)];
            const Vec3& m0 = mid_ring[static_cast<size_t>(j)];
            const Vec3& m1 = mid_ring[static_cast<size_t>(next)];
            const Vec3& u0 = top_ring[static_cast<size_t>(j)];
            const Vec3& u1 = top_ring[static_cast<size_t>(next)];
            const Vec3& cb0 = colors[static_cast<size_t>(j * 3 + 0)];
            const Vec3& cb1 = colors[static_cast<size_t>(next * 3 + 0)];
            const Vec3& cm0 = colors[static_cast<size_t>(j * 3 + 1)];
            const Vec3& cm1 = colors[static_cast<size_t>(next * 3 + 1)];
            const Vec3& cu0 = colors[static_cast<size_t>(j * 3 + 2)];
            const Vec3& cu1 = colors[static_cast<size_t>(next * 3 + 2)];
            appendFlatTriangle(mesh, b0, m0, m1, cb0, cm0, cm1);
            appendFlatTriangle(mesh, b0, m1, b1, cb0, cm1, cb1);
            appendFlatTriangle(mesh, m0, u0, u1, cm0, cu0, cu1);
            appendFlatTriangle(mesh, m0, u1, m1, cm0, cu1, cm1);
            appendFlatTriangle(mesh, u0, apex, u1, cu0, apex_color, cu1);
        }
    }
}

}  // namespace detail_natural_object
using namespace detail_natural_object;

int naturalObjectTypeCount() { return static_cast<int>(NaturalObjectType::Count); }

NaturalObjectCategory naturalObjectCategory(NaturalObjectType type) {
    switch (type) {
        case NaturalObjectType::RockRounded:
        case NaturalObjectType::RockJagged:
        case NaturalObjectType::RockLayered:
            return NaturalObjectCategory::Rock;
        case NaturalObjectType::GrassTuft:
        case NaturalObjectType::GrassTall:
            return NaturalObjectCategory::Grass;
        case NaturalObjectType::TreeBroadleaf:
        case NaturalObjectType::TreeConifer:
        case NaturalObjectType::TreeShrub:
            return NaturalObjectCategory::Tree;
        case NaturalObjectType::Count:
            break;
    }
    return NaturalObjectCategory::Rock;
}

const char* naturalObjectCategoryKey(NaturalObjectCategory category) {
    switch (category) {
        case NaturalObjectCategory::Rock: return "rock";
        case NaturalObjectCategory::Grass: return "grass";
        case NaturalObjectCategory::Tree: return "tree";
    }
    return "rock";
}

const char* naturalObjectTypeKey(NaturalObjectType type) {
    switch (type) {
        case NaturalObjectType::RockRounded: return "rock_rounded";
        case NaturalObjectType::RockJagged: return "rock_jagged";
        case NaturalObjectType::RockLayered: return "rock_layered";
        case NaturalObjectType::GrassTuft: return "grass_tuft";
        case NaturalObjectType::GrassTall: return "grass_tall";
        case NaturalObjectType::TreeBroadleaf: return "tree_broadleaf";
        case NaturalObjectType::TreeConifer: return "tree_conifer";
        case NaturalObjectType::TreeShrub: return "tree_shrub";
        case NaturalObjectType::Count: break;
    }
    return "rock_rounded";
}

NaturalObjectParams defaultNaturalObjectParams(NaturalObjectType type) {
    NaturalObjectParams params;
    params.type = type;
    params.seed = 1;
    params.size = 1.0f;
    params.height = 1.0f;
    params.width = 1.0f;
    params.detail = 3;
    params.roughness = 0.45f;
    params.density = 0.6f;
    switch (type) {
        case NaturalObjectType::RockRounded:
            params.height = 0.66f;
            params.width = 0.84f;
            params.detail = 3;
            params.roughness = 0.34f;
            params.density = 0.42f;
            params.color_a = Vec3(0.53f, 0.51f, 0.47f);
            params.color_b = Vec3(0.27f, 0.38f, 0.20f);
            params.color_c = Vec3(0.36f, 0.35f, 0.33f);
            break;
        case NaturalObjectType::RockJagged:
            params.height = 0.78f;
            params.width = 0.90f;
            params.detail = 2;
            params.roughness = 0.74f;
            params.density = 0.24f;
            params.color_a = Vec3(0.48f, 0.47f, 0.44f);
            params.color_b = Vec3(0.29f, 0.39f, 0.21f);
            params.color_c = Vec3(0.35f, 0.34f, 0.32f);
            break;
        case NaturalObjectType::RockLayered:
            params.height = 1.05f;
            params.width = 0.98f;
            params.detail = 4;
            params.roughness = 0.46f;
            params.density = 0.34f;
            params.color_a = Vec3(0.59f, 0.52f, 0.43f);
            params.color_b = Vec3(0.27f, 0.37f, 0.20f);
            params.color_c = Vec3(0.42f, 0.36f, 0.28f);
            break;
        case NaturalObjectType::GrassTuft:
            params.height = 1.0f;
            params.width = 1.0f;
            params.detail = 3;
            params.roughness = 0.46f;
            params.density = 0.64f;
            params.color_a = Vec3(0.16f, 0.29f, 0.10f);
            params.color_b = Vec3(0.43f, 0.62f, 0.23f);
            params.color_c = Vec3(0.79f, 0.72f, 0.32f);
            break;
        case NaturalObjectType::GrassTall:
            params.height = 1.05f;
            params.width = 0.78f;
            params.detail = 3;
            params.roughness = 0.66f;
            params.density = 0.56f;
            params.color_a = Vec3(0.13f, 0.27f, 0.11f);
            params.color_b = Vec3(0.49f, 0.64f, 0.27f);
            params.color_c = Vec3(0.84f, 0.75f, 0.40f);
            break;
        case NaturalObjectType::TreeBroadleaf:
            params.height = 1.0f;
            params.width = 1.0f;
            params.detail = 3;
            params.roughness = 0.48f;
            params.density = 0.68f;
            params.color_a = Vec3(0.18f, 0.39f, 0.15f);
            params.color_b = Vec3(0.39f, 0.61f, 0.22f);
            params.color_c = Vec3(0.36f, 0.25f, 0.15f);
            break;
        case NaturalObjectType::TreeConifer:
            params.height = 1.08f;
            params.width = 0.88f;
            params.detail = 3;
            params.roughness = 0.42f;
            params.density = 0.68f;
            params.color_a = Vec3(0.09f, 0.27f, 0.18f);
            params.color_b = Vec3(0.25f, 0.48f, 0.26f);
            params.color_c = Vec3(0.33f, 0.23f, 0.15f);
            break;
        case NaturalObjectType::TreeShrub:
            params.height = 0.82f;
            params.width = 1.0f;
            params.detail = 3;
            params.roughness = 0.56f;
            params.density = 0.64f;
            params.color_a = Vec3(0.18f, 0.37f, 0.15f);
            params.color_b = Vec3(0.43f, 0.62f, 0.27f);
            params.color_c = Vec3(0.37f, 0.27f, 0.17f);
            break;
        case NaturalObjectType::Count:
            break;
    }
    return params;
}

bool buildNaturalObjectMesh(const NaturalObjectParams& raw_params, MeshAsset* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        if (error) *error = "invalid natural object output";
        return false;
    }
    *out = MeshAsset();
    NaturalObjectParams params = raw_params;
    if (params.type < NaturalObjectType::RockRounded || params.type >= NaturalObjectType::Count) {
        if (error) *error = "invalid natural object type";
        return false;
    }
    params.seed = params.seed ? params.seed : 1u;
    params.size = clampf(params.size, 0.15f, 6.0f);
    params.height = clampf(params.height, 0.25f, 3.0f);
    params.width = clampf(params.width, 0.25f, 3.0f);
    params.detail = std::clamp(params.detail, 1, 5);
    params.roughness = clampf(params.roughness, 0.0f, 1.0f);
    params.density = clampf(params.density, 0.0f, 1.0f);
    params.color_a = clampColor(params.color_a);
    params.color_b = clampColor(params.color_b);
    params.color_c = clampColor(params.color_c);
    Mesh mesh;
    Random rng(params.seed * 2654435761u + static_cast<unsigned int>(params.type) * 1013904223u + 0x9e3779b9u);
    switch (params.type) {
        case NaturalObjectType::RockRounded:
        case NaturalObjectType::RockJagged:
        case NaturalObjectType::RockLayered:
            buildRock(mesh, params, params.seed, rng);
            break;
        case NaturalObjectType::GrassTuft:
        case NaturalObjectType::GrassTall:
            buildGrass(mesh, params, params.seed, rng);
            break;
        case NaturalObjectType::TreeBroadleaf:
            buildBroadleafTree(mesh, params, params.seed, rng);
            break;
        case NaturalObjectType::TreeConifer:
            buildConiferTree(mesh, params, params.seed, rng);
            break;
        case NaturalObjectType::TreeShrub:
            buildShrub(mesh, params, params.seed, rng);
            break;
        case NaturalObjectType::Count:
            break;
    }
    shiftToGround(mesh);
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        if (error) *error = "natural object generated no geometry";
        return false;
    }
    for (const Vertex& vertex : mesh.vertices) {
        if (!std::isfinite(vertex.position.x) || !std::isfinite(vertex.position.y) ||
            !std::isfinite(vertex.position.z) || !std::isfinite(vertex.normal.x) ||
            !std::isfinite(vertex.normal.y) || !std::isfinite(vertex.normal.z)) {
            if (error) *error = "natural object generated non-finite geometry";
            return false;
        }
    }
    MeshAsset asset;
    asset.mesh = std::move(mesh);
    asset.has_uv = false;
    MaterialSlot slot;
    slot.material_id = "builtin:vertex_color";
    asset.materials.push_back(std::move(slot));
    asset.slot_ids.push_back("natural_vertex_color");
    asset.parts.push_back({0u, static_cast<unsigned int>(asset.mesh.indices.size()), 0u});
    auto validated = makeMeshAsset(std::move(asset), error);
    if (!validated) return false;
    *out = *validated;
    return true;
}

}  // namespace core
}  // namespace cec
