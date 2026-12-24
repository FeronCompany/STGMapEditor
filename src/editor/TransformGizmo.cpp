#include "editor/TransformGizmo.h"

#include <algorithm>
#include <cmath>

namespace cec {
namespace editor {

namespace detail_transformgizmo {

const core::Vec3 kAxisX(1.0f, 0.0f, 0.0f);
const core::Vec3 kAxisY(0.0f, 1.0f, 0.0f);
const core::Vec3 kAxisZ(0.0f, 0.0f, 1.0f);

const core::Vec3 kColorX(0.95f, 0.36f, 0.32f);
const core::Vec3 kColorY(0.50f, 0.86f, 0.42f);
const core::Vec3 kColorZ(0.38f, 0.62f, 0.98f);
const core::Vec3 kColorHot(1.0f, 0.90f, 0.35f);

core::Vec3 axisVector(const TransformGizmoFrame& frame, int axis) {
    if (axis >= 0 && axis < 3) {
        const core::Vec3& a = frame.axes[axis];
        if (core::length(a) > 1e-5f) return core::normalize(a);
    }
    if (axis == 1) return kAxisY;
    if (axis == 2) return kAxisZ;
    return kAxisX;
}

core::Vec3 axisVector(int axis) {
    if (axis == 0) return kAxisX;
    if (axis == 1) return kAxisY;
    return kAxisZ;
}

// 按用户坐标轴约定为内部轴着色：Z 轴向上时内部 Y 轴对应用户 Z（蓝），内部 Z 轴对应用户 Y（绿）。
core::Vec3 axisColorForMode(int axis, core::AxisMode mode) {
    if (axis == 0) return kColorX;
    if (mode == core::AxisMode::ZUp) return (axis == 1) ? kColorZ : kColorY;
    return (axis == 1) ? kColorY : kColorZ;
}

float distanceToSegment(float px, float py, float ax, float ay, float bx, float by) {
    float dx = bx - ax;
    float dy = by - ay;
    float len2 = dx * dx + dy * dy;
    float t = 0.0f;
    if (len2 > 1e-6f) t = core::clampf(((px - ax) * dx + (py - ay) * dy) / len2, 0.0f, 1.0f);
    float cx = ax + dx * t;
    float cy = ay + dy * t;
    return std::sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy));
}

void ringBasis(const TransformGizmoFrame& frame, int axis, core::Vec3* out_u, core::Vec3* out_v) {
    const core::Vec3 n = axisVector(frame, axis);
    const core::Vec3 u = (axis == 1) ? axisVector(frame, 0) : axisVector(frame, 1);
    if (out_u) *out_u = u;
    if (out_v) *out_v = core::cross(n, u);
}

void dualHandleAxes(int handle, int* out_a, int* out_b) {
    if (handle == kGizmoHandleXY) {
        if (out_a) *out_a = 0;
        if (out_b) *out_b = 1;
    } else if (handle == kGizmoHandleXZ) {
        if (out_a) *out_a = 0;
        if (out_b) *out_b = 2;
    } else {
        if (out_a) *out_a = 1;
        if (out_b) *out_b = 2;
    }
}

int buildDualAxisHandle(const TransformGizmoFrame& frame, bool triangle, int handle, core::Vec3* out_points,
                        core::Vec3* out_color, core::AxisMode axis_mode) {
    int a = 0, b = 1;
    dualHandleAxes(handle, &a, &b);
    const core::Vec3 A = axisVector(frame, a);
    const core::Vec3 B = axisVector(frame, b);
    const float g = frame.length * 0.06f;
    const float s = frame.length * 0.26f;
    if (out_color) {
        const core::Vec3 ca = axisColorForMode(a, axis_mode);
        const core::Vec3 cb = axisColorForMode(b, axis_mode);
        *out_color = core::Vec3(std::min(1.0f, (ca.x + cb.x) * 0.5f + 0.08f),
                                std::min(1.0f, (ca.y + cb.y) * 0.5f + 0.08f),
                                std::min(1.0f, (ca.z + cb.z) * 0.5f + 0.08f));
    }
    if (!triangle) {
        out_points[0] = frame.origin + A * g + B * g;
        out_points[1] = frame.origin + A * (g + s) + B * g;
        out_points[2] = frame.origin + A * (g + s) + B * (g + s);
        out_points[3] = frame.origin + A * g + B * (g + s);
        return 4;
    }
    // 直角三角形：直角在 (g, g) 处，两条直角边分别沿两个轴。
    out_points[0] = frame.origin + A * (g + s) + B * g;
    out_points[1] = frame.origin + A * g + B * (g + s);
    out_points[2] = frame.origin + A * g + B * g;
    return 3;
}

bool pointInConvexPolygon(float px, float py, const float* xs, const float* ys, int count) {
    float area2 = 0.0f;
    for (int i = 0; i < count; ++i) {
        const int j = (i + 1) % count;
        area2 += xs[i] * ys[j] - xs[j] * ys[i];
    }
    if (std::fabs(area2) * 0.5f < 4.0f) return false;  // 投影退化成线/点时不做命中
    bool pos = false, neg = false;
    for (int i = 0; i < count; ++i) {
        const int j = (i + 1) % count;
        const float cross = (xs[j] - xs[i]) * (py - ys[i]) - (ys[j] - ys[i]) * (px - xs[i]);
        if (cross > 1e-3f) pos = true;
        else if (cross < -1e-3f) neg = true;
    }
    return !(pos && neg);
}

core::Ray rayFromViewportMouse(const core::Camera& camera, const GizmoViewport& viewport, int mouse_x,
                               int mouse_y) {
    const float width = static_cast<float>(std::max(1, viewport.width));
    const float height = static_cast<float>(std::max(1, viewport.height));
    const float aspect = width / height;
    const float tan_half = std::tan(camera.fov_y_deg * core::kDegToRad * 0.5f);
    const float local_x = static_cast<float>(mouse_x - viewport.x);
    const float local_y = static_cast<float>(mouse_y - viewport.y);
    const float ndc_x = (2.0f * local_x / width) - 1.0f;
    const float ndc_y = 1.0f - (2.0f * local_y / height);

    const core::Mat4 view = camera.view();
    const core::Vec3 right = core::normalize(core::Vec3(view.m[0][0], view.m[0][1], view.m[0][2]));
    const core::Vec3 up = core::normalize(core::Vec3(view.m[1][0], view.m[1][1], view.m[1][2]));
    const core::Vec3 forward = core::normalize(core::Vec3(-view.m[2][0], -view.m[2][1], -view.m[2][2]));
    core::Ray ray;
    ray.origin = camera.position();
    ray.dir = core::normalize(forward + right * (ndc_x * aspect * tan_half) + up * (ndc_y * tan_half));
    return ray;
}

}  // namespace detail_transformgizmo
using namespace detail_transformgizmo;

