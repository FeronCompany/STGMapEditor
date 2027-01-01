#include "panels/TopBarPanel.h"
#include "editor/EditorPorts.h"
#include "editor/EditorLayout.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

#include "editor/EditorShellContext.h"
#include "editor/EditorDocument.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorHistory.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorTypes.h"
#include "editor/DockState.h"
#include "editor/EditorViewState.h"
#include "app/EditorFormat.h"
#include "ui/Logo.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

TopBarPanel::TopBarPanel(EditorShellContext ctx) : ctx_(ctx) {
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 19, true)));
    subtitle_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));

    file_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    file_menu_->setOnSelect([this](int index) {
        if (index == 0) ctx_.project_workflow.newProject();
        else if (index == 1) ctx_.dialogs.openProject(ProjectDialogMode::Load);
        else if (index == 2) ctx_.project_workflow.saveProject();
        else if (index == 3) ctx_.dialogs.openProject(ProjectDialogMode::Save);
    });
    file_menu_->setOnSubSelect([this](int index, int sub_index) {
        if (index != 4) return;
        if (sub_index == 0) ctx_.dialogs.openTextureImport();
        else if (sub_index == 1) ctx_.dialogs.openMeshImport();
        else if (sub_index == 2) ctx_.dialogs.openAudioImport();
    });
    edit_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    edit_menu_->setOnSelect([this](int index) {
        if (index == 0) ctx_.history.undo();
        else if (index == 1) ctx_.history.redo();
    });
    window_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    window_menu_->setOnSelect([this](int index) {
        if (index == 0) ctx_.dock.openDockPanel(ToolMode::Object);
        else if (index == 1) ctx_.dock.openDockPanel(ToolMode::Terrain);
        else if (index == 2) ctx_.dock.openDockPanel(ToolMode::Region);
        else if (index == 3) ctx_.dock.openObjectBrowser();
        else if (index == 4) ctx_.workbenches.openMaterialBrowser();
    });
    package_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    package_menu_->setOnSelect([this](int index) {
        if (index == 0) ctx_.project_workflow.packageProject();
        else if (index == 1) ctx_.project_workflow.reloadProjectResources();
        else if (index == 2) ctx_.workbenches.openEverythingEditor();
    });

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
    gear_btn_->setOnClick([this]() { ctx_.dialogs.openSettings(); });

    shot_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    shot_btn_->setOnClick([this]() { ctx_.view.pending_screenshot_ = "screenshot.png"; });
    about_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    about_btn_->setOnClick([this]() { ctx_.dialogs.openAbout(); });

    fps_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
}

