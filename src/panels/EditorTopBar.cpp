#include "app/EditorApp.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "app/EditorFormat.h"
#include "ui/Logo.h"

namespace cec {
namespace editor {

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
    ui_.roundedRect(badge_x, badge_y, badge_w, badge_h, 12, theme::palette().panel_border);
    ui_.roundedRect(badge_x + 1, badge_y + 1, badge_w - 2, badge_h - 2, 11, theme::palette().panel_bg_soft);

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

    // 设置按钮（齿轮图标）：点击打开设置面板。
    const int gear_w = 32;
    const int gear_h = 26;
    bx -= gear_w;
    if (ui_.button(2102, bx, 10, gear_w, gear_h, "")) openSettings();
    {
        const int gcx = bx + gear_w / 2;
        const int gcy = 10 + gear_h / 2;
        // 齿轮颜色来自主题（UiStyle::gear），由各 *.theme 配置决定，便于主题扩展。
        const Rgba gear_color = theme::palette().gear;
        const unsigned char gear_r = gear_color.r;
        const unsigned char gear_g = gear_color.g;
        const unsigned char gear_b = gear_color.b;
        // 用解析齿轮形状 + 4x4 超采样逐像素绘制：8 个齿由同一周期函数生成，大小形状完全一致，
        // 逐像素 alpha 混合得到抗锯齿边缘，避免硬边圆盘在小尺寸下的马赛克感。
        const float hole_r = 3.4f;
        const float root_r = 6.0f;
        const float tooth_h = 2.3f;
        const int half = 10;
        const int sub = 4;
        const int sub_total = sub * sub;
        const float inv_sub = 1.0f / static_cast<float>(sub);
        for (int py = -half; py <= half; ++py) {
            for (int px = -half; px <= half; ++px) {
                int inside = 0;
                for (int sy = 0; sy < sub; ++sy) {
                    for (int sx = 0; sx < sub; ++sx) {
                        const float x = static_cast<float>(px) + (static_cast<float>(sx) + 0.5f) * inv_sub;
                        const float y = static_cast<float>(py) + (static_cast<float>(sy) + 0.5f) * inv_sub;
                        const float r = std::sqrt(x * x + y * y);
                        bool in = false;
                        if (r > hole_r) {
                            if (r <= root_r) {
                                in = true;
                            } else {
                                const float angle = std::atan2(y, x);
                                const float rim = root_r + tooth_h * (0.5f + 0.5f * std::cos(8.0f * angle));
                                in = (r <= rim);
                            }
                        }
                        if (in) ++inside;
                    }
                }
                if (inside == 0) continue;
                const unsigned char cover = static_cast<unsigned char>(inside * 255 / sub_total);
                ui_.fill(gcx + px, gcy + py, 1, 1, core::rgba(gear_r, gear_g, gear_b, cover));
            }
        }
    }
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

}  // namespace editor
}  // namespace cec
