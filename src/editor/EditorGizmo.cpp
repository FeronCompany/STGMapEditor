#include "app/EditorApp.h"

#include <algorithm>
#include <cmath>

#include "diagnostics/Log.h"
#include "render/Sun.h"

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

// 双轴交互手柄：3=XY、4=XZ、5=YZ。
// 移动模式下为方形平面区域；缩放模式下为直角三角形区域。
constexpr int kHandleXY = 3;
constexpr int kHandleXZ = 4;
constexpr int kHandleYZ = 5;

void dualHandleAxes(int handle, int* out_a, int* out_b) {
    if (handle == kHandleXY) {
        if (out_a) *out_a = 0;
        if (out_b) *out_b = 1;
    } else if (handle == kHandleXZ) {
        if (out_a) *out_a = 0;
        if (out_b) *out_b = 2;
    } else {
        if (out_a) *out_a = 1;
        if (out_b) *out_b = 2;
    }
}

int buildDualAxisHandle(bool triangle, const core::Vec3& center, float len, int handle, core::Vec3* out_points,
                        core::Vec3* out_color) {
    int a = 0, b = 1;
    dualHandleAxes(handle, &a, &b);
    const core::Vec3 A = axisVector(a);
    const core::Vec3 B = axisVector(b);
    // 手柄边缘尽量贴近两条坐标轴，只保留很小的间隔避免与轴线完全重叠。
    const float g = len * 0.06f;
    const float s = len * 0.26f;
    if (out_color) {
        const core::Vec3 ca = axisColor(a);
        const core::Vec3 cb = axisColor(b);
        *out_color = core::Vec3(std::min(1.0f, (ca.x + cb.x) * 0.5f + 0.08f),
                                std::min(1.0f, (ca.y + cb.y) * 0.5f + 0.08f),
                                std::min(1.0f, (ca.z + cb.z) * 0.5f + 0.08f));
    }
    if (!triangle) {
        out_points[0] = center + A * g + B * g;
        out_points[1] = center + A * (g + s) + B * g;
        out_points[2] = center + A * (g + s) + B * (g + s);
        out_points[3] = center + A * g + B * (g + s);
        return 4;
    }
    // 直角三角形：直角在 (g, g) 处，两条直角边分别沿两个轴。
    out_points[0] = center + A * (g + s) + B * g;
    out_points[1] = center + A * g + B * (g + s);
    out_points[2] = center + A * g + B * g;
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

bool EditorApp::lightRangeHandleScreen(float* out_cx, float* out_cy, float* out_hx, float* out_hy,
                                       float* out_ppm) const {
    const auto& lights = world_.lights();
    if (selected_light_ < 0 || selected_light_ >= static_cast<int>(lights.size())) return false;
    const core::Light& light = lights[static_cast<size_t>(selected_light_)];
    core::Vec3 forward = camera_.target - camera_.position();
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

float EditorApp::lightDirectionHandleLength(const core::Vec3& position) const {
    return gizmoLength(position) * 1.25f;
}

bool EditorApp::lightDirectionHandleScreen(float* out_hx, float* out_hy) const {
    const auto& lights = world_.lights();
    if (selected_light_ < 0 || selected_light_ >= static_cast<int>(lights.size())) return false;
    const core::Light& light = lights[static_cast<size_t>(selected_light_)];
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

float EditorApp::gizmoLength(const core::Vec3& center) const {
    float dist = core::length(camera_.position() - center);
    return core::clampf(dist * 0.11f, 5.0f, 60.0f);
}

core::Vec3 EditorApp::sunOrbitCenter() const { return core::Vec3(0.0f, 90.0f, 0.0f); }

core::Vec3 EditorApp::sunToSunDir() const {
    core::Vec3 dir = world_.sun().direction;
    const float dir_len = core::length(dir);
    return dir_len > 1e-5f ? dir * (-1.0f / dir_len) : core::Vec3(0.0f, 1.0f, 0.0f);
}

core::Vec3 EditorApp::sunUpTiltDir(float north_south_deg) const {
    const float n = north_south_deg * core::kDegToRad;
    return core::Vec3(0.0f, std::sin(n), -std::cos(n));
}

core::Vec3 EditorApp::sunDirectionFromAngles(float north_south_deg, float elevation_deg) const {
    return core::sunDirectionFromArcAngles(north_south_deg, elevation_deg);
}

void EditorApp::sunAnglesFromDirection(const core::Vec3& direction, float* out_north_south,
                                       float* out_elevation) const {
    core::solarArcAnglesFromDirection(direction, out_north_south, out_elevation);
}

void EditorApp::applySolarDirection() {
    const core::Vec3 dir = core::sunDirectionFromSolar(sun_latitude_, sun_longitude_, sun_time_);
    world_.sun().direction = dir;
    core::solarArcAnglesFromDirection(dir, &sun_north_south_, &sun_elevation_);
}

void EditorApp::syncSolarFromDirection() {
    sun_latitude_ = core::sunLatitudeFromArcAngle(sun_north_south_);
    sun_time_ = core::sunTimeFromArcAngle(sun_elevation_, sun_longitude_);
}

core::Vec3 EditorApp::sunIconCenter() const {
    // 太阳图标固定在地图中心上空（不可移动）；太阳方向由方向手柄 / 旋转线调整。
    return sunOrbitCenter();
}

core::Vec3 EditorApp::skyIconCenter() const {
    // 天空/云朵图标固定在太阳图标旁（不可移动），用于选中天空效果后编辑云层参数。
    return sunOrbitCenter() + core::Vec3(-52.0f, -6.0f, 0.0f);
}

float EditorApp::skyIconWorldSize() const {
    const float dist = core::length(camera_.position() - skyIconCenter());
    return core::clampf(dist * 0.032f, 4.0f, 44.0f);
}

bool EditorApp::skyIconScreen(float* out_cx, float* out_cy, float* out_radius) const {
    const core::Vec3 center = skyIconCenter();
    float cx = 0.0f, cy = 0.0f;
    if (!projectToCanvas(center, &cx, &cy)) return false;
    core::Vec3 fwd = camera_.target - camera_.position();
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

bool EditorApp::hitSkyIcon(int canvas_x, int canvas_y) const {
    if (!world_.sky().enabled) return false;
    float cx = 0.0f, cy = 0.0f, radius = 0.0f;
    if (!skyIconScreen(&cx, &cy, &radius)) return false;
    const float dx = static_cast<float>(canvas_x) - cx;
    const float dy = static_cast<float>(canvas_y) - cy;
    return dx * dx + dy * dy <= radius * radius;
}

float EditorApp::sunDirectionHandleLength() const {
    return core::clampf(gizmoLength(sunOrbitCenter()) * 1.1f, 8.0f, 48.0f);
}

core::Vec3 EditorApp::sunDirectionHandleWorld() const {
    // 方向柄固定在太阳图标正下方（相机无滚转，世界竖直向下即屏幕正下方）。
    return sunIconCenter() - core::Vec3(0.0f, gizmoLength(sunOrbitCenter()) * 0.55f, 0.0f);
}

core::Vec3 EditorApp::sunElevationKnobWorld() const {
    return sunOrbitCenter() + sunToSunDir() * sunDirectionHandleLength();
}

core::Vec3 EditorApp::sunNorthSouthKnobWorld() const {
    return sunOrbitCenter() + sunUpTiltDir(sun_north_south_) * sunDirectionHandleLength();
}

bool EditorApp::sunDirectionHandleScreen(float* out_hx, float* out_hy) const {
    float hx = 0.0f, hy = 0.0f;
    if (!projectToCanvas(sunDirectionHandleWorld(), &hx, &hy)) return false;
    if (out_hx) *out_hx = hx;
    if (out_hy) *out_hy = hy;
    return true;
}

bool EditorApp::sunRingAngleAt(int ring, int canvas_x, int canvas_y, float* out_angle) const {
    const core::Vec3 center = sunOrbitCenter();
    core::Ray ray = camera_.rayFromScreen(canvas_x, canvas_y);
    if (ring == 0) {
        // 高度角环：太阳运行轨道平面（东升西落），由 X 轴与倾斜天顶方向张成。
        const core::Vec3 up_tilt = sunUpTiltDir(sun_drag_start_ns_);
        const core::Vec3 normal = core::normalize(core::cross(core::Vec3(1.0f, 0.0f, 0.0f), up_tilt));
        const float denom = core::dot(ray.dir, normal);
        if (std::fabs(denom) < 1e-5f) return false;
        const float t = core::dot(center - ray.origin, normal) / denom;
        if (t <= 0.0f) return false;
        const core::Vec3 hit = ray.origin + ray.dir * t;
        const core::Vec3 d = hit - center;
        if (out_angle) {
            *out_angle = std::atan2(core::dot(d, up_tilt), core::dot(d, core::Vec3(1.0f, 0.0f, 0.0f)));
        }
        return true;
    }
    // 南北向环：南北竖直平面（Y-Z 平面）内绕东西轴旋转。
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

bool EditorApp::hitSunRing(int canvas_x, int canvas_y, int* out_ring) const {
    const core::Vec3 center = sunOrbitCenter();
    const float radius = sunDirectionHandleLength();
    const core::Vec3 up_tilt = sunUpTiltDir(sun_north_south_);
    const float px = static_cast<float>(canvas_x);
    const float py = static_cast<float>(canvas_y);
    // 先判两个滑块：0=高度角滑块、1=南北向滑块。
    float ex = 0.0f, ey = 0.0f;
    if (projectToCanvas(sunElevationKnobWorld(), &ex, &ey)) {
        const float dx = px - ex;
        const float dy = py - ey;
        if (dx * dx + dy * dy <= 14.0f * 14.0f) {
            if (out_ring) *out_ring = 0;
            return true;
        }
    }
    float nx = 0.0f, ny = 0.0f;
    if (projectToCanvas(sunNorthSouthKnobWorld(), &nx, &ny)) {
        const float dx = px - nx;
        const float dy = py - ny;
        if (dx * dx + dy * dy <= 14.0f * 14.0f) {
            if (out_ring) *out_ring = 1;
            return true;
        }
    }
    // 再按屏幕距离判两圈旋转线。
    float best_dist = 10.0f;
    int best_ring = -1;
    const int segments = 72;
    for (int ring = 0; ring < 2; ++ring) {
        float prev_x = 0.0f, prev_y = 0.0f;
        bool have_prev = false;
        const int steps = ring == 0 ? segments : segments / 2;
        for (int i = 0; i <= steps; ++i) {
            const float a = ring == 0 ? 6.2831853f * static_cast<float>(i) / static_cast<float>(steps)
                                      : core::kPi * static_cast<float>(i) / static_cast<float>(steps);
            const core::Vec3 p =
                ring == 0 ? center + (core::Vec3(1.0f, 0.0f, 0.0f) * std::cos(a) + up_tilt * std::sin(a)) * radius
                          : center + core::Vec3(0.0f, std::sin(a), -std::cos(a)) * radius;
            float sx = 0.0f, sy = 0.0f;
            if (!projectToCanvas(p, &sx, &sy)) {
                have_prev = false;
                continue;
            }
            if (have_prev) {
                const float d = distanceToSegment(px, py, prev_x, prev_y, sx, sy);
                if (d < best_dist) {
                    best_dist = d;
                    best_ring = ring;
                }
            }
            prev_x = sx;
            prev_y = sy;
            have_prev = true;
        }
    }
    if (best_ring >= 0) {
        if (out_ring) *out_ring = best_ring;
        return true;
    }
    return false;
}

void EditorApp::beginSunRingDrag(int ring, int canvas_x, int canvas_y) {
    sun_drag_ring_ = ring;
    sunAnglesFromDirection(world_.sun().direction, &sun_drag_start_ns_, &sun_drag_start_el_);
    sun_drag_start_angle_ = 0.0f;
    sun_drag_angle_valid_ = sunRingAngleAt(ring, canvas_x, canvas_y, &sun_drag_start_angle_);
}

void EditorApp::updateSunRingDrag(int canvas_x, int canvas_y) {
    if (sun_drag_ring_ < 0) return;
    float angle = 0.0f;
    if (!sunRingAngleAt(sun_drag_ring_, canvas_x, canvas_y, &angle)) return;
    if (!sun_drag_angle_valid_) {
        sun_drag_start_angle_ = angle;
        sun_drag_angle_valid_ = true;
        return;
    }
    float delta = angle - sun_drag_start_angle_;
    while (delta > core::kPi) delta -= 2.0f * core::kPi;
    while (delta < -core::kPi) delta += 2.0f * core::kPi;
    float ns = sun_drag_start_ns_;
    float el = sun_drag_start_el_;
    if (sun_drag_ring_ == 0) el += delta * core::kRadToDeg;
    else ns += delta * core::kRadToDeg;
    if (input_.shift) {
        if (sun_drag_ring_ == 0) el = std::round(el / 15.0f) * 15.0f;
        else ns = std::round(ns / 15.0f) * 15.0f;
    }
    // 轨道弧角 -90~270°（覆盖全天），轨道倾角 0~180°（由纬度决定）。
    el = core::clampf(el, -90.0f, 270.0f);
    ns = core::clampf(ns, 0.0f, 180.0f);
    const core::Vec3 new_dir = sunDirectionFromAngles(ns, el);
    if (core::length(new_dir - world_.sun().direction) > 1e-4f) {
        world_.sun().direction = new_dir;
        sun_north_south_ = ns;
        sun_elevation_ = el;
        // 拖拽环直接改方向，这里同步回纬度与时间，保持面板输入一致。
        sun_latitude_ = core::sunLatitudeFromArcAngle(ns);
        sun_time_ = core::sunTimeFromArcAngle(el, sun_longitude_);
        setStatus(trf(Str::StatusSunDirection, static_cast<double>(new_dir.x),
                      static_cast<double>(new_dir.y), static_cast<double>(new_dir.z)));
    }
}

void EditorApp::drawSunDirectionRings() {
    const core::Vec3 center = sunOrbitCenter();
    const float radius = sunDirectionHandleLength();
    const core::Vec3 up_tilt = sunUpTiltDir(sun_north_south_);
    const int segments = 72;
    const bool el_hot = (sun_drag_ring_ == 0) || (sun_drag_ring_ < 0 && sun_hover_ring_ == 0);
    const bool ns_hot = (sun_drag_ring_ == 1) || (sun_drag_ring_ < 0 && sun_hover_ring_ == 1);
    const core::Vec3 el_color = el_hot ? kColorHot : core::Vec3(1.0f, 0.78f, 0.28f);
    const core::Vec3 ns_color = ns_hot ? kColorHot : core::Vec3(0.45f, 0.82f, 1.0f);
    core::Vec3 prev_el(0.0f);
    core::Vec3 prev_ns(0.0f);
    for (int i = 0; i <= segments; ++i) {
        const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
        const core::Vec3 p_el =
            center + (core::Vec3(1.0f, 0.0f, 0.0f) * std::cos(a) + up_tilt * std::sin(a)) * radius;
        if (i > 0) {
            rasterizer_.drawLine(prev_el, p_el, el_color, el_hot ? 1.0f : 0.85f, false, 0.0f, 0.0f, 0.0f,
                                 el_hot ? 3 : 2);
        }
        prev_el = p_el;
    }
    for (int i = 0; i <= segments / 2; ++i) {
        const float a = core::kPi * static_cast<float>(i) / static_cast<float>(segments / 2);
        const core::Vec3 p_ns = center + core::Vec3(0.0f, std::sin(a), -std::cos(a)) * radius;
        if (i > 0) {
            rasterizer_.drawLine(prev_ns, p_ns, ns_color, ns_hot ? 1.0f : 0.85f, false, 0.0f, 0.0f, 0.0f,
                                 ns_hot ? 3 : 2);
        }
        prev_ns = p_ns;
    }
    rasterizer_.drawLine(center, sunElevationKnobWorld(), el_color, 0.8f, false, 0.0f, 0.0f, 0.0f, 2);
    rasterizer_.drawLine(center, sunNorthSouthKnobWorld(), ns_color, 0.8f, false, 0.0f, 0.0f, 0.0f, 2);
}

bool EditorApp::selectedTransformCenter(core::Vec3* out_center, bool* out_is_light) const {
    const core::Actor* obj = world_.findActor(selected_object_id_);
    if (obj) {
        *out_center = obj->position();
        if (out_is_light) *out_is_light = false;
        return true;
    }
    const auto& lights = world_.lights();
    if (selected_light_ >= 0 && selected_light_ < static_cast<int>(lights.size())) {
        const core::Light& light = lights[static_cast<size_t>(selected_light_)];
        if (light_axes_hidden_ && light.type != core::LightType::Point) {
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

bool EditorApp::selectedTransformEditable(core::Vec3** out_pos, core::Vec3** out_rot, core::Vec3** out_scale,
                                          bool* out_is_light) {
    core::Actor* obj = world_.findActor(selected_object_id_);
    if (obj) {
        if (out_pos) *out_pos = &obj->position();
        if (out_rot) *out_rot = &obj->rotation();
        if (out_scale) *out_scale = &obj->scale();
        if (out_is_light) *out_is_light = false;
        return true;
    }
    auto& lights = world_.lights();
    if (selected_light_ >= 0 && selected_light_ < static_cast<int>(lights.size())) {
        core::Light& light = lights[static_cast<size_t>(selected_light_)];
        if (out_pos) *out_pos = &light.position;
        if (out_rot) *out_rot = nullptr;
        if (out_scale) *out_scale = nullptr;
        if (out_is_light) *out_is_light = true;
        return true;
    }
    return false;
}

core::Light* EditorApp::selectedDirectionLight() {
    if (!light_axes_hidden_) return nullptr;
    auto& lights = world_.lights();
    if (selected_light_ < 0 || selected_light_ >= static_cast<int>(lights.size())) return nullptr;
    core::Light& light = lights[static_cast<size_t>(selected_light_)];
    if (light.type == core::LightType::Point) return nullptr;
    return &light;
}

void EditorApp::drawTransformGizmo() {
    if (tool_ != ToolMode::Object) return;
    if (sun_direction_active_) {
        drawSunDirectionRings();
        return;
    }
    core::Vec3 center(0.0f);
    bool is_light = false;
    if (!selectedTransformCenter(&center, &is_light)) return;

    // 光源只保留 XYZ 移动轴线，不提供旋转/缩放 gizmo。
    const TransformMode mode = is_light ? TransformMode::Move : transform_mode_;
    const float len = gizmoLength(center);
    const int hot = (gizmo_drag_axis_ >= 0) ? gizmo_drag_axis_ : gizmo_axis_;

    auto colorOf = [&](int axis) { return (hot == axis) ? kColorHot : axisColor(axis); };

    if (mode == TransformMode::Rotate) {
        // 三个旋转环：分别绕 X / Y / Z
        const int segments = 64;
        for (int axis = 0; axis < 3; ++axis) {
            core::Vec3 n = axisVector(axis);
            core::Vec3 u = (axis == 1) ? kAxisX : kAxisY;
            core::Vec3 v = core::cross(n, u);
            core::Vec3 prev(0.0f);
            const int width = (hot == axis) ? 4 : 3;
            for (int i = 0; i <= segments; ++i) {
                float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
                core::Vec3 p = center + (u * std::cos(a) + v * std::sin(a)) * len;
                if (i > 0) rasterizer_.drawLine(prev, p, colorOf(axis), 1.0f, false, 0.0f, 0.0f, 0.0f, width);
                prev = p;
            }
        }
        return;
    }

    for (int axis = 0; axis < 3; ++axis) {
        const core::Vec3 dir = axisVector(axis);
        const core::Vec3 tip = center + dir * len;
        const core::Vec3 color = colorOf(axis);
        const int axis_width = (hot == axis) ? 4 : 3;
        rasterizer_.drawLine(center, tip, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);

        // 箭头 / 方块：用三根短线拼一个小十字，方向随轴变化也看得清
        const float h = len * 0.09f;
        core::Vec3 side_a = (axis == 1) ? kAxisX : kAxisY;
        core::Vec3 side_b = core::cross(dir, side_a);
        if (mode == TransformMode::Move) {
            // 箭头：从 tip 往前一点，向两侧收成锥形
            core::Vec3 back = tip - dir * (h * 1.6f);
            rasterizer_.drawLine(tip, back + side_a * h, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            rasterizer_.drawLine(tip, back - side_a * h, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            rasterizer_.drawLine(tip, back + side_b * h, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            rasterizer_.drawLine(tip, back - side_b * h, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
        } else {
            // 缩放：小方块轮廓
            for (int i = 0; i < 4; ++i) {
                core::Vec3 a = (i == 0 || i == 3) ? side_a * h : -side_a * h;
                core::Vec3 b = (i < 2) ? side_b * h : -side_b * h;
                core::Vec3 c = ((i == 0 || i == 3) ? -side_a : side_a) * h;
                core::Vec3 d = (i < 2) ? -side_b * h : side_b * h;
                rasterizer_.drawLine(tip + a + b, tip + c + d, color, 1.0f, false, 0.0f, 0.0f, 0.0f, axis_width);
            }
        }
    }

    // 双轴交互区域：移动模式为方形面板，缩放模式为直角三角形面板。
    const bool triangle = (mode == TransformMode::Scale);
    for (int handle = kHandleXY; handle <= kHandleYZ; ++handle) {
        core::Vec3 pts[4];
        core::Vec3 base_color(1.0f);
        const int count = buildDualAxisHandle(triangle, center, len, handle, pts, &base_color);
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
        rasterizer_.drawMesh(mesh, mat);

        const core::Vec3 line_color = hovered ? kColorHot : base_color;
        for (int i = 0; i < count; ++i) {
            rasterizer_.drawLine(pts[i], pts[(i + 1) % count], line_color, 0.95f, false, 0.0f, 0.0f, 0.0f,
                                 hovered ? 3 : 2);
        }
    }
}

int EditorApp::pickGizmoAxis(int canvas_x, int canvas_y) const {
    if (tool_ != ToolMode::Object) return -1;
    core::Vec3 center(0.0f);
    bool is_light = false;
    if (!selectedTransformCenter(&center, &is_light)) return -1;

    const TransformMode mode = is_light ? TransformMode::Move : transform_mode_;
    const float len = gizmoLength(center);
    const float px = static_cast<float>(canvas_x);
    const float py = static_cast<float>(canvas_y);

    float cx = 0.0f, cy = 0.0f;
    if (!projectToCanvas(center, &cx, &cy)) return -1;

    if (mode == TransformMode::Rotate) {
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

    // 优先命中双轴交互区域（方形/直角三角形），再检测单轴线段。
    if (mode == TransformMode::Move || mode == TransformMode::Scale) {
        const bool triangle = (mode == TransformMode::Scale);
        for (int handle = kHandleXY; handle <= kHandleYZ; ++handle) {
            core::Vec3 pts[4];
            core::Vec3 color;
            const int count = buildDualAxisHandle(triangle, center, len, handle, pts, &color);
            float sx[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            float sy[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            bool ok = true;
            for (int i = 0; i < count; ++i) {
                if (!projectToCanvas(pts[i], &sx[i], &sy[i])) {
                    ok = false;
                    break;
                }
            }
            if (ok && pointInConvexPolygon(px, py, sx, sy, count)) return handle;
        }
    }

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

bool EditorApp::planeHitPoint(const core::Vec3& center, int axis_a, int axis_b, int canvas_x, int canvas_y,
                              core::Vec3* out_hit) const {
    core::Ray ray = camera_.rayFromScreen(canvas_x, canvas_y);
    const core::Vec3 normal = core::cross(axisVector(axis_a), axisVector(axis_b));
    const float denom = core::dot(ray.dir, normal);
    if (std::fabs(denom) < 1e-4f) return false;
    const float t = core::dot(center - ray.origin, normal) / denom;
    if (t <= 0.0f) return false;
    if (out_hit) *out_hit = ray.origin + ray.dir * t;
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
    core::Vec3* pos = nullptr;
    core::Vec3* rot = nullptr;
    core::Vec3* scale = nullptr;
    bool is_light = false;
    if (!selectedTransformEditable(&pos, &rot, &scale, &is_light)) return;

    gizmo_drag_axis_ = axis;
    core::Light* dir_light = selectedDirectionLight();
    gizmo_drag_direction_ = dir_light != nullptr;
    if (dir_light) {
        const float dir_len = core::length(dir_light->direction);
        const core::Vec3 dir =
            dir_len > 1e-5f ? dir_light->direction * (1.0f / dir_len) : core::Vec3(0.0f, -1.0f, 0.0f);
        gizmo_start_pos_ = dir_light->position + dir * lightDirectionHandleLength(dir_light->position);
    } else {
        gizmo_start_pos_ = *pos;
    }
    gizmo_start_scale_ = (scale && !is_light) ? *scale : core::Vec3(1.0f);
    gizmo_start_rot_ = rot ? *rot : core::Vec3(0.0f);
    gizmo_start_t_ = 0.0f;
    gizmo_start_angle_ = 0.0f;
    gizmo_drag_undo_ = false;

    const TransformMode mode = is_light ? TransformMode::Move : transform_mode_;
    if (mode == TransformMode::Rotate) {
        ringAngle(gizmo_start_pos_, axis, canvas_x, canvas_y, &gizmo_start_angle_);
    } else if (axis >= kHandleXY) {
        int a = 0, b = 1;
        dualHandleAxes(axis, &a, &b);
        if (!planeHitPoint(gizmo_start_pos_, a, b, canvas_x, canvas_y, &gizmo_start_plane_hit_)) {
            gizmo_start_plane_hit_ = gizmo_start_pos_;
        }
    } else {
        axisParameter(gizmo_start_pos_, axis, canvas_x, canvas_y, &gizmo_start_t_);
    }
}

void EditorApp::updateGizmoDrag(int canvas_x, int canvas_y) {
    core::Vec3* pos = nullptr;
    core::Vec3* rot = nullptr;
    core::Vec3* scale = nullptr;
    bool is_light = false;
    if (!selectedTransformEditable(&pos, &rot, &scale, &is_light) || gizmo_drag_axis_ < 0) return;

    const int axis = gizmo_drag_axis_;
    const bool snap = input_.shift;
    const TransformMode mode = is_light ? TransformMode::Move : transform_mode_;

    if (mode == TransformMode::Move) {
        core::Vec3 target = gizmo_start_pos_;
        if (axis >= kHandleXY) {
            int a = 0, b = 1;
            dualHandleAxes(axis, &a, &b);
            core::Vec3 hit(0.0f);
            if (!planeHitPoint(gizmo_start_pos_, a, b, canvas_x, canvas_y, &hit)) return;
            core::Vec3 delta = hit - gizmo_start_plane_hit_;
            if (snap) {
                delta.x = std::round(delta.x);
                delta.y = std::round(delta.y);
                delta.z = std::round(delta.z);
            }
            target = gizmo_start_pos_ + delta;
        } else {
            float t = 0.0f;
            if (!axisParameter(gizmo_start_pos_, axis, canvas_x, canvas_y, &t)) return;
            float delta = t - gizmo_start_t_;
            if (snap) delta = std::round(delta);
            target = gizmo_start_pos_ + axisVector(axis) * delta;
        }
        if (gizmo_drag_direction_) {
            if (core::Light* dir_light = selectedDirectionLight()) {
                const core::Vec3 delta_dir = target - dir_light->position;
                if (core::length(delta_dir) > 1e-5f) {
                    const core::Vec3 new_dir = core::normalize(delta_dir);
                    if (core::length(new_dir - dir_light->direction) > 1e-4f) {
                        if (!gizmo_drag_undo_) {
                            pushUndo(Str::UndoTransformLight);
                            gizmo_drag_undo_ = true;
                        }
                        dir_light->direction = new_dir;
                        setStatus(trf(Str::StatusLightDirection, selected_light_ + 1, static_cast<double>(new_dir.x),
                                      static_cast<double>(new_dir.y), static_cast<double>(new_dir.z)));
                    }
                }
            }
            return;
        }
        if (core::length(target - *pos) > 1e-4f) {
            if (!gizmo_drag_undo_) {
                pushUndo(is_light ? Str::UndoTransformLight : Str::UndoTransform);
                gizmo_drag_undo_ = true;
            }
            *pos = target;
            if (is_light) {
                setStatus(trf(Str::StatusLightMoved, selected_light_ + 1, static_cast<double>(target.x),
                              static_cast<double>(target.y), static_cast<double>(target.z)));
            } else {
                setStatus(trf(Str::StatusObjectMoved, static_cast<double>(target.x), static_cast<double>(target.y),
                              static_cast<double>(target.z)));
            }
        }
        return;
    }

    if (mode == TransformMode::Scale) {
        if (!scale) return;
        core::Vec3 next_scale = gizmo_start_scale_;
        auto scaleAxis = [&](int ax, float factor) {
            if (ax == 0) next_scale.x = std::max(0.05f, gizmo_start_scale_.x * factor);
            else if (ax == 1) next_scale.y = std::max(0.05f, gizmo_start_scale_.y * factor);
            else if (ax == 2) next_scale.z = std::max(0.05f, gizmo_start_scale_.z * factor);
        };
        if (axis >= kHandleXY) {
            int a = 0, b = 1;
            dualHandleAxes(axis, &a, &b);
            core::Vec3 hit(0.0f);
            if (!planeHitPoint(gizmo_start_pos_, a, b, canvas_x, canvas_y, &hit)) return;
            const core::Vec3 start_vec = gizmo_start_plane_hit_ - gizmo_start_pos_;
            const core::Vec3 cur_vec = hit - gizmo_start_pos_;
            const float start_len = core::length(start_vec);
            if (start_len < 1e-4f) return;
            float factor = core::length(cur_vec) / start_len;
            factor = std::max(0.05f, factor);
            if (snap) factor = std::max(0.05f, std::round(factor * 10.0f) / 10.0f);
            scaleAxis(a, factor);
            scaleAxis(b, factor);
        } else {
            float t = 0.0f;
            if (!axisParameter(gizmo_start_pos_, axis, canvas_x, canvas_y, &t)) return;
            float len = gizmoLength(gizmo_start_pos_);
            float factor = 1.0f + (t - gizmo_start_t_) / std::max(1.0f, len);
            factor = std::max(0.05f, factor);
            if (snap) factor = std::max(0.05f, std::round(factor * 10.0f) / 10.0f);
            scaleAxis(axis, factor);
        }
        if (!gizmo_drag_undo_) {
            pushUndo(Str::UndoTransform);
            gizmo_drag_undo_ = true;
        }
        *scale = next_scale;
        setStatus(trf(Str::StatusObjectScaled, static_cast<double>(next_scale.x),
                      static_cast<double>(next_scale.y), static_cast<double>(next_scale.z)));
        return;
    }

    // Rotate
    if (!rot) return;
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
    *rot = rotation;
    setStatus(trf(Str::StatusObjectRotated, static_cast<double>(rotation.x * core::kRadToDeg),
                  static_cast<double>(rotation.y * core::kRadToDeg),
                  static_cast<double>(rotation.z * core::kRadToDeg)));
}

}  // namespace editor
}  // namespace cec
