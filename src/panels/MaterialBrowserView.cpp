#include "panels/MaterialBrowserView.h"
#include "panels/AssetBrowserIds.h"

#include <algorithm>
#include <memory>

#include "editor/EditorViewContext.h"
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

MaterialBrowserView::MaterialBrowserView(EditorViewContext ctx, TabSwitch tab_switch)
    : ctx_(ctx), tab_switch_(std::move(tab_switch)) {
    thumbnails_.bindContext(ctx_);
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(29.0f);
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) { drawList(ui, cx, cy, cw, ch, scroll); });
}

void MaterialBrowserView::refreshRows() {
    rows_.clear();
    std::vector<const core::MaterialAsset*> builtins = ctx_.materials.materials_.builtinMaterials();
    std::vector<const core::MaterialAsset*> projects = ctx_.materials.materials_.projectMaterials();
    rows_.reserve(builtins.size() + projects.size());
    const std::string builtin_tag = pick("内置", "Built-in");
    const std::string project_tag = pick("项目", "Project");
    const std::string terrain_suffix = std::string(" · ") + pick("地形", "Terrain");
    auto rowTag = [&](const core::MaterialAsset* material, const std::string& base_tag) {
        return core::materialInheritsClass(*material, core::kTerrainMaterialClassKey) ? base_tag + terrain_suffix
                                                                                       : base_tag;
    };
    for (const core::MaterialAsset* material : builtins) {
        if (!material) continue;
        rows_.push_back(Row{material->id, material->name, rowTag(material, builtin_tag), true});
    }
    for (const core::MaterialAsset* material : projects) {
        if (!material) continue;
        rows_.push_back(Row{material->id, material->name, rowTag(material, project_tag), false});
    }
    std::vector<std::string> live_ids;
    live_ids.reserve(rows_.size());
    for (const Row& row : rows_) live_ids.push_back(row.id);
    thumbnails_.pruneMaterials(live_ids);
    seen_revision_ = ctx_.materials.materials_.revision();
}

void MaterialBrowserView::drawSelf(core::Ui& ui) {
    const int cx = x();
    const int cw = width();
    int cy = y();
    const int bottom = y() + height();
    if (ctx_.materials.materials_.revision() != seen_revision_) refreshRows();
    if (rows_.empty()) refreshRows();
    const int create_gap = 4;
    const int create_w = (cw - create_gap) / 2;
    if (ui.button(asset_id_ranges::kMaterial.control(0), cx, cy, create_w, 24, pick("新建材质", "New Material"),
                  false)) {
        ctx_.materials.createProjectMaterial();
    }
    if (ui.button(asset_id_ranges::kMaterial.control(4), cx + create_w + create_gap, cy, cw - create_w - create_gap,
                  24, pick("新建地形材质", "New Terrain Material"), false)) {
        ctx_.materials.createProjectTerrainMaterial();
    }
    cy += 30;
    if (!menu_material_id_.empty() && !ctx_.materials.materials_.find(menu_material_id_)) menu_material_id_.clear();
    const int total = static_cast<int>(rows_.size());
    if (scroll_view_) {
        scroll_view_->visible = total > 0;
        if (total > 0) {
            scroll_view_->setBounds(cx, cy, cw, std::max(20, bottom - cy));
            scroll_view_->setContentHeight(static_cast<float>(total * 29));
        }
    }
}

void MaterialBrowserView::drawList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) {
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
        if (drawAssetBrowserRow(ctx_, row_pressed_id_, ui, asset_id_ranges::kMaterial.row(i), cx, ry, cw, row_h, row.label, row.tag,
                                !row.builtin, active, true, thumbnail) &&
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

void MaterialBrowserView::postDraw() {
    if (!menu_material_id_.empty()) drawMenu(ctx_.ui);
}

void MaterialBrowserView::drawMenu(core::Ui& ui) {
    const int cx = x();
    const int cy = y() + 30;
    const int cw = width();
    const int bottom = y() + height();
    const core::MouseState& mouse = ctx_.input.mouse;
    if (menu_material_id_.empty()) return;
    const bool builtin = ctx_.materials.materials_.isBuiltin(menu_material_id_);
    const int menu_w = 170;
    const int items = builtin ? 2 : 3;
    const int menu_h = items * 28 + 8;
    const int mx = std::clamp(menu_x_, cx, std::max(cx, cx + cw - menu_w));
    const int my = std::clamp(menu_y_, cy, std::max(cy, bottom - menu_h));
    ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(mx, my, menu_w, menu_h);
    int item_y = my + 4;
    if (ui.button(asset_id_ranges::kMaterial.control(1), mx + 4, item_y, menu_w - 8, 24,
                  builtin ? pick("复制为项目材质", "Duplicate as Project") : pick("复制材质", "Duplicate"), false)) {
        const std::string source = menu_material_id_;
        menu_material_id_.clear();
        const std::string created = ctx_.materials.duplicateMaterialToProject(source);
        if (!created.empty()) ctx_.workbenches.openMaterialEditor(created);
    }
    item_y += 28;
    if (ui.button(asset_id_ranges::kMaterial.control(3), mx + 4, item_y, menu_w - 8, 24,
                  pick("创建材质实例", "Create Material Instance"), false)) {
        const std::string source = menu_material_id_;
        menu_material_id_.clear();
        const std::string created = ctx_.materials.createMaterialInstance(source);
        if (!created.empty() && tab_switch_) tab_switch_(1);
    }
    item_y += 28;
    if (!builtin &&
        ui.button(asset_id_ranges::kMaterial.control(2), mx + 4, item_y, menu_w - 8, 24, pick("删除材质", "Delete Material"), false)) {
        const std::string target = menu_material_id_;
        menu_material_id_.clear();
        requestDelete(target);
    }
    const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
    if (mouse.left_pressed && !inside_menu) menu_material_id_.clear();
}

void MaterialBrowserView::requestDelete(const std::string& material_id) {
    if (material_id.empty() || ctx_.materials.materials_.isReadOnly(material_id)) return;
    const core::MaterialAsset* material = ctx_.materials.materials_.find(material_id);
    if (!material) return;
    const std::string material_name = material->name;
    int derived_instances = 0;
    for (const core::MaterialAsset* instance : ctx_.materials.materials_.instanceMaterials()) {
        if (instance && instance->base_material_id == material_id) ++derived_instances;
    }
    const int references = ctx_.materials.referenceCountInCurrentMap(material_id);
    std::string message = std::string(pick("确定删除材质 ", "Delete material ")) + material_name +
                          pick(" 吗？", "?");
    if (derived_instances > 0) {
        message += std::string(" ") + pick("同时将删除 ", "This also deletes ") + std::to_string(derived_instances) +
                   pick(" 个派生材质实例。", " derived material instance(s).");
    }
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
