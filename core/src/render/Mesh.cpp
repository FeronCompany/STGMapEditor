#include "render/Mesh.h"

#include <cmath>

#include "diagnostics/Log.h"

namespace cec {
namespace core {

Aabb Mesh::bounds() const {
    Aabb box;
    if (vertices.empty()) {
        box.min = Vec3(0.0f);
        box.max = Vec3(0.0f);
        return box;
    }
    box.min = vertices[0].position;
    box.max = vertices[0].position;
    for (const Vertex& v : vertices) box.grow(v.position);
    return box;
}

Mesh Mesh::transformed(const Vec3& position, float rotation_y_rad, const Vec3& scale) const {
    return transformed(position, Vec3(0.0f, rotation_y_rad, 0.0f), scale);
}

Mesh Mesh::transformed(const Vec3& position, const Vec3& rotation_euler, const Vec3& scale) const {
    return transformed(Mat4::translation(position) * Mat4::rotationEuler(rotation_euler) * Mat4::scaling(scale));
}

float Mesh::normalMatrix(const Mat4& model, Mat4& normal_matrix) {
    Vec3 x = model.transformVector(Vec3(1, 0, 0));
    Vec3 y = model.transformVector(Vec3(0, 1, 0));
    Vec3 z = model.transformVector(Vec3(0, 0, 1));
    normal_matrix = Mat4::scaling(Vec3(0));
    const float scale = std::max({length(x), length(y), length(z)});
    if (!(scale > 0) || !std::isfinite(scale)) return 0;
    x = x / scale;
    y = y / scale;
    z = z / scale;
    const Vec3 columns[] = {cross(y, z), cross(z, x), cross(x, y)};
    const float det = dot(x, columns[0]);
    // 用最大余子式估算相对条件，避免把均匀缩小的模型判为奇异。
    const float cofactor = std::max({length(columns[0]), length(columns[1]), length(columns[2])});
    if (!(std::fabs(det) > 1e-6f * cofactor)) return 0;
    for (int c = 0; c < 3; ++c) {
        const Vec3 column = columns[c] / (det * scale);
        normal_matrix.m[0][c] = column.x;
        normal_matrix.m[1][c] = column.y;
        normal_matrix.m[2][c] = column.z;
    }
    return det < 0 ? -1.0f : 1.0f;
}

static Mesh bakeFlatFaces(const Mesh& mesh, const Mat4& model) {
    Mesh out;
    out.revision = mesh.revision;
    size_t dropped = 0;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        Vertex face[3];
        int count = 0;
        for (; count < 3; ++count) {
            const unsigned int index = mesh.indices[i + count];
            if (index >= mesh.vertices.size()) break;
            face[count] = mesh.vertices[index];
            face[count].position = model.transformPoint(face[count].position);
        }
        if (count != 3) {
            ++dropped;
            continue;
        }
        const Vec3 a = face[1].position - face[0].position;
        const Vec3 b = face[2].position - face[0].position;
        const float scale = std::max(length(a), length(b));
        const Vec3 n = scale > 0 ? cross(a / scale, b / scale) : Vec3();
        if (!(dot(n, n) > 1e-12f)) {
            ++dropped;
            continue;
        }
        const Vec3 normal = normalize(n);
        for (Vertex& v : face) {
            v.normal = normal;
            v.tangent = Vec4(0, 0, 0, 1);
        }
        out.addTriangle(face[0], face[1], face[2]);
    }
    if (dropped) LOG_FILE_WARN("Mesh transform dropped {} invalid or collapsed triangles", dropped);
    return out;
}

Mesh Mesh::transformed(const Mat4& model) const {
    Mat4 normals;
    const float handedness = normalMatrix(model, normals);
    if (!handedness) return bakeFlatFaces(*this, model);
    Mesh out = *this;
    for (Vertex& v : out.vertices) {
        v.position = model.transformPoint(v.position);
        const Vec3 normal = normals.transformVector(v.normal);
        const float len = length(normal);
        v.normal = len > 0 && std::isfinite(len) ? normal / len : Vec3(0, 1, 0);
        if (v.tangent.w == 0) continue;
        const Vec3 t = model.transformVector(v.tangent.xyz());
        const Vec3 projected = t - v.normal * dot(t, v.normal);
        const float tangent_length = length(projected);
        v.tangent = tangent_length > 1e-6f * length(t) && std::isfinite(tangent_length)
            ? Vec4(projected / tangent_length, v.tangent.w * handedness)
            : Vec4(0, 0, 0, 1);
    }
    return out;
}

namespace MeshBuilder {

namespace detail_mesh {
constexpr float kInvSqrt3 = 0.577350269f;
}

Mesh cube() {
    Mesh mesh;
    const Vec3 p[8] = {
        Vec3(-0.5f, -0.5f, -0.5f), Vec3(0.5f, -0.5f, -0.5f), Vec3(0.5f, 0.5f, -0.5f), Vec3(-0.5f, 0.5f, -0.5f),
        Vec3(-0.5f, -0.5f, 0.5f),  Vec3(0.5f, -0.5f, 0.5f),  Vec3(0.5f, 0.5f, 0.5f),  Vec3(-0.5f, 0.5f, 0.5f)};
    const int faces[6][4] = {{4, 5, 6, 7}, {1, 0, 3, 2}, {0, 4, 7, 3}, {5, 1, 2, 6}, {3, 7, 6, 2}, {0, 1, 5, 4}};
    for (int f = 0; f < 6; ++f) {
        Vec3 a = p[faces[f][0]], b = p[faces[f][1]], c = p[faces[f][2]], d = p[faces[f][3]];
        Vec3 n = normalize(cross(b - a, c - a));
        mesh.addTriangle(Vertex(a, n), Vertex(b, n), Vertex(c, n));
        mesh.addTriangle(Vertex(a, n), Vertex(c, n), Vertex(d, n));
    }
    return mesh;
}

Mesh sphere(int segments, int rings) {
    Mesh mesh;
    if (segments < 3) segments = 3;
    if (rings < 2) rings = 2;
    for (int r = 0; r < rings; ++r) {
        float v0 = static_cast<float>(r) / static_cast<float>(rings);
        float v1 = static_cast<float>(r + 1) / static_cast<float>(rings);
        float phi0 = v0 * kPi;
        float phi1 = v1 * kPi;
        for (int s = 0; s < segments; ++s) {
            float u0 = static_cast<float>(s) / static_cast<float>(segments);
            float u1 = static_cast<float>(s + 1) / static_cast<float>(segments);
            float th0 = u0 * 2.0f * kPi;
            float th1 = u1 * 2.0f * kPi;

            auto make = [](float phi, float theta) {
                Vec3 n(std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta));
                return Vertex(n * 0.5f, normalize(n));
            };
            Vertex a = make(phi0, th0);
            Vertex b = make(phi0, th1);
            Vertex c = make(phi1, th1);
            Vertex d = make(phi1, th0);

            if (r == 0) {
                mesh.addTriangle(a, c, d);
            } else if (r == rings - 1) {
                mesh.addTriangle(a, b, c);
            } else {
                mesh.addTriangle(a, b, c);
                mesh.addTriangle(a, c, d);
            }
        }
    }
    return mesh;
}

Mesh cylinder(int segments) {
    Mesh mesh;
    if (segments < 3) segments = 3;
    for (int s = 0; s < segments; ++s) {
        float th0 = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
        float th1 = 2.0f * kPi * static_cast<float>(s + 1) / static_cast<float>(segments);
        Vec3 d0(std::cos(th0), 0.0f, std::sin(th0));
        Vec3 d1(std::cos(th1), 0.0f, std::sin(th1));

        Vec3 b0 = d0 * 0.5f - Vec3(0.0f, 0.5f, 0.0f);
        Vec3 b1 = d1 * 0.5f - Vec3(0.0f, 0.5f, 0.0f);
        Vec3 t0 = d0 * 0.5f + Vec3(0.0f, 0.5f, 0.0f);
        Vec3 t1 = d1 * 0.5f + Vec3(0.0f, 0.5f, 0.0f);

        mesh.addTriangle(Vertex(b0, d0), Vertex(b1, d1), Vertex(t1, d1));
        mesh.addTriangle(Vertex(b0, d0), Vertex(t1, d1), Vertex(t0, d0));

        Vec3 down(0.0f, -1.0f, 0.0f);
        Vec3 up(0.0f, 1.0f, 0.0f);
        Vec3 cb(0.0f, -0.5f, 0.0f);
        Vec3 ct(0.0f, 0.5f, 0.0f);
        mesh.addTriangle(Vertex(cb, down), Vertex(b1, down), Vertex(b0, down));
        mesh.addTriangle(Vertex(ct, up), Vertex(t0, up), Vertex(t1, up));
    }
    return mesh;
}

Mesh cone(int segments) {
    Mesh mesh;
    if (segments < 3) segments = 3;
    Vec3 apex(0.0f, 0.5f, 0.0f);
    for (int s = 0; s < segments; ++s) {
        float th0 = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
        float th1 = 2.0f * kPi * static_cast<float>(s + 1) / static_cast<float>(segments);
        Vec3 d0(std::cos(th0), 0.0f, std::sin(th0));
        Vec3 d1(std::cos(th1), 0.0f, std::sin(th1));
        Vec3 p0 = d0 * 0.5f - Vec3(0.0f, 0.5f, 0.0f);
        Vec3 p1 = d1 * 0.5f - Vec3(0.0f, 0.5f, 0.0f);
        Vec3 n0 = normalize(d0 + Vec3(0.0f, 0.5f, 0.0f));
        Vec3 n1 = normalize(d1 + Vec3(0.0f, 0.5f, 0.0f));
        mesh.addTriangle(Vertex(apex, normalize(n0 + n1)), Vertex(p0, n0), Vertex(p1, n1));
        Vec3 down(0.0f, -1.0f, 0.0f);
        Vec3 base(0.0f, -0.5f, 0.0f);
        mesh.addTriangle(Vertex(base, down), Vertex(p1, down), Vertex(p0, down));
    }
    return mesh;
}

Mesh pyramid() {
    Mesh mesh;
    Vec3 apex(0.0f, 0.5f, 0.0f);
    const Vec3 corners[4] = {Vec3(-0.5f, -0.5f, -0.5f), Vec3(0.5f, -0.5f, -0.5f), Vec3(0.5f, -0.5f, 0.5f),
                             Vec3(-0.5f, -0.5f, 0.5f)};
    for (int i = 0; i < 4; ++i) {
        Vec3 a = corners[i];
        Vec3 b = corners[(i + 1) % 4];
        Vec3 n = normalize(cross(b - a, apex - a));
        mesh.addTriangle(Vertex(a, n), Vertex(b, n), Vertex(apex, n));
    }
    Vec3 down(0.0f, -1.0f, 0.0f);
    mesh.addTriangle(Vertex(corners[0], down), Vertex(corners[2], down), Vertex(corners[1], down));
    mesh.addTriangle(Vertex(corners[0], down), Vertex(corners[3], down), Vertex(corners[2], down));
    return mesh;
}

Mesh torus(int major_segments, int minor_segments) {
    Mesh mesh;
    if (major_segments < 3) major_segments = 3;
    if (minor_segments < 3) minor_segments = 3;
    const float major_radius = 0.35f;
    const float minor_radius = 0.15f;
    mesh.vertices.reserve(static_cast<size_t>(major_segments) * minor_segments);
    mesh.indices.reserve(static_cast<size_t>(major_segments) * minor_segments * 6);
    for (int i = 0; i < major_segments; ++i) {
        const float a = 2.0f * kPi * i / major_segments;
        const Vec3 dir(std::cos(a), 0.0f, std::sin(a));
        const Vec3 center = dir * major_radius;
        for (int j = 0; j < minor_segments; ++j) {
            const float b = 2.0f * kPi * j / minor_segments;
            const Vec3 normal = dir * std::cos(b) + Vec3(0.0f, std::sin(b), 0.0f);
            mesh.vertices.emplace_back(center + normal * minor_radius, normalize(normal));
        }
    }
    // 两个方向均复用首排顶点，避免 2π 处的位置和法线误差。
    for (int i = 0; i < major_segments; ++i) {
        const unsigned row = i * minor_segments;
        const unsigned next = (i + 1) % major_segments * minor_segments;
        for (int j = 0; j < minor_segments; ++j) {
            const unsigned k = (j + 1) % minor_segments;
            mesh.indices.insert(mesh.indices.end(), {row + j, next + j, next + k, row + j, next + k, row + k});
        }
    }
    return mesh;
}

Mesh gridQuad(float size) {
    Mesh mesh;
    float h = size * 0.5f;
    Vec3 up(0.0f, 1.0f, 0.0f);
    Vec3 a(-h, 0.0f, -h), b(h, 0.0f, -h), c(h, 0.0f, h), d(-h, 0.0f, h);
    mesh.addTriangle(Vertex(a, up), Vertex(b, up), Vertex(c, up));
    mesh.addTriangle(Vertex(a, up), Vertex(c, up), Vertex(d, up));
    return mesh;
}

}  // namespace MeshBuilder

}  // namespace core
}  // namespace cec
