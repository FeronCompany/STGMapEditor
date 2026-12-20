#include "panels/LeftDockPanel.h"

#include <algorithm>
#include <memory>

#include "app/EditorApp.h"
#include "ui/Theme.h"
#include "workbench/MainWorkbench.h"

namespace cec {
namespace editor {

LeftDockPanel::LeftDockPanel(EditorApp* app) : app_(app) {
    const int tab_order[5] = {static_cast<int>(ToolMode::Object), static_cast<int>(ToolMode::Terrain),
                              static_cast<int>(ToolMode::Region), 3, 4};
    for (int i = 0; i < 5; ++i) {
        const int mode = tab_order[i];
        core::UiDockTab* tab = static_cast<core::UiDockTab*>(addChild(std::make_unique<core::UiDockTab>("")));
        tabs_[i] = tab;
        tab->setOnClick([this, mode]() {
            if (mode == 3) app_->openParamPanel();
            else if (mode == 4) app_->openMaterialBrowser();
            else app_->openDockPanel(static_cast<ToolMode>(mode));
        });
        tab->setOnClose([this, mode]() { app_->closeDockPanelAt(mode); });
    }
    separator_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    empty_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
}

void LeftDockPanel::drawSelf(core::Ui& ui) {
    const int x = app_->left_panel_.x;
    const int y = app_->left_panel_.y;
    const int w = app_->left_panel_.w;
    const int h = app_->left_panel_.h;
    ui.panel(x, y, w, h);

    const bool grip_hot = app_->resizing_left_panel_ || app_->left_panel_resize_hover_;
    const int grip_x = x + w - 4;
    const int grip_y = y + h / 2 - 28;
    ui.fill(grip_x, grip_y, 3, 56, grip_hot ? theme::palette().accent : theme::palette().accent_soft);

    const int cx = x + 14;
    const int cw = w - 28;
    const int tab_h = 26;
    const int gap = 4;
    const int row_y = y + 8;

    int open_count = 0;
    for (int i = 0; i < 5; ++i) {
        if (app_->dock_open_[i]) ++open_count;
    }

    has_section_ = false;
    if (open_count == 0) {
        app_->docker_content_y_ = y + 16;
        for (int i = 0; i < 5; ++i) tabs_[i]->visible = false;
        separator_->visible = false;
        empty_label_->visible = true;
        empty_label_->setBounds(cx, app_->docker_content_y_, cw, 0);
        empty_label_->setText(tr(Str::DockEmptyHint));
        empty_label_->setColorOverride(true, theme::palette().text_dim);
        return;
    }

    empty_label_->visible = false;
    separator_->visible = true;

    const int tab_order[5] = {static_cast<int>(ToolMode::Object), static_cast<int>(ToolMode::Terrain),
                              static_cast<int>(ToolMode::Region), 3, 4};
    const int tab_w = std::max(40, (cw - gap * (open_count - 1)) / open_count);
    int tx = cx;
    for (int i = 0; i < 5; ++i) {
        const int index = tab_order[i];
        if (!app_->dock_open_[index]) {
            tabs_[i]->visible = false;
            continue;
        }
        tabs_[i]->visible = true;
        tabs_[i]->setBounds(tx, row_y, tab_w, tab_h);
        if (index == 3) {
            tabs_[i]->setLabel(tr(Str::ParamPanelTitle));
        } else if (index == 4) {
            tabs_[i]->setLabel(pick("材质浏览器", "Material Browser"));
        } else {
            tabs_[i]->setLabel(EditorApp::toolLabel(static_cast<ToolMode>(index)));
        }
        tabs_[i]->setActive(app_->active_dock_panel_ == index);
        tx += tab_w + gap;
    }

    app_->docker_content_y_ = row_y + tab_h + 12;
    separator_->setBounds(cx, app_->docker_content_y_ - 7, cw, 1);
    has_section_ = true;
}

void LeftDockPanel::postDraw() {
    if (!has_section_) return;
    // 内容子面板由主工作台统一持有，这里只按当前激活页签请求绘制。
    if (app_->main_workbench_) app_->main_workbench_->drawDockedPanel(app_->ui_, app_->active_dock_panel_);
}

}  // namespace editor
}  // namespace cec