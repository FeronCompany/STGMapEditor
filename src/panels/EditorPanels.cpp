#include "app/EditorApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "ui/Logo.h"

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

static void fillRoundedRect(Ui& ui, int x, int y, int w, int h, int radius, Rgba color) {
    if (w <= 0 || h <= 0) return;
    radius = std::min(radius, std::min(w, h) / 2);
    for (int row = 0; row < h; ++row) {
        float inset = 0.0f;
        if (row < radius) {
            const float dy = static_cast<float>(radius - row) - 0.5f;
            inset = static_cast<float>(radius) - std::sqrt(std::max(0.0f, static_cast<float>(radius * radius) - dy * dy));
        } else if (row >= h - radius) {
            const float dy = static_cast<float>(row - (h - radius)) + 0.5f;
            inset = static_cast<float>(radius) - std::sqrt(std::max(0.0f, static_cast<float>(radius * radius) - dy * dy));
        }
        const int left = static_cast<int>(std::lround(inset));
        ui.fill(x + left, y + row, w - left * 2, 1, color);
    }
}

// 折叠/展开按钮：高亮按钮底 + 实心三角箭头，point_left 为 true 时箭头朝左。
static bool chevronButton(Ui& ui, int id, int x, int y, int w, int h, bool point_left) {
    const bool clicked = ui.button(id, x, y, w, h, "", true);
    const int mx = x + w / 2;
    const int my = y + h / 2;
    const int dir = point_left ? -1 : 1;
    const Rgba color = theme::palette().text_on_active;
    const int half_h = 6;
    const int len = 9;
    const int base_x = mx - dir * (len / 2);
    for (int dy = -half_h; dy <= half_h; ++dy) {
        const float t = 1.0f - static_cast<float>(std::abs(dy)) / static_cast<float>(half_h + 1);
        const int reach = static_cast<int>(std::lround(t * static_cast<float>(len)));
        const int x0 = std::min(base_x, base_x + dir * reach);
        ui.fill(x0, my + dy, std::abs(reach) + 1, 1, color);
    }
    return clicked;
}

// 指示器画在不透明像素上：按远近把轴色往底盘底色上压，避免半透明叠加出重影。
static Rgba axisShade(const core::Vec3& color, float t) {
    const Rgba base = theme::palette().axis_bg;
    const float bg[3] = {static_cast<float>(base.r), static_cast<float>(base.g), static_cast<float>(base.b)};
    const float src[3] = {color.x * 255.0f, color.y * 255.0f, color.z * 255.0f};
    unsigned char out[3];
    for (int i = 0; i < 3; ++i) out[i] = static_cast<unsigned char>(core::clampf(bg[i] + (src[i] - bg[i]) * t, 0.0f, 255.0f));
    return rgba(out[0], out[1], out[2], 255);
}

