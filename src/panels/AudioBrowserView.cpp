#include "panels/AudioBrowserView.h"
#include "panels/AssetBrowserIds.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "editor/AudioService.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorStatus.h"
#include "editor/EditorPorts.h"
#include "i18n/I18n.h"
#include "panels/AssetBrowserWidgets.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_audio_browser {
constexpr int kAudioNameMaxWidth = 146;
}  // namespace detail_audio_browser
using namespace detail_audio_browser;

AudioBrowserView::AudioBrowserView(EditorViewContext ctx) : ctx_(ctx) {
    project_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    builtin_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    for (core::UiScrollView* view : {project_scroll_view_, builtin_scroll_view_}) {
        view->setRowStep(34.0f);
    }
    project_scroll_view_->setContentPainter([this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) {
        drawSectionList(ui, cx, cy, cw, ch, scroll, true);
    });
    builtin_scroll_view_->setContentPainter([this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) {
        drawSectionList(ui, cx, cy, cw, ch, scroll, false);
    });
}

void AudioBrowserView::refreshRows() {
    project_audio_rows_.clear();
    builtin_audio_rows_.clear();
    seen_audio_root_ = ctx_.audios.audioResourceDir();
    for (const AudioAssetEntry& asset : ctx_.audios.listAudios()) {
        AudioRow row;
        row.relative_path = asset.relative_path;
        row.label = asset.display_name;
        const int total_seconds = std::max(0, static_cast<int>(asset.duration_seconds));
        char duration[16] = {};
        std::snprintf(duration, sizeof(duration), "%02d:%02d", total_seconds / 60, total_seconds % 60);
        row.tag = std::string(pick("导入·可编辑 · ", "Imported·Editable · ")) + duration;
        row.builtin = false;
        project_audio_rows_.push_back(std::move(row));
    }
    for (const std::string& name : ctx_.audios.builtinAudioFiles()) {
        AudioRow row;
        row.relative_path = core::makeBuiltinAudioReference(name);
        row.label = name;
        row.tag = pick("内置 · 只读", "Built-in · Read-only");
        row.builtin = true;
        builtin_audio_rows_.push_back(std::move(row));
    }
    seen_audio_revision_ = ctx_.audios.revision();
}

void AudioBrowserView::drawSelf(core::Ui& ui) {
    const int cx = x();
    const int cw = width();
    int cy = y();
    const int bottom = y() + height();
    const std::string root = ctx_.audios.audioResourceDir();
    if (ctx_.audios.revision() != seen_audio_revision_ || root != seen_audio_root_) refreshRows();
    if (!menu_audio_path_.empty() && !ctx_.audios.exists(menu_audio_path_)) menu_audio_path_.clear();
    const core::MouseState& mouse = ctx_.input.mouse;
    if (mouse.right_pressed) menu_audio_path_.clear();
    const int row_h = 30;
    const int row_gap = 4;
    const int row_step = row_h + row_gap;
    const int header_h = 26;
    const int section_gap = 6;
    const int available = std::max(0, bottom - cy);
    const int list_space = std::max(0, available - header_h * 2 - section_gap);
    const int project_want =
        audio_project_expanded_ ? std::max(22, static_cast<int>(project_audio_rows_.size()) * row_step) : 0;
    const int builtin_want =
        audio_builtin_expanded_ ? std::max(22, static_cast<int>(builtin_audio_rows_.size()) * row_step) : 0;
    int project_height = 0;
    int builtin_height = 0;
    if (audio_project_expanded_ && audio_builtin_expanded_) {
        if (project_want + builtin_want <= list_space) {
            project_height = project_want;
            builtin_height = builtin_want;
        } else if (project_want <= list_space / 2) {
            project_height = project_want;
            builtin_height = list_space - project_height;
        } else if (builtin_want <= list_space / 2) {
            builtin_height = builtin_want;
            project_height = list_space - builtin_height;
        } else {
            project_height = list_space / 2;
            builtin_height = list_space - project_height;
        }
    } else if (audio_project_expanded_) {
        project_height = list_space;
    } else if (audio_builtin_expanded_) {
        builtin_height = list_space;
    }
    auto layoutSection = [&](const char* title, const std::vector<AudioRow>& rows, bool* expanded, int id_header,
                             core::UiScrollView* view, int list_height, const char* empty_text) {
        const std::string label = std::string(title) + " (" + std::to_string(rows.size()) + ")";
        if (ui.collapseHeader(id_header, cx, cy, cw, label.c_str(), *expanded)) *expanded = !*expanded;
        cy += header_h;
        if (!*expanded) {
            if (view) view->visible = false;
            return;
        }
        const int view_h = std::max(20, list_height);
        const int total = static_cast<int>(rows.size());
        if (total == 0) {
            if (view) view->visible = false;
            ui.text(cx, cy + 2, empty_text, theme::palette().text_faint, 11, false, cw);
            cy += view_h + section_gap;
            return;
        }
        if (view) {
            view->visible = true;
            view->setBounds(cx, cy, cw, view_h);
            view->setContentHeight(static_cast<float>(total * row_step));
        }
        cy += view_h + section_gap;
    };
    layoutSection(pick("项目音频", "Project Audio"), project_audio_rows_, &audio_project_expanded_, asset_id_ranges::kAudio.control(2),
                  project_scroll_view_, project_height,
                  pick("暂无项目音频。通过“文件 → 导入 → 导入音频”添加。",
                       "No project audio. Use File > Import > Import Audio."));
    layoutSection(pick("内置音频", "Built-in Audio"), builtin_audio_rows_, &audio_builtin_expanded_, asset_id_ranges::kAudio.control(3),
                  builtin_scroll_view_, builtin_height,
                  pick("暂无系统内置音频", "No built-in system audio"));
}

