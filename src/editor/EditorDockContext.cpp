#include "editor/EditorDockContext.h"
#include "editor/EditorContext.h"

namespace cec {
namespace editor {
EditorDockContext::EditorDockContext(EditorContext& ctx)
    : ui(ctx.ui),
      input(ctx.input),
      window(ctx.window),
      layout(ctx.layout),
      dock(ctx.dock),
      workbenches(ctx.workbenches) {}

}  // namespace editor
}  // namespace cec
