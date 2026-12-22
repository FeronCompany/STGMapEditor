#include "editor/EditorContext.h"
#include "scene/ActorClasses.h"
#include "scene/ColliderComponent.h"
#include "render/Sun.h"
#include "render/Image.h"
#include "diagnostics/Log.h"
#include "ui/Theme.h"
#include "ui/ViewportWidgets.h"
#include "i18n/I18n.h"
#include "app/EditorFormat.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <locale>
#include <memory>
#include <string>
#include <vector>

namespace cec {
namespace editor {
namespace detail_editorgizmo {

const core::Vec3 kColorHot(1.0f, 0.90f, 0.35f);

// 太阳方向环命中检测使用的点线屏幕距离。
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

bool ViewportController::projectToCanvas(const core::Vec3& world, float* out_x, float* out_y) const {
    core::Vec4 clip = ctx_->view.camera_.projection() * ctx_->view.camera_.view() * core::Vec4(world, 1.0f);
    if (clip.w <= 1e-4f) return false;
    float ndc_x = clip.x / clip.w;
    float ndc_y = clip.y / clip.w;
    *out_x = (ndc_x * 0.5f + 0.5f) * static_cast<float>(ctx_->layout.canvas_.w);
    *out_y = (0.5f - ndc_y * 0.5f) * static_cast<float>(ctx_->layout.canvas_.h);
    return true;
}

bool ViewportController::lightRangeHandleScreen(float* out_cx, float* out_cy, float* out_hx, float* out_hy,
                                       float* out_ppm) const {
    const auto& lights = ctx_->document.world_.lights();
    if (ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= static_cast<int>(lights.size())) return false;
    const core::Light& light = lights[static_cast<size_t>(ctx_->selection.selected_light_)];
    core::Vec3 forward = ctx_->view.camera_.target - ctx_->view.camera_.position();
    if (core::length(forward) < 1e-5f) return false;
    forward = core::normalize(forward);
    core::Vec3 right = core::cross(forward, core::Vec3(0.0f, 1.0f, 0.0f));
    if (core::length(right) < 1e-4f) right = core::Vec3(1.0f, 0.0f, 0.0f);
    else right = core::normalize(right);
    const float radius = std::max(1.0f, light.radius);
    float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f;
    if (!projectToCanvas(light.position, &cx, &cy)) return false;
    if (!projectToCanvas(light.position + right * radius, &hx, &hy)) return false;
    const float dx = hx - cx;
    const float dy = hy - cy;
    const float pixels = std::sqrt(dx * dx + dy * dy);
    if (pixels < 0.5f) return false;
    if (out_cx) *out_cx = cx;
    if (out_cy) *out_cy = cy;
    if (out_hx) *out_hx = hx;
    if (out_hy) *out_hy = hy;
    if (out_ppm) *out_ppm = pixels / radius;
    return true;
}

float ViewportController::lightDirectionHandleLength(const core::Vec3& position) const {
    return gizmoLength(position) * 1.25f;
}

bool ViewportController::lightDirectionHandleScreen(float* out_hx, float* out_hy) const {
    const auto& lights = ctx_->document.world_.lights();
    if (ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= static_cast<int>(lights.size())) return false;
    const core::Light& light = lights[static_cast<size_t>(ctx_->selection.selected_light_)];
    if (light.type == core::LightType::Point) return false;
    const float dir_len = core::length(light.direction);
    if (dir_len <= 1e-5f) return false;
    const core::Vec3 handle = light.position + light.direction * (lightDirectionHandleLength(light.position) / dir_len);
    float hx = 0.0f, hy = 0.0f;
    if (!projectToCanvas(handle, &hx, &hy)) return false;
    if (out_hx) *out_hx = hx;
    if (out_hy) *out_hy = hy;
    return true;
}

float ViewportController::gizmoLength(const core::Vec3& center) const {
    return transformGizmoLength(ctx_->view.camera_, center, 5.0f, 60.0f, 0.11f);
}

core::Vec3 ViewportController::sunOrbitCenter() const { return core::Vec3(0.0f, 90.0f, 0.0f); }

core::Vec3 ViewportController::sunToSunDir() const {
    core::Vec3 dir = ctx_->document.world_.sun().direction;
    const float dir_len = core::length(dir);
    return dir_len > 1e-5f ? dir * (-1.0f / dir_len) : core::Vec3(0.0f, 1.0f, 0.0f);
}

core::Vec3 ViewportController::sunUpTiltDir(float north_south_deg) const {
    const float n = north_south_deg * core::kDegToRad;
    return core::Vec3(0.0f, std::sin(n), -std::cos(n));
}

core::Vec3 ViewportController::sunIconCenter() const {
    // 太阳图标固定在地图中心上空（不可移动）；太阳方向由方向手柄 / 旋转线调整。
    return sunOrbitCenter();
}

core::Vec3 ViewportController::skyIconCenter() const {
    // 天空/云朵图标固定在太阳图标旁（不可移动），用于选中天空效果后编辑云层参数。
    return sunOrbitCenter() + core::Vec3(-52.0f, -6.0f, 0.0f);
}

float ViewportController::skyIconWorldSize() const {
    const float dist = core::length(ctx_->view.camera_.position() - skyIconCenter());
    return core::clampf(dist * 0.032f, 4.0f, 44.0f);
}

bool ViewportController::skyIconScreen(float* out_cx, float* out_cy, float* out_radius) const {
    const core::Vec3 center = skyIconCenter();
    float cx = 0.0f, cy = 0.0f;
    if (!projectToCanvas(center, &cx, &cy)) return false;
    core::Vec3 fwd = ctx_->view.camera_.target - ctx_->view.camera_.position();
    if (core::length(fwd) < 1e-5f) return false;
    fwd = core::normalize(fwd);
    core::Vec3 right = core::cross(fwd, core::Vec3(0.0f, 1.0f, 0.0f));
    if (core::length(right) < 1e-4f) right = core::Vec3(1.0f, 0.0f, 0.0f);
    else right = core::normalize(right);
    float hx = 0.0f, hy = 0.0f;
    if (!projectToCanvas(center + right * (skyIconWorldSize() * 1.9f), &hx, &hy)) return false;
    const float dx = hx - cx;
    const float dy = hy - cy;
    const float radius = std::max(16.0f, std::sqrt(dx * dx + dy * dy));
    if (out_cx) *out_cx = cx;
    if (out_cy) *out_cy = cy;
    if (out_radius) *out_radius = radius;
    return true;
}

bool ViewportController::hitSkyIcon(int canvas_x, int canvas_y) const {
    if (!ctx_->document.world_.sky().enabled) return false;
    float cx = 0.0f, cy = 0.0f, radius = 0.0f;
    if (!skyIconScreen(&cx, &cy, &radius)) return false;
    const float dx = static_cast<float>(canvas_x) - cx;
    const float dy = static_cast<float>(canvas_y) - cy;
    return dx * dx + dy * dy <= radius * radius;
}

float ViewportController::sunDirectionHandleLength() const {
    return core::clampf(gizmoLength(sunOrbitCenter()) * 1.1f, 8.0f, 48.0f);
}

core::Vec3 ViewportController::sunDirectionHandleWorld() const {
    // 方向柄固定在太阳图标正下方（相机无滚转，世界竖直向下即屏幕正下方）。
    return sunIconCenter() - core::Vec3(0.0f, gizmoLength(sunOrbitCenter()) * 0.55f, 0.0f);
}

core::Vec3 ViewportController::sunNorthSouthKnobWorld() const {
    return sunOrbitCenter() + sunUpTiltDir(ctx_->sun_sky.sun_north_south_) * sunDirectionHandleLength();
}

bool ViewportController::sunDirectionHandleScreen(float* out_hx, float* out_hy) const {
    float hx = 0.0f, hy = 0.0f;
    if (!projectToCanvas(sunDirectionHandleWorld(), &hx, &hy)) return false;
    if (out_hx) *out_hx = hx;
    if (out_hy) *out_hy = hy;
    return true;
}

bool ViewportController::sunRingAngleAt(int ring, int canvas_x, int canvas_y, float* out_angle) const {
    if (ring != 1) return false;
    const core::Vec3 center = sunOrbitCenter();
    core::Ray ray = ctx_->view.camera_.rayFromScreen(canvas_x, canvas_y);
    // 纬度（南北向）环：南北竖直平面（Y-Z 平面）内绕东西轴旋转。
    const core::Vec3 normal(1.0f, 0.0f, 0.0f);
    const float denom = core::dot(ray.dir, normal);
    if (std::fabs(denom) < 1e-5f) return false;
    const float t = core::dot(center - ray.origin, normal) / denom;
    if (t <= 0.0f) return false;
    const core::Vec3 hit = ray.origin + ray.dir * t;
    const core::Vec3 d = hit - center;
    if (out_angle) *out_angle = std::atan2(d.y, -d.z);
    return true;
}

bool ViewportController::hitSunRing(int canvas_x, int canvas_y, int* out_ring) const {
    const core::Vec3 center = sunOrbitCenter();
    const float radius = sunDirectionHandleLength();
    const float px = static_cast<float>(canvas_x);
    const float py = static_cast<float>(canvas_y);
    // 先判纬度滑块。
    float nx = 0.0f, ny = 0.0f;
    if (projectToCanvas(sunNorthSouthKnobWorld(), &nx, &ny)) {
        const float dx = px - nx;
        const float dy = py - ny;
        if (dx * dx + dy * dy <= 14.0f * 14.0f) {
            if (out_ring) *out_ring = 1;
            return true;
        }
    }
    // 再按屏幕距离判纬度旋转线。
    float prev_x = 0.0f, prev_y = 0.0f;
    bool have_prev = false;
    const int steps = 36;
    for (int i = 0; i <= steps; ++i) {
        const float a = core::kPi * static_cast<float>(i) / static_cast<float>(steps);
        const core::Vec3 p = center + core::Vec3(0.0f, std::sin(a), -std::cos(a)) * radius;
        float sx = 0.0f, sy = 0.0f;
        if (!projectToCanvas(p, &sx, &sy)) {
            have_prev = false;
            continue;
        }
        if (have_prev) {
            const float d = distanceToSegment(px, py, prev_x, prev_y, sx, sy);
            if (d < 10.0f) {
                if (out_ring) *out_ring = 1;
                return true;
            }
        }
        prev_x = sx;
        prev_y = sy;
        have_prev = true;
    }
    return false;
}

void ViewportController::beginSunRingDrag(int ring, int canvas_x, int canvas_y) {
    ctx_->sun_sky.sun_drag_ring_ = ring;
    ctx_->sun_sky.sunAnglesFromDirection(ctx_->document.world_.sun().direction, &ctx_->sun_sky.sun_drag_start_ns_, &ctx_->sun_sky.sun_drag_start_el_);
    ctx_->sun_sky.sun_drag_start_angle_ = 0.0f;
    ctx_->sun_sky.sun_drag_angle_valid_ = sunRingAngleAt(ring, canvas_x, canvas_y, &ctx_->sun_sky.sun_drag_start_angle_);
}

void ViewportController::updateSunRingDrag(int canvas_x, int canvas_y) {
    if (ctx_->sun_sky.sun_drag_ring_ != 1) return;
    float angle = 0.0f;
    if (!sunRingAngleAt(ctx_->sun_sky.sun_drag_ring_, canvas_x, canvas_y, &angle)) return;
    if (!ctx_->sun_sky.sun_drag_angle_valid_) {
        ctx_->sun_sky.sun_drag_start_angle_ = angle;
        ctx_->sun_sky.sun_drag_angle_valid_ = true;
        return;
    }
    float delta = angle - ctx_->sun_sky.sun_drag_start_angle_;
    while (delta > core::kPi) delta -= 2.0f * core::kPi;
    while (delta < -core::kPi) delta += 2.0f * core::kPi;
    float ns = ctx_->sun_sky.sun_drag_start_ns_ + delta * core::kRadToDeg;
    if (ctx_->input.shift) ns = std::round(ns / 15.0f) * 15.0f;
    // 纬度旋转线只改轨道倾角 0~180°，太阳高度角（时间）保持不变。
    ns = core::clampf(ns, 0.0f, 180.0f);
    const float el = ctx_->sun_sky.sun_drag_start_el_;
    const core::Vec3 new_dir = ctx_->sun_sky.sunDirectionFromAngles(ns, el);
    if (core::length(new_dir - ctx_->document.world_.sun().direction) > 1e-4f) {
        ctx_->document.world_.sun().direction = new_dir;
        ctx_->sun_sky.sun_north_south_ = ns;
        ctx_->sun_sky.sun_elevation_ = el;
        // 拖拽环直接改方向，这里同步回纬度，保持面板输入一致。
        ctx_->sun_sky.sun_latitude_ = core::sunLatitudeFromArcAngle(ns);
        ctx_->status.setStatus(trf(Str::StatusSunDirection, static_cast<double>(new_dir.x),
                      static_cast<double>(new_dir.y), static_cast<double>(new_dir.z)));
    }
}

void ViewportController::drawSunDirectionRings() {
    const core::Vec3 center = sunOrbitCenter();
    const float radius = sunDirectionHandleLength();
    const int segments = 72;
    const bool ns_hot = (ctx_->sun_sky.sun_drag_ring_ == 1) || (ctx_->sun_sky.sun_drag_ring_ < 0 && ctx_->sun_sky.sun_hover_ring_ == 1);
    const core::Vec3 ns_color = ns_hot ? kColorHot : core::Vec3(0.45f, 0.82f, 1.0f);
    core::Vec3 prev_ns(0.0f);
    for (int i = 0; i <= segments / 2; ++i) {
        const float a = core::kPi * static_cast<float>(i) / static_cast<float>(segments / 2);
        const core::Vec3 p_ns = center + core::Vec3(0.0f, std::sin(a), -std::cos(a)) * radius;
        if (i > 0) {
            ctx_->rasterizer.drawLine(prev_ns, p_ns, ns_color, ns_hot ? 1.0f : 0.85f, false, 0.0f, 0.0f, 0.0f,
                                 ns_hot ? 3 : 2);
        }
        prev_ns = p_ns;
    }
    ctx_->rasterizer.drawLine(center, sunNorthSouthKnobWorld(), ns_color, 0.8f, false, 0.0f, 0.0f, 0.0f, 2);
}

bool ViewportController::selectedTransformCenter(core::Vec3* out_center, bool* out_is_light) const {
    const core::Actor* obj = ctx_->document.world_.findActor(ctx_->selection.selected_object_id_);
    if (obj) {
        *out_center = obj->position();
        if (out_is_light) *out_is_light = false;
        return true;
    }
    const auto& lights = ctx_->document.world_.lights();
    if (ctx_->selection.selected_light_ >= 0 && ctx_->selection.selected_light_ < static_cast<int>(lights.size())) {
        const core::Light& light = lights[static_cast<size_t>(ctx_->selection.selected_light_)];
        if (ctx_->interaction.light_axes_hidden_ && light.type != core::LightType::Point) {
            const float dir_len = core::length(light.direction);
            if (dir_len > 1e-5f) {
                *out_center = light.position + light.direction * (lightDirectionHandleLength(light.position) / dir_len);
            } else {
                *out_center = light.position;
            }
        } else {
            *out_center = light.position;
        }
        if (out_is_light) *out_is_light = true;
        return true;
    }
    return false;
}

bool ViewportController::selectedTransformEditable(core::Vec3** out_pos, core::Vec3** out_rot, core::Vec3** out_scale,
                                          bool* out_is_light) {
    core::Actor* obj = ctx_->document.world_.findActor(ctx_->selection.selected_object_id_);
    if (obj) {
        if (out_pos) *out_pos = &obj->position();
        if (out_rot) *out_rot = &obj->rotation();
        if (out_scale) *out_scale = &obj->scale();
        if (out_is_light) *out_is_light = false;
        return true;
    }
    auto& lights = ctx_->document.world_.lights();
    if (ctx_->selection.selected_light_ >= 0 && ctx_->selection.selected_light_ < static_cast<int>(lights.size())) {
        core::Light& light = lights[static_cast<size_t>(ctx_->selection.selected_light_)];
        if (out_pos) *out_pos = &light.position;
        if (out_rot) *out_rot = nullptr;
        if (out_scale) *out_scale = nullptr;
        if (out_is_light) *out_is_light = true;
        return true;
    }
    return false;
}

core::Light* ViewportController::selectedDirectionLight() {
    if (!ctx_->interaction.light_axes_hidden_) return nullptr;
    auto& lights = ctx_->document.world_.lights();
    if (ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= static_cast<int>(lights.size())) return nullptr;
    core::Light& light = lights[static_cast<size_t>(ctx_->selection.selected_light_)];
    if (light.type == core::LightType::Point) return nullptr;
    return &light;
}

void ViewportController::drawTransformGizmo() {
    if (ctx_->tool.tool_ != ToolMode::Object) return;
    if (ctx_->sun_sky.sun_direction_active_) {
        drawSunDirectionRings();
        return;
    }
    core::Vec3 center(0.0f);
    bool is_light = false;
    if (!selectedTransformCenter(&center, &is_light)) return;

    // 光源只保留 XYZ 移动轴线与双轴平面，不提供旋转/缩放 gizmo。
    const TransformMode mode = is_light ? TransformMode::Move : ctx_->tool.transform_mode_;
    TransformGizmoFrame frame;
    frame.origin = center;
    frame.length = gizmoLength(center);
    const int hot = (ctx_->interaction.gizmo_drag_axis_ >= 0) ? ctx_->interaction.gizmo_drag_axis_ : ctx_->interaction.gizmo_axis_;
    drawTransformGizmoHandles(ctx_->rasterizer, frame, mode, hot, ctx_->document.axisMode());
}

int ViewportController::pickGizmoAxis(int canvas_x, int canvas_y) const {
    if (ctx_->tool.tool_ != ToolMode::Object) return kGizmoHandleNone;
    core::Vec3 center(0.0f);
    bool is_light = false;
    if (!selectedTransformCenter(&center, &is_light)) return kGizmoHandleNone;
    const TransformMode mode = is_light ? TransformMode::Move : ctx_->tool.transform_mode_;
    TransformGizmoFrame frame;
    frame.origin = center;
    frame.length = gizmoLength(center);
    const GizmoViewport viewport{0, 0, std::max(1, ctx_->layout.canvas_.w), std::max(1, ctx_->layout.canvas_.h)};
    return pickTransformGizmoHandle(ctx_->view.camera_, viewport, frame, mode, ctx_->document.axisMode(), canvas_x, canvas_y);
}

void ViewportController::beginGizmoDrag(int axis, int canvas_x, int canvas_y) {
    core::Vec3* pos = nullptr;
    core::Vec3* rot = nullptr;
    core::Vec3* scale = nullptr;
    bool is_light = false;
    if (!selectedTransformEditable(&pos, &rot, &scale, &is_light)) return;

    ctx_->interaction.gizmo_drag_axis_ = axis;
    core::Light* dir_light = selectedDirectionLight();
    ctx_->interaction.gizmo_drag_direction_ = dir_light != nullptr;
    if (dir_light) {
        const float dir_len = core::length(dir_light->direction);
        const core::Vec3 dir =
            dir_len > 1e-5f ? dir_light->direction * (1.0f / dir_len) : core::Vec3(0.0f, -1.0f, 0.0f);
        ctx_->interaction.gizmo_start_pos_ = dir_light->position + dir * lightDirectionHandleLength(dir_light->position);
    } else {
        ctx_->interaction.gizmo_start_pos_ = *pos;
    }
    ctx_->interaction.gizmo_start_scale_ = (scale && !is_light) ? *scale : core::Vec3(1.0f);
    ctx_->interaction.gizmo_start_rot_ = rot ? *rot : core::Vec3(0.0f);
    ctx_->interaction.gizmo_drag_undo_ = false;

    const TransformMode mode = is_light ? TransformMode::Move : ctx_->tool.transform_mode_;
    TransformGizmoFrame frame;
    frame.origin = ctx_->interaction.gizmo_start_pos_;
    frame.length = gizmoLength(ctx_->interaction.gizmo_start_pos_);
    const GizmoViewport viewport{0, 0, std::max(1, ctx_->layout.canvas_.w), std::max(1, ctx_->layout.canvas_.h)};
    ctx_->interaction.gizmo_drag_state_ = TransformGizmoDragState();
    if (!beginTransformGizmoDrag(ctx_->view.camera_, viewport, frame, mode, axis, canvas_x, canvas_y, &ctx_->interaction.gizmo_drag_state_)) {
        ctx_->interaction.gizmo_drag_axis_ = kGizmoHandleNone;
        ctx_->interaction.gizmo_drag_direction_ = false;
    }
}

void ViewportController::updateGizmoDrag(int canvas_x, int canvas_y) {
    core::Vec3* pos = nullptr;
    core::Vec3* rot = nullptr;
    core::Vec3* scale = nullptr;
    bool is_light = false;
    if (!selectedTransformEditable(&pos, &rot, &scale, &is_light) || ctx_->interaction.gizmo_drag_axis_ < 0) return;

    const int axis = ctx_->interaction.gizmo_drag_axis_;
    const TransformMode mode = is_light ? TransformMode::Move : ctx_->tool.transform_mode_;
    const GizmoViewport viewport{0, 0, std::max(1, ctx_->layout.canvas_.w), std::max(1, ctx_->layout.canvas_.h)};
    TransformGizmoDelta delta;
    if (!updateTransformGizmoDrag(ctx_->view.camera_, viewport, ctx_->interaction.gizmo_drag_state_, canvas_x, canvas_y, ctx_->input.shift, &delta)) {
        return;
    }

    if (mode == TransformMode::Move) {
        const core::Vec3 target = ctx_->interaction.gizmo_start_pos_ + delta.translation;
        if (ctx_->interaction.gizmo_drag_direction_) {
            if (core::Light* dir_light = selectedDirectionLight()) {
                const core::Vec3 delta_dir = target - dir_light->position;
                if (core::length(delta_dir) > 1e-5f) {
                    const core::Vec3 new_dir = core::normalize(delta_dir);
                    if (core::length(new_dir - dir_light->direction) > 1e-4f) {
                        if (!ctx_->interaction.gizmo_drag_undo_) {
                            ctx_->history.pushUndo(Str::UndoTransformLight);
                            ctx_->interaction.gizmo_drag_undo_ = true;
                        }
                        dir_light->direction = new_dir;
                        ctx_->status.setStatus(trf(Str::StatusLightDirection, ctx_->selection.selected_light_ + 1, static_cast<double>(new_dir.x),
                                      static_cast<double>(new_dir.y), static_cast<double>(new_dir.z)));
                    }
                }
            }
            return;
        }
        if (core::length(target - *pos) > 1e-4f) {
            if (!ctx_->interaction.gizmo_drag_undo_) {
                ctx_->history.pushUndo(is_light ? Str::UndoTransformLight : Str::UndoTransform);
                ctx_->interaction.gizmo_drag_undo_ = true;
            }
            *pos = target;
            const core::Vec3 user_target = core::axisVectorFromInternal(ctx_->document.axisMode(), target);
            if (is_light) {
                ctx_->status.setStatus(trf(Str::StatusLightMoved, ctx_->selection.selected_light_ + 1, static_cast<double>(user_target.x),
                              static_cast<double>(user_target.y), static_cast<double>(user_target.z)));
            } else {
                ctx_->status.setStatus(trf(Str::StatusObjectMoved, static_cast<double>(user_target.x),
                              static_cast<double>(user_target.y), static_cast<double>(user_target.z)));
            }
        }
        return;
    }

    if (mode == TransformMode::Scale) {
        if (!scale) return;
        core::Vec3 next_scale = ctx_->interaction.gizmo_start_scale_;
        auto scaleAxis = [&](int ax, float factor) {
            if (ax == 0) next_scale.x = std::max(0.05f, ctx_->interaction.gizmo_start_scale_.x * factor);
            else if (ax == 1) next_scale.y = std::max(0.05f, ctx_->interaction.gizmo_start_scale_.y * factor);
            else if (ax == 2) next_scale.z = std::max(0.05f, ctx_->interaction.gizmo_start_scale_.z * factor);
        };
        if (axis >= kGizmoHandleXY) {
            int a = 0, b = 1;
            gizmoDualAxis(axis, &a, &b);
            scaleAxis(a, a == 0 ? delta.scale_factors.x : (a == 1 ? delta.scale_factors.y : delta.scale_factors.z));
            scaleAxis(b, b == 0 ? delta.scale_factors.x : (b == 1 ? delta.scale_factors.y : delta.scale_factors.z));
        } else {
            scaleAxis(axis, axis == 0 ? delta.scale_factors.x
                                      : (axis == 1 ? delta.scale_factors.y : delta.scale_factors.z));
        }
        if (!ctx_->interaction.gizmo_drag_undo_) {
            ctx_->history.pushUndo(Str::UndoTransform);
            ctx_->interaction.gizmo_drag_undo_ = true;
        }
        *scale = next_scale;
        ctx_->status.setStatus(trf(Str::StatusObjectScaled, static_cast<double>(next_scale.x),
                      static_cast<double>(next_scale.y), static_cast<double>(next_scale.z)));
        return;
    }

    if (!rot) return;
    core::Vec3 rotation = ctx_->interaction.gizmo_start_rot_;
    if (axis == 0) rotation.x = ctx_->interaction.gizmo_start_rot_.x + delta.rotation_angle;
    if (axis == 1) rotation.y = ctx_->interaction.gizmo_start_rot_.y + delta.rotation_angle;
    if (axis == 2) rotation.z = ctx_->interaction.gizmo_start_rot_.z + delta.rotation_angle;
    if (!ctx_->interaction.gizmo_drag_undo_) {
        ctx_->history.pushUndo(Str::UndoTransform);
        ctx_->interaction.gizmo_drag_undo_ = true;
    }
    *rot = rotation;
    ctx_->status.setStatus(trf(Str::StatusObjectRotated, static_cast<double>(rotation.x * core::kRadToDeg),
                  static_cast<double>(rotation.y * core::kRadToDeg),
                  static_cast<double>(rotation.z * core::kRadToDeg)));
}


namespace detail_editorscene {

// 为方向向量构造一组正交基（camera-independent，用于绘制圆锥/定向箭头）。
void lightBasis(const core::Vec3& dir, core::Vec3* out_right, core::Vec3* out_up) {
    const core::Vec3 up_hint =
        std::fabs(dir.y) > 0.95f ? core::Vec3(1.0f, 0.0f, 0.0f) : core::Vec3(0.0f, 1.0f, 0.0f);
    const core::Vec3 right = core::normalize(core::cross(dir, up_hint));
    if (out_right) *out_right = right;
    if (out_up) *out_up = core::normalize(core::cross(right, dir));
}

// 以光源位置为球心的范围球线框（三组相互垂直的大圆），用于点光源与定向光源的范围标识。
void drawRangeSphereWire(core::Rasterizer& rasterizer, const core::Vec3& origin, float radius,
                         const core::Vec3& color, float alpha, int width_px) {
    const int segments = 48;
    for (int plane = 0; plane < 3; ++plane) {
        std::vector<core::Vec3> points;
        points.reserve(static_cast<size_t>(segments));
        for (int k = 0; k < segments; ++k) {
            const float angle = 6.2831853f * static_cast<float>(k) / static_cast<float>(segments);
            const float c = std::cos(angle) * radius;
            const float s = std::sin(angle) * radius;
            if (plane == 0) points.push_back(origin + core::Vec3(c, 0.0f, s));
            else if (plane == 1) points.push_back(origin + core::Vec3(c, s, 0.0f));
            else points.push_back(origin + core::Vec3(0.0f, c, s));
        }
        rasterizer.drawPolyline(points, true, color, alpha, width_px, 0.0f);
    }
}

// 定向光源范围标识：沿照射方向拉伸的胶囊体线框（圆柱 + 两端半球盖）。
void drawCapsuleWire(core::Rasterizer& rasterizer, const core::Vec3& origin, const core::Vec3& dir,
                     const core::Vec3& right, const core::Vec3& up, float length, float cap_radius,
                     const core::Vec3& color, float alpha, int width_px) {
    const core::Vec3 a = origin;
    const core::Vec3 b = origin + dir * length;
    const int ring_segments = 32;
    for (int cap = 0; cap < 2; ++cap) {
        const core::Vec3 c = cap == 0 ? a : b;
        std::vector<core::Vec3> ring;
        ring.reserve(static_cast<size_t>(ring_segments));
        for (int k = 0; k < ring_segments; ++k) {
            const float angle = 6.2831853f * static_cast<float>(k) / static_cast<float>(ring_segments);
            ring.push_back(c + (right * std::cos(angle) + up * std::sin(angle)) * cap_radius);
        }
        rasterizer.drawPolyline(ring, true, color, alpha, width_px, 0.0f);
    }
    for (int k = 0; k < 4; ++k) {
        const float angle = 1.5707963f * static_cast<float>(k);
        const core::Vec3 radial = right * std::cos(angle) + up * std::sin(angle);
        rasterizer.drawLine(a + radial * cap_radius, b + radial * cap_radius, color, alpha, true, 0.0f, 0.0f, 0.0f,
                            width_px);
    }
    const int arc_segments = 12;
    for (int cap = 0; cap < 2; ++cap) {
        const core::Vec3 c = cap == 0 ? a : b;
        const core::Vec3 axis = cap == 0 ? dir * -1.0f : dir;
        for (int plane = 0; plane < 2; ++plane) {
            const core::Vec3 radial_axis = plane == 0 ? right : up;
            std::vector<core::Vec3> arc;
            arc.reserve(static_cast<size_t>(arc_segments + 1));
            for (int k = 0; k <= arc_segments; ++k) {
                const float t = 1.5707963f * static_cast<float>(k) / static_cast<float>(arc_segments);
                arc.push_back(c + axis * (cap_radius * std::sin(t)) + radial_axis * (cap_radius * std::cos(t)));
            }
            rasterizer.drawPolyline(arc, false, color, alpha, width_px, 0.0f);
        }
    }
}

// 按光源类型绘制范围可视化：点光源为三组大圆，圆锥光源为锥体线框，定向光源为胶囊体加平行箭头。
void drawLightScopeWire(core::Rasterizer& rasterizer, const core::Light& light, const core::Vec3& color, float alpha,
                        int width_px) {
    const core::Vec3 origin = light.position;
    const float radius = std::max(1.0f, light.radius);
    if (light.type == core::LightType::Point) {
        drawRangeSphereWire(rasterizer, origin, radius, color, alpha, width_px);
        return;
    }

    core::Vec3 dir = light.direction;
    const float dir_len = core::length(dir);
    dir = dir_len > 1e-5f ? dir * (1.0f / dir_len) : core::Vec3(0.0f, -1.0f, 0.0f);
    core::Vec3 right(1.0f, 0.0f, 0.0f), up(0.0f, 1.0f, 0.0f);
    lightBasis(dir, &right, &up);

    if (light.type == core::LightType::Spot) {
        const float half = core::clampf(light.cone_angle, 1.0f, 89.0f) * core::kDegToRad;
        const int segments = 32;
        std::vector<core::Vec3> boundary;
        boundary.reserve(static_cast<size_t>(segments));
        for (int k = 0; k < segments; ++k) {
            const float angle = 6.2831853f * static_cast<float>(k) / static_cast<float>(segments);
            const core::Vec3 radial = right * std::cos(angle) + up * std::sin(angle);
            const core::Vec3 ray_dir = dir * std::cos(half) + radial * std::sin(half);
            boundary.push_back(origin + ray_dir * radius);
        }
        rasterizer.drawPolyline(boundary, true, color, alpha, width_px, 0.0f);
        for (int k = 0; k < 8; ++k) {
            rasterizer.drawLine(origin, boundary[static_cast<size_t>(k * segments / 8)], color, alpha, true, 0.0f,
                                0.0f, 0.0f, width_px);
        }
        rasterizer.drawLine(origin, origin + dir * radius, color, alpha * 0.8f, true, 0.0f, 0.0f, 0.0f, width_px);
        return;
    }

    const float cap_radius = core::directionalLightCapRadius(radius);
    const float axis_len = std::max(0.0f, radius - cap_radius);
    drawCapsuleWire(rasterizer, origin, dir, right, up, axis_len, cap_radius, color, alpha * 0.8f, width_px);
    const float arrow_len = std::max(8.0f, std::min(radius, 120.0f) * 0.55f);
    const float spread = std::max(2.0f, radius * 0.12f);
    const core::Vec3 offsets[3] = {core::Vec3(0.0f), right * spread, up * spread};
    for (int i = 0; i < 3; ++i) {
        const core::Vec3 start = origin + offsets[i] - dir * (arrow_len * 0.2f);
        const core::Vec3 tip = start + dir * arrow_len;
        rasterizer.drawLine(start, tip, color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
        const core::Vec3 back = tip - dir * (arrow_len * 0.25f);
        rasterizer.drawLine(tip, back + right * (arrow_len * 0.14f), color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
        rasterizer.drawLine(tip, back - right * (arrow_len * 0.14f), color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
    }
}

// 绘制随物体一起旋转的定向包围盒（局部 AABB 经旋转/缩放/平移后的 12 条棱边）。
void drawObjectWireBox(core::Rasterizer& rasterizer, const core::World& world, const core::Actor& obj,
                       const core::Vec3& color, float alpha, int width_px) {
    const core::Component* root = obj.rootComponent();
    const core::StaticMeshComponent* mesh_component = dynamic_cast<const core::StaticMeshComponent*>(root);
    if (!mesh_component) mesh_component = obj.getComponent<core::StaticMeshComponent>();
    core::Aabb local;
    core::Vec3 corner_scale = obj.scale();
    if (mesh_component) {
        local = world.primitive(mesh_component->mesh()).bounds();
    } else {
        const core::ColliderComponent* collider = dynamic_cast<const core::ColliderComponent*>(root);
        if (!collider) collider = obj.getComponent<core::ColliderComponent>();
        if (!collider) return;
        const core::ColliderShape& shape = const_cast<core::ColliderComponent*>(collider)->ensureShape(obj.scale());
        local = shape.local_bounds;
        corner_scale = core::Vec3(1.0f);
    }
    const core::Vec3 position = obj.position();
    const core::Vec3 rotation = obj.rotation();
    const core::Mat4 rot = core::Mat4::rotationEuler(rotation);
    core::Vec3 c[8];
    for (int i = 0; i < 8; ++i) {
        const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                           ((i & 4) ? local.max.z : local.min.z));
        const core::Vec3 scaled(p.x * corner_scale.x, p.y * corner_scale.y, p.z * corner_scale.z);
        c[i] = rot.transformVector(scaled) + position;
    }
    // 顶点按 (x,y,z) 位序排列：只连接仅有一位不同的顶点，组成完整长方体。
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7},
                                     {0, 2}, {1, 3}, {4, 6}, {5, 7},
                                     {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (int i = 0; i < 12; ++i) {
        rasterizer.drawLine(c[edges[i][0]], c[edges[i][1]], color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
    }
}

// 绘制 Actor 上所有碰撞体组件的局部包围盒线框（世界坐标）。
void drawColliderWireBox(core::Rasterizer& rasterizer, const core::Actor& obj, const core::Vec3& color,
                         float alpha, int width_px) {
    const core::Mat4 rot = core::Mat4::rotationEuler(obj.rotation());
    const core::Vec3 position = obj.position();
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7},
                                     {0, 2}, {1, 3}, {4, 6}, {5, 7},
                                     {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const std::shared_ptr<core::Component>& component : obj.components()) {
        const core::ColliderComponent* collider =
            component ? dynamic_cast<const core::ColliderComponent*>(component.get()) : nullptr;
        if (!collider) continue;
        const core::ColliderShape& shape = const_cast<core::ColliderComponent*>(collider)->ensureShape(obj.scale());
        const core::Aabb& local = shape.local_bounds;
        core::Vec3 c[8];
        for (int i = 0; i < 8; ++i) {
            const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                               ((i & 4) ? local.max.z : local.min.z));
            c[i] = rot.transformVector(p) + position;
        }
        for (int i = 0; i < 12; ++i) {
            rasterizer.drawLine(c[edges[i][0]], c[edges[i][1]], color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
        }
    }
}

}  // namespace detail_editorscene
using namespace detail_editorscene;

void ViewportController::renderScene() {
    if (ctx_->layout.canvas_.w <= 0 || ctx_->layout.canvas_.h <= 0) return;

    core::RenderSettings settings;
    settings.mode = static_cast<core::RenderMode>(ctx_->view.render_mode_);
    settings.profile = ctx_->view.show_render_stats_;
    settings.debug_light = ctx_->selection.selected_light_ >= 0 ? ctx_->selection.selected_light_ : 0;
    settings.effect_view = ctx_->view.effect_view_;
    const bool lit = settings.mode == core::RenderMode::Lit;
    settings.regions = lit && ctx_->view.show_regions_;
    settings.highlight_region = lit ? ctx_->interaction.hover_region_id_ : 0;
    if (lit && ctx_->interaction.hover_object_id_ != 0) {
        settings.style_instance = [this](const core::Actor& actor, core::MeshInstance& inst) {
            if (actor.id() != ctx_->interaction.hover_object_id_) return;
            const core::Vec3 base = inst.albedo;
            inst.albedo = core::Vec3(std::min(1.0f, base.x * 1.55f + 0.18f),
                                     std::min(1.0f, base.y * 1.55f + 0.14f),
                                     std::min(1.0f, base.z * 1.55f + 0.05f));
            inst.specular = 0.85f;
            inst.shininess = 64.0f;
        };
    }
    if (lit) {
        settings.draw_terrain_overlay = [this]() { drawTerrainGrid(); };
        settings.draw_overlay = [this]() { drawSceneOverlay(); };
    }
    const core::Vec3 focus = ctx_->document.world_.hasSun() ? ctx_->view.camera_.terrainFocus(ctx_->document.world_.terrain()) : ctx_->view.camera_.target;
    settings.graphics = ctx_->preferences.effectiveGraphics();
    settings.effect_view = ctx_->view.effect_view_;
    settings.materials = &ctx_->materials.materials_;
    const core::RenderOutput output{ctx_->ui.usingGpu() ? ctx_->window.backbufferView() : nullptr, ctx_->layout.canvas_.x, ctx_->layout.canvas_.y};
    const core::RenderView view{ctx_->view.camera_, ctx_->rasterizer, ctx_->frame, focus, output};
    ctx_->view.render_result_ = core::SceneRenderer::render(ctx_->document.world_, view, settings);
    ctx_->view.region_band_width_ = ctx_->view.render_result_.region_band_width;
    if (ctx_->view.render_result_.direct) return;
    if (!ctx_->rasterizer.copyGpuCanvasTo(ctx_->window.surface(), ctx_->window.width(), ctx_->window.height(), ctx_->layout.canvas_.x, ctx_->layout.canvas_.y)) {
        if (ctx_->view.render_result_.effective.aa != core::AntiAliasing::Off) ctx_->frame.applyAntiAlias();
        ctx_->frame.resolveToBgra(ctx_->window.surface(), ctx_->window.width(), ctx_->window.height(), ctx_->layout.canvas_.x, ctx_->layout.canvas_.y);
    }
}

void ViewportController::drawTerrainGrid() {
    if (ctx_->view.show_contours_) {
        const core::Terrain& terrain = ctx_->document.world_.terrain();
        const float step = terrain.cellSize() * 8.0f;
        const core::Vec3 grid_color(0.0f, 0.0f, 0.0f);
        float ox = -terrain.sizeX() * 0.5f;
        float oz = -terrain.sizeZ() * 0.5f;
        for (float x = 0.0f; x <= terrain.sizeX() + 0.1f; x += step) {
            core::Vec3 prev(0.0f);
            for (float z = 0.0f; z <= terrain.sizeZ() + 0.1f; z += terrain.cellSize() * 4.0f) {
                core::Vec3 p(ox + x, terrain.worldHeight(ox + x, oz + z) + 0.25f, oz + z);
                if (z > 0.0f) ctx_->rasterizer.drawLine(prev, p, grid_color, 0.18f);
                prev = p;
            }
        }
        for (float z = 0.0f; z <= terrain.sizeZ() + 0.1f; z += step) {
            core::Vec3 prev(0.0f);
            for (float x = 0.0f; x <= terrain.sizeX() + 0.1f; x += terrain.cellSize() * 4.0f) {
                core::Vec3 p(ox + x, terrain.worldHeight(ox + x, oz + z) + 0.25f, oz + z);
                if (x > 0.0f) ctx_->rasterizer.drawLine(prev, p, grid_color, 0.18f);
                prev = p;
            }
        }
    }

}

void ViewportController::drawSceneOverlay() {
    if (ctx_->interaction.hover_object_id_ != 0 && ctx_->interaction.hover_object_id_ != ctx_->selection.selected_object_id_) {
        const core::Actor* hovered = ctx_->document.world_.findActor(ctx_->interaction.hover_object_id_);
        if (hovered && hovered->getComponent<core::StaticMeshComponent>()) {
            drawObjectWireBox(ctx_->rasterizer, ctx_->document.world_, *hovered, core::Vec3(1.0f, 0.86f, 0.40f), 0.80f, 2);
        }
    }

    // 悬停高亮：高亮行政区轮廓加一圈更亮更粗的光边，配合地表提亮形成明确反馈。
    if (ctx_->view.show_regions_ && ctx_->interaction.hover_region_id_ > 0) {
        const core::RegionInfo* info = ctx_->document.world_.regions().find(ctx_->interaction.hover_region_id_);
        if (info && info->visible) {
            const core::Terrain& terrain = ctx_->document.world_.terrain();
            const core::Vec3 glow(std::min(1.0f, info->color.x * 1.10f + 0.30f),
                                  std::min(1.0f, info->color.y * 1.10f + 0.30f),
                                  std::min(1.0f, info->color.z * 1.10f + 0.30f));
            for (const core::RegionMap::BorderLoop& loop : ctx_->document.world_.regions().borderLoops()) {
                if (loop.region_id != ctx_->interaction.hover_region_id_ || loop.points.size() < 2) continue;
                std::vector<core::Vec3> lifted;
                lifted.reserve(loop.points.size());
                for (const core::Vec3& p : loop.points) {
                    lifted.push_back(core::Vec3(p.x, terrain.worldHeight(p.x, p.z) + 0.85f, p.z));
                }
                ctx_->rasterizer.drawPolyline(lifted, loop.closed, glow, 0.32f, 8, 2.4f);
                ctx_->rasterizer.drawPolyline(lifted, loop.closed, glow, 0.95f, 3, 2.4f);
            }
        }
    }

    // 碰撞体积（空气墙）编辑态始终以青色线框显示（不论是否选中）；"碰撞体"选项开启时
    // 额外显示其它 Actor 的碰撞体线框（绿色）。
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        const core::Component* root = actor->rootComponent();
        const bool root_is_collider = dynamic_cast<const core::ColliderComponent*>(root) != nullptr &&
                                      dynamic_cast<const core::StaticMeshComponent*>(root) == nullptr;
        if (root_is_collider) {
            drawObjectWireBox(ctx_->rasterizer, ctx_->document.world_, *actor, core::Vec3(0.25f, 0.85f, 0.95f), 0.72f, 2);
        } else if (ctx_->view.show_colliders_ && actor->getComponent<core::ColliderComponent>() != nullptr) {
            drawColliderWireBox(ctx_->rasterizer, *actor, core::Vec3(0.35f, 0.95f, 0.55f), 0.65f, 2);
        }
    }
    // 物体轮廓线：显示所有网格体 Actor 的包围框。
    if (ctx_->view.show_object_outlines_) {
        for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
            if (!actor || actor->getComponent<core::StaticMeshComponent>() == nullptr) continue;
            drawObjectWireBox(ctx_->rasterizer, ctx_->document.world_, *actor, core::Vec3(0.78f, 0.88f, 1.0f), 0.50f, 1);
        }
    }

