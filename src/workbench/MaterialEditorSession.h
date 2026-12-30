#pragma once

#include <map>
#include <string>
#include <vector>

#include "render/Material.h"

namespace cec {
namespace editor {

// 材质编辑器会话：工作台与子视图共享的材质文档和编辑状态。
struct MaterialEditorSession {
    struct PinHit {
        int node_id = 0;
        int pin = 0;
        bool output = false;
        int x = 0;
        int y = 0;
    };
    struct NodeBox {
        int id = 0;
        int x = 0, y = 0, w = 0, h = 0;
    };
    struct RerouteHit {
        int link_index = -1;
        int point_index = -1;
        int x = 0, y = 0;
    };
    struct SpacingGuideLine {
        bool horizontal = true;
        float x1 = 0.0f, y1 = 0.0f;
        float x2 = 0.0f, y2 = 0.0f;
        float gap = 0.0f;
    };
    struct NodeGraphLayout {
        std::vector<PinHit> pins;
        std::vector<NodeBox> boxes;
        std::vector<RerouteHit> reroutes;
    };
    struct NodeTexturePreview {
        int image_id = 0;
        unsigned int version = 0;
        int width = 0;
        int height = 0;
        unsigned long long revision = 0;
        std::string root;
        std::string abs;
        int layer = 0;
        std::vector<unsigned char> bgra;
    };

    std::string material_id_;
    core::MaterialAsset material_;
    bool read_only_ = false;
    bool is_instance_ = false;
    bool dirty_ = false;
    std::string compile_error_;
    std::string status_text_;
    int preview_shape_ = 0;
    bool resizing_splitter_ = false;
    int selected_node_ = -1;
    std::vector<int> selected_nodes_;
    std::vector<SpacingGuideLine> spacing_guides_;
    int drag_node_ = -1;
    bool drag_group_ = false;
    float drag_last_x_ = 0.0f;
    float drag_last_y_ = 0.0f;
    bool box_selecting_ = false;
    bool box_select_moved_ = false;
    int box_select_x0_ = 0;
    int box_select_y0_ = 0;
    int box_select_x1_ = 0;
    int box_select_y1_ = 0;
    std::vector<int> box_select_base_;
    bool linking_ = false;
    int link_from_node_ = 0;
    int link_from_pin_ = 0;
    bool link_from_output_ = true;
    bool link_press_active_ = false;
    bool link_dragging_ = false;
    float link_press_x_ = 0.0f;
    float link_press_y_ = 0.0f;
    bool link_menu_open_ = false;
    int link_menu_x_ = 0;
    int link_menu_y_ = 0;
    float link_create_x_ = 0.0f;
    float link_create_y_ = 0.0f;
    int inline_edit_node_ = -1;
    int inline_color_node_ = -1;
    core::Vec3 inline_color_ = core::Vec3(0.8f, 0.8f, 0.8f);
    int drag_reroute_link_ = -1;
    int drag_reroute_point_ = -1;
    float drag_reroute_last_x_ = 0.0f;
    float drag_reroute_last_y_ = 0.0f;
    bool show_add_menu_ = false;
    bool context_menu_open_ = false;
    bool context_submenu_open_ = false;
    int context_menu_x_ = 0;
    int context_menu_y_ = 0;
    int context_menu_node_ = -1;
    std::string context_search_;
    float context_create_x_ = 0.0f;
    float context_create_y_ = 0.0f;
    bool right_pan_candidate_ = false;
    bool right_pan_dragging_ = false;
    bool right_menu_pending_ = false;
    int right_press_x_ = 0;
    int right_press_y_ = 0;
    int color_palette_node_ = -1;
    bool drag_node_moved_ = false;
    bool drag_guide_v_ = false;
    bool drag_guide_h_ = false;
    float drag_guide_x_ = 0.0f;
    float drag_guide_y_ = 0.0f;
    float pan_x_ = 0.0f;
    float pan_y_ = 0.0f;
    float zoom_ = 1.0f;
    bool fit_graph_pending_ = true;
    std::map<std::string, NodeTexturePreview> node_texture_previews_;
    int next_node_preview_image_id_ = 200000;
};

}  // namespace editor
}  // namespace cec
