#include "ui/ViewportWidgets.h"

#include <algorithm>
#include <cmath>

#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_viewportwidgets {

// 轴指示器画在不透明像素上：按远近把轴色往底盘底色上压，避免半透明叠加出重影。
Rgba axisShadeColor(const core::Vec3& color, float t) {
    const Rgba base = theme::palette().axis_bg;
    const float bg[3] = {static_cast<float>(base.r), static_cast<float>(base.g), static_cast<float>(base.b)};
    const float src[3] = {color.x * 255.0f, color.y * 255.0f, color.z * 255.0f};
    unsigned char out[3];
    for (int i = 0; i < 3; ++i) {
        out[i] = static_cast<unsigned char>(core::clampf(bg[i] + (src[i] - bg[i]) * t, 0.0f, 255.0f));
    }
    return rgba(out[0], out[1], out[2], 255);
}

}  // namespace detail_viewportwidgets
using namespace detail_viewportwidgets;

void drawViewportAxisIndicator(core::Ui& ui, const core::Mat4& view, core::AxisMode axis_mode, int center_x,
                               int center_y, int disk_radius, float axis_len, float label_offset) {
    ui.disk(center_x, center_y, disk_radius, theme::palette().axis_bg);
    ui.circle(center_x, center_y, disk_radius, theme::palette().axis_ring, 64);

    // 轴指示器始终显示用户坐标轴：Y-up 直接显示内部轴；Z-up 下用户 X/Y/Z 对应内部 X/-Z/Y。
    core::Vec3 axis_dirs[3] = {core::Vec3(1.0f, 0.0f, 0.0f), core::Vec3(0.0f, 1.0f, 0.0f),
                               core::Vec3(0.0f, 0.0f, 1.0f)};
    if (axis_mode == core::AxisMode::ZUp) {
        axis_dirs[0] = core::Vec3(1.0f, 0.0f, 0.0f);
        axis_dirs[1] = core::Vec3(0.0f, 0.0f, -1.0f);
        axis_dirs[2] = core::Vec3(0.0f, 1.0f, 0.0f);
    }
    const core::Vec3 axis_colors[3] = {core::Vec3(0.95f, 0.36f, 0.32f), core::Vec3(0.50f, 0.86f, 0.42f),
                                       core::Vec3(0.38f, 0.62f, 0.98f)};
    const char* axis_names[3] = {"X", "Y", "Z"};

    // 视图矩阵是正交旋转：把世界轴变换到相机空间后，x/y 就是屏幕方向，z 是朝向相机的深度。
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
        const Rgba color = axisShadeColor(axis_colors[i], 0.55f + 0.45f * nearness);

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

        ui.lineThick(static_cast<float>(center_x), static_cast<float>(center_y), tip_x[i], tip_y[i], color, 2);
        ui.disk(static_cast<int>(std::lround(tip_x[i])), static_cast<int>(std::lround(tip_y[i])), 3, color);

        const int label_x = center_x + static_cast<int>(dir_x * label_offset);
        const int label_y = center_y + static_cast<int>(dir_y * label_offset);
        const int text_w = ui.textWidth(axis_names[i], 12, true);
        ui.text(label_x - text_w / 2, label_y - 8, axis_names[i], color, 12, true);
    }
}

bool drawCameraSpeedControl(core::Ui& ui, int slider_id, int x, int y, int w, int h, float* speed, const char* label) {
    if (!speed || w <= 0 || h <= 0) return false;
    ui.fill(x, y, w, h, theme::palette().canvas_badge_bg);
    ui.stroke(x, y, w, h, theme::palette().panel_border);
    // 摄像机图标：机身 + 右侧梯形镜头，位于滑条左侧。
    const Rgba icon_color = theme::palette().text_dim;
    const int ix = x + 10;
    const int iy = y + (h - 12) / 2;
    ui.roundedRect(ix, iy, 13, 12, 2, icon_color);
    for (int c = 0; c < 7; ++c) {
        const int lens_h = 12 - c;
        ui.fill(ix + 13 + c, iy + (c + 1) / 2, 1, lens_h, icon_color);
    }
    const int slider_x = x + 32;
    const int slider_y = y + 3;
    const int slider_w = std::max(40, w - 38);
    const int slider_h = std::max(20, h - 6);
    return ui.slider(slider_id, slider_x, slider_y, slider_w, slider_h, label ? label : "", speed, 0.1f, 50.0f, "x",
                     true);
}

}  // namespace editor
}  // namespace cec
