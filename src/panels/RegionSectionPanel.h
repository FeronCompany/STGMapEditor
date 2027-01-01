#pragma once

#include <string>

#include "math/Math.h"
#include "scene/World.h"
#include "ui/UiNode.h"

#include "editor/EditorLeftSectionContext.h"
namespace cec {
namespace editor {


// 行政区工具面板（对象化控件树）：新建、笔刷半径、区域列表与工具；区域参数子面板位于独立“参数面板”。
class RegionSectionPanel : public core::UiNode {
public:
    explicit RegionSectionPanel(EditorLeftSectionContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorLeftSectionContext ctx_;
    core::UiHeader* header_layer_ = nullptr;
    core::UiButton* new_region_button_ = nullptr;
    core::UiSlider* radius_slider_ = nullptr;
    core::UiHeader* header_pick_ = nullptr;
    core::UiButton* region_rows_[8] = {};
    core::UiColorBlock* region_chips_[8] = {};
    core::UiButton* erase_button_ = nullptr;
    core::UiButton* undo_button_ = nullptr;
    core::UiHeader* edge_header_ = nullptr;
    core::UiButton* edge_region_btn_ = nullptr;
    core::UiButton* edge_group_btn_ = nullptr;
};

}  // namespace editor
}  // namespace cec
