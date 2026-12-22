#include "workbench/MainWorkbench.h"

#include <memory>

#include "editor/EditorContext.h"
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
    left_dock_panel_->setDockContentCallback([this](core::Ui& ui, int index) { drawDockedPanel(ui, index); });
    right_panel_panel_ = static_cast<RightPanelPanel*>(addChild(std::make_unique<RightPanelPanel>(ctx)));
    // 左侧停靠面板的内容子面板由 LeftDockPanel::postDraw 按当前激活页签调用绘制。
    terrain_panel_ = std::make_unique<TerrainSectionPanel>(ctx);
    region_panel_ = std::make_unique<RegionSectionPanel>(ctx);
    object_panel_ = std::make_unique<ObjectSectionPanel>(ctx);
    param_panel_ = std::make_unique<ParamPanel>(ctx);
    material_browser_panel_ = std::make_unique<MaterialBrowserPanel>(ctx);
}

MainWorkbench::~MainWorkbench() = default;

void MainWorkbench::drawDockedPanel(core::Ui& ui, int active_dock_panel) {
    switch (active_dock_panel) {
        case 0:
            if (terrain_panel_) terrain_panel_->draw(ui);
            break;
        case 1:
            if (region_panel_) region_panel_->draw(ui);
            break;
        case 2:
            if (object_panel_) object_panel_->draw(ui);
            break;
        case 3:
            if (param_panel_) param_panel_->draw(ui);
            break;
        case 4:
            if (material_browser_panel_) material_browser_panel_->draw(ui);
            break;
        default:
            break;
    }
}

}  // namespace editor
}  // namespace cec
