#include "panels/DialogPanels.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

#include "diagnostics/Log.h"
#include "editor/EditorDialogContext.h"
#include "editor/EditorUiIds.h"
#include "editor/EditorDocument.h"
#include "editor/EditorStatus.h"
#include "editor/ProjectWorkflow.h"
#include "editor/TextureService.h"
#include "editor/MeshService.h"
#include "editor/AudioService.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorViewState.h"
#include "editor/EditorSession.h"
#include "editor/EditorDiagnostics.h"
#include "app/EditorFormat.h"
#include "app/KeyBindings.h"
#include "i18n/I18n.h"
#include "render/TextureAsset.h"
#include "render/StaticMeshAsset.h"
#include "audio/AudioAsset.h"
#include "ui/Logo.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_dialogpanels {

const char* playerActionLabel(core::PlayerAction action) {
    switch (action) {
        case core::PlayerAction::Forward: return pick("前进", "Move Forward");
        case core::PlayerAction::Backward: return pick("后退", "Move Backward");
        case core::PlayerAction::Left: return pick("左移", "Move Left");
        case core::PlayerAction::Right: return pick("右移", "Move Right");
        case core::PlayerAction::Sprint: return pick("冲刺", "Sprint");
        default: return "";
    }
}

bool isModifierKey(int vk) {
    switch (vk) {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:
        case VK_CAPITAL:
        case VK_NUMLOCK:
        case VK_SCROLL:
            return true;
        default:
            return false;
    }
}

bool isSupportedImageFile(const std::string& name) {
    std::string ext = std::filesystem::u8path(name).extension().u8string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga" || ext == ".gif" ||
           ext == ".tif" || ext == ".tiff" || ext == ".webp" || ext == ".ico";
}

bool isImportMeshSourceFile(const std::string& name) {
    std::string ext = std::filesystem::u8path(name).extension().u8string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".glb" || ext == ".fbx";
}

std::string formatImportFileSize(unsigned long long bytes) {
    char buffer[64] = {};
    if (bytes >= 1024ull * 1024ull * 1024ull) {
        std::snprintf(buffer, sizeof(buffer), "%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= 1024ull * 1024ull) {
        std::snprintf(buffer, sizeof(buffer), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ull) {
        std::snprintf(buffer, sizeof(buffer), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%llu B", bytes);
    }
    return buffer;
}

constexpr int kImportPreviewImageId = ui_id_ranges::kDialogPanels.control(1);
constexpr int kImportPreviewCanvas = 256;

void buildImportPreviewBgra(const std::vector<unsigned char>& rgba, int width, int height, core::Rgba background,
                            std::vector<unsigned char>* out_bgra, int* out_width, int* out_height) {
    out_bgra->assign(static_cast<size_t>(kImportPreviewCanvas) * kImportPreviewCanvas * 4u, 255u);
    for (size_t i = 0; i < out_bgra->size(); i += 4u) {
        (*out_bgra)[i + 0] = background.b;
        (*out_bgra)[i + 1] = background.g;
        (*out_bgra)[i + 2] = background.r;
        (*out_bgra)[i + 3] = 255u;
    }
    *out_width = kImportPreviewCanvas;
    *out_height = kImportPreviewCanvas;
    if (rgba.empty() || width <= 0 || height <= 0) return;
    if (static_cast<size_t>(width) * static_cast<size_t>(height) * 4u > rgba.size()) return;
    const float scale = std::min(static_cast<float>(kImportPreviewCanvas) / static_cast<float>(width),
                                 static_cast<float>(kImportPreviewCanvas) / static_cast<float>(height));
    const int dst_w = std::clamp(static_cast<int>(static_cast<float>(width) * scale), 1, kImportPreviewCanvas);
    const int dst_h = std::clamp(static_cast<int>(static_cast<float>(height) * scale), 1, kImportPreviewCanvas);
    const int offset_x = (kImportPreviewCanvas - dst_w) / 2;
    const int offset_y = (kImportPreviewCanvas - dst_h) / 2;
    for (int y = 0; y < dst_h; ++y) {
        const int sy = std::min(height - 1, (y * height) / dst_h);
        for (int x = 0; x < dst_w; ++x) {
            const int sx = std::min(width - 1, (x * width) / dst_w);
            const unsigned char* src = rgba.data() +
                                       (static_cast<size_t>(sy) * static_cast<size_t>(width) + static_cast<size_t>(sx)) * 4u;
            unsigned char* dst = out_bgra->data() +
                                 (static_cast<size_t>(offset_y + y) * kImportPreviewCanvas + (offset_x + x)) * 4u;
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = src[3];
        }
    }
}
}  // namespace detail_dialogpanels
using namespace detail_dialogpanels;

// ---------------------------------------------------------------- Confirm --

ConfirmDialogPanel::ConfirmDialogPanel(EditorDialogContext ctx) : ctx_(ctx) {
    setDialogSize(460, 190);
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 15, true)));
    message_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 13)));
    hint_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    recurse_subclasses_check_ =
        static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    recurse_subclasses_check_->visible = false;
    recurse_subclasses_check_->setOnChange([this](bool value) { recursive_ = value; });
    cancel_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    cancel_btn_->setOnClick([this]() {
        close();
        ctx_.dialogs.closeActive();
    });
    core::Ui::ButtonColors cancel_colors;
    cancel_colors.background = core::rgba(150, 200, 240, 255);
    cancel_colors.hover = core::rgba(176, 216, 248, 255);
    cancel_colors.pressed = core::rgba(124, 176, 220, 255);
    cancel_colors.border = core::rgba(203, 229, 255, 255);
    cancel_colors.text = core::rgba(18, 38, 58, 255);
    cancel_btn_->setButtonColors(cancel_colors);
    delete_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_btn_->setOnClick([this]() {
        const bool recursive = recursive_;
        ConfirmRequest request = std::move(request_);
        request_ = ConfirmRequest();
        recursive_ = false;
        if (request.on_confirm) request.on_confirm(recursive);
        ctx_.dialogs.closeActive();
    });
    core::Ui::ButtonColors delete_colors;
    delete_colors.background = core::rgba(198, 58, 58, 255);
    delete_colors.hover = core::rgba(224, 78, 78, 255);
    delete_colors.pressed = core::rgba(162, 42, 42, 255);
    delete_colors.border = core::rgba(240, 132, 132, 255);
    delete_colors.text = core::rgba(255, 246, 246, 255);
    delete_btn_->setButtonColors(delete_colors);
}

void ConfirmDialogPanel::open(ConfirmRequest request) {
    request_ = std::move(request);
    recursive_ = false;
}

void ConfirmDialogPanel::close() {
    request_ = ConfirmRequest();
    recursive_ = false;
}

void ConfirmDialogPanel::handleModalInput() {
    const core::InputState& input = ctx_.input;
    if (input.key_pressed[VK_ESCAPE]) {
        close();
        ctx_.dialogs.closeActive();
    } else if (input.key_pressed[VK_RETURN]) {
        const bool recursive = recursive_;
        ConfirmRequest request = std::move(request_);
        request_ = ConfirmRequest();
        recursive_ = false;
        if (request.on_confirm) request.on_confirm(recursive);
        ctx_.dialogs.closeActive();
    }
}

void ConfirmDialogPanel::drawSelf(core::Ui& ui) {
    const bool has_class_subclasses = request_.allow_recursive && request_.subclass_count > 0;
    setDialogSize(460, has_class_subclasses ? 224 : 190);
    beginModalFrame(ui);
    const int box_w = frameWidth();
    const int box_h = frameHeight();
    const int bx = frameX();
    const int by = frameY();

    title_label_->setBounds(bx + 20, by + 18, box_w - 40, 0);
    title_label_->setText(tr(Str::ConfirmDeleteTitle));
    message_label_->setBounds(bx + 20, by + 56, box_w - 40, 0);
    message_label_->setText(request_.message);
    hint_label_->setBounds(bx + 20, by + 84, box_w - 40, 0);
    hint_label_->setText(tr(Str::ConfirmNoUndoHint));
    hint_label_->setColorOverride(true, theme::palette().text_dim);

    recurse_subclasses_check_->visible = has_class_subclasses;
    if (has_class_subclasses) {
        recurse_subclasses_check_->setValue(recursive_);
        recurse_subclasses_check_->setLabel(trf(Str::ConfirmDeleteClassRecursive, request_.subclass_count));
        recurse_subclasses_check_->setBounds(bx + 20, by + 112, box_w - 40, 22);
    }

    const int btn_w = 112;
    const int btn_h = 28;
    const int btn_y = by + box_h - 46;
    const int delete_x = bx + box_w - 20 - btn_w;
    const int cancel_x = delete_x - 12 - btn_w;
    cancel_btn_->setBounds(cancel_x, btn_y, btn_w, btn_h);
    cancel_btn_->setLabel(tr(Str::ConfirmCancel));
    delete_btn_->setBounds(delete_x, btn_y, btn_w, btn_h);
    delete_btn_->setLabel(tr(Str::ConfirmDelete));
}
// ------------------------------------------------------------------ Error --

ErrorDialogPanel::ErrorDialogPanel(EditorDialogContext ctx) : ctx_(ctx) {
    setDialogSize(520, 204);
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 15, true)));
    path_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 13)));
    hint_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    reason_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    ok_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    ok_btn_->setOnClick([this]() { ctx_.dialogs.closeActive(); });
}

void ErrorDialogPanel::open(const std::string& path, const std::string& reason) {
    path_ = path;
    reason_ = reason;
    module_incompatible_ = false;
}

void ErrorDialogPanel::openModuleIncompatible(const std::string& project_path) {
    path_ = project_path;
    reason_.clear();
    module_incompatible_ = true;
}

void ErrorDialogPanel::handleModalInput() {
    const core::InputState& input = ctx_.input;
    if (input.key_pressed[VK_ESCAPE] || input.key_pressed[VK_RETURN]) ctx_.dialogs.closeActive();
}

void ErrorDialogPanel::drawSelf(core::Ui& ui) {
    const bool has_reason = module_incompatible_ || !reason_.empty();
    setDialogSize(560, has_reason ? 236 : 204);
    beginModalFrame(ui);
    const int box_w = frameWidth();
    const int box_h = frameHeight();
    const int bx = frameX();
    const int by = frameY();

    title_label_->setBounds(bx + 20, by + 18, box_w - 40, 0);
    title_label_->setText(module_incompatible_
                              ? pick("C++ 项目模块不兼容", "C++ Project Module Incompatible")
                              : tr(Str::DialogLoadFailedTitle));
    path_label_->setBounds(bx + 20, by + 56, box_w - 40, 0);
    if (module_incompatible_) {
        const std::string project_name = std::filesystem::u8path(path_).filename().u8string();
        path_label_->setText((std::string(pick("项目：", "Project: ")) +
                              (project_name.empty() ? path_ : project_name)).c_str());
    } else {
        path_label_->setText(trf(Str::DialogLoadFailedPath, path_.c_str()));
    }
    hint_label_->setBounds(bx + 20, by + 84, box_w - 40, 0);
    hint_label_->setText(module_incompatible_
                             ? pick("项目 C++ 运行时模块与当前核心 ABI 不一致，已阻止加载以避免崩溃。",
                                    "The project C++ runtime module is ABI-incompatible with the current core and was blocked to prevent a crash.")
                             : tr(Str::DialogLoadFailedHint));
    hint_label_->setColorOverride(true, theme::palette().text_dim);
    reason_label_->visible = has_reason;
    if (has_reason) {
        reason_label_->setBounds(bx + 20, by + 112, box_w - 40, 0);
        reason_label_->setText(module_incompatible_
                                   ? pick("请重新编译项目后重试：InitEnv.bat build Release",
                                          "Rebuild the project and retry: InitEnv.bat build Release")
                                   : trf(Str::DialogLoadFailedReason, reason_.c_str()));
        reason_label_->setColorOverride(true, theme::palette().warning);
    }

    const int btn_w = 108;
    const int btn_h = 28;
    ok_btn_->setBounds(bx + box_w - 20 - btn_w, by + box_h - 46, btn_w, btn_h);
    ok_btn_->setLabel(tr(Str::ButtonOk));
}
// ------------------------------------------------------------------ About --

