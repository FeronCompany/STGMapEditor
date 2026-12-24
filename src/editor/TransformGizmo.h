#pragma once

#include "math/AxisMode.h"
#include "math/Math.h"
#include "render/Camera.h"
#include "render/Rasterizer.h"

namespace cec {
namespace editor {

// 变换模式：主工作台 Actor 变换与类编辑器组件变换共用。
enum class TransformMode { Move = 0, Rotate, Scale };

// 变换手柄编号：0/1/2 为单轴 X/Y/Z；3/4/5 为双轴 XY/XZ/YZ（移动为平面方块、缩放为直角三角形）。
constexpr int kGizmoHandleNone = -1;
constexpr int kGizmoHandleX = 0;
constexpr int kGizmoHandleY = 1;
constexpr int kGizmoHandleZ = 2;
constexpr int kGizmoHandleXY = 3;
constexpr int kGizmoHandleXZ = 4;
constexpr int kGizmoHandleYZ = 5;

// 视口矩形（窗口像素坐标），使手柄拾取/拖动可复用于主画布与类编辑器独立视口。
struct GizmoViewport {
    int x = 0;
    int y = 0;
    int width = 1;
    int height = 1;
};

// 手柄在世界空间中的位置、长度与三轴方向（默认世界 X/Y/Z，可替换为局部正交轴）。
struct TransformGizmoFrame {
    core::Vec3 origin = core::Vec3(0.0f);
    float length = 5.0f;
    core::Vec3 axes[3] = {core::Vec3(1.0f, 0.0f, 0.0f), core::Vec3(0.0f, 1.0f, 0.0f),
                          core::Vec3(0.0f, 0.0f, 1.0f)};
};

// 一次手柄拖动会话的起始状态。
struct TransformGizmoDragState {
    bool active = false;
    TransformMode mode = TransformMode::Move;
    int handle = kGizmoHandleNone;
    TransformGizmoFrame frame;
    core::Vec3 start_origin = core::Vec3(0.0f);
    core::Vec3 start_plane_hit = core::Vec3(0.0f);
    float start_axis_t = 0.0f;
    float start_ring_angle = 0.0f;
};

// 拖动结果增量：调用方按自身对象类型映射到位置/旋转/缩放。
struct TransformGizmoDelta {
    core::Vec3 translation = core::Vec3(0.0f);     // Move：世界空间平移增量
    float rotation_angle = 0.0f;                   // Rotate：绕选中手柄轴的角度增量（弧度）
    core::Vec3 scale_factors = core::Vec3(1.0f);   // Scale：各手柄轴缩放倍率
};

// 换算手柄世界长度：距离 * factor，限制在 [min_len, max_len]。
float transformGizmoLength(const core::Camera& camera, const core::Vec3& center, float min_len, float max_len,
                           float distance_factor = 0.11f);

// 双轴手柄编号转换为两个单轴下标。
bool gizmoDualAxis(int handle, int* out_a, int* out_b);

// 世界坐标投影到视口窗口像素坐标。
bool projectToGizmoViewport(const core::Camera& camera, const GizmoViewport& viewport, const core::Vec3& world,
                            float* out_x, float* out_y);

// 用户坐标轴（0/1/2 对应 X/Y/Z）对应的操作柄颜色，供变换输入框边框复用。
core::Vec3 transformGizmoAxisColor(int user_axis);

// 绘制变换手柄（移动箭头、旋转环、缩放手柄及双轴交互区域）。
void drawTransformGizmoHandles(core::Rasterizer& rasterizer, const TransformGizmoFrame& frame, TransformMode mode,
                               int hot_handle, core::AxisMode axis_mode);

// 拾取变换手柄；返回 -1 或手柄编号。
int pickTransformGizmoHandle(const core::Camera& camera, const GizmoViewport& viewport,
                             const TransformGizmoFrame& frame, TransformMode mode, core::AxisMode axis_mode,
                             int mouse_x, int mouse_y);

// 开始变换手柄拖动会话。
bool beginTransformGizmoDrag(const core::Camera& camera, const GizmoViewport& viewport,
                             const TransformGizmoFrame& frame, TransformMode mode, int handle, int mouse_x,
                             int mouse_y, TransformGizmoDragState* out_state);

// 更新拖动会话并返回变换增量；snap 为 true 时按主工作台规则吸附（移动取整/旋转 15°/缩放 0.1）。
bool updateTransformGizmoDrag(const core::Camera& camera, const GizmoViewport& viewport,
                              TransformGizmoDragState& state, int mouse_x, int mouse_y, bool snap,
                              TransformGizmoDelta* out_delta);

// 底层几何辅助：鼠标射线与轴直线最接近参数 / 与平面交点 / 绕轴旋转角。
bool gizmoAxisParameter(const core::Camera& camera, const GizmoViewport& viewport, const core::Vec3& center,
                        const core::Vec3& axis, int mouse_x, int mouse_y, float* out_t);
bool gizmoPlaneHit(const core::Camera& camera, const GizmoViewport& viewport, const core::Vec3& center,
                   const core::Vec3& normal, int mouse_x, int mouse_y, core::Vec3* out_hit);
bool gizmoRingAngle(const core::Camera& camera, const GizmoViewport& viewport, const core::Vec3& center,
                    const core::Vec3& normal, const core::Vec3& u, int mouse_x, int mouse_y, float* out_angle);

}  // namespace editor
}  // namespace cec
