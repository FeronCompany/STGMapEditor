#include "EditorApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace cec {
namespace editor {

void textf(Ui& ui, int x, int y, Rgba color, int size, const char* fmt, ...);
std::string formatString(const char* fmt, ...);

// 实心圆：逐行按弦长填充，指示器底盘用，代价与半径成正比。
static void fillDisk(Ui& ui, int cx, int cy, int radius, Rgba color) {
    for (int dy = -radius; dy <= radius; ++dy) {
        int half = static_cast<int>(std::sqrt(static_cast<float>(radius * radius - dy * dy)));
        ui.fill(cx - half, cy + dy, half * 2 + 1, 1, color);
    }
}

// Ui 只有 1px 的 Bresenham 线，这里按小方阵偏移多次绘制拼出粗线。
static void thickLine(Ui& ui, float ax, float ay, float bx, float by, Rgba color, int thickness) {
    const int half = thickness / 2;
    for (int oy = -half; oy <= half; ++oy) {
        for (int ox = -half; ox <= half; ++ox) {
            if (ox * ox + oy * oy > half * half + 1) continue;
            ui.line(static_cast<int>(ax) + ox, static_cast<int>(ay) + oy, static_cast<int>(bx) + ox,
                    static_cast<int>(by) + oy, color);
        }
    }
}

// 指示器画在不透明像素上：按远近把轴色往底盘底色上压，避免半透明叠加出重影。
static Rgba axisShade(const core::Vec3& color, float t) {
    const float bg[3] = {14.0f, 18.0f, 24.0f};
    const float src[3] = {color.x * 255.0f, color.y * 255.0f, color.z * 255.0f};
    unsigned char out[3];
    for (int i = 0; i < 3; ++i) out[i] = static_cast<unsigned char>(core::clampf(bg[i] + (src[i] - bg[i]) * t, 0.0f, 255.0f));
    return rgba(out[0], out[1], out[2], 255);
}

void EditorApp::drawTopBar() {
    const int w = top_bar_.w;
    ui_.fill(0, 0, w, top_bar_.h, rgba(13, 16, 21, 244));
    ui_.fill(0, top_bar_.h - 1, w, 1, theme::kPanelBorder);
    ui_.blockRect(0, 0, w, top_bar_.h);

    const char* title = tr(Str::AppTitle);
    ui_.text(16, 11, title, theme::kText, 19, true);
    int subtitle_x = 16 + ui_.textWidth(title, 19, true) + 14;
    ui_.text(subtitle_x, 18, tr(Str::AppSubtitle), theme::kTextFaint, 12);

    // 工具切换：按钮宽度按当前语言的文案测量，中英文都不会被截断。
    int tx = subtitle_x + ui_.textWidth(tr(Str::AppSubtitle), 12) + 24;
    tx = std::max(tx, 300);
    for (int i = 0; i < 4; ++i) {
        ToolMode mode = static_cast<ToolMode>(i);
        const char* label = toolLabel(mode);
        int bw = std::max(84, ui_.textWidth(label, 14) + 34);
        if (ui_.button(2000 + i, tx, 10, bw, 26, label, tool_ == mode)) {
            tool_ = mode;
        }
        tx += bw + 8;
    }

    // 右侧操作按钮从右往左排：语言下拉框 / 截图 / 读取 / 保存，再往左是 FPS。
    static const char* kLanguageNames[] = {"中文", "English"};
    int bx = w - 16;
    int lang_w = 88;
    bx -= lang_w;
    ui_.dropdown(2110, bx, 10, lang_w, 26, kLanguageNames, 2, &lang_index_);
    bx -= 8;

    const Str right_labels[3] = {Str::ButtonShot, Str::ButtonLoad, Str::ButtonSave};
    for (int i = 0; i < 3; ++i) {
        const char* label = tr(right_labels[i]);
        int bw = std::max(64, ui_.textWidth(label, 12) + 24);
        bx -= bw;
        if (ui_.button(2100 + i, bx, 10, bw, 26, label)) {
            if (i == 0) exportScreenshot("screenshot.png");
            if (i == 1) loadScene("stg_demo_map.stgmap");
            if (i == 2) saveScene("stg_demo_map.stgmap");
        }
        bx -= 8;
    }

    // 上屏帧率受垂直同步限制（等于显示器刷新率），另外列出纯渲染帧率，
    // 这样不会把「vsync 对齐」误看成性能下降。
    const double render_fps = (render_ms_ > 0.01f) ? 1000.0 / static_cast<double>(render_ms_) : 0.0;
    std::string fps_text = formatString(tr(Str::TopFps), static_cast<double>(fps_), render_fps);
    int fps_w = ui_.textWidth(fps_text.c_str(), 12);
    ui_.text(bx - fps_w - 10, 18, fps_text.c_str(), theme::kTextFaint, 12);
}

void EditorApp::drawLeftPanel() {
    ui_.panel(left_panel_.x, left_panel_.y, left_panel_.w, left_panel_.h);
    int cx = left_panel_.x + 14;
    int cw = left_panel_.w - 28;
    int cy = left_panel_.y + 12;

    ui_.header(cx, cy, cw, tr(Str::HeaderTools));
    cy += 18;

    const int half = cw / 2 - 4;
    for (int i = 0; i < 4; ++i) {
        ToolMode mode = static_cast<ToolMode>(i);
        int bx = cx + (i % 2) * (half + 8);
        int by = cy + (i / 2) * 30;
        if (ui_.button(3000 + i, bx, by, half, 25, toolLabel(mode), tool_ == mode)) tool_ = mode;
    }
    cy += 68;

    ui_.fill(cx, cy, cw, 1, theme::kPanelBorder);
    cy += 10;

    int id = 100;
    switch (tool_) {
        case ToolMode::Terrain: drawTerrainSection(id); break;
        case ToolMode::Region: drawRegionSection(id); break;
        case ToolMode::Object: drawObjectSection(id); break;
        case ToolMode::Light: drawLightSection(id); break;
    }
}

void EditorApp::drawRightPanel() {
    ui_.panel(right_panel_.x, right_panel_.y, right_panel_.w, right_panel_.h);
    int cx = right_panel_.x + 14;
    int cw = right_panel_.w - 28;
    int cy = right_panel_.y + 12;

    ui_.header(cx, cy, cw, tr(Str::HeaderScene));
    cy += 20;

    const core::Terrain& terrain = world_.terrain();
    const auto& regions = world_.regions().regions();
    const auto& lights = world_.pointLights();

    ui_.text(cx, cy, trf(Str::SceneGrid, terrain.cellsX(), terrain.cellsZ(),
                         static_cast<double>(terrain.cellSize())).c_str(), theme::kText, 12);
    cy += 18;
    ui_.text(cx, cy,
             trf(Str::SceneVerts, terrain.vertsX() * terrain.vertsZ(), static_cast<double>(terrain.sizeX()),
                 static_cast<double>(terrain.sizeZ())).c_str(), theme::kText, 12);
    cy += 18;
    ui_.text(cx, cy,
             trf(Str::SceneCounts, static_cast<int>(world_.objects().size()), static_cast<int>(regions.size()) - 1,
                 static_cast<int>(lights.size())).c_str(), theme::kText, 12);
    cy += 24;

    ui_.fill(cx, cy, cw, 1, theme::kPanelBorder);
    cy += 12;

    ui_.header(cx, cy, cw, tr(Str::HeaderRegions));
    cy += 20;

    for (size_t i = 1; i < regions.size(); ++i) {
        if (cy > right_panel_.y + right_panel_.h - 150) break;
        const core::RegionInfo& info = regions[i];
        ui_.fill(cx, cy + 2, 14, 14, toRgba(info.color));
        ui_.stroke(cx, cy + 2, 14, 14, rgba(10, 12, 16, 200));
        ui_.text(cx + 22, cy, info.name.c_str(), info.visible ? theme::kText : theme::kTextFaint, 12);
        float area = world_.regions().areaOf(terrain, info.id);
        std::string area_text = formatString("%.0f m²", static_cast<double>(area));
        int area_w = ui_.textWidth(area_text.c_str(), 12);
        ui_.text(cx + cw - area_w, cy, area_text.c_str(), theme::kTextDim, 12);
        cy += 20;
    }

    int help_y = right_panel_.y + right_panel_.h - 132;
    ui_.fill(cx, help_y - 12, cw, 1, theme::kPanelBorder);
    ui_.header(cx, help_y, cw, tr(Str::HeaderTips));
    help_y += 20;
    const Str tips[] = {Str::TipOrbit, Str::TipPan, Str::TipZoom, Str::TipTool,
                        Str::TipBrush, Str::TipSave, Str::TipDelete};
    for (Str tip : tips) {
        ui_.text(cx, help_y, tr(tip), theme::kTextDim, 12);
        help_y += 16;
    }
}

void EditorApp::drawBottomBar() {
    const int y = bottom_bar_.y;
    ui_.fill(0, y, bottom_bar_.w, bottom_bar_.h, rgba(13, 16, 21, 244));
    ui_.fill(0, y, bottom_bar_.w, 1, theme::kPanelBorder);
    ui_.blockRect(0, y, bottom_bar_.w, bottom_bar_.h);

    ui_.text(16, y + 8, status_.c_str(), theme::kText, 12);

    std::string camera_text =
        trf(Str::BottomCamera, static_cast<double>(camera_.target.x), static_cast<double>(camera_.target.y),
            static_cast<double>(camera_.target.z), static_cast<double>(camera_.distance),
            static_cast<double>(camera_.pitch * core::kRadToDeg), static_cast<double>(region_band_width_),
            static_cast<double>(last_frame_ms_));
    int text_w = ui_.textWidth(camera_text.c_str(), 12);
    ui_.text(bottom_bar_.w - text_w - 16, y + 8, camera_text.c_str(), theme::kTextDim, 12);
}

void EditorApp::drawCanvasOverlays() {
    // Tool badge in the canvas corner.
    Str hint_id = Str::HintTerrain;
    switch (tool_) {
        case ToolMode::Terrain: hint_id = Str::HintTerrain; break;
        case ToolMode::Region: hint_id = Str::HintRegion; break;
        case ToolMode::Object: hint_id = place_enabled_ ? Str::HintObject : Str::HintObjectIdle; break;
        case ToolMode::Light: hint_id = Str::HintLight; break;
    }
    const char* hint = tr(hint_id);
    int tw = ui_.textWidth(hint, 12);
    ui_.fill(canvas_.x + 12, canvas_.y + 12, tw + 20, 24, rgba(10, 13, 18, 170));
    ui_.text(canvas_.x + 22, canvas_.y + 18, hint, rgba(216, 226, 240, 235), 12);

    if (hover_valid_) {
        ui_.text(canvas_.x + 12, canvas_.y + canvas_.h - 26,
                 trf(Str::CursorPos, static_cast<double>(hover_point_.x), static_cast<double>(hover_point_.y),
                     static_cast<double>(hover_point_.z)).c_str(),
                 rgba(226, 234, 246, 220), 12);
    }

    if (!show_regions_) {
        const char* hidden = tr(Str::RegionsHidden);
        ui_.text(canvas_.x + canvas_.w - ui_.textWidth(hidden, 12) - 16, canvas_.y + 18, hidden, theme::kWarning, 12);
    }

    drawAxisIndicator();
}

void EditorApp::drawAxisIndicator() {
    if (canvas_.w < 220 || canvas_.h < 220) return;

    const int center_x = canvas_.x + 60;
    const int center_y = canvas_.y + canvas_.h - 104;
    const int disk_radius = 48;
    const float axis_len = 26.0f;
    const float label_offset = 34.0f;

    fillDisk(ui_, center_x, center_y, disk_radius, rgba(14, 18, 24, 190));
    ui_.circle(center_x, center_y, disk_radius, rgba(74, 86, 104, 170), 64);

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

        thickLine(ui_, static_cast<float>(center_x), static_cast<float>(center_y), tip_x[i], tip_y[i], color, 2);
        fillDisk(ui_, static_cast<int>(std::lround(tip_x[i])), static_cast<int>(std::lround(tip_y[i])), 3, color);

        const int label_x = center_x + static_cast<int>(dir_x * label_offset);
        const int label_y = center_y + static_cast<int>(dir_y * label_offset);
        const int text_w = ui_.textWidth(axis_names[i], 12, true);
        ui_.text(label_x - text_w / 2, label_y - 8, axis_names[i], color, 12, true);
    }
}

}  // namespace editor
}  // namespace cec
