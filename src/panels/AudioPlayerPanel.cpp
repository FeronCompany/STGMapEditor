#include "panels/AudioPlayerPanel.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

#include "editor/AudioService.h"
#include "editor/EditorDialogContext.h"
#include "editor/EditorPorts.h"
#include "audio/AudioAsset.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_audio_panel {

unsigned char mixChannel(unsigned char from, unsigned char to, float t) {
    const long value = std::lround(static_cast<double>(from) + (static_cast<double>(to) - from) * t);
    return static_cast<unsigned char>(std::clamp(value, 0L, 255L));
}

core::Rgba mixRgba(const core::Rgba& from, const core::Rgba& to, float t) {
    return core::rgba(mixChannel(from.r, to.r, t), mixChannel(from.g, to.g, t), mixChannel(from.b, to.b, t),
                      mixChannel(from.a, to.a, t));
}

void drawSmoothDisk(core::Ui& ui, int cx, int cy, int radius, const core::Rgba& top, const core::Rgba& bottom,
                    const core::Rgba& rim, bool shaded) {
    constexpr int kSamples = 6;
    const float r = static_cast<float>(radius);
    const core::Rgba white = core::rgba(255, 255, 255, 255);
    for (int py = cy - radius - 1; py <= cy + radius + 1; ++py) {
        for (int px = cx - radius - 1; px <= cx + radius + 1; ++px) {
            int hits = 0;
            for (int sy = 0; sy < kSamples; ++sy) {
                for (int sx = 0; sx < kSamples; ++sx) {
                    const float x = static_cast<float>(px - cx) +
                                    (static_cast<float>(sx) + 0.5f) / static_cast<float>(kSamples) - 0.5f;
                    const float y = static_cast<float>(py - cy) +
                                    (static_cast<float>(sy) + 0.5f) / static_cast<float>(kSamples) - 0.5f;
                    if (x * x + y * y <= r * r) ++hits;
                }
            }
            if (hits == 0) continue;
            const float coverage = static_cast<float>(hits) / static_cast<float>(kSamples * kSamples);
            core::Rgba color = top;
            if (shaded) {
                const float nx = static_cast<float>(px - cx) / r;
                const float ny = static_cast<float>(py - cy) / r;
                const float t = std::clamp((ny + 1.0f) * 0.5f, 0.0f, 1.0f);
                color = mixRgba(top, bottom, t);
                const float edge = std::sqrt(nx * nx + ny * ny);
                const float rim_t = std::clamp((edge - 0.80f) / 0.20f, 0.0f, 1.0f);
                color = mixRgba(color, rim, rim_t * 0.55f);
                const float hx = nx + 0.30f;
                const float hy = ny + 0.48f;
                const float highlight = std::max(0.0f, 1.0f - std::sqrt(hx * hx + hy * hy) / 0.58f);
                if (highlight > 0.0f) color = mixRgba(color, white, highlight * 0.55f);
            }
            const unsigned char alpha =
                static_cast<unsigned char>(std::lround(static_cast<float>(color.a) * coverage));
            if (alpha == 0) continue;
            ui.fill(px, py, 1, 1, core::rgba(color.r, color.g, color.b, alpha));
        }
    }
}

void drawSmoothPlayTriangle(core::Ui& ui, int cx, int cy, const core::Rgba& color) {
    constexpr int kSamples = 6;
    const float half_height = 8.0f;
    const float base_x = -7.5f;
    const float tip_x = 8.0f;
    for (int py = cy - 10; py <= cy + 10; ++py) {
        for (int px = cx - 9; px <= cx + 10; ++px) {
            int hits = 0;
            for (int sy = 0; sy < kSamples; ++sy) {
                for (int sx = 0; sx < kSamples; ++sx) {
                    const float x = static_cast<float>(px - cx) +
                                    (static_cast<float>(sx) + 0.5f) / static_cast<float>(kSamples) - 0.5f;
                    const float y = static_cast<float>(py - cy) +
                                    (static_cast<float>(sy) + 0.5f) / static_cast<float>(kSamples) - 0.5f;
                    if (x < base_x || x > tip_x) continue;
                    const float limit = half_height * (tip_x - x) / (tip_x - base_x);
                    if (std::fabs(y) <= limit) ++hits;
                }
            }
            if (hits == 0) continue;
            const float coverage = static_cast<float>(hits) / static_cast<float>(kSamples * kSamples);
            const unsigned char alpha =
                static_cast<unsigned char>(std::lround(static_cast<float>(color.a) * coverage));
            if (alpha == 0) continue;
            ui.fill(px, py, 1, 1, core::rgba(color.r, color.g, color.b, alpha));
        }
    }
}

}  // namespace detail_audio_panel
using namespace detail_audio_panel;

