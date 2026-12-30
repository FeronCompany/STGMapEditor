#pragma once

#include <map>
#include <string>
#include <vector>

#include "render/Material.h"
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/Rasterizer.h"
#include "workbench/MaterialEditorSession.h"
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
    const std::string& materialId() const { return session_.material_id_; }
    const std::string& displayName() const { return session_.material_.name; }
    std::string tabTitle() const override { return displayName(); }
    bool modified() const override { return session_.dirty_; }
    bool readOnly() const { return session_.read_only_; }

    void layoutWorkbench(int width, int height) override;
    void handleInput() override;
    bool renderViewport() override;
    // 在切换到本工作台前预先完成布局、编译材质管线与预览渲染资源初始化。
    void prepare() override;
    void persist() override { persistMaterialData(); }
    // 指针位于左右比例分隔条（或正在拖动）时返回 true，用于切换左右箭头光标。
    bool splitterHot() const override;

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void renderPreviewFrame();
    core::ShadeEnv previewEnv(const core::Vec3& background) const;
public:
    // 纹理改名后同步更新当前材质图中的贴图引用。
    void replaceTexturePath(const std::string& old_path, const std::string& new_path);
    // 提交材质编辑；save_file 为 true 时同时写回材质文件。
    void commitMaterial(bool save_file);
    // 删除指定节点的全部连线。
    void removeNodeLinks(int node_id);
    // 当前选中的节点；没有选中时返回空。
    core::MaterialNode* selectedNode();
    // 材质实例仅允许编辑开放参数与纹理槽，节点图与渲染状态等保持只读。
    bool canEditGraph() const { return !session_.read_only_ && !session_.is_instance_; }
    void recordInstanceOverride(const std::string& name, const core::Vec4& value);
    void recordInstanceTextureOverride(const std::string& name, const std::string& path);
    bool isInstanceTextureOverridden(const std::string& name) const;
    void resetInstanceTextureOverride(const std::string& name, int node_id);
    // 以下节点图操作供节点图视图调用。
    int nextNodeId() const;
    void addNodeOfType(const char* type, float graph_x, float graph_y);
    void fitGraphToView(int canvas_x, int canvas_y, int canvas_w, int canvas_h);
    void deleteNode(int node_id);
    void selectSingleNode(int node_id);
    void clearNodeSelection();
    bool isNodeSelected(int node_id) const;
    void pruneNodeSelection();
    // 取指定纹理引用的预览缓存，必要时重新载入。
    const MaterialEditorSession::NodeTexturePreview* prepareNodeTexturePreview(const std::string& reference);

private:
    MaterialEditorSession session_;

    core::FrameBuffer preview_frame_;
    core::Rasterizer preview_rasterizer_;
    core::OrbitCamera preview_camera_;
    ViewportCameraController viewport_camera_;
    const core::Mesh* preview_meshes_[3] = {};

    WorkbenchRect header_rect_;
    WorkbenchRect props_rect_;
    WorkbenchRect viewport_rect_;
    WorkbenchRect graph_rect_;
    WorkbenchRect splitter_rect_;
    // 节点图占整行可用宽度的比例：默认 66%，可拖动分隔条调节，限制在 50%~80%。
    float graph_ratio_ = 0.66f;

    MaterialEditorHeaderView* header_view_ = nullptr;
    MaterialEditorPropertiesView* properties_view_ = nullptr;
    MaterialEditorNodeGraphView* node_graph_view_ = nullptr;
    MaterialEditorViewportOverlayView* viewport_overlay_view_ = nullptr;
    MaterialEditorSplitterView* splitter_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec
