#pragma once

#include <memory>

#include "ui/UiNode.h"

#include "editor/EditorParamContext.h"
namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {

class LightSectionPanel;
class ObjectParamView;
class RegionParamView;

// 参数面板容器：根据当前选择显示对象、光源或区域参数视图，仅负责目标选择与子视图区域分配。
class ParamPanel : public core::UiNode {
public:
    explicit ParamPanel(EditorParamContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;
    void layoutSelf() override;

private:
    enum class Mode { Empty, Object, Light, Region };
    Mode currentMode() const;
    void drawScrollContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);

    EditorParamContext ctx_;
    core::UiScrollView* scroll_view_ = nullptr;
    LightSectionPanel* light_panel_ = nullptr;
    ObjectParamView* object_view_ = nullptr;
    RegionParamView* region_view_ = nullptr;
    core::UiLabel* empty_hint_ = nullptr;
};

}  // namespace editor
}  // namespace cec
