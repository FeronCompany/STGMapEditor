#include "editor/ViewportGrid.h"

#include <algorithm>
#include <cmath>

namespace cec {
namespace editor {

void drawInfiniteViewportGrid(core::Rasterizer& rasterizer, const core::OrbitCamera& camera) {
    // 按相机距离自适应网格间距，并以相机目标点为基准对齐世界网格，形成无限延伸的网格。
    const float view_distance = camera.distance;
    float cell = 1.0f;
    if (view_distance > 260.0f) cell = 20.0f;
    else if (view_distance > 120.0f) cell = 5.0f;
    else if (view_distance > 55.0f) cell = 2.0f;
    const float major_every = 5.0f * cell;
    const int half_count = 70;
    const float extent = cell * static_cast<float>(half_count);
    const float origin_x = std::floor(camera.target.x / cell) * cell;
    const float origin_z = std::floor(camera.target.z / cell) * cell;
    const core::Vec3 minor_color(0.62f, 0.66f, 0.72f);
    const core::Vec3 major_color(0.84f, 0.87f, 0.92f);
    for (int i = -half_count; i <= half_count; ++i) {
        const float coord_x = origin_x + static_cast<float>(i) * cell;
        const float coord_z = origin_z + static_cast<float>(i) * cell;
        const float mod_x = std::fmod(std::fabs(coord_x), major_every);
        const bool major_x = (mod_x < cell * 0.25f || std::fabs(mod_x - major_every) < cell * 0.25f);
        const float mod_z = std::fmod(std::fabs(coord_z), major_every);
        const bool major_z = (mod_z < cell * 0.25f || std::fabs(mod_z - major_every) < cell * 0.25f);
        const core::Vec3 color_x = major_x ? major_color : minor_color;
        const core::Vec3 color_z = major_z ? major_color : minor_color;
        const float alpha_x = major_x ? 0.58f : 0.22f;
        const float alpha_z = major_z ? 0.58f : 0.22f;
        const int width_x = major_x ? 2 : 1;
        const int width_z = major_z ? 2 : 1;
        rasterizer.drawLine(core::Vec3(coord_x, 0.0f, origin_z - extent),
                            core::Vec3(coord_x, 0.0f, origin_z + extent), color_x, alpha_x, true, 0.0f, 0.0f, 0.0f,
                            width_x);
        rasterizer.drawLine(core::Vec3(origin_x - extent, 0.0f, coord_z),
                            core::Vec3(origin_x + extent, 0.0f, coord_z), color_z, alpha_z, true, 0.0f, 0.0f, 0.0f,
                            width_z);
    }

    // 世界原点处的 XYZ 轴线（X 红 / Y 绿 / Z 蓝），与轴指示器颜色一致。
    const core::Vec3 axis_x_color(1.0f, 0.36f, 0.32f);
    const core::Vec3 axis_y_color(0.50f, 0.86f, 0.42f);
    const core::Vec3 axis_z_color(0.38f, 0.62f, 0.98f);
    const float axis_extent = std::max(30.0f, cell * 40.0f);
    rasterizer.drawLine(core::Vec3(-axis_extent, 0.02f, 0.0f), core::Vec3(axis_extent, 0.02f, 0.0f), axis_x_color, 0.85f,
                        true, 0.0f, 0.0f, 0.0f, 2);
    rasterizer.drawLine(core::Vec3(0.0f, 0.02f, -axis_extent), core::Vec3(0.0f, 0.02f, axis_extent), axis_z_color, 0.85f,
                        true, 0.0f, 0.0f, 0.0f, 2);
    rasterizer.drawLine(core::Vec3(0.0f, 0.0f, 0.0f), core::Vec3(0.0f, std::max(16.0f, cell * 12.0f), 0.0f),
                        axis_y_color, 0.85f, true, 0.0f, 0.0f, 0.0f, 2);
}

}  // namespace editor
}  // namespace cec
