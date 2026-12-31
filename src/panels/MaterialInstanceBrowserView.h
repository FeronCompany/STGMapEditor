#pragma once

#include <functional>
#include <string>
#include <vector>

#include "editor/AssetThumbnailService.h"
#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {


// 材质实例浏览器视图：显示项目材质实例，处理缩略图、滚动、打开编辑器和删除。
class MaterialInstanceBrowserView : public core::UiClipNode {
public:
    MaterialInstanceBrowserView(EditorViewContext ctx);

    // 关闭可能展开的右键菜单。
    void clearMenu() { menu_material_id_.clear(); }

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    struct Row {
        std::string id;
        std::string label;
        std::string tag;
    };

    void refreshRows();
    void drawList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll);
    void drawMenu(core::Ui& ui);
    void requestDelete(const std::string& material_id);

    EditorViewContext ctx_;
    std::vector<Row> rows_;
    unsigned long long seen_revision_ = 0;
    AssetThumbnailService thumbnails_;
    core::UiScrollView* scroll_view_ = nullptr;
    std::string menu_material_id_;
    int menu_x_ = 0;
    int menu_y_ = 0;
    int row_pressed_id_ = 0;
};

}  // namespace editor
}  // namespace cec
