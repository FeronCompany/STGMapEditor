#include "ui/Logo.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace cec {
namespace editor {

namespace detail_logo {

void drawThickLine(Ui& ui, float ax, float ay, float bx, float by, int thickness, Rgba color) {
    const int t = std::max(1, thickness);
    const int ix0 = static_cast<int>(std::lround(ax));
    const int iy0 = static_cast<int>(std::lround(ay));
    const int ix1 = static_cast<int>(std::lround(bx));
    const int iy1 = static_cast<int>(std::lround(by));
    for (int oy = 0; oy < t; ++oy) {
        for (int ox = 0; ox < t; ++ox) {
            ui.line(ix0 + ox, iy0 + oy, ix1 + ox, iy1 + oy, color);
        }
    }
}

void fillDiamond(Ui& ui, int cx, int cy, float half, Rgba color) {
    const int h = std::max(1, static_cast<int>(std::lround(half)));
    for (int dy = -h; dy <= h; ++dy) {
        const int w = h - std::abs(dy);
        ui.fill(cx - w, cy + dy, w * 2 + 1, 1, color);
    }
}

}  // namespace detail_logo
using namespace detail_logo;

void drawLogoIcon(Ui& ui, int x, int y, int size) {
    if (size < 8) return;
    const float s = static_cast<float>(size) / 256.0f;

    // 圆角深色渐变底
    const float x0 = 12.0f * s;
    const float x1 = static_cast<float>(size) - 12.0f * s;
    const float radius = 54.0f * s;
    for (int py = 0; py < size; ++py) {
        const float yy = static_cast<float>(py) + 0.5f;
        float inset = 0.0f;
        if (yy < x0 + radius) {
            const float dy = (x0 + radius) - yy;
            inset = radius - std::sqrt(std::max(0.0f, radius * radius - dy * dy));
        } else if (yy > x1 - radius) {
            const float dy = yy - (x1 - radius);
            inset = radius - std::sqrt(std::max(0.0f, radius * radius - dy * dy));
        }
        const int left = static_cast<int>(std::lround(x0 + inset));
        const int right = static_cast<int>(std::lround(x1 - inset));
        if (right <= left) continue;
        const float t = static_cast<float>(py) / static_cast<float>(std::max(1, size - 1));
        const Rgba color = rgba(static_cast<unsigned char>(30 + (9 - 30) * t),
                                static_cast<unsigned char>(48 + (19 - 48) * t),
                                static_cast<unsigned char>(70 + (30 - 70) * t), 255);
        ui.fill(x + left, y + py, right - left, 1, color);
    }

    auto px = [&](float v) { return static_cast<float>(x) + v * s; };
    auto py = [&](float v) { return static_cast<float>(y) + v * s; };

    // 选中角标
    const Rgba bracket = rgba(231, 247, 255, 245);
    const int thick = std::max(1, static_cast<int>(std::lround(8.0f * s)));
    const float arm = 34.0f;
    const float inset = 30.0f;
    const float corners[4][2] = {{inset, inset}, {256.0f - inset, inset}, {inset, 256.0f - inset}, {256.0f - inset, 256.0f - inset}};
    for (int i = 0; i < 4; ++i) {
        const float cx = corners[i][0];
        const float cy = corners[i][1];
        const float sx = (i == 0 || i == 2) ? 1.0f : -1.0f;
        const float sy = (i < 2) ? 1.0f : -1.0f;
        drawThickLine(ui, px(cx), py(cy), px(cx + sx * arm), py(cy), thick, bracket);
        drawThickLine(ui, px(cx), py(cy), px(cx), py(cy + sy * arm), thick, bracket);
    }

    // 等高线环
    struct Loop {
        float rx, ry, phase, width;
        Rgba color;
    };
    const Loop loops[4] = {
        {82.0f, 63.0f, 0.4f, 5.6f, rgba(28, 113, 128, 240)},
        {66.0f, 50.0f, 1.7f, 5.4f, rgba(37, 148, 163, 240)},
        {50.0f, 37.0f, 2.9f, 5.0f, rgba(56, 194, 209, 240)},
        {34.0f, 25.0f, 4.1f, 4.6f, rgba(111, 234, 242, 245)},
    };
    const int segments = size >= 44 ? 40 : 28;
    for (const Loop& loop : loops) {
        const int lt = std::max(1, static_cast<int>(std::lround(loop.width * s)));
        for (int i = 0; i < segments; ++i) {
            const float a0 = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
            const float a1 = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(segments);
            auto point = [&](float a, float& ox, float& oy) {
                const float wobble = 1.0f + 0.055f * std::sin(3.0f * a + loop.phase) +
                                     0.032f * std::cos(2.0f * a - loop.phase * 0.7f) +
                                     0.018f * std::sin(5.0f * a + loop.phase * 1.4f);
                ox = px(128.0f + loop.rx * wobble * std::cos(a));
                oy = py(130.0f + loop.ry * wobble * std::sin(a));
            };
            float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
            point(a0, ax, ay);
            point(a1, bx, by);
            drawThickLine(ui, ax, ay, bx, by, lt, loop.color);
        }
    }

    // 中心琥珀菱形
    const float cx = px(128.0f);
    const float cy = py(128.0f);
    fillDiamond(ui, static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)), 27.0f * s,
                rgba(18, 40, 52, 255));
    fillDiamond(ui, static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)), 22.5f * s,
                rgba(255, 183, 74, 255));
    fillDiamond(ui, static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)), 7.5f * s,
                rgba(255, 250, 232, 255));
}

}  // namespace editor
}  // namespace cec
