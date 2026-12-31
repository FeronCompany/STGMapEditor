#include "workbench/TextureEditorViews.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

#include "editor/EditorPorts.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorUiIds.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/TextureService.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"
#include "workbench/TextureEditorSession.h"

namespace cec {
namespace editor {

namespace detail_texture_views {

constexpr int kIdBack = ui_id_ranges::kTextureEditor.control(0);
constexpr int kIdNameField = ui_id_ranges::kTextureEditor.control(1);
constexpr int kIdStrength = ui_id_ranges::kTextureEditor.control(2);
constexpr int kIdGenerateNormal = ui_id_ranges::kTextureEditor.control(3);
constexpr int kIdGenerateRoughness = ui_id_ranges::kTextureEditor.control(4);
constexpr int kIdRename = ui_id_ranges::kTextureEditor.control(5);
constexpr int kIdSquareCrop = ui_id_ranges::kTextureEditor.control(6);
constexpr int kIdResizeWidth = ui_id_ranges::kTextureEditor.control(8);
constexpr int kIdResizeApply = ui_id_ranges::kTextureEditor.control(10);
constexpr int kIdCropApply = ui_id_ranges::kTextureEditor.control(11);
constexpr int kIdCropReset = ui_id_ranges::kTextureEditor.control(12);
constexpr int kIdReimport = ui_id_ranges::kTextureEditor.control(13);
constexpr int kIdUndo = ui_id_ranges::kTextureEditor.control(14);
constexpr int kIdRedo = ui_id_ranges::kTextureEditor.control(15);
constexpr int kIdSharpen = ui_id_ranges::kTextureEditor.control(16);
constexpr int kPreviewBaseImage = ui_id_ranges::kTextureEditorPreview.control(1);
constexpr int kPreviewNormalImage = ui_id_ranges::kTextureEditorPreview.control(2);
constexpr int kPreviewRoughnessImage = ui_id_ranges::kTextureEditorPreview.control(3);

core::UiCursor cursorForResizeMode(int mode) {
    switch (mode) {
        case 1: return core::UiCursor::SizeAll;
        case 2:
        case 3: return core::UiCursor::SizeWE;
        case 4:
        case 5: return core::UiCursor::SizeNS;
        case 6:
        case 9: return core::UiCursor::SizeNWSE;
        case 7:
        case 8: return core::UiCursor::SizeNESW;
        default: return core::UiCursor::Arrow;
    }
}

}  // namespace detail_texture_views
using namespace detail_texture_views;

TextureEditorHeaderView::TextureEditorHeaderView(EditorViewContext ctx, const TextureEditorSession& session,
                                                 std::function<void()> on_back, std::function<void()> on_reimport,
                                                 std::function<void()> on_undo, std::function<void()> on_redo)
    : ctx_(ctx),
      session_(session),
      on_back_(std::move(on_back)),
      on_reimport_(std::move(on_reimport)),
      on_undo_(std::move(on_undo)),
      on_redo_(std::move(on_redo)) {}

void TextureEditorHeaderView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.fill(rx, ry, rw, rh, theme::palette().bar_bg);
    ui.fill(rx, ry + rh - 1, rw, 1, theme::palette().panel_border);
    ui.blockRect(rx, ry, rw, rh);
    std::string title = std::string(pick("纹理编辑器", "Texture Editor")) + " · " +
                        (session_.display_name_.empty() ? session_.relative_path_ : session_.display_name_);
    if (session_.pending_save_) title += pick("（待裁剪为正方形）", " (Crop to square)");
    ui.text(rx + 16, ry + 4, title.c_str(), theme::palette().text, 15, true);
    char info[160];
    std::snprintf(info, sizeof(info), "%s  %dx%d  RGBA8", session_.relative_path_.c_str(), session_.data_.width,
                  session_.data_.height);
    ui.text(rx + 17, ry + 25, info, theme::palette().text_faint, 11, false, std::max(100, rw - 480));

    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    const int back_x = rx + rw - bw - 12;
    if (ui.button(kIdBack, back_x, ry + (rh - 28) / 2, bw, 28, back_label.c_str(), false) && on_back_) on_back_();
    const std::string reimport_label = pick("重新导入", "Reimport");
    const int reimport_w = std::max(96, ui.textWidth(reimport_label.c_str(), 13) + 28);
    const int reimport_x = back_x - reimport_w - 8;
    if (ui.button(kIdReimport, reimport_x, ry + (rh - 28) / 2, reimport_w, 28, reimport_label.c_str(), false) &&
        on_reimport_) {
        on_reimport_();
    }
    const std::string undo_label = pick("撤销", "Undo");
    const std::string redo_label = pick("重做", "Redo");
    const int undo_w = std::max(68, ui.textWidth(undo_label.c_str(), 12) + 24);
    const int redo_w = std::max(68, ui.textWidth(redo_label.c_str(), 12) + 24);
    const int redo_x = reimport_x - redo_w - 8;
    const int undo_x = redo_x - undo_w - 6;
    if (ui.button(kIdUndo, undo_x, ry + (rh - 28) / 2, undo_w, 28, undo_label.c_str(), false) && on_undo_) on_undo_();
    if (ui.button(kIdRedo, redo_x, ry + (rh - 28) / 2, redo_w, 28, redo_label.c_str(), false) && on_redo_) on_redo_();
}

TextureEditorSideView::TextureEditorSideView(EditorViewContext ctx, TextureEditorSession& session)
    : ctx_(ctx), session_(session) {}

void TextureEditorSideView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.panel(rx, ry, rw, rh);
    const int cx = rx + 12;
    const int cw = rw - 24;
    int cy = ry + 10;
    ui.header(cx, cy, cw, pick("纹理属性", "Texture"));
    cy += 24;

