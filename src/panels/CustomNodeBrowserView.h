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


// 自定义材质节点浏览器视图：负责新建表单、节点列表、详情面板、右键删除与确认。
class CustomNodeBrowserView : public core::UiClipNode {
public:
    CustomNodeBrowserView(EditorViewContext ctx);

    // 关闭可能展开的右键菜单。
    void clearMenu() { menu_asset_key_.clear(); }

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    void buildBaseOptions();
    bool createScript();
    void drawList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll);
    void drawDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom);
    void requestDelete(const std::string& type_key);

    EditorViewContext ctx_;
    bool form_open_ = false;
    std::string name_edit_;
    std::string display_edit_;
    int base_index_ = 0;
    std::vector<std::string> base_keys_;
    std::vector<std::string> base_labels_;
    std::vector<const char*> base_ptrs_;
    std::string selected_type_;
    std::string status_;
    core::UiScrollView* scroll_view_ = nullptr;
    std::string menu_asset_key_;
    int menu_x_ = 0;
    int menu_y_ = 0;
    int row_pressed_id_ = 0;
};

}  // namespace editor
}  // namespace cec
