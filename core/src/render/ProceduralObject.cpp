#include "render/ProceduralObject.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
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

std::string trimSettingText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string escapeSettingString(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out.push_back(c);
    }
    return out;
}

bool parseSettingString(const std::string& raw, std::string* out) {
    const std::string value = trimSettingText(raw);
    if (value.size() < 2 || value.front() != '"' || value.back() != '"') return false;
    std::string result;
    for (size_t i = 1; i + 1 < value.size(); ++i) {
        char c = value[i];
        if (c != '\\') {
            result.push_back(c);
            continue;
        }
        if (i + 1 >= value.size() - 1) return false;
        const char escaped = value[++i];
        if (escaped == 'n') result.push_back('\n');
        else if (escaped == 'r') result.push_back('\r');
        else if (escaped == '\\' || escaped == '"') result.push_back(escaped);
        else return false;
    }
    if (out) *out = std::move(result);
    return true;
}

template <typename T>
bool parseSettingNumber(const std::string& raw, T* out) {
    std::istringstream in(raw);
    T value{};
    if (!(in >> value)) return false;
    if (!(in >> std::ws).eof()) return false;
    if (out) *out = value;
    return true;
}

void appendFlatTriangleUV(Mesh& mesh, const Vec3& a, const Vec3& b, const Vec3& c, const Vec2& ua, const Vec2& ub,
                          const Vec2& uc) {
    const Vec3 raw = cross(b - a, c - a);
    const float len = length(raw);
    if (!(len > 1e-10f) || !std::isfinite(len)) return;
    const Vec3 n = raw / len;
    Vertex va(a, n, Vec3(1.0f));
    Vertex vb(b, n, Vec3(1.0f));
    Vertex vc(c, n, Vec3(1.0f));
    va.uv = ua;
    vb.uv = ub;
    vc.uv = uc;
    mesh.addTriangle(va, vb, vc);
}

struct CubeFace {
    Vec3 origin;
    Vec3 u_axis;
    Vec3 v_axis;
};

const CubeFace kCubeFaces[6] = {
    {Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -1.0f), Vec3(0.0f, 1.0f, 0.0f)},
    {Vec3(-1.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f), Vec3(0.0f, 1.0f, 0.0f)},
    {Vec3(0.0f, 1.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -1.0f)},
    {Vec3(0.0f, -1.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f)},
    {Vec3(0.0f, 0.0f, 1.0f), Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f)},
    {Vec3(0.0f, 0.0f, -1.0f), Vec3(-1.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f)},
};

Vec3 cubeToSphere(const Vec3& p) {
    const float x2 = p.x * p.x;
    const float y2 = p.y * p.y;
    const float z2 = p.z * p.z;
    return Vec3(p.x * std::sqrt(std::max(0.0f, 1.0f - y2 * 0.5f - z2 * 0.5f + y2 * z2 / 3.0f)),
                p.y * std::sqrt(std::max(0.0f, 1.0f - z2 * 0.5f - x2 * 0.5f + z2 * x2 / 3.0f)),
                p.z * std::sqrt(std::max(0.0f, 1.0f - x2 * 0.5f - y2 * 0.5f + x2 * y2 / 3.0f)));
}

struct CubeSphereSpec {
    int subdivisions = 8;
    Vec3 center;
    Vec3 radii = Vec3(0.5f);
    Vec3 noise_offset;
    unsigned int seed = 1;
    float noise_amp = 0.0f;
    float noise_freq = 1.0f;
    float fine_amp = 0.0f;
    float fine_freq = 3.0f;
    bool flat = false;
    bool clamp_positive_x = false;
    float positive_x = 1.0e30f;
    bool clamp_negative_x = false;
    float negative_x = -1.0e30f;
    float cut_flatness = 1.0f;
    float cut_softness = 0.0f;
};

