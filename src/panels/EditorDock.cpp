#include "app/EditorApp.h"

#include <algorithm>

namespace cec {
namespace editor {

void EditorApp::drawLeftPanel() {
    ui_.panel(left_panel_.x, left_panel_.y, left_panel_.w, left_panel_.h);
    // 右边缘拖拽手柄：悬停/拖动时高亮，提示可横向调整面板宽度。
    const bool grip_hot = resizing_left_panel_ || left_panel_resize_hover_;
    const int grip_x = left_panel_.x + left_panel_.w - 4;
    const int grip_y = left_panel_.y + left_panel_.h / 2 - 28;
    ui_.fill(grip_x, grip_y, 3, 56, grip_hot ? theme::palette().accent : theme::palette().accent_soft);
    const int cx = left_panel_.x + 14;
    const int cw = left_panel_.w - 28;
    const int tab_h = 26;
    const int gap = 4;
    const int row_y = left_panel_.y + 8;

    int open_count = 0;
    for (int i = 0; i < 3; ++i) {
        if (dock_open_[i]) ++open_count;
    }
    if (open_count == 0) {
        docker_content_y_ = left_panel_.y + 16;
        ui_.text(cx, docker_content_y_, tr(Str::DockEmptyHint), theme::palette().text_dim, 12, false, cw);
        return;
    }

    // 左侧 docker 页签：物体 / 地形 / 行政区，均分整行宽度，可点击切换、点 × 关闭。
    const ToolMode tab_order[3] = {ToolMode::Object, ToolMode::Terrain, ToolMode::Region};
    const int tab_w = std::max(48, (cw - gap * (open_count - 1)) / open_count);
    int x = cx;
    for (int i = 0; i < 3; ++i) {
        const ToolMode mode = tab_order[i];
        const int index = static_cast<int>(mode);
        if (!dock_open_[index]) continue;
        bool closed = false;
        const bool clicked =
            ui_.dockTab(3100 + i, x, row_y, tab_w, tab_h, toolLabel(mode), tool_ == mode, &closed);
        if (closed) {
            closeDockPanel(mode);
        } else if (clicked) {
            tool_ = mode;
        }
        x += tab_w + gap;
    }

    bool any_open = false;
    for (int i = 0; i < 3; ++i) {
        if (dock_open_[i]) any_open = true;
    }
    if (!any_open) {
        docker_content_y_ = left_panel_.y + 16;
        ui_.text(cx, docker_content_y_, tr(Str::DockEmptyHint), theme::palette().text_dim, 12, false, cw);
        return;
    }
    normalizeDockPanels();

    docker_content_y_ = row_y + tab_h + 12;
    ui_.fill(cx, docker_content_y_ - 7, cw, 1, theme::palette().panel_border);

    int id = 100;
    switch (tool_) {
        case ToolMode::Terrain: drawTerrainSection(id); break;
        case ToolMode::Region: drawRegionSection(id); break;
        case ToolMode::Object: drawObjectSection(id); break;
    }
}

}  // namespace editor
}  // namespace cec
