#include "editor/EditorViewContext.h"

#include "editor/EditorContext.h"

namespace cec {
namespace editor {

EditorViewContext::EditorViewContext(EditorContext& ctx)
    : ui(ctx.ui),
      input(ctx.input),
      window(ctx.window),
      layout(ctx.layout),
      dock(ctx.dock),
      document(ctx.document),
      materials(ctx.materials),
      textures(ctx.textures),
      meshes(ctx.meshes),
      audios(ctx.audios),
      history(ctx.history),
      preferences(ctx.preferences),
      status(ctx.status),
      selection(ctx.selection),
      view(ctx.view),
      workbenches(ctx.workbenches),
      dialogs(ctx.dialogs) {}

EditorViewContext EditorViewContext::from(EditorContext& ctx) { return EditorViewContext(ctx); }

}  // namespace editor
}  // namespace cec