// 立方体球化网格：六个面各自细分，避免 UV 球两极的放射状布线；接缝法线按位置合并。
void appendCubeSphereBody(Mesh& out, const CubeSphereSpec& spec) {
    const int n = std::clamp(spec.subdivisions, 2, 32);
    const size_t first_vertex = out.vertices.size();
    const size_t first_index = out.indices.size();
    const size_t grid_size = static_cast<size_t>(n + 1) * static_cast<size_t>(n + 1);
    auto surface_point = [&](int face_index, float u, float v, Vec2* out_uv) {
        const CubeFace& face = kCubeFaces[face_index];
        const Vec3 cube = face.origin + face.u_axis * u + face.v_axis * v;
        const Vec3 dir = normalize(cubeToSphere(cube));
        float scale = 1.0f;
        if (spec.noise_amp != 0.0f) {
            scale += spec.noise_amp * signedFbm(dir * spec.noise_freq + spec.noise_offset, spec.seed);
        }
        if (spec.fine_amp != 0.0f) {
            scale += spec.fine_amp * signedFbm(dir * spec.fine_freq + spec.noise_offset * 1.7f, spec.seed + 211u);
        }
        Vec3 local(dir.x * spec.radii.x, dir.y * spec.radii.y, dir.z * spec.radii.z);
        local = local * scale;
        const float residual = spec.cut_softness * (1.0f - spec.cut_flatness) * spec.radii.x *
                               signedFbm(dir * 5.3f + spec.noise_offset * 1.3f, spec.seed + 71u);
        if (spec.clamp_positive_x && local.x > spec.positive_x) local.x = spec.positive_x + residual;
        if (spec.clamp_negative_x && local.x < spec.negative_x) local.x = spec.negative_x + residual;
        if (out_uv) {
            const int tile_col = face_index % 3;
            const int tile_row = face_index / 3;
            *out_uv = Vec2((static_cast<float>(tile_col) + (u + 1.0f) * 0.5f) / 3.0f,
                           (static_cast<float>(tile_row) + (1.0f - v) * 0.5f) / 2.0f);
        }
        return spec.center + local;
    };
    for (int face_index = 0; face_index < 6; ++face_index) {
        std::vector<Vec3> positions(grid_size);
        std::vector<Vec2> uvs(grid_size);
        for (int row = 0; row <= n; ++row) {
            const float v = -1.0f + 2.0f * static_cast<float>(row) / static_cast<float>(n);
            for (int col = 0; col <= n; ++col) {
                const float u = -1.0f + 2.0f * static_cast<float>(col) / static_cast<float>(n);
                const size_t index = static_cast<size_t>(row) * static_cast<size_t>(n + 1) + static_cast<size_t>(col);
                positions[index] = surface_point(face_index, u, v, &uvs[index]);
            }
        }
        auto at = [&](int row, int col) {
            return static_cast<size_t>(row) * static_cast<size_t>(n + 1) + static_cast<size_t>(col);
        };
        if (spec.flat) {
            for (int row = 0; row < n; ++row) {
                for (int col = 0; col < n; ++col) {
                    const size_t i00 = at(row, col);
                    const size_t i10 = at(row, col + 1);
                    const size_t i01 = at(row + 1, col);
                    const size_t i11 = at(row + 1, col + 1);
                    appendFlatTriangleUV(out, positions[i00], positions[i10], positions[i11], uvs[i00], uvs[i10],
                                         uvs[i11]);
                    appendFlatTriangleUV(out, positions[i00], positions[i11], positions[i01], uvs[i00], uvs[i11],
                                         uvs[i01]);
                }
            }
        } else {
            const unsigned int face_base = static_cast<unsigned int>(out.vertices.size());
            for (size_t i = 0; i < grid_size; ++i) {
                out.vertices.emplace_back(positions[i], Vec3(0.0f), Vec3(1.0f));
                out.vertices.back().uv = uvs[i];
            }
            for (int row = 0; row < n; ++row) {
                for (int col = 0; col < n; ++col) {
                    const unsigned int a = face_base + static_cast<unsigned int>(at(row, col));
                    const unsigned int b = face_base + static_cast<unsigned int>(at(row, col + 1));
                    const unsigned int d = face_base + static_cast<unsigned int>(at(row + 1, col));
                    const unsigned int c = face_base + static_cast<unsigned int>(at(row + 1, col + 1));
                    out.indices.insert(out.indices.end(), {a, b, c, a, c, d});
                }
            }
        }
    }
    if (spec.flat) return;
    for (size_t i = first_vertex; i < out.vertices.size(); ++i) out.vertices[i].normal = Vec3(0.0f);
    for (size_t i = first_index; i + 2 < out.indices.size(); i += 3) {
        const unsigned int ia = out.indices[i];
        const unsigned int ib = out.indices[i + 1];
        const unsigned int ic = out.indices[i + 2];
        const Vec3 normal = cross(out.vertices[ib].position - out.vertices[ia].position,
                                  out.vertices[ic].position - out.vertices[ia].position);
        out.vertices[ia].normal += normal;
        out.vertices[ib].normal += normal;
        out.vertices[ic].normal += normal;
    }
    std::map<std::tuple<int, int, int>, Vec3> seam_normals;
    auto key_of = [](const Vec3& p) {
        return std::make_tuple(static_cast<int>(std::lround(p.x * 100000.0f)),
                               static_cast<int>(std::lround(p.y * 100000.0f)),
                               static_cast<int>(std::lround(p.z * 100000.0f)));
    };
    for (size_t i = first_vertex; i < out.vertices.size(); ++i) seam_normals[key_of(out.vertices[i].position)] += out.vertices[i].normal;
    for (size_t i = first_vertex; i < out.vertices.size(); ++i) {
        const Vec3& sum = seam_normals[key_of(out.vertices[i].position)];
        const float len = length(sum);
        out.vertices[i].normal = len > 1e-8f ? sum / len : Vec3(0.0f, 1.0f, 0.0f);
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
        const int layers = std::clamp(3 + params.detail / 4, 3, 8);
        const float total_height = 1.42f * params.size * params.height;
        const float half_height =
            total_height / (2.0f + 1.24f * static_cast<float>(std::max(0, layers - 1)));
        const float step = half_height * 1.24f;
        const float base_rx = 0.94f * params.size * params.width;
        const float base_rz = 0.84f * params.size * params.width;
        const int subdivisions = std::clamp(3 + params.detail / 3, 4, 10);
        for (int layer = 0; layer < layers; ++layer) {
            const float t = layers > 1 ? static_cast<float>(layer) / static_cast<float>(layers - 1) : 0.0f;
            const float rx = base_rx * lerpf(1.0f, 0.50f, t) * rng.range(0.92f, 1.07f);
            const float rz = base_rz * lerpf(1.0f, 0.52f, t) * rng.range(0.92f, 1.07f);
            const float ry = half_height * rng.range(0.95f, 1.05f);
            const float cx = rng.range(-1.0f, 1.0f) * base_rx * 0.055f * (0.35f + params.roughness);
            const float cz = rng.range(-1.0f, 1.0f) * base_rz * 0.055f * (0.35f + params.roughness);
            const float cy = half_height + step * static_cast<float>(layer) + rng.range(-0.02f, 0.02f) * half_height;
            CubeSphereSpec spec;
            spec.subdivisions = subdivisions;
            spec.center = Vec3(cx, cy, cz);
            spec.radii = Vec3(rx, ry, rz);
            spec.noise_offset = Vec3(rng.range(-24.0f, 24.0f), rng.range(-24.0f, 24.0f), rng.range(-24.0f, 24.0f));
            spec.seed = seed + static_cast<unsigned int>(layer) * 37u;
            spec.noise_amp = 0.07f + params.roughness * 0.24f;
            spec.noise_freq = 1.25f + params.roughness * 0.90f;
            spec.fine_amp = params.density * 0.06f;
            spec.fine_freq = 3.4f;
            appendCubeSphereBody(mesh, spec);
        }
        return;
    }
    const bool sectioned = params.type == NaturalObjectType::RockSectioned;
    const float rx = (sectioned ? 0.92f : 0.92f) * params.size * params.width * rng.range(0.90f, 1.08f);
    const float rz = 0.82f * params.size * params.width * rng.range(0.88f, 1.08f);
    const float ry = (sectioned ? 0.72f : 0.58f) * params.size * params.height * rng.range(0.93f, 1.07f);
    CubeSphereSpec spec;
    spec.subdivisions = sectioned ? std::clamp(4 + params.detail, 5, 24) : std::clamp(5 + params.detail, 6, 25);
    spec.center = Vec3(0.0f);
    spec.radii = Vec3(rx, ry, rz);
    spec.noise_offset = Vec3(rng.range(-30.0f, 30.0f), rng.range(-30.0f, 30.0f), rng.range(-30.0f, 30.0f));
    spec.seed = seed;
    if (sectioned) {
        const float cut_ratio = clampf(params.cut_ratio, 0.0f, 1.0f);
        const float plane = std::max(rx * 0.08f, rx * (1.0f - cut_ratio * 0.88f));
        spec.noise_amp = 0.12f + params.roughness * 0.32f;
        spec.noise_freq = 1.20f + params.roughness * 0.90f;
        spec.fine_amp = params.density * 0.10f;
        spec.fine_freq = 3.1f + params.roughness * 1.20f;
        spec.clamp_positive_x = true;
        spec.positive_x = plane;
        spec.clamp_negative_x = params.cut_count >= 2;
        spec.negative_x = -plane;
        spec.cut_flatness = clampf(params.cut_flatness, 0.0f, 1.0f);
        spec.cut_softness = 0.10f;
    } else {
        spec.noise_amp = 0.08f + params.roughness * 0.30f;
        spec.noise_freq = 1.10f + params.roughness * 0.90f;
        spec.fine_amp = params.density * 0.10f;
        spec.fine_freq = 3.0f + params.roughness * 1.20f;
    }
    appendCubeSphereBody(mesh, spec);
}

