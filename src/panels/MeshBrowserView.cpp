#include "panels/MeshBrowserView.h"

#include <algorithm>
#include <memory>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorPorts.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/MeshService.h"
#include "editor/SelectionState.h"
#include "i18n/I18n.h"
#include "panels/AssetBrowserWidgets.h"
#include "scene/Actor.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/StaticMeshComponent.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_mesh_browser {
constexpr int kMeshRowIdBase = 2140500;
constexpr int kIdMeshProjectHeader = 2140702;
constexpr int kIdMeshBuiltinHeader = 2140703;
constexpr int kIdMeshMenuEdit = 2140710;
constexpr int kIdAssetDelete = 2140030;
}  // namespace detail_mesh_browser
using namespace detail_mesh_browser;

MeshBrowserView::MeshBrowserView(EditorContext& ctx) : ctx_(ctx) {
    project_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    builtin_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    for (core::UiScrollView* view : {project_scroll_view_, builtin_scroll_view_}) {
        view->setRowStep(34.0f);
    }
    project_scroll_view_->setContentPainter([this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) {
        drawSectionList(ui, cx, cy, cw, ch, scroll, true);
    });
    builtin_scroll_view_->setContentPainter([this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) {
        drawSectionList(ui, cx, cy, cw, ch, scroll, false);
    });
}

void MeshBrowserView::refreshRows() {
    project_rows_.clear();
    builtin_rows_.clear();
    seen_root_ = ctx_.meshes.meshResourceDir();
    for (const MeshAssetEntry& asset : ctx_.meshes.listMeshes()) {
        MeshRow row;
        row.relative_path = asset.relative_path;
        row.label = asset.display_name;
        row.tag = std::to_string(asset.triangle_count) + pick(" 三角形 · ", " tris · ") +
                  std::to_string(asset.material_count) + pick(" 材质", " mats");
        project_rows_.push_back(std::move(row));
    }
    for (int i = 0; i < core::primitiveKindCount(); ++i) {
        MeshRow row;
        row.label = primitiveLabel(i);
        row.tag = pick("内置 · 只读", "Built-in · Read-only");
        row.builtin = true;
        row.primitive = i;
        builtin_rows_.push_back(std::move(row));
    }
    seen_revision_ = ctx_.meshes.revision();
}

void MeshBrowserView::drawSelf(core::Ui& ui) {
    const int cx = x();
    const int cw = width();
    int cy = y();
    const int bottom = y() + height();
    const std::string root = ctx_.meshes.meshResourceDir();
    if (ctx_.meshes.revision() != seen_revision_ || root != seen_root_) refreshRows();
    if (!menu_asset_key_.empty() && !ctx_.meshes.exists(menu_asset_key_)) menu_asset_key_.clear();
    const core::MouseState& mouse = ctx_.input.mouse;
    if (mouse.right_pressed) menu_asset_key_.clear();
    const int list_top = cy;
    const int row_h = 30;
    const int row_gap = 4;
    const int row_step = row_h + row_gap;
    const int header_h = 26;
    const int section_gap = 6;
    const int available = std::max(0, bottom - cy);
    const int list_space = std::max(0, available - header_h * 2 - section_gap);
    const int project_want = project_expanded_ ? std::max(22, static_cast<int>(project_rows_.size()) * row_step) : 0;
    const int builtin_want = builtin_expanded_ ? std::max(22, static_cast<int>(builtin_rows_.size()) * row_step) : 0;
    int project_height = 0;
    int builtin_height = 0;
    if (project_expanded_ && builtin_expanded_) {
        if (project_want + builtin_want <= list_space) {
            project_height = project_want;
            builtin_height = builtin_want;
        } else if (project_want <= list_space / 2) {
            project_height = project_want;
            builtin_height = list_space - project_height;
        } else if (builtin_want <= list_space / 2) {
            builtin_height = builtin_want;
            project_height = list_space - builtin_height;
        } else {
            project_height = list_space / 2;
            builtin_height = list_space - project_height;
        }
    } else if (project_expanded_) {
        project_height = list_space;
    } else if (builtin_expanded_) {
        builtin_height = list_space;
    }
    auto layoutSection = [&](const char* title, const std::vector<MeshRow>& rows, bool* expanded, int id_header,
                             core::UiScrollView* view, int list_height, const char* empty_text) {
        const std::string label = std::string(title) + " (" + std::to_string(rows.size()) + ")";
        if (ui.collapseHeader(id_header, cx, cy, cw, label.c_str(), *expanded)) *expanded = !*expanded;
        cy += header_h;
        if (!*expanded) {
            if (view) view->visible = false;
            return;
        }
        const int view_h = std::max(20, list_height);
        const int total = static_cast<int>(rows.size());
        if (total == 0) {
            if (view) view->visible = false;
            ui.text(cx, cy + 2, empty_text, theme::palette().text_faint, 11, false, cw);
            cy += view_h + section_gap;
            return;
        }
        if (view) {
            view->visible = true;
            view->setBounds(cx, cy, cw, view_h);
            view->setContentHeight(static_cast<float>(total * row_step));
        }
        cy += view_h + section_gap;
    };
    layoutSection(pick("项目网格体", "Project Meshes"), project_rows_, &project_expanded_, kIdMeshProjectHeader,
                  project_scroll_view_, project_height,
                  pick("暂无项目网格体。通过“文件 → 导入 → 导入静态网格体”添加。",
                       "No project meshes. Use File > Import > Import Static Mesh."));
    layoutSection(pick("内置网格体", "Built-in Meshes"), builtin_rows_, &builtin_expanded_, kIdMeshBuiltinHeader,
                  builtin_scroll_view_, builtin_height, pick("暂无内置网格体", "No built-in meshes"));
}

