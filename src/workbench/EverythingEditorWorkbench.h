#pragma once

#include <string>

#include "render/Camera.h"
#include "render/MeshAsset.h"
#include "render/ProceduralObject.h"
#include "render/Rasterizer.h"
#include "workbench/EverythingEditorSession.h"
#include "workbench/ViewportCameraController.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

struct EditorContext;
class EverythingEditorHeaderView;
class EverythingEditorPresetView;
class EverythingEditorPreviewOverlayView;
class EverythingEditorPropertiesView;

// 万物编辑器工作台：左侧选择内置自然物体类型，中间实时 3D 预览，右侧调节参数并创建为项目 .pdmesh。
class EverythingEditorWorkbench : public Workbench {
public:
    explicit EverythingEditorWorkbench(EditorContext& ctx);
    ~EverythingEditorWorkbench() override = default;

    WorkbenchKind kind() const override { return WorkbenchKind::EverythingEditor; }
    const char* id() const override { return "everything_editor"; }

    std::string tabTitle() const override;
    // 切换到本工作台前准备当前生成器与预览数据。
    void prepare() override;
    void onActivated() override;
    void onDeactivated() override;
    void layoutWorkbench(int width, int height) override;
    void handleInput() override;
    bool renderViewport() override;
    // 点击“导出到项目”时才将当前参数生成的网格写入项目 data/meshes；成功返回 true。
    bool exportObject();
    // 快捷保存：仅把当前工作台设置写入 everything_editor.pdscript，不生成网格。
    bool saveWorkingSettings();
    bool handleSave() override {
        saveWorkingSettings();
        return true;
    }
    // 当前参数或资产名称是否与上次读取/保存的设置不同。
    bool modified() const override;
    // 丢弃当前参数的修改并恢复当前内置物体默认值。
    void resetCurrent();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void selectPreset(core::NaturalObjectType type);
    void focusPreview();
    bool loadWorkingSettings();
    std::string settingsFilePath() const;
    core::ShadeEnv previewEnv(const core::Vec3& background) const;
    void renderPreviewFrame();
    void returnToMain();

    EverythingEditorSession session_;
    core::FrameBuffer preview_frame_;
    core::Rasterizer preview_rasterizer_;
    core::OrbitCamera preview_camera_;
    ViewportCameraController viewport_camera_;

    WorkbenchRect header_rect_;
    WorkbenchRect presets_rect_;
    WorkbenchRect preview_rect_;
    WorkbenchRect props_rect_;
    EverythingEditorHeaderView* header_view_ = nullptr;
    EverythingEditorPresetView* preset_view_ = nullptr;
    EverythingEditorPreviewOverlayView* preview_overlay_view_ = nullptr;
    EverythingEditorPropertiesView* properties_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec
