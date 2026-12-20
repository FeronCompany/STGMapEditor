#pragma once

#include <string>
#include <vector>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;

// 确认删除对话框（对象化控件树）。
class ConfirmDialogPanel : public core::UiModalPanel {
public:
    explicit ConfirmDialogPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorApp* app_ = nullptr;
    core::UiLabel* title_label_ = nullptr;
    core::UiLabel* message_label_ = nullptr;
    core::UiLabel* hint_label_ = nullptr;
    core::UiCheckbox* recurse_subclasses_check_ = nullptr;
    core::UiButton* cancel_btn_ = nullptr;
    core::UiButton* delete_btn_ = nullptr;
};

// 读取失败错误对话框（对象化控件树）。
class ErrorDialogPanel : public core::UiModalPanel {
public:
    explicit ErrorDialogPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorApp* app_ = nullptr;
    core::UiLabel* title_label_ = nullptr;
    core::UiLabel* path_label_ = nullptr;
    core::UiLabel* hint_label_ = nullptr;
    core::UiLabel* reason_label_ = nullptr;
    core::UiButton* ok_btn_ = nullptr;
};

// 关于对话框（对象化控件树）。
class AboutDialogPanel : public core::UiModalPanel {
public:
    explicit AboutDialogPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorApp* app_ = nullptr;
    core::UiPaint* logo_paint_ = nullptr;
    core::UiLabel* title_label_ = nullptr;
    core::UiSeparator* sep_ = nullptr;
    core::UiLabel* row_label_[4] = {};
    core::UiLabel* row_value_[4] = {};
    core::UiLabel* desc_label_ = nullptr;
    core::UiButton* close_btn_ = nullptr;
    int logo_x_ = 0;
    int logo_y_ = 0;
};

// 设置对话框（对象化控件树）：左侧页面列表 + 常规/快捷键页 + 底栏按钮。
class SettingsDialogPanel : public core::UiModalPanel {
public:
    explicit SettingsDialogPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    static constexpr int kMaxActions = 20;

    EditorApp* app_ = nullptr;
    core::UiLabel* title_label_ = nullptr;
    core::UiSeparator* sep_ = nullptr;
    core::UiButton* nav_btns_[5] = {};
    enum GraphicsRow { Preset, Scale, AA, Sun, Local, Exposure, Fps, EffectView, Hdr, Bloom, Ao, Soft, Contact,
                       Indirect, Reflections, WhiteBalance, AoRadius, ContactRange, GraphicsRows };
    int graphics_indices_[GraphicsRows] = {};
    int displayed_indices_[GraphicsRows] = {};
    core::UiLabel* graphics_labels_[GraphicsRows] = {};
    core::UiDropdown* graphics_lists_[GraphicsRows] = {};
    core::UiCheckbox* graphics_checks_[3] = {};
    core::UiLabel* graphics_status_ = nullptr;
    void changeGraphics(int row, int index);
    void layoutGraphics(core::Ui& ui, int x, int y, int w, int h);
    core::UiCheckbox* antialias_check_ = nullptr;
    core::UiLabel* axis_mode_label_ = nullptr;
    core::UiDropdown* axis_mode_dropdown_ = nullptr;
    std::string axis_item_y_;
    std::string axis_item_z_;
    core::UiLabel* default_scene_label_ = nullptr;
    core::UiDropdown* default_scene_dropdown_ = nullptr;
    std::vector<std::string> default_scene_items_;
    core::UiLabel* render_mode_label_ = nullptr;
    core::UiDropdown* render_mode_ = nullptr;
    core::UiCheckbox* render_stats_ = nullptr;
    core::UiButton* render_export_ = nullptr;
    core::UiLabel* screen_log_lifetime_label_ = nullptr;
    core::UiNumberField* screen_log_lifetime_field_ = nullptr;
    core::UiLabel* screen_log_color_labels_[4] = {};
    core::UiColorPicker* screen_log_color_pickers_[4] = {};
    core::UiLabel* action_label_[kMaxActions] = {};
    core::UiButton* chord_btn_[kMaxActions] = {};
    core::UiButton* cancel_btn_[kMaxActions] = {};
    core::UiButton* reset_btn_ = nullptr;
    core::UiButton* close_btn_ = nullptr;
};

// 项目文件对话框（对象化控件树）：保存/读取共用的目录与文件浏览器。
class ProjectDialogPanel : public core::UiModalPanel {
public:
    explicit ProjectDialogPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    static constexpr int kMaxRows = 64;

    EditorApp* app_ = nullptr;
    core::UiLabel* title_label_ = nullptr;
    core::UiSeparator* sep_ = nullptr;
    core::UiButton* thispc_btn_ = nullptr;
    core::UiTextField* path_field_ = nullptr;
    core::UiButton* up_btn_ = nullptr;
    core::UiLabel* empty_label_ = nullptr;
    core::UiButton* row_btns_[kMaxRows] = {};
    core::UiLabel* name_label_ = nullptr;
    core::UiTextField* name_field_ = nullptr;
    core::UiButton* ok_btn_ = nullptr;
    core::UiButton* cancel_btn_ = nullptr;

    std::string row_names_[kMaxRows];
    bool row_is_dir_[kMaxRows] = {};
    int row_index_[kMaxRows] = {};
};

}  // namespace editor
}  // namespace cec