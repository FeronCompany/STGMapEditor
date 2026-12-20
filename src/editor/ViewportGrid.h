#pragma once

#include "render/Camera.h"
#include "render/Rasterizer.h"

namespace cec {
namespace editor {

// 在 y = 0 平面绘制随相机距离自适应间距的灰白色无限网格，并在世界原点绘制 XYZ 彩色轴线。
void drawInfiniteViewportGrid(core::Rasterizer& rasterizer, const core::OrbitCamera& camera);

}  // namespace editor
}  // namespace cec