AboutDialogPanel::AboutDialogPanel(EditorDialogContext ctx) : ctx_(ctx) {
    setDialogSize(500, 310);
    logo_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        drawLogoIcon(ui, logo_x_, logo_y_, 52);
    })));
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 16, true)));
    sep_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    for (int i = 0; i < 4; ++i) {
        row_label_[i] = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
        row_value_[i] = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 13)));
    }
    desc_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    close_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    close_btn_->setOnClick([this]() { ctx_.dialogs.closeActive(); });
}

void AboutDialogPanel::handleModalInput() {
    const core::InputState& input = ctx_.input;
    if (input.key_pressed[VK_ESCAPE] || input.key_pressed[VK_RETURN]) ctx_.dialogs.closeActive();
}
void AboutDialogPanel::drawSelf(core::Ui& ui) {
    beginModalFrame(ui);
    const int box_w = frameWidth();
    const int box_h = frameHeight();
    const int bx = frameX();
    const int by = frameY();

    logo_x_ = bx + 24;
    logo_y_ = by + 20;
    title_label_->setBounds(bx + 92, by + 34, box_w - 116, 0);
    title_label_->setText(tr(Str::AboutTitle));
    sep_->setBounds(bx + 24, by + 84, box_w - 48, 1);

    const Str labels[4] = {Str::AboutProductLabel, Str::AboutVersionLabel, Str::AboutDeveloperLabel,
                           Str::AboutEngineLabel};
    const std::string values[4] = {"PDCreator", std::string("v") + STG_VERSION, "FeronCompany",
                                   "CreatorEngineCore"};
    int y = by + 100;
    for (int i = 0; i < 4; ++i) {
        row_label_[i]->setBounds(bx + 24, y, 90, 0);
        row_label_[i]->setText(tr(labels[i]));
        row_label_[i]->setColorOverride(true, theme::palette().text_dim);
        row_value_[i]->setBounds(bx + 116, y, box_w - 140, 0);
        row_value_[i]->setText(values[i]);
        y += 30;
    }
    desc_label_->setBounds(bx + 24, y + 6, box_w - 48, 0);
    desc_label_->setText(tr(Str::AboutDescription));
    desc_label_->setColorOverride(true, theme::palette().text_dim);

    const int btn_w = 108;
    const int btn_h = 28;
    close_btn_->setBounds(bx + box_w - 24 - btn_w, by + box_h - 46, btn_w, btn_h);
    close_btn_->setLabel(tr(Str::ButtonClose));
}

// --------------------------------------------------------------- Settings --

SettingsDialogPanel::SettingsDialogPanel(EditorDialogContext ctx) : ctx_(ctx) {
    setDialogSize(760, 560);
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 16, true)));
    sep_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    nav_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    nav_scroll_view_->setRowStep(34.0f);
    shortcut_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    shortcut_scroll_view_->setRowStep(36.0f);
    for (int i = 0; i < 5; ++i) {
        core::UiButton* button =
            static_cast<core::UiButton*>(nav_scroll_view_->addChild(std::make_unique<core::UiButton>("")));
        nav_btns_[i] = button;
        button->setOnClick([this, i]() {
            settings_page_ = i;
            capture_action_ = -1;
            capture_player_action_ = -1;
        });
    }
    antialias_check_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    antialias_check_->setOnChange([this](bool value) { ctx_.preferences.setAntialiasEnabled(value); });
    antialias_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    lang_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    lang_dropdown_ = static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&lang_index_)));
    lang_dropdown_->setOnChange([this](int index) {
        if (index < 0 || index >= languageCount()) return;
        const Lang target = languageId(index);
        if (target != language()) {
            setLanguage(target);
            ctx_.preferences.applyLanguage();
        }
        ctx_.preferences.saveSettings();
    });
    theme_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    theme_dropdown_ = static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&theme_index_)));
    theme_dropdown_->setOnChange([this](int index) {
        if (index < 0 || index >= theme::count()) return;
        theme::setIndex(index);
        ctx_.preferences.saveSettings();
    });
    axis_mode_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    axis_mode_dropdown_ =
        static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&axis_mode_index_)));
    axis_mode_dropdown_->setOnChange([this](int index) { ctx_.document.setAxisModeIndex(index); });
    default_scene_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    default_scene_dropdown_ =
        static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&default_map_index_)));
    default_scene_dropdown_->setOnChange([this](int index) { ctx_.document.setDefaultMapIndex(index); });
    for (int i = 0; i < GraphicsRows; ++i) {
        graphics_labels_[i] = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
        graphics_lists_[i] = static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&graphics_indices_[i])));
    }
    for (int i = 0; i < 3; ++i) {
        auto* check = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
        graphics_checks_[i] = check;
        check->setOnChange([this, i](bool enabled) {
            if (i == 0) ctx_.preferences.graphics_.vsync = enabled;
            if (i == 1) ctx_.preferences.graphics_.clouds = enabled;
            if (i == 2) ctx_.preferences.graphics_.fog = enabled;
            ctx_.preferences.saveSettings();
        });
    }
    graphics_status_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    render_mode_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    render_mode_ = static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&ctx_.view.render_mode_)));
    render_stats_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    render_stats_->setOnChange([this](bool value) { ctx_.view.show_render_stats_ = value; });
    render_export_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    render_export_->setOnClick([this]() { ctx_.diagnostics.exportRenderStats(); });
    screen_log_lifetime_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    screen_log_lifetime_field_ = static_cast<core::UiNumberField*>(
        addChild(std::make_unique<core::UiNumberField>(&ctx_.session.screen_log_lifetime_, 0.5f, 30.0f)));
    screen_log_lifetime_field_->setSuffix("s");
    screen_log_lifetime_field_->setOnChange([this](float value) {
        ctx_.session.screen_log_lifetime_ = value;
        ctx_.preferences.saveSettings();
    });
    for (int i = 0; i < 4; ++i) {
        screen_log_color_labels_[i] = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
        core::UiColorPicker* picker = static_cast<core::UiColorPicker*>(
            addChild(std::make_unique<core::UiColorPicker>(&ctx_.session.screen_log_colors_[i])));
        picker->setOnChange([this]() { ctx_.preferences.saveSettings(); });
        screen_log_color_pickers_[i] = picker;
    }
    for (int i = 0; i < kMaxActions; ++i) {
        action_label_[i] =
            static_cast<core::UiLabel*>(shortcut_scroll_view_->addChild(std::make_unique<core::UiLabel>("", 12)));
        core::UiButton* chord =
            static_cast<core::UiButton*>(shortcut_scroll_view_->addChild(std::make_unique<core::UiButton>("")));
        chord_btn_[i] = chord;
        chord->setOnClick([this, i]() {
            if (capture_action_ == i) {
                capture_action_ = -1;
            } else {
                capture_action_ = i;
                capture_player_action_ = -1;
            }
        });
        core::UiButton* cancel =
            static_cast<core::UiButton*>(shortcut_scroll_view_->addChild(std::make_unique<core::UiButton>("")));
        cancel_btn_[i] = cancel;
        cancel->setOnClick([this]() { capture_action_ = -1; });
    }
    for (int i = 0; i < kMaxPlayerActions; ++i) {
        player_action_label_[i] = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
        core::UiButton* chord = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
        player_chord_btn_[i] = chord;
        chord->setOnClick([this, i]() {
            if (capture_player_action_ == i) {
                capture_player_action_ = -1;
            } else {
                capture_player_action_ = i;
                capture_action_ = -1;
            }
        });
        core::UiButton* cancel = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
        player_cancel_btn_[i] = cancel;
        cancel->setOnClick([this]() { capture_player_action_ = -1; });
    }
    reset_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    reset_btn_->setOnClick([this]() {
        if (settings_page_ == 0) {
            ctx_.options.antialias = -1;
            ctx_.preferences.graphics_.aa = core::GraphicsSettings{}.aa;
        } else if (settings_page_ == 1) {
            ctx_.document.setAxisModeIndex(static_cast<int>(core::AxisMode::ZUp));
            if (!ctx_.document.project_.maps().empty()) ctx_.document.setDefaultMapIndex(0);
            ctx_.document.project_.playerBindings().resetDefaults();
            saveProjectSettings();
        } else if (settings_page_ == 2) {
            ctx_.preferences.shortcuts_.resetDefaults();
        } else if (settings_page_ == 3) {
            ctx_.session.resetDebugSettings();
        } else {
            ctx_.options.antialias = -1;
            ctx_.options.target_fps = -1;
            ctx_.preferences.graphics_ = core::GraphicsSettings{};
            ctx_.view.effect_view_ = 0;
        }
        capture_action_ = -1;
        capture_player_action_ = -1;
        ctx_.preferences.saveSettings();
    });
    close_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    close_btn_->setOnClick([this]() {
        capture_action_ = -1;
        capture_player_action_ = -1;
        ctx_.dialogs.closeActive();
    });
}

void SettingsDialogPanel::open() {
    settings_page_ = 0;
    if (nav_scroll_view_) nav_scroll_view_->resetScroll();
    if (shortcut_scroll_view_) shortcut_scroll_view_->resetScroll();
    capture_action_ = -1;
    capture_player_action_ = -1;
    axis_mode_index_ = static_cast<int>(ctx_.document.axisMode());
    default_map_index_ = ctx_.document.project_.defaultMapIndex();
    lang_index_ = currentLanguageIndex();
    theme_index_ = theme::currentIndex();
}

void SettingsDialogPanel::close() {
    capture_action_ = -1;
    capture_player_action_ = -1;
}

void SettingsDialogPanel::saveProjectSettings() {
    if (ctx_.document.project_path_.empty()) return;
    if (!ctx_.document.saveProjectToFile(ctx_.document.project_path_)) {
        ctx_.status.setStatusTransient(pick("保存项目设置失败", "Failed to save project settings"), 3.0f);
    }
}

void SettingsDialogPanel::applyPlayerBinding(core::PlayerAction action, const core::KeyChord& chord) {
    if (chord.empty()) return;
    core::PlayerKeyBindings& bindings = ctx_.document.project_.playerBindings();
    const core::KeyChord previous = bindings.get(action);
    for (int i = 0; i < static_cast<int>(core::PlayerAction::Count); ++i) {
        const core::PlayerAction other = static_cast<core::PlayerAction>(i);
        if (other == action) continue;
        const core::KeyChord& existing = bindings.get(other);
        if (existing.key == chord.key && existing.ctrl == chord.ctrl && existing.shift == chord.shift &&
            existing.alt == chord.alt) {
            bindings.set(other, previous);
        }
    }
    bindings.set(action, chord);
    saveProjectSettings();
}

