#pragma once

#include <memory>
#include <vector>

#include "editor/EditorContext.h"
#include "editor/EditorInputRouter.h"
#include "workbench/DialogRouter.h"
#include "workbench/WorkbenchHost.h"

namespace cec {
namespace editor {

// 编辑器壳层与组合根：负责装配服务/UI 树、主循环、渲染上屏与事件转发。
class EditorApp {
public:
    int init(const AppOptions& options);
    int destroy();
    int run();

private:
    void layout();
    void buildUiTree();
    void drawUi();
    void handleInput();

    AppOptions options_;
    core::Win32Window window_;
    core::FrameBuffer frame_;
    core::Rasterizer rasterizer_;
    core::Ui ui_;
    core::UiRenderer ui_renderer_;
    core::InputState input_;
    int frames_drawn_ = 0;
    bool interactive_mode_ = false;
    EditorLayout layout_;
    FrameStats stats_;

    EditorDocument document_;
    MaterialService materials_;
    EditorHistory history_;
    EditorPreferences preferences_;
    EditorStatus status_;
    SelectionState selection_;
    ToolState tool_;
    PlacementState placement_;
    EditorViewState view_;
    SunSkyController sun_sky_;
    InteractionController interaction_;
    DockState dock_;
    EditorSession session_;
    ViewportController viewport_;
    WorkbenchHost workbench_host_;
    DialogRouter dialog_router_;

    std::unique_ptr<EditorContext> context_;
    std::unique_ptr<EditorInputRouter> input_router_;

    std::unique_ptr<core::UiNode> ui_background_;
    std::unique_ptr<core::UiNode> ui_popups_;
    std::unique_ptr<core::UiNode> ui_modal_;

    std::vector<float> bench_ms_render_;
    std::vector<float> bench_ms_ui_;
    std::vector<float> bench_ms_present_;
};

}  // namespace editor
}  // namespace cec