void buildGrass(Mesh& mesh, const NaturalObjectParams& params, unsigned int seed, Random& rng) {
    const bool tall = params.type == NaturalObjectType::GrassTall;
    const int segments = std::clamp(params.detail + 2, 3, 22);
    const int blades = std::max(tall ? 4 : 6, static_cast<int>(std::lround(tall ? 6.0f + 44.0f * params.density
                                                                                 : 12.0f + 58.0f * params.density)));
    const float blade_height = (tall ? 1.04f : 0.62f) * params.height * params.size;
    const float spread = (tall ? 0.24f : 0.42f) * params.width * params.size;
    const float base_width = (tall ? 0.026f : 0.040f) * params.width * params.size;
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
        const float v_scale = height / std::max(width, 0.001f);
        std::vector<Vec3> centers(static_cast<size_t>(segments + 1));
        std::vector<Vec3> side_dirs(static_cast<size_t>(segments + 1));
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
        }
        for (int s = 0; s < segments; ++s) {
            const float t0 = static_cast<float>(s) / static_cast<float>(segments);
            const float t1 = static_cast<float>(s + 1) / static_cast<float>(segments);
            const Vec3& c0 = centers[static_cast<size_t>(s)];
            const Vec3& c1 = centers[static_cast<size_t>(s + 1)];
            const Vec3& d0 = side_dirs[static_cast<size_t>(s)];
            const Vec3& d1 = side_dirs[static_cast<size_t>(s + 1)];
            const Vec3 a = c0 - d0 * half_widths[static_cast<size_t>(s)];
            const Vec3 b = c0 + d0 * half_widths[static_cast<size_t>(s)];
            const Vec3 c = c1 + d1 * half_widths[static_cast<size_t>(s + 1)];
            const Vec3 d = c1 - d1 * half_widths[static_cast<size_t>(s + 1)];
            const Vec2 ua(0.0f, t0 * v_scale);
            const Vec2 ub(1.0f, t0 * v_scale);
            const Vec2 uc(1.0f, t1 * v_scale);
            const Vec2 ud(0.0f, t1 * v_scale);
            appendFlatTriangleUV(mesh, a, b, c, ua, ub, uc);
            appendFlatTriangleUV(mesh, a, c, d, ua, uc, ud);
        }
    }
    (void)seed;
}

void appendTube(Mesh& mesh, const std::vector<Vec3>& points, const std::vector<float>& radii, int sides,
                unsigned int seed) {
    if (points.size() < 2 || points.size() != radii.size()) return;
    sides = std::max(3, sides);
    const size_t count = points.size();
    std::vector<float> distances(count, 0.0f);
    for (size_t i = 1; i < count; ++i) distances[i] = distances[i - 1] + length(points[i] - points[i - 1]);
    const float total_length = distances.back();
    const float circumference = std::max(2.0f * kPi * std::max(radii.front(), 0.001f), 0.001f);
    const unsigned int base_vertex = static_cast<unsigned int>(mesh.vertices.size());
    for (size_t i = 0; i < count; ++i) {
        const size_t prev = i == 0 ? 0 : i - 1;
        const size_t next = i + 1 >= count ? count - 1 : i + 1;
        const Vec3 tangent = normalize(points[next] - points[prev]);
        const Vec3 reference = std::fabs(tangent.y) > 0.92f ? Vec3(0.0f, 0.0f, 1.0f) : Vec3(0.0f, 1.0f, 0.0f);
        const Vec3 u = normalize(cross(reference, tangent));
        const Vec3 v = cross(tangent, u);
        const float radius = std::max(radii[i], 0.0005f);
        const float uv_v = total_length > 1e-6f ? distances[i] / circumference : 0.0f;
        for (int j = 0; j <= sides; ++j) {
            const float angle = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(sides);
            const Vec3 normal = normalize(u * std::cos(angle) + v * std::sin(angle));
            mesh.vertices.emplace_back(points[i] + normal * radius, normal, Vec3(1.0f));
            mesh.vertices.back().uv = Vec2(static_cast<float>(j) / static_cast<float>(sides), uv_v);
        }
    }
    for (size_t i = 0; i + 1 < count; ++i) {
        for (int j = 0; j < sides; ++j) {
            const unsigned int a = base_vertex + static_cast<unsigned int>(i * (sides + 1) + j);
            const unsigned int b = a + 1;
            const unsigned int d = base_vertex + static_cast<unsigned int>((i + 1) * (sides + 1) + j);
            const unsigned int c = d + 1;
            mesh.indices.insert(mesh.indices.end(), {a, b, c, a, c, d});
        }
    }
    (void)seed;
}

Vec3 samplePolyline(const std::vector<Vec3>& points, float t) {
    if (points.empty()) return Vec3(0.0f);
    if (points.size() == 1) return points.front();
    const float clamped = clampf(t, 0.0f, 1.0f) * static_cast<float>(points.size() - 1);
    const int index = std::min(static_cast<int>(clamped), static_cast<int>(points.size()) - 2);
    const float local = clamped - static_cast<float>(index);
    return lerp(points[static_cast<size_t>(index)], points[static_cast<size_t>(index + 1)], local);
}