void SettingsDialogPanel::handleModalInput() {
    const core::InputState& input = ctx_.input;
    if (capture_player_action_ >= 0) {
        if (input.key_pressed[VK_ESCAPE]) {
            capture_player_action_ = -1;
            return;
        }
        for (int vk = 1; vk < 256; ++vk) {
            if (!input.key_pressed[vk]) continue;
            core::KeyChord chord;
            if (isModifierKey(vk)) {
                if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU) continue;
                chord.key = vk;
            } else {
                chord.key = vk;
                chord.ctrl = input.ctrl;
                chord.shift = input.shift;
                chord.alt = input.alt;
            }
            applyPlayerBinding(static_cast<core::PlayerAction>(capture_player_action_), chord);
            capture_player_action_ = -1;
            break;
        }
        return;
    }
    if (capture_action_ >= 0) {
        if (input.key_pressed[VK_ESCAPE]) {
            capture_action_ = -1;
            return;
        }
        for (int vk = 1; vk < 256; ++vk) {
            if (isModifierKey(vk)) continue;
            if (!input.key_pressed[vk]) continue;
            KeyChord chord;
            chord.key = vk;
            chord.ctrl = input.ctrl;
            chord.shift = input.shift;
            chord.alt = input.alt;
            ctx_.preferences.shortcuts_.set(static_cast<ShortcutAction>(capture_action_), chord);
        capture_action_ = -1;
        capture_player_action_ = -1;
        ctx_.preferences.saveSettings();
            break;
        }
        return;
    }
    if (input.key_pressed[VK_ESCAPE]) ctx_.dialogs.closeActive();
}
namespace detail_graphics {
constexpr int scales[] = {50, 67, 75, 85, 100, 125, 150};
constexpr int limits[] = {0, 30, 60, 75, 90, 120, 144, 165, 240, 360};
constexpr int temperatures[] = {3500, 4500, 5500, 6500, 7500, 8500, 9500};
constexpr int aoRadius[] = {30, 60, 120, 200, 300};
constexpr int contactRange[] = {15, 30, 60, 100, 200};
}  // namespace detail_graphics

void SettingsDialogPanel::changeGraphics(int row, int index) {
    auto& g = ctx_.preferences.graphics_;
    switch (row) {
        case Preset:
            if (index == static_cast<int>(core::GraphicsPreset::Custom)) return;
            ctx_.options.antialias = -1;
            g.applyPreset(static_cast<core::GraphicsPreset>(index));
            break;
        case Scale:
            if (index < 0 || index >= static_cast<int>(std::size(detail_graphics::scales))) return;
            g.scale_percent = detail_graphics::scales[index];
            break;
        case AA:
            ctx_.options.antialias = -1;
            g.aa = static_cast<core::AntiAliasing>(index);
            break;
        case EffectView: ctx_.view.effect_view_ = index; break;
        case MeshShadows:
            if (index >= 0 && index <= static_cast<int>(core::MeshShadowMode::Adjacent))
                ctx_.view.mesh_shadows_ = static_cast<core::MeshShadowMode>(index);
            return;
        case Hdr: g.hdr = index != 0; break;
        case Bloom: g.bloom = index != 0; break;
        case Ao: g.ao = static_cast<core::Occlusion>(index); break;
        case Soft: g.soft_shadows = index != 0; break;
        case Contact: g.contact_shadows = index != 0; break;
        case Indirect: g.indirect = index != 0; break;
        case Reflections: g.reflections = index != 0; break;
        case WhiteBalance: g.white_balance = detail_graphics::temperatures[index]; break;
        case AoRadius: g.ao_radius_cm = detail_graphics::aoRadius[index]; break;
        case ContactRange: g.contact_cm = detail_graphics::contactRange[index]; break;
        case Sun: g.sun = static_cast<core::SunShadows>(index); break;
        case Local: g.local_shadow_limit = index; break;
        case Exposure: g.exposure_quarters = index - 8; break;
        case Fps:
            if (index < 0 || index >= static_cast<int>(std::size(detail_graphics::limits))) return;
            ctx_.options.target_fps = -1;
            g.fps_limit = detail_graphics::limits[index];
            break;
        default: return;
    }
    g.normalize();
    if (row != EffectView) ctx_.preferences.saveSettings();
}

void SettingsDialogPanel::layoutGraphics(core::Ui& ui, int x, int y, int w, int h) {
    // 弹出列表在帧末提交选择；先消费变更，再同步预设和外部快捷开关。
    for (int i = 0; i < GraphicsRows; ++i) {
        if (graphics_indices_[i] != displayed_indices_[i]) changeGraphics(i, graphics_indices_[i]);
    }
    const auto g = ctx_.preferences.effectiveGraphics();
    const auto& palette = theme::palette();
    const int col_w = w / 2 - 10;
    const int left_x = x, right_x = x + w / 2 + 6;
    const int step = std::clamp((h - 92) / 10, 23, 32);
    const int field_w = col_w / 2 - 4;
    ui.text(left_x + 4, y, tr(Str::GraphicsQuality), palette.accent, 13);
    ui.text(right_x + 4, y, tr(Str::GraphicsDisplay), palette.accent, 13);
    const Str labels[] = {Str::GraphicsPreset, Str::GraphicsScale, Str::GraphicsAA, Str::GraphicsSun,
                          Str::GraphicsLocal, Str::GraphicsExposure, Str::GraphicsFps, Str::GraphicsEffectMode,
                          Str::GraphicsMeshShadow, Str::GraphicsHdr, Str::GraphicsBloom, Str::GraphicsAo, Str::GraphicsSoftShadows,
                          Str::GraphicsContact, Str::GraphicsIndirect, Str::GraphicsReflections,
                          Str::GraphicsWhiteBalance, Str::GraphicsAoRadius, Str::GraphicsContactRange};
    const char* aa[] = {tr(Str::GraphicsOff), "FXAA", "MSAA 2x", "MSAA 4x", "TAA"};
    const char* onoff[] = {tr(Str::GraphicsOff), tr(Str::GraphicsOn)};
    auto row = [&](int i, int current, const std::vector<std::string>& items) {
        const bool right = i >= Hdr;
        const int rx = right ? right_x : left_x;
        const int top = y + 20 + (right ? i - Hdr : i) * step;
        ui.fill(rx, top, col_w, step - 2, i % 2 ? palette.panel_bg_soft : palette.panel_bg);
        graphics_labels_[i]->setText(tr(labels[i]));
        graphics_labels_[i]->setBounds(rx + 8, top + (step - 16) / 2, col_w - field_w - 16, 0);
        graphics_lists_[i]->setBounds(rx + col_w - field_w - 4, top + (step - 22) / 2, field_w, 20);
        graphics_lists_[i]->setItems(items);
        displayed_indices_[i] = graphics_indices_[i] = current;
    };
    auto numbers = [&](int id, const auto& values, int current, const char* suffix) {
        std::vector<std::string> names;
        int index = -1;
        for (int value : values) {
            if (current == value) index = static_cast<int>(names.size());
            names.emplace_back(value ? std::to_string(value) + suffix : tr(Str::GraphicsUnlimited));
        }
        if (index < 0) {
            index = static_cast<int>(names.size());
            names.push_back(std::to_string(current) + suffix);
        }
        row(id, index, names);
    };
    std::vector<std::string> presets = {tr(Str::GraphicsLow), tr(Str::GraphicsMedium), tr(Str::GraphicsHigh), tr(Str::GraphicsUltra)};
    const auto preset = g.preset();
    if (preset == core::GraphicsPreset::Custom) presets.emplace_back(tr(Str::GraphicsCustom));
    row(Preset, static_cast<int>(preset), presets);
    numbers(Scale, detail_graphics::scales, g.scale_percent, "%");
    row(AA, static_cast<int>(g.aa), {aa[0], aa[1], aa[2], aa[3], aa[4]});
    row(Sun, static_cast<int>(g.sun), {tr(Str::GraphicsOff), tr(Str::GraphicsGlobal), tr(Str::GraphicsNear), tr(Str::GraphicsGround)});
    row(Local, g.local_shadow_limit, {tr(Str::GraphicsOff), "1", "2", "3", "4"});
    std::vector<std::string> exposure;
    for (int i = -8; i <= 8; ++i) exposure.push_back(formatString("%+.2f EV", i * 0.25));
    row(Exposure, g.exposure_quarters + 8, exposure);
    numbers(Fps, detail_graphics::limits, g.fps_limit, " FPS");
    row(EffectView, ctx_.view.effect_view_, {tr(Str::GraphicsEffectNone), tr(Str::GraphicsEffectAO),
        tr(Str::GraphicsEffectContact), tr(Str::GraphicsEffectLinear), tr(Str::GraphicsEffectIndirect),
        tr(Str::GraphicsEffectMotion)});
    row(MeshShadows, static_cast<int>(ctx_.view.mesh_shadows_), {tr(Str::MeshShadowCompatible),
        tr(Str::MeshShadowPlane), tr(Str::MeshShadowAdjacent)});
    row(Hdr, g.hdr, {onoff[0], onoff[1]});
    row(Bloom, g.bloom, {onoff[0], onoff[1]});
    row(Ao, static_cast<int>(g.ao), {tr(Str::GraphicsOff), "SSAO", "GTAO"});
    row(Soft, g.soft_shadows, {onoff[0], onoff[1]}); row(Contact, g.contact_shadows, {onoff[0], onoff[1]});
    row(Indirect, g.indirect, {onoff[0], onoff[1]}); row(Reflections, g.reflections, {onoff[0], onoff[1]});
    numbers(WhiteBalance, detail_graphics::temperatures, g.white_balance, " K");
    numbers(AoRadius, detail_graphics::aoRadius, g.ao_radius_cm, " cm");
    numbers(ContactRange, detail_graphics::contactRange, g.contact_cm, " cm");
    const int toggles = y + 20 + 10 * step + 4;
    const Str switches[] = {Str::GraphicsSync, Str::GraphicsClouds, Str::GraphicsFog};
    const bool values[] = {g.vsync, g.clouds, g.fog};
    for (int i = 0; i < 3; ++i) {
        graphics_checks_[i]->setLabel(tr(switches[i]));
        graphics_checks_[i]->setValue(values[i]);
        graphics_checks_[i]->setBounds(x + 8 + i * w / 3, toggles + 5, w / 3 - 10, 20);
    }
    const auto& result = ctx_.view.render_result_;
    const bool fallback = result.effective.aa != g.aa || !ctx_.rasterizer.usingGpu();
    graphics_status_->setText(trf(fallback ? Str::GraphicsFallback : Str::GraphicsActive,
        ctx_.rasterizer.usingGpu() ? "D3D11" : "CPU", result.render_width, result.render_height,
        aa[static_cast<int>(result.effective.aa)]));
    graphics_status_->setColorOverride(true, fallback ? palette.warning : palette.text);
    graphics_status_->setBounds(x + 6, toggles + 30, w - 12, 0);
    if (toggles + 54 <= y + h) ui.text(x + 6, toggles + 50, tr(Str::GraphicsHint), palette.text_dim, 12);
}

