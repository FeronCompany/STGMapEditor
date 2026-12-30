#include "panels/TextureBrowserView.h"

#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "editor/EditorContext.h"
#include "editor/EditorStatus.h"
#include "editor/TextureService.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"
#include "ui/UiScroll.h"

namespace cec {
namespace editor {

namespace detail_texturebrowserview {
constexpr int kRowIdBase = 2140400;
constexpr int kDeleteId = 2140430;
}  // namespace detail_texturebrowserview
using namespace detail_texturebrowserview;

TextureBrowserView::TextureBrowserView(EditorContext& ctx) : ctx_(ctx) {
    thumbnails_ = std::make_unique<AssetThumbnailService>();
    thumbnails_->bindContext(ctx_);
}

void TextureBrowserView::refreshRows() {
    rows_.clear();
    std::set<std::string> live_paths;
    const std::string root = ctx_.textures.textureResourceDir();
    if (root != seen_root_) {
        thumbnails_->clearTextureCache();
        seen_root_ = root;
    }
    for (const TextureAssetEntry& asset : ctx_.textures.listTextures()) {
        TextureRow row;
        row.relative_path = asset.relative_path;
        row.label = asset.display_name;
        std::string tag = std::to_string(asset.width) + "x" + std::to_string(asset.height);
        if (asset.has_normal || asset.has_roughness) {
            tag += " · ";
            if (asset.has_normal) tag += "N";
            if (asset.has_normal && asset.has_roughness) tag += "+";
            if (asset.has_roughness) tag += "R";
        }
        row.tag = tag;
        live_paths.insert(row.relative_path);
        rows_.push_back(std::move(row));
    }
    thumbnails_->pruneTextures(std::vector<std::string>(live_paths.begin(), live_paths.end()));
    seen_revision_ = ctx_.textures.revision();
}

bool TextureBrowserView::drawRow(core::Ui& ui, int id, int x, int y, int w, int h, const std::string& label,
                                 const std::string& tag, bool active, const AssetThumbnailService::Cache* thumbnail) {
    const core::MouseState& mouse = ctx_.input.mouse;
    const bool inside = mouse.x >= x && mouse.y >= y && mouse.x < x + w && mouse.y < y + h;
    if (inside) {
        ui.blockRect(x, y, w, h);
        ui.setCursorHand(true);
        if (mouse.left_pressed) row_pressed_id_ = id;
    }
    bool clicked = false;
    if (mouse.left_released && row_pressed_id_ == id) {
        clicked = inside;
        row_pressed_id_ = 0;
    }
    core::Rgba background = active ? core::rgba(130, 198, 246, 255) : core::rgba(96, 166, 220, 255);
    if (inside && row_pressed_id_ != id) background = core::rgba(114, 184, 238, 255);
    if (row_pressed_id_ == id && mouse.left && inside) background = core::rgba(80, 148, 204, 255);
    ui.fill(x, y, w, h, background);
    ui.stroke(x, y, w, h, active ? theme::palette().accent : theme::palette().button_border);

    const int thumb_size = 24;
    const int thumb_x = x + 3;
    const int thumb_y = y + (h - thumb_size) / 2;
    if (thumbnail && !thumbnail->bgra.empty()) {
        ui.drawImage(thumbnail->image_id, thumb_x, thumb_y, thumb_size, thumb_size, thumbnail->bgra.data(), thumb_size,
                     thumb_size, thumbnail->version);
    } else {
        ui.fill(thumb_x, thumb_y, thumb_size, thumb_size, core::rgba(38, 44, 54, 255));
        ui.stroke(thumb_x, thumb_y, thumb_size, thumb_size, core::rgba(24, 30, 38, 160));
    }
    const int label_x = thumb_x + thumb_size + 6;
    const core::Rgba text_color = core::rgba(22, 28, 36, 255);
    const int tag_w = tag.empty() ? 0 : (ui.textWidth(tag.c_str(), 10, true) + 10);
    const int tag_x = x + w - tag_w - 6;
    int label_max = std::max(10, (tag.empty() ? x + w - 10 : tag_x - 4) - label_x);
    ui.text(label_x, y + (h - 17) / 2, label.c_str(), text_color, 13, active, label_max);
    if (!tag.empty()) {
        const int tag_y = y + (h - 16) / 2;
        ui.fill(tag_x, tag_y, tag_w, 16, core::rgba(255, 255, 255, 120));
        ui.stroke(tag_x, tag_y, tag_w, 16, core::rgba(22, 28, 36, 90));
        ui.text(tag_x + 5, tag_y + 1, tag.c_str(), text_color, 10, true, std::max(4, tag_w - 8));
    }
    return clicked;
}

void TextureBrowserView::drawSelf(core::Ui& ui) {
    const std::string root = ctx_.textures.textureResourceDir();
    if (ctx_.textures.revision() != seen_revision_ || root != seen_root_) refreshRows();
    if (!menu_key_.empty() && !ctx_.textures.exists(menu_key_)) menu_key_.clear();

    const int cx = x();
    const int cw = width();
    int cy = y();
    const int bottom = y() + height();
    const int row_h = 30;
    const int row_step = row_h + 4;
    const int view_h = std::max(20, bottom - cy);
    const int total = static_cast<int>(rows_.size());
    if (total == 0) {
        ui.text(cx, cy + 4,
                pick("暂无导入纹理。通过“文件 → 导入 → 导入纹理”添加。",
                     "No imported textures yet. Use File > Import > Import Texture."),
                theme::palette().text_faint, 11, false, cw);
        return;
    }
    scroll_ = core::UiScroll::update(ctx_.input, cx, cy, cw, view_h, scroll_, static_cast<float>(total * row_step),
                                     static_cast<float>(view_h), static_cast<float>(row_step));
    const std::string editing = ctx_.workbenches.editingTexturePath();
    int thumbnail_budget = 1;
    for (int i = 0; i < total; ++i) {
        const TextureRow& row = rows_[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(scroll_);
        if (ry + row_h <= cy || ry >= bottom) continue;
        const bool active = editing == row.relative_path;
        const AssetThumbnailService::Cache* thumbnail = thumbnails_->textureThumbnail(
            row.relative_path, ctx_.textures.absolutePath(row.relative_path).u8string(), &thumbnail_budget);
        if (drawRow(ui, kRowIdBase + i, cx, ry, cw, row_h, row.label, row.tag, active, thumbnail) && menu_key_.empty()) {
            ctx_.workbenches.openTextureEditor(row.relative_path);
        }
        const core::MouseState& mouse = ctx_.input.mouse;
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h) {
            menu_key_ = row.relative_path;
            menu_x_ = mouse.x;
            menu_y_ = mouse.y;
        }
    }
    core::UiScroll::drawBar(ui, cx + cw - 4, cy, 4, view_h, scroll_, static_cast<float>(total * row_step),
                            static_cast<float>(view_h));
    if (!menu_key_.empty()) drawDeleteMenu(ui, cx, cy, cw, bottom);
}

void TextureBrowserView::drawDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom) {
    if (menu_key_.empty()) return;
    const core::MouseState& mouse = ctx_.input.mouse;
    const int menu_w = 190;
    const int menu_h = 36;
    const int mx = std::clamp(menu_x_, cx, std::max(cx, cx + cw - menu_w));
    const int my = std::clamp(menu_y_, top, std::max(top, bottom - menu_h));
    ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(mx, my, menu_w, menu_h);
    if (ui.button(kDeleteId, mx + 4, my + 4, menu_w - 8, 24, pick("删除纹理", "Delete Texture"), false)) {
        const std::string target = menu_key_;
        menu_key_.clear();
        requestDelete(target);
    }
    const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
    if (mouse.left_pressed && !inside_menu) menu_key_.clear();
}

void TextureBrowserView::requestDelete(const std::string& relative_path) {
    if (relative_path.empty() || !ctx_.textures.exists(relative_path)) return;
    const int references = ctx_.textures.referenceCountInMaterials(relative_path);
    ConfirmRequest request;
    if (references > 0) {
        request.message = std::string(pick("该纹理正被 ", "This texture is used by ")) + std::to_string(references) +
                          pick(" 个材质引用，删除后这些材质中的贴图引用将被清除。仍要删除吗？",
                               " material(s) and those texture references will be cleared. Delete anyway?");
    } else {
        request.message = std::string(pick("确定删除纹理 ", "Delete texture ")) + relative_path +
                          pick(" 吗？此操作无法撤销。", "? This cannot be undone.");
    }
    request.on_confirm = [this, relative_path](bool) {
        std::string error;
        if (!ctx_.textures.deleteAsset(relative_path, &error)) {
            ctx_.status.setStatusTransient(std::string(pick("删除纹理失败：", "Failed to delete texture: ")) + error,
                                           4.0f);
            return;
        }
        ctx_.status.setStatusTransient(std::string(pick("已删除纹理：", "Texture deleted: ")) + relative_path, 3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

}  // namespace editor
}  // namespace cec