void EditorApp::drawTopBar() {
    const int w = top_bar_.w;
    ui_.fill(0, 0, w, top_bar_.h, theme::palette().bar_bg);
    ui_.fill(0, top_bar_.h - 1, w, 1, theme::palette().panel_border);
    ui_.blockRect(0, 0, w, top_bar_.h);

    const char* title = tr(Str::AppTitle);
    const int title_x = 56;
    const int title_w = ui_.textWidth(title, 19, true);
    const int badge_x = 8;
    const int badge_y = 4;
    const int badge_h = 38;
    const int badge_right = title_x + title_w + 14;
    const int badge_w = badge_right - badge_x;
    fillRoundedRect(ui_, badge_x, badge_y, badge_w, badge_h, 12, theme::palette().panel_border);
    fillRoundedRect(ui_, badge_x + 1, badge_y + 1, badge_w - 2, badge_h - 2, 11, theme::palette().panel_bg_soft);

    drawLogoIcon(ui_, 16, 8, 30);
    ui_.text(title_x, 11, title, theme::palette().text, 19, true);

    // 项目/地图文案区，右侧依次是“文件”“窗口”下拉菜单。
    const int subtitle_x = badge_right + 14;
    std::string subtitle = tr(Str::AppSubtitle);
    if (!project_.maps().empty()) {
        const int active = std::max(0, std::min(project_.activeMap(), static_cast<int>(project_.maps().size()) - 1));
        subtitle = project_.name() + " / " + project_.maps()[static_cast<size_t>(active)].name;
    }
    const int subtitle_max_w = 360;
    const int subtitle_w = std::min(ui_.textWidth(subtitle.c_str(), 12, false), subtitle_max_w);
    ui_.text(subtitle_x, 18, subtitle.c_str(), theme::palette().text_faint, 12, false, subtitle_max_w);

    const int file_menu_w = std::max(52, ui_.textWidth(tr(Str::MenuFile), 12) + 26);
    const int file_menu_x = subtitle_x + subtitle_w + 14;
    file_menu_items_[0] = tr(Str::MenuNewProject);
    file_menu_items_[1] = tr(Str::ButtonLoad);
    file_menu_items_[2] = tr(Str::ButtonSave);
    file_menu_items_[3] = tr(Str::MenuSaveAs);
    const int file_pick = ui_.menu(2119, file_menu_x, 10, file_menu_w, 26, tr(Str::MenuFile), file_menu_items_, nullptr,
                                   4);
    if (file_pick == 0) newProject();
    else if (file_pick == 1) loadProjectWithDialog();
    else if (file_pick == 2) saveProject();
    else if (file_pick == 3) saveProjectWithDialog();

    // 顶部“窗口”下拉菜单：勾选状态对应左侧 docker 中已打开的页签，点击条目添加并激活页签。
    window_menu_items_[0] = tr(Str::ToolObject);
    window_menu_items_[1] = tr(Str::ToolTerrain);
    window_menu_items_[2] = tr(Str::ToolRegion);
    window_menu_checked_[0] = dock_open_[static_cast<int>(ToolMode::Object)];
    window_menu_checked_[1] = dock_open_[static_cast<int>(ToolMode::Terrain)];
    window_menu_checked_[2] = dock_open_[static_cast<int>(ToolMode::Region)];
    const int menu_w = std::max(52, ui_.textWidth(tr(Str::MenuWindow), 12) + 26);
    const int menu_x = file_menu_x + file_menu_w + 6;
    const int menu_pick = ui_.menu(2120, menu_x, 10, menu_w, 26, tr(Str::MenuWindow), window_menu_items_,
                                   window_menu_checked_, 3);
    if (menu_pick == 0) openDockPanel(ToolMode::Object);
    else if (menu_pick == 1) openDockPanel(ToolMode::Terrain);
    else if (menu_pick == 2) openDockPanel(ToolMode::Region);

    // 右侧操作按钮从右往左排：语言下拉框 / 主题下拉框 / 截图 / 关于，再往左是 FPS。
    const int lang_count = languageCount();
    if (static_cast<int>(lang_items_.size()) != lang_count) {
        lang_items_.clear();
        lang_items_.reserve(static_cast<size_t>(std::max(0, lang_count)));
        for (int i = 0; i < lang_count; ++i) lang_items_.push_back(languageName(i));
    }
    int bx = w - 16;
    int lang_w = 88;
    for (const char* label : lang_items_) {
        lang_w = std::max(lang_w, ui_.textWidth(label, 12) + 32);
    }
    if (lang_index_ < 0 || lang_index_ >= lang_count) lang_index_ = currentLanguageIndex();
    bx -= lang_w;
    ui_.dropdown(2110, bx, 10, lang_w, 26, lang_items_.data(), lang_count, &lang_index_);
    bx -= 8;

    theme_items_.resize(static_cast<size_t>(theme::count()));
    for (int i = 0; i < theme::count(); ++i) theme_items_[static_cast<size_t>(i)] = theme::name(i);
    int theme_w = 88;
    bx -= theme_w;
    ui_.dropdown(2111, bx, 10, theme_w, 26, theme_items_.data(), static_cast<int>(theme_items_.size()),
                 &theme_index_);
    bx -= 8;

    const Str right_labels[2] = {Str::ButtonShot, Str::ButtonAbout};
    for (int i = 0; i < 2; ++i) {
        const char* label = tr(right_labels[i]);
        int bw = std::max(64, ui_.textWidth(label, 12) + 24);
        bx -= bw;
        if (ui_.button(2100 + i, bx, 10, bw, 26, label)) {
            if (i == 0) exportScreenshot("screenshot.png");
            if (i == 1) openAboutDialog();
        }
        bx -= 8;
    }

    // 上屏帧率受垂直同步限制（等于显示器刷新率），另外列出纯渲染帧率，
    // 这样不会把「vsync 对齐」误看成性能下降。
    const double render_fps = (render_ms_ > 0.01f) ? 1000.0 / static_cast<double>(render_ms_) : 0.0;
    std::string fps_text = formatString(tr(Str::TopFps), static_cast<double>(fps_), render_fps);
    int fps_w = ui_.textWidth(fps_text.c_str(), 12);
    ui_.text(bx - fps_w - 10, 18, fps_text.c_str(), theme::palette().text_faint, 12);
}

