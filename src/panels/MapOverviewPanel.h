#pragma once

#include <string>
#include <vector>

#include "ui/UiNode.h"

#include "editor/EditorSidebarContext.h"
namespace cec {
namespace editor {


// 右侧栏「地图综合面板」：项目地图选择与增删、地图命名、四个场景调试按钮与下方地图参数，固定显示。
class MapOverviewPanel : public core::UiNode {
public:
    explicit MapOverviewPanel(EditorSidebarContext ctx);
    // 返回内容排布所需的高度，供父容器分配后续区域。
    int preferredHeight() const;

protected:
    void drawSelf(core::Ui& ui) override;
    void layoutSelf() override;

private:
    EditorSidebarContext ctx_;
    std::vector<std::string> map_label_storage_;
    std::vector<const char*> map_label_ptrs_;
    int map_selector_index_ = 0;
    int last_active_map_ = -1;

    core::UiHeader* header_maps_ = nullptr;
    core::UiDropdown* map_dropdown_ = nullptr;
    core::UiButton* new_map_btn_ = nullptr;
    core::UiButton* delete_map_btn_ = nullptr;
    core::UiHeader* header_map_name_ = nullptr;
    core::UiTextField* map_name_field_ = nullptr;
    core::UiIconButton* play_btn_ = nullptr;
    core::UiIconButton* test_btn_ = nullptr;
    core::UiIconButton* pause_btn_ = nullptr;
    core::UiIconButton* end_btn_ = nullptr;
    core::UiSeparator* sep1_ = nullptr;

    core::UiCollapseHeader* overview_header_ = nullptr;
    core::UiGroupNode* overview_group_ = nullptr;
    core::UiLabel* scene_grid_label_ = nullptr;
    core::UiLabel* scene_verts_label_ = nullptr;
    core::UiLabel* scene_counts_label_ = nullptr;
    core::UiPaint* tooltip_paint_ = nullptr;

    std::string map_name_edit_;
};

}  // namespace editor
}  // namespace cec
