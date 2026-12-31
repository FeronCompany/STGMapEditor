#pragma once

#include "ui/UiNode.h"

#include "editor/EditorSidebarContext.h"
namespace cec {
namespace editor {

class MapOverviewPanel;
class ObjectListPanel;
class RegionListPanel;

// 右侧栏容器（对象化控件树）：固定显示的地图综合面板与操作提示，以及按左侧页签切换显示的对象浏览 / 行政区列表子面板。
class RightPanelPanel : public core::UiNode {
public:
    explicit RightPanelPanel(EditorSidebarContext ctx);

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
    // 对象浏览列表 / 行政区列表子面板：仅左侧切到对应页签时显示。
    ObjectListPanel* object_list_ = nullptr;
    RegionListPanel* region_list_ = nullptr;

    // 操作提示（固定显示）。
    core::UiSeparator* sep3_ = nullptr;
    core::UiHeader* header_tips_ = nullptr;
    core::UiLabel* tip_labels_[7] = {};
};

}  // namespace editor
}  // namespace cec
