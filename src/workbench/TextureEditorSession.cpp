#include "workbench/TextureEditorSession.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>

#include "diagnostics/Log.h"
#include "editor/EditorPorts.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorStatus.h"
#include "editor/TextureService.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_texture_session {

constexpr size_t kMaxHistoryEntries = 12;
constexpr size_t kHistoryBudgetBytes = 192ull * 1024ull * 1024ull;

void buildPreviewBgra(const std::vector<unsigned char>& rgba, int width, int height, core::Rgba background,
                      std::vector<unsigned char>* out_bgra, int* out_width, int* out_height) {
    out_bgra->assign(static_cast<size_t>(kTexturePreviewCanvas) * kTexturePreviewCanvas * 4u, 255u);
    for (size_t i = 0; i < out_bgra->size(); i += 4u) {
        (*out_bgra)[i + 0] = background.b;
        (*out_bgra)[i + 1] = background.g;
        (*out_bgra)[i + 2] = background.r;
        (*out_bgra)[i + 3] = 255u;
    }
    *out_width = kTexturePreviewCanvas;
    *out_height = kTexturePreviewCanvas;
    if (rgba.empty() || width <= 0 || height <= 0) return;
    if (static_cast<size_t>(width) * static_cast<size_t>(height) * 4u > rgba.size()) return;
    const float scale = std::min(static_cast<float>(kTexturePreviewCanvas) / static_cast<float>(width),
                                 static_cast<float>(kTexturePreviewCanvas) / static_cast<float>(height));
    const int dst_w = std::clamp(static_cast<int>(static_cast<float>(width) * scale), 1, kTexturePreviewCanvas);
    const int dst_h = std::clamp(static_cast<int>(static_cast<float>(height) * scale), 1, kTexturePreviewCanvas);
    const int offset_x = (kTexturePreviewCanvas - dst_w) / 2;
    const int offset_y = (kTexturePreviewCanvas - dst_h) / 2;
    for (int y = 0; y < dst_h; ++y) {
        const int sy = std::min(height - 1, (y * height) / dst_h);
        for (int x = 0; x < dst_w; ++x) {
            const int sx = std::min(width - 1, (x * width) / dst_w);
            const unsigned char* src = rgba.data() +
                                       (static_cast<size_t>(sy) * static_cast<size_t>(width) + static_cast<size_t>(sx)) * 4u;
            unsigned char* dst = out_bgra->data() +
                                 (static_cast<size_t>(offset_y + y) * kTexturePreviewCanvas + (offset_x + x)) * 4u;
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

}  // namespace detail_texture_session
using namespace detail_texture_session;

int TextureEditorSession::openForTexture(const EditorViewContext& ctx, const std::string& relative_path) {
    relative_path_ = relative_path;
    display_name_ = textureStem(relative_path);
    name_edit_ = display_name_;
    error_.clear();
    status_.clear();
    pending_save_ = false;
    undo_stack_.clear();
    redo_stack_.clear();
    reloadAsset(ctx);
    resize_size_field_ = static_cast<float>(std::max(1, data_.width));
    resetCropSelection();
    return load_ok_ ? 0 : -1;
}

void TextureEditorSession::openForPendingTexture(const std::string& relative_path, core::TextureAssetData data) {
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

void TextureEditorSession::reloadFromDisk(const EditorViewContext& ctx) {
    if (relative_path_.empty() || !ctx.textures.exists(relative_path_)) return;
    pushUndoSnapshot();
    pending_save_ = false;
    reloadAsset(ctx);
    resize_size_field_ = static_cast<float>(std::max(1, data_.width));
    resetCropSelection();
}

void TextureEditorSession::reloadAsset(const EditorViewContext& ctx) {
    data_ = core::TextureAssetData();
    load_ok_ = ctx.textures.loadAsset(relative_path_, &data_, &error_);
    rebuildPreviews();
}

void TextureEditorSession::rebuildPreviews() {
    const core::Rgba background = theme::palette().panel_bg;
    buildPreviewBgra(data_.pixels, data_.width, data_.height, background, &base_preview_, &base_w_, &base_h_);
    buildPreviewBgra(data_.normal_pixels, data_.width, data_.height, background, &normal_preview_, &normal_w_,
                     &normal_h_);
    buildPreviewBgra(data_.roughness_pixels, data_.width, data_.height, background, &roughness_preview_,
                     &roughness_w_, &roughness_h_);
    ++preview_version_;
}

void TextureEditorSession::onTexturePathRenamed(const std::string& old_path, const std::string& new_path) {
    if (old_path == relative_path_) {
        relative_path_ = new_path;
        display_name_ = textureStem(new_path);
        name_edit_ = display_name_;
    }
}

void TextureEditorSession::resetCropSelection() {
    const float width = static_cast<float>(std::max(1, data_.width));
    const float height = static_cast<float>(std::max(1, data_.height));
    const float side = std::min(width, height);
    crop_x0_ = (width - side) * 0.5f;
    crop_y0_ = (height - side) * 0.5f;
    crop_x1_ = crop_x0_ + side;
    crop_y1_ = crop_y0_ + side;
    crop_drag_mode_ = 0;
}

bool TextureEditorSession::cropSelectionChanged() const {
    if (data_.width <= 0 || data_.height <= 0) return false;
    if (pending_save_) return true;
    if (data_.width != data_.height) return true;
    return crop_x0_ > 0.5f || crop_y0_ > 0.5f || crop_x1_ < static_cast<float>(data_.width) - 0.5f ||
           crop_y1_ < static_cast<float>(data_.height) - 0.5f;
}

bool TextureEditorSession::commitCurrent(const EditorViewContext& ctx, const std::string& success_status) {
    if (!canSaveSquare()) {
        error_ = pick("当前纹理不是正方形，请先手动裁剪为正方形后再保存",
                      "Texture is not square; crop to square before saving");
        return false;
    }
    std::string error;
    if (!ctx.textures.commitAsset(relative_path_, data_, &error)) {
        error_ = error.empty() ? pick("纹理保存失败", "Failed to save texture") : error;
        LOG_FILE_WARN("texture editor save failed: {} ({})", relative_path_, error_);
        return false;
    }
    pending_save_ = false;
    load_ok_ = true;
    error_.clear();
    status_ = success_status;
    if (!status_.empty()) ctx.status.setStatusTransient(status_, 3.0f);
    return true;
}

TextureEditorSession::EditorSnapshot TextureEditorSession::captureSnapshot() const {
    EditorSnapshot snapshot;
    snapshot.data = data_;
    snapshot.relative_path = relative_path_;
    snapshot.display_name = display_name_;
    snapshot.pending_save = pending_save_;
    return snapshot;
}

size_t TextureEditorSession::snapshotBytes(const EditorSnapshot& snapshot) {
    return sizeof(EditorSnapshot) + snapshot.relative_path.size() + snapshot.display_name.size() +
           snapshot.data.pixels.size() + snapshot.data.normal_pixels.size() + snapshot.data.roughness_pixels.size() +
           snapshot.data.source_pixels.size();
}

void TextureEditorSession::trimHistory(std::vector<EditorSnapshot>* stack) {
    if (!stack) return;
    while (stack->size() > kMaxHistoryEntries) stack->erase(stack->begin());
    size_t total = 0;
    for (const EditorSnapshot& entry : *stack) total += snapshotBytes(entry);
    while (stack->size() > 1 && total > kHistoryBudgetBytes) {
        total -= snapshotBytes(stack->front());
        stack->erase(stack->begin());
    }
}

void TextureEditorSession::pushUndoSnapshot() {
    redo_stack_.clear();
    undo_stack_.push_back(captureSnapshot());
    trimHistory(&undo_stack_);
}

void TextureEditorSession::pushRedoSnapshot(EditorSnapshot snapshot) {
    redo_stack_.push_back(std::move(snapshot));
    trimHistory(&redo_stack_);
}

bool TextureEditorSession::restoreSnapshot(const EditorViewContext& ctx, const EditorSnapshot& snapshot) {
    std::string error;
    const bool path_changed = snapshot.relative_path != relative_path_;
    if (path_changed && !snapshot.pending_save && !pending_save_) {
        if (!ctx.textures.renameTexture(relative_path_, textureStem(snapshot.relative_path), &error)) {
            error_ = error.empty() ? pick("撤回重命名失败", "Undo rename failed") : error;
            return false;
        }
    }
    const bool target_pending = snapshot.pending_save;
    if (target_pending) ctx.textures.discardTextureFile(snapshot.relative_path);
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
        if (!ctx.textures.commitAsset(relative_path_, data_, &error)) {
            error_ = error.empty() ? pick("撤回后保存失败", "Failed to save after undo") : error;
            return false;
        }
    }
    error_.clear();
    return true;
}

bool TextureEditorSession::undo(const EditorViewContext& ctx) {
    if (undo_stack_.empty()) {
        status_ = pick("没有可撤回的操作", "Nothing to undo");
        return false;
    }
    EditorSnapshot current = captureSnapshot();
    EditorSnapshot target = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    pushRedoSnapshot(std::move(current));
    if (!restoreSnapshot(ctx, target)) return false;
    status_ = pick("已撤回", "Undone");
    ctx.status.setStatusTransient(status_, 2.0f);
    return true;
}

bool TextureEditorSession::redo(const EditorViewContext& ctx) {
    if (redo_stack_.empty()) {
        status_ = pick("没有可重做的操作", "Nothing to redo");
        return false;
    }
    EditorSnapshot current = captureSnapshot();
    EditorSnapshot target = std::move(redo_stack_.back());
    redo_stack_.pop_back();
    undo_stack_.push_back(std::move(current));
    trimHistory(&undo_stack_);
    if (!restoreSnapshot(ctx, target)) return false;
    status_ = pick("已重做", "Redone");
    ctx.status.setStatusTransient(status_, 2.0f);
    return true;
}

}  // namespace editor
}  // namespace cec
