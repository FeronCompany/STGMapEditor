#pragma once

#include <string>
#include <vector>

#include "render/Camera.h"
#include "render/MeshAsset.h"
#include "render/MeshLod.h"
#include "render/Rasterizer.h"
#include "physics/ColliderShape.h"
#include "workbench/ViewportCameraController.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

struct EditorContext;

// 静态网格体编辑器工作台：预览项目 .pdmesh，并编辑资产级默认碰撞体与各材质槽默认材质。
class StaticMeshEditorWorkbench : public Workbench {
public:
    explicit StaticMeshEditorWorkbench(EditorContext& ctx);
    ~StaticMeshEditorWorkbench() override = default;

    WorkbenchKind kind() const override { return WorkbenchKind::StaticMeshEditor; }
    const char* id() const override { return "static_mesh_editor"; }

    // 读取指定项目网格体作为当前编辑对象；失败返回非零。
    int openForMesh(const std::string& relative_path);
    void prepare();
    void onActivated() override;
    void onDeactivated() override;
    void layoutWorkbench(int width, int height) override;
    void handleInput();
    void renderViewport();
    // 将默认碰撞体与默认材质写回 .pdmesh 并刷新引用组件；成功返回 true。
    bool saveMesh();
    bool modified() const { return dirty_; }
    const std::string& meshPath() const { return relative_path_; }
    const std::string& displayName() const { return display_name_; }

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawHeader(core::Ui& ui);
    void drawProperties(core::Ui& ui);
    void drawPreviewOverlay(core::Ui& ui);
    void renderPreviewFrame();
    void refreshMaterialChoices();
    int findMaterialIndex(const std::string& material_id) const;
    void focusPreview();
    void rebuildColliderPreview();
    void regenerateLods();
    const core::Mesh* previewMesh() const;
    const std::vector<core::SubMesh>* previewParts() const;
    core::ShadeEnv previewEnv(const core::Vec3& background) const;

    std::string relative_path_;
    std::string display_name_;
    core::MeshAsset mesh_;
    bool loaded_ = false;
    bool dirty_ = false;
    std::string error_;
    std::string status_;
    bool status_is_error_ = false;
    int lod_preview_ = 0;
    int lod_count_setting_ = 4;
    bool auto_regenerate_lods_ = true;
    std::string lod_message_;

    core::FrameBuffer preview_frame_;
    core::Rasterizer preview_rasterizer_;
    core::OrbitCamera preview_camera_;
    ViewportCameraController viewport_camera_;
    unsigned long long preview_mesh_version_ = 1;
    core::ColliderShape collider_preview_shape_;
    std::vector<core::Vec3> collider_preview_segments_;
    bool collider_preview_valid_ = false;

    WorkbenchRect header_rect_;
    WorkbenchRect preview_rect_;
    WorkbenchRect props_rect_;
    float props_scroll_ = 0.0f;

    std::vector<std::string> material_labels_;
    std::vector<std::string> material_ids_;
    std::vector<const char*> material_ptrs_;
    unsigned long long material_choices_revision_ = 0;
    std::vector<int> material_indices_;
    std::vector<std::string> material_synced_ids_;
};

}  // namespace editor
}  // namespace cec
