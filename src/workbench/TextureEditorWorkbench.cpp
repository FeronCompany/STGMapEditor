#include "workbench/TextureEditorWorkbench.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

#include "workbench/TextureEditorViews.h"
#include "diagnostics/Log.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/TextureService.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_texture_editor {
constexpr int kIdBack = 2160000;
constexpr int kIdNameField = 2160001;
constexpr int kIdStrength = 2160002;
constexpr int kIdGenerateNormal = 2160003;
constexpr int kIdGenerateRoughness = 2160004;
constexpr int kIdRename = 2160005;
constexpr int kIdSquareCrop = 2160006;
constexpr int kIdResizeWidth = 2160008;
constexpr int kIdResizeApply = 2160010;
constexpr int kIdCropApply = 2160011;
constexpr int kIdCropReset = 2160012;
constexpr int kIdReimport = 2160013;
constexpr int kIdUndo = 2160014;
constexpr int kIdRedo = 2160015;
constexpr int kIdSharpen = 2160016;
constexpr int kPreviewBaseImage = 2660001;
constexpr int kPreviewNormalImage = 2660002;
constexpr int kPreviewRoughnessImage = 2660003;
constexpr int kPreviewCanvas = 256;
constexpr size_t kMaxHistoryEntries = 12;
constexpr size_t kHistoryBudgetBytes = 192ull * 1024ull * 1024ull;

void buildPreviewBgra(const std::vector<unsigned char>& rgba, int width, int height, core::Rgba background,
                      std::vector<unsigned char>* out_bgra, int* out_width, int* out_height) {
    out_bgra->assign(static_cast<size_t>(kPreviewCanvas) * kPreviewCanvas * 4u, 255u);
    for (size_t i = 0; i < out_bgra->size(); i += 4u) {
        (*out_bgra)[i + 0] = background.b;
        (*out_bgra)[i + 1] = background.g;
        (*out_bgra)[i + 2] = background.r;
        (*out_bgra)[i + 3] = 255u;
    }
    *out_width = kPreviewCanvas;
    *out_height = kPreviewCanvas;
    if (rgba.empty() || width <= 0 || height <= 0) return;
    if (static_cast<size_t>(width) * static_cast<size_t>(height) * 4u > rgba.size()) return;
    const float scale = std::min(static_cast<float>(kPreviewCanvas) / static_cast<float>(width),
                                 static_cast<float>(kPreviewCanvas) / static_cast<float>(height));
    const int dst_w = std::clamp(static_cast<int>(static_cast<float>(width) * scale), 1, kPreviewCanvas);
    const int dst_h = std::clamp(static_cast<int>(static_cast<float>(height) * scale), 1, kPreviewCanvas);
    const int offset_x = (kPreviewCanvas - dst_w) / 2;
    const int offset_y = (kPreviewCanvas - dst_h) / 2;
    for (int y = 0; y < dst_h; ++y) {
        const int sy = std::min(height - 1, (y * height) / dst_h);
        for (int x = 0; x < dst_w; ++x) {
            const int sx = std::min(width - 1, (x * width) / dst_w);
            const unsigned char* src = rgba.data() +
                                       (static_cast<size_t>(sy) * static_cast<size_t>(width) + static_cast<size_t>(sx)) * 4u;
            unsigned char* dst = out_bgra->data() +
                                 (static_cast<size_t>(offset_y + y) * kPreviewCanvas + (offset_x + x)) * 4u;
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = src[3];
        }
    }
}

std::string textureStem(const std::string& relative_path) {
    return std::filesystem::u8path(relative_path).stem().u8string();
}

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
}  // namespace detail_texture_editor
using namespace detail_texture_editor;

TextureEditorWorkbench::TextureEditorWorkbench(EditorContext& ctx) : Workbench(ctx), ctx_(ctx) {
    header_view_ = static_cast<TextureEditorHeaderView*>(addChild(std::make_unique<TextureEditorHeaderView>(*this)));
    side_view_ = static_cast<TextureEditorSideView*>(addChild(std::make_unique<TextureEditorSideView>(*this)));
    preview_view_ = static_cast<TextureEditorPreviewView*>(
        addChild(std::make_unique<TextureEditorPreviewView>(*this)));
}

TextureEditorWorkbench::EditorSnapshot TextureEditorWorkbench::captureSnapshot() const {
    EditorSnapshot snapshot;
    snapshot.data = data_;
    snapshot.relative_path = relative_path_;
    snapshot.display_name = display_name_;
    snapshot.pending_save = pending_save_;
    return snapshot;
}

