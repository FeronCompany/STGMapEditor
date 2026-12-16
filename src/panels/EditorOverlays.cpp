#include "app/EditorApp.h"

#include <algorithm>
#include <cmath>

namespace cec {
namespace editor {

namespace detail_editoroverlays {

// 指示器画在不透明像素上：按远近把轴色往底盘底色上压，避免半透明叠加出重影。
Rgba axisShade(const core::Vec3& color, float t) {
    const Rgba base = theme::palette().axis_bg;
    const float bg[3] = {static_cast<float>(base.r), static_cast<float>(base.g), static_cast<float>(base.b)};
    const float src[3] = {color.x * 255.0f, color.y * 255.0f, color.z * 255.0f};
    unsigned char out[3];
    for (int i = 0; i < 3; ++i) {
        out[i] = static_cast<unsigned char>(core::clampf(bg[i] + (src[i] - bg[i]) * t, 0.0f, 255.0f));
    }
    return rgba(out[0], out[1], out[2], 255);
}

}  // namespace detail_editoroverlays
using namespace detail_editoroverlays;

void EditorApp::drawBottomBar() {
    const int y = bottom_bar_.y;
    ui_.fill(0, y, bottom_bar_.w, bottom_bar_.h, theme::palette().bar_bg);
    ui_.fill(0, y, bottom_bar_.w, 1, theme::palette().panel_border);
    ui_.blockRect(0, y, bottom_bar_.w, bottom_bar_.h);

    ui_.text(16, y + 8, status_.c_str(), theme::palette().text, 12);

    std::string camera_text =
        trf(Str::BottomCamera, static_cast<double>(camera_.target.x), static_cast<double>(camera_.target.y),
            static_cast<double>(camera_.target.z), static_cast<double>(camera_.distance),
            static_cast<double>(camera_.pitch * core::kRadToDeg), static_cast<double>(region_band_width_),
            static_cast<double>(last_frame_ms_));
    int text_w = ui_.textWidth(camera_text.c_str(), 12);
    ui_.text(bottom_bar_.w - text_w - 16, y + 8, camera_text.c_str(), theme::palette().text_dim, 12);
}

void EditorApp::drawCanvasOverlays() {
    // 画布左上角的当前工具提示。
    Str hint_id = Str::HintTerrain;
    switch (tool_) {
        case ToolMode::Terrain: hint_id = Str::HintTerrain; break;
        case ToolMode::Region: hint_id = Str::HintRegion; break;
        case ToolMode::Object:
            hint_id = place_enabled_ ? (object_category_ == ObjectCategory::Light ? Str::HintPlaceLight : Str::HintObject)
                                     : Str::HintObjectIdle;
            break;
    }
    const char* hint = tr(hint_id);
    int tw = ui_.textWidth(hint, 12);
    ui_.fill(canvas_.x + 12, canvas_.y + 12, tw + 20, 24, theme::palette().canvas_badge_bg);
    ui_.text(canvas_.x + 22, canvas_.y + 18, hint, theme::palette().canvas_badge_text, 12);

    if (hover_valid_) {
        ui_.text(canvas_.x + 12, canvas_.y + canvas_.h - 26,
                 trf(Str::CursorPos, static_cast<double>(hover_point_.x), static_cast<double>(hover_point_.y),
                     static_cast<double>(hover_point_.z)).c_str(),
                 theme::palette().canvas_text, 12);
    }

    if (!show_regions_) {
        const char* hidden = tr(Str::RegionsHidden);
        ui_.text(canvas_.x + canvas_.w - ui_.textWidth(hidden, 12) - 16, canvas_.y + 18, hidden,
                 theme::palette().warning, 12);
    }

    // 选中点光源时，在范围球右侧显示可拖动的白色手柄（调整辐射半径）。
    if (tool_ == ToolMode::Object && show_light_gizmos_) {
        float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
        if (lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) {
            const int sx = canvas_.x + static_cast<int>(hx + 0.5f);
            const int sy = canvas_.y + static_cast<int>(hy + 0.5f);
            const core::MouseState& m = input_.mouse;
            const float dx = static_cast<float>(m.x - sx);
            const float dy = static_cast<float>(m.y - sy);
            const bool hot = (dx * dx + dy * dy <= 12.0f * 12.0f) || dragging_light_radius_;
            ui_.fill(sx - 6, sy - 6, 12, 12, theme::palette().light_handle_bg);
            ui_.stroke(sx - 6, sy - 6, 12, 12, hot ? theme::palette().accent : theme::palette().light_handle_ring);
            ui_.fill(sx - 2, sy - 2, 4, 4, theme::palette().light_handle_fill);
        }
        float dhx = 0.0f, dhy = 0.0f;
        if (!light_axes_hidden_ && lightDirectionHandleScreen(&dhx, &dhy)) {
            const int dx_px = canvas_.x + static_cast<int>(dhx + 0.5f);
            const int dy_px = canvas_.y + static_cast<int>(dhy + 0.5f);
            const core::MouseState& m = input_.mouse;
            const float mx = static_cast<float>(m.x - dx_px);
            const float my = static_cast<float>(m.y - dy_px);
            const bool hot = (mx * mx + my * my <= 14.0f * 14.0f);
            ui_.fill(dx_px - 6, dy_px - 6, 12, 12, theme::palette().light_handle_bg);
            ui_.stroke(dx_px - 6, dy_px - 6, 12, 12, hot ? theme::palette().accent : theme::palette().accent_soft);
            ui_.fill(dx_px - 2, dy_px - 2, 4, 4, theme::palette().accent);
        }
        float shx = 0.0f, shy = 0.0f;
        if (sunDirectionHandleScreen(&shx, &shy)) {
            const int sx = canvas_.x + static_cast<int>(shx + 0.5f);
            const int sy = canvas_.y + static_cast<int>(shy + 0.5f);
            const core::MouseState& m = input_.mouse;
            const float mx = static_cast<float>(m.x - sx);
            const float my = static_cast<float>(m.y - sy);
            const bool hot = (mx * mx + my * my <= 14.0f * 14.0f);
            ui_.fill(sx - 6, sy - 6, 12, 12, theme::palette().light_handle_bg);
            ui_.stroke(sx - 6, sy - 6, 12, 12,
                       (sun_direction_active_ || hot) ? theme::palette().accent : theme::palette().accent_soft);
            ui_.fill(sx - 2, sy - 2, 4, 4, theme::palette().accent);
        }
        if (sun_direction_active_) {
            float ehx = 0.0f, ehy = 0.0f;
            if (projectToCanvas(sunElevationKnobWorld(), &ehx, &ehy)) {
                const int ex = canvas_.x + static_cast<int>(ehx + 0.5f);
                const int ey = canvas_.y + static_cast<int>(ehy + 0.5f);
                const core::MouseState& m = input_.mouse;
                const float mx = static_cast<float>(m.x - ex);
                const float my = static_cast<float>(m.y - ey);
                const bool hot = (mx * mx + my * my <= 14.0f * 14.0f) || sun_drag_ring_ == 0 ||
                                 sun_hover_ring_ == 0;
                ui_.fill(ex - 6, ey - 6, 12, 12, theme::palette().light_handle_bg);
                ui_.stroke(ex - 6, ey - 6, 12, 12, hot ? theme::palette().accent : theme::palette().accent_soft);
                ui_.fill(ex - 2, ey - 2, 4, 4, theme::palette().accent);
            }
            float nhx = 0.0f, nhy = 0.0f;
            if (projectToCanvas(sunNorthSouthKnobWorld(), &nhx, &nhy)) {
                const int nx = canvas_.x + static_cast<int>(nhx + 0.5f);
                const int ny = canvas_.y + static_cast<int>(nhy + 0.5f);
                const core::MouseState& m = input_.mouse;
                const float mx = static_cast<float>(m.x - nx);
                const float my = static_cast<float>(m.y - ny);
                const bool hot = (mx * mx + my * my <= 14.0f * 14.0f) || sun_drag_ring_ == 1 ||
                                 sun_hover_ring_ == 1;
                ui_.fill(nx - 6, ny - 6, 12, 12, theme::palette().light_handle_bg);
                ui_.stroke(nx - 6, ny - 6, 12, 12, hot ? theme::palette().accent : theme::palette().accent_soft);
                ui_.fill(nx - 2, ny - 2, 4, 4, theme::palette().accent);
            }
        }
    }

    drawAxisIndicator();
}

void EditorApp::drawAxisIndicator() {
    if (canvas_.w < 220 || canvas_.h < 220) return;

    const int center_x = canvas_.x + 60;
    const int center_y = canvas_.y + canvas_.h - 104;
    const int disk_radius = 48;
    const float axis_len = 26.0f;
    const float label_offset = 34.0f;

    ui_.disk(center_x, center_y, disk_radius, theme::palette().axis_bg);
    ui_.circle(center_x, center_y, disk_radius, theme::palette().axis_ring, 64);

    const core::Vec3 axis_dirs[3] = {core::Vec3(1.0f, 0.0f, 0.0f), core::Vec3(0.0f, 1.0f, 0.0f),
                                     core::Vec3(0.0f, 0.0f, 1.0f)};
    const core::Vec3 axis_colors[3] = {core::Vec3(0.95f, 0.36f, 0.32f), core::Vec3(0.50f, 0.86f, 0.42f),
                                       core::Vec3(0.38f, 0.62f, 0.98f)};
    const char* axis_names[3] = {"X", "Y", "Z"};

    // 视图矩阵是正交旋转：把世界轴变换到相机空间后，x/y 就是屏幕方向，z 是朝向相机的深度。
    const core::Mat4 view = camera_.view();
    float tip_x[3] = {0.0f, 0.0f, 0.0f};
    float tip_y[3] = {0.0f, 0.0f, 0.0f};
    float depth[3] = {0.0f, 0.0f, 0.0f};
    for (int i = 0; i < 3; ++i) {
        const core::Vec3 v = view.transformVector(axis_dirs[i]);
        tip_x[i] = static_cast<float>(center_x) + v.x * axis_len;
        tip_y[i] = static_cast<float>(center_y) - v.y * axis_len;
        depth[i] = v.z;
    }

    // 靠近观察者的轴后画，压住指向屏幕深处的轴。
    int order[3] = {0, 1, 2};
    std::sort(order, order + 3, [&depth](int a, int b) { return depth[a] < depth[b]; });

    for (int k = 0; k < 3; ++k) {
        const int i = order[k];
        const float nearness = core::clampf(depth[i] * 0.5f + 0.5f, 0.0f, 1.0f);
        const Rgba color = axisShade(axis_colors[i], 0.55f + 0.45f * nearness);

        float dir_x = tip_x[i] - static_cast<float>(center_x);
        float dir_y = tip_y[i] - static_cast<float>(center_y);
        const float proj_len = std::sqrt(dir_x * dir_x + dir_y * dir_y);
        if (proj_len > 1e-3f) {
            dir_x /= proj_len;
            dir_y /= proj_len;
        } else {
            dir_x = 0.0f;
            dir_y = -1.0f;
        }

        ui_.lineThick(static_cast<float>(center_x), static_cast<float>(center_y), tip_x[i], tip_y[i], color, 2);
        ui_.disk(static_cast<int>(std::lround(tip_x[i])), static_cast<int>(std::lround(tip_y[i])), 3, color);

        const int label_x = center_x + static_cast<int>(dir_x * label_offset);
        const int label_y = center_y + static_cast<int>(dir_y * label_offset);
        const int text_w = ui_.textWidth(axis_names[i], 12, true);
        ui_.text(label_x - text_w / 2, label_y - 8, axis_names[i], color, 12, true);
    }
}

}  // namespace editor
}  // namespace cec
