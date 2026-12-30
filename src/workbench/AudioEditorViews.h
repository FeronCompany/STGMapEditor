#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class AudioEditorWorkbench;

// 音频编辑器页签栏节点。
class AudioEditorHeaderView : public core::UiNode {
public:
    explicit AudioEditorHeaderView(AudioEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    AudioEditorWorkbench& workbench_;
};

// 音频编辑器参数侧栏节点。
class AudioEditorSideView : public core::UiNode {
public:
    explicit AudioEditorSideView(AudioEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    AudioEditorWorkbench& workbench_;
};

// 音频编辑器波形与试听主区域节点。
class AudioEditorMainView : public core::UiNode {
public:
    explicit AudioEditorMainView(AudioEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    AudioEditorWorkbench& workbench_;
};

}  // namespace editor
}  // namespace cec