void appendFoliageBlob(Mesh& mesh, const Vec3& center, const Vec3& radii, int subdivisions,
                       const NaturalObjectParams& params, unsigned int seed) {
    CubeSphereSpec spec;
    spec.subdivisions = subdivisions;
    spec.center = center;
    spec.radii = radii;
    spec.noise_offset = Vec3(11.3f, 6.1f, 2.9f);
    spec.seed = seed;
    spec.noise_amp = 0.16f + params.roughness * 0.24f;
    spec.noise_freq = 1.85f;
    spec.fine_amp = params.density * 0.06f;
    spec.fine_freq = 3.7f;
    spec.flat = true;
    appendCubeSphereBody(mesh, spec);
}

Vec3 randomUnitDirection(Random& rng) {
    const float y = rng.range(-1.0f, 1.0f);
    const float angle = rng.range(0.0f, 2.0f * kPi);
    const float radius = std::sqrt(std::max(0.0f, 1.0f - y * y));
    return Vec3(std::cos(angle) * radius, y, std::sin(angle) * radius);
}

// 追加一张菱形叶片面片：以顶点法线保持叶簇向外朝向，UV 铺满整张面片。
void appendLeafCard(Mesh& mesh, const Vec3& center, const Vec3& normal_hint, const Vec3& direction_hint,
                    float card_length, float card_width) {
    Vec3 normal = length(normal_hint) > 1e-6f ? normalize(normal_hint) : Vec3(0.0f, 1.0f, 0.0f);
    Vec3 leaf_dir = direction_hint - normal * dot(direction_hint, normal);
    if (length(leaf_dir) < 1e-5f) {
        const Vec3 reference = std::fabs(normal.y) < 0.9f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
        leaf_dir = cross(normal, reference);
    }
    leaf_dir = normalize(leaf_dir);
    const Vec3 side = normalize(cross(normal, leaf_dir));
    const Vec3 base = center - leaf_dir * (card_length * 0.5f);
    const Vec3 tip = center + leaf_dir * (card_length * 0.5f);
    const Vec3 left = center - side * (card_width * 0.5f);
    const Vec3 right = center + side * (card_width * 0.5f);
    const unsigned int first = static_cast<unsigned int>(mesh.vertices.size());
    auto add_vertex = [&](const Vec3& position, const Vec2& uv) {
        mesh.vertices.emplace_back(position, normal, Vec3(1.0f));
        mesh.vertices.back().uv = uv;
        mesh.vertices.back().tangent = Vec4(side.x, side.y, side.z, 1.0f);
    };
    add_vertex(base, Vec2(0.5f, 0.0f));
    add_vertex(left, Vec2(0.0f, 0.5f));
    add_vertex(tip, Vec2(0.5f, 1.0f));
    add_vertex(right, Vec2(1.0f, 0.5f));
    mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
}

// 在一个椭球叶簇内分布面片叶片：数量随细节与密度增长，大小与朝向带随机变化。
void appendLeafCluster(Mesh& mesh, const Vec3& center, const Vec3& radii, float leaf_length,
                       const NaturalObjectParams& params, Random& rng) {
    const int leaf_count = std::clamp(
        static_cast<int>(std::lround(14.0f + static_cast<float>(params.detail) * 2.5f + params.density * 45.0f)), 24,
        130);
    const Vec3 safe_radii(std::max(radii.x, 1e-3f), std::max(radii.y, 1e-3f), std::max(radii.z, 1e-3f));
    for (int i = 0; i < leaf_count; ++i) {
        const Vec3 direction = randomUnitDirection(rng);
        const float shell = rng.range(0.62f, 1.0f);
        const Vec3 offset(direction.x * safe_radii.x, direction.y * safe_radii.y, direction.z * safe_radii.z);
        const Vec3 position = center + offset * shell;
        Vec3 normal = normalize(Vec3(direction.x / safe_radii.x, direction.y / safe_radii.y,
                                     direction.z / safe_radii.z));
        normal = normalize(normal + randomUnitDirection(rng) * (0.18f + params.roughness * 0.22f));
        Vec3 tangent = cross(normal, randomUnitDirection(rng));
        if (length(tangent) < 1e-5f) tangent = Vec3(1.0f, 0.0f, 0.0f);
        const float leaf_size = leaf_length * rng.range(0.75f, 1.20f);
        const float leaf_width = leaf_size * rng.range(0.36f, 0.55f);
        appendLeafCard(mesh, position, normal, tangent, leaf_size, leaf_width);
    }
}

const char* leafStyleKey(NaturalLeafStyle style) {
    switch (style) {
        case NaturalLeafStyle::ConvexCanopy: return "convex";
        case NaturalLeafStyle::Cards: return "cards";
        case NaturalLeafStyle::Count: break;
    }
    return "convex";
}

bool leafStyleFromKey(const std::string& key, NaturalLeafStyle* out) {
    if (key == "convex") {
        if (out) *out = NaturalLeafStyle::ConvexCanopy;
        return true;
    }
    if (key == "cards") {
        if (out) *out = NaturalLeafStyle::Cards;
        return true;
    }
    return false;
}

