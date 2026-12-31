#include "workbench/AudioEditorViews.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

#include "editor/EditorPorts.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorUiIds.h"
#include "editor/EditorPreferences.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"
#include "workbench/AudioEditorSession.h"

namespace cec {
namespace editor {

namespace detail_audio_views {

constexpr int kIdBack = ui_id_ranges::kAudioEditor.control(0);
constexpr int kIdUndo = ui_id_ranges::kAudioEditor.control(1);
constexpr int kIdRedo = ui_id_ranges::kAudioEditor.control(2);
constexpr int kIdStart = ui_id_ranges::kAudioEditor.control(10);
constexpr int kIdEnd = ui_id_ranges::kAudioEditor.control(11);
constexpr int kIdSelectAll = ui_id_ranges::kAudioEditor.control(12);
constexpr int kIdGain = ui_id_ranges::kAudioEditor.control(13);
constexpr int kIdFadeIn = ui_id_ranges::kAudioEditor.control(14);
constexpr int kIdFadeOut = ui_id_ranges::kAudioEditor.control(15);
constexpr int kIdNormalize = ui_id_ranges::kAudioEditor.control(16);
constexpr int kIdPreview = ui_id_ranges::kAudioEditor.control(17);
constexpr int kIdLoop = ui_id_ranges::kAudioEditor.control(18);
constexpr int kIdRestoreOriginal = ui_id_ranges::kAudioEditor.control(21);

double niceTimeStep(double duration) {
    const double steps[] = {0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0};
    const double raw = std::max(0.001, duration / 6.0);
    for (double step : steps) {
        if (step >= raw) return step;
    }
    return steps[sizeof(steps) / sizeof(steps[0]) - 1];
}

}  // namespace detail_audio_views
using namespace detail_audio_views;

AudioEditorHeaderView::AudioEditorHeaderView(EditorViewContext ctx, const AudioEditorSession& session,
                                             std::function<void()> on_cancel, std::function<void()> on_undo,
                                             std::function<void()> on_redo)
    : ctx_(ctx),
      session_(session),
      on_cancel_(std::move(on_cancel)),
      on_undo_(std::move(on_undo)),
      on_redo_(std::move(on_redo)) {}

void AudioEditorHeaderView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.fill(rx, ry, rw, rh, theme::palette().bar_bg);
    ui.fill(rx, ry + rh - 1, rw, 1, theme::palette().panel_border);
    ui.blockRect(rx, ry, rw, rh);
    std::string title = std::string(pick("音频编辑器", "Audio Editor")) + " · " +
                        (session_.display_name_.empty() ? session_.relative_path_ : session_.display_name_);
    if (session_.modified()) title += pick("（未应用）", " (Unsaved)");
    ui.text(rx + 16, ry + 4, title.c_str(), theme::palette().text, 15, true, std::max(100, rw - 600));
    const char* channel_text = session_.source_data_.channels == 1
                                   ? pick("单声道", "Mono")
                                   : (session_.source_data_.channels == 2 ? pick("立体声", "Stereo")
                                                                         : pick("多声道", "Multi-channel"));
    char info[260] = {};
    std::snprintf(info, sizeof(info), "%s  %s  %d Hz  %d bit", session_.relative_path_.c_str(), channel_text,
                  session_.source_data_.sample_rate, session_.source_data_.bits_per_sample);
    ui.text(rx + 17, ry + 25, info, theme::palette().text_faint, 11, false, std::max(100, rw - 420));