void EditorApp::drawLeftPanel() {
    ui_.panel(left_panel_.x, left_panel_.y, left_panel_.w, left_panel_.h);
    // 右边缘拖拽手柄：悬停/拖动时高亮，提示可横向调整面板宽度。
    const bool grip_hot = resizing_left_panel_ || left_panel_resize_hover_;
    const int grip_x = left_panel_.x + left_panel_.w - 4;
    const int grip_y = left_panel_.y + left_panel_.h / 2 - 28;
    ui_.fill(grip_x, grip_y, 3, 56, grip_hot ? theme::palette().accent : theme::palette().accent_soft);
    const int cx = left_panel_.x + 14;
    const int cw = left_panel_.w - 28;
    const int tab_h = 26;
    const int gap = 4;
    const int row_y = left_panel_.y + 8;

    int open_count = 0;
    for (int i = 0; i < 3; ++i) {
        if (dock_open_[i]) ++open_count;
    }
    if (open_count == 0) {
        docker_content_y_ = left_panel_.y + 16;
        ui_.text(cx, docker_content_y_, tr(Str::DockEmptyHint), theme::palette().text_dim, 12, false, cw);
        return;
    }

    // 左侧 docker 页签：物体 / 地形 / 行政区，均分整行宽度，可点击切换、点 × 关闭。
    const ToolMode tab_order[3] = {ToolMode::Object, ToolMode::Terrain, ToolMode::Region};
    const int tab_w = std::max(48, (cw - gap * (open_count - 1)) / open_count);
    int x = cx;
    for (int i = 0; i < 3; ++i) {
        const ToolMode mode = tab_order[i];
        const int index = static_cast<int>(mode);
        if (!dock_open_[index]) continue;
        bool closed = false;
        const bool clicked =
            ui_.dockTab(3100 + i, x, row_y, tab_w, tab_h, toolLabel(mode), tool_ == mode, &closed);
        if (closed) {
            closeDockPanel(mode);
        } else if (clicked) {
            tool_ = mode;
        }
        x += tab_w + gap;
    }

    bool any_open = false;
    for (int i = 0; i < 3; ++i) {
        if (dock_open_[i]) any_open = true;
    }
    if (!any_open) {
        docker_content_y_ = left_panel_.y + 16;
        ui_.text(cx, docker_content_y_, tr(Str::DockEmptyHint), theme::palette().text_dim, 12, false, cw);
        return;
    }
    normalizeDockPanels();

    docker_content_y_ = row_y + tab_h + 12;
    ui_.fill(cx, docker_content_y_ - 7, cw, 1, theme::palette().panel_border);

    int id = 100;
    switch (tool_) {
        case ToolMode::Terrain: drawTerrainSection(id); break;
        case ToolMode::Region: drawRegionSection(id); break;
        case ToolMode::Object: drawObjectSection(id); break;
    }
}

