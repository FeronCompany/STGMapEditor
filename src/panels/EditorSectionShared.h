#pragma once

#include <string>

#include "math/Math.h"
#include "scene/World.h"
#include "ui/Theme.h"
#include "ui/Ui.h"

namespace cec {
namespace editor {

extern const core::Vec3 kObjectPresets[7];
extern const core::Vec3 kSunPresets[4];
extern const core::Vec3 kLightPresets[4];
extern const core::Vec3 kCloudPresets[4];

// 去掉名称首尾空白。
std::string trimName(const std::string& name);
// ASCII 转小写，用于名称去重比较。
std::string lowerAscii(std::string text);
// 绘制基础几何体列表图标。
void drawPrimitiveIcon(Ui& ui, int kind, int x, int y, Rgba color);
// 绘制碰撞体积（空气墙）列表图标：带虚空标记的线框盒。
void drawCollisionVolumeIcon(Ui& ui, int x, int y, Rgba color);
// 绘制相机列表图标：机身、取景器凸起与镜头。
void drawCameraIcon(Ui& ui, int x, int y, Rgba color);
// 绘制光源类型缩略图标（点光源 / 圆锥光源 / 定向光源）。
void drawLightTypeIcon(Ui& ui, core::LightType type, int x, int y, Rgba color);
// 绘制太阳图标（圆盘 + 放射短线）。
void drawSunIcon(Ui& ui, int x, int y, Rgba color);
// 绘制天空图标（云朵轮廓）。
void drawSkyIcon(Ui& ui, int x, int y, Rgba color);

}  // namespace editor
}  // namespace cec
