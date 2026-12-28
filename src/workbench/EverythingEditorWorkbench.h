#pragma once

#include <string>

#include "render/Camera.h"
#include "render/MeshAsset.h"
#include "render/ProceduralObject.h"
#include "render/Rasterizer.h"
#include "workbench/ViewportCameraController.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

struct EditorContext;

// 万物编辑器工作台：左侧选择内置自然物体类型，中间实时 3D 预览，右侧调节参数并创建为项目 .pdmesh。
class EverythingEditorWorkbench : public Workbench {
public:
    explicit EverythingEditorWorkbench(EditorContext& ctx);
    ~EverythingEditorWorkbench() override = default;

    WorkbenchKind kind() const override { return WorkbenchKind::EverythingEditor; }
    const char* id() const override { return "everything_editor"; }

    // 切换到本工作台前准备当前生成器与预览数据。
    void prepare();
    void onActivated() override;
    void onDeactivated() override;
    void layoutWorkbench(int width, int height) override;
    void handleInput();
    void renderViewport();
    // 将当前参数生成的网格写入项目 data/meshes；成功返回 true。
    bool createObject();
    // 丢弃当前参数的修改并恢复当前内置物体默认值。
    void resetCurrent();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawHeader(core::Ui& ui);
    void drawPresetPanel(core::Ui& ui);
    void drawPreviewOverlay(core::Ui& ui);
    void drawProperties(core::Ui& ui);
    void selectPreset(core::NaturalObjectType type);
    void randomizeSeed();
    void ensureMesh();
    void focusPreview();
    void markChanged();
    core::ShadeEnv previewEnv(const core::Vec3& background) const;
    void renderPreviewFrame();

    core::NaturalObjectParams params_;
    core::MeshAsset mesh_;
    bool mesh_valid_ = false;
    bool preview_dirty_ = true;
    std::string error_;
    std::string status_;
    bool status_is_error_ = false;
    std::string name_edit_;

    core::FrameBuffer preview_frame_;
    core::Rasterizer preview_rasterizer_;
    core::OrbitCamera preview_camera_;
    ViewportCameraController viewport_camera_;

    WorkbenchRect header_rect_;
    WorkbenchRect presets_rect_;
    WorkbenchRect preview_rect_;
    WorkbenchRect props_rect_;
    float presets_scroll_ = 0.0f;
    float props_scroll_ = 0.0f;
    bool random_dice_pressed_ = false;
};

}  // namespace editor
}  // namespace cec
