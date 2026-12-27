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

#include "editor/EditorLayout.h"
#include "editor/EditorPorts.h"
#include "editor/EditorTypes.h"

namespace cec {
namespace editor {

class EditorDocument;
class ProjectWorkflow;
class MaterialService;
class TextureService;
class MeshService;
class AudioService;
class EditorHistory;
class EditorPreferences;
class EditorStatus;
class SelectionState;
class ToolState;
class PlacementState;
class PlacementController;
struct EditorViewState;
class SunSkyController;
class InteractionController;
class DockState;
class EditorSession;
class ScenePicker;
class ViewportGizmoOverlay;
class ViewportOverlayRenderer;
class EditorDiagnostics;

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
    ProjectWorkflow& project_workflow;
    MaterialService& materials;
    TextureService& textures;
    MeshService& meshes;
    AudioService& audios;
    EditorHistory& history;
    EditorPreferences& preferences;
    EditorStatus& status;
    SelectionState& selection;
    ToolState& tool;
    PlacementController& placement;
    EditorViewState& view;
    SunSkyController& sun_sky;
    InteractionController& interaction;
    DockState& dock;
    EditorSession& session;
    ScenePicker& picker;
    ViewportGizmoOverlay& gizmo;
    ViewportOverlayRenderer& overlay;
    EditorDiagnostics& diagnostics;

    IWorkbenchHost& workbenches;
    IWorkbenchRuntime& workbench_runtime;
    IDialogHost& dialogs;

    EditorContext(AppOptions& options_, core::Ui& ui_, const core::InputState& input_,
                  core::Win32Window& window_, core::FrameBuffer& frame_, core::Rasterizer& rasterizer_,
                  EditorLayout& layout_, const FrameStats& stats_,                   EditorDocument& document_, ProjectWorkflow& project_workflow_,
                  MaterialService& materials_, TextureService& textures_, MeshService& meshes_, AudioService& audios_,
                  EditorHistory& history_, EditorPreferences& preferences_,
                  EditorStatus& status_, SelectionState& selection_, ToolState& tool_, PlacementController& placement_,
                  EditorViewState& view_, SunSkyController& sun_sky_, InteractionController& interaction_,
                  DockState& dock_, EditorSession& session_, ScenePicker& picker_, ViewportGizmoOverlay& gizmo_,
                  ViewportOverlayRenderer& overlay_, EditorDiagnostics& diagnostics_,
                  IWorkbenchHost& workbenches_, IWorkbenchRuntime& workbench_runtime_, IDialogHost& dialogs_);
};

}  // namespace editor
}  // namespace cec
