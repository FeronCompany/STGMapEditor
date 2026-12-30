#pragma once

#include <memory>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;
class LightSectionPanel;
class ObjectParamView;
class RegionParamView;

// 参数面板容器：根据当前选择显示对象、光源或区域参数视图，仅负责目标选择与子视图区域分配。
class ParamPanel : public core::UiNode {
public:
    explicit ParamPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;
    void layoutSelf() override;

private:
    enum class Mode { Empty, Object, Light, Region };
    Mode currentMode() const;

    EditorContext& ctx_;
    LightSectionPanel* light_panel_ = nullptr;
    ObjectParamView* object_view_ = nullptr;
    RegionParamView* region_view_ = nullptr;
    core::UiLabel* empty_hint_ = nullptr;
};

}  // namespace editor
}  // namespace cec
