#include "panels/TopBarPanel.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

#include "app/EditorApp.h"
#include "app/EditorFormat.h"
#include "ui/Logo.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

TopBarPanel::TopBarPanel(EditorApp* app) : app_(app) {
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 19, true)));
    subtitle_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));

    file_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    file_menu_->setOnSelect([this](int index) {
        if (index == 0) app_->newProject();
        else if (index == 1) app_->loadProjectWithDialog();
        else if (index == 2) app_->saveProject();
        else if (index == 3) app_->saveProjectWithDialog();
    });
    edit_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    edit_menu_->setOnSelect([this](int index) {
        if (index == 0) app_->undo();
        else if (index == 1) app_->redo();
    });
    window_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    window_menu_->setOnSelect([this](int index) {
        if (index == 0) app_->openDockPanel(ToolMode::Object);
        else if (index == 1) app_->openDockPanel(ToolMode::Terrain);
        else if (index == 2) app_->openDockPanel(ToolMode::Region);
        else if (index == 3) app_->openParamPanel();
        else if (index == 4) app_->openMaterialBrowser();
    });
    package_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    package_menu_->setOnSelect([this](int index) {
        if (index == 0) app_->packageProject();
        else if (index == 1) app_->reloadProjectResources();
    });

    lang_dropdown_ =
        static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&app_->lang_index_)));
    theme_dropdown_ =
        static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&app_->theme_index_)));

    gear_btn_ = static_cast<core::UiIconButton*>(addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int gcx, int gcy, int /*gw*/, int /*gh*/) {
            const Rgba gear_color = theme::palette().gear;
            const unsigned char gear_r = gear_color.r;
            const unsigned char gear_g = gear_color.g;
            const unsigned char gear_b = gear_color.b;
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
                    ui.fill(gcx + px, gcy + py, 1, 1, core::rgba(gear_r, gear_g, gear_b, cover));
                }
            }
        })));
    gear_btn_->setOnClick([this]() { app_->openSettings(); });

    shot_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    shot_btn_->setOnClick([this]() { app_->pending_screenshot_ = "screenshot.png"; });
    about_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    about_btn_->setOnClick([this]() { app_->openAboutDialog(); });

    fps_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
}