void SettingsDialogPanel::drawSelf(core::Ui& ui) {
    setDialogSize(std::min(760, ui.screenWidth() - 16), std::min(560, ui.screenHeight() - 16));
    beginModalFrame(ui);
    const int box_w = frameWidth();
    const int box_h = frameHeight();
    const int bx = frameX();
    const int by = frameY();

    title_label_->setBounds(bx + 24, by + 18, box_w - 48, 0);
    title_label_->setText(tr(Str::SettingsTitle));
    sep_->setBounds(bx + 24, by + 50, box_w - 48, 1);

    const int nav_x = bx + 16;
    const int nav_y = by + 64;
    const int nav_w = 168;
    const int nav_h = box_h - 64 - 68;
    ui.fill(nav_x, nav_y, nav_w, nav_h, theme::palette().panel_bg);
    ui.stroke(nav_x, nav_y, nav_w, nav_h, theme::palette().panel_border);

    const Str page_labels[] = {Str::SettingsGeneral, Str::SettingsProject, Str::SettingsShortcuts, Str::SettingsDebug,
                               Str::GraphicsTitle};
    const int page_count = 5;
    const int nav_row_h = 34;
    const int nav_inner_h = nav_h - 8;
    if (nav_scroll_view_) {
        nav_scroll_view_->visible = true;
        nav_scroll_view_->setBounds(nav_x + 4, nav_y + 4, nav_w - 8, nav_inner_h);
        nav_scroll_view_->setContentHeight(static_cast<float>(page_count * nav_row_h));
    }
    const float nav_scroll = nav_scroll_view_ ? nav_scroll_view_->scroll() : 0.0f;
    for (int i = 0; i < page_count; ++i) {
        const int ry = nav_y + 4 + i * nav_row_h - static_cast<int>(nav_scroll);
        const bool visible = !(ry + nav_row_h <= nav_y + 4 || ry >= nav_y + nav_h - 4);
        nav_btns_[i]->visible = visible;
        if (visible) {
            nav_btns_[i]->setBounds(nav_x + 4, ry, nav_w - 8, nav_row_h - 4);
            nav_btns_[i]->setLabel(tr(page_labels[i]));
            nav_btns_[i]->setActive(settings_page_ == i);
        }
    }

    const int content_x = nav_x + nav_w + 16;
    const int content_w = bx + box_w - 24 - content_x;
    const int content_y = by + 64;
    const int content_h = box_h - 64 - 68;

    const bool show_general = settings_page_ == 0;
    const bool show_project = settings_page_ == 1;
    const bool show_shortcuts = settings_page_ == 2;
    const bool show_debug = settings_page_ == 3;
    antialias_check_->visible = show_general;
    antialias_label_->visible = show_general;
    lang_label_->visible = show_general;
    lang_dropdown_->visible = show_general;
    theme_label_->visible = show_general;
    theme_dropdown_->visible = show_general;
    axis_mode_label_->visible = show_project;
    axis_mode_dropdown_->visible = show_project;
    default_scene_label_->visible = show_project;
    default_scene_dropdown_->visible = show_project;
    render_mode_label_->visible = show_debug;
    render_mode_->visible = show_debug;
    render_stats_->visible = show_debug;
    render_export_->visible = show_debug && ctx_.view.show_render_stats_ && ctx_.view.render_result_.profile.frame != 0;
    if (show_debug) {
        render_export_->setBounds(content_x + 4, content_y + 290, 176, 26);
        render_export_->setLabel(tr(Str::RenderExport));
        static_assert(static_cast<int>(Str::RenderLocalMap) - static_cast<int>(Str::RenderLit) + 1 ==
                      static_cast<int>(core::RenderMode::Count));
        std::vector<std::string> modes;
        for (int i = 0; i < static_cast<int>(core::RenderMode::Count); ++i) {
            modes.emplace_back(tr(static_cast<Str>(static_cast<int>(Str::RenderLit) + i)));
        }
        render_mode_label_->setBounds(content_x + 4, content_y + 196, content_w - 8, 0);
        render_mode_label_->setText(tr(Str::RenderViewMode));
        render_mode_->setBounds(content_x + 4, content_y + 218, content_w - 8, 21);
        render_mode_->setItems(modes);
        render_stats_->setBounds(content_x + 4, content_y + 254, content_w - 8, 20);
        render_stats_->setLabel(tr(Str::RenderStatistics));
        render_stats_->setValue(ctx_.view.show_render_stats_);
    }
    screen_log_lifetime_label_->visible = show_debug;
    screen_log_lifetime_field_->visible = show_debug;
    for (int i = 0; i < 4; ++i) {
        screen_log_color_labels_[i]->visible = show_debug;
        screen_log_color_pickers_[i]->visible = show_debug;
    }
    if (!show_shortcuts) {
        if (shortcut_scroll_view_) shortcut_scroll_view_->visible = false;
        for (int i = 0; i < kMaxActions; ++i) {
            action_label_[i]->visible = false;
            chord_btn_[i]->visible = false;
            cancel_btn_[i]->visible = false;
        }
    }
    const bool show_graphics = settings_page_ == 4;
    if (!show_project) {
        for (int i = 0; i < kMaxPlayerActions; ++i) {
            player_action_label_[i]->visible = false;
            player_chord_btn_[i]->visible = false;
            player_cancel_btn_[i]->visible = false;
        }
    }
    for (auto* label : graphics_labels_) label->visible = show_graphics;
    for (auto* list : graphics_lists_) list->visible = show_graphics;
    for (auto* check : graphics_checks_) check->visible = show_graphics;
    graphics_status_->visible = show_graphics;
    if (show_graphics) {
        layoutGraphics(ui, content_x, content_y, content_w, content_h);
    } else if (show_general) {
        lang_index_ = currentLanguageIndex();
        theme_index_ = theme::currentIndex();
        std::vector<std::string> lang_items;
        const int lang_count = languageCount();
        for (int i = 0; i < lang_count; ++i) lang_items.emplace_back(languageName(i));
        if (lang_items != lang_items_) {
            lang_items_ = lang_items;
            lang_dropdown_->setItems(lang_items_);
        }
        std::vector<std::string> theme_items;
        for (int i = 0; i < theme::count(); ++i) theme_items.emplace_back(theme::name(i));
        if (theme_items != theme_items_) {
            theme_items_ = theme_items;
            theme_dropdown_->setItems(theme_items_);
        }
        const auto& palette = theme::palette();
        const int row_x = content_x + 4;
        const int row_w = content_w - 8;
        const int row_h = 36;
        const int field_w = std::clamp(row_w / 2 - 4, 140, 240);
        const int control_x = row_x + row_w - field_w - 8;
        lang_label_->setText(tr(Str::SettingsLanguage));
        theme_label_->setText(tr(Str::SettingsTheme));
        antialias_label_->setText(tr(Str::SettingsAntialias));
        core::UiLabel* labels[3] = {lang_label_, theme_label_, antialias_label_};
        for (int i = 0; i < 3; ++i) {
            const int top = content_y + 8 + i * row_h;
            ui.fill(row_x, top, row_w, row_h - 2, i % 2 ? palette.panel_bg_soft : palette.panel_bg);
            labels[i]->setBounds(row_x + 12, top + (row_h - 2 - 16) / 2, row_w - field_w - 32, 0);
            labels[i]->setColorOverride(true, palette.text);
        }
        lang_dropdown_->setBounds(control_x, content_y + 8 + (row_h - 2 - 22) / 2, field_w, 22);
        theme_dropdown_->setBounds(control_x, content_y + 8 + row_h + (row_h - 2 - 22) / 2, field_w, 22);
        antialias_check_->setBounds(control_x + field_w - 13, content_y + 8 + 2 * row_h + (row_h - 2 - 18) / 2, 20, 18);
        antialias_check_->setValue(ctx_.preferences.effectiveGraphics().aa != core::AntiAliasing::Off);
    } else if (show_project) {
        // 轴模式与默认场景属于项目设置，变更后写入项目文件。
        if (axis_mode_index_ != static_cast<int>(ctx_.document.axisMode())) {
            ctx_.document.setAxisModeIndex(axis_mode_index_);
        }
        const std::string item_y = tr(Str::AxisModeYUp);
        const std::string item_z = tr(Str::AxisModeZUp);
        if (item_y != axis_item_y_ || item_z != axis_item_z_) {
            axis_item_y_ = item_y;
            axis_item_z_ = item_z;
            axis_mode_dropdown_->setItems({axis_item_y_, axis_item_z_});
        }

        std::vector<std::string> map_names;
        for (const core::ProjectMap& map : ctx_.document.project_.maps()) map_names.push_back(map.name);
        if (map_names != default_scene_items_) {
            default_scene_items_ = map_names;
            default_scene_dropdown_->setItems(default_scene_items_);
        }
        const int map_count = static_cast<int>(map_names.size());
        if (map_count > 0) {
            default_map_index_ = std::clamp(default_map_index_, 0, map_count - 1);
            if (default_map_index_ != ctx_.document.project_.defaultMapIndex()) {
                ctx_.document.setDefaultMapIndex(default_map_index_);
            }
        }
        const auto& palette = theme::palette();
        const int row_x = content_x + 4;
        const int row_w = content_w - 8;
        const int row_h = 36;
        const int field_w = std::clamp(row_w / 2 - 4, 140, 240);
        const int control_x = row_x + row_w - field_w - 8;
        axis_mode_label_->setText(tr(Str::SettingsAxisMode));
        default_scene_label_->setText(tr(Str::SettingsDefaultScene));
        core::UiLabel* labels[2] = {axis_mode_label_, default_scene_label_};
        for (int i = 0; i < 2; ++i) {
            const int top = content_y + 8 + i * row_h;
            ui.fill(row_x, top, row_w, row_h - 2, i % 2 ? palette.panel_bg_soft : palette.panel_bg);
            labels[i]->setBounds(row_x + 12, top + (row_h - 2 - 16) / 2, row_w - field_w - 32, 0);
            labels[i]->setColorOverride(true, palette.text);
        }
        axis_mode_dropdown_->setBounds(control_x, content_y + 8 + (row_h - 2 - 22) / 2, field_w, 22);
        default_scene_dropdown_->setBounds(control_x, content_y + 8 + row_h + (row_h - 2 - 22) / 2, field_w, 22);
        const int player_total = static_cast<int>(core::PlayerAction::Count);
        const int player_header_y = content_y + 8 + 2 * row_h + 12;
        ui.text(row_x + 4, player_header_y, pick("玩家键位（保存在项目文件中）", "Player Controls (saved in project)"),
                theme::palette().text_dim, 11, false, row_w - 8);
        const int player_row_h = 34;
        const int player_rows_y = player_header_y + 24;
        const int chord_w = 150;
        for (int i = 0; i < kMaxPlayerActions; ++i) {
            if (i >= player_total) {
                player_action_label_[i]->visible = false;
                player_chord_btn_[i]->visible = false;
                player_cancel_btn_[i]->visible = false;
                continue;
            }
            const int ry = player_rows_y + i * player_row_h;
            const bool visible = ry >= content_y + 4 && ry + player_row_h <= content_y + content_h + 4;
            player_action_label_[i]->visible = visible;
            player_chord_btn_[i]->visible = visible;
            player_cancel_btn_[i]->visible = visible && capture_player_action_ == i;
            if (!visible) continue;
            const core::PlayerAction action = static_cast<core::PlayerAction>(i);
            ui.fill(row_x, ry, row_w, player_row_h - 6,
                    (i % 2 == 0) ? theme::palette().panel_bg_soft : theme::palette().panel_bg);
            player_action_label_[i]->setBounds(row_x + 12, ry + (player_row_h - 6 - 16) / 2,
                                               row_w - chord_w - 40, 0);
            player_action_label_[i]->setText(detail_dialogpanels::playerActionLabel(action));
            player_action_label_[i]->setColorOverride(true, theme::palette().text);
            const int btn_h = player_row_h - 12;
            const int bxx = row_x + row_w - chord_w - 8;
            const int byy = ry + (player_row_h - 6 - btn_h) / 2;
            player_chord_btn_[i]->setBounds(bxx, byy, chord_w, btn_h);
            if (capture_player_action_ == i) {
                player_chord_btn_[i]->setLabel(tr(Str::SettingsPressKey));
                player_cancel_btn_[i]->setBounds(bxx - 84, byy, 76, btn_h);
                player_cancel_btn_[i]->setLabel(tr(Str::ConfirmCancel));
            } else {
                player_chord_btn_[i]->setLabel(ctx_.document.project_.playerBindings().get(action).toString());
            }
        }
        if (player_total < kMaxPlayerActions) {
            ui.text(row_x + 4, player_rows_y + player_total * player_row_h + 8,
                    pick("点击按键组合后按下新按键；重复按键会自动交换。",
                         "Click a binding, then press a key; conflicts are swapped."),
                    theme::palette().text_faint, 10, false, row_w - 8);
        }
    } else if (show_debug) {
        const int lifetime_row_y = content_y + 10;
        screen_log_lifetime_label_->setBounds(content_x + 4, lifetime_row_y + 1, content_w - 150, 0);
        screen_log_lifetime_label_->setText(tr(Str::SettingsScreenLogLifetime));
        screen_log_lifetime_label_->setColorOverride(true, theme::palette().text);
        screen_log_lifetime_field_->setBounds(content_x + content_w - 130, lifetime_row_y, 126, 18);
        const char* level_names[4] = {"Debug", "Info", "Warn", "Error"};
        for (int i = 0; i < 4; ++i) {
            const int color_row_y = content_y + 52 + i * 36;
            screen_log_color_labels_[i]->setBounds(content_x + 4, color_row_y + 2, 120, 0);
            screen_log_color_labels_[i]->setText(level_names[i]);
            screen_log_color_labels_[i]->setColorOverride(true, ctx_.session.screenLogColor(static_cast<core::LogLevel>(i)));
            screen_log_color_pickers_[i]->setBounds(content_x + content_w - 150, color_row_y, 146, 20);
        }
    } else {
        const int total = static_cast<int>(ShortcutAction::Count);
        const int row_h = 36;
        const int inner_h = content_h - 8;
        if (shortcut_scroll_view_) {
            shortcut_scroll_view_->visible = true;
            shortcut_scroll_view_->setBounds(content_x, content_y + 4, content_w, inner_h);
            shortcut_scroll_view_->setContentHeight(static_cast<float>(total * row_h));
        }
        const float shortcut_scroll = shortcut_scroll_view_ ? shortcut_scroll_view_->scroll() : 0.0f;

        ui.fill(content_x, content_y, content_w, content_h, theme::palette().panel_bg);
        ui.stroke(content_x, content_y, content_w, content_h, theme::palette().panel_border);
        ui.blockRect(content_x, content_y, content_w, content_h);

        const int row_x = content_x + 8;
        const int row_w = content_w - 8 - 14;
        const int btn_w = 132;
        for (int i = 0; i < kMaxActions; ++i) {
            if (i >= total) {
                action_label_[i]->visible = false;
                chord_btn_[i]->visible = false;
                cancel_btn_[i]->visible = false;
                continue;
            }
            const int ry = content_y + 6 + i * row_h - static_cast<int>(shortcut_scroll);
            const bool visible = !(ry + row_h - 6 <= content_y + 4 || ry >= content_y + content_h - 4);
            action_label_[i]->visible = visible;
            chord_btn_[i]->visible = visible;
            cancel_btn_[i]->visible = visible && capture_action_ == i;
            if (!visible) continue;
            const ShortcutAction action = static_cast<ShortcutAction>(i);
            ui.fill(row_x, ry, row_w, row_h - 6,
                     (i % 2 == 0) ? theme::palette().panel_bg_soft : theme::palette().panel_bg);
            action_label_[i]->setBounds(row_x + 12, ry + (row_h - 6 - 16) / 2, row_w - btn_w - 40, 0);
            action_label_[i]->setText(tr(ShortcutBindings::label(action)));
            action_label_[i]->setColorOverride(true, theme::palette().text);
            const int btn_h = row_h - 12;
            const int bxx = row_x + row_w - btn_w - 8;
            const int byy = ry + (row_h - 6 - btn_h) / 2;
            chord_btn_[i]->setBounds(bxx, byy, btn_w, btn_h);
            if (capture_action_ == i) {
                chord_btn_[i]->setLabel(tr(Str::SettingsPressKey));
                cancel_btn_[i]->setBounds(bxx - 84, byy, 76, btn_h);
                cancel_btn_[i]->setLabel(tr(Str::ConfirmCancel));
            } else {
                chord_btn_[i]->setLabel(ctx_.preferences.shortcuts_.get(action).toString());
            }
        }
    }

    const int footer_y = by + box_h - 46;
    reset_btn_->setBounds(bx + 24, footer_y, 150, 30);
    reset_btn_->setLabel(tr(Str::SettingsResetDefaults));
    close_btn_->setBounds(bx + box_w - 24 - 108, footer_y, 108, 30);
    close_btn_->setLabel(tr(Str::ButtonClose));
}

