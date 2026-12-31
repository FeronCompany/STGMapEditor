#pragma once

#include <chrono>
#include <string>

#include "ui/UiNode.h"

#include "editor/EditorShellContext.h"
namespace cec {
namespace editor {


// 顶栏面板（对象化控件树）：标题/副标题、文件/窗口菜单、设置齿轮、截图/关于、帧率。
class TopBarPanel : public core::UiNode {
public:
    explicit TopBarPanel(EditorShellContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorShellContext ctx_;
    core::UiLabel* title_label_ = nullptr;
    core::UiLabel* subtitle_label_ = nullptr;
    core::UiMenu* file_menu_ = nullptr;
    core::UiMenu* edit_menu_ = nullptr;
    core::UiMenu* window_menu_ = nullptr;
    core::UiMenu* package_menu_ = nullptr;
    const char* file_menu_items_[5] = {};
    const char* import_menu_items_[3] = {};
    core::MenuSubmenu file_menu_submenus_[5] = {};
    const char* edit_menu_items_[2] = {};
    const char* window_menu_items_[5] = {};
    bool window_menu_checked_[5] = {};
    const char* package_menu_items_[3] = {};
    core::UiIconButton* gear_btn_ = nullptr;
    core::UiButton* shot_btn_ = nullptr;
    core::UiButton* about_btn_ = nullptr;
    core::UiLabel* fps_label_ = nullptr;
    bool metrics_valid_ = false;
    std::chrono::steady_clock::time_point metrics_sample_time_;
    float cached_fps_ = 0.0f;
    float cached_render_ms_ = 0.0f;
};

}  // namespace editor
}  // namespace cec
