#pragma once

#include <functional>

#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

struct AudioEditorSession;

// 音频编辑器页签栏节点。
class AudioEditorHeaderView : public core::UiNode {
public:
    AudioEditorHeaderView(EditorViewContext ctx, const AudioEditorSession& session, std::function<void()> on_cancel,
                          std::function<void()> on_undo, std::function<void()> on_redo);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    const AudioEditorSession& session_;
    std::function<void()> on_cancel_;
    std::function<void()> on_undo_;
    std::function<void()> on_redo_;
};

// 音频编辑器参数侧栏节点。
class AudioEditorSideView : public core::UiNode {
public:
    AudioEditorSideView(EditorViewContext ctx, AudioEditorSession& session);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    AudioEditorSession& session_;
};

// 音频编辑器波形与试听主区域节点。
class AudioEditorMainView : public core::UiNode {
public:
    AudioEditorMainView(EditorViewContext ctx, AudioEditorSession& session);

    // 处理波形选区拖拽输入。
    void handleWaveformInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawWaveform(core::Ui& ui, const WorkbenchRect& box);

    EditorViewContext ctx_;
    AudioEditorSession& session_;
    WorkbenchRect waveform_rect_;
};

}  // namespace editor
}  // namespace cec
