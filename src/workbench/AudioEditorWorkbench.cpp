#include "workbench/AudioEditorWorkbench.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "workbench/AudioEditorViews.h"
#include "diagnostics/Log.h"
#include "editor/AudioService.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_audio_editor {
constexpr int kIdBack = 2170000;
constexpr int kIdUndo = 2170001;
constexpr int kIdRedo = 2170002;
constexpr int kIdStart = 2170010;
constexpr int kIdEnd = 2170011;
constexpr int kIdSelectAll = 2170012;
constexpr int kIdGain = 2170013;
constexpr int kIdFadeIn = 2170014;
constexpr int kIdFadeOut = 2170015;
constexpr int kIdNormalize = 2170016;
constexpr int kIdPreview = 2170017;
constexpr int kIdLoop = 2170018;
constexpr int kIdRestoreOriginal = 2170021;
constexpr std::size_t kWaveformBuckets = 2048;
constexpr std::size_t kMaxHistorySteps = 24;
constexpr float kMinSelectionSeconds = 0.05f;

double niceTimeStep(double duration) {
    const double steps[] = {0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0};
    const double raw = std::max(0.001, duration / 6.0);
    for (double step : steps) {
        if (step >= raw) return step;
    }
    return steps[sizeof(steps) / sizeof(steps[0]) - 1];
}
}  // namespace detail_audio_editor
using namespace detail_audio_editor;

AudioEditorWorkbench::AudioEditorWorkbench(EditorContext& ctx) : Workbench(ctx), ctx_(ctx) {
    header_view_ = static_cast<AudioEditorHeaderView*>(addChild(std::make_unique<AudioEditorHeaderView>(*this)));
    side_view_ = static_cast<AudioEditorSideView*>(addChild(std::make_unique<AudioEditorSideView>(*this)));
    main_view_ = static_cast<AudioEditorMainView*>(addChild(std::make_unique<AudioEditorMainView>(*this)));
}

