#include "panels/BottomBarPanel.h"

#include <memory>
#include <string>

#include "app/EditorApp.h"
#include "app/EditorFormat.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

BottomBarPanel::BottomBarPanel(EditorApp* app) : app_(app) {
    status_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    camera_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
}

void BottomBarPanel::drawSelf(core::Ui& ui) {
    const int y = app_->bottom_bar_.y;
    ui.fill(0, y, app_->bottom_bar_.w, app_->bottom_bar_.h, theme::palette().bar_bg);
    ui.fill(0, y, app_->bottom_bar_.w, 1, theme::palette().panel_border);
    ui.blockRect(0, y, app_->bottom_bar_.w, app_->bottom_bar_.h);

    status_label_->setBounds(16, y + 8, app_->bottom_bar_.w, 0);
    status_label_->setText(app_->status_);
    status_label_->setColorOverride(true, theme::palette().text);

    std::string camera_text = trf(Str::BottomCamera, static_cast<double>(app_->camera_.target.x),
                                  static_cast<double>(app_->camera_.target.y),
                                  static_cast<double>(app_->camera_.target.z),
                                  static_cast<double>(app_->camera_.distance),
                                  static_cast<double>(app_->camera_.pitch * core::kRadToDeg),
                                  static_cast<double>(app_->region_band_width_),
                                  static_cast<double>(app_->last_frame_ms_));
    const int text_w = ui.textWidth(camera_text.c_str(), 12);
    camera_label_->setBounds(app_->bottom_bar_.w - text_w - 16, y + 8, text_w + 16, 0);
    camera_label_->setText(camera_text);
    camera_label_->setColorOverride(true, theme::palette().text_dim);
}

}  // namespace editor
}  // namespace cec