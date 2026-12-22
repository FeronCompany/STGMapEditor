#pragma once

#include <string>
#include <vector>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 地形面板（对象化控件树）：标题、雕刻模式按钮、笔刷滑块、操作按钮、显示开关与状态文本。
class TerrainSectionPanel : public core::UiNode {
public:
    explicit TerrainSectionPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorContext& ctx_;
    core::UiHeader* header_ = nullptr;
    core::UiButton* sculpt_buttons_[5] = {};
    core::UiSlider* radius_slider_ = nullptr;
    core::UiSlider* strength_slider_ = nullptr;
    core::UiButton* hills_button_ = nullptr;
    core::UiButton* flatten_button_ = nullptr;
    core::UiButton* undo_button_ = nullptr;
    core::UiCheckbox* show_regions_box_ = nullptr;
    core::UiCheckbox* show_contours_box_ = nullptr;
    core::UiCheckbox* antialias_box_ = nullptr;
    core::UiSeparator* separator_ = nullptr;
    core::UiLabel* cursor_label_ = nullptr;
    core::UiLabel* peak_label_ = nullptr;
    core::UiLabel* mat_label_ = nullptr;
    core::UiDropdown* mat_dd_ = nullptr;
    core::UiButton* mat_edit_ = nullptr;
    std::vector<std::string> mat_item_labels_;
    std::vector<std::string> mat_item_ids_;
    std::vector<const char*> mat_item_ptrs_;
    int mat_index_ = -1;
    unsigned long long mat_list_revision_ = 0;
    void rebuildMaterialItems();
};

}  // namespace editor
}  // namespace cec