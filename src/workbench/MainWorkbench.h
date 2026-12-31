#pragma once

#include <memory>
#include <string>

#include "workbench/Workbench.h"

namespace cec {
namespace core {
class Ui;
}
namespace editor {

class CanvasOverlayPanel;
class LeftDockPanel;
class MaterialBrowserPanel;
class ObjectSectionPanel;
class ParamPanel;
class RegionSectionPanel;
class RightPanelPanel;
class TerrainSectionPanel;

// 主工作台：把顶栏与底部状态栏之间的地图编辑界面（画布浮层、左侧停靠面板及其内容面板、右侧栏）
// 打包为一个整体，由 EditorApp 统一控制显示与切换；底部状态栏独立于工作台存在。
class MainWorkbench : public Workbench {
public:
    MainWorkbench(EditorViewContext view_ctx, std::unique_ptr<CanvasOverlayPanel> overlay, std::unique_ptr<LeftDockPanel> left_dock, std::unique_ptr<RightPanelPanel> right_panel);
    ~MainWorkbench() override;

    WorkbenchKind kind() const override { return WorkbenchKind::Main; }
    const char* id() const override { return "main"; }
    std::string tabTitle() const override;
    void layoutWorkbench(int width, int height) override;

private:
    CanvasOverlayPanel* overlay_panel_ = nullptr;
    LeftDockPanel* left_dock_panel_ = nullptr;
    RightPanelPanel* right_panel_panel_ = nullptr;
};

}  // namespace editor
}  // namespace cec
