#include "panels/MaterialInstanceBrowserView.h"

#include <algorithm>
#include <memory>

#include "editor/EditorContext.h"
#include "editor/EditorPorts.h"
#include "editor/EditorStatus.h"
#include "editor/MaterialService.h"
#include "i18n/I18n.h"
#include "panels/AssetBrowserWidgets.h"
#include "render/MaterialLibrary.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_material_instance_browser_view {
constexpr int kIdDeleteInstance = 2140004;
constexpr int kRowIdBase = 2140100 + 1000;
}  // namespace detail_material_instance_browser_view
using namespace detail_material_instance_browser_view;

MaterialInstanceBrowserView::MaterialInstanceBrowserView(EditorContext& ctx) : ctx_(ctx) {
    thumbnails_.bindContext(ctx_);
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(29.0f);
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) { drawList(ui, cx, cy, cw, ch, scroll); });
}

void MaterialInstanceBrowserView::refreshRows() {
    rows_.clear();
    std::vector<const core::MaterialAsset*> instances = ctx_.materials.materials_.instanceMaterials();
    rows_.reserve(instances.size());
    const std::string instance_tag = pick("实例", "Instance");
    for (const core::MaterialAsset* material : instances) {
        if (!material) continue;
        rows_.push_back(Row{material->id, material->name, instance_tag});
    }
    std::vector<std::string> live_ids;
    live_ids.reserve(rows_.size());
    for (const Row& row : rows_) live_ids.push_back(row.id);
    thumbnails_.pruneMaterials(live_ids);
    seen_revision_ = ctx_.materials.materials_.revision();
}

void MaterialInstanceBrowserView::drawSelf(core::Ui& ui) {
    const int cx = x();
    const int cw = width();
    const int cy = y();
    const int bottom = y() + height();
    if (ctx_.materials.materials_.revision() != seen_revision_) refreshRows();
    if (!menu_material_id_.empty() && !ctx_.materials.materials_.find(menu_material_id_)) menu_material_id_.clear();
    const int total = static_cast<int>(rows_.size());
    if (total == 0) {
        if (scroll_view_) scroll_view_->visible = false;
        ui.text(cx, cy + 4,
                pick("暂无材质实例。在“材质”页签右键材质并选择“创建材质实例”。",
                     "No material instances yet. Right-click a material in the Materials tab and choose Create Material Instance."),
                theme::palette().text_faint, 11, false, cw);
        return;
    }
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(cx, cy, cw, std::max(20, bottom - cy));
        scroll_view_->setContentHeight(static_cast<float>(total * 29));
    }
}

void MaterialInstanceBrowserView::drawList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) {
    const int row_h = 26;
    const int row_step = row_h + 3;
    const int total = static_cast<int>(rows_.size());
    const core::MouseState& mouse = ctx_.input.mouse;
    int thumbnail_budget = 1;
    for (int i = 0; i < total; ++i) {
        const Row& row = rows_[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(scroll);
        if (ry + row_h <= cy || ry >= cy + ch) continue;
        const bool active = ctx_.workbenches.editingMaterialId() == row.id;
        const AssetThumbnailService::Cache* thumbnail = thumbnails_.materialThumbnail(row.id, &thumbnail_budget);
        if (drawAssetBrowserRow(ctx_, row_pressed_id_, ui, kRowIdBase + i, cx, ry, cw, row_h, row.label, row.tag,
                                true, active, true, thumbnail) &&
            menu_material_id_.empty()) {
            ctx_.workbenches.openMaterialEditor(row.id);
        }
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h &&
            ry >= cy && ry + row_h <= cy + ch) {
            menu_material_id_ = row.id;
            menu_x_ = mouse.x;
            menu_y_ = mouse.y;
        }
    }
}

void MaterialInstanceBrowserView::postDraw() {
    if (!menu_material_id_.empty()) drawMenu(ctx_.ui);
}

void MaterialInstanceBrowserView::drawMenu(core::Ui& ui) {
    const int cx = x();
    const int cy = y();
    const int cw = width();
    const int bottom = y() + height();
    const core::MouseState& mouse = ctx_.input.mouse;
    if (menu_material_id_.empty() || !ctx_.materials.materials_.isInstance(menu_material_id_)) return;
    const int menu_w = 170;
    const int menu_h = 28 + 8;
    const int mx = std::clamp(menu_x_, cx, std::max(cx, cx + cw - menu_w));
    const int my = std::clamp(menu_y_, cy, std::max(cy, bottom - menu_h));
    ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(mx, my, menu_w, menu_h);
    if (ui.button(kIdDeleteInstance, mx + 4, my + 4, menu_w - 8, 24, pick("删除实例", "Delete Instance"), false)) {
        const std::string target = menu_material_id_;
        menu_material_id_.clear();
        requestDelete(target);
    }
    const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
    if (mouse.left_pressed && !inside_menu) menu_material_id_.clear();
}

void MaterialInstanceBrowserView::requestDelete(const std::string& material_id) {
    if (material_id.empty() || ctx_.materials.materials_.isReadOnly(material_id)) return;
    const core::MaterialAsset* material = ctx_.materials.materials_.find(material_id);
    if (!material) return;
    const std::string material_name = material->name;
    const int references = ctx_.materials.referenceCountInCurrentMap(material_id);
    std::string message = std::string(pick("确定删除材质实例 ", "Delete material instance ")) + material_name +
                          pick(" 吗？", "?");
    if (references > 0) {
        message += std::string(" ") + pick("当前地图有 ", "The current map has ") + std::to_string(references) +
                   pick(" 个材质槽正在引用该材质，删除后这些槽将回退为内置默认材质。",
                        " material slot(s) referencing it; they will fall back to the built-in default material.");
    }
    message += std::string(" ") + pick("此操作无法撤销。", "This cannot be undone.");
    ConfirmRequest request;
    request.message = std::move(message);
    request.on_confirm = [this, material_id](bool) { ctx_.materials.deleteProjectMaterial(material_id); };
    ctx_.dialogs.requestConfirm(std::move(request));
}

}  // namespace editor
}  // namespace cec
