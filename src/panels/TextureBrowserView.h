#pragma once

#include <memory>
#include <string>
#include <vector>

#include "editor/AssetThumbnailService.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 纹理浏览器视图：显示纹理列表，处理缩略图、滚动、打开与删除。
class TextureBrowserView : public core::UiNode {
public:
    explicit TextureBrowserView(EditorContext& ctx);
    // 关闭可能展开的右键菜单。
    void clearMenu() { menu_key_.clear(); }

protected:
    void drawSelf(core::Ui& ui) override;

private:
    struct TextureRow {
        std::string relative_path;
        std::string label;
        std::string tag;
    };

    void refreshRows();
    bool drawRow(core::Ui& ui, int id, int x, int y, int w, int h, const std::string& label,
                 const std::string& tag, bool active, const AssetThumbnailService::Cache* thumbnail);
    void drawDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom);
    void requestDelete(const std::string& relative_path);

    EditorContext& ctx_;
    std::vector<TextureRow> rows_;
    unsigned long long seen_revision_ = 0;
    std::string seen_root_;
    float scroll_ = 0.0f;
    int row_pressed_id_ = 0;
    std::string menu_key_;
    int menu_x_ = 0;
    int menu_y_ = 0;
    std::unique_ptr<AssetThumbnailService> thumbnails_;
};

}  // namespace editor
}  // namespace cec
