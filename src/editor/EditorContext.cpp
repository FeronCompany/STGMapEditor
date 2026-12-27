#include "editor/EditorContext.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/DockState.h"

namespace cec {
namespace editor {

EditorContext::EditorContext(AppOptions& options_, core::Ui& ui_, const core::InputState& input_,
                             core::Win32Window& window_, core::FrameBuffer& frame_, core::Rasterizer& rasterizer_,
                             EditorLayout& layout_, const FrameStats& stats_, EditorDocument& document_,
                             ProjectWorkflow& project_workflow_, MaterialService& materials_, TextureService& textures_,
                             MeshService& meshes_, AudioService& audios_, EditorHistory& history_,
                             EditorPreferences& preferences_, EditorStatus& status_, SelectionState& selection_,
                             ToolState& tool_, PlacementController& placement_, EditorViewState& view_,
                             SunSkyController& sun_sky_, InteractionController& interaction_, DockState& dock_,
                             EditorSession& session_, ScenePicker& picker_, ViewportGizmoOverlay& gizmo_,
                             ViewportOverlayRenderer& overlay_, EditorDiagnostics& diagnostics_,
                             IWorkbenchHost& workbenches_, IWorkbenchRuntime& workbench_runtime_, IDialogHost& dialogs_)
    : options(options_),
      ui(ui_),
      input(input_),
      window(window_),
      frame(frame_),
      rasterizer(rasterizer_),
      layout(layout_),
      stats(stats_),
      document(document_),
      project_workflow(project_workflow_),
      materials(materials_),
      textures(textures_),
      meshes(meshes_),
      audios(audios_),
      history(history_),
      preferences(preferences_),
      status(status_),
      selection(selection_),
      tool(tool_),
      placement(placement_),
      view(view_),
      sun_sky(sun_sky_),
      interaction(interaction_),
      dock(dock_),
      session(session_),
      picker(picker_),
      gizmo(gizmo_),
      overlay(overlay_),
      diagnostics(diagnostics_),
      workbenches(workbenches_),
      workbench_runtime(workbench_runtime_),
      dialogs(dialogs_) {
    dock.bind(&tool);
}

}  // namespace editor
}  // namespace cec
