#pragma once

#include <map>
#include <string>
#include <vector>

#include "render/Material.h"
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/Rasterizer.h"
#include "workbench/ViewportCameraController.h"
#include "workbench/Workbench.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {

struct EditorContext;
class MaterialEditorHeaderView;
class MaterialEditorPropertiesView;
class MaterialEditorNodeGraphView;
class MaterialEditorNodeGraphCanvasView;
class MaterialEditorViewportOverlayView;
class MaterialEditorSplitterView;

// 材质编辑器工作台：左侧材质属性、右上预览视口（无限灰白网格 + 预览网格体）、
// 右下节点连线图；项目材质可编辑并落盘，内置材质只读（可复制为项目材质）。
class MaterialEditorWorkbench : public Workbench {
public:
    explicit MaterialEditorWorkbench(EditorContext& ctx);
    ~MaterialEditorWorkbench() override;

    WorkbenchKind kind() const override { return WorkbenchKind::MaterialEditor; }
    const char* id() const override { return "material_editor"; }

    // 打开指定材质 id（builtin:* 只读打开，project:* 可编辑）。
    int openForMaterial(const std::string& material_id);
    void resetMaterial();
    // 将当前编辑内容写回项目材质文件（只读材质忽略）。
    void persistMaterialData();
    void onActivated() override;
    void onDeactivated() override;
    const std::string& materialId() const { return material_id_; }
    const std::string& displayName() const { return material_.name; }
    bool modified() const { return dirty_; }
    bool readOnly() const { return read_only_; }

    void layoutWorkbench(int width, int height) override;
    void handleInput() override;
    void renderViewport();
    // 在切换到本工作台前预先完成布局、编译材质管线与预览渲染资源初始化。
    void prepare();
    // 指针位于左右比例分隔条（或正在拖动）时返回 true，用于切换左右箭头光标。
    bool splitterHot() const;

protected:
    void drawSelf(core::Ui& ui) override;

private:
    friend class MaterialEditorHeaderView;
    friend class MaterialEditorPropertiesView;
    friend class MaterialEditorNodeGraphView;
    friend class MaterialEditorNodeGraphCanvasView;
    friend class MaterialEditorViewportOverlayView;
    friend class MaterialEditorSplitterView;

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

    void drawHeader(core::Ui& ui);
    void drawProperties(core::Ui& ui);
    void drawPropertiesContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h,
                               float scroll);
    void drawNodeGraph(core::Ui& ui);
    void handleNodeGraphInput(core::Ui& ui);
    void drawNodeGraphCanvas(core::Ui& ui);
    void collectNodeGraphLayout(NodeGraphLayout* out);
    void drawViewportOverlay(core::Ui& ui);
    void drawSplitter(core::Ui& ui);
    void commitMaterial(bool save_file);
    void renderPreviewFrame();
    core::ShadeEnv previewEnv(const core::Vec3& background) const;
    int nextNodeId() const;
    void addNodeOfType(const char* type, float graph_x, float graph_y);
    void fitGraphToView(int canvas_x, int canvas_y, int canvas_w, int canvas_h);
    void deleteNode(int node_id);
    void removeNodeLinks(int node_id);
    core::MaterialNode* selectedNode();
    void selectSingleNode(int node_id);
    void clearNodeSelection();
    bool isNodeSelected(int node_id) const;
    void pruneNodeSelection();
    // 材质实例仅允许编辑开放参数与纹理槽，节点图与渲染状态等保持只读。
    bool canEditGraph() const { return !read_only_ && !is_instance_; }
    void recordInstanceOverride(const std::string& name, const core::Vec4& value);
    void recordInstanceTextureOverride(const std::string& name, const std::string& path);
    bool isInstanceTextureOverridden(const std::string& name) const;
    void resetInstanceTextureOverride(const std::string& name, int node_id);

public:
    // 纹理改名后同步更新当前材质图中的贴图引用。
    void replaceTexturePath(const std::string& old_path, const std::string& new_path);

