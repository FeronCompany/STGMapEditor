#include "workbench/AudioEditorWorkbench.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "workbench/AudioEditorViews.h"
#include "editor/EditorContext.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorPreferences.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

AudioEditorWorkbench::AudioEditorWorkbench(EditorContext& ctx) : Workbench(ctx) {
    EditorViewContext view_ctx = EditorViewContext::from(ctx);
    header_view_ = static_cast<AudioEditorHeaderView*>(addChild(std::make_unique<AudioEditorHeaderView>(
        view_ctx, session_, [this]() { cancelAndReturn(); }, [this]() { undo(); }, [this]() { redo(); })));
    side_view_ = static_cast<AudioEditorSideView*>(addChild(std::make_unique<AudioEditorSideView>(view_ctx, session_)));
    main_view_ = static_cast<AudioEditorMainView*>(addChild(std::make_unique<AudioEditorMainView>(view_ctx, session_)));
}

int AudioEditorWorkbench::openForAudio(const std::string& relative_path) {
    return session_.openForAudio(ctx_, relative_path);
}

void AudioEditorWorkbench::reloadFromDisk() { session_.reloadFromDisk(ctx_); }

void AudioEditorWorkbench::onDeactivated() { session_.stopPreview(); }

bool AudioEditorWorkbench::modified() const { return session_.modified(); }

bool AudioEditorWorkbench::save() { return session_.save(ctx_); }

bool AudioEditorWorkbench::undo() { return session_.undo(ctx_); }

bool AudioEditorWorkbench::redo() { return session_.redo(ctx_); }

void AudioEditorWorkbench::cancelAndReturn() { session_.cancelAndReturn(ctx_); }

void AudioEditorWorkbench::layoutWorkbench(int width, int height) {
    const int top_h = ctx_.layout.workbench_tabs_.h > 0
                          ? ctx_.layout.workbench_tabs_.y + ctx_.layout.workbench_tabs_.h
                          : ((ctx_.layout.top_bar_.h > 0) ? ctx_.layout.top_bar_.h : 46);
    const int header_h = 46;
    header_rect_ = WorkbenchRect{0, top_h, width, header_h};
    const int body_y = top_h + header_h;
    const int margin = 12;
    const int side_w = std::clamp(width / 4, 300, 420);
    const int body_h = std::max(200, height - body_y - margin * 2);
    side_rect_ = WorkbenchRect{margin, body_y + margin, side_w, body_h};
    const int main_x = side_rect_.x + side_rect_.w + margin;
    main_rect_ = WorkbenchRect{main_x, body_y + margin, std::max(240, width - main_x - margin), body_h};
    if (header_view_) header_view_->setBounds(header_rect_.x, header_rect_.y, header_rect_.w, header_rect_.h);
    if (side_view_) side_view_->setBounds(side_rect_.x, side_rect_.y, side_rect_.w, side_rect_.h);
    if (main_view_) main_view_->setBounds(main_rect_.x, main_rect_.y, main_rect_.w, main_rect_.h);
}

void AudioEditorWorkbench::handleInput() {
    if (!visible || session_.relative_path_.empty()) return;
    if (ctx_.ui.isEditingText()) return;
    const core::InputState& input = ctx_.input;
    if (ctx_.preferences.shortcuts_.pressed(ShortcutAction::BackToMainWorkbench, input)) {
        cancelAndReturn();
        return;
    }
    if (input.ctrl && (input.key_pressed['Y'] || (input.shift && input.key_pressed['Z']))) redo();
    if (main_view_) main_view_->handleWaveformInput();
}

void AudioEditorWorkbench::drawSelf(core::Ui& ui) {
    if (session_.relative_path_.empty()) return;
    session_.updatePreview();
    const float old_start = session_.trim_start_;
    const float old_end = session_.trim_end_;
    const float old_gain = session_.gain_db_;
    const float old_fade_in = session_.fade_in_ms_;
    const float old_fade_out = session_.fade_out_ms_;
    const bool old_normalize = session_.normalize_;
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const int body_y = header_rect_.y + header_rect_.h;
    ui.fill(0, body_y, screen_w, std::max(0, screen_h - body_y), theme::palette().panel_bg);
    session_.sanitizeParameters();
    if (old_start != session_.trim_start_ || old_end != session_.trim_end_ || old_gain != session_.gain_db_ ||
        old_fade_in != session_.fade_in_ms_ || old_fade_out != session_.fade_out_ms_ ||
        old_normalize != session_.normalize_) {
        session_.invalidatePreview();
    }
}

}  // namespace editor
}  // namespace cec
