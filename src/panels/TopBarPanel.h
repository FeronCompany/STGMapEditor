#pragma once

#include <string>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;

// 顶栏面板（对象化控件树）：标题/副标题、文件/窗口菜单、语言/主题下拉、设置齿轮、截图/关于、帧率。
class TopBarPanel : public core::UiNode {
public:
    explicit TopBarPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorApp* app_ = nullptr;
    core::UiLabel* title_label_ = nullptr;
    core::UiLabel* subtitle_label_ = nullptr;
    core::UiMenu* file_menu_ = nullptr;
    core::UiMenu* edit_menu_ = nullptr;
    core::UiMenu* window_menu_ = nullptr;
    core::UiMenu* package_menu_ = nullptr;
    core::UiDropdown* lang_dropdown_ = nullptr;
    core::UiDropdown* theme_dropdown_ = nullptr;
    core::UiIconButton* gear_btn_ = nullptr;
    core::UiButton* shot_btn_ = nullptr;
    core::UiButton* about_btn_ = nullptr;
    core::UiLabel* fps_label_ = nullptr;
};

}  // namespace editor
}  // namespace cec