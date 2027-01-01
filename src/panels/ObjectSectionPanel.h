#pragma once

#include <string>

#include "math/Math.h"
#include "ui/UiNode.h"

#include "editor/EditorLeftSectionContext.h"
namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {


// 左侧“物体”工具面板（对象化控件树）：承载基础物体放置区（几何体 / 物理 / 光源分类）；
// 光源已并入基础物体面板，点光源/圆锥光源/定向光源作为独立分类存在；
// 各类物体、光源、太阳等参数子面板统一位于独立“参数面板”（ParamPanel）。
class ObjectSectionPanel : public core::UiNode {
public:
    explicit ObjectSectionPanel(EditorLeftSectionContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;
    void endDraw(core::Ui& ui) override;

private:
    void drawClassMenu(core::Ui& ui);
    EditorLeftSectionContext ctx_;
    core::UiTab* tabs_[3] = {};
    int active_tab_ = 0;
    core::UiSeparator* sep_top_ = nullptr;
    core::UiHeader* custom_header_ = nullptr;
    core::UiLabel* custom_hint_ = nullptr;
    core::UiButton* create_class_btn_ = nullptr;
    static constexpr int kCustomRows = 32;
    core::UiListRow* custom_rows_[kCustomRows] = {};
    std::string custom_row_keys_[kCustomRows];
    core::UiScrollView* custom_scroll_view_ = nullptr;
    bool class_menu_open_ = false;
    std::string class_menu_key_;
    int class_menu_x_ = 0;
    int class_menu_y_ = 0;
    // 基础物体面板内的“光源”分类：展开后统一列出点光源 / 圆锥光源 / 定向光源，
    // 以及太阳（布置太阳）与天空（添加天空）两个场景级光源/环境条目。
    core::UiCollapseHeader* cat_lights_ = nullptr;
    bool light_expanded_ = true;
    core::UiListRow* light_type_rows_[3] = {};
    core::UiPaint* light_type_icons_[3] = {};
    int light_type_icon_x_[3] = {};
    int light_type_icon_y_[3] = {};
    core::Rgba light_type_icon_color_[3] = {};
    core::UiListRow* sun_row_ = nullptr;
    core::UiPaint* sun_icon_ = nullptr;
    int sun_icon_x_ = 0;
    int sun_icon_y_ = 0;
    core::Rgba sun_icon_color_{};
    core::UiListRow* sky_row_ = nullptr;
    core::UiPaint* sky_icon_ = nullptr;
    int sky_icon_x_ = 0;
    int sky_icon_y_ = 0;
    core::Rgba sky_icon_color_{};

    core::UiCollapseHeader* cat_geometry_ = nullptr;
    core::UiCollapseHeader* cat_physics_ = nullptr;
    core::UiCollapseHeader* cat_audio_ = nullptr;
    core::UiCollapseHeader* cat_camera_ = nullptr;
    bool camera_expanded_ = true;
    core::UiListRow* camera_row_ = nullptr;
    core::UiPaint* camera_icon_ = nullptr;
    int camera_icon_x_ = 0;
    int camera_icon_y_ = 0;
    core::Rgba camera_icon_color_{};
    core::UiCollapseHeader* cat_character_ = nullptr;
    bool character_expanded_ = true;
    core::UiListRow* player_row_ = nullptr;
    core::UiPaint* player_icon_ = nullptr;
    int player_icon_x_ = 0;
    int player_icon_y_ = 0;
    core::Rgba player_icon_color_{};
    core::UiListRow* audio_source_row_ = nullptr;
    core::UiPaint* audio_source_icon_ = nullptr;
    int audio_icon_x_ = 0;
    int audio_icon_y_ = 0;
    core::Rgba audio_icon_color_{};
    core::UiListRow* primitive_rows_[7] = {};
    core::UiPaint* primitive_icons_[7] = {};
    core::UiListRow* collision_volume_row_ = nullptr;
    core::UiPaint* collision_volume_icon_ = nullptr;
    int collision_icon_x_ = 0;
    int collision_icon_y_ = 0;
    core::Rgba collision_icon_color_{};
    core::UiButton* no_placement_btn_ = nullptr;
    core::UiSlider* place_size_slider_ = nullptr;
    core::UiSeparator* sep_sel_ = nullptr;

    // 组子面板：添加/删除组、组列表选择与组名称编辑。
    static constexpr int kGroupRows = 12;
    core::UiHeader* group_header_ = nullptr;
    core::UiButton* group_add_btn_ = nullptr;
    core::UiListRow* group_rows_[kGroupRows] = {};
    core::UiColorBlock* group_chips_[kGroupRows] = {};
    std::string group_row_labels_[kGroupRows];
    core::UiLabel* group_name_label_ = nullptr;
    core::UiTextField* group_name_field_ = nullptr;
    core::UiLabel* group_color_label_ = nullptr;
    core::UiColorPicker* group_color_picker_ = nullptr;
    core::UiButton* group_delete_btn_ = nullptr;
    std::string group_name_edit_;
    core::Vec3 group_color_pick_{1.0f, 1.0f, 1.0f};
    int group_color_sync_id_ = 0;
    core::Vec3 group_color_sync_source_{1.0f, 1.0f, 1.0f};
    int group_name_synced_id_ = -1;
    std::string group_name_synced_;
    int selected_group_id_ = 0;

    int prim_icon_x_[7] = {};
    int prim_icon_y_[7] = {};
    core::Rgba prim_icon_color_[7] = {};
};

}  // namespace editor
}  // namespace cec
