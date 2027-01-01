#pragma once

#include <string>
#include <vector>

#include "scene/World.h"
#include "ui/UiNode.h"
#include "editor/RegionEditCommands.h"

#include "editor/EditorParamContext.h"
namespace cec {
namespace core {
class Ui;
}
namespace editor {


// 区域参数视图：编辑当前激活行政区的名称、颜色与删除。
class RegionParamView : public core::UiNode {
public:
    explicit RegionParamView(EditorParamContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;
    void layoutSelf() override;

private:
    EditorParamContext ctx_;
    RegionEditCommands commands_;
    core::UiHeader* header_region_name_ = nullptr;
    core::UiTextField* region_name_field_ = nullptr;
    core::UiHeader* header_region_color_ = nullptr;
    core::UiColorPicker* region_color_picker_ = nullptr;
    core::UiHeader* header_region_rgb_ = nullptr;
    core::UiNumberField* region_rgb_fields_[3] = {};
    core::UiHeader* header_region_group_ = nullptr;
    core::UiDropdown* region_group_dd_ = nullptr;
    std::vector<std::string> group_labels_;
    std::string group_list_sig_;
    int group_index_ = 0;
    int group_sync_region_ = -1;
    int group_sync_group_ = -1;
    core::UiButton* delete_region_button_ = nullptr;
    std::string name_edit_;
    float rgb_[3] = {0.0f, 0.0f, 0.0f};
    core::Vec3 picker_color_{};
    int picker_region_id_ = 0;
};

}  // namespace editor
}  // namespace cec