    drawPlacementGhost();
    drawSelectionGizmo();
    if (ctx_->view.show_light_gizmos_) drawLightGizmos();
    if (ctx_->document.world_.sky().enabled) drawSkyIcon();
    drawBrushRing();
    drawTransformGizmo();  // 变换 gizmo 最后绘制并关闭深度测试，始终压在最上层
}

void ViewportController::drawBrushRing() {
    if (!ctx_->interaction.hover_valid_) return;
    // 物体工具未选择放置类型时只做选中/拖动，不画放置范围圈。
    if (ctx_->tool.tool_ == ToolMode::Object && !ctx_->placement.place_enabled_) return;
    if (ctx_->tool.tool_ == ToolMode::Object && ctx_->tool.object_category_ == ObjectCategory::Light) return;

    core::Vec3 color(1.0f, 1.0f, 1.0f);
    if (ctx_->tool.tool_ == ToolMode::Region) {
        const core::RegionInfo* info = ctx_->document.world_.regions().find(ctx_->tool.active_region_id_);
        if (info) color = info->color;
    } else if (ctx_->tool.tool_ == ToolMode::Object) {
        color = core::Vec3(1.0f, 0.85f, 0.35f);
    }

    const core::Terrain& terrain = ctx_->document.world_.terrain();
    const int segments = 72;
    float radius = (ctx_->tool.tool_ == ToolMode::Object) ? std::max(1.5f, ctx_->placement.place_size_ * 0.5f) : ctx_->tool.brush_radius_;

    for (int ring = 0; ring < 2; ++ring) {
        float r = (ring == 0) ? radius : radius * 0.25f;
        core::Vec3 prev(0.0f);
        for (int i = 0; i <= segments; ++i) {
            float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
            float wx = ctx_->interaction.hover_point_.x + std::cos(angle) * r;
            float wz = ctx_->interaction.hover_point_.z + std::sin(angle) * r;
            core::Vec3 p(wx, terrain.worldHeight(wx, wz) + 0.35f, wz);
            if (i > 0) {
                ctx_->rasterizer.drawLine(prev, p, color, ring == 0 ? 0.95f : 0.55f, true, 0.0f, 0.0f, 0.0f,
                                     ring == 0 ? 3 : 2);
            }
            prev = p;
        }
    }
}

core::Vec3 ViewportController::lightPlacementPosition() const {
    return ctx_->interaction.hover_point_ + core::Vec3(0.0f, 12.0f, 0.0f);
}

void ViewportController::drawPlacementGhost() {
    if (ctx_->tool.tool_ != ToolMode::Object || !ctx_->placement.place_enabled_ || !ctx_->interaction.hover_valid_) return;
    if (!ctx_->layout.canvas_.contains(ctx_->input.mouse.x, ctx_->input.mouse.y)) return;
    if (ctx_->interaction.dragging_object_ || ctx_->interaction.dragging_light_ || ctx_->interaction.gizmo_drag_axis_ >= 0) return;

    if (!ctx_->placement.place_custom_class_key_.empty()) {
        std::shared_ptr<core::Actor> ghost_actor = ctx_->document.createActorForClass(ctx_->placement.place_custom_class_key_);
        if (!ghost_actor) ghost_actor = std::make_shared<core::Actor>();
        ghost_actor->setRotation(core::Vec3(0.0f, ctx_->placement.place_rotation_y_, 0.0f));
        const core::Aabb local = ctx_->document.world_.objectBounds(*ghost_actor);
        ghost_actor->setPosition(ctx_->interaction.hover_point_ + core::Vec3(0.0f, -local.min.y * ghost_actor->scale().y, 0.0f));
        core::Mesh ghost_mesh = ctx_->document.world_.objectMesh(*ghost_actor);
        core::Material mat;
        mat.albedo = core::Vec3(0.45f, 0.82f, 1.0f);
        mat.alpha = 0.42f;
        mat.unlit = true;
        mat.specular = 0.0f;
        mat.double_sided = true;
        if (!ghost_mesh.empty()) {
            ctx_->rasterizer.drawMesh(ghost_mesh, mat);
        } else {
            const core::Vec3 extent(std::max(0.5f, local.max.x - local.min.x),
                                    std::max(0.5f, local.max.y - local.min.y),
                                    std::max(0.5f, local.max.z - local.min.z));
            const core::Mesh box = ctx_->document.world_.primitive(core::PrimitiveKind::Cube)
                                       .transformed(ghost_actor->position(), ghost_actor->rotation(), extent);
            ctx_->rasterizer.drawMesh(box, mat);
        }
        const core::Vec3 forward = core::Mat4::rotationEuler(core::Vec3(0.0f, ctx_->placement.place_rotation_y_, 0.0f))
                                       .transformVector(core::Vec3(0.0f, 0.0f, 1.0f));
        const core::Terrain& terrain = ctx_->document.world_.terrain();
        const float arrow_len = std::max(2.0f, local.max.z - local.min.z);
        const core::Vec3 base(ctx_->interaction.hover_point_.x, terrain.worldHeight(ctx_->interaction.hover_point_.x, ctx_->interaction.hover_point_.z) + 0.45f,
                              ctx_->interaction.hover_point_.z);
        const core::Vec3 tip_flat = base + forward * arrow_len;
        const core::Vec3 tip(tip_flat.x, terrain.worldHeight(tip_flat.x, tip_flat.z) + 0.45f, tip_flat.z);
        const core::Vec3 side = core::Vec3(-forward.z, 0.0f, forward.x);
        const core::Vec3 arrow_color(0.55f, 0.88f, 1.0f);
        ctx_->rasterizer.drawLine(base, tip, arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 3);
        const core::Vec3 head_a = tip - forward * (arrow_len * 0.25f) + side * (arrow_len * 0.15f);
        const core::Vec3 head_b = tip - forward * (arrow_len * 0.25f) - side * (arrow_len * 0.15f);
        ctx_->rasterizer.drawLine(tip,
                             core::Vec3(head_a.x, terrain.worldHeight(head_a.x, head_a.z) + 0.45f, head_a.z),
                             arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
        ctx_->rasterizer.drawLine(tip,
                             core::Vec3(head_b.x, terrain.worldHeight(head_b.x, head_b.z) + 0.45f, head_b.z),
                             arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
        return;
    }

    if (ctx_->tool.object_category_ == ObjectCategory::Light) {
        const core::Vec3 pos = lightPlacementPosition();
        // 光源图标改由 CanvasOverlayPanel 以 2D UI 图标绘制，这里只保留范围辅助线。
        core::Light preview = core::defaultLight(ctx_->placement.place_light_type_);
        preview.position = pos;
        const core::Vec3 white(1.0f, 1.0f, 1.0f);
        drawLightScopeWire(ctx_->rasterizer, preview, white, 0.20f, 1);
        const core::Terrain& terrain = ctx_->document.world_.terrain();
        const core::Vec3 ground(ctx_->interaction.hover_point_.x, terrain.worldHeight(ctx_->interaction.hover_point_.x, ctx_->interaction.hover_point_.z) + 0.35f,
                                ctx_->interaction.hover_point_.z);
        ctx_->rasterizer.drawCircleXZ(ground, 2.5f, white, 0.85f, 24, 2);
        return;
    }

    const core::Vec3 ghost_pos = ctx_->interaction.hover_point_ + core::Vec3(0.0f, ctx_->placement.place_size_ * 0.5f, 0.0f);
    const core::Vec3 ghost_rot(0.0f, ctx_->placement.place_rotation_y_, 0.0f);
    core::Mesh mesh;
    core::Vec3 ghost_color(0.45f, 0.82f, 1.0f);
    if (ctx_->placement.place_collision_volume_) {
        // 碰撞体积虚影：半透明青色盒，提示不可见碰撞区域。
        mesh = ctx_->document.world_.primitive(core::PrimitiveKind::Cube).transformed(ghost_pos, ghost_rot, core::Vec3(ctx_->placement.place_size_));
        ghost_color = core::Vec3(0.25f, 0.85f, 0.95f);
    } else {
        core::Actor ghost;
        ghost.setPosition(ghost_pos);
        ghost.setRotation(ghost_rot);
        ghost.setScale(core::Vec3(ctx_->placement.place_size_));
        ghost.addComponent(std::make_shared<core::StaticMeshComponent>(ctx_->placement.place_kind_));
        mesh = ctx_->document.world_.objectMesh(ghost);
    }
    core::Material mat;
    mat.albedo = ghost_color;
    mat.alpha = 0.42f;
    mat.unlit = true;
    mat.specular = 0.0f;
    mat.double_sided = true;
    ctx_->rasterizer.drawMesh(mesh, mat);

    // 朝向指示：从落点沿物体局部 +Z 方向画一根箭头，水平旋转时一目了然。
    const core::Terrain& terrain = ctx_->document.world_.terrain();
    const core::Vec3 forward = core::Mat4::rotationEuler(core::Vec3(0.0f, ctx_->placement.place_rotation_y_, 0.0f))
                                   .transformVector(core::Vec3(0.0f, 0.0f, 1.0f));
    const float arrow_len = std::max(2.0f, ctx_->placement.place_size_ * 0.65f);
    const core::Vec3 base(ctx_->interaction.hover_point_.x, terrain.worldHeight(ctx_->interaction.hover_point_.x, ctx_->interaction.hover_point_.z) + 0.45f,
                          ctx_->interaction.hover_point_.z);
    const core::Vec3 tip_flat = base + forward * arrow_len;
    const core::Vec3 tip(tip_flat.x, terrain.worldHeight(tip_flat.x, tip_flat.z) + 0.45f, tip_flat.z);
    const core::Vec3 side = core::Vec3(-forward.z, 0.0f, forward.x);
    const core::Vec3 arrow_color(0.55f, 0.88f, 1.0f);
    ctx_->rasterizer.drawLine(base, tip, arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 3);
    const core::Vec3 head_a = tip - forward * (arrow_len * 0.25f) + side * (arrow_len * 0.15f);
    const core::Vec3 head_b = tip - forward * (arrow_len * 0.25f) - side * (arrow_len * 0.15f);
    ctx_->rasterizer.drawLine(tip, core::Vec3(head_a.x, terrain.worldHeight(head_a.x, head_a.z) + 0.45f, head_a.z),
                         arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
    ctx_->rasterizer.drawLine(tip, core::Vec3(head_b.x, terrain.worldHeight(head_b.x, head_b.z) + 0.45f, head_b.z),
                         arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
}

void ViewportController::drawSelectionGizmo() {
    if (ctx_->selection.selected_object_id_ == 0) return;
    core::Actor* obj = ctx_->document.world_.findActor(ctx_->selection.selected_object_id_);
    if (!obj) return;

    // 选中框跟随物体旋转，而不是使用轴对齐的 AABB
    drawObjectWireBox(ctx_->rasterizer, ctx_->document.world_, *obj, core::Vec3(1.0f, 0.78f, 0.22f), 0.95f, 2);

    // Pivot cross.
    core::Vec3 center = obj->position();
    float size = 2.0f;
    ctx_->rasterizer.drawLine(center - core::Vec3(size, 0.0f, 0.0f), center + core::Vec3(size, 0.0f, 0.0f),
                         core::Vec3(1.0f, 0.9f, 0.4f), 1.0f, true, 0.0f, 0.0f, 0.0f, 3);
    ctx_->rasterizer.drawLine(center - core::Vec3(0.0f, 0.0f, size), center + core::Vec3(0.0f, 0.0f, size),
                         core::Vec3(1.0f, 0.9f, 0.4f), 1.0f, true, 0.0f, 0.0f, 0.0f, 3);
}

void ViewportController::drawLightGizmos() {
    const auto& lights = ctx_->document.world_.lights();

    // 光源图标改由 CanvasOverlayPanel 以 2D UI 图标绘制（见 light_icon_paint_），
    // 这里只保留范围辅助线与选中光源的 3D 方向引导线。
    // 范围辅助线：按类型绘制点光源大圆 / 圆锥锥体 / 定向范围球与平行箭头。
    for (size_t i = 0; i < lights.size(); ++i) {
        const core::Light& light = lights[i];
        const bool selected = (static_cast<int>(i) == ctx_->selection.selected_light_);
        const float alpha = selected ? 0.62f : 0.22f;
        const int width = selected ? 2 : 1;
        drawLightScopeWire(ctx_->rasterizer, light, core::Vec3(1.0f, 1.0f, 1.0f), alpha, width);
        if (selected && light.type != core::LightType::Point) {
            const float dir_len = core::length(light.direction);
            if (dir_len > 1e-5f) {
                const core::Vec3 handle =
                    light.position + light.direction * (lightDirectionHandleLength(light.position) / dir_len);
                ctx_->rasterizer.drawLine(light.position, handle, core::Vec3(0.45f, 0.88f, 1.0f), 0.85f, true, 0.0f, 0.0f,
                                     0.0f, 2);
            }
        }
    }

    // 太阳图标改在 CanvasOverlayPanel 中以 2D UI 图标绘制（见 sun_icon_paint_），
    // 不再在场景中绘制球体/3D 光芒；未布置太阳时不显示太阳图标与方向手柄。
}

void ViewportController::drawSkyIcon() {
    if (!ctx_->document.world_.sky().enabled) return;
    const core::Vec3 center = skyIconCenter();
    const float size = skyIconWorldSize();
    core::Vec3 cam_fwd = ctx_->view.camera_.target - ctx_->view.camera_.position();
    if (core::length(cam_fwd) < 1e-5f) return;
    cam_fwd = core::normalize(cam_fwd);
    core::Vec3 cam_right = core::cross(cam_fwd, core::Vec3(0.0f, 1.0f, 0.0f));
    if (core::length(cam_right) < 1e-4f) cam_right = core::Vec3(1.0f, 0.0f, 0.0f);
    else cam_right = core::normalize(cam_right);
    const core::Vec3 cam_up = core::normalize(core::cross(cam_right, cam_fwd));

    // 通用云朵图标：底部圆角胶囊 + 三段叠合的圆形云瓣，组成经典扁平云形。
    // 形状以图标中心为轴缩放，便于外扩出等宽描边。
    const float pivot_x = 0.03f;
    const float pivot_y = 0.11f;
    auto toWorld = [&](float x, float y, float scale) {
        return center + cam_right * ((x - pivot_x) * scale * size) +
               cam_up * ((y - pivot_y) * scale * size);
    };

    auto drawCloud = [&](float scale, const core::Vec3& color, bool depth_test) {
        core::Mesh mesh;
        const core::Vec3 nrm = cam_fwd * -1.0f;
        auto addDisc = [&](float cx, float cy, float r) {
            const int segments = 28;
            const core::Vec3 c = toWorld(cx, cy, scale);
            for (int i = 0; i < segments; ++i) {
                const float a0 = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
                const float a1 = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(segments);
                const core::Vec3 p0 = toWorld(cx + std::cos(a0) * r, cy + std::sin(a0) * r, scale);
                const core::Vec3 p1 = toWorld(cx + std::cos(a1) * r, cy + std::sin(a1) * r, scale);
                mesh.addTriangle(core::Vertex(c, nrm, color), core::Vertex(p0, nrm, color),
                                 core::Vertex(p1, nrm, color));
            }
        };
        auto addCapsule = [&](float x0, float x1, float cy, float half_h) {
            const int cap_segments = 16;
            std::vector<core::Vec3> pts;
            pts.reserve(static_cast<size_t>(cap_segments * 2 + 4));
            for (int i = 0; i <= cap_segments; ++i) {
                const float a = 1.5707963f + 3.1415927f * static_cast<float>(i) / static_cast<float>(cap_segments);
                pts.push_back(toWorld(x0 + std::cos(a) * half_h, cy + std::sin(a) * half_h, scale));
            }
            for (int i = 0; i <= cap_segments; ++i) {
                const float a = -1.5707963f + 3.1415927f * static_cast<float>(i) / static_cast<float>(cap_segments);
                pts.push_back(toWorld(x1 + std::cos(a) * half_h, cy + std::sin(a) * half_h, scale));
            }
            const core::Vec3 c = toWorld((x0 + x1) * 0.5f, cy, scale);
            const size_t count = pts.size();
            for (size_t i = 0; i < count; ++i) {
                mesh.addTriangle(core::Vertex(c, nrm, color), core::Vertex(pts[i], nrm, color),
                                 core::Vertex(pts[(i + 1) % count], nrm, color));
            }
        };

        addCapsule(-0.62f, 0.62f, -0.35f, 0.32f);
        addDisc(-0.60f, -0.05f, 0.38f);
        addDisc(0.02f, 0.35f, 0.55f);
        addDisc(0.62f, -0.02f, 0.42f);

        core::Material mat;
        mat.use_vertex_color = true;
        mat.unlit = true;
        mat.specular = 0.0f;
        mat.double_sided = true;
        mat.depth_test = depth_test;
        ctx_->rasterizer.drawMesh(mesh, mat);
    };

    const bool selected = ctx_->selection.sky_selected_;
    const bool hover = ctx_->interaction.sky_icon_hover_ || selected;
    const core::Vec3 outline = selected ? core::Vec3(1.0f, 0.72f, 0.22f)
                                        : (hover ? core::Vec3(0.55f, 0.82f, 1.0f) : core::Vec3(0.06f, 0.10f, 0.18f));
    const core::Vec3 fill = selected ? core::Vec3(1.15f, 0.90f, 0.40f)
                                     : (hover ? core::Vec3(1.05f, 1.15f, 1.25f) : core::Vec3(0.78f, 0.90f, 1.08f));
    // 深色外轮廓保证在明亮云层上也能看清；悬停/选中时高亮。
    drawCloud(1.22f, outline, false);
    drawCloud(1.0f, fill, false);

    if (selected) {
        const int dashes = 28;
        const float radius = size * 2.1f;
        for (int i = 0; i < dashes; ++i) {
            if (i % 2 != 0) continue;
            const float a0 = 6.2831853f * static_cast<float>(i) / static_cast<float>(dashes);
            const float a1 = a0 + (6.2831853f / static_cast<float>(dashes)) * 0.9f;
            const core::Vec3 p0 = center + cam_right * (std::cos(a0) * radius) + cam_up * (std::sin(a0) * radius);
            const core::Vec3 p1 = center + cam_right * (std::cos(a1) * radius) + cam_up * (std::sin(a1) * radius);
            ctx_->rasterizer.drawLine(p0, p1, core::Vec3(1.0f, 0.82f, 0.34f), 0.95f, false, 0.0f, 0.0f, 0.0f, 2);
        }
    }
}


void ViewportController::drawAxisIndicator() {
    if (ctx_->layout.canvas_.w < 220 || ctx_->layout.canvas_.h < 220) return;
    drawViewportAxisIndicator(ctx_->ui, ctx_->view.camera_.view(), ctx_->document.axisMode(),
                              ctx_->layout.canvas_.x + 60, ctx_->layout.canvas_.y + ctx_->layout.canvas_.h - 104, 48,
                              26.0f, 34.0f);
}

void ViewportController::exportRenderStats() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const std::string path =
        "render_stats_" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()) + ".csv";
    std::ofstream out(path);
    out.imbue(std::locale::classic());
    out << "viewport,frame,width,height,mode,draws,triangles,instances,lights,sun_maps,local_faces,readback_bytes,"
           "cpu_ms,gpu_ms,global_ms,near_ms,ground_ms,local_ms,scene_ms,ambient_ms,contact_ms,temporal_ms,bloom_ms,"
           "display_ms,resolve_ms,shadow_reused,shadow_redrawn,cold,projection,geometry,terrain,reassigned,forced,"
           "slot0_light,slot1_light,slot2_light,slot3_light,debug_slot,debug_selection,debug_score\n";
    auto write = [&](const char* name, const core::RenderProfile& stats) {
        out << name << ',' << stats.frame << ',' << stats.width << ',' << stats.height << ','
            << static_cast<int>(stats.mode) << ',' << stats.draws << ',' << stats.triangles << ',' << stats.instances
            << ',' << stats.lights << ',' << stats.sun_maps << ',' << stats.local_faces << ',' << stats.readback_bytes
            << ',' << stats.cpu_ms << ',';
        if (stats.gpu_ms >= 0.0) out << stats.gpu_ms;
        for (double ms : stats.pass_ms) {
            out << ',';
            if (stats.gpu_ms >= 0.0) out << ms;
        }
        const auto& sh = stats.shadows;
        out << ',' << sh.reused << ',' << sh.redrawn << ',' << sh.cold << ',' << sh.projection << ',' << sh.geometry
            << ',' << sh.terrain << ',' << sh.reassigned << ',' << sh.forced;
        for (int index : sh.lights) out << ',' << index;
        out << ',' << sh.debug_slot << ',' << static_cast<int>(sh.debug_selection) << ',' << sh.debug_score << '\n';
    };
    write("editor", ctx_->view.render_result_.profile);
    if (ctx_->session.play_window_.handle() && ctx_->session.play_render_result_.profile.frame) {
        write("play", ctx_->session.play_render_result_.profile);
    }
    out.close();
    ctx_->status.setStatus(out ? trf(Str::RenderSaved, path.c_str()) : std::string(tr(Str::RenderFailed)));
}

void ViewportController::exportScreenshot(const std::string& path) {
    if (core::writePngBgra(path, ctx_->window.surface(), ctx_->window.width(), ctx_->window.height()) == 0) {
        LOG_FILE_INFO("screenshot written: {}", path);
        ctx_->status.setStatus(trf(Str::StatusScreenshot, path.c_str()));
    } else {
        LOG_FILE_ERROR("failed to write screenshot {}", path);
    }
}
}  // namespace editor
}  // namespace cec