AudioPlayerDialogPanel::AudioPlayerDialogPanel(EditorDialogContext ctx) : ctx_(ctx) {
    setDialogSize(500, 186);
    toggle_btn_ = static_cast<core::UiIconButton*>(addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int gcx, int gcy, int /*gw*/, int /*gh*/) {
            const bool playing = player_.isPlaying();
            const core::Rgba glyph = theme::palette().text_on_active;
            const int radius = 16;
            const core::Rgba shadow = core::rgba(0, 0, 0, 95);
            drawSmoothDisk(ui, gcx + 1, gcy + 2, radius + 1, shadow, shadow, shadow, false);
            const core::Rgba accent = theme::palette().accent;
            const core::Rgba top = mixRgba(accent, core::rgba(255, 255, 255, 255), 0.38f);
            const core::Rgba bottom = mixRgba(accent, core::rgba(0, 0, 0, 255), 0.38f);
            const core::Rgba rim = mixRgba(accent, core::rgba(0, 0, 0, 255), 0.55f);
            drawSmoothDisk(ui, gcx, gcy, radius, top, bottom, rim, true);
            const core::Rgba glyph_shadow = core::rgba(0, 0, 0, 90);
            if (playing) {
                ui.fill(gcx - 5, gcy - 7, 4, 16, glyph_shadow);
                ui.fill(gcx + 3, gcy - 7, 4, 16, glyph_shadow);
                ui.fill(gcx - 6, gcy - 8, 4, 16, glyph);
                ui.fill(gcx + 2, gcy - 8, 4, 16, glyph);
            } else {
                drawSmoothPlayTriangle(ui, gcx + 1, gcy + 1, glyph_shadow);
                drawSmoothPlayTriangle(ui, gcx, gcy, glyph);
            }
        })));
    toggle_btn_->setOnClick([this]() {
        if (!player_.isOpen()) return;
        std::string error;
        const bool ok = player_.isPlaying() ? player_.pause(&error) : player_.play(&error);
        if (!ok) error_ = error;
        else error_.clear();
    });
    mute_btn_ = static_cast<core::UiIconButton*>(addChild(std::make_unique<core::UiIconButton>(
        [this](core::Ui& ui, int gcx, int gcy, int /*gw*/, int /*gh*/) {
            const core::Rgba color = player_.muted() ? theme::palette().warning : theme::palette().text;
            ui.fill(gcx - 7, gcy - 2, 4, 5, color);
            for (int dx = 0; dx < 6; ++dx) {
                const int half = 2 + (dx * 4) / 5;
                ui.fill(gcx - 3 + dx, gcy - half, 1, half * 2 + 1, color);
            }
            if (player_.muted()) {
                for (int i = 0; i < 6; ++i) {
                    ui.fill(gcx + 3 + i, gcy - 2 + i, 2, 2, color);
                    ui.fill(gcx + 3 + i, gcy + 2 - i, 2, 2, color);
                }
            } else {
                for (int radius : {4, 7}) {
                    for (int y = -radius; y <= radius; ++y) {
                        if (std::abs(y) > (radius * 7) / 10) continue;
                        const int x = static_cast<int>(std::lround(std::sqrt(radius * radius - y * y)));
                        ui.fill(gcx + 2 + x - 1, gcy + y, 2, 1, color);
                    }
                }
            }
        })));
    core::Ui::ButtonColors bare{};
    bare.background = rgba(0, 0, 0, 0);
    bare.hover = bare.background;
    bare.pressed = bare.background;
    bare.border = bare.background;
    bare.text = bare.background;
    toggle_btn_->setButtonColors(bare);
    mute_btn_->setButtonColors(bare);
    mute_btn_->setOnClick([this]() {
        std::string error;
        player_.setMuted(!player_.muted(), &error);
    });
    close_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    close_btn_->setOnClick([this]() { ctx_.dialogs.closeActive(); });
}

std::string AudioPlayerDialogPanel::formatTime(double seconds) const {
    const int total = std::max(0, static_cast<int>(seconds));
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", total / 60, total % 60);
    return buffer;
}