void MeshBrowserView::drawSectionList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll,
                                      bool project_section) {
    const std::vector<MeshRow>& rows = project_section ? project_rows_ : builtin_rows_;
    const int id_base = project_section ? kMeshRowIdBase : kMeshRowIdBase + 10000;
    const int row_h = 30;
    const int row_step = row_h + 4;
    const int total = static_cast<int>(rows.size());
    const core::MouseState& mouse = ctx_.input.mouse;
    core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
    core::StaticMeshComponent* mesh_component = nullptr;
    if (actor) {
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            auto* static_mesh = component ? dynamic_cast<core::StaticMeshComponent*>(component.get()) : nullptr;
            if (static_mesh && dynamic_cast<core::SkeletalMeshComponent*>(static_mesh) == nullptr) {
                mesh_component = static_mesh;
                break;
            }
        }
    }
    const bool mesh_menu_open = !menu_asset_key_.empty();
    for (int i = 0; i < total; ++i) {
        const MeshRow& row = rows[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(scroll);
        if (ry + row_h <= cy || ry >= cy + ch) continue;
        const bool active =
            mesh_component && (row.builtin ? (mesh_component->meshAssetId().empty() &&
                                              static_cast<int>(mesh_component->mesh()) == row.primitive)
                                           : mesh_component->meshAssetId() == row.relative_path);
        if (drawAssetBrowserRow(ctx_, row_pressed_id_, ui, id_base + i, cx, ry, cw, row_h, row.label, row.tag,
                                !row.builtin, active) &&
            !mesh_menu_open && menu_asset_key_.empty()) {
            if (!mesh_component) {
                ctx_.status.setStatusTransient(
                    pick("请先选中带静态网格体组件的对象，再点击网格应用。",
                         "Select an actor with a static mesh component first, then click a mesh to apply it."),
                    4.0f);
                continue;
            }
            if (row.builtin) {
                const auto kind = static_cast<core::PrimitiveKind>(row.primitive);
                if (mesh_component->meshAssetId().empty() && mesh_component->mesh() == kind) {
                    ctx_.status.setStatusTransient(
                        std::string(pick("当前已使用内置网格体：", "Already using built-in mesh: ")) + row.label,
                        2.5f);
                    continue;
                }
                ctx_.history.pushUndo(Str::UndoClassComponentParam);
                mesh_component->setMesh(kind);
                ctx_.status.setStatusTransient(
                    std::string(pick("已应用内置网格体：", "Built-in mesh applied: ")) + row.label, 3.0f);
                continue;
            }
            std::string error;
            if (!ctx_.history.setMeshAsset(*mesh_component, row.relative_path, &error)) {
                ctx_.status.setStatusTransient(std::string(pick("网格加载失败：", "Mesh load failed: ")) + error, 5.0f);
            } else {
                ctx_.status.setStatusTransient(
                    std::string(pick("已应用网格：", "Mesh applied: ")) + row.relative_path, 3.0f);
            }
        }
        if (project_section && mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw &&
            mouse.y < ry + row_h && ry >= cy && ry + row_h <= cy + ch) {
            menu_asset_key_ = row.relative_path;
            menu_x_ = mouse.x;
            menu_y_ = mouse.y;
        }
        if (project_section && menu_asset_key_ == row.relative_path) {
            ui.stroke(cx, ry, cw, row_h, theme::palette().accent);
        }
    }
}

