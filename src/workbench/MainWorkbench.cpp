#include "workbench/MainWorkbench.h"

#include <memory>
#include <utility>

#include "editor/EditorLayout.h"
#include "i18n/I18n.h"
#include "panels/CanvasOverlayPanel.h"
#include "panels/LeftDockPanel.h"
#include "panels/RightPanelPanel.h"

namespace cec {
namespace editor {

MainWorkbench::MainWorkbench(EditorViewContext view_ctx, std::unique_ptr<CanvasOverlayPanel> overlay,
                             std::unique_ptr<LeftDockPanel> left_dock,
                             std::unique_ptr<RightPanelPanel> right_panel)
    : Workbench(view_ctx) {
    // 子节点顺序与原背景层绘制顺序一致：画布浮标 → 左面板 → 右面板。
    overlay_panel_ = static_cast<CanvasOverlayPanel*>(addChild(std::move(overlay)));
    left_dock_panel_ = static_cast<LeftDockPanel*>(addChild(std::move(left_dock)));
    right_panel_panel_ = static_cast<RightPanelPanel*>(addChild(std::move(right_panel)));
}

MainWorkbench::~MainWorkbench() = default;

std::string MainWorkbench::tabTitle() const { return tr(Str::WorkbenchMain); }

void MainWorkbench::layoutWorkbench(int width, int height) {
    (void)width;
    (void)height;
    if (overlay_panel_) {
        overlay_panel_->setBounds(0, ctx_.layout.workbench_tabs_.y + ctx_.layout.workbench_tabs_.h, 0, 0);
    }
    if (left_dock_panel_) {
        const EditorRect& r = ctx_.layout.left_panel_;
        left_dock_panel_->setBounds(r.x, r.y, r.w, r.h);
    }
    if (right_panel_panel_) {
        const EditorRect& r = ctx_.layout.right_panel_;
        right_panel_panel_->setBounds(r.x, r.y, r.w, r.h);
    }
}

}  // namespace editor
}  // namespace cec