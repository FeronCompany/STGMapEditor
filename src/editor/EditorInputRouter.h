#pragma once

namespace cec {
namespace editor {

struct EditorContext;

// 输入路由：模态/快捷键/工作台/画布相机与工具分派。
class EditorInputRouter {
public:
    explicit EditorInputRouter(EditorContext& ctx) : ctx_(&ctx) {}
    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    void handleInput();

private:
    bool handleGlobalShortcuts();
    bool handlePanelResize();
    void handleOrbitInput(bool over_canvas, float dt, bool typing);
    void handlePanAndPlacementWheel(bool over_canvas, float dt, bool typing);
    void handleKeyboardCameraMove(bool typing);
    void handleHoverPicking(bool over_canvas);
    void handleToolShortcuts(bool typing);
    void handleLoadAndDeleteShortcuts(bool typing);
    void handleActiveTool(bool over_popup, bool typing);
    void drainSmoothed(float dt, float* pending_x, float* pending_y, float* out_x, float* out_y);
    EditorContext* ctx_ = nullptr;
};

}  // namespace editor
}  // namespace cec