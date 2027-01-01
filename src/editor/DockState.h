#pragma once

#include "editor/ToolState.h"

namespace cec {
namespace editor {

// 停靠布局与面板折叠状态。
class DockState {
public:
    bool dock_open_[5] = {true, true, true, true, true};
    int active_dock_panel_ = 2;
    int left_panel_width_ = 272;
    bool resizing_left_panel_ = false;
    bool left_panel_resize_hover_ = false;
    bool right_panel_collapsed_ = false;

    void bind(ToolState* tool_state) { tool_state_ = tool_state; }

    void openDockPanel(ToolMode mode) {
        const int index = static_cast<int>(mode);
        if (index < 0 || index >= 3) return;
        dock_open_[index] = true;
        if (tool_state_) tool_state_->tool_ = mode;
        active_dock_panel_ = index;
    }
    void openParamPanel() {
        // 参数面板已移到右侧栏：请求打开参数面板时展开右侧栏即可。
        right_panel_collapsed_ = false;
    }
    void openObjectBrowser() {
        dock_open_[3] = true;
        active_dock_panel_ = 3;
    }
    void openMaterialBrowser() {
        dock_open_[4] = true;
        active_dock_panel_ = 4;
    }
    void closeDockPanel(ToolMode mode) { closeDockPanelAt(static_cast<int>(mode)); }
    void closeDockPanelAt(int index) {
        ToolMode tool = tool_state_ ? tool_state_->tool_ : ToolMode::Object;
        if (index < 0 || index >= 5 || !dock_open_[index]) return;
        dock_open_[index] = false;
        if (active_dock_panel_ != index) return;
        if (dock_open_[static_cast<int>(tool)]) {
            active_dock_panel_ = static_cast<int>(tool);
            return;
        }
        for (int i = 0; i < 5; ++i) {
            if (!dock_open_[i]) continue;
            active_dock_panel_ = i;
            if (i < 3 && tool_state_) tool_state_->tool_ = static_cast<ToolMode>(i);
            return;
        }
        active_dock_panel_ = static_cast<int>(tool);
    }
    void normalizeDockPanels() {
        ToolMode tool = tool_state_ ? tool_state_->tool_ : ToolMode::Object;
        if (active_dock_panel_ >= 0 && active_dock_panel_ < 5 && dock_open_[active_dock_panel_]) return;
        if (dock_open_[static_cast<int>(tool)]) {
            active_dock_panel_ = static_cast<int>(tool);
            return;
        }
        for (int i = 0; i < 5; ++i) {
            if (!dock_open_[i]) continue;
            active_dock_panel_ = i;
            if (i < 3 && tool_state_) tool_state_->tool_ = static_cast<ToolMode>(i);
            return;
        }
        active_dock_panel_ = static_cast<int>(tool);
    }

private:
    ToolState* tool_state_ = nullptr;
};

}  // namespace editor
}  // namespace cec
