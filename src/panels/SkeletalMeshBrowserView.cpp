#include "panels/SkeletalMeshBrowserView.h"

#include <algorithm>
#include <memory>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorPorts.h"
#include "editor/EditorStatus.h"
#include "editor/MeshService.h"
#include "editor/SelectionState.h"
#include "i18n/I18n.h"
#include "panels/AssetBrowserWidgets.h"
#include "scene/Actor.h"
#include "scene/SkeletalMeshComponent.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_skeletal_mesh_browser {
constexpr int kSkeletalMeshRowIdBase = 2140800;
constexpr int kIdAssetDelete = 2140030;
}  // namespace detail_skeletal_mesh_browser
using namespace detail_skeletal_mesh_browser;

SkeletalMeshBrowserView::SkeletalMeshBrowserView(EditorContext& ctx) : ctx_(ctx) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(34.0f);
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) { drawList(ui, cx, cy, cw, ch, scroll); });
}

void SkeletalMeshBrowserView::refreshRows() {
    rows_.clear();
    seen_root_ = ctx_.meshes.skeletalMeshResourceDir();
    for (const SkeletalMeshAssetEntry& asset : ctx_.meshes.listSkeletalMeshes()) {
        SkeletalMeshRow row;
        row.relative_path = asset.relative_path;
        row.label = asset.display_name;
        row.tag = std::to_string(asset.triangle_count) + pick(" 三角形 · ", " tris · ") +
                  std::to_string(asset.joint_count) + pick(" 骨骼", " joints");
        rows_.push_back(std::move(row));
    }
    seen_revision_ = ctx_.meshes.revision();
}

void SkeletalMeshBrowserView::drawSelf(core::Ui& ui) {
    const int cx = x();
    const int cw = width();
    const int cy = y();
    const int bottom = y() + height();
    const std::string root = ctx_.meshes.skeletalMeshResourceDir();
    if (ctx_.meshes.revision() != seen_revision_ || root != seen_root_) refreshRows();
    if (!menu_asset_key_.empty() && !ctx_.meshes.exists(menu_asset_key_)) menu_asset_key_.clear();
    const int total = static_cast<int>(rows_.size());
    if (total == 0) {
        if (scroll_view_) scroll_view_->visible = false;
        ui.text(cx, cy + 4,
                pick("暂无骨骼网格体。通过“文件 → 导入 → 导入模型”导入 FBX。",
                     "No skeletal meshes yet. Use File > Import > Import Model with an FBX."),
                theme::palette().text_faint, 11, false, cw);
        return;
    }
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(cx, cy, cw, std::max(20, bottom - cy));
        scroll_view_->setContentHeight(static_cast<float>(total * 34));
    }
}

void SkeletalMeshBrowserView::drawList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) {
    const int row_h = 30;
    const int row_step = row_h + 4;
    const int total = static_cast<int>(rows_.size());
    const core::MouseState& mouse = ctx_.input.mouse;
    core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
    core::SkeletalMeshComponent* skeletal = actor ? actor->getComponent<core::SkeletalMeshComponent>() : nullptr;
    for (int i = 0; i < total; ++i) {
        const SkeletalMeshRow& row = rows_[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(scroll);
        if (ry + row_h <= cy || ry >= cy + ch) continue;
        const bool active = skeletal && skeletal->meshAssetId() == row.relative_path;
        if (drawAssetBrowserRow(ctx_, row_pressed_id_, ui, kSkeletalMeshRowIdBase + i, cx, ry, cw, row_h, row.label,
                                row.tag, true, active) &&
            menu_asset_key_.empty()) {
            if (!actor) {
                ctx_.status.setStatusTransient(
                    pick("请先选中对象，再点击骨骼网格体应用。",
                         "Select an actor first, then click a skeletal mesh to apply it."),
                    4.0f);
                continue;
            }
            std::string error;
            if (!ctx_.history.assignSkeletalMeshAsset(*actor, row.relative_path, &error)) {
                ctx_.status.setStatusTransient(std::string(pick("骨骼网格体加载失败：", "Skeletal mesh load failed: ")) +
                                                   error,
                                               5.0f);
            } else {
                ctx_.status.setStatusTransient(
                    std::string(pick("已应用骨骼网格体：", "Skeletal mesh applied: ")) + row.relative_path, 3.0f);
                skeletal = actor->getComponent<core::SkeletalMeshComponent>();
            }
        }
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h &&
            ry >= cy && ry + row_h <= cy + ch) {
            menu_asset_key_ = row.relative_path;
            menu_x_ = mouse.x;
            menu_y_ = mouse.y;
        }
    }
}

void SkeletalMeshBrowserView::postDraw() {
    if (!menu_asset_key_.empty()) drawDeleteMenu(ctx_.ui, x(), y(), width(), height());
}

void SkeletalMeshBrowserView::drawDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom) {
    if (menu_asset_key_.empty()) return;
    std::string target;
    if (drawAssetDeleteMenu(ctx_, ui, cx, top, cw, bottom, menu_x_, menu_y_, menu_asset_key_,
                            pick("删除骨骼网格体", "Delete Skeletal Mesh"), &target)) {
        requestDelete(target);
    }
}

void SkeletalMeshBrowserView::requestDelete(const std::string& relative_path) {
    if (relative_path.empty() || !ctx_.meshes.exists(relative_path)) return;
    const int references = ctx_.meshes.skeletalMeshReferenceCount(relative_path);
    ConfirmRequest request;
    if (references > 0) {
        request.message = std::string(pick("该骨骼网格体正被当前地图的 ", "This skeletal mesh is used by ")) +
                          std::to_string(references) +
                          pick(" 个组件使用，删除后这些组件将清除骨骼网格体引用。仍要删除吗？",
                               " component(s) in this map and their skeletal mesh references will be cleared. Delete "
                               "anyway?");
    } else {
        request.message = std::string(pick("确定删除骨骼网格体 ", "Delete skeletal mesh ")) + relative_path +
                          pick(" 吗？此操作无法撤销。", "? This cannot be undone.");
    }
    request.on_confirm = [this, relative_path](bool) {
        std::string error;
        if (!ctx_.meshes.deleteSkeletalMeshAsset(relative_path, &error)) {
            ctx_.status.setStatusTransient(
                std::string(pick("删除骨骼网格体失败：", "Failed to delete skeletal mesh: ")) + error, 4.0f);
            return;
        }
        ctx_.status.setStatusTransient(
            std::string(pick("已删除骨骼网格体：", "Skeletal mesh deleted: ")) + relative_path, 3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

}  // namespace editor
}  // namespace cec