void buildBroadleafTree(Mesh& mesh, const NaturalObjectParams& params, unsigned int seed, Random& rng,
                        unsigned int* bark_index_end) {
    const float total_height = 3.35f * params.size * params.height;
    const float crown_radius = 1.35f * params.size * params.width;
    const float trunk_radius = 0.145f * params.size * params.width;
    const float trunk_height = total_height * 0.40f;
    const float lean_angle = rng.range(0.0f, 2.0f * kPi);
    const float lean = trunk_height * 0.055f * params.roughness;
    const int trunk_segments = std::clamp(3 + params.detail / 2, 4, 14);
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
    appendTube(mesh, trunk_points, trunk_radii, std::clamp(8 + params.detail, 10, 28), seed);
    const int branch_count =
        std::clamp(static_cast<int>(std::lround(3.0f + params.density * 5.0f + params.detail * 0.20f)), 3, 10);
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
        appendTube(mesh, branch_points, branch_radii, std::clamp(5 + params.detail / 3, 5, 11),
                   seed + static_cast<unsigned int>(i * 17 + 3));
        tips.push_back(branch_points.back());
    }
    if (bark_index_end) *bark_index_end = static_cast<unsigned int>(mesh.indices.size());
    const int leaf_subdivisions = std::clamp(2 + params.detail / 3, 3, 6);
    const bool card_leaves = params.leaf_style == NaturalLeafStyle::Cards;
    const float leaf_length = crown_radius * 0.22f;
    auto add_foliage = [&](const Vec3& center, const Vec3& radii, unsigned int blob_seed) {
        if (card_leaves) appendLeafCluster(mesh, center, radii, leaf_length, params, rng);
        else appendFoliageBlob(mesh, center, radii, leaf_subdivisions, params, blob_seed);
    };
    add_foliage(Vec3(0.0f, trunk_height + crown_radius * 0.72f, 0.0f),
                Vec3(crown_radius * 0.64f, crown_radius * 0.48f, crown_radius * 0.62f), seed + 1001u);
    for (size_t i = 0; i < tips.size(); ++i) {
        const float radius = crown_radius * rng.range(0.37f, 0.52f);
        const Vec3 center = tips[i] + Vec3(0.0f, crown_radius * 0.10f, 0.0f);
        add_foliage(center, Vec3(radius, radius * rng.range(0.66f, 0.84f), radius * rng.range(0.85f, 1.06f)),
                    seed + 1100u + static_cast<unsigned int>(i * 41u));
    }
    const int extra_count = std::clamp(1 + params.detail / 3, 1, 4);
    for (int i = 0; i < extra_count; ++i) {
        const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(extra_count) +
                            rng.range(-0.35f, 0.35f);
        const float radial = crown_radius * rng.range(0.28f, 0.54f);
        const Vec3 center(std::cos(angle) * radial, trunk_height + crown_radius * rng.range(0.66f, 0.98f),
                          std::sin(angle) * radial);
        const float radius = crown_radius * rng.range(0.34f, 0.46f);
        add_foliage(center, Vec3(radius, radius * rng.range(0.68f, 0.86f), radius * rng.range(0.86f, 1.05f)),
                    seed + 1500u + static_cast<unsigned int>(i * 59u));
    }
}

void buildShrub(Mesh& mesh, const NaturalObjectParams& params, unsigned int seed, Random& rng,
                unsigned int* bark_index_end) {
    const float total_height = 1.38f * params.size * params.height;
    const float crown_radius = 0.98f * params.size * params.width;
    const float trunk_radius = 0.070f * params.size * params.width;
    const float trunk_height = total_height * 0.34f;
    const float lean_angle = rng.range(0.0f, 2.0f * kPi);
    std::vector<Vec3> trunk_points;
    std::vector<float> trunk_radii;
    const int trunk_segments = std::clamp(2 + params.detail / 2, 3, 10);
    for (int i = 0; i <= trunk_segments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(trunk_segments);
        const Vec3 lean = Vec3(std::cos(lean_angle), 0.0f, std::sin(lean_angle)) *
                          (trunk_height * 0.08f * params.roughness * t * t);
        trunk_points.push_back(lean + Vec3(0.0f, trunk_height * t, 0.0f));
        trunk_radii.push_back(lerpf(trunk_radius, trunk_radius * 0.45f, t) * (i == 0 ? 1.25f : 1.0f));
    }
    appendTube(mesh, trunk_points, trunk_radii, std::clamp(6 + params.detail, 8, 26), seed);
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
        appendTube(mesh, points, radii, 5, seed + static_cast<unsigned int>(i * 19 + 5));
    }
    if (bark_index_end) *bark_index_end = static_cast<unsigned int>(mesh.indices.size());
    const int leaf_subdivisions = std::clamp(2 + params.detail / 3, 3, 6);
    const bool card_leaves = params.leaf_style == NaturalLeafStyle::Cards;
    const float leaf_length = crown_radius * 0.20f;
    auto add_foliage = [&](const Vec3& center, const Vec3& radii, unsigned int blob_seed) {
        if (card_leaves) appendLeafCluster(mesh, center, radii, leaf_length, params, rng);
        else appendFoliageBlob(mesh, center, radii, leaf_subdivisions, params, blob_seed);
    };
    add_foliage(Vec3(0.0f, total_height * 0.55f, 0.0f),
                Vec3(crown_radius * 0.55f, total_height * 0.34f, crown_radius * 0.52f), seed + 2001u);
    const int clusters =
        std::clamp(static_cast<int>(std::lround(4.0f + params.density * 4.0f + params.detail * 0.15f)), 4, 9);
    for (int i = 0; i < clusters; ++i) {
        const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(clusters) + rng.range(-0.3f, 0.3f);
        const float radial = crown_radius * rng.range(0.24f, 0.56f);
        const float height = total_height * rng.range(0.30f, 0.68f);
        const float radius = crown_radius * rng.range(0.34f, 0.46f);
        const Vec3 center(std::cos(angle) * radial, height, std::sin(angle) * radial);
        add_foliage(center, Vec3(radius, radius * rng.range(0.68f, 0.88f), radius * rng.range(0.86f, 1.04f)),
                    seed + 2100u + static_cast<unsigned int>(i * 43u));
    }
}

