#pragma once

#include <cmath>
#include <algorithm>

namespace cec {
namespace core {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;
constexpr double kPiD = 3.14159265358979323846;
constexpr double kDegToRadD = kPiD / 180.0;
constexpr double kRadToDegD = 180.0 / kPiD;

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float smoothstepf(float t) { t = clampf(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

// Authored colours are sRGB-ish; lighting happens in linear space.
// A gamma 2.0 encode/decode pair is used so the hot paths stay cheap (no powf per pixel).
inline float decodeColor(float c) { return c * c; }
inline float encodeColor(float c) { return c <= 0.0f ? 0.0f : std::sqrt(c); }

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    Vec2() = default;
    Vec2(float vx, float vy) : x(vx), y(vy) {}
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Vec3() = default;
    Vec3(float vx, float vy, float vz) : x(vx), y(vy), z(vz) {}
    explicit Vec3(float s) : x(s), y(s), z(s) {}

    Vec3 operator+(const Vec3& o) const { return Vec3(x + o.x, y + o.y, z + o.z); }
    Vec3 operator-(const Vec3& o) const { return Vec3(x - o.x, y - o.y, z - o.z); }
    Vec3 operator*(float s) const { return Vec3(x * s, y * s, z * s); }
    Vec3 operator*(const Vec3& o) const { return Vec3(x * o.x, y * o.y, z * o.z); }
    Vec3 operator/(float s) const { float inv = 1.0f / s; return Vec3(x * inv, y * inv, z * inv); }
    Vec3 operator-() const { return Vec3(-x, -y, -z); }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
};

inline float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return Vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
inline float length(const Vec3& v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(const Vec3& v) {
    float len = length(v);
    if (len < 1e-8f) return Vec3(0.0f, 1.0f, 0.0f);
    return v / len;
}
inline Vec3 lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
inline float maxComponent(const Vec3& v) { return std::max(v.x, std::max(v.y, v.z)); }
inline Vec3 reflect(const Vec3& i, const Vec3& n) { return i - n * (2.0f * dot(i, n)); }
inline Vec3 decodeColor(const Vec3& c) { return Vec3(c.x * c.x, c.y * c.y, c.z * c.z); }

// 双精度三维向量：欧拉角（角度制）存储与换算使用，避免 float 弧度往返破坏整数角度。
struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    Vec3d() = default;
    Vec3d(double vx, double vy, double vz) : x(vx), y(vy), z(vz) {}
    explicit Vec3d(double s) : x(s), y(s), z(s) {}

    Vec3d operator+(const Vec3d& o) const { return Vec3d(x + o.x, y + o.y, z + o.z); }
    Vec3d operator-(const Vec3d& o) const { return Vec3d(x - o.x, y - o.y, z - o.z); }
    Vec3d operator*(double s) const { return Vec3d(x * s, y * s, z * s); }
    Vec3d operator/(double s) const { return Vec3d(x / s, y / s, z / s); }
};

inline Vec3d toVec3d(const Vec3& v) { return Vec3d(v.x, v.y, v.z); }
inline Vec3 toVec3(const Vec3d& v) {
    return Vec3(static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z));
}

// 接近整数的角度吸附到整数，消除角度制与浮点弧度互转产生的微小尾差。
inline double snapNearWholeDegree(double value) {
    const double nearest = std::round(value);
    if (std::fabs(value - nearest) < 1e-4) return nearest == 0.0 ? 0.0 : nearest;
    return value;
}

inline Vec3d radiansToDegreesVec3d(const Vec3& rad) {
    return Vec3d(snapNearWholeDegree(rad.x * kRadToDegD), snapNearWholeDegree(rad.y * kRadToDegD),
                 snapNearWholeDegree(rad.z * kRadToDegD));
}

inline Vec3 degreesToRadiansVec3(const Vec3d& deg) {
    return Vec3(static_cast<float>(deg.x * kDegToRadD), static_cast<float>(deg.y * kDegToRadD),
                static_cast<float>(deg.z * kDegToRadD));
}

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    Vec4() = default;
    Vec4(float vx, float vy, float vz, float vw) : x(vx), y(vy), z(vz), w(vw) {}
    Vec4(const Vec3& v, float vw) : x(v.x), y(v.y), z(v.z), w(vw) {}
    Vec3 xyz() const { return Vec3(x, y, z); }
};

// Row major storage, column vector convention: v' = M * v.
struct Mat4 {
    float m[4][4];

