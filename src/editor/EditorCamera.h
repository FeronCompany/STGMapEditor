#pragma once

#include "render/Camera.h"

namespace cec {
namespace core {
class Terrain;
}
namespace editor {

// 编辑器相机：在通用轨道相机基础上做定制，提供滚轮 3D 推进与动态远裁剪面。
class EditorCamera : public core::OrbitCamera {
public:
    // 远裁剪面随轨道半径放大，保证拉远时焦点区域仍在可视范围内。
    core::Mat4 projection() const override;
    // 返回当前视野内的地形焦点，供近景阴影定位。
    core::Vec3 terrainFocus(const core::Terrain& terrain) const;
    // 沿完整视线方向推进/后退相机（含高度变化），推进量按视距等比缩放，不设下限。
    void advance(float amount);
    // 以相机自身位置为中心旋转视角（旋转时视点位置保持不变，仅调整朝向）。
    void orbitAroundEye(float dx_pixels, float dy_pixels);
};

}  // namespace editor
}  // namespace cec