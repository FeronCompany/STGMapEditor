#pragma once

#include <memory>

#include "ui/UiNode.h"

#include "editor/EditorSidebarContext.h"
#include "panels/ParamPanel.h"
namespace cec {
namespace editor {

struct EditorContext;
class MapOverviewPanel;
class RegionListPanel;

// 右侧栏容器（对象化控件树）：固定显示的地图综合面板、参数面板与操作提示，以及行政区列表子面板。
class RightPanelPanel : public core::UiNode {
public:
    RightPanelPanel(EditorSidebarContext ctx, std::unique_ptr<ParamPanel> param_panel);
    // 测试与旧调用兼容：从完整上下文同时构造侧栏上下文与参数面板。
    explicit RightPanelPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;
    void layoutSelf() override;

private:
    EditorSidebarContext ctx_;

    core::UiNode* content_group_ = nullptr;
    core::UiArrowButton* expand_btn_ = nullptr;
    core::UiArrowButton* collapse_btn_ = nullptr;

    // 地图综合面板（固定显示）：项目地图、地图名称、场景调试按钮与地图参数。
    MapOverviewPanel* map_overview_ = nullptr;
    // 参数面板（原左侧页签，现固定在右侧栏）与行政区列表子面板。
    core::UiHeader* header_param_ = nullptr;
    ParamPanel* param_panel_ = nullptr;
    RegionListPanel* region_list_ = nullptr;

    // 操作提示（固定显示）。
    core::UiSeparator* sep3_ = nullptr;
    core::UiHeader* header_tips_ = nullptr;
    core::UiLabel* tip_labels_[7] = {};
};

}  // namespace editor
}  // namespace cec