void MeshBrowserView::postDraw() {
    if (!menu_asset_key_.empty()) drawMeshMenu(ctx_.ui, x(), y(), width(), height());
}

void MeshBrowserView::drawMeshMenu(core::Ui& ui, int cx, int top, int cw, int bottom) {
    if (menu_asset_key_.empty()) return;
    const core::MouseState& mouse = ctx_.input.mouse;
    const int menu_w = 190;
    const int item_h = 28;
    const int menu_h = item_h * 2 + 8;
    const int mx = std::clamp(menu_x_, cx, std::max(cx, cx + cw - menu_w));
    const int my = std::clamp(menu_y_, top, std::max(top, bottom - menu_h));
    ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(mx, my, menu_w, menu_h);
    int item_y = my + 4;
    if (ui.button(kIdMeshMenuEdit, mx + 4, item_y, menu_w - 8, 24, pick("编辑", "Edit"), false)) {
        const std::string target = menu_asset_key_;
        menu_asset_key_.clear();
        ctx_.workbenches.openStaticMeshEditor(target);
    }
    item_y += item_h;
    if (ui.button(kIdAssetDelete, mx + 4, item_y, menu_w - 8, 24, pick("删除网格体", "Delete Mesh"), false)) {
        const std::string target = menu_asset_key_;
        menu_asset_key_.clear();
        requestDeleteMesh(target);
    }
    const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
    if (mouse.left_pressed && !inside_menu) menu_asset_key_.clear();
}

void MeshBrowserView::requestDeleteMesh(const std::string& relative_path) {
    if (relative_path.empty() || !ctx_.meshes.exists(relative_path)) return;
    const int references = ctx_.meshes.staticMeshReferenceCount(relative_path);
    ConfirmRequest request;
    if (references > 0) {
        request.message = std::string(pick("该网格体正被当前地图的 ", "This mesh is used by ")) +
                          std::to_string(references) +
                          pick(" 个静态网格体组件使用，删除后这些组件将回退为各自的内置图元。仍要删除吗？",
                               " static mesh component(s) in this map and they will fall back to their built-in "
                               "primitives. Delete anyway?");
    } else {
        request.message = std::string(pick("确定删除网格体 ", "Delete mesh ")) + relative_path +
                          pick(" 吗？此操作无法撤销。", "? This cannot be undone.");
    }
    request.on_confirm = [this, relative_path](bool) {
        std::string error;
        if (!ctx_.meshes.deleteMeshAsset(relative_path, &error)) {
            ctx_.status.setStatusTransient(std::string(pick("删除网格体失败：", "Failed to delete mesh: ")) + error,
                                           4.0f);
            return;
        }
        ctx_.workbenches.resetStaticMeshEditorForDeletedMesh(relative_path);
        ctx_.status.setStatusTransient(std::string(pick("已删除网格体：", "Mesh deleted: ")) + relative_path, 3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

}  // namespace editor
}  // namespace cec
