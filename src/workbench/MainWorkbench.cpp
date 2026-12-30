#include "workbench/MainWorkbench.h"

#include <memory>

#include "editor/EditorContext.h"
#include "i18n/I18n.h"
#include "panels/CanvasOverlayPanel.h"
#include "panels/LeftDockPanel.h"
#include "panels/MaterialBrowserPanel.h"
#include "panels/ObjectSectionPanel.h"
#include "panels/ParamPanel.h"
#include "panels/RegionSectionPanel.h"
#include "panels/RightPanelPanel.h"
#include "panels/TerrainSectionPanel.h"

namespace cec {
namespace editor {

MainWorkbench::MainWorkbench(EditorContext& ctx) : Workbench(ctx) {
    // 子节点顺序与原背景层绘制顺序一致：画布浮标 → 左面板 → 右面板。
    overlay_panel_ = static_cast<CanvasOverlayPanel*>(addChild(std::make_unique<CanvasOverlayPanel>(ctx)));
    left_dock_panel_ = static_cast<LeftDockPanel*>(addChild(std::make_unique<LeftDockPanel>(ctx)));
    right_panel_panel_ = static_cast<RightPanelPanel*>(addChild(std::make_unique<RightPanelPanel>(ctx)));
    left_dock_panel_->addContent(static_cast<int>(ToolMode::Terrain),
                                 std::make_unique<TerrainSectionPanel>(ctx));
    left_dock_panel_->addContent(static_cast<int>(ToolMode::Region), std::make_unique<RegionSectionPanel>(ctx));
    left_dock_panel_->addContent(static_cast<int>(ToolMode::Object), std::make_unique<ObjectSectionPanel>(ctx));
    left_dock_panel_->addContent(3, std::make_unique<ParamPanel>(ctx));
    left_dock_panel_->addContent(4, std::make_unique<MaterialBrowserPanel>(ctx));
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
