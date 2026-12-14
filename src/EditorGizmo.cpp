#include "EditorApp.h"

#include <algorithm>
#include <cmath>

#include "cec/core/Log.h"

namespace cec {
namespace editor {

namespace detail_editorgizmo {

const core::Vec3 kAxisX(1.0f, 0.0f, 0.0f);
const core::Vec3 kAxisY(0.0f, 1.0f, 0.0f);
const core::Vec3 kAxisZ(0.0f, 0.0f, 1.0f);

const core::Vec3 kColorX(0.95f, 0.36f, 0.32f);
const core::Vec3 kColorY(0.50f, 0.86f, 0.42f);
const core::Vec3 kColorZ(0.38f, 0.62f, 0.98f);
const core::Vec3 kColorHot(1.0f, 0.90f, 0.35f);

core::Vec3 axisVector(int axis) {
    if (axis == 0) return kAxisX;
    if (axis == 1) return kAxisY;
    return kAxisZ;
}

core::Vec3 axisColor(int axis) {
    if (axis == 0) return kColorX;
    if (axis == 1) return kColorY;
    return kColorZ;
}

// 点到线段的屏幕距离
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

}  // namespace detail_editorgizmo
using namespace detail_editorgizmo;

bool EditorApp::projectToCanvas(const core::Vec3& world, float* out_x, float* out_y) const {
    core::Vec4 clip = camera_.projection() * camera_.view() * core::Vec4(world, 1.0f);
    if (clip.w <= 1e-4f) return false;
    float ndc_x = clip.x / clip.w;
    float ndc_y = clip.y / clip.w;
    *out_x = (ndc_x * 0.5f + 0.5f) * static_cast<float>(canvas_.w);
    *out_y = (0.5f - ndc_y * 0.5f) * static_cast<float>(canvas_.h);
    return true;
}

float EditorApp::gizmoLength(const core::Vec3& center) const {
    float dist = core::length(camera_.position() - center);
    return core::clampf(dist * 0.11f, 5.0f, 60.0f);
}

void EditorApp::drawTransformGizmo() {
    const core::SceneObject* obj = world_.findObject(selected_object_id_);
    if (!obj || tool_ != ToolMode::Object) return;

    const core::Vec3 center = obj->position;
    const float len = gizmoLength(center);
    const int hot = (gizmo_drag_axis_ >= 0) ? gizmo_drag_axis_ : gizmo_axis_;

    auto colorOf = [&](int axis) { return (hot == axis) ? kColorHot : axisColor(axis); };

    if (transform_mode_ == TransformMode::Rotate) {
        // 三个旋转环：分别绕 X / Y / Z
        const int segments = 64;
        for (int axis = 0; axis < 3; ++axis) {
            core::Vec3 n = axisVector(axis);
            core::Vec3 u = (axis == 1) ? kAxisX : kAxisY;
            core::Vec3 v = core::cross(n, u);
            core::Vec3 prev(0.0f);
            for (int i = 0; i <= segments; ++i) {
                float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
                core::Vec3 p = center + (u * std::cos(a) + v * std::sin(a)) * len;
                if (i > 0) rasterizer_.drawLine(prev, p, colorOf(axis), 1.0f, false);
                prev = p;
            }
        }
        return;
    }

    for (int axis = 0; axis < 3; ++axis) {
        const core::Vec3 dir = axisVector(axis);
        const core::Vec3 tip = center + dir * len;
        const core::Vec3 color = colorOf(axis);
        rasterizer_.drawLine(center, tip, color, 1.0f, false);

        // 箭头 / 方块：用三根短线拼一个小十字，方向随轴变化也看得清
        const float h = len * 0.09f;
        core::Vec3 side_a = (axis == 1) ? kAxisX : kAxisY;
        core::Vec3 side_b = core::cross(dir, side_a);
        if (transform_mode_ == TransformMode::Move) {
            // 箭头：从 tip 往前一点，向两侧收成锥形
            core::Vec3 back = tip - dir * (h * 1.6f);
            rasterizer_.drawLine(tip, back + side_a * h, color, 1.0f, false);
            rasterizer_.drawLine(tip, back - side_a * h, color, 1.0f, false);
            rasterizer_.drawLine(tip, back + side_b * h, color, 1.0f, false);
            rasterizer_.drawLine(tip, back - side_b * h, color, 1.0f, false);
        } else {
            // 缩放：小方块轮廓
            for (int i = 0; i < 4; ++i) {
                core::Vec3 a = (i == 0 || i == 3) ? side_a * h : -side_a * h;
                core::Vec3 b = (i < 2) ? side_b * h : -side_b * h;
                core::Vec3 c = ((i == 0 || i == 3) ? -side_a : side_a) * h;
                core::Vec3 d = (i < 2) ? -side_b * h : side_b * h;
                rasterizer_.drawLine(tip + a + b, tip + c + d, color, 1.0f, false);
            }
        }
    }
}

int EditorApp::pickGizmoAxis(int canvas_x, int canvas_y) const {
    const core::SceneObject* obj = world_.findObject(selected_object_id_);
    if (!obj || tool_ != ToolMode::Object) return -1;

    const core::Vec3 center = obj->position;
    const float len = gizmoLength(center);
    const float px = static_cast<float>(canvas_x);
    const float py = static_cast<float>(canvas_y);

    float cx = 0.0f, cy = 0.0f;
    if (!projectToCanvas(center, &cx, &cy)) return -1;

    if (transform_mode_ == TransformMode::Rotate) {
        int best = -1;
        float best_dist = 10.0f;
        for (int axis = 0; axis < 3; ++axis) {
            core::Vec3 n = axisVector(axis);
            core::Vec3 u = (axis == 1) ? kAxisX : kAxisY;
            core::Vec3 v = core::cross(n, u);
            float prev_x = 0.0f, prev_y = 0.0f;
            bool have_prev = false;
            for (int i = 0; i <= 64; ++i) {
                float a = 6.2831853f * static_cast<float>(i) / 64.0f;
                core::Vec3 p = center + (u * std::cos(a) + v * std::sin(a)) * len;
                float sx = 0.0f, sy = 0.0f;
                if (!projectToCanvas(p, &sx, &sy)) {
                    have_prev = false;
                    continue;
                }
                if (have_prev) {
                    float d = distanceToSegment(px, py, prev_x, prev_y, sx, sy);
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

    int best = -1;
    float best_dist = 9.0f;
    for (int axis = 0; axis < 3; ++axis) {
        float tx = 0.0f, ty = 0.0f;
        if (!projectToCanvas(center + axisVector(axis) * len, &tx, &ty)) continue;
        float d = distanceToSegment(px, py, cx, cy, tx, ty);
        if (d < best_dist) {
            best_dist = d;
            best = axis;
        }
    }
    return best;
}

// 求「鼠标射线」与「过 center、方向 axis 的直线」的最近点参数 t（沿轴的世界距离）
bool EditorApp::axisParameter(const core::Vec3& center, int axis, int canvas_x, int canvas_y, float* out_t) const {
    core::Ray ray = camera_.rayFromScreen(canvas_x, canvas_y);
    core::Vec3 dir = axisVector(axis);
    core::Vec3 w0 = center - ray.origin;
    float b = core::dot(dir, ray.dir);
    float d = core::dot(dir, w0);
    float e = core::dot(ray.dir, w0);
    float denom = 1.0f - b * b;  // |dir| = |ray.dir| = 1
    if (std::fabs(denom) < 1e-4f) return false;
    *out_t = (b * e - d) / denom;
    return true;
}

bool EditorApp::ringAngle(const core::Vec3& center, int axis, int canvas_x, int canvas_y, float* out_angle) const {
    core::Ray ray = camera_.rayFromScreen(canvas_x, canvas_y);
    core::Vec3 n = axisVector(axis);
    float denom = core::dot(ray.dir, n);
    if (std::fabs(denom) < 1e-4f) return false;
    float t = core::dot(center - ray.origin, n) / denom;
    if (t <= 0.0f) return false;
    core::Vec3 hit = ray.origin + ray.dir * t;
    core::Vec3 u = (axis == 1) ? kAxisX : kAxisY;
    core::Vec3 v = core::cross(n, u);
    core::Vec3 d = hit - center;
    *out_angle = std::atan2(core::dot(d, v), core::dot(d, u));
    return true;
}

void EditorApp::beginGizmoDrag(int axis, int canvas_x, int canvas_y) {
    core::SceneObject* obj = world_.findObject(selected_object_id_);
    if (!obj) return;

    gizmo_drag_axis_ = axis;
    gizmo_start_pos_ = obj->position;
    gizmo_start_scale_ = obj->scale;
    gizmo_start_rot_ = obj->rotation;
    gizmo_start_t_ = 0.0f;
    gizmo_start_angle_ = 0.0f;
    gizmo_drag_undo_ = false;

    if (transform_mode_ == TransformMode::Rotate) {
        ringAngle(obj->position, axis, canvas_x, canvas_y, &gizmo_start_angle_);
    } else {
        axisParameter(obj->position, axis, canvas_x, canvas_y, &gizmo_start_t_);
    }
}

void EditorApp::updateGizmoDrag(int canvas_x, int canvas_y) {
    core::SceneObject* obj = world_.findObject(selected_object_id_);
    if (!obj || gizmo_drag_axis_ < 0) return;

    const int axis = gizmo_drag_axis_;
    const bool snap = input_.shift;

    if (transform_mode_ == TransformMode::Move) {
        float t = 0.0f;
        if (!axisParameter(gizmo_start_pos_, axis, canvas_x, canvas_y, &t)) return;
        float delta = t - gizmo_start_t_;
        if (snap) delta = std::round(delta);
        core::Vec3 target = gizmo_start_pos_ + axisVector(axis) * delta;
        if (core::length(target - obj->position) > 1e-4f) {
            if (!gizmo_drag_undo_) {
                pushUndo(Str::UndoTransform);
                gizmo_drag_undo_ = true;
            }
            obj->position = target;
            setStatus(trf(Str::StatusObjectMoved, static_cast<double>(target.x), static_cast<double>(target.y),
                          static_cast<double>(target.z)));
        }
        return;
    }

    if (transform_mode_ == TransformMode::Scale) {
        float t = 0.0f;
        if (!axisParameter(gizmo_start_pos_, axis, canvas_x, canvas_y, &t)) return;
        float len = gizmoLength(gizmo_start_pos_);
        float factor = 1.0f + (t - gizmo_start_t_) / std::max(1.0f, len);
        factor = std::max(0.05f, factor);
        if (snap) factor = std::max(0.05f, std::round(factor * 10.0f) / 10.0f);
        core::Vec3 scale = gizmo_start_scale_;
        if (axis == 0) scale.x = std::max(0.05f, gizmo_start_scale_.x * factor);
        if (axis == 1) scale.y = std::max(0.05f, gizmo_start_scale_.y * factor);
        if (axis == 2) scale.z = std::max(0.05f, gizmo_start_scale_.z * factor);
        if (!gizmo_drag_undo_) {
            pushUndo(Str::UndoTransform);
            gizmo_drag_undo_ = true;
        }
        obj->scale = scale;
        setStatus(trf(Str::StatusObjectScaled, static_cast<double>(scale.x), static_cast<double>(scale.y),
                      static_cast<double>(scale.z)));
        return;
    }

    // Rotate
    float angle = 0.0f;
    if (!ringAngle(gizmo_start_pos_, axis, canvas_x, canvas_y, &angle)) return;
    float delta = angle - gizmo_start_angle_;
    while (delta > 3.14159265f) delta -= 6.2831853f;
    while (delta < -3.14159265f) delta += 6.2831853f;
    if (snap) delta = std::round(delta / 0.26179938f) * 0.26179938f;  // 15°
    core::Vec3 rotation = gizmo_start_rot_;
    if (axis == 0) rotation.x = gizmo_start_rot_.x + delta;
    if (axis == 1) rotation.y = gizmo_start_rot_.y + delta;
    if (axis == 2) rotation.z = gizmo_start_rot_.z + delta;
    if (!gizmo_drag_undo_) {
        pushUndo(Str::UndoTransform);
        gizmo_drag_undo_ = true;
    }
    obj->rotation = rotation;
    setStatus(trf(Str::StatusObjectRotated, static_cast<double>(rotation.x * core::kRadToDeg),
                  static_cast<double>(rotation.y * core::kRadToDeg),
                  static_cast<double>(rotation.z * core::kRadToDeg)));
}

}  // namespace editor
}  // namespace cec