    Mat4() { identity(); }

    void identity() {
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) m[r][c] = (r == c) ? 1.0f : 0.0f;
    }

    static Mat4 translation(const Vec3& t) {
        Mat4 o;
        o.m[0][3] = t.x;
        o.m[1][3] = t.y;
        o.m[2][3] = t.z;
        return o;
    }

    static Mat4 scaling(const Vec3& s) {
        Mat4 o;
        o.m[0][0] = s.x;
        o.m[1][1] = s.y;
        o.m[2][2] = s.z;
        return o;
    }

    static Mat4 rotationX(float rad) {
        Mat4 o;
        float c = std::cos(rad), s = std::sin(rad);
        o.m[1][1] = c; o.m[1][2] = -s;
        o.m[2][1] = s; o.m[2][2] = c;
        return o;
    }

    static Mat4 rotationY(float rad) {
        Mat4 o;
        float c = std::cos(rad), s = std::sin(rad);
        o.m[0][0] = c; o.m[0][2] = s;
        o.m[2][0] = -s; o.m[2][2] = c;
        return o;
    }

    static Mat4 rotationZ(float rad) {
        Mat4 o;
        float c = std::cos(rad), s = std::sin(rad);
        o.m[0][0] = c; o.m[0][1] = -s;
        o.m[1][0] = s; o.m[1][1] = c;
        return o;
    }

    // 欧拉角（X/Y/Z 弧度）→ 旋转矩阵，按 Z→X→Y 顺序应用（yaw-pitch-roll 的常用约定）。
    static Mat4 rotationEuler(const Vec3& euler) {
        return rotationY(euler.y) * rotationX(euler.x) * rotationZ(euler.z);
    }

    // 欧拉角（X/Y/Z 角度制）→ 旋转矩阵：内部用双精度三角计算，整数角度（如 90°）得到精确矩阵。
    static Mat4 rotationEulerDegrees(const Vec3d& euler_deg) {
        const double rx = euler_deg.x * kDegToRadD;
        const double ry = euler_deg.y * kDegToRadD;
        const double rz = euler_deg.z * kDegToRadD;
        const double sx = std::sin(rx), cx = std::cos(rx);
        const double sy = std::sin(ry), cy = std::cos(ry);
        const double sz = std::sin(rz), cz = std::cos(rz);
        Mat4 o;
        o.m[0][0] = static_cast<float>(cy * cz + sy * sx * sz);
        o.m[0][1] = static_cast<float>(-cy * sz + sy * sx * cz);
        o.m[0][2] = static_cast<float>(sy * cx);
        o.m[0][3] = 0.0f;
        o.m[1][0] = static_cast<float>(cx * sz);
        o.m[1][1] = static_cast<float>(cx * cz);
        o.m[1][2] = static_cast<float>(-sx);
        o.m[1][3] = 0.0f;
        o.m[2][0] = static_cast<float>(-sy * cz + cy * sx * sz);
        o.m[2][1] = static_cast<float>(sy * sz + cy * sx * cz);
        o.m[2][2] = static_cast<float>(cy * cx);
        o.m[2][3] = 0.0f;
        o.m[3][0] = 0.0f;
        o.m[3][1] = 0.0f;
        o.m[3][2] = 0.0f;
        o.m[3][3] = 1.0f;
        return o;
    }

