#pragma once

#include <memory>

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
    explicit MainWorkbench(EditorContext& ctx);
    ~MainWorkbench() override;

    WorkbenchKind kind() const override { return WorkbenchKind::Main; }
    const char* id() const override { return "main"; }

    // 绘制左侧停靠面板当前激活的内容子面板；active_dock_panel 为停靠面板下标（0..3）。
    void drawDockedPanel(core::Ui& ui, int active_dock_panel);

private:
    CanvasOverlayPanel* overlay_panel_ = nullptr;
    LeftDockPanel* left_dock_panel_ = nullptr;
    RightPanelPanel* right_panel_panel_ = nullptr;
    std::unique_ptr<TerrainSectionPanel> terrain_panel_;
    std::unique_ptr<RegionSectionPanel> region_panel_;
    std::unique_ptr<ObjectSectionPanel> object_panel_;
    std::unique_ptr<ParamPanel> param_panel_;
    std::unique_ptr<MaterialBrowserPanel> material_browser_panel_;
};

}  // namespace editor
}  // namespace cec