void TopBarPanel::drawSelf(core::Ui& ui) {
    const int w = app_->top_bar_.w;
    ui.fill(0, 0, w, app_->top_bar_.h, theme::palette().bar_bg);
    ui.fill(0, app_->top_bar_.h - 1, w, 1, theme::palette().panel_border);
    ui.blockRect(0, 0, w, app_->top_bar_.h);

    const char* title = tr(Str::AppTitle);
    const int title_x = 56;
    const int title_w = ui.textWidth(title, 19, true);
    const int badge_x = 8;
    const int badge_y = 4;
    const int badge_h = 38;
    const int badge_right = title_x + title_w + 14;
    const int badge_w = badge_right - badge_x;
    ui.roundedRect(badge_x, badge_y, badge_w, badge_h, 12, theme::palette().panel_border);
    ui.roundedRect(badge_x + 1, badge_y + 1, badge_w - 2, badge_h - 2, 11, theme::palette().panel_bg_soft);
    drawLogoIcon(ui, 16, 8, 30);

    title_label_->setBounds(title_x, 11, badge_w, 0);
    title_label_->setText(title);

    const int subtitle_x = badge_right + 14;
    std::string subtitle = tr(Str::AppSubtitle);
    if (!app_->project_.maps().empty()) {
        const int active = std::max(
            0, std::min(app_->project_.activeMap(), static_cast<int>(app_->project_.maps().size()) - 1));
        subtitle = app_->project_.name() + " / " + app_->project_.maps()[static_cast<size_t>(active)].name;
    }
    const int subtitle_max_w = 360;
    const int subtitle_w = std::min(ui.textWidth(subtitle.c_str(), 12, false), subtitle_max_w);
    subtitle_label_->setBounds(subtitle_x, 18, subtitle_max_w, 0);
    subtitle_label_->setText(subtitle);
    subtitle_label_->setColorOverride(true, theme::palette().text_faint);

    const int file_menu_w = std::max(52, ui.textWidth(tr(Str::MenuFile), 12) + 26);
    const int file_menu_x = subtitle_x + subtitle_w + 14;
    app_->file_menu_items_[0] = tr(Str::MenuNewProject);
    app_->file_menu_items_[1] = tr(Str::ButtonLoad);
    app_->file_menu_items_[2] = tr(Str::ButtonSave);
    app_->file_menu_items_[3] = tr(Str::MenuSaveAs);
    file_menu_->setBounds(file_menu_x, 10, file_menu_w, 26);
    file_menu_->setLabel(tr(Str::MenuFile));
    file_menu_->setItems(app_->file_menu_items_, nullptr, 4);

    app_->edit_menu_items_[0] = tr(Str::MenuUndo);
    app_->edit_menu_items_[1] = tr(Str::MenuRedo);
    const int edit_menu_w = std::max(52, ui.textWidth(tr(Str::MenuEdit), 12) + 26);
    const int edit_menu_x = file_menu_x + file_menu_w + 6;
    edit_menu_->setBounds(edit_menu_x, 10, edit_menu_w, 26);
    edit_menu_->setLabel(tr(Str::MenuEdit));
    edit_menu_->setItems(app_->edit_menu_items_, nullptr, 2);

    app_->window_menu_items_[0] = tr(Str::ToolObject);
    app_->window_menu_items_[1] = tr(Str::ToolTerrain);
    app_->window_menu_items_[2] = tr(Str::ToolRegion);
    app_->window_menu_items_[3] = tr(Str::ParamPanelTitle);
    app_->window_menu_items_[4] = pick("材质浏览器", "Material Browser");
    app_->window_menu_checked_[0] = app_->dock_open_[static_cast<int>(ToolMode::Object)];
    app_->window_menu_checked_[1] = app_->dock_open_[static_cast<int>(ToolMode::Terrain)];
    app_->window_menu_checked_[2] = app_->dock_open_[static_cast<int>(ToolMode::Region)];
    app_->window_menu_checked_[3] = app_->dock_open_[3];
    app_->window_menu_checked_[4] = app_->dock_open_[4];
    const int menu_w = std::max(52, ui.textWidth(tr(Str::MenuWindow), 12) + 26);
    const int menu_x = edit_menu_x + edit_menu_w + 6;
    window_menu_->setBounds(menu_x, 10, menu_w, 26);
    window_menu_->setLabel(tr(Str::MenuWindow));
    window_menu_->setItems(app_->window_menu_items_, app_->window_menu_checked_, 5);

    app_->package_menu_items_[0] = tr(Str::MenuPackageProject);
    app_->package_menu_items_[1] = tr(Str::ReloadProjectResources);
    const int package_menu_w = std::max(52, ui.textWidth(tr(Str::MenuPackage), 12) + 26);
    const int package_menu_x = menu_x + menu_w + 6;
    package_menu_->setBounds(package_menu_x, 10, package_menu_w, 26);
    package_menu_->setLabel(tr(Str::MenuPackage));
    package_menu_->setItems(app_->package_menu_items_, nullptr, 2);

    const int lang_count = languageCount();
    if (static_cast<int>(app_->lang_items_.size()) != lang_count) {
        app_->lang_items_.clear();
        app_->lang_items_.reserve(static_cast<size_t>(std::max(0, lang_count)));
        for (int i = 0; i < lang_count; ++i) app_->lang_items_.push_back(languageName(i));
    }
    int bx = w - 16;
    int lang_w = 88;
    for (const char* label : app_->lang_items_) {
        lang_w = std::max(lang_w, ui.textWidth(label, 12) + 32);
    }
    if (app_->lang_index_ < 0 || app_->lang_index_ >= lang_count) app_->lang_index_ = currentLanguageIndex();
    bx -= lang_w;
    lang_dropdown_->setBounds(bx, 10, lang_w, 26);
    lang_dropdown_->setRawItems(app_->lang_items_.data(), lang_count);
    lang_dropdown_->setSelected(&app_->lang_index_);
    bx -= 8;

    app_->theme_items_.resize(static_cast<size_t>(theme::count()));
    for (int i = 0; i < theme::count(); ++i) app_->theme_items_[static_cast<size_t>(i)] = theme::name(i);
    int theme_w = 88;
    bx -= theme_w;
    theme_dropdown_->setBounds(bx, 10, theme_w, 26);
    theme_dropdown_->setRawItems(app_->theme_items_.data(), static_cast<int>(app_->theme_items_.size()));
    theme_dropdown_->setSelected(&app_->theme_index_);
    bx -= 8;

    const int gear_w = 32;
    const int gear_h = 26;
    bx -= gear_w;
    gear_btn_->setBounds(bx, 10, gear_w, gear_h);
    bx -= 8;

    const Str right_labels[2] = {Str::ButtonShot, Str::ButtonAbout};
    core::UiButton* right_btns[2] = {shot_btn_, about_btn_};
    for (int i = 0; i < 2; ++i) {
        const char* label = tr(right_labels[i]);
        const int bw = std::max(64, ui.textWidth(label, 12) + 24);
        bx -= bw;
        right_btns[i]->setBounds(bx, 10, bw, 26);
        right_btns[i]->setLabel(label);
        bx -= 8;
    }

    const double render_fps = (app_->render_ms_ > 0.01f) ? 1000.0 / static_cast<double>(app_->render_ms_) : 0.0;
    std::string fps_text = formatString(tr(Str::TopFps), static_cast<double>(app_->fps_), render_fps);
    const int fps_w = ui.textWidth(fps_text.c_str(), 12);
    fps_label_->setBounds(bx - fps_w - 10, 18, fps_w + 10, 0);
    fps_label_->setText(fps_text);
    fps_label_->setColorOverride(true, theme::palette().text_faint);
}

}  // namespace editor
}  // namespace cec