#pragma once

#include <string>
#include <vector>

#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 材质浏览器面板：分“材质”和“自定义材质节点”两个标签页。
// 材质页签：内置只读材质与项目材质；左键点击进入材质编辑器，右键可复制/删除。
// 自定义材质节点页签：查看已注册的自定义节点类，并可通过脚本方式新建衍生节点类。
class MaterialBrowserPanel : public core::UiNode {
public:
    explicit MaterialBrowserPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    struct Row {
        std::string id;
        std::string label;
        std::string tag;
        bool builtin = false;
        int x = 0, y = 0, w = 0, h = 0;
    };

    void refreshRows();
    bool drawTaggedRow(core::Ui& ui, int id, int x, int y, int w, int h, const std::string& label,
                       const std::string& tag, bool custom, bool active);
    void drawMaterialsTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawCustomNodesTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void buildNodeBaseOptions();
    bool createCustomNodeScript();

    EditorContext& ctx_;
    unsigned long long seen_revision_ = 0;
    std::vector<Row> rows_;
    std::string menu_material_id_;
    int menu_x_ = 0;
    int menu_y_ = 0;
    int menu_rect_x_ = 0;
    int menu_rect_y_ = 0;
    int menu_rect_w_ = 0;
    int menu_rect_h_ = 0;
    float scroll_ = 0.0f;
    int row_pressed_id_ = 0;

    int active_tab_ = 0;  // 0 = 材质，1 = 自定义材质节点
    // 新建脚本衍生材质节点表单。
    bool node_form_open_ = false;
    std::string node_name_edit_;
    std::string node_display_edit_;
    int node_base_index_ = 0;
    std::vector<std::string> node_base_keys_;
    std::vector<std::string> node_base_labels_;
    std::vector<const char*> node_base_ptrs_;
    std::string selected_node_type_;
    std::string node_status_;
    float node_scroll_ = 0.0f;
};

}  // namespace editor
}  // namespace cec
