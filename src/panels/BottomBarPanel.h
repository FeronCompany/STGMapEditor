#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 底部状态栏面板（对象化控件树）：状态文本与相机信息。
class BottomBarPanel : public core::UiNode {
public:
    explicit BottomBarPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorContext& ctx_;
    core::UiLabel* status_label_ = nullptr;
    core::UiLabel* camera_label_ = nullptr;
};

}  // namespace editor
}  // namespace cec