size_t TextureEditorWorkbench::snapshotBytes(const EditorSnapshot& snapshot) {
    return sizeof(EditorSnapshot) + snapshot.relative_path.size() + snapshot.display_name.size() +
           snapshot.data.pixels.size() + snapshot.data.normal_pixels.size() + snapshot.data.roughness_pixels.size() +
           snapshot.data.source_pixels.size();
}

void TextureEditorWorkbench::trimHistory(std::vector<EditorSnapshot>* stack) {
    if (!stack) return;
    while (stack->size() > kMaxHistoryEntries) stack->erase(stack->begin());
    size_t total = 0;
    for (const EditorSnapshot& entry : *stack) total += snapshotBytes(entry);
    while (stack->size() > 1 && total > kHistoryBudgetBytes) {
        total -= snapshotBytes(stack->front());
        stack->erase(stack->begin());
    }
}

void TextureEditorWorkbench::pushUndoSnapshot() {
    redo_stack_.clear();
    undo_stack_.push_back(captureSnapshot());
    trimHistory(&undo_stack_);
}

void TextureEditorWorkbench::pushRedoSnapshot(EditorSnapshot snapshot) {
    redo_stack_.push_back(std::move(snapshot));
    trimHistory(&redo_stack_);
}

int TextureEditorWorkbench::openForTexture(const std::string& relative_path) {
    relative_path_ = relative_path;
    display_name_ = textureStem(relative_path);
    name_edit_ = display_name_;
    error_.clear();
    status_.clear();
    pending_save_ = false;
    undo_stack_.clear();
    redo_stack_.clear();
    reloadAsset();
    resize_size_field_ = static_cast<float>(std::max(1, data_.width));
    resetCropSelection();
    return load_ok_ ? 0 : -1;
}

void TextureEditorWorkbench::openForPendingTexture(const std::string& relative_path, core::TextureAssetData data) {
    if (!relative_path_.empty() && relative_path_ == relative_path) pushUndoSnapshot();
    relative_path_ = relative_path;
    display_name_ = textureStem(relative_path);
    name_edit_ = display_name_;
    data_ = std::move(data);
    load_ok_ = true;
    pending_save_ = true;
    error_.clear();
    status_ = pick("裁剪模式：请手动裁剪为正方形后保存", "Crop mode: crop to square before saving");
    rebuildPreviews();
    resize_size_field_ = static_cast<float>(std::max(1, data_.width));
    resetCropSelection();
}

void TextureEditorWorkbench::reloadFromDisk() {
    if (relative_path_.empty() || !ctx_.textures.exists(relative_path_)) return;
    pushUndoSnapshot();
    pending_save_ = false;
    reloadAsset();
    resize_size_field_ = static_cast<float>(std::max(1, data_.width));
    resetCropSelection();
}

void TextureEditorWorkbench::reloadAsset() {
    data_ = core::TextureAssetData();
    load_ok_ = ctx_.textures.loadAsset(relative_path_, &data_, &error_);
    rebuildPreviews();
}

void TextureEditorWorkbench::rebuildPreviews() {
    const core::Rgba background = theme::palette().panel_bg;
    buildPreviewBgra(data_.pixels, data_.width, data_.height, background, &base_preview_, &base_w_, &base_h_);
    buildPreviewBgra(data_.normal_pixels, data_.width, data_.height, background, &normal_preview_, &normal_w_,
                     &normal_h_);
    buildPreviewBgra(data_.roughness_pixels, data_.width, data_.height, background, &roughness_preview_,
                     &roughness_w_, &roughness_h_);
    ++preview_version_;
}