// ------------------------------------------------------------------ Project --

ProjectDialogPanel::ProjectDialogPanel(EditorDialogContext ctx) : ctx_(ctx) {
    setDialogSize(680, 560);
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 16, true)));
    sep_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    thispc_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    thispc_btn_->setOnClick([this]() {
        if (dir_.empty()) return;
        dir_.clear();
        refreshEntries();
    });
    path_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&path_input_)));
    path_field_->setOnChange([this](const std::string& value) {
        std::error_code ec;
        if (value.empty()) {
            dir_.clear();
            refreshEntries();
        } else {
            const std::filesystem::path typed = std::filesystem::u8path(value);
            if (std::filesystem::is_directory(typed, ec)) {
                dir_ = typed;
                refreshEntries();
            }
        }
    });
    up_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    up_btn_->setLabel("..");
    up_btn_->setOnClick([this]() {
        if (dir_.empty()) return;
        const std::filesystem::path parent = dir_.parent_path();
        if (parent.empty() || parent == dir_) {
            dir_.clear();
        } else {
            dir_ = parent;
        }
        refreshEntries();
    });
    empty_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    list_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    list_scroll_view_->setRowStep(28.0f);
    for (int i = 0; i < kMaxRows; ++i) {
        core::UiButton* row =
            static_cast<core::UiButton*>(list_scroll_view_->addChild(std::make_unique<core::UiButton>("")));
        row_btns_[i] = row;
        row->visible = false;
        row->setOnClick([this, i]() {
            if (row_is_dir_[i]) {
                dir_ = dir_ / std::filesystem::u8path(row_names_[i]);
                refreshEntries();
            } else {
                selected_ = row_index_[i];
            }
        });
    }
    name_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    name_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&name_)));
    ok_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    ok_btn_->setOnClick([this]() { confirm(); });
    cancel_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    cancel_btn_->setOnClick([this]() { ctx_.dialogs.closeActive(); });
}

void ProjectDialogPanel::open(ProjectDialogMode mode, const std::filesystem::path& initial_dir,
                              const std::string& default_name) {
    mode_ = mode;
    selected_ = -1;
    if (list_scroll_view_) list_scroll_view_->resetScroll();
    dir_ = initial_dir;
    name_ = default_name;
    refreshEntries();
}

void ProjectDialogPanel::refreshEntries() {
    entries_.clear();
    selected_ = -1;
    if (list_scroll_view_) list_scroll_view_->resetScroll();
    std::error_code ec;
    if (dir_.empty()) {
        path_input_.clear();
        const DWORD drives = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if ((drives & (1u << i)) == 0) continue;
            std::string name;
            name.push_back(static_cast<char>('A' + i));
            name += ":\\";
            entries_.push_back({name, true});
        }
        return;
    }
    path_input_ = dir_.u8string();
    for (std::filesystem::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) {
            const std::string name = it->path().filename().u8string();
            if (name.empty() || name[0] == '.') continue;
            entries_.push_back({name, true});
        } else if (mode_ == ProjectDialogMode::Load && it->is_regular_file(ec)) {
            if (it->path().extension().u8string() == ".stgproj") {
                entries_.push_back({it->path().filename().u8string(), false});
            }
        }
    }
    std::sort(entries_.begin(), entries_.end(),
              [](const std::pair<std::string, bool>& a, const std::pair<std::string, bool>& b) {
                  if (a.second != b.second) return a.second;
                  return a.first < b.first;
              });
}

void ProjectDialogPanel::confirm() {
    if (mode_ == ProjectDialogMode::Save) {
        const std::string parent = dir_.u8string();
        const std::string name = name_;
        ctx_.dialogs.closeActive();
        ctx_.project_workflow.saveProjectAsName(parent, name);
    } else if (mode_ == ProjectDialogMode::Load) {
        if (selected_ < 0 || selected_ >= static_cast<int>(entries_.size())) return;
        const auto& entry = entries_[static_cast<size_t>(selected_)];
        if (entry.second) return;
        const std::string path = (dir_ / std::filesystem::u8path(entry.first)).u8string();
        ctx_.dialogs.closeActive();
        ctx_.project_workflow.loadProjectFromFile(path);
    }
}

void ProjectDialogPanel::handleModalInput() {
    if (ctx_.input.key_pressed[VK_ESCAPE] && !ctx_.ui.isEditingText()) ctx_.dialogs.closeActive();
}

void ProjectDialogPanel::drawSelf(core::Ui& ui) {
    beginModalFrame(ui);
    const int box_w = frameWidth();
    const int box_h = frameHeight();
    const int bx = frameX();
    const int by = frameY();

    const bool save = (mode_ == ProjectDialogMode::Save);
    title_label_->setBounds(bx + 24, by + 18, box_w - 48, 0);
    title_label_->setText(save ? tr(Str::MenuSaveAs) : tr(Str::ButtonLoad));
    sep_->setBounds(bx + 24, by + 50, box_w - 48, 1);

    const int tpc_w = 76;
    const int up_w = 44;
    const int path_w = box_w - 48 - tpc_w - up_w - 16;
    thispc_btn_->setBounds(bx + 24, by + 56, tpc_w, 26);
    thispc_btn_->setLabel(pick("此电脑", "This PC"));
    const int path_x = bx + 24 + tpc_w + 8;
    path_field_->setBounds(path_x, by + 56, path_w, 26);
    up_btn_->setBounds(path_x + path_w + 8, by + 56, up_w, 26);

    const int list_x = bx + 24;
    const int list_y = by + 92;
    const int list_w = box_w - 48;
    const int list_h = 300;
    ui.fill(list_x, list_y, list_w, list_h, theme::palette().panel_bg);
    ui.stroke(list_x, list_y, list_w, list_h, theme::palette().panel_border);
    ui.blockRect(list_x, list_y, list_w, list_h);

    const int row_h = 28;
    const int total = static_cast<int>(entries_.size());
    const int inner_h = list_h - 8;
    if (list_scroll_view_) {
        list_scroll_view_->visible = true;
        list_scroll_view_->setBounds(list_x + 4, list_y + 4, list_w - 8, inner_h);
        list_scroll_view_->setContentHeight(static_cast<float>(total * row_h));
    }
    const float scroll = list_scroll_view_ ? list_scroll_view_->scroll() : 0.0f;

    empty_label_->visible = (total == 0);
    if (total == 0) {
        empty_label_->setBounds(list_x + 12, list_y + 10, list_w - 24, 0);
        empty_label_->setText(tr(Str::DialogEmptyHint));
        empty_label_->setColorOverride(true, theme::palette().text_faint);
    }

    for (int i = 0; i < kMaxRows; ++i) {
        if (i >= total) {
            row_btns_[i]->visible = false;
            row_is_dir_[i] = false;
            continue;
        }
        const int ry = list_y + 4 + i * row_h - static_cast<int>(scroll);
        const bool visible = !(ry + row_h <= list_y + 4 || ry >= list_y + list_h - 4);
        row_btns_[i]->visible = visible;
        if (!visible) continue;
        const auto& entry = entries_[static_cast<size_t>(i)];
        row_names_[i] = entry.first;
        row_is_dir_[i] = entry.second;
        row_index_[i] = i;
        const std::string label = entry.second ? (entry.first + "/") : entry.first;
        row_btns_[i]->setBounds(list_x + 6, ry, list_w - 12, row_h - 4);
        row_btns_[i]->setLabel(label);
        row_btns_[i]->setActive(selected_ == i);
    }
    const int footer_y = by + box_h - 46;
    name_label_->visible = save;
    name_field_->visible = save;
    if (save) {
        name_label_->setBounds(bx + 24, list_y + list_h + 10, 90, 0);
        name_label_->setText(tr(Str::ProjectNameLabel));
        name_label_->setColorOverride(true, theme::palette().text_dim);
        name_field_->setBounds(bx + 114, list_y + list_h + 6, box_w - 48 - 90, 26);
    }

    const int cw = 108;
    cancel_btn_->setBounds(bx + box_w - 24 - cw, footer_y, cw, 30);
    cancel_btn_->setLabel(tr(Str::ConfirmCancel));
    ok_btn_->setBounds(bx + box_w - 24 - cw - 116, footer_y, cw, 30);
    ok_btn_->setLabel(tr(Str::ButtonOk));
}