void EditorApp::drawRightPanel() {
    ui_.panel(right_panel_.x, right_panel_.y, right_panel_.w, right_panel_.h);
    if (right_panel_collapsed_) {
        // 折叠后只保留右侧窄条与展开标志，点击即可重新展开。
        const int bw = right_panel_.w - 6;
        if (chevronButton(ui_, 5901, right_panel_.x + 3, right_panel_.y + 8, bw, 22, true)) {
            right_panel_collapsed_ = false;
        }
        return;
    }
    // 右上角折叠按钮。
    if (chevronButton(ui_, 5900, right_panel_.x + right_panel_.w - 14 - 26, right_panel_.y + 8, 26, 22, false)) {
        right_panel_collapsed_ = true;
        return;
    }
    int cx = right_panel_.x + 14;
    int cw = right_panel_.w - 28;
    int cy = right_panel_.y + 12;
    int id = 400;

    if (map_selector_index_ != project_.activeMap() && map_selector_index_ >= 0 &&
        map_selector_index_ < static_cast<int>(project_.maps().size())) {
        switchMap(map_selector_index_);
    }
    const int map_count = static_cast<int>(project_.maps().size());
    ui_.header(cx, cy, cw - 30, trf(Str::HeaderProjectMaps, map_count).c_str());
    cy += 18;
    ui_.dropdown(5000, cx, cy, cw, 24, map_label_ptrs_.data(), map_count, &map_selector_index_);
    cy += 30;
    const int map_btn_w = cw / 2 - 4;
    if (ui_.button(id++, cx, cy, map_btn_w, 22, tr(Str::ButtonNewMap))) createNewMap();
    if (ui_.button(id++, cx + map_btn_w + 8, cy, map_btn_w, 22, tr(Str::ButtonDeleteMap))) {
        requestDeleteMap();
    }
    cy += 28;
    if (!project_.maps().empty()) {
        const int active =
            std::max(0, std::min(project_.activeMap(), static_cast<int>(project_.maps().size()) - 1));
        ui_.header(cx, cy, cw, tr(Str::HeaderMapName));
        cy += 16;
        std::string map_name = project_.maps()[static_cast<size_t>(active)].name;
        if (ui_.textField(id++, cx, cy, cw, 20, &map_name)) renameActiveMap(map_name);
        cy += 26;
    }
    ui_.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    const int help_y = right_panel_.y + right_panel_.h - 132;
    const int content_bottom = help_y - 12;
    const core::Terrain& terrain = world_.terrain();
    const auto& regions = world_.regions().regions();
    const auto& lights = world_.pointLights();

    if (ui_.collapseHeader(id++, cx, cy, cw, tr(Str::HeaderScene), scene_overview_expanded_)) {
        scene_overview_expanded_ = !scene_overview_expanded_;
    }
    cy += 20;

    if (scene_overview_expanded_) {
        ui_.text(cx, cy, trf(Str::SceneGrid, terrain.cellsX(), terrain.cellsZ(),
                             static_cast<double>(terrain.cellSize())).c_str(), theme::palette().text, 12);
        cy += 18;
        ui_.text(cx, cy,
                 trf(Str::SceneVerts, terrain.vertsX() * terrain.vertsZ(), static_cast<double>(terrain.sizeX()),
                     static_cast<double>(terrain.sizeZ())).c_str(), theme::palette().text, 12);
        cy += 18;
        ui_.text(cx, cy,
                 trf(Str::SceneCounts, static_cast<int>(world_.objects().size()), static_cast<int>(regions.size()) - 1,
                     static_cast<int>(lights.size())).c_str(), theme::palette().text, 12);
        cy += 22;

        const auto& objects = world_.objects();
        const int entity_count = static_cast<int>(objects.size() + lights.size());
        ui_.header(cx, cy, cw, trf(Str::HeaderObjectList, entity_count).c_str());
        cy += 18;
        const int object_limit = content_bottom - 96;
        int shown = 0;
        for (const core::SceneObject& obj : objects) {
            if (cy + 20 > object_limit) break;
            const std::string name = obj.name.empty() ? primitiveLabel(static_cast<int>(obj.kind)) : obj.name;
            std::string label = formatString("#%d  %s", obj.id, name.c_str());
            const bool selected = (obj.id == selected_object_id_);
            if (ui_.listRow(id++, cx, cy, cw, 20, label.c_str(), selected)) {
                selected_object_id_ = obj.id;
                selected_light_ = -1;
                openDockPanel(ToolMode::Object);
                object_category_ = ObjectCategory::Basic;
                setStatus(trf(Str::StatusObjectSelected, obj.id));
            }
            ui_.fill(cx + 12, cy + 5, 10, 10, toRgba(obj.color));
            ui_.stroke(cx + 12, cy + 5, 10, 10, theme::palette().marker_stroke);
            cy += 22;
            ++shown;
        }
        for (size_t i = 0; i < lights.size(); ++i) {
            if (cy + 20 > object_limit) break;
            const core::PointLight& light = lights[i];
            const std::string name = light.name.empty() ? formatString("Light %d", static_cast<int>(i) + 1) : light.name;
            std::string label = formatString("L%d  %s", static_cast<int>(i) + 1, name.c_str());
            const bool selected = (selected_object_id_ == 0 && selected_light_ == static_cast<int>(i));
            if (ui_.listRow(id++, cx, cy, cw, 20, label.c_str(), selected)) {
                selected_light_ = static_cast<int>(i);
                selected_object_id_ = 0;
                openDockPanel(ToolMode::Object);
                object_category_ = ObjectCategory::Light;
                if (transform_mode_ == TransformMode::Scale) transform_mode_ = TransformMode::Move;
                setStatus(trf(Str::StatusLightSelected, selected_light_ + 1));
            }
            fillDisk(ui_, cx + 17, cy + 10, 3, toRgba(light.color));
            ui_.circle(cx + 17, cy + 10, 5, theme::palette().light_marker_ring, 16);
            cy += 22;
            ++shown;
        }
        if (shown < entity_count) {
            ui_.text(cx, cy, trf(Str::MoreObjects, entity_count - shown).c_str(), theme::palette().text_faint, 12);
            cy += 18;
        }
        cy += 4;
        ui_.fill(cx, cy, cw, 1, theme::palette().panel_border);
        cy += 12;
    }

    ui_.header(cx, cy, cw, tr(Str::HeaderRegions));
    cy += 20;

    for (size_t i = 1; i < regions.size(); ++i) {
        if (cy + 20 > content_bottom) break;
        const core::RegionInfo& info = regions[i];
        ui_.fill(cx, cy + 2, 14, 14, toRgba(info.color));
        ui_.stroke(cx, cy + 2, 14, 14, theme::palette().marker_stroke);
        ui_.text(cx + 22, cy, info.name.c_str(), info.visible ? theme::palette().text : theme::palette().text_faint, 12);
        float area = world_.regions().areaOf(terrain, info.id);
        std::string area_text = formatString("%.0f m²", static_cast<double>(area));
        int area_w = ui_.textWidth(area_text.c_str(), 12);
        ui_.text(cx + cw - area_w, cy, area_text.c_str(), theme::palette().text_dim, 12);
        cy += 20;
    }

    ui_.fill(cx, help_y - 12, cw, 1, theme::palette().panel_border);
    ui_.header(cx, help_y, cw, tr(Str::HeaderTips));
    int ty = help_y + 20;
    const Str tips[] = {Str::TipOrbit, Str::TipPan, Str::TipZoom, Str::TipTool,
                        Str::TipBrush, Str::TipSave, Str::TipDelete};
    for (Str tip : tips) {
        ui_.text(cx, ty, tr(tip), theme::palette().text_dim, 12);
        ty += 16;
    }
}