void TextureEditorWorkbench::onTexturePathRenamed(const std::string& old_path, const std::string& new_path) {
    if (old_path == relative_path_) {
        relative_path_ = new_path;
        display_name_ = textureStem(new_path);
        name_edit_ = display_name_;
    }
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

void TextureEditorWorkbench::resetCropSelection() {
    const float width = static_cast<float>(std::max(1, data_.width));
    const float height = static_cast<float>(std::max(1, data_.height));
    const float side = std::min(width, height);
    crop_x0_ = (width - side) * 0.5f;
    crop_y0_ = (height - side) * 0.5f;
    crop_x1_ = crop_x0_ + side;
    crop_y1_ = crop_y0_ + side;
    crop_drag_mode_ = 0;
}

bool TextureEditorWorkbench::cropSelectionChanged() const {
    if (data_.width <= 0 || data_.height <= 0) return false;
    if (pending_save_) return true;
    if (data_.width != data_.height) return true;
    return crop_x0_ > 0.5f || crop_y0_ > 0.5f || crop_x1_ < static_cast<float>(data_.width) - 0.5f ||
           crop_y1_ < static_cast<float>(data_.height) - 0.5f;
}

bool TextureEditorWorkbench::commitCurrent(const std::string& success_status) {
    if (!canSaveSquare()) {
        error_ = pick("当前纹理不是正方形，请先手动裁剪为正方形后再保存",
                      "Texture is not square; crop to square before saving");
        return false;
    }
    std::string error;
    if (!ctx_.textures.commitAsset(relative_path_, data_, &error)) {
        error_ = error.empty() ? pick("纹理保存失败", "Failed to save texture") : error;
        LOG_FILE_WARN("texture editor save failed: {} ({})", relative_path_, error_);
        return false;
    }
    pending_save_ = false;
    load_ok_ = true;
    error_.clear();
    status_ = success_status;
    if (!status_.empty()) ctx_.status.setStatusTransient(status_, 3.0f);
    return true;
}

bool TextureEditorWorkbench::restoreSnapshot(const EditorSnapshot& snapshot) {
    std::string error;
    const bool path_changed = snapshot.relative_path != relative_path_;
    if (path_changed && !snapshot.pending_save && !pending_save_) {
        if (!ctx_.textures.renameTexture(relative_path_, textureStem(snapshot.relative_path), &error)) {
            error_ = error.empty() ? pick("撤回重命名失败", "Undo rename failed") : error;
            return false;
        }
    }
    const bool target_pending = snapshot.pending_save;
    if (target_pending) ctx_.textures.discardTextureFile(snapshot.relative_path);
    data_ = snapshot.data;
    relative_path_ = snapshot.relative_path;
    display_name_ = snapshot.display_name.empty() ? textureStem(relative_path_) : snapshot.display_name;
    name_edit_ = display_name_;
    pending_save_ = target_pending;
    load_ok_ = true;
    rebuildPreviews();
    resize_size_field_ = static_cast<float>(std::max(1, data_.width));
    resetCropSelection();
    if (!target_pending) {
        if (!ctx_.textures.commitAsset(relative_path_, data_, &error)) {
            error_ = error.empty() ? pick("撤回后保存失败", "Failed to save after undo") : error;
            return false;
        }
    }
    error_.clear();
    return true;
}

bool TextureEditorWorkbench::undo() {
    if (undo_stack_.empty()) {
        status_ = pick("没有可撤回的操作", "Nothing to undo");
        return false;
    }
    EditorSnapshot current = captureSnapshot();
    EditorSnapshot target = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    pushRedoSnapshot(std::move(current));
    if (!restoreSnapshot(target)) return false;
    status_ = pick("已撤回", "Undone");
    ctx_.status.setStatusTransient(status_, 2.0f);
    return true;
}

bool TextureEditorWorkbench::redo() {
    if (redo_stack_.empty()) {
        status_ = pick("没有可重做的操作", "Nothing to redo");
        return false;
    }
    EditorSnapshot current = captureSnapshot();
    EditorSnapshot target = std::move(redo_stack_.back());
    redo_stack_.pop_back();
    undo_stack_.push_back(std::move(current));
    trimHistory(&undo_stack_);
    if (!restoreSnapshot(target)) return false;
    status_ = pick("已重做", "Redone");
    ctx_.status.setStatusTransient(status_, 2.0f);
    return true;
}

void TextureEditorWorkbench::handleInput() {
    if (!visible || relative_path_.empty()) return;
    const core::InputState& input = ctx_.input;
    const bool editing = ctx_.ui.isEditingText();
    const bool redo_pressed = !editing && input.ctrl && (input.key_pressed['Y'] || (input.shift && input.key_pressed['Z']));
    if (redo_pressed) redo();
    if (editing) return;
    handleBaseCropInteraction(ctx_.ui, base_crop_content_);
}

void TextureEditorWorkbench::drawHeader(core::Ui& ui) {
    const WorkbenchRect& r = header_rect_;
    ui.fill(r.x, r.y, r.w, r.h, theme::palette().bar_bg);
    ui.fill(r.x, r.y + r.h - 1, r.w, 1, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);
    std::string title = std::string(pick("纹理编辑器", "Texture Editor")) + " · " +
                        (display_name_.empty() ? relative_path_ : display_name_);
    if (pending_save_) title += pick("（待裁剪为正方形）", " (Crop to square)");
    ui.text(r.x + 16, r.y + 4, title.c_str(), theme::palette().text, 15, true);
    char info[160];
    std::snprintf(info, sizeof(info), "%s  %dx%d  RGBA8", relative_path_.c_str(), data_.width, data_.height);
    ui.text(r.x + 17, r.y + 25, info, theme::palette().text_faint, 11, false, std::max(100, r.w - 480));

    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    const int back_x = r.x + r.w - bw - 12;
    if (ui.button(kIdBack, back_x, r.y + (r.h - 28) / 2, bw, 28, back_label.c_str(), false)) {
        ctx_.workbenches.returnToMainWorkbench();
    }
    const std::string reimport_label = pick("重新导入", "Reimport");
    const int rw = std::max(96, ui.textWidth(reimport_label.c_str(), 13) + 28);
    const int reimport_x = back_x - rw - 8;
    if (ui.button(kIdReimport, reimport_x, r.y + (r.h - 28) / 2, rw, 28, reimport_label.c_str(), false)) {
        ctx_.dialogs.openTextureReimport(relative_path_);
    }
    const std::string undo_label = pick("撤销", "Undo");
    const std::string redo_label = pick("重做", "Redo");
    const int undo_w = std::max(68, ui.textWidth(undo_label.c_str(), 12) + 24);
    const int redo_w = std::max(68, ui.textWidth(redo_label.c_str(), 12) + 24);
    const int redo_x = reimport_x - redo_w - 8;
    const int undo_x = redo_x - undo_w - 6;
    if (ui.button(kIdUndo, undo_x, r.y + (r.h - 28) / 2, undo_w, 28, undo_label.c_str(), false)) undo();
    if (ui.button(kIdRedo, redo_x, r.y + (r.h - 28) / 2, redo_w, 28, redo_label.c_str(), false)) redo();
}

void TextureEditorWorkbench::drawSidePanel(core::Ui& ui) {
    const WorkbenchRect& r = side_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    int cy = r.y + 10;
    ui.header(cx, cy, cw, pick("纹理属性", "Texture"));
    cy += 24;

    const bool blocked = editBlocked();
    ui.text(cx, cy, pick("纹理名称", "Texture name"), theme::palette().text_dim, 10);
    cy += 14;
    const int rename_w = 88;
    ui.textField(kIdNameField, cx, cy, std::max(80, cw - rename_w - 6), 22, &name_edit_);
    if (ui.button(kIdRename, cx + cw - rename_w, cy, rename_w, 22, pick("重命名", "Rename"),
                  name_edit_ != display_name_)) {
        if (blocked) {
            error_ = pick("裁剪模式下请先裁剪为正方形后再重命名",
                          "Crop mode: crop to square before renaming");
        } else if (!name_edit_.empty() && name_edit_ != display_name_) {
            pushUndoSnapshot();
            std::string error;
            if (ctx_.textures.renameTexture(relative_path_, name_edit_, &error)) {
                error_.clear();
                status_ = pick("已重命名，下游引用已更新", "Renamed and references updated");
                ctx_.status.setStatusTransient(status_, 3.0f);
            } else {
                undo_stack_.pop_back();
                name_edit_ = display_name_;
                error_ = error.empty() ? pick("重命名失败", "Rename failed") : error;
            }
        }
    }
    cy += 28;
    ui.text(cx, cy, (std::string(pick("文件：", "File: ")) + relative_path_).c_str(), theme::palette().text_dim, 10, false,
            cw);
    cy += 18;
    const int source_w = data_.source_width > 0 ? data_.source_width : data_.width;
    const int source_h = data_.source_height > 0 ? data_.source_height : data_.height;
    char dims[160];
    std::snprintf(dims, sizeof(dims), "%s %dx%d  %s", pick("当前尺寸：", "Size: "), data_.width, data_.height,
                  core::textureAssetExtension());
    ui.text(cx, cy, dims, theme::palette().text_dim, 10, false, cw);
    cy += 16;
    std::snprintf(dims, sizeof(dims), "%s %dx%d", pick("原始尺寸：", "Original: "), source_w, source_h);
    ui.text(cx, cy, dims, theme::palette().text_dim, 10, false, cw);
    cy += 22;
    if (blocked) {
        ui.text(cx, cy,
                pending_save_ ? pick("裁剪模式：请手动裁剪为正方形后才能保存",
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
            pushUndoSnapshot();
            if (!core::makeTextureSquare(&data_, true)) {
                undo_stack_.pop_back();
                error_ = pick("裁剪失败", "Crop failed");
            } else {
                pending_save_ = false;
                resetCropSelection();
                resize_size_field_ = static_cast<float>(std::max(1, data_.width));
                if (commitCurrent(pick("已裁剪为正方形并保存", "Cropped to square and saved"))) {
                    rebuildPreviews();
                } else {
                    rebuildPreviews();
                }
            }
        }
        cy += 28;
        ui.text(cx, cy, pick("也可在右侧基础颜色框上框选正方形区域后截取",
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
    ui.numberField(kIdResizeWidth, cx, cy, cw, &resize_size_field_, 1.0f, 8192.0f);
    cy += 24;
    const int resize_half = (cw - 6) / 2;
    if (ui.button(kIdResizeApply, cx, cy, resize_half, 26, pick("应用尺寸", "Apply Size"), false)) {
        if (blocked) {
            error_ = pick("请先手动裁剪为正方形后再调整大小",
                          "Crop to square before resizing");
        } else {
            const int size = std::clamp(static_cast<int>(std::lround(resize_size_field_)), 1, 8192);
            resize_size_field_ = static_cast<float>(size);
            pushUndoSnapshot();
            if (!core::resizeTextureAsset(&data_, size, size)) {
                undo_stack_.pop_back();
                error_ = pick("尺寸调整失败", "Resize failed");
            } else {
                resetCropSelection();
                const std::string message = std::string(pick("已调整尺寸为 ", "Resized to ")) +
                                            std::to_string(size) + "x" + std::to_string(size);
                if (commitCurrent(message)) {
                    rebuildPreviews();
                } else {
                    rebuildPreviews();
                }
            }
        }
    }
    if (ui.button(kIdSharpen, cx + resize_half + 6, cy, cw - resize_half - 6, 26, pick("清晰化", "Sharpen"),
                  false)) {
        if (blocked) {
            error_ = pick("请先手动裁剪为正方形后再清晰化", "Crop to square before sharpening");
        } else {
            pushUndoSnapshot();
            core::textureAssetEnsureSource(&data_);
            core::sharpenTextureRgba(&data_.pixels, data_.width, data_.height);
            if (!data_.source_pixels.empty() && data_.source_width > 0 && data_.source_height > 0) {
                core::sharpenTextureRgba(&data_.source_pixels, data_.source_width, data_.source_height);
            }
            if (commitCurrent(pick("已清晰化（尺寸未改变）", "Sharpened without resizing"))) {
                rebuildPreviews();
            } else {
                rebuildPreviews();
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
    const int crop_size = std::max(1, static_cast<int>(std::lround(crop_x1_ - crop_x0_)));
    std::snprintf(crop_info, sizeof(crop_info), "%s %dx%d px", pick("选区：", "Region: "), crop_size, crop_size);
    ui.text(cx, cy, crop_info, theme::palette().text_dim, 10, false, cw);
    cy += 16;
    ui.text(cx, cy, pick("在基础颜色预览框上拖动 / 缩放正方形辅助框",
                         "Drag or resize the square frame on Base Color preview"),
            theme::palette().text_faint, 10, false, cw);
    cy += 18;
    const int crop_half = (cw - 6) / 2;
    if (ui.button(kIdCropApply, cx, cy, crop_half, 24, pick("截取选区", "Crop Selection"),
                  cropSelectionChanged() || blocked)) {
        const float width = static_cast<float>(std::max(1, data_.width));
        const float height = static_cast<float>(std::max(1, data_.height));
        const float u0 = crop_x0_ / width;
        const float v0 = crop_y0_ / height;
        const float u1 = crop_x1_ / width;
        const float v1 = crop_y1_ / height;
        pushUndoSnapshot();
        if (!core::cropTextureAsset(&data_, u0, v0, u1, v1)) {
            undo_stack_.pop_back();
            error_ = pick("截取选区失败", "Crop selection failed");
        } else {
            pending_save_ = false;
            resetCropSelection();
            resize_size_field_ = static_cast<float>(std::max(1, data_.width));
            if (commitCurrent(pick("已截取选区并保存", "Cropped selection and saved"))) {
                rebuildPreviews();
            } else {
                rebuildPreviews();
            }
        }
    }
    if (ui.button(kIdCropReset, cx + crop_half + 6, cy, cw - crop_half - 6, 24, pick("重置选区", "Reset Region"),
                  false)) {
        resetCropSelection();
    }
    cy += 28;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    ui.text(cx, cy, pick("法线贴图", "Normal Map"), theme::palette().text, 12, true);
    cy += 20;
    ui.text(cx, cy, pick("法线强度", "Normal strength"), theme::palette().text_dim, 10);
    cy += 14;
    ui.slider(kIdStrength, cx, cy, cw, 18, "", &normal_strength_, 0.2f, 4.0f, "", false);
    cy += 24;
    const char* normal_label = data_.hasNormal() ? pick("重新生成法线贴图", "Regenerate Normal Map")
                                                 : pick("自动生成法线贴图", "Generate Normal Map");
    if (ui.button(kIdGenerateNormal, cx, cy, cw, 26, normal_label, false)) {
        if (blocked) {
            error_ = pick("请先手动裁剪为正方形后再生成贴图",
                          "Crop to square before generating maps");
        } else {
            pushUndoSnapshot();
            core::generateNormalMapPixels(data_.pixels.data(), data_.width, data_.height, normal_strength_,
                                          &data_.normal_pixels);
            if (data_.normal_pixels.empty()) {
                undo_stack_.pop_back();
                error_ = pick("法线贴图生成失败", "Normal map generation failed");
            } else if (commitCurrent(pick("已生成法线贴图", "Normal map generated"))) {
                rebuildPreviews();
            } else {
                rebuildPreviews();
            }
        }
    }
    cy += 34;
    ui.text(cx, cy, data_.hasNormal() ? pick("法线层已生成", "Normal layer ready")
                                      : pick("法线层未生成", "Normal layer not generated"),
            data_.hasNormal() ? theme::palette().accent : theme::palette().text_faint, 10);
    cy += 26;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    ui.text(cx, cy, pick("粗糙度贴图", "Roughness Map"), theme::palette().text, 12, true);
    cy += 20;
    const char* rough_label = data_.hasRoughness() ? pick("重新生成粗糙度贴图", "Regenerate Roughness Map")
                                                   : pick("自动生成粗糙度贴图", "Generate Roughness Map");
    if (ui.button(kIdGenerateRoughness, cx, cy, cw, 26, rough_label, false)) {
        if (blocked) {
            error_ = pick("请先手动裁剪为正方形后再生成贴图",
                          "Crop to square before generating maps");
        } else {
            pushUndoSnapshot();
            core::generateRoughnessMapPixels(data_.pixels.data(), data_.width, data_.height,
                                             &data_.roughness_pixels);
            if (data_.roughness_pixels.empty()) {
                undo_stack_.pop_back();
                error_ = pick("粗糙度贴图生成失败", "Roughness map generation failed");
            } else if (commitCurrent(pick("已生成粗糙度贴图", "Roughness map generated"))) {
                rebuildPreviews();
            } else {
                rebuildPreviews();
            }
        }
    }
    cy += 34;
    ui.text(cx, cy, data_.hasRoughness() ? pick("粗糙度层已生成", "Roughness layer ready")
                                         : pick("粗糙度层未生成", "Roughness layer not generated"),
            data_.hasRoughness() ? theme::palette().accent : theme::palette().text_faint, 10);
    cy += 24;

    if (!error_.empty()) {
        ui.text(cx, cy, error_.c_str(), theme::palette().warning, 11, false, cw);
        cy += 20;
    }
    if (!status_.empty()) {
        ui.text(cx, cy, status_.c_str(), theme::palette().text_faint, 11, false, cw);
        cy += 20;
    }
    (void)cy;
}

void TextureEditorWorkbench::drawPreviewCard(core::Ui& ui, int x, int y, int w, int h, const char* title, int image_id,
                                             const std::vector<unsigned char>& bgra, int preview_w, int preview_h,
                                             bool available, const char* empty_text,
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
        ui.drawImage(image_id, dx, dy, side, side, bgra.data(), preview_w, preview_h, preview_version_);
        if (out_canvas_rect) *out_canvas_rect = WorkbenchRect{dx, dy, side, side};
        return;
    }
    if (out_canvas_rect) *out_canvas_rect = WorkbenchRect{0, 0, 0, 0};
    const int tw = ui.textWidth(empty_text, 12);
    ui.text(x + std::max(4, (w - tw) / 2), img_y + std::max(4, (img_h - 17) / 2), empty_text,
            theme::palette().text_faint, 12);
}

void TextureEditorWorkbench::handleBaseCropInteraction(core::Ui& ui, const WorkbenchRect& content_rect) {
    if (content_rect.w <= 2 || content_rect.h <= 2 || data_.width <= 0 || data_.height <= 0) {
        crop_drag_mode_ = 0;
        return;
    }
    const float image_w = static_cast<float>(data_.width);
    const float image_h = static_cast<float>(data_.height);
    const float scale_x = static_cast<float>(content_rect.w) / image_w;
    const float scale_y = static_cast<float>(content_rect.h) / image_h;
    if (scale_x <= 0.0f || scale_y <= 0.0f) {
        crop_drag_mode_ = 0;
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
    const int sx0 = to_screen_x(crop_x0_);
    const int sy0 = to_screen_y(crop_y0_);
    const int sx1 = to_screen_x(crop_x1_);
    const int sy1 = to_screen_y(crop_y1_);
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
    if (in_content) ui.blockRect(ix, iy, content_rect.w, content_rect.h);
    if (ctx_.input.mouse.left_pressed && hover_mode != 0) {
        crop_drag_mode_ = hover_mode;
        crop_drag_start_x_ = mouse_px;
        crop_drag_start_y_ = mouse_py;
        crop_drag_snap_x0_ = crop_x0_;
        crop_drag_snap_y0_ = crop_y0_;
        crop_drag_snap_x1_ = crop_x1_;
        crop_drag_snap_y1_ = crop_y1_;
    }
    if (!ctx_.input.mouse.left) crop_drag_mode_ = 0;
    if (crop_drag_mode_ != 0 && ctx_.input.mouse.left) {
        const float min_side = std::max(1.0f, std::min(image_w, image_h) * 0.02f);
        if (crop_drag_mode_ == 1) {
            const float dx = mouse_px - crop_drag_start_x_;
            const float dy = mouse_py - crop_drag_start_y_;
            const float side = crop_drag_snap_x1_ - crop_drag_snap_x0_;
            const float new_x0 = std::clamp(crop_drag_snap_x0_ + dx, 0.0f, std::max(0.0f, image_w - side));
            const float new_y0 = std::clamp(crop_drag_snap_y0_ + dy, 0.0f, std::max(0.0f, image_h - side));
            crop_x0_ = new_x0;
            crop_y0_ = new_y0;
            crop_x1_ = new_x0 + side;
            crop_y1_ = new_y0 + side;
        } else if (crop_drag_mode_ >= 2) {
            float x0 = crop_drag_snap_x0_;
            float y0 = crop_drag_snap_y0_;
            float x1 = crop_drag_snap_x1_;
            float y1 = crop_drag_snap_y1_;
            if (crop_drag_mode_ == 6) {
                const float ax = x1;
                const float ay = y1;
                const float max_side = std::max(min_side, std::min(ax, ay));
                const float side = std::clamp(std::max(ax - mouse_px, ay - mouse_py), min_side, max_side);
                x0 = ax - side;
                y0 = ay - side;
            } else if (crop_drag_mode_ == 7) {
                const float ax = x0;
                const float ay = y1;
                const float max_side = std::max(min_side, std::min(std::max(0.0f, image_w - ax), ay));
                const float side = std::clamp(std::max(mouse_px - ax, ay - mouse_py), min_side, max_side);
                x1 = ax + side;
                y0 = ay - side;
            } else if (crop_drag_mode_ == 8) {
                const float ax = x1;
                const float ay = y0;
                const float max_side = std::max(min_side, std::min(ax, std::max(0.0f, image_h - ay)));
                const float side = std::clamp(std::max(ax - mouse_px, mouse_py - ay), min_side, max_side);
                x0 = ax - side;
                y1 = ay + side;
            } else if (crop_drag_mode_ == 9) {
                const float ax = x0;
                const float ay = y0;
                const float max_side = std::max(
                    min_side, std::min(std::max(0.0f, image_w - ax), std::max(0.0f, image_h - ay)));
                const float side = std::clamp(std::max(mouse_px - ax, mouse_py - ay), min_side, max_side);
                x1 = ax + side;
                y1 = ay + side;
            } else if (crop_drag_mode_ == 2) {
                const float ax = x1;
                const float center_y = (y0 + y1) * 0.5f;
                const float max_side = std::max(min_side, std::min(ax, image_h));
                const float side = std::clamp(ax - mouse_px, min_side, max_side);
                x0 = ax - side;
                const float new_y0 = std::clamp(center_y - side * 0.5f, 0.0f, std::max(0.0f, image_h - side));
                y0 = new_y0;
                y1 = new_y0 + side;
            } else if (crop_drag_mode_ == 3) {
                const float ax = x0;
                const float center_y = (y0 + y1) * 0.5f;
                const float max_side = std::max(min_side, std::min(std::max(0.0f, image_w - ax), image_h));
                const float side = std::clamp(mouse_px - ax, min_side, max_side);
                x1 = ax + side;
                const float new_y0 = std::clamp(center_y - side * 0.5f, 0.0f, std::max(0.0f, image_h - side));
                y0 = new_y0;
                y1 = new_y0 + side;
            } else if (crop_drag_mode_ == 4) {
                const float ay = y1;
                const float center_x = (x0 + x1) * 0.5f;
                const float max_side = std::max(min_side, std::min(ay, image_w));
                const float side = std::clamp(ay - mouse_py, min_side, max_side);
                y0 = ay - side;
                const float new_x0 = std::clamp(center_x - side * 0.5f, 0.0f, std::max(0.0f, image_w - side));
                x0 = new_x0;
                x1 = new_x0 + side;
            } else if (crop_drag_mode_ == 5) {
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
                x0 = crop_drag_snap_x0_;
                y0 = crop_drag_snap_y0_;
                x1 = crop_drag_snap_x1_;
                y1 = crop_drag_snap_y1_;
            }
            crop_x0_ = std::clamp(x0, 0.0f, image_w);
            crop_y0_ = std::clamp(y0, 0.0f, image_h);
            crop_x1_ = std::clamp(x1, 0.0f, image_w);
            crop_y1_ = std::clamp(y1, 0.0f, image_h);
        }
    }
    const int active_mode = crop_drag_mode_ != 0 ? crop_drag_mode_ : hover_mode;
    if (in_content || crop_drag_mode_ != 0) ui.setCursorShape(cursorForResizeMode(active_mode));
}

void TextureEditorWorkbench::drawBaseCropOverlay(core::Ui& ui, const WorkbenchRect& content_rect) {
    if (content_rect.w <= 2 || content_rect.h <= 2 || data_.width <= 0 || data_.height <= 0) return;
    const float image_w = static_cast<float>(data_.width);
    const float image_h = static_cast<float>(data_.height);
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
    const int rx0 = to_screen_x(crop_x0_);
    const int ry0 = to_screen_y(crop_y0_);
    const int rx1 = to_screen_x(crop_x1_);
    const int ry1 = to_screen_y(crop_y1_);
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

void TextureEditorWorkbench::drawPreviews(core::Ui& ui) {
    const WorkbenchRect& r = preview_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    const int pad = 12;
    const int gap = 12;
    const int card_w = std::max(80, (r.w - pad * 2 - gap * 2) / 3);
    const int card_h = std::min(card_w, std::max(80, r.h - pad * 2 - 20));
    const int card_y = r.y + pad;
    const char* no_data = pick("无数据", "No data");
    const char* not_generated = pick("未生成", "Not generated");
    WorkbenchRect base_canvas;
    drawPreviewCard(ui, r.x + pad, card_y, card_w, card_h, pick("基础颜色", "Base Color"), kPreviewBaseImage,
                    base_preview_, base_w_, base_h_, load_ok_ && !base_preview_.empty(), no_data, &base_canvas);
    drawPreviewCard(ui, r.x + pad + card_w + gap, card_y, card_w, card_h, pick("法线贴图", "Normal Map"),
                    kPreviewNormalImage, normal_preview_, normal_w_, normal_h_, load_ok_ && data_.hasNormal(),
                    not_generated);
    drawPreviewCard(ui, r.x + pad + (card_w + gap) * 2, card_y, card_w, card_h, pick("粗糙度贴图", "Roughness Map"),
                    kPreviewRoughnessImage, roughness_preview_, roughness_w_, roughness_h_,
                    load_ok_ && data_.hasRoughness(), not_generated);
    if (load_ok_ && base_canvas.w > 0 && data_.width > 0 && data_.height > 0) {
        const float aspect = static_cast<float>(data_.width) / static_cast<float>(data_.height);
        int content_sw = kPreviewCanvas;
        int content_sh = kPreviewCanvas;
        if (aspect >= 1.0f) {
            content_sh = std::max(1, static_cast<int>(std::lround(static_cast<float>(kPreviewCanvas) / aspect)));
        } else {
            content_sw = std::max(1, static_cast<int>(std::lround(static_cast<float>(kPreviewCanvas) * aspect)));
        }
        const int off_x = (kPreviewCanvas - content_sw) / 2;
        const int off_y = (kPreviewCanvas - content_sh) / 2;
        WorkbenchRect content;
        const float canvas_to_screen = static_cast<float>(base_canvas.w) / static_cast<float>(kPreviewCanvas);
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

void TextureEditorWorkbench::drawSelf(core::Ui& ui) {
    if (relative_path_.empty()) return;
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const int body_y = header_rect_.y + header_rect_.h;
    ui.fill(0, body_y, screen_w, std::max(0, screen_h - body_y), theme::palette().panel_bg);
}

}  // namespace editor
}  // namespace cec
