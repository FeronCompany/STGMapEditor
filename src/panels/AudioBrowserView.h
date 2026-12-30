#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 音频浏览器视图：列出项目音频与内置音频，负责滚动、播放、右键菜单与删除确认。
class AudioBrowserView : public core::UiNode {
public:
    // 绘制单行回调：参数依次为 Ui、行 id、x、y、w、h、标题、标签、是否项目资产、是否当前激活。
    using RowPainter = std::function<bool(core::Ui&, int, int, int, int, int, const std::string&, const std::string&,
                                          bool, bool)>;

    AudioBrowserView(EditorContext& ctx, RowPainter row_painter);

    // 关闭可能展开的右键菜单。
    void clearMenu() { menu_audio_path_.clear(); }

protected:
    void drawSelf(core::Ui& ui) override;

private:
    struct AudioRow {
        std::string relative_path;
        std::string label;
        std::string tag;
        bool builtin = false;
    };

    void refreshRows();
    void drawAudioMenu(core::Ui& ui, int cx, int top, int cw, int bottom);
    void requestDeleteAudio(const std::string& relative_path);

    EditorContext& ctx_;
    RowPainter row_painter_;
    std::vector<AudioRow> project_audio_rows_;
    std::vector<AudioRow> builtin_audio_rows_;
    unsigned long long seen_audio_revision_ = 0;
    std::string seen_audio_root_;
    bool audio_project_expanded_ = true;
    bool audio_builtin_expanded_ = true;
    float project_audio_scroll_ = 0.0f;
    float builtin_audio_scroll_ = 0.0f;
    int row_pressed_id_ = 0;
    std::string menu_audio_path_;
    int menu_audio_x_ = 0;
    int menu_audio_y_ = 0;
};

}  // namespace editor
}  // namespace cec