// ---------------------------------------------------------------- TextureImport --

TextureImportDialogPanel::TextureImportDialogPanel(EditorDialogContext ctx) : ctx_(ctx) {
    setDialogSize(980, 640);
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 16, true)));
    sep_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    thispc_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    thispc_btn_->setOnClick([this]() {
        if (dir_.empty()) return;
        dir_.clear();
        refreshEntries();
    });
    path_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&path_input_)));
    path_field_->setOnChange([this](const std::string& value) {
        std::error_code ec;
        if (value.empty()) {
            dir_.clear();
            refreshEntries();
        } else {
            const std::filesystem::path typed = std::filesystem::u8path(value);
            if (std::filesystem::is_directory(typed, ec)) {
                dir_ = typed;
                refreshEntries();
            }
        }
    });
    up_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    up_btn_->setLabel("..");
    up_btn_->setOnClick([this]() {
        if (dir_.empty()) return;
        const std::filesystem::path parent = dir_.parent_path();
        if (parent.empty() || parent == dir_) {
            dir_.clear();
        } else {
            dir_ = parent;
        }
        refreshEntries();
    });
    refresh_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    refresh_btn_->setOnClick([this]() {
        error_.clear();
        refreshEntries();
    });
    mode_compress_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    mode_compress_btn_->setOnClick([this]() {
        import_mode_ = 0;
        error_.clear();
    });
    mode_crop_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    mode_crop_btn_->setOnClick([this]() {
        import_mode_ = 1;
        error_.clear();
    });
    empty_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    selection_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    error_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    list_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    list_scroll_view_->setRowStep(28.0f);
    for (int i = 0; i < kMaxRows; ++i) {
        core::UiButton* row =
            static_cast<core::UiButton*>(list_scroll_view_->addChild(std::make_unique<core::UiButton>("")));
        row_btns_[i] = row;
        row->visible = false;
        row->setOnClick([this, i]() {
            if (row_is_dir_[i]) {
                dir_ = dir_ / std::filesystem::u8path(row_names_[i]);
                refreshEntries();
            } else {
                selected_ = row_index_[i];
                error_.clear();
                refreshPreview();
            }
        });
    }
    ok_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    ok_btn_->setOnClick([this]() { confirm(); });
    cancel_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    cancel_btn_->setOnClick([this]() {
        rememberDirectory(true);
        ctx_.dialogs.closeActive();
    });
}

void TextureImportDialogPanel::rememberDirectory(bool save) {
    std::error_code ec;
    if (dir_.empty() || !std::filesystem::is_directory(dir_, ec)) return;
    ctx_.preferences.settings_.last_import_dir = dir_.u8string();
    if (save) ctx_.preferences.saveSettings();
}

void TextureImportDialogPanel::open(const std::filesystem::path& initial_dir) {
    selected_ = -1;
    if (list_scroll_view_) list_scroll_view_->resetScroll();
    error_.clear();
    selected_name_.clear();
    replace_target_.clear();
    import_mode_ = 0;
    std::error_code ec;
    dir_ = initial_dir;
    if (dir_.empty() || !std::filesystem::is_directory(dir_, ec)) dir_ = std::filesystem::current_path(ec);
    refreshEntries();
}

void TextureImportDialogPanel::openForReplace(const std::string& relative_path, const std::filesystem::path& initial_dir) {
    open(initial_dir);
    replace_target_ = relative_path;
}

void TextureImportDialogPanel::refreshEntries() {
    entries_.clear();
    selected_ = -1;
    if (list_scroll_view_) list_scroll_view_->resetScroll();
    preview_path_.clear();
    preview_error_.clear();
    preview_bgra_.clear();
    preview_w_ = 0;
    preview_h_ = 0;
    ++preview_version_;
    std::error_code ec;
    if (dir_.empty()) {
        path_input_.clear();
        const DWORD drives = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if ((drives & (1u << i)) == 0) continue;
            std::string name;
            name.push_back(static_cast<char>('A' + i));
            name += ":\\";
            entries_.push_back({name, true});
        }
        return;
    }
    path_input_ = dir_.u8string();
    rememberDirectory(false);
    for (std::filesystem::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) {
            const std::string name = it->path().filename().u8string();
            if (name.empty() || name[0] == '.') continue;
            entries_.push_back({name, true});
        } else if (it->is_regular_file(ec)) {
            const std::string name = it->path().filename().u8string();
            if (name.empty() || name[0] == '.') continue;
            if (!isSupportedImageFile(name)) continue;
            entries_.push_back({name, false});
        }
    }
    std::sort(entries_.begin(), entries_.end(),
              [](const std::pair<std::string, bool>& a, const std::pair<std::string, bool>& b) {
                  if (a.second != b.second) return a.second;
                  return a.first < b.first;
              });
}

void TextureImportDialogPanel::refreshPreview() {
    preview_error_.clear();
    if (selected_ < 0 || selected_ >= static_cast<int>(entries_.size()) || entries_[static_cast<size_t>(selected_)].second) {
        preview_path_.clear();
        preview_bgra_.clear();
        preview_w_ = 0;
        preview_h_ = 0;
        ++preview_version_;
        return;
    }
    const std::string source = (dir_ / std::filesystem::u8path(entries_[static_cast<size_t>(selected_)].first)).u8string();
    if (source == preview_path_ && !preview_bgra_.empty()) return;
    preview_path_ = source;
    preview_bgra_.clear();
    preview_w_ = 0;
    preview_h_ = 0;
    ++preview_version_;
    std::vector<unsigned char> rgba;
    int width = 0;
    int height = 0;
    std::string decode_error;
    if (!core::decodeImageFile(source, &rgba, &width, &height, &decode_error)) {
        preview_error_ = pick("无法预览该图片", "Cannot preview this image");
        return;
    }
    buildImportPreviewBgra(rgba, width, height, theme::palette().panel_bg, &preview_bgra_, &preview_w_, &preview_h_);
}

void TextureImportDialogPanel::confirm() {
    if (selected_ < 0 || selected_ >= static_cast<int>(entries_.size())) {
        error_ = pick("请选择要导入的图片文件", "Select an image file to import");
        return;
    }
    const auto& entry = entries_[static_cast<size_t>(selected_)];
    if (entry.second) return;
    const std::string source = (dir_ / std::filesystem::u8path(entry.first)).u8string();
    const bool is_replace = !replace_target_.empty();
    auto reportFailure = [&](const std::string& message) {
        error_ = message.empty()
                     ? pick("纹理导入失败", "Texture import failed")
                     : message;
        LOG_FILE_WARN("texture {} failed: {} ({})", is_replace ? "reimport" : "import", source, error_);
        rememberDirectory(true);
        ctx_.status.setStatusTransient(std::string(pick("纹理导入失败：", "Texture import failed: ")) + error_, 5.0f);
        ctx_.dialogs.showError(entry.first, error_);
    };
    if (ctx_.textures.textureResourceDir().empty()) {
        reportFailure(pick("请先保存项目后再导入纹理", "Save the project before importing textures"));
        return;
    }
    const std::string target =
        is_replace ? replace_target_ : ctx_.textures.makeUniqueTexturePath(source);
    if (target.empty()) {
        reportFailure(pick("无法生成纹理文件路径", "Cannot generate texture path"));
        return;
    }
    const TextureImportMode mode =
        import_mode_ == 1 ? TextureImportMode::ManualCrop : TextureImportMode::CompressSquare;
    core::TextureAssetData data;
    std::string error;
    if (!ctx_.textures.decodeImportImage(source, mode, &data, &error)) {
        reportFailure(error);
        return;
    }
    if (mode == TextureImportMode::ManualCrop) {
        rememberDirectory(true);
        ctx_.dialogs.closeActive();
        ctx_.workbenches.openPendingTextureEditor(target, std::move(data));
        if (ctx_.workbenches.activeWorkbench() != WorkbenchKind::TextureEditor ||
            ctx_.workbenches.editingTexturePath() != target) {
            LOG_FILE_WARN("pending texture editor open failed after import: {}", target);
            ctx_.dialogs.showError(target, pick("纹理已导入但纹理编辑器打开失败", "Texture imported but editor failed to open"));
            return;
        }
        ctx_.status.setStatusTransient(
            pick("裁剪模式下请先手动裁剪为正方形后保存", "Crop mode: crop to square before saving"), 5.0f);
        return;
    }
    if (!ctx_.textures.commitAsset(target, data, &error)) {
        reportFailure(error.empty() ? pick("纹理写入失败", "Failed to write texture") : error);
        return;
    }
    rememberDirectory(true);
    ctx_.dialogs.closeActive();
    ctx_.workbenches.openTextureEditor(target);
    if (ctx_.workbenches.activeWorkbench() != WorkbenchKind::TextureEditor ||
        ctx_.workbenches.editingTexturePath() != target) {
        LOG_FILE_WARN("texture editor open failed after import: {}", target);
        ctx_.dialogs.showError(target, pick("纹理已导入但纹理编辑器打开失败", "Texture imported but editor failed to open"));
        return;
    }
    ctx_.status.setStatusTransient(
        std::string(is_replace ? pick("已重新导入纹理：", "Texture reimported: ")
                               : pick("已导入纹理：", "Texture imported: ")) +
            target,
        3.0f);
}

void TextureImportDialogPanel::handleModalInput() {
    if (ctx_.input.key_pressed[VK_ESCAPE] && !ctx_.ui.isEditingText()) {
        rememberDirectory(true);
        ctx_.dialogs.closeActive();
    }
}