    static Mat4 perspective(float fovYRad, float aspect, float zNear, float zFar) {
        Mat4 o;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) o.m[r][c] = 0.0f;
        float t = 1.0f / std::tan(fovYRad * 0.5f);
        o.m[0][0] = t / aspect;
        o.m[1][1] = t;
        o.m[2][2] = (zFar + zNear) / (zNear - zFar);
        o.m[2][3] = (2.0f * zFar * zNear) / (zNear - zFar);
        o.m[3][2] = -1.0f;
        return o;
    }

    static Mat4 lookAt(const Vec3& eye, const Vec3& target, const Vec3& up_in) {
        Vec3 f = normalize(target - eye);
        // 视线与 up 平行时叉积退化成零向量，会让整条管线产出 NaN；这里换一个参考上方向。
        Vec3 up = up_in;
        if (std::fabs(dot(f, normalize(up_in))) > 0.9995f) {
            up = (std::fabs(f.y) > 0.9f) ? Vec3(0.0f, 0.0f, 1.0f) : Vec3(0.0f, 1.0f, 0.0f);
        }
        Vec3 s = normalize(cross(f, up));
        Vec3 u = cross(s, f);
        Mat4 o;
        o.m[0][0] = s.x; o.m[0][1] = s.y; o.m[0][2] = s.z; o.m[0][3] = -dot(s, eye);
        o.m[1][0] = u.x; o.m[1][1] = u.y; o.m[1][2] = u.z; o.m[1][3] = -dot(u, eye);
        o.m[2][0] = -f.x; o.m[2][1] = -f.y; o.m[2][2] = -f.z; o.m[2][3] = dot(f, eye);
        o.m[3][0] = 0.0f; o.m[3][1] = 0.0f; o.m[3][2] = 0.0f; o.m[3][3] = 1.0f;
        return o;
    }

    Mat4 operator*(const Mat4& o) const {
        Mat4 r;
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                r.m[i][j] = m[i][0] * o.m[0][j] + m[i][1] * o.m[1][j] + m[i][2] * o.m[2][j] + m[i][3] * o.m[3][j];
            }
        }
        return r;
    }

    Vec4 operator*(const Vec4& v) const {
        return Vec4(m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + m[0][3] * v.w,
                    m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + m[1][3] * v.w,
                    m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + m[2][3] * v.w,
                    m[3][0] * v.x + m[3][1] * v.y + m[3][2] * v.z + m[3][3] * v.w);
    }

    Vec3 transformPoint(const Vec3& p) const {
        Vec4 r = (*this) * Vec4(p, 1.0f);
        float inv = (std::fabs(r.w) > 1e-8f) ? 1.0f / r.w : 0.0f;
        return Vec3(r.x * inv, r.y * inv, r.z * inv);
    }

    Vec3 transformVector(const Vec3& v) const {
        Vec4 r = (*this) * Vec4(v, 0.0f);
        return Vec3(r.x, r.y, r.z);
    }
};

struct Ray {
    Vec3 origin;
    Vec3 dir;
};

struct Aabb {
    Vec3 min;
    Vec3 max;

    bool valid() const { return min.x <= max.x && min.y <= max.y && min.z <= max.z; }

    void grow(const Vec3& p) {
        min.x = std::min(min.x, p.x); min.y = std::min(min.y, p.y); min.z = std::min(min.z, p.z);
        max.x = std::max(max.x, p.x); max.y = std::max(max.y, p.y); max.z = std::max(max.z, p.z);
    }
};

// Slab test, returns true when the ray hits the box; out_t is the entry distance.
inline bool rayAabb(const Ray& r, const Aabb& b, float* out_t) {
    float tmin = 0.0f;
    float tmax = 1e30f;
    const float o[3] = {r.origin.x, r.origin.y, r.origin.z};
    const float d[3] = {r.dir.x, r.dir.y, r.dir.z};
    const float lo[3] = {b.min.x, b.min.y, b.min.z};
    const float hi[3] = {b.max.x, b.max.y, b.max.z};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d[i]) < 1e-8f) {
            if (o[i] < lo[i] || o[i] > hi[i]) return false;
        } else {
            float t1 = (lo[i] - o[i]) / d[i];
            float t2 = (hi[i] - o[i]) / d[i];
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    if (out_t) *out_t = tmin;
    return true;
}