void buildConiferTree(Mesh& mesh, const NaturalObjectParams& params, unsigned int seed, Random& rng,
                      unsigned int* bark_index_end) {
    const float total_height = 5.0f * params.size * params.height;
    const float crown_radius = 1.18f * params.size * params.width;
    const float trunk_radius = 0.112f * params.size * params.width;
    const float trunk_height = total_height * 0.94f;
    const float lean_angle = rng.range(0.0f, 2.0f * kPi);
    const float lean = trunk_height * 0.018f * params.roughness;
    const int trunk_segments = std::clamp(3 + params.detail / 2, 4, 14);
    std::vector<Vec3> trunk_points(static_cast<size_t>(trunk_segments + 1));
    std::vector<float> trunk_radii(static_cast<size_t>(trunk_segments + 1));
    for (int i = 0; i <= trunk_segments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(trunk_segments);
        const Vec3 push = Vec3(std::cos(lean_angle), 0.0f, std::sin(lean_angle)) * (lean * t * t);
        trunk_points[static_cast<size_t>(i)] = push + Vec3(0.0f, trunk_height * t, 0.0f);
        trunk_radii[static_cast<size_t>(i)] = lerpf(trunk_radius, trunk_radius * 0.20f, t) *
                                              (i == 0 ? 1.28f : 1.0f);
    }
    appendTube(mesh, trunk_points, trunk_radii, std::clamp(8 + params.detail, 10, 28), seed);
    if (bark_index_end) *bark_index_end = static_cast<unsigned int>(mesh.indices.size());
    const int tiers = std::clamp(4 + params.detail / 2, 5, 12);
    const int sides = std::clamp(12 + params.detail, 12, 30);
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
        if (params.leaf_style == NaturalLeafStyle::Cards) {
            const int branches = std::clamp(
                static_cast<int>(std::lround(10.0f + static_cast<float>(params.detail) * 0.8f + params.density * 8.0f)), 10,
                30);
            const int segments = std::clamp(3 + params.detail / 3, 3, 6);
            for (int branch = 0; branch < branches; ++branch) {
                const float theta = 2.0f * kPi * (static_cast<float>(branch) + 0.5f) / static_cast<float>(branches) +
                                    rng.range(-0.22f, 0.22f);
                const float irregular =
                    1.0f + 0.11f * std::sin(3.0f * theta + phase_a) + 0.07f * std::sin(5.0f * theta + phase_b) +
                    0.11f * params.roughness *
                        signedFbm(Vec3(std::cos(theta) * 2.1f, static_cast<float>(tier) * 1.7f, std::sin(theta) * 2.1f),
                                  seed + static_cast<unsigned int>(tier * 29 + 7));
                const float r = radius * irregular;
                const float droop =
                    radius * (0.05f + 0.11f * params.roughness * (0.5f + 0.5f * std::sin(4.0f * theta + phase_a)));
                const Vec3 radial(std::cos(theta), 0.0f, std::sin(theta));
                const Vec3 tangent(-std::sin(theta), 0.0f, std::cos(theta));
                for (int segment = 0; segment < segments; ++segment) {
                    const float u = clampf((static_cast<float>(segment) + rng.range(0.35f, 0.95f)) /
                                               static_cast<float>(segments),
                                           0.12f, 1.0f);
                    const Vec3 base = center_offset + radial * (r * u) +
                                      Vec3(0.0f, lerpf(apex_y, base_y - droop * 0.35f, u), 0.0f);
                    const int leaf_count = params.density > 0.45f ? 3 : 2;
                    for (int leaf = 0; leaf < leaf_count; ++leaf) {
                        const float side_angle =
                            (leaf == 0 ? 1.0f : (leaf == 1 ? -1.0f : 0.0f)) * rng.range(0.25f, 0.75f);
                        const Vec3 leaf_dir =
                            normalize(radial * std::cos(side_angle) + tangent * std::sin(side_angle) +
                                      Vec3(0.0f, -0.12f - 0.10f * params.roughness, 0.0f));
                        Vec3 normal = Vec3(radial.x * 0.30f, 1.0f, radial.z * 0.30f);
                        normal = normalize(normal + randomUnitDirection(rng) * 0.16f);
                        const float card_length = r * rng.range(0.36f, 0.56f);
                        const float card_width = card_length * rng.range(0.40f, 0.62f);
                        const Vec3 leaf_center = base + tangent * (rng.range(-0.10f, 0.10f) * r) +
                                                 radial * (rng.range(-0.04f, 0.06f) * r);
                        appendLeafCard(mesh, leaf_center, normal, leaf_dir, card_length, card_width);
                    }
                }
            }
            continue;
        }
        std::vector<Vec3> base_ring(static_cast<size_t>(sides));
        std::vector<Vec3> mid_ring(static_cast<size_t>(sides));
        std::vector<Vec3> top_ring(static_cast<size_t>(sides));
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
            base_ring[static_cast<size_t>(j)] = center_offset + Vec3(dir_x * r, base_y - droop, dir_z * r);
            mid_ring[static_cast<size_t>(j)] =
                center_offset + Vec3(dir_x * r * 0.54f, lerpf(base_y - droop * 0.3f, apex_y, 0.55f), dir_z * r * 0.54f);
            top_ring[static_cast<size_t>(j)] =
                center_offset + Vec3(dir_x * r * 0.15f, lerpf(base_y - droop * 0.3f, apex_y, 0.86f), dir_z * r * 0.15f);
        }
        const Vec3 apex = center_offset + Vec3(0.0f, apex_y, 0.0f);
        const float slant = std::sqrt(tier_height * tier_height + radius * radius);
        const float circumference = std::max(2.0f * kPi * radius, 0.001f);
        const float v_scale = slant / circumference;
        const float v_mid = 0.55f * v_scale;
        const float v_top = 0.86f * v_scale;
        for (int j = 0; j < sides; ++j) {
            const int next = (j + 1) % sides;
            const float u0 = static_cast<float>(j) / static_cast<float>(sides);
            const float u1 = static_cast<float>(j + 1) / static_cast<float>(sides);
            const Vec2 uv_b0(u0, 0.0f);
            const Vec2 uv_b1(u1, 0.0f);
            const Vec2 uv_m0(u0, v_mid);
            const Vec2 uv_m1(u1, v_mid);
            const Vec2 uv_u0(u0, v_top);
            const Vec2 uv_u1(u1, v_top);
            const Vec2 uv_apex((u0 + u1) * 0.5f, v_scale);
            const Vec3& b0 = base_ring[static_cast<size_t>(j)];
            const Vec3& b1 = base_ring[static_cast<size_t>(next)];
            const Vec3& m0 = mid_ring[static_cast<size_t>(j)];
            const Vec3& m1 = mid_ring[static_cast<size_t>(next)];
            const Vec3& u_top0 = top_ring[static_cast<size_t>(j)];
            const Vec3& u_top1 = top_ring[static_cast<size_t>(next)];
            appendFlatTriangleUV(mesh, b0, m0, m1, uv_b0, uv_m0, uv_m1);
            appendFlatTriangleUV(mesh, b0, m1, b1, uv_b0, uv_m1, uv_b1);
            appendFlatTriangleUV(mesh, m0, u_top0, u_top1, uv_m0, uv_u0, uv_u1);
            appendFlatTriangleUV(mesh, m0, u_top1, m1, uv_m0, uv_u1, uv_m1);
            appendFlatTriangleUV(mesh, u_top0, apex, u_top1, uv_u0, uv_apex, uv_u1);
        }
    }
}

}  // namespace detail_natural_object
using namespace detail_natural_object;

int naturalObjectTypeCount() { return static_cast<int>(NaturalObjectType::Count); }

