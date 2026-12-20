#pragma once

#include <string>
#include <vector>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EditorApp;

// 材质浏览器面板：分组列出内置只读材质与项目自定义材质。
// 左键点击任意材质项进入材质编辑器；内置材质只读，右键可复制为项目材质；项目材质可复制/删除。
class MaterialBrowserPanel : public core::UiNode {
public:
    explicit MaterialBrowserPanel(EditorApp* app);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    struct Row {
        std::string id;
        std::string label;
        bool builtin = false;
        int x = 0, y = 0, w = 0, h = 0;
    };

    void refreshRows();

    EditorApp* app_ = nullptr;
    unsigned long long seen_revision_ = 0;
    std::vector<Row> rows_;
    std::string menu_material_id_;
    int menu_x_ = 0;
    int menu_y_ = 0;
    float scroll_ = 0.0f;
};

}  // namespace editor
}  // namespace cec