inline bool rayPlaneY(const Ray& r, float plane_y, Vec3* out_hit) {
    if (std::fabs(r.dir.y) < 1e-8f) return false;
    float t = (plane_y - r.origin.y) / r.dir.y;
    if (t < 0.0f) return false;
    if (out_hit) *out_hit = r.origin + r.dir * t;
    return true;
}

// 四元数：物理刚体姿态与旋转积分使用，避免欧拉角积分时的奇异性与轴扭曲。
struct Quat {
    float w = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Quat() = default;
    Quat(float w_, float x_, float y_, float z_) : w(w_), x(x_), y(y_), z(z_) {}

    Quat operator*(const Quat& o) const {
        return Quat(w * o.w - x * o.x - y * o.y - z * o.z, w * o.x + x * o.w + y * o.z - z * o.y,
                    w * o.y - x * o.z + y * o.w + z * o.x, w * o.z + x * o.y - y * o.x + z * o.w);
    }

    Quat operator+(const Quat& o) const { return Quat(w + o.w, x + o.x, y + o.y, z + o.z); }
    Quat operator*(float s) const { return Quat(w * s, x * s, y * s, z * s); }

    // 旋转向量（假设自身为单位四元数）。
    Vec3 rotate(const Vec3& v) const {
        const Vec3 u(x, y, z);
        const Vec3 t = cross(u, v) * 2.0f;
        return v + t * w + cross(u, t);
    }
};

inline Quat normalizeQuat(const Quat& q) {
    const float len = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (len < 1e-8f) return Quat();
    const float inv = 1.0f / len;
    return Quat(q.w * inv, q.x * inv, q.y * inv, q.z * inv);
}

inline Quat quatConjugate(const Quat& q) { return Quat(q.w, -q.x, -q.y, -q.z); }

inline Quat quatFromAxisAngle(const Vec3& axis, float rad) {
    const Vec3 a = normalize(axis);
    const float half = rad * 0.5f;
    const float s = std::sin(half);
    return Quat(std::cos(half), a.x * s, a.y * s, a.z * s);
}

// 与 Mat4::rotationEuler 相同顺序：RY(y) * RX(x) * RZ(z)。
inline Quat quatFromEuler(const Vec3& euler) {
    const Quat qx = quatFromAxisAngle(Vec3(1.0f, 0.0f, 0.0f), euler.x);
    const Quat qy = quatFromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), euler.y);
    const Quat qz = quatFromAxisAngle(Vec3(0.0f, 0.0f, 1.0f), euler.z);
    return qy * qx * qz;
}

// 转为欧拉角，与 quatFromEuler 互逆（俯仰接近 ±90° 时存在万向节退化）。
inline Vec3 eulerFromQuat(const Quat& q_in) {
    const Quat q = normalizeQuat(q_in);
    const float r00 = 1.0f - 2.0f * (q.y * q.y + q.z * q.z);
    const float r10 = 2.0f * (q.x * q.y + q.w * q.z);
    const float r11 = 1.0f - 2.0f * (q.x * q.x + q.z * q.z);
    const float r12 = 2.0f * (q.y * q.z - q.w * q.x);
    const float r02 = 2.0f * (q.x * q.z + q.w * q.y);
    const float r20 = 2.0f * (q.x * q.z - q.w * q.y);
    const float r22 = 1.0f - 2.0f * (q.x * q.x + q.y * q.y);
    // 用 hypot(r02, r22) 计算 |cos(x)|，避免 |r12| 接近 1 时 1 - r12^2 的精度灾难，
    // 保证 90° 等整数角度经四元数往返后仍能还原为精确角度。
    const float cx = std::sqrt(r02 * r02 + r22 * r22);
    const float px = std::atan2(-r12, cx);
    float py = 0.0f;
    float pz = 0.0f;
    if (cx > 1e-5f) {
        py = std::atan2(r02, r22);
        pz = std::atan2(r10, r11);
    } else {
        py = std::atan2(-r20, r00);
    }
    return Vec3(px, py, pz);
}

}  // namespace core
}  // namespace cec
