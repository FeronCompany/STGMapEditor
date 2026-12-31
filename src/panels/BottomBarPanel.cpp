#include "panels/BottomBarPanel.h"
#include "editor/EditorLayout.h"

#include <memory>
#include <string>

#include "editor/EditorShellContext.h"
#include "editor/EditorStatus.h"
#include "editor/EditorViewState.h"
#include "app/EditorFormat.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

BottomBarPanel::BottomBarPanel(EditorShellContext ctx) : ctx_(ctx) {
    status_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    camera_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
}

void BottomBarPanel::drawSelf(core::Ui& ui) {
    const int y = ctx_.layout.bottom_bar_.y;
    ui.fill(0, y, ctx_.layout.bottom_bar_.w, ctx_.layout.bottom_bar_.h, theme::palette().bar_bg);
    ui.fill(0, y, ctx_.layout.bottom_bar_.w, 1, theme::palette().panel_border);
    ui.blockRect(0, y, ctx_.layout.bottom_bar_.w, ctx_.layout.bottom_bar_.h);

    status_label_->setBounds(16, y + 8, ctx_.layout.bottom_bar_.w, 0);
    status_label_->setText(ctx_.status.status_);
    status_label_->setColorOverride(true, theme::palette().text);

    const auto now = std::chrono::steady_clock::now();
    if (!frame_time_valid_ || now - frame_time_sample_time_ >= std::chrono::seconds(5)) {
        frame_time_valid_ = true;
        frame_time_sample_time_ = now;
        cached_frame_ms_ = ctx_.stats.last_frame_ms_;
    }
    std::string camera_text = trf(Str::BottomCamera, static_cast<double>(ctx_.view.camera_.target.x),
                                  static_cast<double>(ctx_.view.camera_.target.y),
                                  static_cast<double>(ctx_.view.camera_.target.z),
                                  static_cast<double>(ctx_.view.camera_.distance),
                                  static_cast<double>(ctx_.view.camera_.pitch * core::kRadToDeg),
                                  static_cast<double>(ctx_.view.region_band_width_),
                                  static_cast<double>(cached_frame_ms_));
    const int text_w = ui.textWidth(camera_text.c_str(), 12);
    camera_label_->setBounds(ctx_.layout.bottom_bar_.w - text_w - 16, y + 8, text_w + 16, 0);
    camera_label_->setText(camera_text);
    camera_label_->setColorOverride(true, theme::palette().text_dim);
}

}  // namespace editor
}  // namespace cec
