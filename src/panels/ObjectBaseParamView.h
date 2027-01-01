#pragma once

#include <string>
#include <vector>

#include "editor/ObjectEditCommands.h"
#include "math/Math.h"
#include "ui/UiNode.h"

#include "editor/EditorParamContext.h"
namespace cec {
namespace core {
class Actor;
}
namespace editor {


// 对象基础参数视图：选中 Actor 的标识、名称与变换。
class ObjectBaseParamView {
public:
    ObjectBaseParamView(EditorParamContext ctx, core::UiNode& owner);

    // 排布并绘制基础参数，cy 为当前纵向位置，返回绘制后的位置。
    void draw(core::Ui& ui, core::Actor* actor, int cx, int& cy, int cw);
    void hide();

private:
    EditorParamContext ctx_;
    ObjectEditCommands commands_;
    core::UiHeader* header_selected_ = nullptr;
    core::UiHeader* header_obj_name_ = nullptr;
    core::UiTextField* obj_name_field_ = nullptr;
    core::UiHeader* header_group_ = nullptr;
    core::UiDropdown* group_dd_ = nullptr;
    std::vector<std::string> group_labels_;
    std::string group_list_sig_;
    int group_index_ = 0;
    int group_sync_actor_ = -1;
    int group_sync_group_ = -1;
    core::UiHeader* header_transform_ = nullptr;
    core::UiButton* transform_btns_[3] = {};
    core::UiHeader* header_position_ = nullptr;
    core::UiNumberField* pos_fields_[3] = {};
    core::UiHeader* header_rotation_ = nullptr;
    core::UiNumberField* rot_fields_[3] = {};
    core::UiHeader* header_scale_ = nullptr;
    core::UiNumberField* scale_fields_[3] = {};
    std::string obj_name_edit_;
    float rot_deg_[3] = {0.0f, 0.0f, 0.0f};
    float obj_pos_value_[3] = {0.0f, 0.0f, 0.0f};
    float obj_scale_value_[3] = {1.0f, 1.0f, 1.0f};
};

}  // namespace editor
}  // namespace cec
