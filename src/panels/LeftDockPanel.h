#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;

// 左侧 docker 面板（对象化控件树）：面板背景/拖拽手柄、页签、空提示，并承载当前工具子面板。
class LeftDockPanel : public core::UiNode {
public:
    explicit LeftDockPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    EditorApp* app_ = nullptr;
    core::UiDockTab* tabs_[5] = {};
    core::UiSeparator* separator_ = nullptr;
    core::UiLabel* empty_label_ = nullptr;
    bool has_section_ = false;
};

}  // namespace editor
}  // namespace cec