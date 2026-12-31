#pragma once

#include "editor/ObjectEditCommands.h"
#include "ui/UiNode.h"

#include "editor/EditorParamContext.h"
namespace cec {
namespace core {
class Actor;
}
namespace editor {


// 对象物理参数视图：Actor 级物理开关与运动参数。
class ObjectPhysicsParamView {
public:
    ObjectPhysicsParamView(EditorParamContext ctx, core::UiNode& owner);

    // 排布并绘制物理参数，cy 为当前纵向位置，返回绘制后的位置。
    void draw(core::Ui& ui, core::Actor* actor, int cx, int& cy, int cw, int scroll_top, int panel_bottom);
    void hide();

private:
    core::Actor* selectedActor() const;

    EditorParamContext ctx_;
    ObjectEditCommands commands_;
    core::UiHeader* header_physics_ = nullptr;
    core::UiCheckbox* phys_enable_ = nullptr;
    core::UiLabel* phys_hint_ = nullptr;
    core::UiButton* phys_motion_btns_[3] = {};
    core::UiCheckbox* phys_manual_mass_ = nullptr;
    core::UiNumberField* phys_mass_ = nullptr;
    core::UiSlider* phys_lin_damp_ = nullptr;
    core::UiSlider* phys_ang_damp_ = nullptr;
    core::UiCheckbox* phys_lock_ = nullptr;
    core::UiNumberField* phys_iv_[3] = {};
    core::UiNumberField* phys_iav_[3] = {};
    float phys_mass_value_ = 0.0f;
    float phys_lin_damp_value_ = 0.0f;
    float phys_ang_damp_value_ = 0.05f;
    float phys_iv_value_[3] = {0.0f, 0.0f, 0.0f};
    float phys_iav_value_[3] = {0.0f, 0.0f, 0.0f};
};

}  // namespace editor
}  // namespace cec