float transformGizmoLength(const core::Camera& camera, const core::Vec3& center, float min_len, float max_len,
                           float distance_factor) {
    const float dist = core::length(camera.position() - center);
    return core::clampf(dist * distance_factor, min_len, max_len);
}

bool gizmoDualAxis(int handle, int* out_a, int* out_b) {
    if (handle < kGizmoHandleXY || handle > kGizmoHandleYZ) return false;
    dualHandleAxes(handle, out_a, out_b);
    return true;
}

core::Vec3 transformGizmoAxisColor(int user_axis) {
    if (user_axis == 0) return kColorX;
    if (user_axis == 1) return kColorY;
    return kColorZ;
}

bool projectToGizmoViewport(const core::Camera& camera, const GizmoViewport& viewport, const core::Vec3& world,
                            float* out_x, float* out_y) {
    if (viewport.width <= 0 || viewport.height <= 0) return false;
    const core::Vec4 clip = camera.projection() * camera.view() * core::Vec4(world, 1.0f);
    if (clip.w <= 1e-4f) return false;
    const float ndc_x = clip.x / clip.w;
    const float ndc_y = clip.y / clip.w;
    if (out_x) {
        *out_x = static_cast<float>(viewport.x) +
                 (ndc_x * 0.5f + 0.5f) * static_cast<float>(viewport.width);
    }
    if (out_y) {
        *out_y = static_cast<float>(viewport.y) +
                 (0.5f - ndc_y * 0.5f) * static_cast<float>(viewport.height);
    }
    return true;
}

