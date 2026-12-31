#pragma once

#include <chrono>
#include <memory>
#include <vector>

#include "editor/EditorContext.h"

namespace cec {
namespace editor {

class DialogRouter;
class DockState;
class SelectionState;
class ToolState;
class EditorDiagnostics;
class EditorDocument;
class EditorHistory;
class EditorInputRouter;
class EditorPreferences;
class EditorSession;
class EditorStatus;
class EditorViewState;
class InteractionController;
class MaterialService;
class TextureService;
class MeshService;
class AudioService;
class PlacementController;
class ProjectWorkflow;
class ScenePicker;
class SunSkyController;
class ViewportGizmoOverlay;
class ViewportOverlayRenderer;
class WorkbenchHost;

// 编辑器壳层与组合根：负责装配服务/UI 树、主循环、渲染上屏与事件转发。
class EditorApp {
public:
    EditorApp();
    ~EditorApp();
    int init(const AppOptions& options);
    int destroy();
    int run();

private:
    void layout();
    void buildUiTree();
    void drawUi();
    void updateUi();
    void handleInput();

    void bindServices();
    void applyLoadedPreferences();
    void showLoadingScreen(const std::string& message, float progress);
    int initWindowAndUi();
    int initWorldAndProject();
    void prewarmMaterialShaders();
    void initCameraState();
    void initToolAndDockState();
    void initLayoutAndStartupModes();

    void throttleToFrameLimit();
    bool stepFrame(bool screenshot_mode, bool bench_mode);
    void updateWorldAndSession(float frame_dt);
    void updateWindowState();
    void layoutViewportFrame();
    void updateCursor();
    void renderActiveViewport();
    void drawFrame(bool bench_mode);
    void presentFrame(bool rendered_direct, bool bench_mode);
    void updateFrameStats();
    bool reportBenchIfDone();

    AppOptions options_;
    core::Win32Window window_;
    core::FrameBuffer frame_;
    core::Rasterizer rasterizer_;
    core::Ui ui_;
    core::UiRenderer ui_renderer_;
    core::InputState input_;
    int frames_drawn_ = 0;
    bool interactive_mode_ = false;
    bool window_created_ = false;
    bool ui_created_ = false;
    bool world_initialized_ = false;
    EditorLayout layout_;
    FrameStats stats_;

    std::unique_ptr<EditorDocument> document_;
    std::unique_ptr<ProjectWorkflow> project_workflow_;
    std::unique_ptr<MaterialService> materials_;
    std::unique_ptr<TextureService> textures_;
    std::unique_ptr<MeshService> meshes_;
    std::unique_ptr<AudioService> audios_;
    std::unique_ptr<EditorHistory> history_;
    std::unique_ptr<EditorPreferences> preferences_;
    std::unique_ptr<EditorStatus> status_;
    std::unique_ptr<SelectionState> selection_;
    std::unique_ptr<ToolState> tool_;
    std::unique_ptr<PlacementController> placement_;
    std::unique_ptr<EditorViewState> view_;
    std::unique_ptr<SunSkyController> sun_sky_;
    std::unique_ptr<InteractionController> interaction_;
    std::unique_ptr<DockState> dock_;
    std::unique_ptr<EditorSession> session_;
    std::unique_ptr<ScenePicker> picker_;
    std::unique_ptr<ViewportGizmoOverlay> gizmo_;
    std::unique_ptr<ViewportOverlayRenderer> overlay_;
    std::unique_ptr<EditorDiagnostics> diagnostics_;
    std::unique_ptr<WorkbenchHost> workbench_host_;
    std::unique_ptr<DialogRouter> dialog_router_;

    std::unique_ptr<EditorContext> context_;
    std::unique_ptr<EditorInputRouter> input_router_;

    std::unique_ptr<core::UiNode> ui_background_;
    std::unique_ptr<core::UiNode> ui_popups_;
    std::unique_ptr<core::UiNode> ui_modal_;

    std::chrono::steady_clock::time_point next_frame_;
    std::chrono::steady_clock::time_point frame_start_;
    int previous_limit_ = -1;
    std::chrono::steady_clock::time_point bench_start_;
    std::vector<float> bench_samples_;
    std::vector<float> bench_ms_render_;
    std::vector<float> bench_ms_ui_;
    std::vector<float> bench_ms_ui_input_;
    std::vector<float> bench_ms_present_;
};

}  // namespace editor
}  // namespace cec