NaturalObjectCategory naturalObjectCategory(NaturalObjectType type) {
    switch (type) {
        case NaturalObjectType::RockRounded:
        case NaturalObjectType::RockSectioned:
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
        case NaturalObjectType::RockSectioned: return "rock_sectioned";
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
    params.cut_flatness = 0.9f;
    params.cut_ratio = 0.5f;
    params.cut_count = 1;
    params.material_a = "builtin:natural_rock";
    params.material_b.clear();
    switch (type) {
        case NaturalObjectType::RockRounded:
            params.height = 0.66f;
            params.width = 0.84f;
            params.detail = 3;
            params.roughness = 0.34f;
            params.density = 0.42f;
            break;
        case NaturalObjectType::RockSectioned:
            params.height = 0.90f;
            params.width = 0.96f;
            params.detail = 4;
            params.roughness = 0.52f;
            params.density = 0.45f;
            params.cut_flatness = 0.90f;
            params.cut_ratio = 0.52f;
            params.cut_count = 1;
            break;
        case NaturalObjectType::RockLayered:
            params.height = 1.05f;
            params.width = 0.98f;
            params.detail = 4;
            params.roughness = 0.46f;
            params.density = 0.36f;
            break;
        case NaturalObjectType::GrassTuft:
            params.detail = 3;
            params.roughness = 0.46f;
            params.density = 0.64f;
            params.material_a = "builtin:natural_grass";
            break;
        case NaturalObjectType::GrassTall:
            params.height = 1.05f;
            params.width = 0.78f;
            params.detail = 3;
            params.roughness = 0.66f;
            params.density = 0.56f;
            params.material_a = "builtin:natural_grass";
            break;
        case NaturalObjectType::TreeBroadleaf:
            params.height = 1.0f;
            params.width = 1.0f;
            params.detail = 3;
            params.roughness = 0.48f;
            params.density = 0.68f;
            params.material_a = "builtin:natural_leaves";
            params.material_b = "builtin:natural_bark";
            break;
        case NaturalObjectType::TreeConifer:
            params.height = 1.08f;
            params.width = 0.88f;
            params.detail = 3;
            params.roughness = 0.42f;
            params.density = 0.68f;
            params.material_a = "builtin:natural_leaves";
            params.material_b = "builtin:natural_bark";
            break;
        case NaturalObjectType::TreeShrub:
            params.height = 0.82f;
            params.width = 1.0f;
            params.detail = 3;
            params.roughness = 0.56f;
            params.density = 0.64f;
            params.material_a = "builtin:natural_leaves";
            params.material_b = "builtin:natural_bark";
            break;
        case NaturalObjectType::Count:
            break;
    }
    return params;
}

std::string serializeNaturalObjectSettings(const NaturalObjectParams& params, const std::string& object_name) {
    std::ostringstream out;
    out << "# Everything Editor working settings (temporary preview state)\n";
    out << "# Generated by PD Creator; exporting to project writes .pdmesh assets separately.\n";
    out << "package everything_editor;\n\n";
    out << "var type = \"" << escapeSettingString(naturalObjectTypeKey(params.type)) << "\";\n";
    out << "var name = \"" << escapeSettingString(object_name) << "\";\n";
    out << std::setprecision(9);
    out << "var seed = " << params.seed << ";\n";
    out << "var size = " << params.size << ";\n";
    out << "var height = " << params.height << ";\n";
    out << "var width = " << params.width << ";\n";
    out << "var detail = " << params.detail << ";\n";
    out << "var roughness = " << params.roughness << ";\n";
    out << "var density = " << params.density << ";\n";
    out << "var leaf_style = \"" << escapeSettingString(leafStyleKey(params.leaf_style)) << "\";\n";
    out << "var cut_flatness = " << params.cut_flatness << ";\n";
    out << "var cut_ratio = " << params.cut_ratio << ";\n";
    out << "var cut_count = " << params.cut_count << ";\n";
    out << "var material_a = \"" << escapeSettingString(params.material_a) << "\";\n";
    out << "var material_b = \"" << escapeSettingString(params.material_b) << "\";\n";
    return out.str();
}

bool parseNaturalObjectSettings(const std::string& text, NaturalObjectParams* out_params,
                                std::string* out_object_name, std::string* error) {
    if (error) error->clear();
    if (!out_params) {
        if (error) *error = "invalid natural object settings output";
        return false;
    }
    std::map<std::string, std::string> values;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string trimmed = trimSettingText(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;
        if (trimmed.rfind("package ", 0) == 0) continue;
        if (trimmed.rfind("var ", 0) == 0) trimmed = trimSettingText(trimmed.substr(4));
        if (!trimmed.empty() && trimmed.back() == ';') trimmed.pop_back();
        trimmed = trimSettingText(trimmed);
        const size_t equals = trimmed.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = trimSettingText(trimmed.substr(0, equals));
        if (key.empty()) continue;
        values[key] = trimSettingText(trimmed.substr(equals + 1));
    }
    const auto type_it = values.find("type");
    if (type_it == values.end()) {
        if (error) *error = "missing natural object type";
        return false;
    }
    std::string type_key;
    if (!parseSettingString(type_it->second, &type_key)) {
        if (error) *error = "invalid natural object type value";
        return false;
    }
    NaturalObjectType type = NaturalObjectType::Count;
    for (int i = 0; i < naturalObjectTypeCount(); ++i) {
        const auto candidate = static_cast<NaturalObjectType>(i);
        if (type_key == naturalObjectTypeKey(candidate)) {
            type = candidate;
            break;
        }
    }
    if (type == NaturalObjectType::Count) {
        if (error) *error = "unknown natural object type: " + type_key;
        return false;
    }
    NaturalObjectParams params = defaultNaturalObjectParams(type);
    std::string object_name;
    const auto name_it = values.find("name");
    if (name_it != values.end() && !parseSettingString(name_it->second, &object_name)) {
        if (error) *error = "invalid natural object name";
        return false;
    }
    auto read_float = [&](const char* key, float* target) {
        const auto it = values.find(key);
        if (it == values.end()) return true;
        float value = 0.0f;
        if (!parseSettingNumber(it->second, &value) || !std::isfinite(value)) {
            if (error) *error = std::string("invalid numeric setting: ") + key;
            return false;
        }
        *target = value;
        return true;
    };
    auto read_int = [&](const char* key, int* target) {
        const auto it = values.find(key);
        if (it == values.end()) return true;
        int value = 0;
        if (!parseSettingNumber(it->second, &value)) {
            if (error) *error = std::string("invalid integer setting: ") + key;
            return false;
        }
        *target = value;
        return true;
    };
    int parsed_seed = 1;
    if (!read_int("seed", &parsed_seed) || parsed_seed <= 0) {
        if (error && error->empty()) *error = "invalid seed setting";
        return false;
    }
    params.seed = static_cast<unsigned int>(parsed_seed);
    if (!read_float("size", &params.size) || !read_float("height", &params.height) ||
        !read_float("width", &params.width) || !read_float("roughness", &params.roughness) ||
        !read_float("density", &params.density) || !read_float("cut_flatness", &params.cut_flatness) ||
        !read_float("cut_ratio", &params.cut_ratio) || !read_int("detail", &params.detail) ||
        !read_int("cut_count", &params.cut_count)) {
        return false;
    }
    const auto material_a_it = values.find("material_a");
    if (material_a_it != values.end() && !parseSettingString(material_a_it->second, &params.material_a)) {
        if (error) *error = "invalid primary material setting";
        return false;
    }
    const auto material_b_it = values.find("material_b");
    if (material_b_it != values.end() && !parseSettingString(material_b_it->second, &params.material_b)) {
        if (error) *error = "invalid secondary material setting";
        return false;
    }
    const auto leaf_style_it = values.find("leaf_style");
    if (leaf_style_it != values.end()) {
        std::string leaf_style_key;
        NaturalLeafStyle parsed_leaf_style = NaturalLeafStyle::ConvexCanopy;
        if (!parseSettingString(leaf_style_it->second, &leaf_style_key) ||
            !leafStyleFromKey(leaf_style_key, &parsed_leaf_style)) {
            if (error) *error = "invalid leaf style setting";
            return false;
        }
        params.leaf_style = parsed_leaf_style;
    }
    params.size = clampf(params.size, 0.15f, 6.0f);
    params.height = clampf(params.height, 0.25f, 3.0f);
    params.width = clampf(params.width, 0.25f, 3.0f);
    params.detail = std::clamp(params.detail, 1, 20);
    params.roughness = clampf(params.roughness, 0.0f, 1.0f);
    params.density = clampf(params.density, 0.0f, 1.0f);
    params.cut_flatness = clampf(params.cut_flatness, 0.0f, 1.0f);
    params.cut_ratio = clampf(params.cut_ratio, 0.0f, 1.0f);
    params.cut_count = std::clamp(params.cut_count, 1, 2);
    *out_params = std::move(params);
    if (out_object_name) *out_object_name = std::move(object_name);
    return true;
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
    const NaturalObjectParams defaults = defaultNaturalObjectParams(params.type);
    const bool tree = naturalObjectCategory(params.type) == NaturalObjectCategory::Tree;
    params.seed = params.seed ? params.seed : 1u;
    params.size = clampf(params.size, 0.15f, 6.0f);
    params.height = clampf(params.height, 0.25f, 3.0f);
    params.width = clampf(params.width, 0.25f, 3.0f);
    params.detail = std::clamp(params.detail, 1, 20);
    params.roughness = clampf(params.roughness, 0.0f, 1.0f);
    params.density = clampf(params.density, 0.0f, 1.0f);
    params.cut_flatness = clampf(params.cut_flatness, 0.0f, 1.0f);
    params.cut_ratio = clampf(params.cut_ratio, 0.0f, 1.0f);
    params.cut_count = std::clamp(params.cut_count, 1, 2);
    if (params.leaf_style < NaturalLeafStyle::ConvexCanopy || params.leaf_style >= NaturalLeafStyle::Count) {
        if (error) *error = "invalid leaf style";
        return false;
    }
    if (params.material_a.empty()) params.material_a = defaults.material_a;
    if (tree && params.material_b.empty()) params.material_b = defaults.material_b;
    Mesh mesh;
    Random rng(params.seed * 2654435761u + static_cast<unsigned int>(params.type) * 1013904223u + 0x9e3779b9u);
    unsigned int bark_index_end = 0;
    switch (params.type) {
        case NaturalObjectType::RockRounded:
        case NaturalObjectType::RockSectioned:
        case NaturalObjectType::RockLayered:
            buildRock(mesh, params, params.seed, rng);
            break;
        case NaturalObjectType::GrassTuft:
        case NaturalObjectType::GrassTall:
            buildGrass(mesh, params, params.seed, rng);
            break;
        case NaturalObjectType::TreeBroadleaf:
            buildBroadleafTree(mesh, params, params.seed, rng, &bark_index_end);
            break;
        case NaturalObjectType::TreeConifer:
            buildConiferTree(mesh, params, params.seed, rng, &bark_index_end);
            break;
        case NaturalObjectType::TreeShrub:
            buildShrub(mesh, params, params.seed, rng, &bark_index_end);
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
            !std::isfinite(vertex.normal.y) || !std::isfinite(vertex.normal.z) ||
            !std::isfinite(vertex.uv.x) || !std::isfinite(vertex.uv.y)) {
            if (error) *error = "natural object generated non-finite geometry";
            return false;
        }
    }
    MeshAsset asset;
    asset.mesh = std::move(mesh);
    asset.has_uv = true;
    if (tree) {
        if (bark_index_end == 0 || bark_index_end >= asset.mesh.indices.size()) {
            if (error) *error = "natural tree generated invalid bark or foliage ranges";
            return false;
        }
        MaterialSlot bark_slot;
        bark_slot.material_id = params.material_b;
        MaterialSlot foliage_slot;
        foliage_slot.material_id = params.material_a;
        asset.materials.push_back(std::move(bark_slot));
        asset.materials.push_back(std::move(foliage_slot));
        asset.slot_ids.push_back("natural_bark");
        asset.slot_ids.push_back("natural_foliage");
        asset.parts.push_back({0u, bark_index_end, 0u});
        asset.parts.push_back({bark_index_end, static_cast<unsigned int>(asset.mesh.indices.size()) - bark_index_end,
                               1u});
    } else {
        MaterialSlot slot;
        slot.material_id = params.material_a;
        asset.materials.push_back(std::move(slot));
        asset.slot_ids.push_back("natural_surface");
        asset.parts.push_back({0u, static_cast<unsigned int>(asset.mesh.indices.size()), 0u});
    }
    auto validated = makeMeshAsset(std::move(asset), error);
    if (!validated) return false;
    *out = *validated;
    return true;
}

}  // namespace core
}  // namespace cec
