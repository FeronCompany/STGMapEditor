#include "editor/EditorShellContext.h"
#include "editor/EditorContext.h"

namespace cec {
namespace editor {
EditorShellContext::EditorShellContext(EditorContext& ctx)
    : ui(ctx.ui),
      stats(ctx.stats),
      layout(ctx.layout),
      document(ctx.document),
      project_workflow(ctx.project_workflow),
      history(ctx.history),
      status(ctx.status),
      view(ctx.view),
      dock(ctx.dock),
      workbenches(ctx.workbenches),
      dialogs(ctx.dialogs) {}

}  // namespace editor
}  // namespace cec
