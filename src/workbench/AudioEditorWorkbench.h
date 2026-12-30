#pragma once

#include <string>

#include "audio/AudioAsset.h"
#include "workbench/AudioEditorSession.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

struct EditorContext;
class AudioEditorHeaderView;
class AudioEditorSideView;
class AudioEditorMainView;

// 音频编辑器工作台：查看波形、选择可播放片段，调整增益/淡入淡出/归一化并试听。
// 原始音频与当前剪辑状态保存在 .pdaudio 旁边，应用后仍可重新选择任意片段。
class AudioEditorWorkbench : public Workbench {
public:
    explicit AudioEditorWorkbench(EditorContext& ctx);
    ~AudioEditorWorkbench() override = default;

    WorkbenchKind kind() const override { return WorkbenchKind::AudioEditor; }
    const char* id() const override { return "audio_editor"; }

    // 打开指定相对路径的音频资产；成功返回 0。
    int openForAudio(const std::string& relative_path);
    // 磁盘上的音频内容变化后重新加载。
    void reloadFromDisk();
    void onActivated() override {}
    void onDeactivated() override;
    const std::string& audioPath() const { return session_.relative_path_; }
    const std::string& displayName() const { return session_.display_name_; }
    std::string tabTitle() const override { return session_.display_name_; }
    bool modified() const override;
    bool save();
    bool handleSave() override {
        save();
        return true;
    }

    bool undo();
    bool handleUndo() override {
        undo();
        return true;
    }
    bool redo();
    bool canUndo() const { return session_.canUndo(); }
    bool canRedo() const { return session_.canRedo(); }
    bool renderViewport() override { return true; }

    void layoutWorkbench(int width, int height) override;
    void handleInput() override;

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void cancelAndReturn();

    AudioEditorSession session_;
    WorkbenchRect header_rect_;
    WorkbenchRect side_rect_;
    WorkbenchRect main_rect_;
    AudioEditorHeaderView* header_view_ = nullptr;
    AudioEditorSideView* side_view_ = nullptr;
    AudioEditorMainView* main_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec
