#include "editor/EditorLeftSectionContext.h"
#include "editor/EditorContext.h"

namespace cec {
namespace editor {
EditorLeftSectionContext::EditorLeftSectionContext(EditorContext& ctx)
    : ui(ctx.ui),
      input(ctx.input),
      layout(ctx.layout),
      document(ctx.document),
      project_workflow(ctx.project_workflow),
      materials(ctx.materials),
      meshes(ctx.meshes),
      history(ctx.history),
      preferences(ctx.preferences),
      status(ctx.status),
      selection(ctx.selection),
      tool(ctx.tool),
      placement(ctx.placement),
      view(ctx.view),
      sun_sky(ctx.sun_sky),
      interaction(ctx.interaction),
      dock(ctx.dock),
      workbenches(ctx.workbenches),
      dialogs(ctx.dialogs) {}

}  // namespace editor
}  // namespace cec
