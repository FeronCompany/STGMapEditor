#pragma once

#include "platform/Window.h"

namespace cec {
namespace core {
class OrbitCamera;
}
namespace editor {

// 视口相机控制参数：pointer_in_viewport 表示指针位于可用视口区域（未被浮层/控件遮挡）；
// allow_keyboard 控制是否响应 WASD/QE 与方向键；dt 为帧间隔（秒）；speed 为移动/缩放速度倍率。
struct ViewportCameraControl {
    bool pointer_in_viewport = false;
    bool allow_keyboard = true;
    float dt = 0.016f;
    float speed = 1.0f;
};

// 轨道相机视口交互控制器（与主工作台视角操作模式一致）：
// 右键旋转（按住右键时方向键也可旋转）、中键/Alt+左键平移、滚轮缩放、WASD/QE 移动，Shift 加速；
// 旋转/平移开始后指针移出视口仍保持拖拽直到松开，方便其他工作台视口直接复用。
class ViewportCameraController {
public:
    // 按当前帧输入更新相机；camera 为目标轨道相机，input 为当前帧输入，control 为控制参数。
    void update(core::OrbitCamera& camera, const core::InputState& input, const ViewportCameraControl& control);
    // 清空拖拽状态（切换工作台或重新打开视图时调用）。
    void reset();

private:
    bool orbit_drag_ = false;
    bool pan_drag_ = false;
};

}  // namespace editor
}  // namespace cec
