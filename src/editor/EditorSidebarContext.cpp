#include "editor/EditorSidebarContext.h"
#include "editor/EditorContext.h"

namespace cec {
namespace editor {
EditorSidebarContext::EditorSidebarContext(EditorContext& ctx)
    : ui(ctx.ui),
      input(ctx.input),
      window(ctx.window),
      document(ctx.document),
      project_workflow(ctx.project_workflow),
      preferences(ctx.preferences),
      status(ctx.status),
      selection(ctx.selection),
      tool(ctx.tool),
      view(ctx.view),
      sun_sky(ctx.sun_sky),
      interaction(ctx.interaction),
      dock(ctx.dock),
      session(ctx.session),
      dialogs(ctx.dialogs) {}

}  // namespace editor
}  // namespace cec