int AudioEditorWorkbench::openForAudio(const std::string& relative_path) {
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
    if (!loadEditorState(&source, &applied)) {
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

void AudioEditorWorkbench::reloadFromDisk() {
    if (relative_path_.empty()) return;
    core::AudioAssetData source;
    AudioEditState applied;
    if (!loadEditorState(&source, &applied)) {
        return;
    }
    stopPreview();
    source_data_ = std::move(source);
    source_duration_ = static_cast<double>(source_data_.frameCount()) / source_data_.sample_rate;
    load_ok_ = true;
    applied_ = sanitizedState(applied);
    applyStateToWorking(applied_);
    undo_stack_.clear();
    redo_stack_.clear();
    rebuildWaveform();
    error_.clear();
    status_ = pick("已重新载入磁盘音频", "Reloaded from disk");
}

bool AudioEditorWorkbench::loadEditorState(core::AudioAssetData* source_out, AudioEditState* applied_out) {
    if (!source_out || !applied_out) return false;
    core::AudioAssetData source;
    core::AudioEditInfo edit;
    std::string load_error;
    if (!ctx_.audios.loadSourceAsset(relative_path_, &source, &edit, &load_error)) {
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

void AudioEditorWorkbench::onDeactivated() { stopPreview(); }

bool AudioEditorWorkbench::modified() const {
    return load_ok_ && !stateEquals(currentState(), applied_);
}

void AudioEditorWorkbench::stopPreview() {
    preview_player_.close();
    preview_open_ = false;
}

void AudioEditorWorkbench::invalidatePreview() {
    if (preview_open_ || preview_player_.isOpen()) stopPreview();
}

void AudioEditorWorkbench::updatePreview() {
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

AudioEditorWorkbench::AudioEditState AudioEditorWorkbench::neutralState() const {
    AudioEditState state;
    state.trim_start = 0.0f;
    state.trim_end = static_cast<float>(source_duration_);
    return state;
}

AudioEditorWorkbench::AudioEditState AudioEditorWorkbench::currentState() const {
    AudioEditState state;
    state.trim_start = trim_start_;
    state.trim_end = trim_end_;
    state.gain_db = gain_db_;
    state.fade_in_ms = fade_in_ms_;
    state.fade_out_ms = fade_out_ms_;
    state.normalize = normalize_;
    return state;
}

AudioEditorWorkbench::AudioEditState AudioEditorWorkbench::sanitizedState(const AudioEditState& state) const {
    AudioEditState out = state;
    const float duration = std::max(0.001f, static_cast<float>(source_duration_));
    out.trim_start = std::clamp(out.trim_start, 0.0f, duration);
    out.trim_end = std::clamp(out.trim_end, 0.0f, duration);
    const float min_length = std::min(kMinSelectionSeconds, duration);
    if (out.trim_end < out.trim_start + min_length) out.trim_end = std::min(duration, out.trim_start + min_length);
    if (out.trim_end < out.trim_start + min_length) out.trim_start = std::max(0.0f, out.trim_end - min_length);
    const float selection_ms = std::max(0.0f, (out.trim_end - out.trim_start) * 1000.0f);
    out.fade_in_ms = std::clamp(out.fade_in_ms, 0.0f, selection_ms);
    out.fade_out_ms = std::clamp(out.fade_out_ms, 0.0f, selection_ms);
    out.gain_db = std::clamp(out.gain_db, -24.0f, 12.0f);
    return out;
}

void AudioEditorWorkbench::applyStateToWorking(const AudioEditState& state) {
    trim_start_ = state.trim_start;
    trim_end_ = state.trim_end;
    gain_db_ = state.gain_db;
    fade_in_ms_ = state.fade_in_ms;
    fade_out_ms_ = state.fade_out_ms;
    normalize_ = state.normalize;
}

bool AudioEditorWorkbench::stateEquals(const AudioEditState& a, const AudioEditState& b) const {
    return std::fabs(a.trim_start - b.trim_start) <= 1e-3f && std::fabs(a.trim_end - b.trim_end) <= 1e-3f &&
           std::fabs(a.gain_db - b.gain_db) <= 1e-2f && std::fabs(a.fade_in_ms - b.fade_in_ms) <= 0.1f &&
           std::fabs(a.fade_out_ms - b.fade_out_ms) <= 0.1f && a.normalize == b.normalize;
}

bool AudioEditorWorkbench::stateIsNeutral(const AudioEditState& state) const {
    return stateEquals(state, neutralState());
}

void AudioEditorWorkbench::sanitizeParameters() {
    if (!load_ok_) return;
    applyStateToWorking(sanitizedState(currentState()));
}

void AudioEditorWorkbench::rebuildWaveform() {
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

AudioEditorWorkbench::AudioEditState AudioEditorWorkbench::stateFromEditInfo(const core::AudioEditInfo& edit,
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

core::AudioEditInfo AudioEditorWorkbench::editInfoFromState(const AudioEditState& state) const {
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

bool AudioEditorWorkbench::renderState(const AudioEditState& state, core::AudioAssetData* out,
                                       std::size_t* clipped_samples) const {
    if (clipped_samples) *clipped_samples = 0;
    if (!out || !load_ok_) return false;
    const core::AudioEditInfo info = editInfoFromState(state);
    std::string apply_error;
    return core::applyAudioEdit(source_data_, info, out, &apply_error);
}

bool AudioEditorWorkbench::writeState(const AudioEditState& state, std::string* error,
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
    if (!ctx_.audios.commitEditedAsset(relative_path_, source_data_, info, &save_error)) {
        if (error) *error = save_error.empty() ? pick("音频保存失败", "Failed to save audio") : save_error;
        return false;
    }
    return true;
}

bool AudioEditorWorkbench::applyChanges() {
    if (!load_ok_) return false;
    sanitizeParameters();
    if (!modified()) {
        status_ = pick("没有需要保存的修改", "No changes to save");
        return false;
    }
    const AudioEditState previous = applied_;
    const AudioEditState next = currentState();
    std::string write_error;
    if (!writeState(next, &write_error, nullptr)) {
        error_ = write_error.empty() ? pick("音频保存失败", "Failed to save audio") : write_error;
        return false;
    }
    pushHistory(&undo_stack_, previous);
    redo_stack_.clear();
    applied_ = next;
    stopPreview();
    error_.clear();
    status_ = pick("已保存剪辑，原始音频仍可重新调整", "Clip saved; the original remains available for re-editing");
    ctx_.status.setStatusTransient(status_, 4.0f);
    return true;
}

bool AudioEditorWorkbench::save() { return applyChanges(); }

bool AudioEditorWorkbench::restoreOriginalAudio() {
    if (!load_ok_ || stateIsNeutral(applied_)) {
        status_ = pick("当前已是原始音频", "Already using the original audio");
        return false;
    }
    const AudioEditState previous = applied_;
    std::string write_error;
    if (!writeState(neutralState(), &write_error, nullptr)) {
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
    ctx_.status.setStatusTransient(status_, 3.0f);
    return true;
}

void AudioEditorWorkbench::cancelAndReturn() {
    stopPreview();
    if (modified()) {
        applyStateToWorking(applied_);
        error_.clear();
        ctx_.status.setStatusTransient(pick("已取消未保存的修改", "Discarded unsaved edits"), 2.0f);
    }
    ctx_.workbenches.returnToMainWorkbench();
}

void AudioEditorWorkbench::pushHistory(std::vector<AudioEditState>* stack, const AudioEditState& state) {
    if (!stack) return;
    stack->push_back(state);
    if (stack->size() > kMaxHistorySteps) stack->erase(stack->begin());
}

bool AudioEditorWorkbench::undo() {
    if (!load_ok_ || undo_stack_.empty()) {
        status_ = pick("没有可撤销的操作", "Nothing to undo");
        return false;
    }
    const AudioEditState target = undo_stack_.back();
    std::string write_error;
    if (!writeState(target, &write_error, nullptr)) {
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
    ctx_.status.setStatusTransient(status_, 2.0f);
    return true;
}

bool AudioEditorWorkbench::redo() {
    if (!load_ok_ || redo_stack_.empty()) {
        status_ = pick("没有可重做的操作", "Nothing to redo");
        return false;
    }
    const AudioEditState target = redo_stack_.back();
    std::string write_error;
    if (!writeState(target, &write_error, nullptr)) {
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
    ctx_.status.setStatusTransient(status_, 2.0f);
    return true;
}

void AudioEditorWorkbench::layoutWorkbench(int width, int height) {
    const int top_h = ctx_.layout.workbench_tabs_.h > 0
                          ? ctx_.layout.workbench_tabs_.y + ctx_.layout.workbench_tabs_.h
                          : ((ctx_.layout.top_bar_.h > 0) ? ctx_.layout.top_bar_.h : 46);
    const int header_h = 46;
    header_rect_ = WorkbenchRect{0, top_h, width, header_h};
    const int body_y = top_h + header_h;
    const int margin = 12;
    const int side_w = std::clamp(width / 4, 300, 420);
    const int body_h = std::max(200, height - body_y - margin * 2);
    side_rect_ = WorkbenchRect{margin, body_y + margin, side_w, body_h};
    const int main_x = side_rect_.x + side_rect_.w + margin;
    main_rect_ = WorkbenchRect{main_x, body_y + margin, std::max(240, width - main_x - margin), body_h};
    if (header_view_) header_view_->setBounds(header_rect_.x, header_rect_.y, header_rect_.w, header_rect_.h);
    if (side_view_) side_view_->setBounds(side_rect_.x, side_rect_.y, side_rect_.w, side_rect_.h);
    if (main_view_) main_view_->setBounds(main_rect_.x, main_rect_.y, main_rect_.w, main_rect_.h);
}

void AudioEditorWorkbench::handleInput() {
    if (!visible || relative_path_.empty()) return;
    if (ctx_.ui.isEditingText()) return;
    const core::InputState& input = ctx_.input;
    if (ctx_.preferences.shortcuts_.pressed(ShortcutAction::BackToMainWorkbench, input)) {
        cancelAndReturn();
        return;
    }
    if (input.ctrl && (input.key_pressed['Y'] || (input.shift && input.key_pressed['Z']))) redo();
    handleWaveformInteraction(waveform_rect_);
}

std::string AudioEditorWorkbench::formatTime(double seconds) const {
    const double clamped = std::max(0.0, seconds);
    const int minutes = static_cast<int>(clamped / 60.0);
    const double remainder = clamped - static_cast<double>(minutes) * 60.0;
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%02d:%05.2f", minutes, remainder);
    return buffer;
}

bool AudioEditorWorkbench::startPreview() {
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

void AudioEditorWorkbench::drawHeader(core::Ui& ui) {
    const WorkbenchRect& r = header_rect_;
    ui.fill(r.x, r.y, r.w, r.h, theme::palette().bar_bg);
    ui.fill(r.x, r.y + r.h - 1, r.w, 1, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);
    std::string title = std::string(pick("音频编辑器", "Audio Editor")) + " · " +
                        (display_name_.empty() ? relative_path_ : display_name_);
    if (modified()) title += pick("（未应用）", " (Unsaved)");
    ui.text(r.x + 16, r.y + 4, title.c_str(), theme::palette().text, 15, true, std::max(100, r.w - 600));
    const char* channel_text = source_data_.channels == 1 ? pick("单声道", "Mono")
                                                            : (source_data_.channels == 2 ? pick("立体声", "Stereo")
                                                                                          : pick("多声道", "Multi-channel"));
    char info[260] = {};
    std::snprintf(info, sizeof(info), "%s  %s  %d Hz  %d bit", relative_path_.c_str(), channel_text,
                  source_data_.sample_rate, source_data_.bits_per_sample);
    ui.text(r.x + 17, r.y + 25, info, theme::palette().text_faint, 11, false, std::max(100, r.w - 420));

    const std::string back_label =
        std::string(pick("取消", "Cancel")) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    const int back_x = r.x + r.w - bw - 12;
    if (ui.button(kIdBack, back_x, r.y + (r.h - 28) / 2, bw, 28, back_label.c_str(), false)) {
        cancelAndReturn();
    }
    const std::string undo_label = pick("撤销", "Undo");
    const std::string redo_label = pick("重做", "Redo");
    const int undo_w = std::max(68, ui.textWidth(undo_label.c_str(), 12) + 24);
    const int redo_w = std::max(68, ui.textWidth(redo_label.c_str(), 12) + 24);
    const int redo_x = back_x - redo_w - 8;
    const int undo_x = redo_x - undo_w - 6;
    if (ui.buttonEnabled(kIdUndo, undo_x, r.y + (r.h - 28) / 2, undo_w, 28, undo_label.c_str(), false, nullptr,
                         canUndo())) {
        undo();
    }
    if (ui.buttonEnabled(kIdRedo, redo_x, r.y + (r.h - 28) / 2, redo_w, 28, redo_label.c_str(), false, nullptr,
                         canRedo())) {
        redo();
    }
}

void AudioEditorWorkbench::drawSidePanel(core::Ui& ui) {
    const WorkbenchRect& r = side_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    int cy = r.y + 10;
    ui.header(cx, cy, cw, pick("音频属性", "Audio"));
    cy += 24;
    if (!load_ok_) {
        ui.text(cx, cy, error_.c_str(), theme::palette().warning, 11, false, cw);
        return;
    }
    ui.text(cx, cy, (std::string(pick("文件：", "File: ")) + relative_path_).c_str(), theme::palette().text_dim, 10,
            false, cw);
    cy += 16;
    char info[220] = {};
    std::snprintf(info, sizeof(info), "%s %s  |  %s %d Hz  |  %d bit",
                  pick("原始时长：", "Source: "), formatTime(source_duration_).c_str(),
                  pick("采样率：", "Sample rate: "), source_data_.sample_rate, source_data_.bits_per_sample);
    ui.text(cx, cy, info, theme::palette().text_dim, 10, false, cw);
    cy += 16;
    const char* channel_text = source_data_.channels == 1 ? pick("单声道", "Mono")
                                                            : (source_data_.channels == 2 ? pick("立体声", "Stereo")
                                                                                          : pick("多声道", "Multi-channel"));
    std::snprintf(info, sizeof(info), "%s%s (%d)", pick("声道：", "Channels: "), channel_text,
                  source_data_.channels);
    ui.text(cx, cy, info, theme::palette().text_dim, 10, false, cw);
    cy += 18;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    const float duration = std::max(0.001f, static_cast<float>(source_duration_));
    ui.text(cx, cy, pick("节选（可播放范围）", "Playable Selection"), theme::palette().text, 12, true);
    cy += 20;
    ui.text(cx, cy, pick("起点（秒）", "Start (seconds)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdStart, cx, cy, cw, &trim_start_, 0.0f, duration, " s");
    cy += 24;
    ui.text(cx, cy, pick("终点（秒）", "End (seconds)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdEnd, cx, cy, cw, &trim_end_, 0.0f, duration, " s");
    cy += 24;
    if (ui.button(kIdSelectAll, cx, cy, cw, 24, pick("全选音频", "Select Whole Audio"), false)) {
        trim_start_ = 0.0f;
        trim_end_ = duration;
    }
    cy += 30;
    const std::string selection_info =
        std::string(pick("选区：", "Selection: ")) + formatTime(trim_start_) + " - " + formatTime(trim_end_) +
        pick("  （", "  (") + formatTime(std::max(0.0, static_cast<double>(trim_end_ - trim_start_))) +
        pick("）", ")");
    ui.text(cx, cy, selection_info.c_str(), theme::palette().text_dim, 10, false, cw);
    cy += 22;
    if (ui.buttonEnabled(kIdRestoreOriginal, cx, cy, cw, 24, pick("恢复原始音频", "Restore Original"), false, nullptr,
                         !stateIsNeutral(applied_))) {
        restoreOriginalAudio();
    }
    cy += 30;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    ui.text(cx, cy, pick("基本参数", "Basic Parameters"), theme::palette().text, 12, true);
    cy += 18;
    ui.text(cx, cy, pick("增益（dB）", "Gain (dB)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdGain, cx, cy, cw, &gain_db_, -24.0f, 12.0f, " dB");
    cy += 24;
    ui.text(cx, cy, pick("淡入（ms）", "Fade In (ms)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdFadeIn, cx, cy, cw, &fade_in_ms_, 0.0f, duration * 1000.0f, " ms");
    cy += 24;
    ui.text(cx, cy, pick("淡出（ms）", "Fade Out (ms)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdFadeOut, cx, cy, cw, &fade_out_ms_, 0.0f, duration * 1000.0f, " ms");
    cy += 26;
    ui.checkbox(kIdNormalize, cx, cy, cw, pick("峰值归一化（-1 dBFS）", "Peak Normalize (-1 dBFS)"), &normalize_);
    cy += 22;
    ui.text(cx, cy, pick("处理顺序：归一化 → 增益 → 淡入/淡出", "Order: normalize -> gain -> fades"),
            theme::palette().text_faint, 10, false, cw);
    cy += 22;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    if (!error_.empty()) {
        ui.text(cx, cy, error_.c_str(), theme::palette().warning, 11, false, cw);
        cy += 20;
    }
    if (!status_.empty()) {
        ui.text(cx, cy, status_.c_str(), theme::palette().text_faint, 10, false, cw);
        cy += 18;
    }
    const std::string save_shortcut = ctx_.preferences.shortcuts_.get(ShortcutAction::Save).toString();
    const std::string cancel_shortcut = ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString();
    const std::string save_cancel_hint =
        save_shortcut + pick(" 保存  ·  ", " Save  ·  ") + cancel_shortcut + pick(" 取消", " Cancel");
    ui.text(cx, cy, save_cancel_hint.c_str(), theme::palette().text_faint, 10, false, cw);
    cy += 18;
    ui.text(cx, cy, pick("原始音频保留，可继续调整选区；Ctrl+Z/Y 撤销重做。",
                         "Original audio is kept for further edits; Ctrl+Z/Y undo/redo."),
            theme::palette().text_faint, 10, false, cw);
    (void)cy;
}

void AudioEditorWorkbench::drawWaveform(core::Ui& ui, const WorkbenchRect& box) {
    const int left = box.x + 8;
    const int right = box.x + box.w - 8;
    const int plot_w = std::max(1, right - left);
    const int ruler_h = 18;
    const int top = box.y + 6;
    const int plot_bottom = box.y + box.h - ruler_h - 4;
    const int center = (top + plot_bottom) / 2;
    const int half = std::max(8, (plot_bottom - top) / 2);
    const double duration = std::max(0.001, source_duration_);
    auto xForTime = [&](double time) {
        const double ratio = std::clamp(time / duration, 0.0, 1.0);
        return left + static_cast<int>(std::lround(ratio * static_cast<double>(plot_w)));
    };
    const int sel_x0 = std::clamp(xForTime(trim_start_), left, right);
    const int sel_x1 = std::clamp(xForTime(trim_end_), left, right);
    ui.fill(box.x, box.y, box.w, box.h, theme::palette().panel_bg);
    ui.stroke(box.x, box.y, box.w, box.h, theme::palette().panel_border);
    if (sel_x1 > sel_x0) {
        ui.fill(sel_x0, top, sel_x1 - sel_x0, plot_bottom - top, theme::palette().accent_soft);
    }
    ui.fill(left, center, plot_w, 1, theme::palette().panel_border);
    if (!waveform_peaks_.empty() && waveform_peak_max_ > 1e-6f) {
        const float normalizer = std::max(0.05f, waveform_peak_max_);
        for (int px = 0; px < plot_w; ++px) {
            const double ratio = (static_cast<double>(px) + 0.5) / static_cast<double>(plot_w);
            const std::size_t index =
                std::min(waveform_peaks_.size() - 1, static_cast<std::size_t>(ratio * waveform_peaks_.size()));
            const float amplitude = std::clamp(waveform_peaks_[index] / normalizer, 0.0f, 1.0f);
            const int bar_half = std::max(1, static_cast<int>(std::lround(amplitude * half * 0.94f)));
            const bool in_selection = (left + px >= sel_x0 && left + px <= sel_x1);
            const core::Rgba color = in_selection ? core::rgba(156, 208, 255, 238) : core::rgba(118, 138, 164, 165);
            ui.fill(left + px, center - bar_half, 1, bar_half * 2, color);
        }
    } else {
        ui.text(box.x + 12, center - 8, pick("无波形数据", "No waveform data"), theme::palette().text_faint, 11);
    }
    if (preview_open_) {
        const double original = static_cast<double>(trim_start_) + preview_player_.positionSeconds();
        const int px = std::clamp(xForTime(std::clamp(original, 0.0, duration)), left, right);
        ui.fill(px - 1, top, 2, plot_bottom - top, theme::palette().text_bright);
    }
    ui.fill(sel_x0 - 1, top, 4, plot_bottom - top, theme::palette().accent);
    ui.fill(sel_x1 - 2, top, 4, plot_bottom - top, theme::palette().accent);
    ui.fill(sel_x0 - 4, top - 4, 10, 8, theme::palette().accent);
    ui.fill(sel_x1 - 5, top - 4, 10, 8, theme::palette().accent);
    const int ruler_y = box.y + box.h - ruler_h;
    ui.fill(left, ruler_y, plot_w, 1, theme::palette().panel_border);
    const double step = niceTimeStep(duration);
    for (double tick = 0.0; tick <= duration + 1e-6; tick += step) {
        const int tx = std::clamp(xForTime(tick), left, right);
        ui.fill(tx, ruler_y, 1, 5, theme::palette().panel_border);
        const std::string label = formatTime(tick);
        const int label_w = ui.textWidth(label.c_str(), 10);
        const int label_x = std::clamp(tx - 2, left, std::max(left, right - label_w));
        ui.text(label_x, ruler_y + 4, label.c_str(), theme::palette().text_faint, 10);
    }
    ui.blockRect(box.x, box.y, box.w, box.h);
}

void AudioEditorWorkbench::handleWaveformInteraction(const WorkbenchRect& box) {
    if (!load_ok_ || source_duration_ <= 0.0) return;
    const core::MouseState& mouse = ctx_.input.mouse;
    const int left = box.x + 8;
    const int right = box.x + box.w - 8;
    const int plot_w = std::max(1, right - left);
    const double duration = std::max(0.001, source_duration_);
    const float min_length = std::min(kMinSelectionSeconds, static_cast<float>(source_duration_));
    auto timeForX = [&](int x) {
        const double ratio = std::clamp(static_cast<double>(x - left) / static_cast<double>(plot_w), 0.0, 1.0);
        return static_cast<float>(ratio * duration);
    };
    auto xForTime = [&](float time) {
        const double ratio = std::clamp(static_cast<double>(time) / duration, 0.0, 1.0);
        return left + static_cast<int>(std::lround(ratio * static_cast<double>(plot_w)));
    };
    const int start_x = xForTime(trim_start_);
    const int end_x = xForTime(trim_end_);
    const bool inside = mouse.x >= box.x && mouse.x < box.x + box.w && mouse.y >= box.y &&
                        mouse.y < box.y + box.h;
    if (!waveform_dragging_ && mouse.left_pressed && inside) {
        const int ds = std::abs(mouse.x - start_x);
        const int de = std::abs(mouse.x - end_x);
        if (ds <= 8 || de <= 8) {
            waveform_dragging_ = true;
            waveform_drag_mode_ = ds <= de ? 1 : 2;
        } else if (mouse.x >= left && mouse.x <= right) {
            waveform_dragging_ = true;
            waveform_drag_mode_ = 3;
            waveform_drag_anchor_x_ = mouse.x;
            waveform_drag_anchor_seconds_ = timeForX(mouse.x);
            waveform_drag_moved_ = false;
        }
    }
    if (!waveform_dragging_) return;
    if (!mouse.left) {
        waveform_dragging_ = false;
        waveform_drag_mode_ = 0;
        sanitizeParameters();
        return;
    }
    if (waveform_drag_mode_ == 1) {
        trim_start_ = std::clamp(timeForX(mouse.x), 0.0f, std::max(0.0f, trim_end_ - min_length));
    } else if (waveform_drag_mode_ == 2) {
        trim_end_ = std::clamp(timeForX(mouse.x), std::min(static_cast<float>(source_duration_), trim_start_ + min_length),
                               static_cast<float>(source_duration_));
    } else if (waveform_drag_mode_ == 3 && std::abs(mouse.x - waveform_drag_anchor_x_) > 2) {
        waveform_drag_moved_ = true;
        const float a = waveform_drag_anchor_seconds_;
        const float b = timeForX(mouse.x);
        trim_start_ = std::min(a, b);
        trim_end_ = std::max(a, b);
    }
    sanitizeParameters();
}

void AudioEditorWorkbench::drawMainPanel(core::Ui& ui) {
    const WorkbenchRect& r = main_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const int pad = 14;
    ui.header(r.x + pad, r.y + 10, r.w - pad * 2, pick("波形与选区", "Waveform and Selection"));
    ui.text(r.x + pad, r.y + 34,
            pick("拖动波形选择片段，或拖动选区两端的手柄微调；左侧可输入精确时间。",
                 "Drag the waveform or the two range handles to select a clip; enter exact times on the left."),
            theme::palette().text_faint, 10, false, std::max(80, r.w - pad * 2));
    if (!load_ok_) {
        ui.text(r.x + pad, r.y + 80, error_.c_str(), theme::palette().warning, 12, false, r.w - pad * 2);
        return;
    }
    const std::string info = std::string(pick("音频：", "Audio: ")) + formatTime(source_duration_) +
                             "     " + pick("选区：", "Selection: ") + formatTime(trim_start_) + " - " +
                             formatTime(trim_end_) + "  (" + formatTime(std::max(0.0, static_cast<double>(trim_end_ - trim_start_))) +
                             ")";
    ui.text(r.x + pad, r.y + 50, info.c_str(), theme::palette().text_dim, 11, false, r.w - pad * 2);
    const int transport_h = 66;
    const int box_y = r.y + 74;
    const int box_bottom = r.y + r.h - transport_h - 10;
    const int box_h = std::max(100, box_bottom - box_y);
    waveform_rect_ = WorkbenchRect{r.x + pad, box_y, std::max(80, r.w - pad * 2), box_h};
    drawWaveform(ui, waveform_rect_);
    const int ty = box_y + box_h + 10;
    const bool playing = preview_open_ && preview_player_.isPlaying();
    const std::string play_label = playing ? pick("停止试听", "Stop Preview") : pick("试听选区", "Play Selection");
    const int play_w = 150;
    if (ui.buttonEnabled(kIdPreview, r.x + pad, ty, play_w, 30, play_label.c_str(), playing, nullptr, true)) {
        if (playing) {
            stopPreview();
        } else {
            startPreview();
        }
    }
    ui.checkbox(kIdLoop, r.x + pad + play_w + 14, ty + 4, 210, pick("循环试听选区", "Loop Selection"), &preview_loop_);
    std::string transport_info = pick("试听：", "Preview: ");
    if (preview_open_) {
        transport_info += formatTime(preview_player_.positionSeconds()) + " / " +
                          formatTime(preview_player_.durationSeconds());
    } else {
        transport_info += pick("未开始", "not started");
    }
    ui.text(r.x + pad, ty + 38, transport_info.c_str(), theme::palette().text_dim, 11);
    ui.text(r.x + pad + 300, ty + 38,
            pick("应用后仍可重新调整选区，或恢复原始音频。", "After applying, you can still re-edit the selection or restore the original."),
            theme::palette().text_faint, 10, false, std::max(80, r.w - pad * 2 - 300));
}

void AudioEditorWorkbench::drawSelf(core::Ui& ui) {
    if (relative_path_.empty()) return;
    updatePreview();
    const float old_start = trim_start_;
    const float old_end = trim_end_;
    const float old_gain = gain_db_;
    const float old_fade_in = fade_in_ms_;
    const float old_fade_out = fade_out_ms_;
    const bool old_normalize = normalize_;
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const int body_y = header_rect_.y + header_rect_.h;
    ui.fill(0, body_y, screen_w, std::max(0, screen_h - body_y), theme::palette().panel_bg);
    sanitizeParameters();
    if (old_start != trim_start_ || old_end != trim_end_ || old_gain != gain_db_ || old_fade_in != fade_in_ms_ ||
        old_fade_out != fade_out_ms_ || old_normalize != normalize_) {
        invalidatePreview();
    }
}

}  // namespace editor
}  // namespace cec
