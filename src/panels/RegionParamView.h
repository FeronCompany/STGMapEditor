#pragma once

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
    core::UiButton* delete_region_button_ = nullptr;
    std::string name_edit_;
    float rgb_[3] = {0.0f, 0.0f, 0.0f};
    core::Vec3 picker_color_{};
    int picker_region_id_ = 0;
};

}  // namespace editor
}  // namespace cec
