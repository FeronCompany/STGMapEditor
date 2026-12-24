#pragma once

#include <string>
#include <vector>

#include "math/Math.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 右侧栏面板（对象化控件树）：项目地图选择、场景概览、实体与行政区列表、操作提示。
class RightPanelPanel : public core::UiNode {
public:
    explicit RightPanelPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    static constexpr int kMaxEntityRows = 64;
    static constexpr int kMaxRegionRows = 32;

    EditorContext& ctx_;
    std::vector<std::string> map_label_storage_;
    std::vector<const char*> map_label_ptrs_;
    int map_selector_index_ = 0;
    int last_active_map_ = -1;

    core::UiNode* content_group_ = nullptr;
    core::UiNode* overview_group_ = nullptr;

    core::UiArrowButton* expand_btn_ = nullptr;
    core::UiArrowButton* collapse_btn_ = nullptr;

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
    core::UiLabel* scene_grid_label_ = nullptr;
    core::UiLabel* scene_verts_label_ = nullptr;
    core::UiLabel* scene_counts_label_ = nullptr;
    core::UiHeader* header_objects_ = nullptr;
    core::UiListRow* entity_rows_[kMaxEntityRows] = {};
    core::UiPaint* entity_icons_[kMaxEntityRows] = {};
    core::UiLabel* more_label_ = nullptr;
    core::UiSeparator* sep2_ = nullptr;

    core::UiHeader* header_regions_ = nullptr;
    core::UiColorBlock* region_swatches_[kMaxRegionRows] = {};
    core::UiLabel* region_names_[kMaxRegionRows] = {};
    core::UiLabel* region_areas_[kMaxRegionRows] = {};
    core::UiSeparator* sep3_ = nullptr;
    core::UiHeader* header_tips_ = nullptr;
    core::UiLabel* tip_labels_[7] = {};
    core::UiPaint* tooltip_paint_ = nullptr;

    std::string map_name_edit_;

    // 实体行动态状态
    int entity_kind_[kMaxEntityRows] = {};  // 0=空, 1=物体, 2=光源
    int entity_actor_id_[kMaxEntityRows] = {};
    int entity_light_index_[kMaxEntityRows] = {};
    int entity_icon_cx_[kMaxEntityRows] = {};
    int entity_icon_cy_[kMaxEntityRows] = {};
    core::Vec3 entity_icon_color_[kMaxEntityRows];
    std::string entity_label_storage_[kMaxEntityRows];

    // 行政区行动态状态
    core::Vec3 region_color_[kMaxRegionRows];
    std::string region_name_storage_[kMaxRegionRows];
    std::string region_area_storage_[kMaxRegionRows];
};

}  // namespace editor
}  // namespace cec