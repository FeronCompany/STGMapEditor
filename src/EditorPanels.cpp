#include "EditorApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace cec {
namespace editor {

void textf(Ui& ui, int x, int y, Rgba color, int size, const char* fmt, ...);
std::string formatString(const char* fmt, ...);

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

    std::string fps_text = formatString("FPS %.0f", static_cast<double>(fps_));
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
            static_cast<double>(camera_.pitch * core::kRadToDeg), static_cast<double>(last_frame_ms_));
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
}

}  // namespace editor
}  // namespace cec
