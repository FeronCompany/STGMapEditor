#include "editor/EditorCanvasContext.h"
#include "editor/EditorContext.h"

namespace cec {
namespace editor {
EditorCanvasContext::EditorCanvasContext(EditorContext& ctx)
    : input(ctx.input),
      document(ctx.document),
      rasterizer(ctx.rasterizer),
      layout(ctx.layout),
      view(ctx.view),
      preferences(ctx.preferences),
      selection(ctx.selection),
      tool(ctx.tool),
      placement(ctx.placement),
      session(ctx.session),
      history(ctx.history),
      status(ctx.status),
      project_workflow(ctx.project_workflow),
      picker(ctx.picker),
      gizmo(ctx.gizmo),
      overlay(ctx.overlay),
      sun_sky(ctx.sun_sky),
      interaction(ctx.interaction) {}

}  // namespace editor
}  // namespace cec
