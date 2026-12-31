#pragma once

#include <string>

#include "editor/AudioPlayer.h"
#include "ui/UiNode.h"
#include "editor/EditorDialogContext.h"

namespace cec {
namespace editor {


// 音频播放小窗：显示音频名称、播放/暂停按钮与可拖动进度条。
class AudioPlayerDialogPanel : public core::UiModalPanel {
public:
    explicit AudioPlayerDialogPanel(EditorDialogContext ctx);

    // 打开指定音频资产；重复调用会切换到新的音频。
    void open(const std::string& relative_path);
    // 关闭当前音频并释放播放设备。
    void close();
    void handleModalInput();

protected:
    void drawSelf(core::Ui& ui) override;
    void inputSelf(core::Ui& ui) override;

private:
    std::string formatTime(double seconds) const;

    EditorDialogContext ctx_;
    AudioPlayer player_;
    std::string relative_path_;
    std::string title_;
    std::string error_;
    double drag_position_ = 0.0;
    bool dragging_ = false;
    bool resume_after_drag_ = false;
    bool volume_dragging_ = false;
    core::UiIconButton* toggle_btn_ = nullptr;
    core::UiIconButton* mute_btn_ = nullptr;
    core::UiButton* close_btn_ = nullptr;
};

}  // namespace editor
}  // namespace cec
