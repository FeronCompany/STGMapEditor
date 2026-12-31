#pragma once

#include <memory>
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


// 纹理浏览器视图：显示纹理列表，处理缩略图、滚动、打开与删除。
class TextureBrowserView : public core::UiClipNode {
public:
    TextureBrowserView(EditorViewContext ctx);
    // 关闭可能展开的右键菜单。
    void clearMenu() { menu_key_.clear(); }

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    struct TextureRow {
        std::string relative_path;
        std::string label;
        std::string tag;
    };

    void refreshRows();
    void drawList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll);
    void drawDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom);
    void requestDelete(const std::string& relative_path);

    EditorViewContext ctx_;
    std::vector<TextureRow> rows_;
    unsigned long long seen_revision_ = 0;
    std::string seen_root_;
    core::UiScrollView* scroll_view_ = nullptr;
    int row_pressed_id_ = 0;
    std::string menu_key_;
    int menu_x_ = 0;
    int menu_y_ = 0;
    std::unique_ptr<AssetThumbnailService> thumbnails_;
};

}  // namespace editor
}  // namespace cec
