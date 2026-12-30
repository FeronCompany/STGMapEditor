#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "audio/AudioAsset.h"
#include "editor/AudioPlayer.h"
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
    const std::string& audioPath() const { return relative_path_; }
    const std::string& displayName() const { return display_name_; }
    bool modified() const;
    bool save();

    bool undo();
    bool redo();
    bool canUndo() const { return !undo_stack_.empty(); }
    bool canRedo() const { return !redo_stack_.empty(); }

    void layoutWorkbench(int width, int height) override;
    void handleInput() override;

protected:
    void drawSelf(core::Ui& ui) override;

private:
    friend class AudioEditorHeaderView;
    friend class AudioEditorSideView;
    friend class AudioEditorMainView;

    struct AudioEditState {
        float trim_start = 0.0f;
        float trim_end = 0.0f;
        float gain_db = 0.0f;
        float fade_in_ms = 0.0f;
        float fade_out_ms = 0.0f;
        bool normalize = false;
    };

    void stopPreview();
    void invalidatePreview();
    void updatePreview();
    bool startPreview();
    void sanitizeParameters();
    void rebuildWaveform();
    bool loadEditorState(core::AudioAssetData* source_out, AudioEditState* applied_out);
    AudioEditState neutralState() const;
    AudioEditState currentState() const;
    AudioEditState sanitizedState(const AudioEditState& state) const;
    void applyStateToWorking(const AudioEditState& state);
    bool stateEquals(const AudioEditState& a, const AudioEditState& b) const;
    bool stateIsNeutral(const AudioEditState& state) const;
    bool renderState(const AudioEditState& state, core::AudioAssetData* out, std::size_t* clipped_frames) const;
    core::AudioEditInfo editInfoFromState(const AudioEditState& state) const;
    AudioEditState stateFromEditInfo(const core::AudioEditInfo& edit, unsigned long long source_frames,
                                     int sample_rate) const;
    bool writeState(const AudioEditState& state, std::string* error, std::size_t* clipped_samples = nullptr);
    bool applyChanges();
    bool restoreOriginalAudio();
    void cancelAndReturn();
    void pushHistory(std::vector<AudioEditState>* stack, const AudioEditState& state);

    void drawHeader(core::Ui& ui);
    void drawSidePanel(core::Ui& ui);
    void drawMainPanel(core::Ui& ui);
    void drawWaveform(core::Ui& ui, const WorkbenchRect& box);
    void handleWaveformInteraction(const WorkbenchRect& box);
    std::string formatTime(double seconds) const;

    EditorContext& ctx_;
    std::string relative_path_;
    std::string display_name_;
    core::AudioAssetData source_data_;
    double source_duration_ = 0.0;
    bool load_ok_ = false;
    std::string error_;
    std::string status_;

    float trim_start_ = 0.0f;
    float trim_end_ = 0.0f;
    float gain_db_ = 0.0f;
    float fade_in_ms_ = 0.0f;
    float fade_out_ms_ = 0.0f;
    bool normalize_ = false;
    bool preview_loop_ = false;

    AudioPlayer preview_player_;
    bool preview_open_ = false;

    bool waveform_dragging_ = false;
    int waveform_drag_mode_ = 0;
    int waveform_drag_anchor_x_ = 0;
    float waveform_drag_anchor_seconds_ = 0.0f;
    bool waveform_drag_moved_ = false;
    std::vector<float> waveform_peaks_;
    float waveform_peak_max_ = 0.0f;

    AudioEditState applied_;
    std::vector<AudioEditState> undo_stack_;
    std::vector<AudioEditState> redo_stack_;
    WorkbenchRect header_rect_;
    WorkbenchRect side_rect_;
    WorkbenchRect main_rect_;
    WorkbenchRect waveform_rect_;
    AudioEditorHeaderView* header_view_ = nullptr;
    AudioEditorSideView* side_view_ = nullptr;
    AudioEditorMainView* main_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec
