#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "editor/EditorPorts.h"
#include "input/KeyBindings.h"
#include "ui/UiNode.h"
#include "editor/EditorDialogContext.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {


// 确认删除对话框（对象化控件树）。
class ConfirmDialogPanel : public core::UiModalPanel {
public:
    explicit ConfirmDialogPanel(EditorDialogContext ctx);

    // 设置本次确认请求并重置递归删除勾选。
    void open(ConfirmRequest request);
    // 清空当前请求。
    void close();
    // 处理确认框键盘输入（ESC 取消 / ENTER 确认）。
    void handleModalInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorDialogContext ctx_;
    ConfirmRequest request_;
    bool recursive_ = false;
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
    explicit ErrorDialogPanel(EditorDialogContext ctx);

    // 设置错误路径与原因。
    void open(const std::string& path, const std::string& reason);
    // 显示项目 C++ 模块 ABI 不兼容提示与重新编译指引。
    void openModuleIncompatible(const std::string& project_path);
    void handleModalInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorDialogContext ctx_;
    std::string path_;
    std::string reason_;
    bool module_incompatible_ = false;
    core::UiLabel* title_label_ = nullptr;
    core::UiLabel* path_label_ = nullptr;
    core::UiLabel* hint_label_ = nullptr;
    core::UiLabel* reason_label_ = nullptr;
    core::UiButton* ok_btn_ = nullptr;
};

// 关于对话框（对象化控件树）。
class AboutDialogPanel : public core::UiModalPanel {
public:
    explicit AboutDialogPanel(EditorDialogContext ctx);
    void handleModalInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorDialogContext ctx_;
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
    explicit SettingsDialogPanel(EditorDialogContext ctx);

    // 打开时回到第一页并重置滚动与按键捕获状态。
    void open();
    void close();
    void handleModalInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    static constexpr int kMaxActions = 20;
    static constexpr int kMaxPlayerActions = 8;

    EditorDialogContext ctx_;
    int settings_page_ = 0;
    int capture_action_ = -1;
    int capture_player_action_ = -1;
    int axis_mode_index_ = 0;
    int default_map_index_ = 0;
    core::UiScrollView* nav_scroll_view_ = nullptr;
    core::UiScrollView* shortcut_scroll_view_ = nullptr;
    core::UiLabel* title_label_ = nullptr;
    core::UiSeparator* sep_ = nullptr;
    core::UiButton* nav_btns_[5] = {};
    enum GraphicsRow { Preset, Scale, AA, Sun, Local, Exposure, Fps, EffectView, MeshShadows, Hdr, Bloom, Ao, Soft, Contact,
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
    core::UiLabel* antialias_label_ = nullptr;
    core::UiLabel* lang_label_ = nullptr;
    core::UiDropdown* lang_dropdown_ = nullptr;
    core::UiLabel* theme_label_ = nullptr;
    core::UiDropdown* theme_dropdown_ = nullptr;
    std::vector<std::string> lang_items_;
    std::vector<std::string> theme_items_;
    int lang_index_ = 0;
    int theme_index_ = 0;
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
    core::UiLabel* player_action_label_[kMaxPlayerActions] = {};
    core::UiButton* player_chord_btn_[kMaxPlayerActions] = {};
    core::UiButton* player_cancel_btn_[kMaxPlayerActions] = {};
    void applyPlayerBinding(core::PlayerAction action, const core::KeyChord& chord);
    void saveProjectSettings();
    core::UiButton* reset_btn_ = nullptr;
    core::UiButton* close_btn_ = nullptr;
};

// 项目文件对话框（对象化控件树）：保存/读取共用的目录与文件浏览器。
class ProjectDialogPanel : public core::UiModalPanel {
public:
    explicit ProjectDialogPanel(EditorDialogContext ctx);

    // 以给定模式、初始目录与默认项目名打开对话框。
    void open(ProjectDialogMode mode, const std::filesystem::path& initial_dir, const std::string& default_name);
    // 重新枚举当前目录条目。
    void refreshEntries();
    // 确认当前选择（保存到目录或加载选中项目）。
    void confirm();
    void handleModalInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    static constexpr int kMaxRows = 64;

    EditorDialogContext ctx_;
    ProjectDialogMode mode_ = ProjectDialogMode::None;
    std::filesystem::path dir_;
    std::vector<std::pair<std::string, bool>> entries_;
    int selected_ = -1;
    core::UiScrollView* list_scroll_view_ = nullptr;
    std::string name_;
    std::string path_input_;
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

// 纹理导入对话框（对象化控件树）：选择目录与图片文件，导入为 .pdtexture 后打开纹理编辑器工作台。
class TextureImportDialogPanel : public core::UiModalPanel {
public:
    explicit TextureImportDialogPanel(EditorDialogContext ctx);

    // 以初始目录打开对话框并重新枚举条目。
    void open(const std::filesystem::path& initial_dir);
    // 以替换模式打开：选择图片后覆盖已有纹理（保持原路径与名称）。
    void openForReplace(const std::string& relative_path, const std::filesystem::path& initial_dir);
    // 重新枚举当前目录下的子目录与可导入图片文件。
    void refreshEntries();
    // 导入选中的图片并打开纹理编辑器工作台。
    void confirm();
    void handleModalInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    static constexpr int kMaxRows = 64;

    void refreshPreview();
    void rememberDirectory(bool save);

    EditorDialogContext ctx_;
    std::filesystem::path dir_;
    std::vector<std::pair<std::string, bool>> entries_;
    int selected_ = -1;
    core::UiScrollView* list_scroll_view_ = nullptr;
    std::string path_input_;
    std::string error_;
    std::string selected_name_;
    std::string replace_target_;
    int import_mode_ = 0;
    std::string preview_path_;
    std::string preview_error_;
    std::vector<unsigned char> preview_bgra_;
    int preview_w_ = 0;
    int preview_h_ = 0;
    unsigned int preview_version_ = 1;
    core::UiLabel* title_label_ = nullptr;
    core::UiSeparator* sep_ = nullptr;
    core::UiButton* thispc_btn_ = nullptr;
    core::UiTextField* path_field_ = nullptr;
    core::UiButton* up_btn_ = nullptr;
    core::UiButton* refresh_btn_ = nullptr;
    core::UiButton* mode_compress_btn_ = nullptr;
    core::UiButton* mode_crop_btn_ = nullptr;
    core::UiLabel* empty_label_ = nullptr;
    core::UiLabel* error_label_ = nullptr;
    core::UiLabel* selection_label_ = nullptr;
    core::UiButton* row_btns_[kMaxRows] = {};
    core::UiButton* ok_btn_ = nullptr;
    core::UiButton* cancel_btn_ = nullptr;
    std::string row_names_[kMaxRows];
    bool row_is_dir_[kMaxRows] = {};
    int row_index_[kMaxRows] = {};
};

// 通用资产导入类型：模型（GLB / FBX）或音频（多格式）。
enum class AssetImportKind { StaticMesh = 0, Audio = 1 };

// 模型/音频导入对话框（对象化控件树）：选择目录与源文件，导入为 .pdmesh/.pdskel/.pdanim 或 .pdaudio。
class AssetImportDialogPanel : public core::UiModalPanel {
public:
    explicit AssetImportDialogPanel(EditorDialogContext ctx);

    // 以指定资产类型和初始目录打开对话框并重新枚举条目。
    void open(AssetImportKind kind, const std::filesystem::path& initial_dir);
    // 重新枚举当前目录下的子目录与可导入源文件。
    void refreshEntries();
    // 导入选中的源文件并关闭对话框。
    void confirm();
    void handleModalInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    static constexpr int kMaxRows = 64;

    bool acceptsEntry(const std::string& name) const;
    void refreshSelectionInfo();
    void rememberDirectory(bool save);

    EditorDialogContext ctx_;
    AssetImportKind kind_ = AssetImportKind::StaticMesh;
    std::filesystem::path dir_;
    std::vector<std::pair<std::string, bool>> entries_;
    int selected_ = -1;
    core::UiScrollView* list_scroll_view_ = nullptr;
    std::string path_input_;
    std::string error_;
    std::string selected_name_;
    std::string selected_info_;
    core::UiLabel* title_label_ = nullptr;
    core::UiSeparator* sep_ = nullptr;
    core::UiButton* thispc_btn_ = nullptr;
    core::UiTextField* path_field_ = nullptr;
    core::UiButton* up_btn_ = nullptr;
    core::UiButton* refresh_btn_ = nullptr;
    core::UiLabel* empty_label_ = nullptr;
    core::UiLabel* error_label_ = nullptr;
    core::UiLabel* selection_label_ = nullptr;
    core::UiButton* row_btns_[kMaxRows] = {};
    core::UiButton* ok_btn_ = nullptr;
    core::UiButton* cancel_btn_ = nullptr;
    std::string row_names_[kMaxRows];
    bool row_is_dir_[kMaxRows] = {};
    int row_index_[kMaxRows] = {};
};

}  // namespace editor
}  // namespace cec
