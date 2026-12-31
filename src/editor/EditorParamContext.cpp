#include "editor/EditorParamContext.h"

#include "editor/EditorContext.h"

namespace cec {
namespace editor {

EditorParamContext::EditorParamContext(EditorContext& ctx)
    : ui(ctx.ui),
      document(ctx.document),
      materials(ctx.materials),
      meshes(ctx.meshes),
      audios(ctx.audios),
      history(ctx.history),
      status(ctx.status),
      selection(ctx.selection),
      tool(ctx.tool),
      view(ctx.view),
      sun_sky(ctx.sun_sky),
      interaction(ctx.interaction),
      project_workflow(ctx.project_workflow),
      workbenches(ctx.workbenches) {}

}  // namespace editor
}  // namespace cec
