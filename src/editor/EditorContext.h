#pragma once

#include "app/KeyBindings.h"
#include "concurrency/Timer.h"
#include "platform/Window.h"
#include "render/Camera.h"
#include "render/MaterialLibrary.h"
#include "render/Rasterizer.h"
#include "render/SceneRenderer.h"
#include "scene/ActorClasses.h"
#include "scene/Project.h"
#include "scene/World.h"
#include "script/MapScript.h"
#include "ui/Ui.h"
#include "ui/UiNode.h"
#include "ui/UiRenderer.h"

#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorLayout.h"
#include "editor/EditorPorts.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorSession.h"
#include "editor/EditorState.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/EditorViewState.h"
#include "editor/InteractionController.h"
#include "editor/MaterialService.h"
#include "editor/SunSkyController.h"
#include "editor/ViewportController.h"

namespace cec {
namespace editor {

// 编辑器上下文：聚合基础设施引用、领域状态/服务引用与壳层端口引用。
struct EditorContext {
    AppOptions& options;
    core::Ui& ui;
    const core::InputState& input;
    core::Win32Window& window;
    core::FrameBuffer& frame;
    core::Rasterizer& rasterizer;
    EditorLayout& layout;
    const FrameStats& stats;

    EditorDocument& document;
    MaterialService& materials;
    EditorHistory& history;
    EditorPreferences& preferences;
    EditorStatus& status;
    SelectionState& selection;
    ToolState& tool;
    PlacementState& placement;
    EditorViewState& view;
    SunSkyController& sun_sky;
    InteractionController& interaction;
    DockState& dock;
    EditorSession& session;
    ViewportController& viewport;

    IWorkbenchHost& workbenches;
    IDialogHost& dialogs;

    EditorContext(AppOptions& options_, core::Ui& ui_, const core::InputState& input_,
                  core::Win32Window& window_, core::FrameBuffer& frame_, core::Rasterizer& rasterizer_,
                  EditorLayout& layout_, const FrameStats& stats_, EditorDocument& document_,
                  MaterialService& materials_, EditorHistory& history_, EditorPreferences& preferences_,
                  EditorStatus& status_, SelectionState& selection_, ToolState& tool_, PlacementState& placement_,
                  EditorViewState& view_, SunSkyController& sun_sky_, InteractionController& interaction_,
                  DockState& dock_, EditorSession& session_, ViewportController& viewport_,
                  IWorkbenchHost& workbenches_, IDialogHost& dialogs_)
        : options(options_),
          ui(ui_),
          input(input_),
          window(window_),
          frame(frame_),
          rasterizer(rasterizer_),
          layout(layout_),
          stats(stats_),
          document(document_),
          materials(materials_),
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
          viewport(viewport_),
          workbenches(workbenches_),
          dialogs(dialogs_) {
        dock.bind(&tool);
    }
};

}  // namespace editor
}  // namespace cec