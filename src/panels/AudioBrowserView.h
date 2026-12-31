#pragma once

#include <string>
#include <vector>

#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {


// 音频浏览器视图：列出项目音频与内置音频，负责滚动、播放、右键菜单与删除确认。
class AudioBrowserView : public core::UiClipNode {
public:
    AudioBrowserView(EditorViewContext ctx);

    // 关闭可能展开的右键菜单。
    void clearMenu() { menu_audio_path_.clear(); }

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    struct AudioRow {
        std::string relative_path;
        std::string label;
        std::string tag;
        bool builtin = false;
    };

    void refreshRows();
    void drawSectionList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll, bool project_section);
    void drawAudioMenu(core::Ui& ui, int cx, int top, int cw, int bottom);
    void requestDeleteAudio(const std::string& relative_path);

    EditorViewContext ctx_;
    std::vector<AudioRow> project_audio_rows_;
    std::vector<AudioRow> builtin_audio_rows_;
    unsigned long long seen_audio_revision_ = 0;
    std::string seen_audio_root_;
    bool audio_project_expanded_ = true;
    bool audio_builtin_expanded_ = true;
    core::UiScrollView* project_scroll_view_ = nullptr;
    core::UiScrollView* builtin_scroll_view_ = nullptr;
    int row_pressed_id_ = 0;
    std::string menu_audio_path_;
    int menu_audio_x_ = 0;
    int menu_audio_y_ = 0;
};

}  // namespace editor
}  // namespace cec
