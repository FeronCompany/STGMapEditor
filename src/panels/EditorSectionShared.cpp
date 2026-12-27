#include "panels/EditorSectionShared.h"

namespace cec {
namespace editor {

const core::Vec3 kObjectPresets[7] = {core::Vec3(0.82f, 0.80f, 0.78f), core::Vec3(0.86f, 0.45f, 0.34f),
                                      core::Vec3(0.42f, 0.62f, 0.86f), core::Vec3(0.48f, 0.74f, 0.46f),
                                      core::Vec3(0.92f, 0.78f, 0.36f), core::Vec3(0.66f, 0.52f, 0.82f),
                                      core::Vec3(0.58f, 0.66f, 0.60f)};
const core::Vec3 kSunPresets[4] = {core::Vec3(1.0f, 0.95f, 0.86f), core::Vec3(1.0f, 1.0f, 1.0f),
                                   core::Vec3(1.0f, 0.62f, 0.34f), core::Vec3(0.62f, 0.72f, 1.0f)};
const core::Vec3 kLightPresets[4] = {core::Vec3(1.0f, 0.74f, 0.42f), core::Vec3(0.48f, 0.72f, 1.0f),
                                     core::Vec3(1.0f, 0.36f, 0.32f), core::Vec3(0.72f, 1.0f, 0.62f)};
const core::Vec3 kCloudPresets[4] = {core::Vec3(1.0f, 0.99f, 0.96f), core::Vec3(1.0f, 0.93f, 0.82f),
                                     core::Vec3(1.0f, 0.74f, 0.60f), core::Vec3(0.66f, 0.74f, 0.90f)};

std::string trimName(const std::string& name) {
    const size_t first = name.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = name.find_last_not_of(" \t\r\n");
    return name.substr(first, last - first + 1);
}

std::string lowerAscii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

void drawPrimitiveIcon(Ui& ui, int kind, int x, int y, Rgba color) {
    switch (static_cast<core::PrimitiveKind>(kind)) {
        case core::PrimitiveKind::Cube:
            ui.stroke(x + 1, y + 5, 11, 10, color);
            ui.line(x + 1, y + 5, x + 5, y + 1, color);
            ui.line(x + 5, y + 1, x + 16, y + 1, color);
            ui.line(x + 16, y + 1, x + 12, y + 5, color);
            ui.line(x + 12, y + 5, x + 12, y + 15, color);
            break;
        case core::PrimitiveKind::Sphere:
            ui.circle(x + 8, y + 8, 6, color, 24);
            ui.line(x + 3, y + 6, x + 13, y + 10, color);
            break;
        case core::PrimitiveKind::Cylinder:
            ui.stroke(x + 3, y + 5, 10, 9, color);
            ui.line(x + 4, y + 3, x + 12, y + 3, color);
            ui.line(x + 4, y + 15, x + 12, y + 15, color);
            ui.line(x + 3, y + 5, x + 5, y + 3, color);
            ui.line(x + 13, y + 5, x + 11, y + 3, color);
            ui.line(x + 3, y + 14, x + 5, y + 15, color);
            ui.line(x + 13, y + 14, x + 11, y + 15, color);
            break;
        case core::PrimitiveKind::Cone:
            ui.line(x + 8, y + 2, x + 2, y + 14, color);
            ui.line(x + 8, y + 2, x + 14, y + 14, color);
            ui.line(x + 2, y + 14, x + 14, y + 14, color);
            break;
        case core::PrimitiveKind::Pyramid:
            ui.line(x + 8, y + 1, x + 1, y + 12, color);
            ui.line(x + 8, y + 1, x + 15, y + 12, color);
            ui.line(x + 1, y + 12, x + 8, y + 16, color);
            ui.line(x + 15, y + 12, x + 8, y + 16, color);
            ui.line(x + 8, y + 1, x + 8, y + 16, color);
            break;
        case core::PrimitiveKind::Torus:
            ui.circle(x + 8, y + 8, 6, color, 24);
            ui.circle(x + 8, y + 8, 2, color, 12);
            break;
        case core::PrimitiveKind::Plane:
            ui.line(x + 1, y + 10, x + 7, y + 5, color);
            ui.line(x + 7, y + 5, x + 15, y + 8, color);
            ui.line(x + 15, y + 8, x + 9, y + 13, color);
            ui.line(x + 9, y + 13, x + 1, y + 10, color);
            ui.line(x + 4, y + 8, x + 12, y + 10, color);
            break;
        default:
            break;
    }
}

void drawCollisionVolumeIcon(Ui& ui, int x, int y, Rgba color) {
    // 虚线感线框盒 + 对角线，表示不可见的碰撞体积。
    ui.stroke(x + 2, y + 3, 12, 11, color);
    ui.line(x + 2, y + 3, x + 6, y + 1, color);
    ui.line(x + 6, y + 1, x + 14, y + 1, color);
    ui.line(x + 14, y + 1, x + 14, y + 12, color);
    ui.line(x + 14, y + 12, x + 10, y + 14, color);
    ui.line(x + 2, y + 14, x + 6, y + 14, color);
    ui.line(x + 4, y + 6, x + 11, y + 9, color);
    ui.line(x + 11, y + 6, x + 4, y + 9, color);
}

void drawCameraIcon(Ui& ui, int x, int y, Rgba color) {
    ui.stroke(x + 2, y + 6, 13, 10, color);
    ui.line(x + 5, y + 6, x + 6, y + 3, color);
    ui.line(x + 6, y + 3, x + 10, y + 3, color);
    ui.line(x + 10, y + 3, x + 11, y + 6, color);
    ui.circle(x + 8, y + 11, 3, color, 18);
    ui.fill(x + 8, y + 11, 1, 1, color);
}

void drawLightTypeIcon(Ui& ui, core::LightType type, int x, int y, Rgba color) {
    switch (type) {
        case core::LightType::Point:
            ui.disk(x + 8, y + 8, 3, color);
            ui.line(x + 8, y + 1, x + 8, y + 4, color);
            ui.line(x + 8, y + 12, x + 8, y + 15, color);
            ui.line(x + 1, y + 8, x + 4, y + 8, color);
            ui.line(x + 12, y + 8, x + 15, y + 8, color);
            ui.line(x + 3, y + 3, x + 5, y + 5, color);
            ui.line(x + 11, y + 11, x + 13, y + 13, color);
            ui.line(x + 13, y + 3, x + 11, y + 5, color);
            ui.line(x + 5, y + 11, x + 3, y + 13, color);
            break;
        case core::LightType::Spot:
            ui.disk(x + 3, y + 8, 2, color);
            ui.line(x + 3, y + 8, x + 15, y + 2, color);
            ui.line(x + 3, y + 8, x + 15, y + 14, color);
            ui.line(x + 15, y + 2, x + 15, y + 14, color);
            break;
        case core::LightType::Directional:
            for (int row = 0; row < 3; ++row) {
                const int yy = y + 3 + row * 5;
                ui.line(x + 2, yy, x + 14, yy, color);
                ui.line(x + 14, yy, x + 10, yy - 3, color);
                ui.line(x + 14, yy, x + 10, yy + 3, color);
            }
            break;
    }
}

void drawSunIcon(Ui& ui, int x, int y, Rgba color) {
    // 中心圆盘 + 8 方向放射短线。
    ui.disk(x + 8, y + 8, 3, color);
    ui.line(x + 8, y + 1, x + 8, y + 3, color);
    ui.line(x + 8, y + 13, x + 8, y + 15, color);
    ui.line(x + 1, y + 8, x + 3, y + 8, color);
    ui.line(x + 13, y + 8, x + 15, y + 8, color);
    ui.line(x + 3, y + 3, x + 5, y + 5, color);
    ui.line(x + 11, y + 11, x + 13, y + 13, color);
    ui.line(x + 13, y + 3, x + 11, y + 5, color);
    ui.line(x + 5, y + 11, x + 3, y + 13, color);
}

void drawSkyIcon(Ui& ui, int x, int y, Rgba color) {
    // 云朵轮廓：三个圆弧叠成云顶，底部一条横线。
    ui.circle(x + 5, y + 10, 4, color, 16);
    ui.circle(x + 10, y + 8, 5, color, 16);
    ui.circle(x + 14, y + 11, 3, color, 16);
    ui.line(x + 3, y + 14, x + 15, y + 14, color);
}

}  // namespace editor
}  // namespace cec
