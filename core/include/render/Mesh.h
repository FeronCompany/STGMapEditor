#pragma once

#include <vector>

#include "Export.h"
#include "math/Math.h"

namespace cec {
namespace core {

struct Vertex {
    Vec3 position;
    Vec3 normal;
    Vec3 color = Vec3(1.0f);
    Vec2 uv;
    Vec4 tangent;  // w 为副切线手性，0 表示使用基础图元的自动投影。

    Vertex() = default;
    Vertex(const Vec3& p, const Vec3& n, const Vec3& c = Vec3(1.0f)) : position(p), normal(n), color(c) {}
};

struct CEC_CORE_API Mesh {
    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;
    // 内容修订号：几何数据变化时 +1，供引用方判断缓存是否失效。
    int revision = 0;

    void markModified() { ++revision; }

    void clear() {
        vertices.clear();
        indices.clear();
        ++revision;
    }

    bool empty() const { return indices.empty(); }

    void addTriangle(const Vertex& a, const Vertex& b, const Vertex& c) {
        unsigned int base = static_cast<unsigned int>(vertices.size());
        vertices.push_back(a);
        vertices.push_back(b);
        vertices.push_back(c);
        indices.push_back(base);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
    }

    Aabb bounds() const;

    // 输出法线矩阵并返回手性（±1），近奇异时返回 0 并清零线性部分。
    static float normalMatrix(const Mat4& model, Mat4& normal_matrix);

    // 将仿射变换烘焙到顶点及其着色基中。
    Mesh transformed(const Mat4& model) const;
    Mesh transformed(const Vec3& position, const Vec3& rotation_euler, const Vec3& scale) const;
    Mesh transformed(const Vec3& position, float rotation_y_rad, const Vec3& scale) const;
};

namespace MeshBuilder {

// All primitives are built inside a unit box centred on the origin (y in [-0.5, 0.5]).
CEC_CORE_API Mesh cube();
CEC_CORE_API Mesh sphere(int segments = 24, int rings = 16);
CEC_CORE_API Mesh cylinder(int segments = 24);
CEC_CORE_API Mesh cone(int segments = 24);
CEC_CORE_API Mesh pyramid();
CEC_CORE_API Mesh torus(int major_segments = 64, int minor_segments = 24);
// 1x1 horizontal plane in the XZ plane, centered at the origin, facing +Y.
CEC_CORE_API Mesh plane();

// Flat grid in the XZ plane used for helpers (light radius circles, guide planes...).
CEC_CORE_API Mesh gridQuad(float size);

}  // namespace MeshBuilder

}  // namespace core
}  // namespace cec
