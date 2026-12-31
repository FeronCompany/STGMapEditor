#pragma once

#include <chrono>

#include "ui/UiNode.h"

#include "editor/EditorShellContext.h"
namespace cec {
namespace editor {


// 底部状态栏面板（对象化控件树）：状态文本与相机信息。
class BottomBarPanel : public core::UiNode {
public:
    explicit BottomBarPanel(EditorShellContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorShellContext ctx_;
    core::UiLabel* status_label_ = nullptr;
    core::UiLabel* camera_label_ = nullptr;
    bool frame_time_valid_ = false;
    std::chrono::steady_clock::time_point frame_time_sample_time_;
    float cached_frame_ms_ = 0.0f;
};

}  // namespace editor
}  // namespace cec
