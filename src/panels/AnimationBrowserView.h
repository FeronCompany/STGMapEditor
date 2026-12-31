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


// 骨骼动作浏览器视图：列出动画资产，处理绑定、滚动、右键删除与确认。
class AnimationBrowserView : public core::UiClipNode {
public:
    AnimationBrowserView(EditorViewContext ctx);

    // 关闭可能展开的右键菜单。
    void clearMenu() { menu_asset_key_.clear(); }

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    struct AnimationRow {
        std::string relative_path;
        std::string label;
        std::string tag;
    };

    void refreshRows();
    void drawList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll);
    void drawDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom);
    void requestDelete(const std::string& relative_path);

    EditorViewContext ctx_;
    std::vector<AnimationRow> rows_;
    unsigned long long seen_revision_ = 0;
    std::string seen_root_;
    core::UiScrollView* scroll_view_ = nullptr;
    std::string menu_asset_key_;
    int menu_x_ = 0;
    int menu_y_ = 0;
    int row_pressed_id_ = 0;
};

}  // namespace editor
}  // namespace cec