void EditorApp::drawBottomBar() {
    const int y = bottom_bar_.y;
    ui_.fill(0, y, bottom_bar_.w, bottom_bar_.h, theme::palette().bar_bg);
    ui_.fill(0, y, bottom_bar_.w, 1, theme::palette().panel_border);
    ui_.blockRect(0, y, bottom_bar_.w, bottom_bar_.h);

    ui_.text(16, y + 8, status_.c_str(), theme::palette().text, 12);

    std::string camera_text =
        trf(Str::BottomCamera, static_cast<double>(camera_.target.x), static_cast<double>(camera_.target.y),
            static_cast<double>(camera_.target.z), static_cast<double>(camera_.distance),
            static_cast<double>(camera_.pitch * core::kRadToDeg), static_cast<double>(region_band_width_),
            static_cast<double>(last_frame_ms_));
    int text_w = ui_.textWidth(camera_text.c_str(), 12);
    ui_.text(bottom_bar_.w - text_w - 16, y + 8, camera_text.c_str(), theme::palette().text_dim, 12);
}

void EditorApp::drawCanvasOverlays() {
    // Tool badge in the canvas corner.
    Str hint_id = Str::HintTerrain;
    switch (tool_) {
        case ToolMode::Terrain: hint_id = Str::HintTerrain; break;
        case ToolMode::Region: hint_id = Str::HintRegion; break;
        case ToolMode::Object:
            hint_id = place_enabled_ ? (object_category_ == ObjectCategory::Light ? Str::HintPlaceLight : Str::HintObject)
                                     : Str::HintObjectIdle;
            break;
    }
    const char* hint = tr(hint_id);
    int tw = ui_.textWidth(hint, 12);
    ui_.fill(canvas_.x + 12, canvas_.y + 12, tw + 20, 24, theme::palette().canvas_badge_bg);
    ui_.text(canvas_.x + 22, canvas_.y + 18, hint, theme::palette().canvas_badge_text, 12);

    if (hover_valid_) {
        ui_.text(canvas_.x + 12, canvas_.y + canvas_.h - 26,
                 trf(Str::CursorPos, static_cast<double>(hover_point_.x), static_cast<double>(hover_point_.y),
                     static_cast<double>(hover_point_.z)).c_str(),
                 theme::palette().canvas_text, 12);
    }

    if (!show_regions_) {
        const char* hidden = tr(Str::RegionsHidden);
        ui_.text(canvas_.x + canvas_.w - ui_.textWidth(hidden, 12) - 16, canvas_.y + 18, hidden, theme::palette().warning, 12);
    }

    // 选中点光源时，在范围球右侧显示可拖动的白色手柄（调整辐射半径）。
    if (tool_ == ToolMode::Object && show_light_gizmos_) {
        float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
        if (lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) {
            const int sx = canvas_.x + static_cast<int>(hx + 0.5f);
            const int sy = canvas_.y + static_cast<int>(hy + 0.5f);
            const core::MouseState& m = input_.mouse;
            const float dx = static_cast<float>(m.x - sx);
            const float dy = static_cast<float>(m.y - sy);
            const bool hot = (dx * dx + dy * dy <= 12.0f * 12.0f) || dragging_light_radius_;
            ui_.fill(sx - 6, sy - 6, 12, 12, theme::palette().light_handle_bg);
            ui_.stroke(sx - 6, sy - 6, 12, 12, hot ? theme::palette().accent : theme::palette().light_handle_ring);
            ui_.fill(sx - 2, sy - 2, 4, 4, theme::palette().light_handle_fill);
        }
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

    fillDisk(ui_, center_x, center_y, disk_radius, theme::palette().axis_bg);
    ui_.circle(center_x, center_y, disk_radius, theme::palette().axis_ring, 64);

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