void TopBarPanel::drawSelf(core::Ui& ui) {
    const int w = ctx_.layout.top_bar_.w;
    ui.fill(0, 0, w, ctx_.layout.top_bar_.h, theme::palette().bar_bg);
    ui.fill(0, ctx_.layout.top_bar_.h - 1, w, 1, theme::palette().panel_border);
    ui.blockRect(0, 0, w, ctx_.layout.top_bar_.h);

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
    if (!ctx_.document.project_.maps().empty()) {
        const int active = std::max(
            0, std::min(ctx_.document.project_.activeMap(), static_cast<int>(ctx_.document.project_.maps().size()) - 1));
        subtitle = ctx_.document.project_.name() + " / " + ctx_.document.project_.maps()[static_cast<size_t>(active)].name;
    }
    const int subtitle_max_w = 360;
    const int subtitle_w = std::min(ui.textWidth(subtitle.c_str(), 12, false), subtitle_max_w);
    subtitle_label_->setBounds(subtitle_x, 18, subtitle_max_w, 0);
    subtitle_label_->setText(subtitle);
    subtitle_label_->setColorOverride(true, theme::palette().text_faint);

    const int file_menu_w = std::max(52, ui.textWidth(tr(Str::MenuFile), 12) + 26);
    const int file_menu_x = subtitle_x + subtitle_w + 14;
    file_menu_items_[0] = tr(Str::MenuNewProject);
    file_menu_items_[1] = tr(Str::ButtonLoad);
    file_menu_items_[2] = tr(Str::ButtonSave);
    file_menu_items_[3] = tr(Str::MenuSaveAs);
    file_menu_items_[4] = pick("导入", "Import");
    import_menu_items_[0] = pick("导入纹理", "Import Texture");
    import_menu_items_[1] = pick("导入模型（GLB / FBX）", "Import Model (GLB / FBX)");
    import_menu_items_[2] = pick("导入音频", "Import Audio");
    for (int i = 0; i < 4; ++i) file_menu_submenus_[i] = core::MenuSubmenu{};
    file_menu_submenus_[4] = core::MenuSubmenu{import_menu_items_, 3};
    file_menu_->setBounds(file_menu_x, 10, file_menu_w, 26);
    file_menu_->setLabel(tr(Str::MenuFile));
    file_menu_->setSubmenus(file_menu_submenus_);
    file_menu_->setItems(file_menu_items_, nullptr, 5);

    edit_menu_items_[0] = tr(Str::MenuUndo);
    edit_menu_items_[1] = tr(Str::MenuRedo);
    const int edit_menu_w = std::max(52, ui.textWidth(tr(Str::MenuEdit), 12) + 26);
    const int edit_menu_x = file_menu_x + file_menu_w + 6;
    edit_menu_->setBounds(edit_menu_x, 10, edit_menu_w, 26);
    edit_menu_->setLabel(tr(Str::MenuEdit));
    edit_menu_->setItems(edit_menu_items_, nullptr, 2);

    window_menu_items_[0] = tr(Str::ToolObject);
    window_menu_items_[1] = tr(Str::ToolTerrain);
    window_menu_items_[2] = tr(Str::ToolRegion);
    window_menu_items_[3] = tr(Str::ObjectBrowserTitle);
    window_menu_items_[4] = pick("内容浏览器", "Content Browser");
    window_menu_checked_[0] = ctx_.dock.dock_open_[static_cast<int>(ToolMode::Object)];
    window_menu_checked_[1] = ctx_.dock.dock_open_[static_cast<int>(ToolMode::Terrain)];
    window_menu_checked_[2] = ctx_.dock.dock_open_[static_cast<int>(ToolMode::Region)];
    window_menu_checked_[3] = ctx_.dock.dock_open_[3];
    window_menu_checked_[4] = ctx_.dock.dock_open_[4];
    const int menu_w = std::max(52, ui.textWidth(tr(Str::MenuWindow), 12) + 26);
    const int menu_x = edit_menu_x + edit_menu_w + 6;
    window_menu_->setBounds(menu_x, 10, menu_w, 26);
    window_menu_->setLabel(tr(Str::MenuWindow));
    window_menu_->setItems(window_menu_items_, window_menu_checked_, 5);

    package_menu_items_[0] = tr(Str::MenuPackageProject);
    package_menu_items_[1] = tr(Str::ReloadProjectResources);
    package_menu_items_[2] = pick("万物编辑器", "Everything Editor");
    const int package_menu_w = std::max(52, ui.textWidth(tr(Str::MenuPackage), 12) + 26);
    const int package_menu_x = menu_x + menu_w + 6;
    package_menu_->setBounds(package_menu_x, 10, package_menu_w, 26);
    package_menu_->setLabel(tr(Str::MenuPackage));
    package_menu_->setItems(package_menu_items_, nullptr, 3);

    int bx = w - 16;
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

    const auto now = std::chrono::steady_clock::now();
    if (!metrics_valid_ || now - metrics_sample_time_ >= std::chrono::seconds(5)) {
        metrics_valid_ = true;
        metrics_sample_time_ = now;
        cached_fps_ = ctx_.stats.fps_;
        cached_render_ms_ = ctx_.view.render_ms_;
    }
    const double render_fps =
        (cached_render_ms_ > 0.01f) ? 1000.0 / static_cast<double>(cached_render_ms_) : 0.0;
    std::string fps_text = formatString(tr(Str::TopFps), static_cast<double>(cached_fps_), render_fps);
    const int fps_w = ui.textWidth(fps_text.c_str(), 12);
    fps_label_->setBounds(bx - fps_w - 10, 18, fps_w + 10, 0);
    fps_label_->setText(fps_text);
    fps_label_->setColorOverride(true, theme::palette().text_faint);
}

}  // namespace editor
}  // namespace cec
