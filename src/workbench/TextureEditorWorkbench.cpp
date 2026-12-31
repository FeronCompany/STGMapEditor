#include "workbench/TextureEditorWorkbench.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "workbench/TextureEditorViews.h"
#include "editor/EditorContext.h"
#include "editor/EditorViewContext.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

TextureEditorWorkbench::TextureEditorWorkbench(EditorContext& ctx) : Workbench(ctx) {
    EditorViewContext view_ctx = EditorViewContext::from(ctx);
    header_view_ = static_cast<TextureEditorHeaderView*>(addChild(std::make_unique<TextureEditorHeaderView>(
        view_ctx, session_, [this]() { ctx_.workbenches.returnToMainWorkbench(); },
        [this]() { ctx_.dialogs.openTextureReimport(session_.relative_path_); }, [this]() { undo(); },
        [this]() { redo(); })));
    side_view_ = static_cast<TextureEditorSideView*>(
        addChild(std::make_unique<TextureEditorSideView>(view_ctx, session_)));
    preview_view_ = static_cast<TextureEditorPreviewView*>(
        addChild(std::make_unique<TextureEditorPreviewView>(view_ctx, session_)));
}

int TextureEditorWorkbench::openForTexture(const std::string& relative_path) {
    return session_.openForTexture(ctx_, relative_path);
}

void TextureEditorWorkbench::openForPendingTexture(const std::string& relative_path, core::TextureAssetData data) {
    session_.openForPendingTexture(relative_path, std::move(data));
}

void TextureEditorWorkbench::reloadFromDisk() { session_.reloadFromDisk(ctx_); }

void TextureEditorWorkbench::onTexturePathRenamed(const std::string& old_path, const std::string& new_path) {
    session_.onTexturePathRenamed(old_path, new_path);
}

void TextureEditorWorkbench::layoutWorkbench(int width, int height) {
    const int top_h = ctx_.layout.workbench_tabs_.h > 0
                          ? ctx_.layout.workbench_tabs_.y + ctx_.layout.workbench_tabs_.h
                          : ((ctx_.layout.top_bar_.h > 0) ? ctx_.layout.top_bar_.h : 46);
    const int header_h = 46;
    header_rect_ = WorkbenchRect{0, top_h, width, header_h};
    const int body_y = top_h + header_h;
    const int margin = 12;
    const int side_w = std::clamp(width / 4, 300, 420);
    const int body_h = std::max(160, height - body_y - margin * 2);
    side_rect_ = WorkbenchRect{margin, body_y + margin, side_w, body_h};
    const int px = side_rect_.x + side_rect_.w + margin;
    preview_rect_ = WorkbenchRect{px, body_y + margin, std::max(160, width - px - margin), body_h};
    if (header_view_) header_view_->setBounds(header_rect_.x, header_rect_.y, header_rect_.w, header_rect_.h);
    if (side_view_) side_view_->setBounds(side_rect_.x, side_rect_.y, side_rect_.w, side_rect_.h);
    if (preview_view_) preview_view_->setBounds(preview_rect_.x, preview_rect_.y, preview_rect_.w, preview_rect_.h);
}

void TextureEditorWorkbench::handleInput() {
    if (!visible || session_.relative_path_.empty()) return;
    const core::InputState& input = ctx_.input;
    const bool editing = ctx_.ui.isEditingText();
    const bool redo_pressed = !editing && input.ctrl && (input.key_pressed['Y'] || (input.shift && input.key_pressed['Z']));
    if (redo_pressed) redo();
    if (editing) return;
    if (preview_view_) preview_view_->handleCropInput();
}

bool TextureEditorWorkbench::undo() { return session_.undo(ctx_); }

bool TextureEditorWorkbench::redo() { return session_.redo(ctx_); }

void TextureEditorWorkbench::drawSelf(core::Ui& ui) {
    if (session_.relative_path_.empty()) return;
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const int body_y = header_rect_.y + header_rect_.h;
    ui.fill(0, body_y, screen_w, std::max(0, screen_h - body_y), theme::palette().panel_bg);
}

}  // namespace editor
}  // namespace cec
