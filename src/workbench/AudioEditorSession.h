#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "audio/AudioAsset.h"
#include "editor/AudioPlayer.h"

namespace cec {
namespace editor {

struct EditorContext;
struct EditorViewContext;

constexpr float kAudioMinSelectionSeconds = 0.05f;

// 音频编辑器会话：工作台与其子视图共享的音频文档、编辑状态、试听播放器与撤销历史。
struct AudioEditorSession {
    struct AudioEditState {
        float trim_start = 0.0f;
        float trim_end = 0.0f;
        float gain_db = 0.0f;
        float fade_in_ms = 0.0f;
        float fade_out_ms = 0.0f;
        bool normalize = false;
    };

    // 打开指定相对路径的音频资产；成功返回 0。
    int openForAudio(const EditorViewContext& ctx, const std::string& relative_path);
    // 磁盘上的音频内容变化后重新加载。
    void reloadFromDisk(const EditorViewContext& ctx);
    // 读取源音频与已应用剪辑设置。
    bool loadEditorState(const EditorViewContext& ctx, core::AudioAssetData* source_out, AudioEditState* applied_out);
    // 当前参数是否与已应用设置不同。
    bool modified() const;

    void stopPreview();
    void invalidatePreview();
    void updatePreview();
    bool startPreview();

    AudioEditState neutralState() const;
    AudioEditState currentState() const;
    AudioEditState sanitizedState(const AudioEditState& state) const;
    void applyStateToWorking(const AudioEditState& state);
    bool stateEquals(const AudioEditState& a, const AudioEditState& b) const;
    bool stateIsNeutral(const AudioEditState& state) const;
    void sanitizeParameters();
    void rebuildWaveform();
    AudioEditState stateFromEditInfo(const core::AudioEditInfo& edit, unsigned long long source_frames,
                                     int sample_rate) const;
    core::AudioEditInfo editInfoFromState(const AudioEditState& state) const;
    bool renderState(const AudioEditState& state, core::AudioAssetData* out, std::size_t* clipped_frames) const;
    bool writeState(const EditorViewContext& ctx, const AudioEditState& state, std::string* error,
                    std::size_t* clipped_samples = nullptr);
    bool applyChanges(const EditorViewContext& ctx);
    bool save(const EditorViewContext& ctx);
    bool restoreOriginalAudio(const EditorViewContext& ctx);
    void cancelAndReturn(const EditorViewContext& ctx);
    void pushHistory(std::vector<AudioEditState>* stack, const AudioEditState& state);
    bool undo(const EditorViewContext& ctx);
    bool redo(const EditorViewContext& ctx);
    bool canUndo() const { return !undo_stack_.empty(); }
    bool canRedo() const { return !redo_stack_.empty(); }
    std::string formatTime(double seconds) const;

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
};

}  // namespace editor
}  // namespace cec
