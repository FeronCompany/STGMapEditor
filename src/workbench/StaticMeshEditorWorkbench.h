#pragma once

#include <string>
#include <vector>

#include "render/Camera.h"
#include "render/MeshAsset.h"
#include "render/MeshLod.h"
#include "render/Rasterizer.h"
#include "workbench/StaticMeshEditorSession.h"
#include "workbench/ViewportCameraController.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

struct EditorContext;
class StaticMeshEditorHeaderView;
class StaticMeshEditorPreviewOverlayView;
class StaticMeshEditorPropertiesView;

// 静态网格体编辑器工作台：预览项目 .pdmesh，并编辑资产级默认碰撞体与各材质槽默认材质。
class StaticMeshEditorWorkbench : public Workbench {
public:
    explicit StaticMeshEditorWorkbench(EditorContext& ctx);
    ~StaticMeshEditorWorkbench() override = default;

    WorkbenchKind kind() const override { return WorkbenchKind::StaticMeshEditor; }
    const char* id() const override { return "static_mesh_editor"; }

    // 读取指定项目网格体作为当前编辑对象；失败返回非零。
    int openForMesh(const std::string& relative_path);
    void prepare() override;
    void onActivated() override;
    void onDeactivated() override;
    void layoutWorkbench(int width, int height) override;
    void handleInput() override;
    bool renderViewport() override;
    // 将默认碰撞体与默认材质写回 .pdmesh 并刷新引用组件；成功返回 true。
    bool saveMesh();
    bool handleSave() override {
        saveMesh();
        return true;
    }
    bool handleUndo() override { return true; }
    bool modified() const override { return session_.dirty; }
    const std::string& meshPath() const { return session_.relative_path; }
    const std::string& displayName() const { return session_.display_name; }
    std::string tabTitle() const override { return session_.display_name; }

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void focusPreview();
    void returnToMain();
    void renderPreviewFrame();
    core::ShadeEnv previewEnv(const core::Vec3& background) const;

    StaticMeshEditorSession session_;
    core::FrameBuffer preview_frame_;
    core::Rasterizer preview_rasterizer_;
    core::OrbitCamera preview_camera_;
    ViewportCameraController viewport_camera_;

    WorkbenchRect header_rect_;
    WorkbenchRect preview_rect_;
    WorkbenchRect props_rect_;

    StaticMeshEditorHeaderView* header_view_ = nullptr;
    StaticMeshEditorPreviewOverlayView* preview_overlay_view_ = nullptr;
    StaticMeshEditorPropertiesView* properties_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec
