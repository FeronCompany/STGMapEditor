#pragma once

#include <string>
#include <vector>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 顶栏面板（对象化控件树）：标题/副标题、文件/窗口菜单、语言/主题下拉、设置齿轮、截图/关于、帧率。
class TopBarPanel : public core::UiNode {
public:
    explicit TopBarPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorContext& ctx_;
    core::UiLabel* title_label_ = nullptr;
    core::UiLabel* subtitle_label_ = nullptr;
    core::UiMenu* file_menu_ = nullptr;
    core::UiMenu* edit_menu_ = nullptr;
    core::UiMenu* window_menu_ = nullptr;
    core::UiMenu* package_menu_ = nullptr;
    const char* file_menu_items_[4] = {};
    const char* edit_menu_items_[2] = {};
    const char* window_menu_items_[5] = {};
    bool window_menu_checked_[5] = {};
    const char* package_menu_items_[2] = {};
    std::vector<const char*> lang_items_;
    std::vector<const char*> theme_items_;
    int lang_index_ = 0;
    int theme_index_ = 0;
    core::UiDropdown* lang_dropdown_ = nullptr;
    core::UiDropdown* theme_dropdown_ = nullptr;
    core::UiIconButton* gear_btn_ = nullptr;
    core::UiButton* shot_btn_ = nullptr;
    core::UiButton* about_btn_ = nullptr;
    core::UiLabel* fps_label_ = nullptr;
};

}  // namespace editor
}  // namespace cec