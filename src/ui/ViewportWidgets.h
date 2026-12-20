#pragma once

#include "math/AxisMode.h"
#include "math/Math.h"
#include "ui/Ui.h"

namespace cec {
namespace editor {

// 绘制视口 XYZ 轴向指示器：view 为相机视图矩阵，axis_mode 决定用户坐标轴映射；
// center_x/center_y 为指示器中心，disk_radius/axis_len/label_offset 控制尺寸。
void drawViewportAxisIndicator(core::Ui& ui, const core::Mat4& view, core::AxisMode axis_mode, int center_x,
                               int center_y, int disk_radius = 48, float axis_len = 26.0f,
                               float label_offset = 34.0f);

// 绘制带底板和摄像机图标的镜头速度滑条；slider_id 需在调用方界面内唯一，
// speed 为速度倍率存储地址，label 为滑条文案；返回本帧滑条值是否发生变化。
bool drawCameraSpeedControl(core::Ui& ui, int slider_id, int x, int y, int w, int h, float* speed, const char* label);

}  // namespace editor
}  // namespace cec