void TextureImportDialogPanel::drawSelf(core::Ui& ui) {
    beginModalFrame(ui);
    const int box_w = frameWidth();
    const int box_h = frameHeight();
    const int bx = frameX();
    const int by = frameY();

    title_label_->setBounds(bx + 24, by + 18, box_w - 48, 0);
    title_label_->setText(replace_target_.empty() ? pick("导入纹理", "Import Texture")
                                                  : pick("重新导入纹理", "Reimport Texture"));
    sep_->setBounds(bx + 24, by + 50, box_w - 48, 1);

    const int tpc_w = 76;
    const int up_w = 44;
    const int refresh_w = 76;
    const int path_w = box_w - 48 - tpc_w - up_w - refresh_w - 24;
    thispc_btn_->setBounds(bx + 24, by + 56, tpc_w, 26);
    thispc_btn_->setLabel(pick("此电脑", "This PC"));
    const int path_x = bx + 24 + tpc_w + 8;
    path_field_->setBounds(path_x, by + 56, std::max(80, path_w), 26);
    up_btn_->setBounds(path_x + path_w + 8, by + 56, up_w, 26);
    refresh_btn_->setBounds(path_x + path_w + 8 + up_w + 8, by + 56, refresh_w, 26);
    refresh_btn_->setLabel(pick("刷新", "Refresh"));

    ui.text(bx + 24, by + 93, pick("导入模式：", "Import mode:"), theme::palette().text_dim, 11);
    const int mode_x = bx + 118;
    mode_compress_btn_->setBounds(mode_x, by + 88, 168, 24);
    mode_compress_btn_->setLabel(pick("压缩为正方形（默认）", "Compress to Square"));
    mode_compress_btn_->setActive(import_mode_ == 0);
    mode_crop_btn_->setBounds(mode_x + 174, by + 88, 198, 24);
    mode_crop_btn_->setLabel(pick("裁剪模式（手动裁剪）", "Crop Mode (Manual)"));
    mode_crop_btn_->setActive(import_mode_ == 1);

    const int list_x = bx + 24;
    const int list_y = by + 120;
    const int list_w = 440;
    const int list_h = 360;
    ui.fill(list_x, list_y, list_w, list_h, theme::palette().panel_bg);
    ui.stroke(list_x, list_y, list_w, list_h, theme::palette().panel_border);
    ui.blockRect(list_x, list_y, list_w, list_h);

    const int row_h = 28;
    const int total = static_cast<int>(entries_.size());
    const int inner_h = list_h - 8;
    if (list_scroll_view_) {
        list_scroll_view_->visible = true;
        list_scroll_view_->setBounds(list_x + 4, list_y + 4, list_w - 8, inner_h);
        list_scroll_view_->setContentHeight(static_cast<float>(total * row_h));
    }
    const float scroll = list_scroll_view_ ? list_scroll_view_->scroll() : 0.0f;

    empty_label_->visible = (total == 0);
    if (total == 0) {
        empty_label_->setBounds(list_x + 12, list_y + 10, list_w - 24, 0);
        empty_label_->setText(pick("该目录下没有子目录或可导入图片", "No subfolders or supported images in this folder"));
        empty_label_->setColorOverride(true, theme::palette().text_faint);
    }

    selected_name_.clear();
    for (int i = 0; i < kMaxRows; ++i) {
        if (i >= total) {
            row_btns_[i]->visible = false;
            row_is_dir_[i] = false;
            continue;
        }
        const int ry = list_y + 4 + i * row_h - static_cast<int>(scroll);
        const bool visible = !(ry + row_h <= list_y + 4 || ry >= list_y + list_h - 4);
        row_btns_[i]->visible = visible;
        if (!visible) continue;
        const auto& entry = entries_[static_cast<size_t>(i)];
        row_names_[i] = entry.first;
        row_is_dir_[i] = entry.second;
        row_index_[i] = i;
        const std::string label = entry.second ? (entry.first + "/") : entry.first;
        row_btns_[i]->setBounds(list_x + 6, ry, list_w - 12, row_h - 4);
        row_btns_[i]->setLabel(label);
        row_btns_[i]->setActive(!entry.second && selected_ == i);
        if (!entry.second && selected_ == i) selected_name_ = entry.first;
    }
    const int preview_x = list_x + list_w + 16;
    const int preview_y = list_y;
    const int preview_panel_w = std::max(120, box_w - 48 - list_w - 16);
    const int preview_panel_h = list_h;
    ui.fill(preview_x, preview_y, preview_panel_w, preview_panel_h, theme::palette().panel_bg);
    ui.stroke(preview_x, preview_y, preview_panel_w, preview_panel_h, theme::palette().panel_border);
    ui.blockRect(preview_x, preview_y, preview_panel_w, preview_panel_h);
    if (!preview_bgra_.empty() && preview_w_ > 0 && preview_h_ > 0) {
        const int pad = 10;
        const int avail_w = std::max(1, preview_panel_w - pad * 2);
        const int avail_h = std::max(1, preview_panel_h - pad * 2);
        const int side = std::max(1, std::min(avail_w, avail_h));
        const int dx = preview_x + (preview_panel_w - side) / 2;
        const int dy = preview_y + (preview_panel_h - side) / 2;
        ui.drawImage(kImportPreviewImageId, dx, dy, side, side, preview_bgra_.data(), preview_w_, preview_h_,
                     preview_version_);
    } else if (!preview_error_.empty() && selected_ >= 0) {
        const int ew = ui.textWidth(preview_error_.c_str(), 12);
        ui.text(preview_x + std::max(4, (preview_panel_w - ew) / 2),
                preview_y + (preview_panel_h - 17) / 2, preview_error_.c_str(), theme::palette().text_faint, 12);
    }

    const int info_y = list_y + list_h + 10;
    selection_label_->setBounds(bx + 24, info_y, box_w - 48, 0);
    if (!selected_name_.empty()) {
        selection_label_->setText((std::string(pick("已选择：", "Selected: ")) + selected_name_).c_str());
        selection_label_->setColorOverride(true, theme::palette().text);
    } else {
        selection_label_->setText(pick("点击子目录进入，选择图片文件后点击导入，将自动转换为 .pdtexture",
                                       "Open folders and pick an image; import converts it to .pdtexture"));
        selection_label_->setColorOverride(true, theme::palette().text_dim);
    }
    error_label_->visible = !error_.empty();
    if (!error_.empty()) {
        error_label_->setBounds(bx + 24, info_y + 20, box_w - 48, 0);
        error_label_->setText(error_.c_str());
        error_label_->setColorOverride(true, theme::palette().warning);
    }

    const int footer_y = by + box_h - 46;
    const int cw = 108;
    cancel_btn_->setBounds(bx + box_w - 24 - cw, footer_y, cw, 30);
    cancel_btn_->setLabel(tr(Str::ConfirmCancel));
    ok_btn_->setBounds(bx + box_w - 24 - cw - 116, footer_y, cw, 30);
    ok_btn_->setLabel(replace_target_.empty() ? pick("导入", "Import") : pick("重新导入", "Reimport"));
}

// ---------------------------------------------------------------- AssetImport --

AssetImportDialogPanel::AssetImportDialogPanel(EditorDialogContext ctx) : ctx_(ctx) {
    setDialogSize(980, 640);
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 16, true)));
    sep_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    thispc_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    thispc_btn_->setOnClick([this]() {
        if (dir_.empty()) return;
        dir_.clear();
        refreshEntries();
    });
    path_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&path_input_)));
    path_field_->setOnChange([this](const std::string& value) {
        std::error_code ec;
        if (value.empty()) {
            dir_.clear();
            refreshEntries();
        } else {
            const std::filesystem::path typed = std::filesystem::u8path(value);
            if (std::filesystem::is_directory(typed, ec)) {
                dir_ = typed;
                refreshEntries();
            }
        }
    });
    up_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    up_btn_->setLabel("..");
    up_btn_->setOnClick([this]() {
        if (dir_.empty()) return;
        const std::filesystem::path parent = dir_.parent_path();
        if (parent.empty() || parent == dir_) {
            dir_.clear();
        } else {
            dir_ = parent;
        }
        refreshEntries();
    });
    refresh_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    refresh_btn_->setOnClick([this]() {
        error_.clear();
        refreshEntries();
    });
    empty_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    selection_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    error_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    list_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    list_scroll_view_->setRowStep(28.0f);
    for (int i = 0; i < kMaxRows; ++i) {
        core::UiButton* row =
            static_cast<core::UiButton*>(list_scroll_view_->addChild(std::make_unique<core::UiButton>("")));
        row_btns_[i] = row;
        row->visible = false;
        row->setOnClick([this, i]() {
            if (row_is_dir_[i]) {
                dir_ = dir_ / std::filesystem::u8path(row_names_[i]);
                refreshEntries();
            } else {
                selected_ = row_index_[i];
                error_.clear();
                refreshSelectionInfo();
            }
        });
    }
    ok_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    ok_btn_->setOnClick([this]() { confirm(); });
    cancel_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    cancel_btn_->setOnClick([this]() {
        rememberDirectory(true);
        ctx_.dialogs.closeActive();
    });
}

void AssetImportDialogPanel::rememberDirectory(bool save) {
    std::error_code ec;
    if (dir_.empty() || !std::filesystem::is_directory(dir_, ec)) return;
    ctx_.preferences.settings_.last_import_dir = dir_.u8string();
    if (save) ctx_.preferences.saveSettings();
}

bool AssetImportDialogPanel::acceptsEntry(const std::string& name) const {
    if (kind_ == AssetImportKind::StaticMesh) return isImportMeshSourceFile(name);
    return core::isSupportedAudioFile(name);
}

void AssetImportDialogPanel::open(AssetImportKind kind, const std::filesystem::path& initial_dir) {
    kind_ = kind;
    selected_ = -1;
    if (list_scroll_view_) list_scroll_view_->resetScroll();
    error_.clear();
    selected_name_.clear();
    selected_info_.clear();
    std::error_code ec;
    dir_ = initial_dir;
    if (dir_.empty() || !std::filesystem::is_directory(dir_, ec)) dir_ = std::filesystem::current_path(ec);
    refreshEntries();
}

void AssetImportDialogPanel::refreshEntries() {
    entries_.clear();
    selected_ = -1;
    if (list_scroll_view_) list_scroll_view_->resetScroll();
    selected_name_.clear();
    selected_info_.clear();
    std::error_code ec;
    if (dir_.empty()) {
        path_input_.clear();
        const DWORD drives = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if ((drives & (1u << i)) == 0) continue;
            std::string name;
            name.push_back(static_cast<char>('A' + i));
            name += ":\\";
            entries_.push_back({name, true});
        }
        return;
    }
    path_input_ = dir_.u8string();
    rememberDirectory(false);
    for (std::filesystem::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) {
            const std::string name = it->path().filename().u8string();
            if (name.empty() || name[0] == '.') continue;
            entries_.push_back({name, true});
        } else if (it->is_regular_file(ec)) {
            const std::string name = it->path().filename().u8string();
            if (name.empty() || name[0] == '.') continue;
            if (!acceptsEntry(name)) continue;
            entries_.push_back({name, false});
        }
    }
    std::sort(entries_.begin(), entries_.end(),
              [](const std::pair<std::string, bool>& a, const std::pair<std::string, bool>& b) {
                  if (a.second != b.second) return a.second;
                  return a.first < b.first;
              });
}