void AudioBrowserView::drawSectionList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll,
                                       bool project_section) {
    const std::vector<AudioRow>& rows = project_section ? project_audio_rows_ : builtin_audio_rows_;
    const int id_base = project_section ? asset_id_ranges::kAudio.row(0) : asset_id_ranges::kAudio.secondaryRow(0);
    const std::string editing = ctx_.workbenches.editingAudioPath();
    const int row_h = 30;
    const int row_step = row_h + 4;
    const int total = static_cast<int>(rows.size());
    const core::MouseState& mouse = ctx_.input.mouse;
    const bool audio_menu_open = !menu_audio_path_.empty();
    for (int i = 0; i < total; ++i) {
        const AudioRow& row = rows[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(scroll);
        if (ry + row_h <= cy || ry >= cy + ch) continue;
        const bool active = project_section && editing == row.relative_path;
        if (drawAssetBrowserRow(ctx_, row_pressed_id_, ui, id_base + i, cx, ry, cw, row_h, row.label, row.tag,
                                !row.builtin, active, false, nullptr, 146, true) &&
            !audio_menu_open && menu_audio_path_.empty()) {
            ctx_.dialogs.openAudioPlayer(row.relative_path);
        }
        if (audio_menu_open && mouse.left_pressed) row_pressed_id_ = 0;
        if (project_section && mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw &&
            mouse.y < ry + row_h && ry >= cy && ry + row_h <= cy + ch) {
            menu_audio_path_ = row.relative_path;
            menu_audio_x_ = mouse.x;
            menu_audio_y_ = mouse.y;
        }
        if (project_section && menu_audio_path_ == row.relative_path) {
            ui.stroke(cx, ry, cw, row_h, theme::palette().accent);
        }
    }
}

void AudioBrowserView::postDraw() {
    if (!menu_audio_path_.empty()) drawAudioMenu(ctx_.ui, x(), y(), width(), height());
}

void AudioBrowserView::drawAudioMenu(core::Ui& ui, int cx, int top, int cw, int bottom) {
    if (menu_audio_path_.empty()) return;
    const core::MouseState& mouse = ctx_.input.mouse;
    const int menu_w = 200;
    const int item_h = 28;
    const int menu_h = item_h * 3 + 8;
    const int mx = std::clamp(menu_audio_x_, cx, std::max(cx, cx + cw - menu_w));
    const int my = std::clamp(menu_audio_y_, top, std::max(top, bottom - menu_h));
    ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(mx, my, menu_w, menu_h);
    int item_y = my + 4;
    if (ui.button(asset_id_ranges::kAudio.control(10), mx + 4, item_y, menu_w - 8, 24, pick("播放（弹出播放）", "Play (Popup)"), false)) {
        const std::string target = menu_audio_path_;
        menu_audio_path_.clear();
        ctx_.dialogs.openAudioPlayer(target);
    }
    item_y += item_h;
    if (ui.button(asset_id_ranges::kAudio.control(11), mx + 4, item_y, menu_w - 8, 24, pick("删除", "Delete"), false)) {
        const std::string target = menu_audio_path_;
        menu_audio_path_.clear();
        requestDeleteAudio(target);
    }
    item_y += item_h;
    if (ui.button(asset_id_ranges::kAudio.control(12), mx + 4, item_y, menu_w - 8, 24, pick("音频编辑器", "Audio Editor"), false)) {
        const std::string target = menu_audio_path_;
        menu_audio_path_.clear();
        ctx_.workbenches.openAudioEditor(target);
    }
    const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
    if (mouse.left_pressed && !inside_menu) menu_audio_path_.clear();
}

void AudioBrowserView::requestDeleteAudio(const std::string& relative_path) {
    if (relative_path.empty() || !ctx_.audios.exists(relative_path)) return;
    const int references = ctx_.audios.referenceCountInCurrentMap(relative_path);
    ConfirmRequest request;
    if (references > 0) {
        request.message = std::string(pick("该音频正被当前地图的 ", "This audio is used by ")) +
                          std::to_string(references) +
                          pick(" 个音源使用，删除后这些音源的音频引用将被清除。仍要删除吗？",
                               " sound source(s) in this map and their audio references will be cleared. Delete anyway?");
    } else {
        request.message = std::string(pick("确定删除音频 ", "Delete audio ")) + relative_path +
                          pick(" 吗？此操作无法撤销。", "? This cannot be undone.");
    }
    request.on_confirm = [this, relative_path](bool) {
        std::string error;
        if (!ctx_.audios.deleteAsset(relative_path, &error)) {
            ctx_.status.setStatusTransient(
                std::string(pick("删除音频失败：", "Failed to delete audio: ")) + error, 4.0f);
            return;
        }
        ctx_.audios.clearReferencesInCurrentMap(relative_path);
        ctx_.workbenches.resetAudioEditorForDeletedAudio(relative_path);
        ctx_.status.setStatusTransient(std::string(pick("已删除音频：", "Audio deleted: ")) + relative_path, 3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

}  // namespace editor
}  // namespace cec
