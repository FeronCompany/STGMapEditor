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