void drawTransformGizmoHandles(core::Rasterizer& rasterizer, const TransformGizmoFrame& frame, TransformMode mode,
                               int hot_handle, core::AxisMode axis_mode) {
    const int hot = hot_handle;
    auto colorOf = [&](int axis) { return (hot == axis) ? kColorHot : axisColorForMode(axis, axis_mode); };

    if (mode == TransformMode::Rotate) {
        const int segments = 64;
        for (int axis = 0; axis < 3; ++axis) {
            core::Vec3 u(0.0f), v(0.0f);
            ringBasis(frame, axis, &u, &v);
            core::Vec3 prev(0.0f);
            const int width = (hot == axis) ? 4 : 3;
            for (int i = 0; i <= segments; ++i) {
                const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
                const core::Vec3 p = frame.origin + (u * std::cos(a) + v * std::sin(a)) * frame.length;
                if (i > 0) {
                    rasterizer.drawLine(prev, p, colorOf(axis), 1.0f, false, 0.0f, 0.0f, 0.0f, width);
                }
                prev = p;
            }
        }
        return;
    }

    for (int axis = 0; axis < 3; ++axis) {
        const core::Vec3 dir = axisVector(frame, axis);
        const core::Vec3 tip = frame.origin + dir * frame.length;
        const core::Vec3 color = colorOf(axis);
        const int axis_width = (hot == axis) ? 4 : 3;
        rasterizer.drawLine(frame.origin, tip, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);

        // 箭头 / 方块：用短线拼出方向标记，方向随轴变化也看得清。
        const float h = frame.length * 0.09f;
        core::Vec3 side_a = (axis == 1) ? axisVector(frame, 0) : axisVector(frame, 1);
        core::Vec3 side_b = core::cross(dir, side_a);
        if (mode == TransformMode::Move) {
            const core::Vec3 back = tip - dir * (h * 1.6f);
            rasterizer.drawLine(tip, back + side_a * h, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            rasterizer.drawLine(tip, back - side_a * h, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            rasterizer.drawLine(tip, back + side_b * h, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            rasterizer.drawLine(tip, back - side_b * h, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
        } else {
            const core::Vec3 c0 = tip + side_a * h + side_b * h;
            const core::Vec3 c1 = tip - side_a * h + side_b * h;
            const core::Vec3 c2 = tip - side_a * h - side_b * h;
            const core::Vec3 c3 = tip + side_a * h - side_b * h;
            rasterizer.drawLine(c0, c1, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            rasterizer.drawLine(c1, c2, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            rasterizer.drawLine(c2, c3, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            rasterizer.drawLine(c3, c0, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
        }
    }

    // 双轴交互区域：移动模式为方形面板，缩放模式为直角三角形面板。
    const bool triangle = (mode == TransformMode::Scale);
    for (int handle = kGizmoHandleXY; handle <= kGizmoHandleYZ; ++handle) {
        core::Vec3 pts[4];
        core::Vec3 base_color(1.0f);
        const int count = buildDualAxisHandle(frame, triangle, handle, pts, &base_color, axis_mode);
        const bool hovered = (hot == handle);
        const core::Vec3 fill_color = hovered ? kColorHot : base_color;

        core::Mesh mesh;
        const core::Vec3 nrm(0.0f, 0.0f, 1.0f);
        mesh.addTriangle(core::Vertex(pts[0], nrm, fill_color), core::Vertex(pts[1], nrm, fill_color),
                         core::Vertex(pts[2], nrm, fill_color));
        if (count == 4) {
            mesh.addTriangle(core::Vertex(pts[0], nrm, fill_color), core::Vertex(pts[2], nrm, fill_color),
                             core::Vertex(pts[3], nrm, fill_color));
        }
        core::Material mat;
        mat.albedo = fill_color;
        mat.alpha = hovered ? 0.58f : 0.34f;
        mat.unlit = true;
        mat.specular = 0.0f;
        mat.double_sided = true;
        mat.depth_test = false;
        rasterizer.drawMesh(mesh, mat);

        const core::Vec3 line_color = hovered ? kColorHot : base_color;
        for (int i = 0; i < count; ++i) {
            rasterizer.drawLine(pts[i], pts[(i + 1) % count], line_color, 0.95f, false, 0.0f, 0.0f, 0.0f,
                                hovered ? 3 : 2);
        }
    }
}

int pickTransformGizmoHandle(const core::Camera& camera, const GizmoViewport& viewport,
                             const TransformGizmoFrame& frame, TransformMode mode, core::AxisMode axis_mode,
                             int mouse_x, int mouse_y) {
    const float px = static_cast<float>(mouse_x);
    const float py = static_cast<float>(mouse_y);
    float cx = 0.0f, cy = 0.0f;
    if (!projectToGizmoViewport(camera, viewport, frame.origin, &cx, &cy)) return kGizmoHandleNone;

    if (mode == TransformMode::Rotate) {
        int best = kGizmoHandleNone;
        float best_dist = 10.0f;
        for (int axis = 0; axis < 3; ++axis) {
            core::Vec3 u(0.0f), v(0.0f);
            ringBasis(frame, axis, &u, &v);
            float prev_x = 0.0f, prev_y = 0.0f;
            bool have_prev = false;
            for (int i = 0; i <= 64; ++i) {
                const float a = 6.2831853f * static_cast<float>(i) / 64.0f;
                const core::Vec3 p =
                    frame.origin + (u * std::cos(a) + v * std::sin(a)) * frame.length;
                float sx = 0.0f, sy = 0.0f;
                if (!projectToGizmoViewport(camera, viewport, p, &sx, &sy)) {
                    have_prev = false;
                    continue;
                }
                if (have_prev) {
                    const float d = distanceToSegment(px, py, prev_x, prev_y, sx, sy);
                    if (d < best_dist) {
                        best_dist = d;
                        best = axis;
                    }
                }
                prev_x = sx;
                prev_y = sy;
                have_prev = true;
            }
        }
        return best;
    }

    int best = kGizmoHandleNone;
    float best_dist = 9.0f;

    // 优先命中双轴交互区域（方形/直角三角形），再检测单轴线段。
    if (mode == TransformMode::Move || mode == TransformMode::Scale) {
        const bool triangle = (mode == TransformMode::Scale);
        for (int handle = kGizmoHandleXY; handle <= kGizmoHandleYZ; ++handle) {
            core::Vec3 pts[4];
            core::Vec3 color;
            const int count = buildDualAxisHandle(frame, triangle, handle, pts, &color, axis_mode);
            float sx[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            float sy[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            bool ok = true;
            for (int i = 0; i < count; ++i) {
                if (!projectToGizmoViewport(camera, viewport, pts[i], &sx[i], &sy[i])) {
                    ok = false;
                    break;
                }
            }
            if (ok && pointInConvexPolygon(px, py, sx, sy, count)) return handle;
        }
    }

    for (int axis = 0; axis < 3; ++axis) {
        float tx = 0.0f, ty = 0.0f;
        if (!projectToGizmoViewport(camera, viewport, frame.origin + axisVector(frame, axis) * frame.length, &tx,
                                    &ty)) {
            continue;
        }
        const float d = distanceToSegment(px, py, cx, cy, tx, ty);
        if (d < best_dist) {
            best_dist = d;
            best = axis;
        }
    }
    return best;
}

bool gizmoAxisParameter(const core::Camera& camera, const GizmoViewport& viewport, const core::Vec3& center,
                        const core::Vec3& axis, int mouse_x, int mouse_y, float* out_t) {
    const core::Ray ray = rayFromViewportMouse(camera, viewport, mouse_x, mouse_y);
    const core::Vec3 dir = core::normalize(axis);
    const core::Vec3 w0 = center - ray.origin;
    const float b = core::dot(dir, ray.dir);
    const float d = core::dot(dir, w0);
    const float e = core::dot(ray.dir, w0);
    const float denom = 1.0f - b * b;
    if (std::fabs(denom) < 1e-4f) return false;
    if (out_t) *out_t = (b * e - d) / denom;
    return true;
}

bool gizmoPlaneHit(const core::Camera& camera, const GizmoViewport& viewport, const core::Vec3& center,
                   const core::Vec3& normal, int mouse_x, int mouse_y, core::Vec3* out_hit) {
    const core::Ray ray = rayFromViewportMouse(camera, viewport, mouse_x, mouse_y);
    const float denom = core::dot(ray.dir, normal);
    if (std::fabs(denom) < 1e-4f) return false;
    const float t = core::dot(center - ray.origin, normal) / denom;
    if (t <= 0.0f) return false;
    if (out_hit) *out_hit = ray.origin + ray.dir * t;
    return true;
}

bool gizmoRingAngle(const core::Camera& camera, const GizmoViewport& viewport, const core::Vec3& center,
                    const core::Vec3& normal, const core::Vec3& u, int mouse_x, int mouse_y, float* out_angle) {
    const core::Ray ray = rayFromViewportMouse(camera, viewport, mouse_x, mouse_y);
    const core::Vec3 n = core::normalize(normal);
    const float denom = core::dot(ray.dir, n);
    if (std::fabs(denom) < 1e-4f) return false;
    const float t = core::dot(center - ray.origin, n) / denom;
    if (t <= 0.0f) return false;
    const core::Vec3 hit = ray.origin + ray.dir * t;
    const core::Vec3 v = core::cross(n, u);
    const core::Vec3 d = hit - center;
    if (out_angle) *out_angle = std::atan2(core::dot(d, v), core::dot(d, u));
    return true;
}

bool beginTransformGizmoDrag(const core::Camera& camera, const GizmoViewport& viewport,
                             const TransformGizmoFrame& frame, TransformMode mode, int handle, int mouse_x,
                             int mouse_y, TransformGizmoDragState* out_state) {
    if (!out_state || handle < kGizmoHandleX || handle > kGizmoHandleYZ) return false;
    TransformGizmoDragState state;
    state.active = true;
    state.mode = mode;
    state.handle = handle;
    state.frame = frame;
    state.start_origin = frame.origin;
    state.start_plane_hit = frame.origin;
    state.start_axis_t = 0.0f;
    state.start_ring_angle = 0.0f;
    if (mode == TransformMode::Rotate) {
        if (handle > kGizmoHandleZ) return false;
        core::Vec3 u(0.0f), v(0.0f);
        ringBasis(frame, handle, &u, &v);
        if (!gizmoRingAngle(camera, viewport, frame.origin, axisVector(frame, handle), u, mouse_x, mouse_y,
                            &state.start_ring_angle)) {
            return false;
        }
    } else if (handle >= kGizmoHandleXY) {
        int a = 0, b = 1;
        dualHandleAxes(handle, &a, &b);
        const core::Vec3 normal = core::cross(axisVector(frame, a), axisVector(frame, b));
        if (!gizmoPlaneHit(camera, viewport, frame.origin, normal, mouse_x, mouse_y, &state.start_plane_hit)) {
            state.start_plane_hit = frame.origin;
        }
    } else {
        if (!gizmoAxisParameter(camera, viewport, frame.origin, axisVector(frame, handle), mouse_x, mouse_y,
                                &state.start_axis_t)) {
            return false;
        }
    }
    *out_state = state;
    return true;
}

bool updateTransformGizmoDrag(const core::Camera& camera, const GizmoViewport& viewport,
                              TransformGizmoDragState& state, int mouse_x, int mouse_y, bool snap,
                              TransformGizmoDelta* out_delta) {
    if (!state.active || !out_delta) return false;
    const int handle = state.handle;
    const TransformMode mode = state.mode;
    const TransformGizmoFrame& frame = state.frame;
    TransformGizmoDelta delta;
    delta.translation = core::Vec3(0.0f);
    delta.rotation_angle = 0.0f;
    delta.scale_factors = core::Vec3(1.0f);

    if (mode == TransformMode::Move) {
        if (handle >= kGizmoHandleXY) {
            int a = 0, b = 1;
            dualHandleAxes(handle, &a, &b);
            const core::Vec3 normal = core::cross(axisVector(frame, a), axisVector(frame, b));
            core::Vec3 hit(0.0f);
            if (!gizmoPlaneHit(camera, viewport, frame.origin, normal, mouse_x, mouse_y, &hit)) return false;
            core::Vec3 move = hit - state.start_plane_hit;
            if (snap) {
                move.x = std::round(move.x);
                move.y = std::round(move.y);
                move.z = std::round(move.z);
            }
            delta.translation = move;
        } else {
            float t = 0.0f;
            if (!gizmoAxisParameter(camera, viewport, frame.origin, axisVector(frame, handle), mouse_x, mouse_y,
                                    &t)) {
                return false;
            }
            float amount = t - state.start_axis_t;
            if (snap) amount = std::round(amount);
            delta.translation = axisVector(frame, handle) * amount;
        }
    } else if (mode == TransformMode::Scale) {
        if (handle >= kGizmoHandleXY) {
            int a = 0, b = 1;
            dualHandleAxes(handle, &a, &b);
            const core::Vec3 normal = core::cross(axisVector(frame, a), axisVector(frame, b));
            core::Vec3 hit(0.0f);
            if (!gizmoPlaneHit(camera, viewport, frame.origin, normal, mouse_x, mouse_y, &hit)) return false;
            const core::Vec3 start_vec = state.start_plane_hit - frame.origin;
            const core::Vec3 cur_vec = hit - frame.origin;
            const float start_len = core::length(start_vec);
            if (start_len < 1e-4f) return false;
            float factor = core::length(cur_vec) / start_len;
            factor = std::max(0.05f, factor);
            if (snap) factor = std::max(0.05f, std::round(factor * 10.0f) / 10.0f);
            if (a == 0) delta.scale_factors.x = factor;
            else if (a == 1) delta.scale_factors.y = factor;
            else delta.scale_factors.z = factor;
            if (b == 0) delta.scale_factors.x = factor;
            else if (b == 1) delta.scale_factors.y = factor;
            else delta.scale_factors.z = factor;
        } else {
            float t = 0.0f;
            if (!gizmoAxisParameter(camera, viewport, frame.origin, axisVector(frame, handle), mouse_x, mouse_y,
                                    &t)) {
                return false;
            }
            float factor = 1.0f + (t - state.start_axis_t) / std::max(1.0f, frame.length);
            factor = std::max(0.05f, factor);
            if (snap) factor = std::max(0.05f, std::round(factor * 10.0f) / 10.0f);
            if (handle == 0) delta.scale_factors.x = factor;
            else if (handle == 1) delta.scale_factors.y = factor;
            else delta.scale_factors.z = factor;
        }
    } else {
        if (handle > kGizmoHandleZ) return false;
        core::Vec3 u(0.0f), v(0.0f);
        ringBasis(frame, handle, &u, &v);
        float angle = 0.0f;
        if (!gizmoRingAngle(camera, viewport, frame.origin, axisVector(frame, handle), u, mouse_x, mouse_y,
                            &angle)) {
            return false;
        }
        float diff = angle - state.start_ring_angle;
        while (diff > 3.14159265f) diff -= 6.2831853f;
        while (diff < -3.14159265f) diff += 6.2831853f;
        if (snap) diff = std::round(diff / 0.26179938f) * 0.26179938f;  // 15°
        delta.rotation_angle = diff;
    }
    *out_delta = delta;
    return true;
}

}  // namespace editor
}  // namespace cec
