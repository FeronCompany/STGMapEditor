#pragma once

#include <string>
#include <vector>

#include "render/Camera.h"
#include "render/MeshAsset.h"
#include "render/ProceduralObject.h"
#include "render/Rasterizer.h"
#include "workbench/ViewportCameraController.h"
#include "workbench/Workbench.h"

namespace cec {
namespace core {
class UiScrollView;
}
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

    // 切换到本工作台前准备当前生成器与预览数据。
    void prepare();
    void onActivated() override;
    void onDeactivated() override;
    void layoutWorkbench(int width, int height) override;
    void handleInput() override;
    void renderViewport();
    // 点击“导出到项目”时才将当前参数生成的网格写入项目 data/meshes；成功返回 true。
    bool exportObject();
    // 快捷保存：仅把当前工作台设置写入 everything_editor.pdscript，不生成网格。
    bool saveWorkingSettings();
    // 当前参数或资产名称是否与上次读取/保存的设置不同。
    bool modified() const;
    // 丢弃当前参数的修改并恢复当前内置物体默认值。
    void resetCurrent();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    friend class EverythingEditorHeaderView;
    friend class EverythingEditorPresetView;
    friend class EverythingEditorPreviewOverlayView;
    friend class EverythingEditorPropertiesView;

    void drawHeader(core::Ui& ui);
    void drawPresetPanel(core::Ui& ui);
    void drawPresetContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);
    void drawPreviewOverlay(core::Ui& ui);
    void drawProperties(core::Ui& ui);
    void drawPropertiesContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h,
                               float scroll);
    void drawPropertiesOverlay(core::Ui& ui);
    void selectPreset(core::NaturalObjectType type);
    void randomizeSeed();
    void ensureMesh();
    void focusPreview();
    void markChanged();
    bool loadWorkingSettings();
    std::string settingsFilePath() const;
    void refreshMaterialChoices();
    int findMaterialIndex(const std::string& material_id) const;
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
    std::string saved_settings_snapshot_;

    core::FrameBuffer preview_frame_;
    core::Rasterizer preview_rasterizer_;
    core::OrbitCamera preview_camera_;
    ViewportCameraController viewport_camera_;

    WorkbenchRect header_rect_;
    WorkbenchRect presets_rect_;
    WorkbenchRect preview_rect_;
    WorkbenchRect props_rect_;
    bool random_dice_pressed_ = false;
    std::vector<std::string> material_labels_;
    std::vector<std::string> material_ids_;
    std::vector<const char*> material_ptrs_;
    unsigned long long material_choices_revision_ = 0;
    int material_indices_[2] = {0, 0};
    std::string material_synced_ids_[2];
    unsigned long long preview_mesh_version_ = 1;
    EverythingEditorHeaderView* header_view_ = nullptr;
    EverythingEditorPresetView* preset_view_ = nullptr;
    EverythingEditorPreviewOverlayView* preview_overlay_view_ = nullptr;
    EverythingEditorPropertiesView* properties_view_ = nullptr;
    core::UiScrollView* presets_scroll_view_ = nullptr;
    core::UiScrollView* props_scroll_view_ = nullptr;
    core::UiNode* props_overlay_view_ = nullptr;
    bool dice_tip_active_ = false;
    int dice_tip_x_ = 0;
    int dice_tip_y_ = 0;
};

}  // namespace editor
}  // namespace cec