void AudioPlayerDialogPanel::open(const std::string& relative_path) {
    player_.close();
    relative_path_ = relative_path;
    error_.clear();
    drag_position_ = 0.0;
    dragging_ = false;
    resume_after_drag_ = false;
    volume_dragging_ = false;
    const bool builtin = core::isBuiltinAudioReference(relative_path);
    const std::string name = builtin ? core::builtinAudioFileName(relative_path)
                                     : std::filesystem::u8path(relative_path).stem().u8string();
    title_ = std::string(pick("音频播放 - ", "Audio Preview - ")) + name;
    core::AudioAssetData data;
    std::string error;
    if (builtin) {
        const std::string path = core::resolveBuiltinAudioPath(relative_path);
        if (path.empty() || !core::decodeAudioFile(path, &data, &error)) {
            error_ = error.empty() ? pick("系统内置音频不存在", "Built-in audio not found") : error;
            return;
        }
    } else {
        if (!ctx_.audios.loadAsset(relative_path, &data, &error)) {
            error_ = error;
            return;
        }
    }
    if (!player_.open(data, &error)) {
        error_ = error;
        return;
    }
}

void AudioPlayerDialogPanel::close() {
    player_.close();
    relative_path_.clear();
    title_.clear();
    error_.clear();
    dragging_ = false;
    resume_after_drag_ = false;
    volume_dragging_ = false;
    drag_position_ = 0.0;
}

void AudioPlayerDialogPanel::handleModalInput() {
    if (ctx_.input.key_pressed[VK_ESCAPE] && !ctx_.ui.isEditingText()) ctx_.dialogs.closeActive();
}

void AudioPlayerDialogPanel::inputSelf(core::Ui& ui) {
    const int bx = (ui.screenWidth() - frameWidth()) / 2;
    const int by = (ui.screenHeight() - frameHeight()) / 2;
    const int bw = frameWidth();
    const int bar_x = bx + 20;
    const int bar_y = by + 88;
    const int bar_w = bw - 40;
    const int bar_h = 6;
    const bool has_audio = player_.isOpen() && player_.durationSeconds() > 0.0;
    const double duration = std::max(0.001, player_.durationSeconds());
    const core::MouseState& mouse = ctx_.input.mouse;
    const bool over_bar = has_audio && mouse.x >= bar_x - 6 && mouse.x < bar_x + bar_w + 6 &&
                          mouse.y >= bar_y - 14 && mouse.y < bar_y + bar_h + 14;
    if (mouse.left_pressed && over_bar) {
        dragging_ = true;
        resume_after_drag_ = player_.isPlaying();
        if (resume_after_drag_) {
            std::string ignored;
            player_.pause(&ignored);
        }
        const float t = std::clamp(static_cast<float>(mouse.x - bar_x) / static_cast<float>(std::max(1, bar_w)),
                                   0.0f, 1.0f);
        drag_position_ = static_cast<double>(t) * duration;
    }
    if (dragging_) {
        if (mouse.left && has_audio) {
            const float t = std::clamp(static_cast<float>(mouse.x - bar_x) / static_cast<float>(std::max(1, bar_w)),
                                       0.0f, 1.0f);
            drag_position_ = static_cast<double>(t) * duration;
        } else {
            dragging_ = false;
            std::string error;
            if (!player_.seek(drag_position_, &error)) {
                error_ = error;
            } else if (resume_after_drag_ && drag_position_ < duration - 0.05) {
                if (!player_.play(&error)) error_ = error;
            }
            resume_after_drag_ = false;
        }
    }
    const int volume_center_y = by + 142;
    const int vol_x = bar_x + 80;
    const int vol_y = volume_center_y - 2;
    const int vol_w = 210;
    const int vol_h = 4;
    const bool over_volume = mouse.x >= vol_x - 6 && mouse.x < vol_x + vol_w + 6 &&
                             mouse.y >= vol_y - 12 && mouse.y < vol_y + vol_h + 12;
    if (mouse.left_pressed && over_volume) volume_dragging_ = true;
    if (volume_dragging_) {
        if (mouse.left) {
            const float t = std::clamp(static_cast<float>(mouse.x - vol_x) / static_cast<float>(std::max(1, vol_w)),
                                       0.0f, 1.0f);
            std::string ignored;
            player_.setVolume(t, &ignored);
        } else {
            volume_dragging_ = false;
        }
    }
}

void AudioPlayerDialogPanel::drawSelf(core::Ui& ui) {
    beginModalFrame(ui);
    const int bx = frameX();
    const int by = frameY();
    const int bw = frameWidth();
    const int bh = frameHeight();

    ui.text(bx + 20, by + 14, title_.c_str(), theme::palette().text_bright, 15, true, bw - 40);
    ui.text(bx + 20, by + 38,
            pick("点击开始播放，拖动进度条可跳转播放位置", "Click Play to start; drag the progress bar to seek"),
            theme::palette().text_faint, 11, false, bw - 40);

    const int bar_x = bx + 20;
    const int bar_y = by + 88;
    const int bar_w = bw - 40;
    const int bar_h = 6;
    const bool has_audio = player_.isOpen() && player_.durationSeconds() > 0.0;
    const double duration = std::max(0.001, player_.durationSeconds());
    const core::MouseState& mouse = ctx_.input.mouse;
    const bool over_bar = has_audio && mouse.x >= bar_x - 6 && mouse.x < bar_x + bar_w + 6 &&
                          mouse.y >= bar_y - 14 && mouse.y < bar_y + bar_h + 14;
    if (over_bar || dragging_) ui.setCursorHand(true);

    const bool playing = player_.isPlaying();
    const double position = dragging_ ? drag_position_ : (player_.isOpen() ? player_.positionSeconds() : 0.0);
    float ratio = static_cast<float>(position / duration);
    ratio = std::clamp(ratio, 0.0f, 1.0f);
    ui.fill(bar_x, bar_y, bar_w, bar_h, theme::palette().track_bg);
    const int fill_w = static_cast<int>(ratio * static_cast<float>(bar_w));
    ui.fill(bar_x, bar_y, fill_w, bar_h, theme::palette().accent);
    const int knob_x = bar_x + fill_w - 5;
    ui.fill(knob_x, bar_y - 5, 10, bar_h + 10, theme::palette().caret);
    if (has_audio) ui.blockRect(bar_x - 6, bar_y - 14, bar_w + 12, bar_h + 28);

    const std::string time_text = formatTime(position) + " / " + formatTime(duration);
    ui.text(bar_x, by + 60, time_text.c_str(), theme::palette().text, 13, true);
    const char* state_text = pick("就绪", "Ready");
    if (!error_.empty()) {
        state_text = pick("无法播放", "Unavailable");
    } else if (playing) {
        state_text = pick("正在播放", "Playing");
    } else if (has_audio && position >= duration - 0.05) {
        state_text = pick("已播放完毕", "Finished");
    } else if (position > 0.0) {
        state_text = pick("已暂停", "Paused");
    }
    ui.text(bar_x, by + 104, state_text, theme::palette().text_dim, 11);

    const int volume_center_y = by + 142;
    const int vol_x = bar_x + 80;
    const int vol_y = volume_center_y - 2;
    const int vol_w = 210;
    const int vol_h = 4;
    const bool over_volume = mouse.x >= vol_x - 6 && mouse.x < vol_x + vol_w + 6 &&
                             mouse.y >= vol_y - 12 && mouse.y < vol_y + vol_h + 12;
    if (over_volume || volume_dragging_) ui.setCursorHand(true);
    const float volume = std::clamp(player_.volume(), 0.0f, 1.0f);
    ui.fill(vol_x, vol_y, vol_w, vol_h, theme::palette().track_bg);
    const int vol_fill = static_cast<int>(volume * static_cast<float>(vol_w));
    ui.fill(vol_x, vol_y, vol_fill, vol_h, theme::palette().accent);
    ui.fill(vol_x + vol_fill - 4, volume_center_y - 6, 8, 12, theme::palette().caret);
    ui.blockRect(vol_x - 6, vol_y - 12, vol_w + 12, vol_h + 24);
    char volume_text[32] = {};
    std::snprintf(volume_text, sizeof(volume_text), "%d%%", static_cast<int>(std::lround(volume * 100.0f)));
    ui.text(vol_x + vol_w + 12, volume_center_y - 8, volume_text, theme::palette().text, 12, true);

    if (!error_.empty()) {
        ui.text(bar_x, by + 164, error_.c_str(), theme::palette().warning, 11, false, bw - 40);
    }

    const int close_w = 84;
    const int close_x = bx + bw - 20 - close_w;
    toggle_btn_->setBounds(bar_x, volume_center_y - 20, 40, 40);
    mute_btn_->setBounds(bar_x + 48, volume_center_y - 12, 24, 24);
    mute_btn_->setActive(player_.muted());
    close_btn_->setBounds(close_x, volume_center_y - 15, close_w, 30);
    close_btn_->setLabel(pick("关闭", "Close"));
}

}  // namespace editor
}  // namespace cec
