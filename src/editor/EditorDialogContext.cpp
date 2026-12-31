#include "editor/EditorDialogContext.h"

#include "editor/EditorContext.h"

namespace cec {
namespace editor {

EditorDialogContext::EditorDialogContext(EditorContext& ctx)
    : ui(ctx.ui),
      input(ctx.input),
      document(ctx.document),
      textures(ctx.textures),
      meshes(ctx.meshes),
      audios(ctx.audios),
      project_workflow(ctx.project_workflow),
      preferences(ctx.preferences),
      status(ctx.status),
      view(ctx.view),
      session(ctx.session),
      diagnostics(ctx.diagnostics),
      options(ctx.options),
      rasterizer(ctx.rasterizer),
      workbenches(ctx.workbenches),
      dialogs(ctx.dialogs) {}

}  // namespace editor
}  // namespace cec
