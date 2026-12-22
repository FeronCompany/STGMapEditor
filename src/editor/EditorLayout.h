#pragma once

#include "editor/EditorTypes.h"

namespace cec {
namespace editor {

// 编辑器主窗口区域矩形，由壳层布局计算写入，面板只读。
struct EditorLayout {
    EditorRect top_bar_;
    EditorRect workbench_tabs_;
    EditorRect left_panel_;
    EditorRect right_panel_;
    EditorRect bottom_bar_;
    EditorRect canvas_;
    EditorRect camera_speed_rect_;
    EditorRect viewport_menu_rect_;
};

}  // namespace editor
}  // namespace cec
