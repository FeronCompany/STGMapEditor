#include "workbench/TextureEditorWorkbench.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>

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
constexpr int kPreviewBaseImage = 2660001;
constexpr int kPreviewNormalImage = 2660002;
constexpr int kPreviewRoughnessImage = 2660003;
constexpr int kPreviewCanvas = 256;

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
}  // namespace detail_texture_editor
using namespace detail_texture_editor;

TextureEditorWorkbench::TextureEditorWorkbench(EditorContext& ctx) : Workbench(ctx), ctx_(ctx) {}

int TextureEditorWorkbench::openForTexture(const std::string& relative_path) {
    relative_path_ = relative_path;
    display_name_ = textureStem(relative_path);
    name_edit_ = display_name_;
    error_.clear();
    status_.clear();
    reloadAsset();
    return load_ok_ ? 0 : -1;
}

void TextureEditorWorkbench::reloadAsset() {
    data_ = core::TextureAssetData();
    load_ok_ = ctx_.textures.loadAsset(relative_path_, &data_, &error_);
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
        reloadAsset();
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
}

void TextureEditorWorkbench::drawHeader(core::Ui& ui) {
    const WorkbenchRect& r = header_rect_;
    ui.fill(r.x, r.y, r.w, r.h, theme::palette().bar_bg);
    ui.fill(r.x, r.y + r.h - 1, r.w, 1, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const std::string title = std::string(pick("纹理编辑器", "Texture Editor")) + " · " +
                              (display_name_.empty() ? relative_path_ : display_name_);
    ui.text(r.x + 16, r.y + 4, title.c_str(), theme::palette().text, 15, true);
    char info[160];
    std::snprintf(info, sizeof(info), "%s  %dx%d  RGBA8", relative_path_.c_str(), data_.width, data_.height);
    ui.text(r.x + 17, r.y + 25, info, theme::palette().text_faint, 11, false, std::max(100, r.w - 260));
    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    if (ui.button(kIdBack, r.x + r.w - bw - 12, r.y + (r.h - 28) / 2, bw, 28, back_label.c_str(), false)) {
        ctx_.workbenches.returnToMainWorkbench();
    }
}

void TextureEditorWorkbench::drawSidePanel(core::Ui& ui) {
    const WorkbenchRect& r = side_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    int cy = r.y + 10;
    ui.header(cx, cy, cw, pick("纹理属性", "Texture"));
    cy += 24;

    ui.text(cx, cy, pick("纹理名称", "Texture name"), theme::palette().text_dim, 10);
    cy += 14;
    const int rename_w = 88;
    ui.textField(kIdNameField, cx, cy, std::max(80, cw - rename_w - 6), 22, &name_edit_);
    if (ui.button(kIdRename, cx + cw - rename_w, cy, rename_w, 22, pick("重命名", "Rename"), false)) {
        if (!name_edit_.empty() && name_edit_ != display_name_) {
            std::string error;
            if (ctx_.textures.renameTexture(relative_path_, name_edit_, &error)) {
                error_.clear();
                status_ = pick("已重命名，下游引用已更新", "Renamed and references updated");
                ctx_.status.setStatusTransient(status_, 3.0f);
            } else {
                name_edit_ = display_name_;
                error_ = error.empty() ? pick("重命名失败", "Rename failed") : error;
            }
        }
    }
    cy += 28;
    ui.text(cx, cy, (std::string(pick("文件：", "File: ")) + relative_path_).c_str(), theme::palette().text_dim, 10, false,
            cw);
    cy += 18;
    char dims[96];
    std::snprintf(dims, sizeof(dims), "%dx%d  %s", data_.width, data_.height, core::textureAssetExtension());
    ui.text(cx, cy, (std::string(pick("格式：", "Format: ")) + dims).c_str(), theme::palette().text_dim, 10);
    cy += 24;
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
        std::string error;
        if (ctx_.textures.generateNormalMap(relative_path_, normal_strength_, &error)) {
            reloadAsset();
            error_.clear();
            status_ = pick("已生成法线贴图", "Normal map generated");
            ctx_.status.setStatusTransient(status_, 3.0f);
        } else {
            error_ = error.empty() ? pick("法线贴图生成失败", "Normal map generation failed") : error;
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
        std::string error;
        if (ctx_.textures.generateRoughnessMap(relative_path_, &error)) {
            reloadAsset();
            error_.clear();
            status_ = pick("已生成粗糙度贴图", "Roughness map generated");
            ctx_.status.setStatusTransient(status_, 3.0f);
        } else {
            error_ = error.empty() ? pick("粗糙度贴图生成失败", "Roughness map generation failed") : error;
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
                                             bool available, const char* empty_text) {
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
    } else {
        const int tw = ui.textWidth(empty_text, 12);
        ui.text(x + std::max(4, (w - tw) / 2), img_y + std::max(4, (img_h - 17) / 2), empty_text,
                theme::palette().text_faint, 12);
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
    drawPreviewCard(ui, r.x + pad, card_y, card_w, card_h, pick("基础颜色", "Base Color"), kPreviewBaseImage,
                    base_preview_, base_w_, base_h_, load_ok_ && !base_preview_.empty(), no_data);
    drawPreviewCard(ui, r.x + pad + card_w + gap, card_y, card_w, card_h, pick("法线贴图", "Normal Map"),
                    kPreviewNormalImage, normal_preview_, normal_w_, normal_h_, load_ok_ && data_.hasNormal(),
                    not_generated);
    drawPreviewCard(ui, r.x + pad + (card_w + gap) * 2, card_y, card_w, card_h, pick("粗糙度贴图", "Roughness Map"),
                    kPreviewRoughnessImage, roughness_preview_, roughness_w_, roughness_h_,
                    load_ok_ && data_.hasRoughness(), not_generated);
}

void TextureEditorWorkbench::drawSelf(core::Ui& ui) {
    if (relative_path_.empty()) return;
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const int body_y = header_rect_.y + header_rect_.h;
    ui.fill(0, body_y, screen_w, std::max(0, screen_h - body_y), theme::palette().panel_bg);
    drawHeader(ui);
    drawSidePanel(ui);
    drawPreviews(ui);
}

}  // namespace editor
}  // namespace cec