private:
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

    void refreshTextureChoices();
    const NodeTexturePreview* prepareNodeTexturePreview(const std::string& reference);

    std::string material_id_;
    core::MaterialAsset material_;
    bool read_only_ = false;
    bool is_instance_ = false;
    bool dirty_ = false;
    std::string compile_error_;
    std::string status_text_;

    core::FrameBuffer preview_frame_;
    core::Rasterizer preview_rasterizer_;
    core::OrbitCamera preview_camera_;
    ViewportCameraController viewport_camera_;
    const core::Mesh* preview_meshes_[3] = {};
    int preview_shape_ = 0;

    WorkbenchRect header_rect_;
    WorkbenchRect props_rect_;
    WorkbenchRect viewport_rect_;
    WorkbenchRect graph_rect_;
    WorkbenchRect splitter_rect_;
    WorkbenchRect shape_rects_[3];
    // 节点图占整行可用宽度的比例：默认 66%，可拖动分隔条调节，限制在 50%~80%。
    float graph_ratio_ = 0.66f;
    bool resizing_splitter_ = false;

    int selected_node_ = -1;
    std::vector<int> selected_nodes_;
    std::vector<SpacingGuideLine> spacing_guides_;
    int drag_node_ = -1;
    bool drag_group_ = false;
    float drag_last_x_ = 0.0f;
    float drag_last_y_ = 0.0f;
    // 框选状态（屏幕坐标）。
    bool box_selecting_ = false;
    bool box_select_moved_ = false;
    int box_select_x0_ = 0;
    int box_select_y0_ = 0;
    int box_select_x1_ = 0;
    int box_select_y1_ = 0;
    std::vector<int> box_select_base_;
    float props_content_height_ = 0.0f;
    bool linking_ = false;
    int link_from_node_ = 0;
    int link_from_pin_ = 0;
    bool link_from_output_ = true;
    bool link_press_active_ = false;
    bool link_dragging_ = false;
    float link_press_x_ = 0.0f;
    float link_press_y_ = 0.0f;
    // 拖动未连接接口到空白处松手后弹出的“选择新节点类型”菜单。
    bool link_menu_open_ = false;
    int link_menu_x_ = 0;
    int link_menu_y_ = 0;
    float link_create_x_ = 0.0f;
    float link_create_y_ = 0.0f;
    // 双击节点后的内联数值/颜色编辑状态。
    int inline_edit_node_ = -1;
    int inline_color_node_ = -1;
    core::Vec3 inline_color_ = core::Vec3(0.8f, 0.8f, 0.8f);
    // 连线中继点拖动状态。
    int drag_reroute_link_ = -1;
    int drag_reroute_point_ = -1;
    float drag_reroute_last_x_ = 0.0f;
    float drag_reroute_last_y_ = 0.0f;
    bool show_add_menu_ = false;
    // 节点图右键菜单与右键拖动平移判定状态。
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
    // 单击 RGB 节点直接打开调色盘的节点 id 与节点拖动判定。
    int color_palette_node_ = -1;
    bool drag_node_moved_ = false;
    // 拖动节点时的对齐辅助线（图空间坐标）。
    bool drag_guide_v_ = false;
    bool drag_guide_h_ = false;
    float drag_guide_x_ = 0.0f;
    float drag_guide_y_ = 0.0f;
    float pan_x_ = 0.0f;
    float pan_y_ = 0.0f;
    float zoom_ = 1.0f;
    bool fit_graph_pending_ = true;
    std::string name_edit_;
    // 纹理节点仅可选择导入后的 .pdtexture：下拉候选项缓存（地址需在下拉浮层打开期间保持稳定）。
    std::vector<std::string> texture_choice_items_;
    std::vector<std::string> texture_choice_values_;
    std::vector<const char*> texture_choice_ptrs_;
    bool texture_choices_dirty_ = true;
    int texture_dropdown_selected_ = 0;
    int texture_dropdown_last_index_ = 0;
    int texture_dropdown_node_ = -1;
    std::string texture_dropdown_value_;
    // 材质实例纹理槽下拉状态（按纹理槽顺序索引，最多 8 个槽位）。
    int texture_slot_selected_[core::kMaxMaterialTextures] = {};
    int texture_slot_last_[core::kMaxMaterialTextures] = {};
    std::string texture_slot_value_[core::kMaxMaterialTextures];
    std::map<std::string, NodeTexturePreview> node_texture_previews_;
    int next_node_preview_image_id_ = 200000;
    MaterialEditorHeaderView* header_view_ = nullptr;
    MaterialEditorPropertiesView* properties_view_ = nullptr;
    MaterialEditorNodeGraphView* node_graph_view_ = nullptr;
    MaterialEditorViewportOverlayView* viewport_overlay_view_ = nullptr;
    MaterialEditorSplitterView* splitter_view_ = nullptr;
    core::UiScrollView* props_scroll_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec
