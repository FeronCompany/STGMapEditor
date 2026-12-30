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
#include "panels/AssetBrowserWidgets.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_texturebrowserview {
constexpr int kRowIdBase = 2140400;
}  // namespace detail_texturebrowserview
using namespace detail_texturebrowserview;

TextureBrowserView::TextureBrowserView(EditorContext& ctx) : ctx_(ctx) {
    thumbnails_ = std::make_unique<AssetThumbnailService>();
    thumbnails_->bindContext(ctx_);
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(34.0f);
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) { drawList(ui, cx, cy, cw, ch, scroll); });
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

void TextureBrowserView::drawSelf(core::Ui& ui) {
    const std::string root = ctx_.textures.textureResourceDir();
    if (ctx_.textures.revision() != seen_revision_ || root != seen_root_) refreshRows();
    if (!menu_key_.empty() && !ctx_.textures.exists(menu_key_)) menu_key_.clear();

    const int cx = x();
    const int cw = width();
    const int cy = y();
    const int bottom = y() + height();
    const int total = static_cast<int>(rows_.size());
    if (total == 0) {
        if (scroll_view_) scroll_view_->visible = false;
        ui.text(cx, cy + 4,
                pick("暂无导入纹理。通过“文件 → 导入 → 导入纹理”添加。",
                     "No imported textures yet. Use File > Import > Import Texture."),
                theme::palette().text_faint, 11, false, cw);
        return;
    }
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(cx, cy, cw, std::max(20, bottom - cy));
        scroll_view_->setContentHeight(static_cast<float>(total * 34));
    }
}

void TextureBrowserView::drawList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) {
    const int row_h = 30;
    const int row_step = row_h + 4;
    const int total = static_cast<int>(rows_.size());
    const std::string editing = ctx_.workbenches.editingTexturePath();
    int thumbnail_budget = 1;
    for (int i = 0; i < total; ++i) {
        const TextureRow& row = rows_[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(scroll);
        if (ry + row_h <= cy || ry >= cy + ch) continue;
        const bool active = editing == row.relative_path;
        const AssetThumbnailService::Cache* thumbnail = thumbnails_->textureThumbnail(
            row.relative_path, ctx_.textures.absolutePath(row.relative_path).u8string(), &thumbnail_budget);
        if (drawAssetBrowserRow(ctx_, row_pressed_id_, ui, kRowIdBase + i, cx, ry, cw, row_h, row.label, row.tag,
                                true, active, true, thumbnail) &&
            menu_key_.empty()) {
            ctx_.workbenches.openTextureEditor(row.relative_path);
        }
        const core::MouseState& mouse = ctx_.input.mouse;
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h &&
            ry >= cy && ry + row_h <= cy + ch) {
            menu_key_ = row.relative_path;
            menu_x_ = mouse.x;
            menu_y_ = mouse.y;
        }
    }
}

void TextureBrowserView::postDraw() {
    if (!menu_key_.empty()) drawDeleteMenu(ctx_.ui, x(), y(), width(), height());
}

void TextureBrowserView::drawDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom) {
    if (menu_key_.empty()) return;
    std::string target;
    if (drawAssetDeleteMenu(ctx_, ui, cx, top, cw, bottom, menu_x_, menu_y_, menu_key_,
                            pick("删除纹理", "Delete Texture"), &target)) {
        requestDelete(target);
    }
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