    const bool blocked = session_.editBlocked();
    ui.text(cx, cy, pick("纹理名称", "Texture name"), theme::palette().text_dim, 10);
    cy += 14;
    const int rename_w = 88;
    ui.textField(kIdNameField, cx, cy, std::max(80, cw - rename_w - 6), 22, &session_.name_edit_);
    if (ui.button(kIdRename, cx + cw - rename_w, cy, rename_w, 22, pick("重命名", "Rename"),
                  session_.name_edit_ != session_.display_name_)) {
        if (blocked) {
            session_.error_ =
                pick("裁剪模式下请先裁剪为正方形后再重命名", "Crop mode: crop to square before renaming");
        } else if (!session_.name_edit_.empty() && session_.name_edit_ != session_.display_name_) {
            session_.pushUndoSnapshot();
            std::string error;
            if (ctx_.textures.renameTexture(session_.relative_path_, session_.name_edit_, &error)) {
                session_.error_.clear();
                session_.status_ = pick("已重命名，下游引用已更新", "Renamed and references updated");
                ctx_.status.setStatusTransient(session_.status_, 3.0f);
            } else {
                session_.undo_stack_.pop_back();
                session_.name_edit_ = session_.display_name_;
                session_.error_ = error.empty() ? pick("重命名失败", "Rename failed") : error;
            }
        }
    }
    cy += 28;
    ui.text(cx, cy, (std::string(pick("文件：", "File: ")) + session_.relative_path_).c_str(),
            theme::palette().text_dim, 10, false, cw);
    cy += 18;
    const int source_w = session_.data_.source_width > 0 ? session_.data_.source_width : session_.data_.width;
    const int source_h = session_.data_.source_height > 0 ? session_.data_.source_height : session_.data_.height;
    char dims[160];
    std::snprintf(dims, sizeof(dims), "%s %dx%d  %s", pick("当前尺寸：", "Size: "), session_.data_.width,
                  session_.data_.height, core::textureAssetExtension());
    ui.text(cx, cy, dims, theme::palette().text_dim, 10, false, cw);
    cy += 16;
    std::snprintf(dims, sizeof(dims), "%s %dx%d", pick("原始尺寸：", "Original: "), source_w, source_h);
    ui.text(cx, cy, dims, theme::palette().text_dim, 10, false, cw);
    cy += 22;
    if (blocked) {
        ui.text(cx, cy,
                session_.pending_save_
                    ? pick("裁剪模式：请手动裁剪为正方形后才能保存",
                           "Crop mode: crop to square before saving")
                    : pick("当前纹理不是正方形，请裁剪为正方形后再保存",
                           "Texture is not square; crop to square before saving"),
                theme::palette().warning, 11, false, cw);
        cy += 20;
    }
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    if (!blocked) {
        ui.text(cx, cy, pick("当前纹理已是正方形", "Texture is square"), theme::palette().text_dim, 10, false, cw);
        cy += 20;
    } else {
        ui.text(cx, cy, pick("裁剪为正方形", "Crop to Square"), theme::palette().text, 12, true);
        cy += 20;
        if (ui.button(kIdSquareCrop, cx, cy, cw, 24, pick("居中裁剪为正方形", "Center Crop to Square"), false)) {
            session_.pushUndoSnapshot();
            if (!core::makeTextureSquare(&session_.data_, true)) {
                session_.undo_stack_.pop_back();
                session_.error_ = pick("裁剪失败", "Crop failed");
            } else {
                session_.pending_save_ = false;
                session_.resetCropSelection();
                session_.resize_size_field_ = static_cast<float>(std::max(1, session_.data_.width));
                if (session_.commitCurrent(ctx_, pick("已裁剪为正方形并保存", "Cropped to square and saved"))) {
                    session_.rebuildPreviews();
                } else {
                    session_.rebuildPreviews();
                }
            }
        }
        cy += 28;
        ui.text(cx, cy,
                pick("也可在右侧基础颜色框上框选正方形区域后截取",
                     "Or select a square region on the Base Color preview and crop"),
                theme::palette().text_faint, 10, false, cw);
        cy += 18;
    }
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    ui.text(cx, cy, pick("调整大小", "Resize"), theme::palette().text, 12, true);
    cy += 18;
    ui.text(cx, cy, pick("尺寸（宽高相同）", "Size (square side)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdResizeWidth, cx, cy, cw, &session_.resize_size_field_, 1.0f, 8192.0f);
    cy += 24;
    const int resize_half = (cw - 6) / 2;
    if (ui.button(kIdResizeApply, cx, cy, resize_half, 26, pick("应用尺寸", "Apply Size"), false)) {
        if (blocked) {
            session_.error_ = pick("请先手动裁剪为正方形后再调整大小", "Crop to square before resizing");
        } else {
            const int size = std::clamp(static_cast<int>(std::lround(session_.resize_size_field_)), 1, 8192);
            session_.resize_size_field_ = static_cast<float>(size);
            session_.pushUndoSnapshot();
            if (!core::resizeTextureAsset(&session_.data_, size, size)) {
                session_.undo_stack_.pop_back();
                session_.error_ = pick("尺寸调整失败", "Resize failed");
            } else {
                session_.resetCropSelection();
                const std::string message = std::string(pick("已调整尺寸为 ", "Resized to ")) +
                                            std::to_string(size) + "x" + std::to_string(size);
                if (session_.commitCurrent(ctx_, message)) {
                    session_.rebuildPreviews();
                } else {
                    session_.rebuildPreviews();
                }
            }
        }
    }
    if (ui.button(kIdSharpen, cx + resize_half + 6, cy, cw - resize_half - 6, 26, pick("清晰化", "Sharpen"),
                  false)) {
        if (blocked) {
            session_.error_ = pick("请先手动裁剪为正方形后再清晰化", "Crop to square before sharpening");
        } else {
            session_.pushUndoSnapshot();
            core::textureAssetEnsureSource(&session_.data_);
            core::sharpenTextureRgba(&session_.data_.pixels, session_.data_.width, session_.data_.height);
            if (!session_.data_.source_pixels.empty() && session_.data_.source_width > 0 &&
                session_.data_.source_height > 0) {
                core::sharpenTextureRgba(&session_.data_.source_pixels, session_.data_.source_width,
                                         session_.data_.source_height);
            }
            if (session_.commitCurrent(ctx_, pick("已清晰化（尺寸未改变）", "Sharpened without resizing"))) {
                session_.rebuildPreviews();
            } else {
                session_.rebuildPreviews();
            }
        }
    }
    cy += 32;
    ui.text(cx, cy, pick("从原始像素重采样，缩小后再放大不会丢失原图细节",
                         "Resampled from original pixels; shrinking then enlarging keeps detail"),
            theme::palette().text_faint, 10, false, cw);
    cy += 20;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    ui.text(cx, cy, pick("选区裁剪（仅正方形）", "Selection Crop (Square Only)"), theme::palette().text, 12, true);
    cy += 18;
    char crop_info[128];
    const int crop_size = std::max(1, static_cast<int>(std::lround(session_.crop_x1_ - session_.crop_x0_)));
    std::snprintf(crop_info, sizeof(crop_info), "%s %dx%d px", pick("选区：", "Region: "), crop_size, crop_size);
    ui.text(cx, cy, crop_info, theme::palette().text_dim, 10, false, cw);
    cy += 16;
    ui.text(cx, cy, pick("在基础颜色预览框上拖动 / 缩放正方形辅助框",
                         "Drag or resize the square frame on Base Color preview"),
            theme::palette().text_faint, 10, false, cw);
    cy += 18;
    const int crop_half = (cw - 6) / 2;
    if (ui.button(kIdCropApply, cx, cy, crop_half, 24, pick("截取选区", "Crop Selection"),
                  session_.cropSelectionChanged() || blocked)) {
        const float width = static_cast<float>(std::max(1, session_.data_.width));
        const float height = static_cast<float>(std::max(1, session_.data_.height));
        const float u0 = session_.crop_x0_ / width;
        const float v0 = session_.crop_y0_ / height;
        const float u1 = session_.crop_x1_ / width;
        const float v1 = session_.crop_y1_ / height;
        session_.pushUndoSnapshot();
        if (!core::cropTextureAsset(&session_.data_, u0, v0, u1, v1)) {
            session_.undo_stack_.pop_back();
            session_.error_ = pick("截取选区失败", "Crop selection failed");
        } else {
            session_.pending_save_ = false;
            session_.resetCropSelection();
            session_.resize_size_field_ = static_cast<float>(std::max(1, session_.data_.width));
            if (session_.commitCurrent(ctx_, pick("已截取选区并保存", "Cropped selection and saved"))) {
                session_.rebuildPreviews();
            } else {
                session_.rebuildPreviews();
            }
        }
    }
    if (ui.button(kIdCropReset, cx + crop_half + 6, cy, cw - crop_half - 6, 24, pick("重置选区", "Reset Region"),
                  false)) {
        session_.resetCropSelection();
    }
    cy += 28;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    ui.text(cx, cy, pick("法线贴图", "Normal Map"), theme::palette().text, 12, true);
    cy += 20;
    ui.text(cx, cy, pick("法线强度", "Normal strength"), theme::palette().text_dim, 10);
    cy += 14;
    ui.slider(kIdStrength, cx, cy, cw, 18, "", &session_.normal_strength_, 0.2f, 4.0f, "", false);
    cy += 24;
    const char* normal_label = session_.data_.hasNormal() ? pick("重新生成法线贴图", "Regenerate Normal Map")
                                                          : pick("自动生成法线贴图", "Generate Normal Map");
    if (ui.button(kIdGenerateNormal, cx, cy, cw, 26, normal_label, false)) {
        if (blocked) {
            session_.error_ = pick("请先手动裁剪为正方形后再生成贴图", "Crop to square before generating maps");
        } else {
            session_.pushUndoSnapshot();
            core::generateNormalMapPixels(session_.data_.pixels.data(), session_.data_.width, session_.data_.height,
                                          session_.normal_strength_, &session_.data_.normal_pixels);
            if (session_.data_.normal_pixels.empty()) {
                session_.undo_stack_.pop_back();
                session_.error_ = pick("法线贴图生成失败", "Normal map generation failed");
            } else if (session_.commitCurrent(ctx_, pick("已生成法线贴图", "Normal map generated"))) {
                session_.rebuildPreviews();
            } else {
                session_.rebuildPreviews();
            }
        }
    }
    cy += 34;
    ui.text(cx, cy,
            session_.data_.hasNormal() ? pick("法线层已生成", "Normal layer ready")
                                       : pick("法线层未生成", "Normal layer not generated"),
            session_.data_.hasNormal() ? theme::palette().accent : theme::palette().text_faint, 10);
    cy += 26;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    ui.text(cx, cy, pick("粗糙度贴图", "Roughness Map"), theme::palette().text, 12, true);
    cy += 20;
    const char* rough_label = session_.data_.hasRoughness()
                                  ? pick("重新生成粗糙度贴图", "Regenerate Roughness Map")
                                  : pick("自动生成粗糙度贴图", "Generate Roughness Map");
    if (ui.button(kIdGenerateRoughness, cx, cy, cw, 26, rough_label, false)) {
        if (blocked) {
            session_.error_ = pick("请先手动裁剪为正方形后再生成贴图", "Crop to square before generating maps");
        } else {
            session_.pushUndoSnapshot();
            core::generateRoughnessMapPixels(session_.data_.pixels.data(), session_.data_.width,
                                             session_.data_.height, &session_.data_.roughness_pixels);
            if (session_.data_.roughness_pixels.empty()) {
                session_.undo_stack_.pop_back();
                session_.error_ = pick("粗糙度贴图生成失败", "Roughness map generation failed");
            } else if (session_.commitCurrent(ctx_, pick("已生成粗糙度贴图", "Roughness map generated"))) {
                session_.rebuildPreviews();
            } else {
                session_.rebuildPreviews();
            }
        }
    }
    cy += 34;
    ui.text(cx, cy,
            session_.data_.hasRoughness() ? pick("粗糙度层已生成", "Roughness layer ready")
                                          : pick("粗糙度层未生成", "Roughness layer not generated"),
            session_.data_.hasRoughness() ? theme::palette().accent : theme::palette().text_faint, 10);
    cy += 24;

    if (!session_.error_.empty()) {
        ui.text(cx, cy, session_.error_.c_str(), theme::palette().warning, 11, false, cw);
        cy += 20;
    }
    if (!session_.status_.empty()) {
        ui.text(cx, cy, session_.status_.c_str(), theme::palette().text_faint, 11, false, cw);
        cy += 20;
    }
    (void)cy;
}

TextureEditorPreviewView::TextureEditorPreviewView(EditorViewContext ctx, TextureEditorSession& session)
    : ctx_(ctx), session_(session) {}

void TextureEditorPreviewView::drawPreviewCard(core::Ui& ui, int x, int y, int w, int h, const char* title,
                                               int image_id, const std::vector<unsigned char>& bgra, int preview_w,
                                               int preview_h, bool available, const char* empty_text,
                                               WorkbenchRect* out_canvas_rect) {
    ui.text(x, y, title, theme::palette().text, 12, true, w);
    const int img_y = y + 20;
    const int img_h = std::max(40, h - 20);
    ui.fill(x, img_y, w, img_h, theme::palette().panel_bg);
    ui.stroke(x, img_y, w, img_h, theme::palette().panel_border);
    ui.blockRect(x, img_y, w, img_h);
    if (available && !bgra.empty() && preview_w > 0 && preview_h > 0) {
        const int side = std::max(1, std::min(w - 2, img_h - 2));
        const int dx = x + (w - side) / 2;
        const int dy = img_y + (img_h - side) / 2;
        ui.drawImage(image_id, dx, dy, side, side, bgra.data(), preview_w, preview_h, session_.preview_version_);
        if (out_canvas_rect) *out_canvas_rect = WorkbenchRect{dx, dy, side, side};
        return;
    }
    if (out_canvas_rect) *out_canvas_rect = WorkbenchRect{0, 0, 0, 0};
    const int tw = ui.textWidth(empty_text, 12);
    ui.text(x + std::max(4, (w - tw) / 2), img_y + std::max(4, (img_h - 17) / 2), empty_text,
            theme::palette().text_faint, 12);
}

void TextureEditorPreviewView::handleCropInput() {
    const WorkbenchRect content_rect = base_crop_content_;
    if (content_rect.w <= 2 || content_rect.h <= 2 || session_.data_.width <= 0 || session_.data_.height <= 0) {
        session_.crop_drag_mode_ = 0;
        return;
    }
    const float image_w = static_cast<float>(session_.data_.width);
    const float image_h = static_cast<float>(session_.data_.height);
    const float scale_x = static_cast<float>(content_rect.w) / image_w;
    const float scale_y = static_cast<float>(content_rect.h) / image_h;
    if (scale_x <= 0.0f || scale_y <= 0.0f) {
        session_.crop_drag_mode_ = 0;
        return;
    }
    const int ix = content_rect.x;
    const int iy = content_rect.y;
    const int mouse_x = ctx_.input.mouse.x;
    const int mouse_y = ctx_.input.mouse.y;
    const bool in_content = mouse_x >= ix && mouse_x < ix + content_rect.w && mouse_y >= iy &&
                            mouse_y < iy + content_rect.h;
    const float mouse_px = std::clamp(static_cast<float>(mouse_x - ix) / scale_x, 0.0f, image_w);
    const float mouse_py = std::clamp(static_cast<float>(mouse_y - iy) / scale_y, 0.0f, image_h);
    auto to_screen_x = [&](float value) {
        return content_rect.x + static_cast<int>(std::lround(value * scale_x));
    };
    auto to_screen_y = [&](float value) {
        return content_rect.y + static_cast<int>(std::lround(value * scale_y));
    };
    const int sx0 = to_screen_x(session_.crop_x0_);
    const int sy0 = to_screen_y(session_.crop_y0_);
    const int sx1 = to_screen_x(session_.crop_x1_);
    const int sy1 = to_screen_y(session_.crop_y1_);
    auto nearPoint = [&](int hx, int hy, int radius) {
        const int dx = mouse_x - hx;
        const int dy = mouse_y - hy;
        return dx * dx + dy * dy <= radius * radius;
    };
    int hover_mode = 0;
    if (in_content) {
        if (nearPoint(sx0, sy0, 8)) hover_mode = 6;
        else if (nearPoint(sx1, sy0, 8)) hover_mode = 7;
        else if (nearPoint(sx0, sy1, 8)) hover_mode = 8;
        else if (nearPoint(sx1, sy1, 8)) hover_mode = 9;
        else if (std::abs(mouse_y - sy0) <= 4 && mouse_x > sx0 && mouse_x < sx1) hover_mode = 4;
        else if (std::abs(mouse_y - sy1) <= 4 && mouse_x > sx0 && mouse_x < sx1) hover_mode = 5;
        else if (std::abs(mouse_x - sx0) <= 4 && mouse_y > sy0 && mouse_y < sy1) hover_mode = 2;
        else if (std::abs(mouse_x - sx1) <= 4 && mouse_y > sy0 && mouse_y < sy1) hover_mode = 3;
        else if (mouse_x >= sx0 && mouse_x < sx1 && mouse_y >= sy0 && mouse_y < sy1) hover_mode = 1;
    }
    if (in_content) ctx_.ui.blockRect(ix, iy, content_rect.w, content_rect.h);
    if (ctx_.input.mouse.left_pressed && hover_mode != 0) {
        session_.crop_drag_mode_ = hover_mode;
        session_.crop_drag_start_x_ = mouse_px;
        session_.crop_drag_start_y_ = mouse_py;
        session_.crop_drag_snap_x0_ = session_.crop_x0_;
        session_.crop_drag_snap_y0_ = session_.crop_y0_;
        session_.crop_drag_snap_x1_ = session_.crop_x1_;
        session_.crop_drag_snap_y1_ = session_.crop_y1_;
    }
    if (!ctx_.input.mouse.left) session_.crop_drag_mode_ = 0;
    if (session_.crop_drag_mode_ != 0 && ctx_.input.mouse.left) {
        const float min_side = std::max(1.0f, std::min(image_w, image_h) * 0.02f);
        if (session_.crop_drag_mode_ == 1) {
            const float dx = mouse_px - session_.crop_drag_start_x_;
            const float dy = mouse_py - session_.crop_drag_start_y_;
            const float side = session_.crop_drag_snap_x1_ - session_.crop_drag_snap_x0_;
            const float new_x0 = std::clamp(session_.crop_drag_snap_x0_ + dx, 0.0f, std::max(0.0f, image_w - side));
            const float new_y0 = std::clamp(session_.crop_drag_snap_y0_ + dy, 0.0f, std::max(0.0f, image_h - side));
            session_.crop_x0_ = new_x0;
            session_.crop_y0_ = new_y0;
            session_.crop_x1_ = new_x0 + side;
            session_.crop_y1_ = new_y0 + side;
        } else if (session_.crop_drag_mode_ >= 2) {
            float x0 = session_.crop_drag_snap_x0_;
            float y0 = session_.crop_drag_snap_y0_;
            float x1 = session_.crop_drag_snap_x1_;
            float y1 = session_.crop_drag_snap_y1_;
            if (session_.crop_drag_mode_ == 6) {
                const float ax = x1;
                const float ay = y1;
                const float max_side = std::max(min_side, std::min(ax, ay));
                const float side = std::clamp(std::max(ax - mouse_px, ay - mouse_py), min_side, max_side);
                x0 = ax - side;
                y0 = ay - side;
            } else if (session_.crop_drag_mode_ == 7) {
                const float ax = x0;
                const float ay = y1;
                const float max_side =
                    std::max(min_side, std::min(std::max(0.0f, image_w - ax), ay));
                const float side = std::clamp(std::max(mouse_px - ax, ay - mouse_py), min_side, max_side);
                x1 = ax + side;
                y0 = ay - side;
            } else if (session_.crop_drag_mode_ == 8) {
                const float ax = x1;
                const float ay = y0;
                const float max_side =
                    std::max(min_side, std::min(ax, std::max(0.0f, image_h - ay)));
                const float side = std::clamp(std::max(ax - mouse_px, mouse_py - ay), min_side, max_side);
                x0 = ax - side;
                y1 = ay + side;
            } else if (session_.crop_drag_mode_ == 9) {
                const float ax = x0;
                const float ay = y0;
                const float max_side = std::max(
                    min_side, std::min(std::max(0.0f, image_w - ax), std::max(0.0f, image_h - ay)));
                const float side = std::clamp(std::max(mouse_px - ax, mouse_py - ay), min_side, max_side);
                x1 = ax + side;
                y1 = ay + side;
            } else if (session_.crop_drag_mode_ == 2) {
                const float ax = x1;
                const float center_y = (y0 + y1) * 0.5f;
                const float max_side = std::max(min_side, std::min(ax, image_h));
                const float side = std::clamp(ax - mouse_px, min_side, max_side);
                x0 = ax - side;
                const float new_y0 = std::clamp(center_y - side * 0.5f, 0.0f, std::max(0.0f, image_h - side));
                y0 = new_y0;
                y1 = new_y0 + side;
            } else if (session_.crop_drag_mode_ == 3) {
                const float ax = x0;
                const float center_y = (y0 + y1) * 0.5f;
                const float max_side = std::max(min_side, std::min(std::max(0.0f, image_w - ax), image_h));
                const float side = std::clamp(mouse_px - ax, min_side, max_side);
                x1 = ax + side;
                const float new_y0 = std::clamp(center_y - side * 0.5f, 0.0f, std::max(0.0f, image_h - side));
                y0 = new_y0;
                y1 = new_y0 + side;
            } else if (session_.crop_drag_mode_ == 4) {
                const float ay = y1;
                const float center_x = (x0 + x1) * 0.5f;
                const float max_side = std::max(min_side, std::min(ay, image_w));
                const float side = std::clamp(ay - mouse_py, min_side, max_side);
                y0 = ay - side;
                const float new_x0 = std::clamp(center_x - side * 0.5f, 0.0f, std::max(0.0f, image_w - side));
                x0 = new_x0;
                x1 = new_x0 + side;
            } else if (session_.crop_drag_mode_ == 5) {
                const float ay = y0;
                const float center_x = (x0 + x1) * 0.5f;
                const float max_side = std::max(min_side, std::min(std::max(0.0f, image_h - ay), image_w));
                const float side = std::clamp(mouse_py - ay, min_side, max_side);
                y1 = ay + side;
                const float new_x0 = std::clamp(center_x - side * 0.5f, 0.0f, std::max(0.0f, image_w - side));
                x0 = new_x0;
                x1 = new_x0 + side;
            }
            if (x1 - x0 < min_side || y1 - y0 < min_side) {
                x0 = session_.crop_drag_snap_x0_;
                y0 = session_.crop_drag_snap_y0_;
                x1 = session_.crop_drag_snap_x1_;
                y1 = session_.crop_drag_snap_y1_;
            }
            session_.crop_x0_ = std::clamp(x0, 0.0f, image_w);
            session_.crop_y0_ = std::clamp(y0, 0.0f, image_h);
            session_.crop_x1_ = std::clamp(x1, 0.0f, image_w);
            session_.crop_y1_ = std::clamp(y1, 0.0f, image_h);
        }
    }
    const int active_mode = session_.crop_drag_mode_ != 0 ? session_.crop_drag_mode_ : hover_mode;
    if (in_content || session_.crop_drag_mode_ != 0) ctx_.ui.setCursorShape(cursorForResizeMode(active_mode));
}

void TextureEditorPreviewView::drawBaseCropOverlay(core::Ui& ui, const WorkbenchRect& content_rect) {
    if (content_rect.w <= 2 || content_rect.h <= 2 || session_.data_.width <= 0 || session_.data_.height <= 0) return;
    const float image_w = static_cast<float>(session_.data_.width);
    const float image_h = static_cast<float>(session_.data_.height);
    const float scale_x = static_cast<float>(content_rect.w) / image_w;
    const float scale_y = static_cast<float>(content_rect.h) / image_h;
    if (scale_x <= 0.0f || scale_y <= 0.0f) return;
    const int ix = content_rect.x;
    const int iy = content_rect.y;
    auto to_screen_x = [&](float value) {
        return content_rect.x + static_cast<int>(std::lround(value * scale_x));
    };
    auto to_screen_y = [&](float value) {
        return content_rect.y + static_cast<int>(std::lround(value * scale_y));
    };
    const int rx0 = to_screen_x(session_.crop_x0_);
    const int ry0 = to_screen_y(session_.crop_y0_);
    const int rx1 = to_screen_x(session_.crop_x1_);
    const int ry1 = to_screen_y(session_.crop_y1_);
    const core::Rgba shade = core::rgba(0, 0, 0, 96);
    ui.fill(ix, iy, content_rect.w, std::max(0, ry0 - iy), shade);
    ui.fill(ix, ry1, content_rect.w, std::max(0, iy + content_rect.h - ry1), shade);
    ui.fill(ix, ry0, std::max(0, rx0 - ix), std::max(0, ry1 - ry0), shade);
    ui.fill(rx1, ry0, std::max(0, ix + content_rect.w - rx1), std::max(0, ry1 - ry0), shade);
    const core::Rgba border = theme::palette().accent;
    ui.stroke(rx0, ry0, std::max(1, rx1 - rx0), std::max(1, ry1 - ry0), border);
    struct CropHandle {
        int x;
        int y;
    };
    const int mid_x = (rx0 + rx1) / 2;
    const int mid_y = (ry0 + ry1) / 2;
    const CropHandle handles[8] = {{rx0, ry0}, {rx1, ry0}, {rx0, ry1}, {rx1, ry1},
                                   {mid_x, ry0}, {mid_x, ry1}, {rx0, mid_y}, {rx1, mid_y}};
    for (const CropHandle& handle : handles) {
        ui.fill(handle.x - 4, handle.y - 4, 8, 8, core::rgba(10, 12, 16, 230));
        ui.fill(handle.x - 3, handle.y - 3, 6, 6, border);
        ui.fill(handle.x - 2, handle.y - 2, 4, 4, core::rgba(250, 252, 255, 230));
    }
}

void TextureEditorPreviewView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.panel(rx, ry, rw, rh);
    const int pad = 12;
    const int gap = 12;
    const int card_w = std::max(80, (rw - pad * 2 - gap * 2) / 3);
    const int card_h = std::min(card_w, std::max(80, rh - pad * 2 - 20));
    const int card_y = ry + pad;
    const char* no_data = pick("无数据", "No data");
    const char* not_generated = pick("未生成", "Not generated");
    WorkbenchRect base_canvas;
    drawPreviewCard(ui, rx + pad, card_y, card_w, card_h, pick("基础颜色", "Base Color"), kPreviewBaseImage,
                    session_.base_preview_, session_.base_w_, session_.base_h_,
                    session_.load_ok_ && !session_.base_preview_.empty(), no_data, &base_canvas);
    drawPreviewCard(ui, rx + pad + card_w + gap, card_y, card_w, card_h, pick("法线贴图", "Normal Map"),
                    kPreviewNormalImage, session_.normal_preview_, session_.normal_w_, session_.normal_h_,
                    session_.load_ok_ && session_.data_.hasNormal(), not_generated);
    drawPreviewCard(ui, rx + pad + (card_w + gap) * 2, card_y, card_w, card_h,
                    pick("粗糙度贴图", "Roughness Map"), kPreviewRoughnessImage, session_.roughness_preview_,
                    session_.roughness_w_, session_.roughness_h_,
                    session_.load_ok_ && session_.data_.hasRoughness(), not_generated);
    if (session_.load_ok_ && base_canvas.w > 0 && session_.data_.width > 0 && session_.data_.height > 0) {
        const float aspect = static_cast<float>(session_.data_.width) / static_cast<float>(session_.data_.height);
        int content_sw = kTexturePreviewCanvas;
        int content_sh = kTexturePreviewCanvas;
        if (aspect >= 1.0f) {
            content_sh =
                std::max(1, static_cast<int>(std::lround(static_cast<float>(kTexturePreviewCanvas) / aspect)));
        } else {
            content_sw =
                std::max(1, static_cast<int>(std::lround(static_cast<float>(kTexturePreviewCanvas) * aspect)));
        }
        const int off_x = (kTexturePreviewCanvas - content_sw) / 2;
        const int off_y = (kTexturePreviewCanvas - content_sh) / 2;
        WorkbenchRect content;
        const float canvas_to_screen = static_cast<float>(base_canvas.w) / static_cast<float>(kTexturePreviewCanvas);
        content.x = base_canvas.x + static_cast<int>(std::lround(off_x * canvas_to_screen));
        content.y = base_canvas.y + static_cast<int>(std::lround(off_y * canvas_to_screen));
        content.w = std::max(1, static_cast<int>(std::lround(content_sw * canvas_to_screen)));
        content.h = std::max(1, static_cast<int>(std::lround(content_sh * canvas_to_screen)));
        base_crop_content_ = content;
        drawBaseCropOverlay(ui, content);
    } else {
        base_crop_content_ = WorkbenchRect{};
    }
}

}  // namespace editor
}  // namespace cec
