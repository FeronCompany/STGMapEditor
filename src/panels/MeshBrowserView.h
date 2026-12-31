#pragma once

#include <string>
#include <vector>

#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {


// 网格体浏览器视图：显示项目网格体与内置图元，处理折叠、独立滚动、应用、编辑和删除。
class MeshBrowserView : public core::UiClipNode {
public:
    MeshBrowserView(EditorViewContext ctx);

    // 关闭可能展开的右键菜单。
    void clearMenu() { menu_asset_key_.clear(); }

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    struct MeshRow {
        std::string relative_path;
        std::string label;
        std::string tag;
        bool builtin = false;
        int primitive = 0;
    };

    void refreshRows();
    void drawSectionList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll, bool project_section);
    void drawMeshMenu(core::Ui& ui, int cx, int top, int cw, int bottom);
    void requestDeleteMesh(const std::string& relative_path);

    EditorViewContext ctx_;
    std::vector<MeshRow> project_rows_;
    std::vector<MeshRow> builtin_rows_;
    unsigned long long seen_revision_ = 0;
    std::string seen_root_;
    bool project_expanded_ = true;
    bool builtin_expanded_ = true;
    core::UiScrollView* project_scroll_view_ = nullptr;
    core::UiScrollView* builtin_scroll_view_ = nullptr;
    std::string menu_asset_key_;
    int menu_x_ = 0;
    int menu_y_ = 0;
    int row_pressed_id_ = 0;
};

}  // namespace editor
}  // namespace cec
