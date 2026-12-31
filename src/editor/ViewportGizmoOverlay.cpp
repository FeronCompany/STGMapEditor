#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/EditorViewState.h"
#include "editor/SunSkyController.h"
#include "editor/InteractionController.h"
#include "editor/ScenePicker.h"
#include "editor/ViewportGizmoOverlay.h"

#include <algorithm>
#include <cmath>

#include "app/EditorFormat.h"
#include "diagnostics/Log.h"
#include "i18n/I18n.h"
#include "render/Sun.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/World.h"

namespace cec {
namespace editor {

ViewportGizmoOverlay::Context::Context(EditorContext& ctx)
    :       document(ctx.document),
      history(ctx.history),
      input(ctx.input),
      interaction(ctx.interaction),
      layout(ctx.layout),
      picker(ctx.picker),
      rasterizer(ctx.rasterizer),
      selection(ctx.selection),
      status(ctx.status),
      sun_sky(ctx.sun_sky),
      tool(ctx.tool),
      view(ctx.view) {}

void ViewportGizmoOverlay::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }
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

bool ViewportGizmoOverlay::lightRangeHandleScreen(float* out_cx, float* out_cy, float* out_hx, float* out_hy,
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
    if (!ctx_->picker.projectToCanvas(light.position, &cx, &cy)) return false;
    if (!ctx_->picker.projectToCanvas(light.position + right * radius, &hx, &hy)) return false;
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

float ViewportGizmoOverlay::lightDirectionHandleLength(const core::Vec3& position) const {
    return gizmoLength(position) * 1.25f;
}

bool ViewportGizmoOverlay::lightDirectionHandleScreen(float* out_hx, float* out_hy) const {
    const auto& lights = ctx_->document.world_.lights();
    if (ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= static_cast<int>(lights.size())) return false;
    const core::Light& light = lights[static_cast<size_t>(ctx_->selection.selected_light_)];
    if (light.type == core::LightType::Point) return false;
    const float dir_len = core::length(light.direction);
    if (dir_len <= 1e-5f) return false;
    const core::Vec3 handle = light.position + light.direction * (lightDirectionHandleLength(light.position) / dir_len);
    float hx = 0.0f, hy = 0.0f;
    if (!ctx_->picker.projectToCanvas(handle, &hx, &hy)) return false;
    if (out_hx) *out_hx = hx;
    if (out_hy) *out_hy = hy;
    return true;
}

core::Actor* ViewportGizmoOverlay::selectedRootCameraActor() const {
    if (!ctx_ || ctx_->selection.selected_object_id_ == 0) return nullptr;
    core::Actor* actor = ctx_->document.world_.findActor(ctx_->selection.selected_object_id_);
    if (!actor || dynamic_cast<core::CameraComponent*>(actor->rootComponent()) == nullptr) return nullptr;
    return actor;
}

core::CameraComponent* ViewportGizmoOverlay::selectedRootCamera() const {
    core::Actor* actor = selectedRootCameraActor();
    return actor ? dynamic_cast<core::CameraComponent*>(actor->rootComponent()) : nullptr;
}

float ViewportGizmoOverlay::cameraGizmoDepth(const core::Vec3& origin) const {
    return std::max(2.0f, gizmoLength(origin) * 1.1f);
}

float ViewportGizmoOverlay::cameraDirectionHandleLength(const core::Vec3& origin) const {
    return cameraGizmoDepth(origin);
}

bool ViewportGizmoOverlay::cameraAimGizmoFrame(TransformGizmoFrame* out) const {
    if (!out || ctx_->tool.tool_ != ToolMode::Object || ctx_->tool.transform_mode_ != TransformMode::Move) {
        return false;
    }
    core::Actor* actor = selectedRootCameraActor();
    const auto* camera = selectedRootCamera();
    if (!actor || !camera) return false;
    const core::Vec3 origin = camera->worldPosition(*actor);
    const core::Vec3 aim = origin + camera->worldForward(*actor) * cameraDirectionHandleLength(origin);
    out->origin = aim;
    out->length = std::max(2.0f, gizmoLength(aim) * 0.7f);
    return true;
}

bool ViewportGizmoOverlay::cameraFovHandleScreen(CameraFovHandleScreen* out) const {
    core::Actor* actor = selectedRootCameraActor();
    const auto* camera = dynamic_cast<const core::CameraComponent*>(actor ? actor->rootComponent() : nullptr);
    if (!actor || !camera) return false;
    const core::Vec3 origin = camera->worldPosition(*actor);
    const core::Vec3 forward = camera->worldForward(*actor);
    const core::Vec3 up = camera->worldUp(*actor);
    core::Vec3 right = core::cross(forward, up);
    if (core::length(right) < 1e-4f) right = core::cross(forward, core::Vec3(0.0f, 1.0f, 0.0f));
    if (core::length(right) < 1e-4f) right = core::Vec3(1.0f, 0.0f, 0.0f);
    right = core::normalize(right);
    const float depth = cameraGizmoDepth(origin);
    const core::Vec3 center = origin + forward * depth;
    const core::Vec3 unit = center + right * depth;
    const float aspect = std::clamp(static_cast<float>(ctx_->layout.canvas_.w) /
                                        static_cast<float>(std::max(1, ctx_->layout.canvas_.h)),
                                    0.5f, 2.5f);
    const float half_height =
        depth * std::tan(std::clamp(camera->fovDegrees(), 1.0f, 179.0f) * core::kDegToRad * 0.5f);
    const core::Vec3 handle = center + right * (half_height * aspect);
    CameraFovHandleScreen result;
    if (!ctx_->picker.projectToCanvas(center, &result.center_x, &result.center_y) ||
        !ctx_->picker.projectToCanvas(unit, &result.unit_x, &result.unit_y) ||
        !ctx_->picker.projectToCanvas(handle, &result.handle_x, &result.handle_y)) {
        return false;
    }
    if (out) *out = result;
    return true;
}

float ViewportGizmoOverlay::gizmoLength(const core::Vec3& center) const {
    return transformGizmoLength(ctx_->view.camera_, center, 5.0f, 60.0f, 0.11f);
}

core::Vec3 ViewportGizmoOverlay::sunOrbitCenter() const { return core::Vec3(0.0f, 90.0f, 0.0f); }

core::Vec3 ViewportGizmoOverlay::sunToSunDir() const {
    core::Vec3 dir = ctx_->document.world_.sun().direction;
    const float dir_len = core::length(dir);
    return dir_len > 1e-5f ? dir * (-1.0f / dir_len) : core::Vec3(0.0f, 1.0f, 0.0f);
}

core::Vec3 ViewportGizmoOverlay::sunUpTiltDir(float north_south_deg) const {
    const float n = north_south_deg * core::kDegToRad;
    return core::Vec3(0.0f, std::sin(n), -std::cos(n));
}

core::Vec3 ViewportGizmoOverlay::sunIconCenter() const {
    // 太阳图标固定在地图中心上空（不可移动）；太阳方向由方向手柄 / 旋转线调整。
    return sunOrbitCenter();
}

core::Vec3 ViewportGizmoOverlay::skyIconCenter() const {
    // 天空/云朵图标固定在太阳图标旁（不可移动），用于选中天空效果后编辑云层参数。
    return sunOrbitCenter() + core::Vec3(-52.0f, -6.0f, 0.0f);
}

float ViewportGizmoOverlay::skyIconWorldSize() const {
    const float dist = core::length(ctx_->view.camera_.position() - skyIconCenter());
    return core::clampf(dist * 0.032f, 4.0f, 44.0f);
}

bool ViewportGizmoOverlay::skyIconScreen(float* out_cx, float* out_cy, float* out_radius) const {
    const core::Vec3 center = skyIconCenter();
    float cx = 0.0f, cy = 0.0f;
    if (!ctx_->picker.projectToCanvas(center, &cx, &cy)) return false;
    core::Vec3 fwd = ctx_->view.camera_.target - ctx_->view.camera_.position();
    if (core::length(fwd) < 1e-5f) return false;
    fwd = core::normalize(fwd);
    core::Vec3 right = core::cross(fwd, core::Vec3(0.0f, 1.0f, 0.0f));
    if (core::length(right) < 1e-4f) right = core::Vec3(1.0f, 0.0f, 0.0f);
    else right = core::normalize(right);
    float hx = 0.0f, hy = 0.0f;
    if (!ctx_->picker.projectToCanvas(center + right * (skyIconWorldSize() * 1.9f), &hx, &hy)) return false;
    const float dx = hx - cx;
    const float dy = hy - cy;
    const float radius = std::max(16.0f, std::sqrt(dx * dx + dy * dy));
    if (out_cx) *out_cx = cx;
    if (out_cy) *out_cy = cy;
    if (out_radius) *out_radius = radius;
    return true;
}

bool ViewportGizmoOverlay::hitSkyIcon(int canvas_x, int canvas_y) const {
    if (!ctx_->document.world_.sky().enabled) return false;
    float cx = 0.0f, cy = 0.0f, radius = 0.0f;
    if (!skyIconScreen(&cx, &cy, &radius)) return false;
    const float dx = static_cast<float>(canvas_x) - cx;
    const float dy = static_cast<float>(canvas_y) - cy;
    return dx * dx + dy * dy <= radius * radius;
}

float ViewportGizmoOverlay::sunDirectionHandleLength() const {
    return core::clampf(gizmoLength(sunOrbitCenter()) * 1.1f, 8.0f, 48.0f);
}

core::Vec3 ViewportGizmoOverlay::sunDirectionHandleWorld() const {
    // 方向柄固定在太阳图标正下方（相机无滚转，世界竖直向下即屏幕正下方）。
    return sunIconCenter() - core::Vec3(0.0f, gizmoLength(sunOrbitCenter()) * 0.55f, 0.0f);
}

core::Vec3 ViewportGizmoOverlay::sunNorthSouthKnobWorld() const {
    return sunOrbitCenter() + sunUpTiltDir(ctx_->sun_sky.sun_north_south_) * sunDirectionHandleLength();
}

bool ViewportGizmoOverlay::sunDirectionHandleScreen(float* out_hx, float* out_hy) const {
    float hx = 0.0f, hy = 0.0f;
    if (!ctx_->picker.projectToCanvas(sunDirectionHandleWorld(), &hx, &hy)) return false;
    if (out_hx) *out_hx = hx;
    if (out_hy) *out_hy = hy;
    return true;
}

bool ViewportGizmoOverlay::sunRingAngleAt(int ring, int canvas_x, int canvas_y, float* out_angle) const {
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

bool ViewportGizmoOverlay::hitSunRing(int canvas_x, int canvas_y, int* out_ring) const {
    const core::Vec3 center = sunOrbitCenter();
    const float radius = sunDirectionHandleLength();
    const float px = static_cast<float>(canvas_x);
    const float py = static_cast<float>(canvas_y);
    // 先判纬度滑块。
    float nx = 0.0f, ny = 0.0f;
    if (ctx_->picker.projectToCanvas(sunNorthSouthKnobWorld(), &nx, &ny)) {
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
        if (!ctx_->picker.projectToCanvas(p, &sx, &sy)) {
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

void ViewportGizmoOverlay::beginSunRingDrag(int ring, int canvas_x, int canvas_y) {
    ctx_->sun_sky.sun_drag_ring_ = ring;
    ctx_->sun_sky.sunAnglesFromDirection(ctx_->document.world_.sun().direction, &ctx_->sun_sky.sun_drag_start_ns_, &ctx_->sun_sky.sun_drag_start_el_);
    ctx_->sun_sky.sun_drag_start_angle_ = 0.0f;
    ctx_->sun_sky.sun_drag_angle_valid_ = sunRingAngleAt(ring, canvas_x, canvas_y, &ctx_->sun_sky.sun_drag_start_angle_);
}

void ViewportGizmoOverlay::updateSunRingDrag(int canvas_x, int canvas_y) {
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

void ViewportGizmoOverlay::drawSunDirectionRings() {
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

bool ViewportGizmoOverlay::selectedTransformCenter(core::Vec3* out_center, bool* out_is_light) const {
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

bool ViewportGizmoOverlay::selectedTransformEditable(core::Vec3** out_pos, core::Vec3** out_rot, core::Vec3** out_scale,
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

core::Light* ViewportGizmoOverlay::selectedDirectionLight() {
    if (!ctx_->interaction.light_axes_hidden_) return nullptr;
    auto& lights = ctx_->document.world_.lights();
    if (ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= static_cast<int>(lights.size())) return nullptr;
    core::Light& light = lights[static_cast<size_t>(ctx_->selection.selected_light_)];
    if (light.type == core::LightType::Point) return nullptr;
    return &light;
}

void ViewportGizmoOverlay::drawTransformGizmo() {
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
    drawTransformGizmoHandles(ctx_->rasterizer, frame, mode, hot < kCameraAimHandleBase ? hot : kGizmoHandleNone,
                              ctx_->document.axisMode());
    TransformGizmoFrame aim_frame;
    if (cameraAimGizmoFrame(&aim_frame)) {
        const int aim_hot = hot >= kCameraAimHandleBase ? hot - kCameraAimHandleBase : kGizmoHandleNone;
        drawTransformGizmoHandles(ctx_->rasterizer, aim_frame, TransformMode::Move, aim_hot,
                                  ctx_->document.axisMode());
    }
}

int ViewportGizmoOverlay::pickGizmoAxis(int canvas_x, int canvas_y) const {
    if (ctx_->tool.tool_ != ToolMode::Object) return kGizmoHandleNone;
    const GizmoViewport viewport{0, 0, std::max(1, ctx_->layout.canvas_.w), std::max(1, ctx_->layout.canvas_.h)};
    TransformGizmoFrame aim_frame;
    if (cameraAimGizmoFrame(&aim_frame)) {
        const int aim_handle = pickTransformGizmoHandle(ctx_->view.camera_, viewport, aim_frame, TransformMode::Move,
                                                        ctx_->document.axisMode(), canvas_x, canvas_y);
        if (aim_handle >= 0) return kCameraAimHandleBase + aim_handle;
    }
    core::Vec3 center(0.0f);
    bool is_light = false;
    if (!selectedTransformCenter(&center, &is_light)) return kGizmoHandleNone;
    const TransformMode mode = is_light ? TransformMode::Move : ctx_->tool.transform_mode_;
    TransformGizmoFrame frame;
    frame.origin = center;
    frame.length = gizmoLength(center);
    return pickTransformGizmoHandle(ctx_->view.camera_, viewport, frame, mode, ctx_->document.axisMode(), canvas_x,
                                    canvas_y);
}

void ViewportGizmoOverlay::beginGizmoDrag(int axis, int canvas_x, int canvas_y) {
    if (axis >= kCameraAimHandleBase) {
        TransformGizmoFrame aim_frame;
        if (!cameraAimGizmoFrame(&aim_frame)) return;
        ctx_->interaction.gizmo_drag_axis_ = axis;
        ctx_->interaction.gizmo_drag_direction_ = false;
        ctx_->interaction.gizmo_drag_undo_ = false;
        ctx_->interaction.gizmo_start_pos_ = aim_frame.origin;
        ctx_->interaction.gizmo_start_scale_ = core::Vec3(1.0f);
        ctx_->interaction.gizmo_start_rot_ = core::Vec3(0.0f);
        const GizmoViewport viewport{0, 0, std::max(1, ctx_->layout.canvas_.w), std::max(1, ctx_->layout.canvas_.h)};
        ctx_->interaction.gizmo_drag_state_ = TransformGizmoDragState();
        if (!beginTransformGizmoDrag(ctx_->view.camera_, viewport, aim_frame, TransformMode::Move,
                                     axis - kCameraAimHandleBase, canvas_x, canvas_y,
                                     &ctx_->interaction.gizmo_drag_state_)) {
            ctx_->interaction.gizmo_drag_axis_ = kGizmoHandleNone;
            ctx_->interaction.gizmo_drag_direction_ = false;
        }
        return;
    }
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

void ViewportGizmoOverlay::updateGizmoDrag(int canvas_x, int canvas_y) {
    if (ctx_->interaction.gizmo_drag_axis_ >= kCameraAimHandleBase) {
        core::Actor* actor = selectedRootCameraActor();
        core::CameraComponent* camera = selectedRootCamera();
        if (!actor || !camera) return;
        const GizmoViewport viewport{0, 0, std::max(1, ctx_->layout.canvas_.w), std::max(1, ctx_->layout.canvas_.h)};
        TransformGizmoDelta delta;
        if (!updateTransformGizmoDrag(ctx_->view.camera_, viewport, ctx_->interaction.gizmo_drag_state_, canvas_x,
                                      canvas_y, ctx_->input.shift, &delta)) {
            return;
        }
        const core::Vec3 target = ctx_->interaction.gizmo_drag_state_.start_origin + delta.translation;
        core::Vec3 direction = target - camera->worldPosition(*actor);
        if (core::length(direction) <= 1e-5f) return;
        direction = core::normalize(direction);
        const core::Vec3 old_direction = camera->worldForward(*actor);
        if (core::length(direction - old_direction) <= 1e-4f) return;
        if (!ctx_->interaction.gizmo_drag_undo_) {
            ctx_->history.pushUndo(Str::UndoTransform);
            ctx_->interaction.gizmo_drag_undo_ = true;
        }
        const float pitch = std::clamp(-std::asin(std::clamp(direction.y, -1.0f, 1.0f)), -1.5f, 1.5f);
        const float yaw = std::atan2(direction.x, direction.z);
        actor->setRotation(core::Vec3(pitch, yaw, 0.0f));
        camera->setLocalRotation(core::Vec3(0.0f));
        ctx_->status.setStatus(formatString(pick("相机 #%d 方向 (%.2f, %.2f, %.2f)",
                                                 "Camera #%d direction (%.2f, %.2f, %.2f)"),
                                             actor->id(), direction.x, direction.y, direction.z));
        return;
    }
    core::Vec3* pos = nullptr;
    core::Vec3* rot = nullptr;
    core::Vec3* scale = nullptr;
    bool is_light = false;
    if (!selectedTransformEditable(&pos, &rot, &scale, &is_light) || ctx_->interaction.gizmo_drag_axis_ < 0) return;
    const int axis = ctx_->interaction.gizmo_drag_axis_;
    const TransformMode mode = is_light ? TransformMode::Move : ctx_->tool.transform_mode_;
    const GizmoViewport viewport{0, 0, std::max(1, ctx_->layout.canvas_.w), std::max(1, ctx_->layout.canvas_.h)};
    TransformGizmoDelta delta;
    if (!updateTransformGizmoDrag(ctx_->view.camera_, viewport, ctx_->interaction.gizmo_drag_state_, canvas_x, canvas_y,
                                  ctx_->input.shift, &delta)) {
        return;
    }
    if (mode == TransformMode::Move) {
        applyGizmoMove(pos, is_light, delta);
    } else if (mode == TransformMode::Scale) {
        applyGizmoScale(scale, axis, delta);
    } else {
        applyGizmoRotate(rot, axis, delta);
    }
}

void ViewportGizmoOverlay::applyGizmoMove(core::Vec3* pos, bool is_light, const TransformGizmoDelta& delta) {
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
                    ctx_->status.setStatus(trf(Str::StatusLightDirection, ctx_->selection.selected_light_ + 1,
                                               static_cast<double>(new_dir.x), static_cast<double>(new_dir.y),
                                               static_cast<double>(new_dir.z)));
                }
            }
        }
        return;
    }
    if (core::length(target - *pos) <= 1e-4f) return;
    if (!ctx_->interaction.gizmo_drag_undo_) {
        ctx_->history.pushUndo(is_light ? Str::UndoTransformLight : Str::UndoTransform);
        ctx_->interaction.gizmo_drag_undo_ = true;
    }
    *pos = target;
    const core::Vec3 user_target = core::axisVectorFromInternal(ctx_->document.axisMode(), target);
    if (is_light) {
        ctx_->status.setStatus(trf(Str::StatusLightMoved, ctx_->selection.selected_light_ + 1,
                                   static_cast<double>(user_target.x), static_cast<double>(user_target.y),
                                   static_cast<double>(user_target.z)));
    } else {
        ctx_->status.setStatus(trf(Str::StatusObjectMoved, static_cast<double>(user_target.x),
                                   static_cast<double>(user_target.y), static_cast<double>(user_target.z)));
    }
}

void ViewportGizmoOverlay::applyGizmoScale(core::Vec3* scale, int axis, const TransformGizmoDelta& delta) {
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
        scaleAxis(axis, axis == 0 ? delta.scale_factors.x : (axis == 1 ? delta.scale_factors.y : delta.scale_factors.z));
    }
    if (!ctx_->interaction.gizmo_drag_undo_) {
        ctx_->history.pushUndo(Str::UndoTransform);
        ctx_->interaction.gizmo_drag_undo_ = true;
    }
    *scale = next_scale;
    ctx_->status.setStatus(trf(Str::StatusObjectScaled, static_cast<double>(next_scale.x),
                               static_cast<double>(next_scale.y), static_cast<double>(next_scale.z)));
}

void ViewportGizmoOverlay::applyGizmoRotate(core::Vec3* rot, int axis, const TransformGizmoDelta& delta) {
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
}  // namespace editor
}  // namespace cec
