#pragma once

#include <string>

#include "math/Math.h"
#include "scene/World.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;

// 行政区面板（对象化控件树）：新建、笔刷半径、区域列表、名称/配色/RGB 编辑。
class RegionSectionPanel : public core::UiNode {
public:
    explicit RegionSectionPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    core::RegionInfo* findActiveRegion();
    void applyRegionName(const std::string& name);
    void applyRegionColorFromRgb();

    EditorApp* app_ = nullptr;
    core::UiHeader* header_layer_ = nullptr;
    core::UiButton* new_region_button_ = nullptr;
    core::UiSlider* radius_slider_ = nullptr;
    core::UiHeader* header_pick_ = nullptr;
    core::UiButton* region_rows_[8] = {};
    core::UiColorBlock* region_chips_[8] = {};
    core::UiButton* erase_button_ = nullptr;
    core::UiButton* undo_button_ = nullptr;
    core::UiCheckbox* show_regions_box_ = nullptr;
    core::UiHeader* header_name_ = nullptr;
    core::UiTextField* name_field_ = nullptr;
    core::UiHeader* header_color_ = nullptr;
    core::UiColorSwatch* color_swatches_[8] = {};
    core::UiColorPicker* color_picker_ = nullptr;
    core::UiHeader* header_rgb_ = nullptr;
    core::UiNumberField* rgb_fields_[3] = {};

    std::string name_edit_;
    core::Vec3 swatch_colors_[8];
    float rgb_[3] = {0.0f, 0.0f, 0.0f};
    core::Vec3 picker_color_{};
    int picker_region_id_ = 0;  // 调色盘当前对应的行政区，用于 postDraw 回写
};

}  // namespace editor
}  // namespace cec