    const std::string back_label =
        std::string(pick("取消", "Cancel")) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    const int back_x = rx + rw - bw - 12;
    if (ui.button(kIdBack, back_x, ry + (rh - 28) / 2, bw, 28, back_label.c_str(), false) && on_cancel_) on_cancel_();
    const std::string undo_label = pick("撤销", "Undo");
    const std::string redo_label = pick("重做", "Redo");
    const int undo_w = std::max(68, ui.textWidth(undo_label.c_str(), 12) + 24);
    const int redo_w = std::max(68, ui.textWidth(redo_label.c_str(), 12) + 24);
    const int redo_x = back_x - redo_w - 8;
    const int undo_x = redo_x - undo_w - 6;
    if (ui.buttonEnabled(kIdUndo, undo_x, ry + (rh - 28) / 2, undo_w, 28, undo_label.c_str(), false, nullptr,
                         session_.canUndo()) &&
        on_undo_) {
        on_undo_();
    }
    if (ui.buttonEnabled(kIdRedo, redo_x, ry + (rh - 28) / 2, redo_w, 28, redo_label.c_str(), false, nullptr,
                         session_.canRedo()) &&
        on_redo_) {
        on_redo_();
    }
}

AudioEditorSideView::AudioEditorSideView(EditorViewContext ctx, AudioEditorSession& session)
    : ctx_(ctx), session_(session) {}

void AudioEditorSideView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.panel(rx, ry, rw, rh);
    ui.blockRect(rx, ry, rw, rh);
    const int cx = rx + 12;
    const int cw = rw - 24;
    int cy = ry + 10;
    ui.header(cx, cy, cw, pick("音频属性", "Audio"));
    cy += 24;
    if (!session_.load_ok_) {
        ui.text(cx, cy, session_.error_.c_str(), theme::palette().warning, 11, false, cw);
        return;
    }
    ui.text(cx, cy, (std::string(pick("文件：", "File: ")) + session_.relative_path_).c_str(),
            theme::palette().text_dim, 10, false, cw);
    cy += 16;
    char info[220] = {};
    std::snprintf(info, sizeof(info), "%s %s  |  %s %d Hz  |  %d bit", pick("原始时长：", "Source: "),
                  session_.formatTime(session_.source_duration_).c_str(), pick("采样率：", "Sample rate: "),
                  session_.source_data_.sample_rate, session_.source_data_.bits_per_sample);
    ui.text(cx, cy, info, theme::palette().text_dim, 10, false, cw);
    cy += 16;
    const char* channel_text = session_.source_data_.channels == 1
                                   ? pick("单声道", "Mono")
                                   : (session_.source_data_.channels == 2 ? pick("立体声", "Stereo")
                                                                         : pick("多声道", "Multi-channel"));
    std::snprintf(info, sizeof(info), "%s%s (%d)", pick("声道：", "Channels: "), channel_text,
                  session_.source_data_.channels);
    ui.text(cx, cy, info, theme::palette().text_dim, 10, false, cw);
    cy += 18;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    const float duration = std::max(0.001f, static_cast<float>(session_.source_duration_));
    ui.text(cx, cy, pick("节选（可播放范围）", "Playable Selection"), theme::palette().text, 12, true);
    cy += 20;
    ui.text(cx, cy, pick("起点（秒）", "Start (seconds)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdStart, cx, cy, cw, &session_.trim_start_, 0.0f, duration, " s");
    cy += 24;
    ui.text(cx, cy, pick("终点（秒）", "End (seconds)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdEnd, cx, cy, cw, &session_.trim_end_, 0.0f, duration, " s");
    cy += 24;
    if (ui.button(kIdSelectAll, cx, cy, cw, 24, pick("全选音频", "Select Whole Audio"), false)) {
        session_.trim_start_ = 0.0f;
        session_.trim_end_ = duration;
    }
    cy += 30;
    const std::string selection_info =
        std::string(pick("选区：", "Selection: ")) + session_.formatTime(session_.trim_start_) + " - " +
        session_.formatTime(session_.trim_end_) + pick("  （", "  (") +
        session_.formatTime(std::max(0.0, static_cast<double>(session_.trim_end_ - session_.trim_start_))) +
        pick("）", ")");
    ui.text(cx, cy, selection_info.c_str(), theme::palette().text_dim, 10, false, cw);
    cy += 22;
    if (ui.buttonEnabled(kIdRestoreOriginal, cx, cy, cw, 24, pick("恢复原始音频", "Restore Original"), false,
                         nullptr, !session_.stateIsNeutral(session_.applied_))) {
        session_.restoreOriginalAudio(ctx_);
    }
    cy += 30;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    ui.text(cx, cy, pick("基本参数", "Basic Parameters"), theme::palette().text, 12, true);
    cy += 18;
    ui.text(cx, cy, pick("增益（dB）", "Gain (dB)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdGain, cx, cy, cw, &session_.gain_db_, -24.0f, 12.0f, " dB");
    cy += 24;
    ui.text(cx, cy, pick("淡入（ms）", "Fade In (ms)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdFadeIn, cx, cy, cw, &session_.fade_in_ms_, 0.0f, duration * 1000.0f, " ms");
    cy += 24;
    ui.text(cx, cy, pick("淡出（ms）", "Fade Out (ms)"), theme::palette().text_dim, 10);
    cy += 12;
    ui.numberField(kIdFadeOut, cx, cy, cw, &session_.fade_out_ms_, 0.0f, duration * 1000.0f, " ms");
    cy += 26;
    ui.checkbox(kIdNormalize, cx, cy, cw, pick("峰值归一化（-1 dBFS）", "Peak Normalize (-1 dBFS)"),
                &session_.normalize_);
    cy += 22;
    ui.text(cx, cy, pick("处理顺序：归一化 → 增益 → 淡入/淡出", "Order: normalize -> gain -> fades"),
            theme::palette().text_faint, 10, false, cw);
    cy += 22;
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 12;

    if (!session_.error_.empty()) {
        ui.text(cx, cy, session_.error_.c_str(), theme::palette().warning, 11, false, cw);
        cy += 20;
    }
    if (!session_.status_.empty()) {
        ui.text(cx, cy, session_.status_.c_str(), theme::palette().text_faint, 10, false, cw);
        cy += 18;
    }
    const std::string save_shortcut = ctx_.preferences.shortcuts_.get(ShortcutAction::Save).toString();
    const std::string cancel_shortcut =
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString();
    const std::string save_cancel_hint =
        save_shortcut + pick(" 保存  ·  ", " Save  ·  ") + cancel_shortcut + pick(" 取消", " Cancel");
    ui.text(cx, cy, save_cancel_hint.c_str(), theme::palette().text_faint, 10, false, cw);
    cy += 18;
    ui.text(cx, cy, pick("原始音频保留，可继续调整选区；Ctrl+Z/Y 撤销重做。",
                         "Original audio is kept for further edits; Ctrl+Z/Y undo/redo."),
            theme::palette().text_faint, 10, false, cw);
    (void)cy;
}

AudioEditorMainView::AudioEditorMainView(EditorViewContext ctx, AudioEditorSession& session)
    : ctx_(ctx), session_(session) {}

void AudioEditorMainView::drawWaveform(core::Ui& ui, const WorkbenchRect& box) {
    const int left = box.x + 8;
    const int right = box.x + box.w - 8;
    const int plot_w = std::max(1, right - left);
    const int ruler_h = 18;
    const int top = box.y + 6;
    const int plot_bottom = box.y + box.h - ruler_h - 4;
    const int center = (top + plot_bottom) / 2;
    const int half = std::max(8, (plot_bottom - top) / 2);
    const double duration = std::max(0.001, session_.source_duration_);
    auto xForTime = [&](double time) {
        const double ratio = std::clamp(time / duration, 0.0, 1.0);
        return left + static_cast<int>(std::lround(ratio * static_cast<double>(plot_w)));
    };
    const int sel_x0 = std::clamp(xForTime(session_.trim_start_), left, right);
    const int sel_x1 = std::clamp(xForTime(session_.trim_end_), left, right);
    ui.fill(box.x, box.y, box.w, box.h, theme::palette().panel_bg);
    ui.stroke(box.x, box.y, box.w, box.h, theme::palette().panel_border);
    if (sel_x1 > sel_x0) {
        ui.fill(sel_x0, top, sel_x1 - sel_x0, plot_bottom - top, theme::palette().accent_soft);
    }
    ui.fill(left, center, plot_w, 1, theme::palette().panel_border);
    if (!session_.waveform_peaks_.empty() && session_.waveform_peak_max_ > 1e-6f) {
        const float normalizer = std::max(0.05f, session_.waveform_peak_max_);
        for (int px = 0; px < plot_w; ++px) {
            const double ratio = (static_cast<double>(px) + 0.5) / static_cast<double>(plot_w);
            const std::size_t index = std::min(session_.waveform_peaks_.size() - 1,
                                               static_cast<std::size_t>(ratio * session_.waveform_peaks_.size()));
            const float amplitude = std::clamp(session_.waveform_peaks_[index] / normalizer, 0.0f, 1.0f);
            const int bar_half = std::max(1, static_cast<int>(std::lround(amplitude * half * 0.94f)));
            const bool in_selection = (left + px >= sel_x0 && left + px <= sel_x1);
            const core::Rgba color =
                in_selection ? core::rgba(156, 208, 255, 238) : core::rgba(118, 138, 164, 165);
            ui.fill(left + px, center - bar_half, 1, bar_half * 2, color);
        }
    } else {
        ui.text(box.x + 12, center - 8, pick("无波形数据", "No waveform data"), theme::palette().text_faint, 11);
    }
    if (session_.preview_open_) {
        const double original = static_cast<double>(session_.trim_start_) + session_.preview_player_.positionSeconds();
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
        const std::string label = session_.formatTime(tick);
        const int label_w = ui.textWidth(label.c_str(), 10);
        const int label_x = std::clamp(tx - 2, left, std::max(left, right - label_w));
        ui.text(label_x, ruler_y + 4, label.c_str(), theme::palette().text_faint, 10);
    }
    ui.blockRect(box.x, box.y, box.w, box.h);
}

void AudioEditorMainView::handleWaveformInput() {
    const WorkbenchRect box = waveform_rect_;
    if (!session_.load_ok_ || session_.source_duration_ <= 0.0) return;
    const core::MouseState& mouse = ctx_.input.mouse;
    const int left = box.x + 8;
    const int right = box.x + box.w - 8;
    const int plot_w = std::max(1, right - left);
    const double duration = std::max(0.001, session_.source_duration_);
    const float min_length = std::min(kAudioMinSelectionSeconds, static_cast<float>(session_.source_duration_));
    auto timeForX = [&](int x) {
        const double ratio = std::clamp(static_cast<double>(x - left) / static_cast<double>(plot_w), 0.0, 1.0);
        return static_cast<float>(ratio * duration);
    };
    auto xForTime = [&](float time) {
        const double ratio = std::clamp(static_cast<double>(time) / duration, 0.0, 1.0);
        return left + static_cast<int>(std::lround(ratio * static_cast<double>(plot_w)));
    };
    const int start_x = xForTime(session_.trim_start_);
    const int end_x = xForTime(session_.trim_end_);
    const bool inside = mouse.x >= box.x && mouse.x < box.x + box.w && mouse.y >= box.y &&
                        mouse.y < box.y + box.h;
    if (!session_.waveform_dragging_ && mouse.left_pressed && inside) {
        const int ds = std::abs(mouse.x - start_x);
        const int de = std::abs(mouse.x - end_x);
        if (ds <= 8 || de <= 8) {
            session_.waveform_dragging_ = true;
            session_.waveform_drag_mode_ = ds <= de ? 1 : 2;
        } else if (mouse.x >= left && mouse.x <= right) {
            session_.waveform_dragging_ = true;
            session_.waveform_drag_mode_ = 3;
            session_.waveform_drag_anchor_x_ = mouse.x;
            session_.waveform_drag_anchor_seconds_ = timeForX(mouse.x);
            session_.waveform_drag_moved_ = false;
        }
    }
    if (!session_.waveform_dragging_) return;
    if (!mouse.left) {
        session_.waveform_dragging_ = false;
        session_.waveform_drag_mode_ = 0;
        session_.sanitizeParameters();
        return;
    }
    if (session_.waveform_drag_mode_ == 1) {
        session_.trim_start_ = std::clamp(timeForX(mouse.x), 0.0f, std::max(0.0f, session_.trim_end_ - min_length));
    } else if (session_.waveform_drag_mode_ == 2) {
        session_.trim_end_ =
            std::clamp(timeForX(mouse.x), std::min(static_cast<float>(session_.source_duration_),
                                                   session_.trim_start_ + min_length),
                       static_cast<float>(session_.source_duration_));
    } else if (session_.waveform_drag_mode_ == 3 && std::abs(mouse.x - session_.waveform_drag_anchor_x_) > 2) {
        session_.waveform_drag_moved_ = true;
        const float a = session_.waveform_drag_anchor_seconds_;
        const float b = timeForX(mouse.x);
        session_.trim_start_ = std::min(a, b);
        session_.trim_end_ = std::max(a, b);
    }
    session_.sanitizeParameters();
}

void AudioEditorMainView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.panel(rx, ry, rw, rh);
    ui.blockRect(rx, ry, rw, rh);
    const int pad = 14;
    ui.header(rx + pad, ry + 10, rw - pad * 2, pick("波形与选区", "Waveform and Selection"));
    ui.text(rx + pad, ry + 34,
            pick("拖动波形选择片段，或拖动选区两端的手柄微调；左侧可输入精确时间。",
                 "Drag the waveform or the two range handles to select a clip; enter exact times on the left."),
            theme::palette().text_faint, 10, false, std::max(80, rw - pad * 2));
    if (!session_.load_ok_) {
        ui.text(rx + pad, ry + 80, session_.error_.c_str(), theme::palette().warning, 12, false, rw - pad * 2);
        return;
    }
    const std::string info = std::string(pick("音频：", "Audio: ")) + session_.formatTime(session_.source_duration_) +
                             "     " + pick("选区：", "Selection: ") + session_.formatTime(session_.trim_start_) +
                             " - " + session_.formatTime(session_.trim_end_) + "  (" +
                             session_.formatTime(
                                 std::max(0.0, static_cast<double>(session_.trim_end_ - session_.trim_start_))) +
                             ")";
    ui.text(rx + pad, ry + 50, info.c_str(), theme::palette().text_dim, 11, false, rw - pad * 2);
    const int transport_h = 66;
    const int box_y = ry + 74;
    const int box_bottom = ry + rh - transport_h - 10;
    const int box_h = std::max(100, box_bottom - box_y);
    waveform_rect_ = WorkbenchRect{rx + pad, box_y, std::max(80, rw - pad * 2), box_h};
    drawWaveform(ui, waveform_rect_);
    const int ty = box_y + box_h + 10;
    const bool playing = session_.preview_open_ && session_.preview_player_.isPlaying();
    const std::string play_label = playing ? pick("停止试听", "Stop Preview") : pick("试听选区", "Play Selection");
    const int play_w = 150;
    if (ui.buttonEnabled(kIdPreview, rx + pad, ty, play_w, 30, play_label.c_str(), playing, nullptr, true)) {
        if (playing) {
            session_.stopPreview();
        } else {
            session_.startPreview();
        }
    }
    ui.checkbox(kIdLoop, rx + pad + play_w + 14, ty + 4, 210, pick("循环试听选区", "Loop Selection"),
                &session_.preview_loop_);
    std::string transport_info = pick("试听：", "Preview: ");
    if (session_.preview_open_) {
        transport_info += session_.formatTime(session_.preview_player_.positionSeconds()) + " / " +
                          session_.formatTime(session_.preview_player_.durationSeconds());
    } else {
        transport_info += pick("未开始", "not started");
    }
    ui.text(rx + pad, ty + 38, transport_info.c_str(), theme::palette().text_dim, 11);
    ui.text(rx + pad + 300, ty + 38,
            pick("应用后仍可重新调整选区，或恢复原始音频。",
                 "After applying, you can still re-edit the selection or restore the original."),
            theme::palette().text_faint, 10, false, std::max(80, rw - pad * 2 - 300));
}

}  // namespace editor
}  // namespace cec
