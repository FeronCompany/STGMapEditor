#include "workbench/AudioEditorSession.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>

#include "editor/AudioService.h"
#include "editor/EditorPorts.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorStatus.h"
#include "i18n/I18n.h"

namespace cec {
namespace editor {

namespace detail_audio_session {

constexpr std::size_t kWaveformBuckets = 2048;
constexpr std::size_t kMaxHistorySteps = 24;

}  // namespace detail_audio_session
using namespace detail_audio_session;

int AudioEditorSession::openForAudio(const EditorViewContext& ctx, const std::string& relative_path) {
    relative_path_ = relative_path;
    display_name_ = std::filesystem::u8path(relative_path).stem().u8string();
    error_.clear();
    status_.clear();
    undo_stack_.clear();
    redo_stack_.clear();
    stopPreview();
    waveform_dragging_ = false;
    waveform_drag_mode_ = 0;
    load_ok_ = false;
    core::AudioAssetData source;
    AudioEditState applied;
    if (!loadEditorState(ctx, &source, &applied)) {
        source_data_ = core::AudioAssetData();
        source_duration_ = 0.0;
        waveform_peaks_.clear();
        waveform_peak_max_ = 0.0f;
        return -1;
    }
    source_data_ = std::move(source);
    source_duration_ = static_cast<double>(source_data_.frameCount()) / source_data_.sample_rate;
    load_ok_ = true;
    applied_ = sanitizedState(applied);
    applyStateToWorking(applied_);
    if (!stateIsNeutral(applied_)) {
        status_ = pick("已恢复上次的截取设置，可继续扩大、缩小或移动选区",
                       "Restored the last clip settings; adjust the selection again as needed");
    }
    rebuildWaveform();
    return 0;
}

void AudioEditorSession::reloadFromDisk(const EditorViewContext& ctx) {
    if (relative_path_.empty()) return;
    core::AudioAssetData source;
    AudioEditState applied;
    if (!loadEditorState(ctx, &source, &applied)) {
        return;
    }
    stopPreview();
    source_data_ = std::move(source);
    source_duration_ =
        static_cast<double>(source_data_.frameCount()) / source_data_.sample_rate;
    load_ok_ = true;
    applied_ = sanitizedState(applied);
    applyStateToWorking(applied_);
    undo_stack_.clear();
    redo_stack_.clear();
    rebuildWaveform();
    error_.clear();
    status_ = pick("已重新载入磁盘音频", "Reloaded from disk");
}

bool AudioEditorSession::loadEditorState(const EditorViewContext& ctx, core::AudioAssetData* source_out,
                                         AudioEditState* applied_out) {
    if (!source_out || !applied_out) return false;
    core::AudioAssetData source;
    core::AudioEditInfo edit;
    std::string load_error;
    if (!ctx.audios.loadSourceAsset(relative_path_, &source, &edit, &load_error)) {
        error_ = load_error.empty() ? pick("音频不存在或无法读取", "Audio not found or unreadable") : load_error;
        return false;
    }
    if (source.channels <= 0 || source.sample_rate <= 0 || source.samples.empty() || source.frameCount() == 0) {
        error_ = pick("音频数据为空或格式无效", "Audio data is empty or invalid");
        return false;
    }
    *applied_out = stateFromEditInfo(edit, source.frameCount(), source.sample_rate);
    *source_out = std::move(source);
    return true;
}

bool AudioEditorSession::modified() const {
    return load_ok_ && !stateEquals(currentState(), applied_);
}

void AudioEditorSession::stopPreview() {
    preview_player_.close();
    preview_open_ = false;
}

void AudioEditorSession::invalidatePreview() {
    if (preview_open_ || preview_player_.isOpen()) stopPreview();
}

void AudioEditorSession::updatePreview() {
    if (!preview_open_) return;
    if (preview_player_.isPlaying()) return;
    if (!preview_loop_) return;
    const double duration = preview_player_.durationSeconds();
    const double position = preview_player_.positionSeconds();
    if (duration <= 0.0 || position < duration - 0.05) return;
    std::string play_error;
    if (!preview_player_.play(&play_error)) {
        error_ = play_error.empty() ? pick("循环试听失败", "Loop preview failed") : play_error;
        stopPreview();
    }
}

AudioEditorSession::AudioEditState AudioEditorSession::neutralState() const {
    AudioEditState state;
    state.trim_start = 0.0f;
    state.trim_end = static_cast<float>(source_duration_);
    return state;
}

AudioEditorSession::AudioEditState AudioEditorSession::currentState() const {
    AudioEditState state;
    state.trim_start = trim_start_;
    state.trim_end = trim_end_;
    state.gain_db = gain_db_;
    state.fade_in_ms = fade_in_ms_;
    state.fade_out_ms = fade_out_ms_;
    state.normalize = normalize_;
    return state;
}

AudioEditorSession::AudioEditState AudioEditorSession::sanitizedState(const AudioEditState& state) const {
    AudioEditState out = state;
    const float duration = std::max(0.001f, static_cast<float>(source_duration_));
    out.trim_start = std::clamp(out.trim_start, 0.0f, duration);
    out.trim_end = std::clamp(out.trim_end, 0.0f, duration);
    const float min_length = std::min(kAudioMinSelectionSeconds, duration);
    if (out.trim_end < out.trim_start + min_length) out.trim_end = std::min(duration, out.trim_start + min_length);
    if (out.trim_end < out.trim_start + min_length) out.trim_start = std::max(0.0f, out.trim_end - min_length);
    const float selection_ms = std::max(0.0f, (out.trim_end - out.trim_start) * 1000.0f);
    out.fade_in_ms = std::clamp(out.fade_in_ms, 0.0f, selection_ms);
    out.fade_out_ms = std::clamp(out.fade_out_ms, 0.0f, selection_ms);
    out.gain_db = std::clamp(out.gain_db, -24.0f, 12.0f);
    return out;
}

void AudioEditorSession::applyStateToWorking(const AudioEditState& state) {
    trim_start_ = state.trim_start;
    trim_end_ = state.trim_end;
    gain_db_ = state.gain_db;
    fade_in_ms_ = state.fade_in_ms;
    fade_out_ms_ = state.fade_out_ms;
    normalize_ = state.normalize;
}

bool AudioEditorSession::stateEquals(const AudioEditState& a, const AudioEditState& b) const {
    return std::fabs(a.trim_start - b.trim_start) <= 1e-3f && std::fabs(a.trim_end - b.trim_end) <= 1e-3f &&
           std::fabs(a.gain_db - b.gain_db) <= 1e-2f && std::fabs(a.fade_in_ms - b.fade_in_ms) <= 0.1f &&
           std::fabs(a.fade_out_ms - b.fade_out_ms) <= 0.1f && a.normalize == b.normalize;
}

bool AudioEditorSession::stateIsNeutral(const AudioEditState& state) const {
    return stateEquals(state, neutralState());
}

void AudioEditorSession::sanitizeParameters() {
    if (!load_ok_) return;
    applyStateToWorking(sanitizedState(currentState()));
}

void AudioEditorSession::rebuildWaveform() {
    waveform_peaks_.clear();
    waveform_peak_max_ = 0.0f;
    if (!load_ok_ || source_data_.channels <= 0) return;
    const std::size_t source_frames = static_cast<std::size_t>(source_data_.frameCount());
    if (source_frames == 0) return;
    const std::size_t buckets = std::min(kWaveformBuckets, source_frames);
    waveform_peaks_.assign(buckets, 0.0f);
    const int channels = source_data_.channels;
    for (std::size_t bucket = 0; bucket < buckets; ++bucket) {
        const std::size_t begin = bucket * source_frames / buckets;
        std::size_t end = (bucket + 1) * source_frames / buckets;
        if (end <= begin) end = begin + 1;
        float peak = 0.0f;
        for (std::size_t frame = begin; frame < end && frame < source_frames; ++frame) {
            for (int channel = 0; channel < channels; ++channel) {
                const float value =
                    std::fabs(static_cast<float>(source_data_.samples[frame * static_cast<std::size_t>(channels) +
                                                                      static_cast<std::size_t>(channel)])) /
                    32768.0f;
                if (value > peak) peak = value;
            }
        }
        waveform_peaks_[bucket] = peak;
        if (peak > waveform_peak_max_) waveform_peak_max_ = peak;
    }
}

AudioEditorSession::AudioEditState AudioEditorSession::stateFromEditInfo(const core::AudioEditInfo& edit,
                                                                         unsigned long long source_frames,
                                                                         int sample_rate) const {
    AudioEditState state;
    if (source_frames == 0 || sample_rate <= 0) return state;
    state.trim_start = 0.0f;
    state.trim_end = static_cast<float>(static_cast<double>(source_frames) / static_cast<double>(sample_rate));
    if (!edit.has_edit) return state;
    state.trim_start = static_cast<float>(static_cast<double>(edit.start_frame) / sample_rate);
    state.trim_end = static_cast<float>(static_cast<double>(edit.end_frame) / sample_rate);
    state.gain_db = edit.gain_db;
    state.fade_in_ms = static_cast<float>(static_cast<double>(edit.fade_in_frames) * 1000.0 / sample_rate);
    state.fade_out_ms = static_cast<float>(static_cast<double>(edit.fade_out_frames) * 1000.0 / sample_rate);
    state.normalize = edit.normalize;
    return state;
}

core::AudioEditInfo AudioEditorSession::editInfoFromState(const AudioEditState& state) const {
    core::AudioEditInfo info;
    if (!load_ok_ || source_data_.sample_rate <= 0) return info;
    const AudioEditState safe = sanitizedState(state);
    const unsigned long long total_frames = source_data_.frameCount();
    if (total_frames == 0) return info;
    if (stateIsNeutral(safe)) {
        info.start_frame = 0;
        info.end_frame = total_frames;
        return info;
    }
    const double sample_rate = static_cast<double>(source_data_.sample_rate);
    unsigned long long start = static_cast<unsigned long long>(
        std::llround(std::max(0.0, static_cast<double>(safe.trim_start)) * sample_rate));
    start = std::min(start, total_frames - 1);
    unsigned long long end = static_cast<unsigned long long>(
        std::llround(std::max(0.0, static_cast<double>(safe.trim_end)) * sample_rate));
    end = std::clamp(end, start + 1, total_frames);
    info.has_edit = true;
    info.start_frame = start;
    info.end_frame = end;
    info.gain_db = safe.gain_db;
    info.normalize = safe.normalize;
    const unsigned long long frames = end - start;
    info.fade_in_frames = static_cast<unsigned int>(std::min<unsigned long long>(
        frames, static_cast<unsigned long long>(std::max(
                   0.0, static_cast<double>(safe.fade_in_ms) * 0.001 * sample_rate))));
    info.fade_out_frames = static_cast<unsigned int>(std::min<unsigned long long>(
        frames, static_cast<unsigned long long>(std::max(
                   0.0, static_cast<double>(safe.fade_out_ms) * 0.001 * sample_rate))));
    return info;
}

bool AudioEditorSession::renderState(const AudioEditState& state, core::AudioAssetData* out,
                                     std::size_t* clipped_samples) const {
    if (clipped_samples) *clipped_samples = 0;
    if (!out || !load_ok_) return false;
    const core::AudioEditInfo info = editInfoFromState(state);
    std::string apply_error;
    return core::applyAudioEdit(source_data_, info, out, &apply_error);
}

bool AudioEditorSession::writeState(const EditorViewContext& ctx, const AudioEditState& state, std::string* error,
                                    std::size_t* clipped_samples) {
    if (error) error->clear();
    if (clipped_samples) *clipped_samples = 0;
    if (!load_ok_) {
        if (error) *error = pick("音频数据无效", "Audio data is invalid");
        return false;
    }
    const AudioEditState safe = sanitizedState(state);
    const core::AudioEditInfo info = editInfoFromState(safe);
    std::string save_error;
    if (!ctx.audios.commitEditedAsset(relative_path_, source_data_, info, &save_error)) {
        if (error) *error = save_error.empty() ? pick("音频保存失败", "Failed to save audio") : save_error;
        return false;
    }
    return true;
}

bool AudioEditorSession::applyChanges(const EditorViewContext& ctx) {
    if (!load_ok_) return false;
    sanitizeParameters();
    if (!modified()) {
        status_ = pick("没有需要保存的修改", "No changes to save");
        return false;
    }
    const AudioEditState previous = applied_;
    const AudioEditState next = currentState();
    std::string write_error;
    if (!writeState(ctx, next, &write_error, nullptr)) {
        error_ = write_error.empty() ? pick("音频保存失败", "Failed to save audio") : write_error;
        return false;
    }
    pushHistory(&undo_stack_, previous);
    redo_stack_.clear();
    applied_ = next;
    stopPreview();
    error_.clear();
    status_ = pick("已保存剪辑，原始音频仍可重新调整", "Clip saved; the original remains available for re-editing");
    ctx.status.setStatusTransient(status_, 4.0f);
    return true;
}

bool AudioEditorSession::save(const EditorViewContext& ctx) { return applyChanges(ctx); }

bool AudioEditorSession::restoreOriginalAudio(const EditorViewContext& ctx) {
    if (!load_ok_ || stateIsNeutral(applied_)) {
        status_ = pick("当前已是原始音频", "Already using the original audio");
        return false;
    }
    const AudioEditState previous = applied_;
    std::string write_error;
    if (!writeState(ctx, neutralState(), &write_error, nullptr)) {
        error_ = write_error.empty() ? pick("恢复原始音频失败", "Failed to restore the original audio") : write_error;
        return false;
    }
    pushHistory(&undo_stack_, previous);
    redo_stack_.clear();
    applied_ = neutralState();
    applyStateToWorking(applied_);
    stopPreview();
    error_.clear();
    status_ = pick("已恢复完整原始音频", "Restored the full original audio");
    ctx.status.setStatusTransient(status_, 3.0f);
    return true;
}

void AudioEditorSession::cancelAndReturn(const EditorViewContext& ctx) {
    stopPreview();
    if (modified()) {
        applyStateToWorking(applied_);
        error_.clear();
        ctx.status.setStatusTransient(pick("已取消未保存的修改", "Discarded unsaved edits"), 2.0f);
    }
    ctx.workbenches.returnToMainWorkbench();
}

void AudioEditorSession::pushHistory(std::vector<AudioEditState>* stack, const AudioEditState& state) {
    if (!stack) return;
    stack->push_back(state);
    if (stack->size() > kMaxHistorySteps) stack->erase(stack->begin());
}

bool AudioEditorSession::undo(const EditorViewContext& ctx) {
    if (!load_ok_ || undo_stack_.empty()) {
        status_ = pick("没有可撤销的操作", "Nothing to undo");
        return false;
    }
    const AudioEditState target = undo_stack_.back();
    std::string write_error;
    if (!writeState(ctx, target, &write_error, nullptr)) {
        error_ = write_error.empty() ? pick("恢复音频失败", "Failed to restore audio") : write_error;
        return false;
    }
    pushHistory(&redo_stack_, applied_);
    undo_stack_.pop_back();
    applied_ = target;
    applyStateToWorking(target);
    stopPreview();
    error_.clear();
    status_ = pick("已撤销音频修改", "Audio change undone");
    ctx.status.setStatusTransient(status_, 2.0f);
    return true;
}

bool AudioEditorSession::redo(const EditorViewContext& ctx) {
    if (!load_ok_ || redo_stack_.empty()) {
        status_ = pick("没有可重做的操作", "Nothing to redo");
        return false;
    }
    const AudioEditState target = redo_stack_.back();
    std::string write_error;
    if (!writeState(ctx, target, &write_error, nullptr)) {
        error_ = write_error.empty() ? pick("恢复音频失败", "Failed to restore audio") : write_error;
        return false;
    }
    pushHistory(&undo_stack_, applied_);
    redo_stack_.pop_back();
    applied_ = target;
    applyStateToWorking(target);
    stopPreview();
    error_.clear();
    status_ = pick("已重做音频修改", "Audio change redone");
    ctx.status.setStatusTransient(status_, 2.0f);
    return true;
}

std::string AudioEditorSession::formatTime(double seconds) const {
    const double clamped = std::max(0.0, seconds);
    const int minutes = static_cast<int>(clamped / 60.0);
    const double remainder = clamped - static_cast<double>(minutes) * 60.0;
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%02d:%05.2f", minutes, remainder);
    return buffer;
}

bool AudioEditorSession::startPreview() {
    if (!load_ok_) return false;
    sanitizeParameters();
    core::AudioAssetData preview;
    std::size_t clipped = 0;
    if (!renderState(currentState(), &preview, &clipped)) {
        error_ = pick("选区为空或无效，无法试听", "The selection is empty or invalid");
        return false;
    }
    preview_player_.close();
    preview_open_ = false;
    std::string play_error;
    if (!preview_player_.open(preview, &play_error)) {
        error_ = play_error.empty() ? pick("无法打开试听播放器", "Failed to open the preview player") : play_error;
        return false;
    }
    preview_player_.setVolume(0.8f, nullptr);
    if (!preview_player_.play(&play_error)) {
        error_ = play_error.empty() ? pick("试听播放失败", "Failed to start preview") : play_error;
        preview_player_.close();
        return false;
    }
    preview_open_ = true;
    error_.clear();
    return true;
}

}  // namespace editor
}  // namespace cec
