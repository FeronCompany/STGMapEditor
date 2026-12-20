#include "panels/MaterialBrowserPanel.h"

#include <algorithm>
#include <memory>

#include "app/EditorApp.h"
#include "i18n/I18n.h"
#include "render/MaterialLibrary.h"
#include "ui/Theme.h"
#include "ui/UiScroll.h"

namespace cec {
namespace editor {

namespace detail_material_browser {
constexpr int kIdNew = 2140000;
constexpr int kIdDuplicate = 2140001;
constexpr int kIdDelete = 2140002;
constexpr int kRowIdBase = 2140100;
}  // namespace detail_material_browser
using namespace detail_material_browser;

MaterialBrowserPanel::MaterialBrowserPanel(EditorApp* app) : app_(app) {}

void MaterialBrowserPanel::refreshRows() {
    rows_.clear();
    std::vector<const core::MaterialAsset*> builtins = app_->materials_.builtinMaterials();
    std::vector<const core::MaterialAsset*> projects = app_->materials_.projectMaterials();
    rows_.reserve(builtins.size() + projects.size());
    const std::string ro = std::string("  [") + pick("内置·只读", "Built-in · Read-only") + "]";
    for (const core::MaterialAsset* material : builtins) {
        if (!material) continue;
        rows_.push_back(Row{material->id, material->name + ro, true, 0, 0, 0, 0});
    }
    const std::string proj_tag = std::string("  [") + pick("项目", "Project") + "]";
    for (const core::MaterialAsset* material : projects) {
        if (!material) continue;
        rows_.push_back(Row{material->id, material->name + proj_tag, false, 0, 0, 0, 0});
    }
}

void MaterialBrowserPanel::drawSelf(core::Ui& ui) {
    const int cx = app_->left_panel_.x + 14;
    const int cw = app_->left_panel_.w - 28;
    int cy = app_->docker_content_y_;

    ui.header(cx, cy, cw, pick("材质浏览器", "Material Browser"));
    cy += 22;
    if (ui.button(kIdNew, cx, cy, cw, 24, pick("新建材质", "New Material"), false)) {
        app_->createProjectMaterial();
    }
    cy += 30;

    const core::MouseState& mouse = app_->input_.mouse;
    if (app_->materials_.revision() != seen_revision_) {
        seen_revision_ = app_->materials_.revision();
        refreshRows();
    }
    if (rows_.empty()) refreshRows();

    const int bottom = app_->left_panel_.y + app_->left_panel_.h - 8;
    const int view_h = std::max(20, bottom - cy);
    const int row_h = 26;
    const int row_gap = 3;
    const int row_step = row_h + row_gap;
    const int total = static_cast<int>(rows_.size());
    scroll_ = core::UiScroll::update(app_->input_, cx, cy, cw, view_h, scroll_,
                                     static_cast<float>(total * row_step), static_cast<float>(view_h),
                                     static_cast<float>(row_step));
    for (int i = 0; i < total; ++i) {
        Row& row = rows_[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(scroll_);
        row.x = cx;
        row.y = ry;
        row.w = cw;
        row.h = row_h;
        if (ry + row_h <= cy || ry >= bottom) continue;
        const bool active = app_->editing_material_id() == row.id;
        if (ui.listRow(kRowIdBase + i, cx, ry, cw, row_h, row.label.c_str(), active) && menu_material_id_.empty()) {
            app_->openMaterialEditor(row.id);
        }
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h) {
            menu_material_id_ = row.id;
            menu_x_ = mouse.x;
            menu_y_ = mouse.y;
        }
    }
    core::UiScroll::drawBar(ui, cx + cw - 4, cy, 4, view_h, scroll_, static_cast<float>(total * row_step),
                            static_cast<float>(view_h));

    if (!menu_material_id_.empty()) {
        const bool builtin = app_->materials_.isBuiltin(menu_material_id_);
        const int menu_w = 170;
        const int items = builtin ? 1 : 2;
        const int menu_h = items * 28 + 8;
        const int mx = std::min(menu_x_, cx + cw - menu_w);
        const int my = std::min(menu_y_, bottom - menu_h);
        ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
        ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
        ui.blockRect(mx, my, menu_w, menu_h);
        int item_y = my + 4;
        if (ui.button(kIdDuplicate, mx + 4, item_y, menu_w - 8, 24,
                      builtin ? pick("复制为项目材质", "Duplicate as Project")
                              : pick("复制材质", "Duplicate"),
                      false)) {
            const std::string source = menu_material_id_;
            menu_material_id_.clear();
            const std::string created = app_->duplicateMaterialToProject(source);
            if (!created.empty()) app_->openMaterialEditor(created);
        }
        item_y += 28;
        if (!builtin &&
            ui.button(kIdDelete, mx + 4, item_y, menu_w - 8, 24, pick("删除材质", "Delete Material"), false)) {
            const std::string target = menu_material_id_;
            menu_material_id_.clear();
            app_->deleteProjectMaterial(target);
        }
        if (mouse.left_pressed && !menu_material_id_.empty()) menu_material_id_.clear();
    }
}

}  // namespace editor
}  // namespace cec