void AssetImportDialogPanel::refreshSelectionInfo() {
    selected_info_.clear();
    if (selected_ < 0 || selected_ >= static_cast<int>(entries_.size()) || entries_[static_cast<size_t>(selected_)].second) {
        return;
    }
    const std::string& name = entries_[static_cast<size_t>(selected_)].first;
    selected_name_ = name;
    const std::filesystem::path source = dir_ / std::filesystem::u8path(name);
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(source, ec);
    const std::string size_text = ec ? std::string(pick("未知", "Unknown")) : formatImportFileSize(size);
    if (kind_ == AssetImportKind::StaticMesh) {
        selected_info_ = std::string(pick("源文件：GLB / FBX 模型\n", "Source: GLB / FBX model\n")) +
                         pick("导入格式：静态 .pdmesh / 骨骼 .pdskel / 动作 .pdanim\n",
                              "Targets: static .pdmesh / skeletal .pdskel / animation .pdanim\n") +
                         pick("保存内容：顶点、索引、材质槽、内嵌图片、骨架、蒙皮权重与动作关键帧\n",
                              "Contents: vertices, indices, material slots, embedded images, skeleton, skin weights, animation keys\n") +
                         pick("文件大小：", "File size: ") + size_text;
    } else {
        selected_info_ = std::string(pick("源文件：音频文件\n", "Source: audio file\n")) +
                         pick("导入格式：.pdaudio（统一 16 位 PCM）\n", "Target: .pdaudio (unified 16-bit PCM)\n") +
                         pick("保存内容：保留声道数与采样率，解码为多声道交错 PCM\n",
                              "Contents: keeps channels and sample rate, decoded to interleaved PCM\n") +
                         pick("文件大小：", "File size: ") + size_text;
    }
}

void AssetImportDialogPanel::confirm() {
    if (selected_ < 0 || selected_ >= static_cast<int>(entries_.size())) {
        error_ = pick("请选择要导入的文件", "Select a file to import");
        return;
    }
    const auto& entry = entries_[static_cast<size_t>(selected_)];
    if (entry.second) return;
    const std::string source = (dir_ / std::filesystem::u8path(entry.first)).u8string();
    const bool is_mesh = kind_ == AssetImportKind::StaticMesh;
    std::string source_extension = std::filesystem::u8path(source).extension().u8string();
    for (char& c : source_extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool is_fbx = source_extension == ".fbx";
    auto reportFailure = [&](const std::string& message) {
        const std::string kind_name = is_mesh ? pick("模型", "model") : pick("音频", "audio");
        error_ = message.empty() ? std::string(pick("导入失败", "Import failed")) : message;
        LOG_FILE_WARN("{} import failed: {} ({})", kind_name, source, error_);
        rememberDirectory(true);
        ctx_.status.setStatusTransient(std::string(pick("导入失败：", "Import failed: ")) + error_, 5.0f);
        ctx_.dialogs.showError(entry.first, error_);
    };
    std::string error;
    std::string target;
    ModelImportResult model_result;
    if (is_mesh) {
        target = ctx_.meshes.importModel(source, &model_result, &error);
    } else {
        target = ctx_.audios.importAudio(source, &error);
    }
    if (target.empty()) {
        reportFailure(error);
        return;
    }
    rememberDirectory(true);
    ctx_.dialogs.closeActive();
    if (is_mesh) {
        const std::string summary = pick("已导入模型：静态网格 ", "Model imported: static ") +
                                    std::to_string(model_result.static_meshes.size()) + pick("，骨骼网格 ",
                                                                                              ", skeletal ") +
                                    std::to_string(model_result.skeletal_meshes.size()) + pick("，骨骼动作 ",
                                                                                               ", animations ") +
                                    std::to_string(model_result.animations.size());
        ctx_.status.setStatusTransient(summary, 5.0f);
        LOG_FILE_INFO("model imported: {} ({} static, {} skeletal, {} animations, fbx={})", source,
                      model_result.static_meshes.size(), model_result.skeletal_meshes.size(),
                      model_result.animations.size(), is_fbx);
    } else {
        ctx_.status.setStatusTransient(std::string(pick("已导入音频：", "Audio imported: ")) + target, 4.0f);
    }
}

void AssetImportDialogPanel::handleModalInput() {
    if (ctx_.input.key_pressed[VK_ESCAPE] && !ctx_.ui.isEditingText()) {
        rememberDirectory(true);
        ctx_.dialogs.closeActive();
    }
}

void AssetImportDialogPanel::drawSelf(core::Ui& ui) {
    beginModalFrame(ui);
    const int box_w = frameWidth();
    const int box_h = frameHeight();
    const int bx = frameX();
    const int by = frameY();
    const bool is_mesh = kind_ == AssetImportKind::StaticMesh;

    title_label_->setBounds(bx + 24, by + 18, box_w - 48, 0);
    title_label_->setText(is_mesh ? pick("导入模型（GLB / FBX）", "Import Model (GLB / FBX)")
                                  : pick("导入音频", "Import Audio"));
    sep_->setBounds(bx + 24, by + 50, box_w - 48, 1);

    const int tpc_w = 76;
    const int up_w = 44;
    const int refresh_w = 76;
    const int path_w = box_w - 48 - tpc_w - up_w - refresh_w - 24;
    thispc_btn_->setBounds(bx + 24, by + 56, tpc_w, 26);
    thispc_btn_->setLabel(pick("此电脑", "This PC"));
    const int path_x = bx + 24 + tpc_w + 8;
    path_field_->setBounds(path_x, by + 56, std::max(80, path_w), 26);
    up_btn_->setBounds(path_x + path_w + 8, by + 56, up_w, 26);
    refresh_btn_->setBounds(path_x + path_w + 8 + up_w + 8, by + 56, refresh_w, 26);
    refresh_btn_->setLabel(pick("刷新", "Refresh"));

    ui.text(bx + 24, by + 92,
            is_mesh ? pick("支持 .glb 与 .fbx；自动提取静态网格体(.pdmesh)、骨骼网格体(.pdskel)与骨骼动作(.pdanim)",
                           "Supports .glb and .fbx; extracts static meshes (.pdmesh), skeletal meshes (.pdskel) and animations (.pdanim).")
                    : pick("可导入 wav / mp3 / flac / ogg / opus / m4a / aac / wma 等音频；导入后统一转换为 .pdaudio（PCM16）",
                           "Import wav / mp3 / flac / ogg / opus / m4a / aac / wma audio; converted to unified .pdaudio (PCM16)."),
            theme::palette().text_dim, 11, false, box_w - 48);

    const int list_x = bx + 24;
    const int list_y = by + 116;
    const int list_w = 440;
    const int list_h = 380;
    ui.fill(list_x, list_y, list_w, list_h, theme::palette().panel_bg);
    ui.stroke(list_x, list_y, list_w, list_h, theme::palette().panel_border);
    ui.blockRect(list_x, list_y, list_w, list_h);

    const int row_h = 28;
    const int total = static_cast<int>(entries_.size());
    const int inner_h = list_h - 8;
    if (list_scroll_view_) {
        list_scroll_view_->visible = true;
        list_scroll_view_->setBounds(list_x + 4, list_y + 4, list_w - 8, inner_h);
        list_scroll_view_->setContentHeight(static_cast<float>(total * row_h));
    }
    const float scroll = list_scroll_view_ ? list_scroll_view_->scroll() : 0.0f;

    empty_label_->visible = (total == 0);
    if (total == 0) {
        empty_label_->setBounds(list_x + 12, list_y + 10, list_w - 24, 0);
        empty_label_->setText(is_mesh ? pick("该目录下没有子目录或可导入的 .glb / .fbx 文件",
                                             "No subfolders or supported .glb / .fbx files in this folder")
                                      : pick("该目录下没有子目录或可导入的音频文件",
                                             "No subfolders or supported audio files in this folder"));
        empty_label_->setColorOverride(true, theme::palette().text_faint);
    }

    for (int i = 0; i < kMaxRows; ++i) {
        if (i >= total) {
            row_btns_[i]->visible = false;
            row_is_dir_[i] = false;
            continue;
        }
        const int ry = list_y + 4 + i * row_h - static_cast<int>(scroll);
        const bool visible = !(ry + row_h <= list_y + 4 || ry >= list_y + list_h - 4);
        row_btns_[i]->visible = visible;
        if (!visible) continue;
        const auto& entry = entries_[static_cast<size_t>(i)];
        row_names_[i] = entry.first;
        row_is_dir_[i] = entry.second;
        row_index_[i] = i;
        const std::string label = entry.second ? (entry.first + "/") : entry.first;
        row_btns_[i]->setBounds(list_x + 6, ry, list_w - 12, row_h - 4);
        row_btns_[i]->setLabel(label);
        row_btns_[i]->setActive(!entry.second && selected_ == i);
    }
    const int preview_x = list_x + list_w + 16;
    const int preview_y = list_y;
    const int preview_panel_w = std::max(120, box_w - 48 - list_w - 16);
    const int preview_panel_h = list_h;
    ui.fill(preview_x, preview_y, preview_panel_w, preview_panel_h, theme::palette().panel_bg);
    ui.stroke(preview_x, preview_y, preview_panel_w, preview_panel_h, theme::palette().panel_border);
    ui.blockRect(preview_x, preview_y, preview_panel_w, preview_panel_h);
    if (!selected_info_.empty()) {
        int ty = preview_y + 14;
        size_t start = 0;
        int line_index = 0;
        while (start <= selected_info_.size()) {
            const size_t end = selected_info_.find('\n', start);
            const std::string line = selected_info_.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!line.empty()) {
                ui.text(preview_x + 14, ty, line.c_str(),
                        line_index == 0 ? theme::palette().text : theme::palette().text_dim, line_index == 0 ? 12 : 11,
                        line_index == 0, preview_panel_w - 28);
                ty += line_index == 0 ? 26 : 20;
            }
            ++line_index;
            if (end == std::string::npos) break;
            start = end + 1;
        }
    } else {
        ui.text(preview_x + 14, preview_y + 14,
                is_mesh ? pick("选择左侧 .glb / .fbx 文件查看导入说明",
                               "Pick a .glb / .fbx file on the left to see import info")
                        : pick("选择左侧音频文件查看导入说明", "Pick an audio file on the left to see import info"),
                theme::palette().text_faint, 11, false, preview_panel_w - 28);
    }

    const int info_y = list_y + list_h + 10;
    selection_label_->setBounds(bx + 24, info_y, box_w - 48, 0);
    if (!selected_name_.empty()) {
        selection_label_->setText((std::string(pick("已选择：", "Selected: ")) + selected_name_).c_str());
        selection_label_->setColorOverride(true, theme::palette().text);
    } else {
        selection_label_->setText(is_mesh
                                      ? pick("点击子目录进入，选择 .glb 或 .fbx 文件后点击导入",
                                             "Open folders and pick a .glb or .fbx file, then import")
                                      : pick("点击子目录进入，选择音频文件后点击导入，将自动转换为 .pdaudio",
                                             "Open folders and pick an audio file; import converts it to .pdaudio"));
        selection_label_->setColorOverride(true, theme::palette().text_dim);
    }
    error_label_->visible = !error_.empty();
    if (!error_.empty()) {
        error_label_->setBounds(bx + 24, info_y + 20, box_w - 48, 0);
        error_label_->setText(error_.c_str());
        error_label_->setColorOverride(true, theme::palette().warning);
    }

    const int footer_y = by + box_h - 46;
    const int cw = 108;
    cancel_btn_->setBounds(bx + box_w - 24 - cw, footer_y, cw, 30);
    cancel_btn_->setLabel(tr(Str::ConfirmCancel));
    ok_btn_->setBounds(bx + box_w - 24 - cw - 116, footer_y, cw, 30);
    ok_btn_->setLabel(pick("导入", "Import"));
}

}  // namespace editor
}  // namespace cec
