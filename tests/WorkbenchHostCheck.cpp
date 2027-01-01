// WorkbenchHost abstract port checks: every navigation/runtime call goes through
// IWorkbenchHost / IWorkbenchRuntime, with a real headless EditorContext.

#include <cstdio>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <system_error>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "audio/AudioAsset.h"
#include "editor/AudioService.h"
#include "editor/DockState.h"
#include "editor/EditorContext.h"
#include "editor/EditorDiagnostics.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorSession.h"
#include "editor/EditorStatus.h"
#include "editor/EditorViewState.h"
#include "editor/InteractionController.h"
#include "editor/MaterialService.h"
#include "editor/MeshService.h"
#include "editor/PlacementController.h"
#include "editor/PdClassStore.h"
#include "editor/ProjectWorkflow.h"
#include "editor/ScenePicker.h"
#include "editor/SelectionState.h"
#include "editor/SunSkyController.h"
#include "editor/TextureService.h"
#include "editor/ToolState.h"
#include "editor/ViewportGizmoOverlay.h"
#include "editor/ViewportOverlayRenderer.h"
#include "platform/Window.h"
#include "render/Mesh.h"
#include "render/MeshAsset.h"
#include "render/StaticMeshAsset.h"
#include "render/Rasterizer.h"
#include "scene/Actor.h"
#include "scene/ColliderComponent.h"
#include "ui/Ui.h"
#include "ui/UiNode.h"
#include "panels/AudioPlayerPanel.h"
#include "panels/CreateClassPanel.h"
#include "panels/DialogPanels.h"
#include "panels/CanvasOverlayPanel.h"
#include "panels/LeftDockPanel.h"
#include "panels/MaterialBrowserPanel.h"
#include "panels/ObjectListPanel.h"
#include "panels/ObjectSectionPanel.h"
#include "panels/ParamPanel.h"
#include "panels/RegionSectionPanel.h"
#include "panels/RightPanelPanel.h"
#include "panels/TerrainSectionPanel.h"
#include "panels/WorkbenchTabBarPanel.h"
#include "workbench/DialogRouter.h"
#include "workbench/ClassEditorHelpers.h"
#include "workbench/MainWorkbench.h"
#include "workbench/StaticMeshEditorSession.h"
#include "render/Mesh.h"
#include "workbench/WorkbenchHost.h"

namespace detail_workbench_host_check {

using cec::core::FrameBuffer;
using cec::core::InputState;
using cec::core::Rasterizer;
using cec::core::Ui;
using cec::core::UiGroupNode;
using cec::core::Win32Window;
using cec::editor::AppOptions;
using cec::editor::CanvasOverlayPanel;
using cec::editor::LeftDockPanel;
using cec::editor::MaterialBrowserPanel;
using cec::editor::ObjectListPanel;
using cec::editor::ObjectSectionPanel;
using cec::editor::ParamPanel;
using cec::editor::RegionSectionPanel;
using cec::editor::RightPanelPanel;
using cec::editor::TerrainSectionPanel;
using cec::editor::ToolMode;
using cec::editor::AudioPlayerDialogPanel;
using cec::editor::ConfirmDialogPanel;
using cec::editor::CreateClassDialogPanel;
using cec::editor::AudioService;
using cec::editor::DialogRouter;
using cec::editor::DockState;
using cec::editor::EditorContext;
using cec::editor::EditorDiagnostics;
using cec::editor::EditorDocument;
using cec::editor::EditorHistory;
using cec::editor::EditorLayout;
using cec::editor::EditorPreferences;
using cec::editor::EditorSession;
using cec::editor::EditorStatus;
using cec::editor::EditorViewState;
using cec::editor::FrameStats;
using cec::editor::InteractionController;
using cec::editor::IWorkbenchHost;
using cec::editor::IWorkbenchRuntime;
using cec::editor::MainWorkbench;
using cec::editor::MaterialService;
using cec::editor::MeshService;
using cec::editor::PlacementController;
using cec::editor::ProjectWorkflow;
using cec::editor::ScenePicker;
using cec::editor::SelectionState;
using cec::editor::SunSkyController;
using cec::editor::TextureService;
using cec::editor::ToolState;
using cec::editor::ViewportGizmoOverlay;
using cec::editor::ViewportOverlayRenderer;
using cec::editor::WorkbenchHost;
using cec::editor::WorkbenchKind;
using cec::editor::WorkbenchTabInfo;

int checks = 0;
int failures = 0;

void expect(bool condition, const char* message) {
    ++checks;
    if (condition) {
        std::printf("[ ok ] %s\n", message);
        return;
    }
    ++failures;
    std::printf("[FAIL] %s\n", message);
}

// All editor services default-construct without a window or GPU device.
struct TestEnv {
    AppOptions options;
    Ui ui;
    InputState input;
    Win32Window window;
    FrameBuffer frame;
    Rasterizer rasterizer;
    EditorLayout layout;
    FrameStats stats;
    EditorDocument document;
    ProjectWorkflow project_workflow;
    MaterialService materials;
    TextureService textures;
    MeshService meshes;
    AudioService audios;
    EditorHistory history;
    EditorPreferences preferences;
    EditorStatus status;
    SelectionState selection;
    ToolState tool;
    PlacementController placement;
    EditorViewState view;
    SunSkyController sun_sky;
    InteractionController interaction;
    DockState dock;
    EditorSession session;
    ScenePicker picker;
    ViewportGizmoOverlay gizmo;
    ViewportOverlayRenderer overlay;
    EditorDiagnostics diagnostics;
    WorkbenchHost host;
    DialogRouter dialogs;
    EditorContext ctx;

    TestEnv()
        : options(),
          ui(),
          input(),
          window(),
          frame(),
          rasterizer(),
          layout(),
          stats(),
          document(),
          project_workflow(),
          materials(),
          textures(),
          meshes(),
          audios(),
          history(),
          preferences(),
          status(),
          selection(),
          tool(),
          placement(),
          view(),
          sun_sky(),
          interaction(),
          dock(),
          session(),
          picker(),
          gizmo(),
          overlay(),
          diagnostics(),
          host(),
          dialogs(),
          ctx(options, ui, input, window, frame, rasterizer, layout, stats, document, project_workflow, materials,
              textures, meshes, audios, history, preferences, status, selection, tool, placement, view, sun_sky,
              interaction, dock, session, picker, gizmo, overlay, diagnostics, host, host, dialogs) {
        document.bindContext(ctx);
        project_workflow.bindContext(ctx);
        materials.bindContext(ctx);
        textures.bindContext(ctx);
        meshes.bindContext(ctx);
        audios.bindContext(ctx);
        history.bindContext(ctx);
        preferences.bindContext(ctx);
        sun_sky.bindContext(ctx);
        placement.bindContext(ctx);
        interaction.bindContext(ctx);
        session.bindContext(ctx);
        picker.bindContext(ctx);
        gizmo.bindContext(ctx);
        overlay.bindContext(ctx);
        diagnostics.bindContext(ctx);
        host.bindContext(ctx);
        dialogs.bindContext(ctx);
    }
};

void testMainThroughPorts(TestEnv& env, MainWorkbench& main, UiGroupNode& layer) {
    IWorkbenchHost* host = &env.host;
    IWorkbenchRuntime* runtime = &env.host;
    env.host.setLayer(&layer);
    env.host.registerMainWorkbench(&main);

    expect(host->workbenchTabCount() == 1, "main registration exposes one tab");
    const WorkbenchTabInfo main_tab = host->workbenchTabAt(0);
    expect(main_tab.id == "main" && main_tab.kind == WorkbenchKind::Main, "main tab id and kind are stable");
    expect(main_tab.active && !main_tab.closable, "main tab is active and not closable");
    expect(!main_tab.title.empty(), "main tab has a title through WorkbenchHost");
    expect(host->activeWorkbench() == WorkbenchKind::Main, "active workbench starts at main");
    expect(env.host.previousWorkbench() == WorkbenchKind::Main, "previous workbench defaults to main");
    expect(host->workbenchTabAt(-1).id.empty() && host->workbenchTabAt(1).id.empty(),
           "out-of-range tab query returns empty info");
    expect(host->editingMaterialId().empty() && host->editingTexturePath().empty() && host->editingAudioPath().empty(),
           "main tab has no editing asset identity");
    expect(runtime->classEditorWorkbench() == nullptr && runtime->classEditorWorkbenchForClass("BuiltinActor") == nullptr,
           "main tab exposes no class editor");

    host->openMaterialEditor("");
    host->openTextureEditor("");
    host->openAudioEditor("");
    host->openStaticMeshEditor("");
    host->openPendingTextureEditor("", cec::core::TextureAssetData{});
    host->openClassEditorForSelectedActor();
    host->openClassEditorForClass("");
    host->notifyTexturePathRenamed("", "x");
    host->notifyTexturePathRenamed("x", "x");
    host->notifyMaterialEditorIdChanged("", "x");
    host->resetMaterialEditorForDeletedMaterial("missing");
    host->resetAudioEditorForDeletedAudio("missing");
    host->resetTextureEditorForDeletedTexture("missing");
    host->resetStaticMeshEditorForDeletedMesh("missing");
    expect(host->workbenchTabCount() == 1, "empty or missing asset requests do not create tabs");

    host->openMaterialBrowser();
    expect(env.dock.dock_open_[4] && env.dock.active_dock_panel_ == 4, "openMaterialBrowser opens the content browser dock");
    host->returnToMainWorkbench();
    host->switchToPreviousWorkbench();
    host->activateWorkbenchTab("missing");
    host->closeWorkbenchTab("main");
    expect(host->workbenchTabCount() == 1 && host->activeWorkbench() == WorkbenchKind::Main,
           "main tab cannot be closed and navigation stays on main");

    runtime->handleActiveWorkbenchInput();
    expect(!runtime->handleActiveWorkbenchSave(), "main workbench save is not consumed");
    expect(!runtime->handleActiveWorkbenchUndo(), "main workbench undo is not consumed");
    expect(!runtime->renderActiveWorkbenchViewport(), "main workbench does not take over viewport rendering");
    expect(!runtime->splitterHot(), "main workbench splitter is cold");
    runtime->layoutWorkbenches(1280, 760);
    expect(main.visible && main.width() >= 0 && main.height() >= 0, "layoutWorkbenches reaches the main workbench");

    runtime->persistClassEditorData();
    runtime->persistWorkbenchDataBeforeSave();
    expect(env.document.project_.openedTabs().size() == 1 && env.document.project_.openedTabs()[0] == "main",
           "runtime persistence syncs main tab to project");
    expect(env.document.project_.focusedTab() == "main", "runtime persistence syncs focused tab to project");
    runtime->syncWorkbenchTabsToProject();
    runtime->resetClassEditorTemplate();
    runtime->restoreWorkbenchTabs({"main", "bogus:key"}, "main");
    runtime->closeClassEditorTabs({"NoSuchClass"});
    runtime->setClassEditorCameraSpeed(2.5f);
    expect(runtime->classEditorCameraSpeed() == 2.5f, "camera speed round-trips through runtime port");
    expect(host->workbenchTabCount() == 1 && host->activeWorkbench() == WorkbenchKind::Main,
           "restore and reset keep main-only host stable");
}

void testEverythingThroughPorts(TestEnv& env, UiGroupNode& layer) {
    IWorkbenchHost* host = &env.host;
    IWorkbenchRuntime* runtime = &env.host;

    host->openEverythingEditor();
    expect(host->workbenchTabCount() == 2, "opening Everything editor adds one tab");
    const WorkbenchTabInfo tab = host->workbenchTabAt(1);
    expect(tab.id == "everything:workspace" && tab.kind == WorkbenchKind::EverythingEditor,
           "Everything tab has stable id, kind and index");
    expect(tab.active && tab.closable && !tab.title.empty(), "Everything tab is active, closable and titled");
    expect(!tab.dirty, "fresh Everything tab is not dirty");
    expect(host->activeWorkbench() == WorkbenchKind::EverythingEditor, "active workbench follows new tab");
    expect(env.host.previousWorkbench() == WorkbenchKind::Main, "previous workbench is main after first open");
    expect(!host->workbenchTabAt(0).active, "opening Everything deactivates the main tab");
    expect(layer.children().size() == 1, "Everything workbench is mounted on the layer");
    expect(host->editingMaterialId().empty() && host->editingTexturePath().empty() && host->editingAudioPath().empty(),
           "Everything tab exposes no editing asset identity");
    expect(runtime->classEditorWorkbench() == nullptr, "Everything tab exposes no class editor");
    host->notifyMaterialEditorIdChanged("missing", "renamed");
    host->notifyTexturePathRenamed("missing.png", "renamed.png");
    expect(host->workbenchTabCount() == 2, "rename bridges keep unrelated tabs intact");

    host->openEverythingEditor();
    expect(host->workbenchTabCount() == 2 && host->activeWorkbench() == WorkbenchKind::EverythingEditor,
           "reopening Everything reuses the existing tab");

    runtime->layoutWorkbenches(1280, 760);
    runtime->handleActiveWorkbenchInput();
    expect(runtime->handleActiveWorkbenchSave(), "Everything workbench consumes save through base interface");
    expect(!runtime->handleActiveWorkbenchUndo(), "Everything workbench declines undo through base interface");
    expect(!runtime->splitterHot(), "Everything splitter is cold through base interface");

    host->returnToMainWorkbench();
    expect(host->activeWorkbench() == WorkbenchKind::Main && !host->workbenchTabAt(1).active,
           "returnToMainWorkbench switches active tab");
    expect(env.host.previousWorkbench() == WorkbenchKind::EverythingEditor, "previous workbench records Everything");
    host->switchToPreviousWorkbench();
    expect(host->activeWorkbench() == WorkbenchKind::EverythingEditor && host->workbenchTabAt(1).active,
           "switchToPreviousWorkbench restores Everything");
    env.host.switchWorkbench(WorkbenchKind::Main);
    expect(host->activeWorkbench() == WorkbenchKind::Main, "switchWorkbench(Main) selects main");
    env.host.switchWorkbench(WorkbenchKind::EverythingEditor);
    expect(host->activeWorkbench() == WorkbenchKind::EverythingEditor, "switchWorkbench selects existing Everything tab");
    env.host.activateWorkbenchTab("everything:workspace");
    expect(host->activeWorkbench() == WorkbenchKind::EverythingEditor, "activateWorkbenchTab selects by stable id");

    host->closeWorkbenchTab("everything:workspace");
    expect(host->workbenchTabCount() == 1 && host->activeWorkbench() == WorkbenchKind::Main,
           "closing active Everything tab falls back to main");
    expect(host->workbenchTabAt(1).id.empty(), "closed tab is removed from the tab list");
    expect(layer.children().empty(), "closed Everything workbench is detached from the layer");
    host->closeWorkbenchTab("missing");
    expect(host->workbenchTabCount() == 1, "closing an unknown tab is a no-op");

    host->openEverythingEditor();
    expect(host->workbenchTabCount() == 2, "Everything can be reopened after closing");
    runtime->resetClassEditorTemplate();
    expect(host->workbenchTabCount() == 1 && host->activeWorkbench() == WorkbenchKind::Main,
           "resetClassEditorTemplate clears non-main tabs");
    expect(layer.children().empty(), "reset detaches non-main workbenches from the layer");
}

void testWorkbenchTabReorder(TestEnv& env, UiGroupNode& layer) {
    IWorkbenchHost* host = &env.host;
    IWorkbenchRuntime* runtime = &env.host;
    host->openEverythingEditor();
    host->openMaterialEditor("builtin:default");
    expect(host->workbenchTabCount() == 3 && host->activeWorkbench() == WorkbenchKind::MaterialEditor,
           "reorder fixture opens Everything and Material tabs");
    const std::string material_id = host->workbenchTabAt(2).id;
    expect(material_id == "material:builtin:default", "reorder fixture uses stable material tab id");
    host->moveWorkbenchTab(material_id, 1);
    expect(host->workbenchTabAt(0).id == "main" && host->workbenchTabAt(1).id == material_id &&
               host->workbenchTabAt(2).id == "everything:workspace",
           "workbench tab reorder moves a non-main tab to the target slot");
    expect(host->activeWorkbench() == WorkbenchKind::MaterialEditor && host->workbenchTabAt(1).active,
           "active workbench follows its moved tab");
    expect(env.document.project_.openedTabs().size() == 3 &&
               env.document.project_.openedTabs()[0] == "main" &&
               env.document.project_.openedTabs()[1] == material_id &&
               env.document.project_.openedTabs()[2] == "everything:workspace",
           "tab reorder syncs opened_tabs order to the project");

    const std::vector<std::string> order = env.document.project_.openedTabs();
    host->moveWorkbenchTab("main", 2);
    expect(host->workbenchTabAt(0).id == "main" && host->workbenchTabAt(1).id == material_id &&
               host->workbenchTabAt(2).id == "everything:workspace",
           "main workbench stays pinned at index zero");
    host->moveWorkbenchTab(material_id, 2);
    expect(host->workbenchTabAt(1).id == "everything:workspace" && host->workbenchTabAt(2).id == material_id,
           "workbench tab reorder handles moving the active tab to the end");
    host->moveWorkbenchTab(material_id, 99);
    expect(host->workbenchTabAt(2).id == material_id, "out-of-range reorder target clamps to the last slot");

    runtime->restoreWorkbenchTabs(order, material_id);
    expect(host->workbenchTabCount() == 3 && host->workbenchTabAt(0).id == "main" &&
               host->workbenchTabAt(1).id == material_id && host->workbenchTabAt(2).id == "everything:workspace" &&
               host->activeWorkbench() == WorkbenchKind::MaterialEditor,
           "restoreWorkbenchTabs recreates non-main tabs in saved order");
    runtime->resetClassEditorTemplate();
    expect(host->workbenchTabCount() == 1 && layer.children().empty(),
           "tab reorder fixture cleans up to main-only host");
}

void testWorkbenchTabBarDrag(TestEnv& env) {
    IWorkbenchHost* host = &env.host;
    IWorkbenchRuntime* runtime = &env.host;
    host->openEverythingEditor();
    host->openMaterialEditor("builtin:default");
    env.layout.workbench_tabs_ = cec::editor::EditorRect{0, 0, 900, 32};
    cec::editor::WorkbenchTabBarPanel panel(env.ctx);
    panel.setBounds(0, 0, 900, 32);
    std::vector<unsigned char> pixels(900 * 32 * 4, 0);
    auto tab_centers = [&]() {
        std::vector<int> centers;
        int x = 6;
        for (int i = 0; i < host->workbenchTabCount(); ++i) {
            const WorkbenchTabInfo info = host->workbenchTabAt(i);
            std::string label = info.title;
            if (info.dirty) label += " *";
            const int label_w = std::max(env.ui.textWidth(label.c_str(), 12, true),
                                         env.ui.textWidth(label.c_str(), 12, false));
            const int width = std::max(64, label_w + 14 + (info.closable ? 20 : 0));
            centers.push_back(x + width / 2);
            x += width + 2;
        }
        return centers;
    };
    auto frame = [&](int x, int y, bool left, bool pressed, bool released) {
        env.input.mouse.x = x;
        env.input.mouse.y = y;
        env.input.mouse.left = left;
        env.input.mouse.left_pressed = pressed;
        env.input.mouse.left_released = released;
        env.input.mouse.right_pressed = false;
        env.input.mouse.right_released = false;
        env.ui.beginInputFrame(pixels.data(), 900, 32, env.input, nullptr);
        panel.input(env.ui);
        env.ui.beginDrawPass();
        panel.draw(env.ui);
        env.ui.endFrame();
    };
    const std::vector<int> centers = tab_centers();
    expect(centers.size() == 3 && host->workbenchTabAt(2).id == "material:builtin:default",
           "tab bar drag fixture has three tabs with material at the end");
    const int start_x = centers[2];
    const int target_x = centers[1];
    const int row_y = 15;
    frame(start_x, row_y, true, true, false);
    frame(start_x - 12, row_y, true, false, false);
    frame(target_x, row_y, true, false, false);
    frame(target_x, row_y, false, false, true);
    expect(host->workbenchTabAt(0).id == "main" && host->workbenchTabAt(1).id == "material:builtin:default" &&
               host->workbenchTabAt(2).id == "everything:workspace",
           "tab bar drag reorders the host tabs on mouse release");
    expect(env.document.project_.openedTabs().size() == 3 &&
               env.document.project_.openedTabs()[1] == "material:builtin:default",
           "tab bar drag syncs the new order to the project");
    runtime->resetClassEditorTemplate();
    expect(host->workbenchTabCount() == 1,
           "tab bar drag fixture cleans up to main-only host");
}

void testZeroContextSafety(TestEnv& env) {
    IWorkbenchHost* host = &env.host;
    IWorkbenchRuntime* runtime = &env.host;
    env.host.releaseWorkbenches();
    env.host.registerMainWorkbench(nullptr);
    expect(host->workbenchTabCount() == 0, "registering a null main workbench yields zero tabs");
    expect(host->activeWorkbench() == WorkbenchKind::Main && env.host.previousWorkbench() == WorkbenchKind::Main,
           "zero-tab host reports main");
    expect(host->workbenchTabAt(0).id.empty(), "zero-tab host returns empty info");
    expect(runtime->classEditorWorkbench() == nullptr && runtime->classEditorWorkbenchForClass("x") == nullptr,
           "zero-tab host returns no class editor");
    host->returnToMainWorkbench();
    host->switchToPreviousWorkbench();
    host->activateWorkbenchTab("main");
    host->closeWorkbenchTab("main");
    host->openMaterialEditor("x");
    host->openTextureEditor("x");
    host->openAudioEditor("x");
    host->openStaticMeshEditor("x");
    host->openClassEditorForSelectedActor();
    host->openClassEditorForClass("x");
    expect(host->workbenchTabCount() == 0 && host->activeWorkbench() == WorkbenchKind::Main,
           "navigation with no tabs is a no-op");
    runtime->handleActiveWorkbenchInput();
    expect(!runtime->handleActiveWorkbenchSave() && !runtime->handleActiveWorkbenchUndo(),
           "save and undo with no tabs return false");
    expect(!runtime->renderActiveWorkbenchViewport() && !runtime->splitterHot(),
           "render and splitter queries with no tabs are safe");
    runtime->layoutWorkbenches(100, 100);
    runtime->persistClassEditorData();
    runtime->persistWorkbenchDataBeforeSave();
    runtime->syncWorkbenchTabsToProject();
    expect(env.document.project_.openedTabs().empty() && env.document.project_.focusedTab() == "main",
           "syncing zero tabs clears opened tabs and focuses main");
    runtime->resetClassEditorTemplate();
    runtime->restoreWorkbenchTabs({"bogus:key", "class:NoSuchClass"}, "everything:workspace");
    runtime->closeClassEditorTabs({"x"});
    expect(host->workbenchTabCount() == 0, "restoring with an empty host stays stable");
    runtime->setClassEditorCameraSpeed(1.25f);
    expect(runtime->classEditorCameraSpeed() == 1.25f, "camera speed works without tabs");

    WorkbenchHost unbound;
    IWorkbenchHost* unbound_host = &unbound;
    IWorkbenchRuntime* unbound_runtime = &unbound;
    unbound_host->openEverythingEditor();
    unbound_host->openMaterialEditor("id");
    unbound_host->openTextureEditor("path");
    unbound_host->openAudioEditor("path");
    unbound_host->openStaticMeshEditor("path");
    unbound_host->openClassEditorForSelectedActor();
    unbound_host->openClassEditorForClass("key");
    unbound_host->openClassEditorForActor(cec::core::Actor());
    unbound_host->openPendingTextureEditor("path", cec::core::TextureAssetData{});
    unbound_host->notifyTexturePathRenamed("a", "b");
    unbound_host->notifyMaterialEditorIdChanged("a", "b");
    unbound_host->resetMaterialEditorForDeletedMaterial("a");
    unbound_host->resetAudioEditorForDeletedAudio("a");
    unbound_host->resetTextureEditorForDeletedTexture("a");
    unbound_host->resetStaticMeshEditorForDeletedMesh("a");
    unbound_host->openMaterialBrowser();
    unbound_host->returnToMainWorkbench();
    unbound_host->switchToPreviousWorkbench();
    unbound_host->activateWorkbenchTab("main");
    unbound_host->closeWorkbenchTab("main");
    expect(unbound_host->workbenchTabCount() == 0 && unbound_host->activeWorkbench() == WorkbenchKind::Main,
           "unbound host ignores navigation ports");
    expect(unbound_host->editingMaterialId().empty() && unbound_host->editingTexturePath().empty() &&
               unbound_host->editingAudioPath().empty(),
           "unbound host reports empty asset identity");
    unbound_runtime->handleActiveWorkbenchInput();
    expect(!unbound_runtime->handleActiveWorkbenchSave() && !unbound_runtime->handleActiveWorkbenchUndo(),
           "unbound host save/undo return false");
    expect(!unbound_runtime->renderActiveWorkbenchViewport() && !unbound_runtime->splitterHot(),
           "unbound host render/splitter return false");
    unbound_runtime->layoutWorkbenches(100, 100);
    unbound_runtime->persistClassEditorData();
    unbound_runtime->persistWorkbenchDataBeforeSave();
    unbound_runtime->syncWorkbenchTabsToProject();
    unbound_runtime->resetClassEditorTemplate();
    unbound_runtime->restoreWorkbenchTabs({"everything:workspace"}, "everything:workspace");
    unbound_runtime->closeClassEditorTabs({"x"});
    expect(unbound_host->workbenchTabCount() == 0, "unbound runtime calls are no-ops");
    unbound_runtime->setClassEditorCameraSpeed(0.75f);
    expect(unbound_runtime->classEditorCameraSpeed() == 0.75f, "unbound host still stores camera speed");
}

void testAssetEditorFileBranches(TestEnv& env, UiGroupNode& layer) {
    IWorkbenchHost* host = &env.host;
    env.host.setLayer(&layer);
    const std::filesystem::path root = std::filesystem::current_path() / "stg_ui_refactor_check";
    std::error_code ec;
    std::filesystem::create_directories(root / "data" / "audio", ec);
    std::filesystem::create_directories(root / "data" / "meshes", ec);
    std::filesystem::create_directories(root / "data" / "materials", ec);
    const std::string project_path = (root / "check.pdproject").u8string();
    env.document.projectPath() = project_path;
    cec::core::AudioAssetData audio;
    audio.channels = 1;
    audio.sample_rate = 8000;
    audio.bits_per_sample = 16;
    audio.samples = {0, 100, -100, 0, 50, -50, 0, 0};
    std::string error;
    const bool audio_saved = cec::core::saveAudioAsset((root / "data" / "audio" / "check.pdaudio").u8string(), audio, &error);
    cec::core::MeshAsset mesh_asset;
    mesh_asset.mesh = cec::core::MeshBuilder::cube();
    const bool mesh_saved = cec::core::saveStaticMeshAsset((root / "data" / "meshes" / "check.pdmesh").u8string(), mesh_asset, &error);

    host->openAudioEditor("data/audio/check.pdaudio");
    expect(audio_saved && host->activeWorkbench() == WorkbenchKind::AudioEditor && host->editingAudioPath() == "data/audio/check.pdaudio",
           "audio editor tab opens for an audio asset");
    host->returnToMainWorkbench();
    host->openStaticMeshEditor("data/meshes/check.pdmesh");
    expect(mesh_saved && host->activeWorkbench() == WorkbenchKind::StaticMeshEditor,
           "static mesh editor tab opens for a mesh asset");
    host->returnToMainWorkbench();
    env.materials.createProjectTerrainMaterial();
    const cec::core::MaterialAsset* terrain_copy = env.materials.materials_.findProject("TerrainMaterial1");
    const cec::core::MaterialAsset* default_terrain = env.materials.materials_.find("builtin:terrain_default");
    expect(terrain_copy && default_terrain && terrain_copy->material_class == "terrain_material" &&
               cec::core::materialSupportsTerrainParameters(*terrain_copy) &&
               terrain_copy->graph.nodes.size() == default_terrain->graph.nodes.size() &&
               terrain_copy->graph.links.size() == default_terrain->graph.links.size(),
           "new terrain material copies the default terrain graph and class");
    expect(host->activeWorkbench() == WorkbenchKind::MaterialEditor &&
               host->editingMaterialId() == "project:TerrainMaterial1",
           "new terrain material opens in the material editor");
    host->returnToMainWorkbench();
    env.document.projectPath().clear();
    std::filesystem::remove_all(root, ec);
}
std::string classTabIdForTest(IWorkbenchHost* host) {
    for (int i = 0; i < host->workbenchTabCount(); ++i) {
        const WorkbenchTabInfo info = host->workbenchTabAt(i);
        if (info.kind == WorkbenchKind::ClassEditor) return info.id;
    }
    return std::string();
}
void testAssetEditorBranches(TestEnv& env, UiGroupNode& layer) {
    IWorkbenchHost* host = &env.host;
    IWorkbenchRuntime* runtime = &env.host;
    env.host.setLayer(&layer);

    host->openClassEditorForClass("actor");
    expect(host->workbenchTabCount() >= 2 && host->activeWorkbench() == WorkbenchKind::ClassEditor,
           "class editor tab opens for builtin actor class");
    host->openClassEditorForClass("actor");
    const int class_tabs = host->workbenchTabCount();
    host->closeWorkbenchTab(classTabIdForTest(host));
    expect(host->workbenchTabCount() == class_tabs - 1, "class editor tab closes");
    host->returnToMainWorkbench();

    host->openMaterialEditor("builtin:default");
    expect(host->workbenchTabCount() >= 2 && host->activeWorkbench() == WorkbenchKind::MaterialEditor &&
               !host->editingMaterialId().empty(),
           "material editor tab opens for builtin material");
    host->returnToMainWorkbench();

    host->openPendingTextureEditor("pending_texture", cec::core::TextureAssetData{});
    expect(host->workbenchTabCount() >= 3 && host->activeWorkbench() == WorkbenchKind::TextureEditor &&
               !host->editingTexturePath().empty(),
           "texture editor tab opens for pending texture data");
    host->returnToMainWorkbench();
    runtime->handleActiveWorkbenchInput();
}
void testDialogContexts(TestEnv& env) {
    ConfirmDialogPanel confirm(env.ctx);
    AudioPlayerDialogPanel audio(env.ctx);
    CreateClassDialogPanel create(env.ctx);
    expect(!confirm.children().empty() && !audio.children().empty() && !create.children().empty(),
           "dialog panels construct from the full context through EditorDialogContext");
}

void testClassEditorComponentCatalogAndSubmenu() {
    using namespace cec::editor;
    using namespace cec::editor::detail_classeditor;
    expect(kSearchCatalogCount == 3, "class editor add-component catalog keeps one generic collider entry");
    expect(kSearchCatalog[0].kind == 0 && kSearchCatalog[1].kind == 1 && kSearchCatalog[2].kind == 2,
           "class editor add-component catalog has mesh, collider and sound kinds only");
    expect(kSearchCatalog[1].label == Str::ClassEditorComponentCollider,
           "class editor add-component collider entry uses the generic collider label");
    const WorkbenchRect menu = contextMenuRect(1440, 900, 100, 100, 2);
    const WorkbenchRect submenu = contextSubmenuRect(1440, 900, menu, menu.y + 6, 3);
    expect(submenu.x <= menu.x + menu.w && submenu.x + submenu.w > menu.x + menu.w,
           "class editor submenu overlaps the right edge of the context menu");
    const WorkbenchRect right_menu = contextMenuRect(1440, 900, 1200, 100, 2);
    const WorkbenchRect left_submenu = contextSubmenuRect(1440, 900, right_menu, right_menu.y + 6, 3);
    expect(left_submenu.x < right_menu.x && left_submenu.x + left_submenu.w > right_menu.x,
           "class editor submenu overlaps the left edge when it flips sides");
}

void testStaticMeshLodEditing() {
    using namespace cec::editor;
    StaticMeshEditorSession session;
    session.loaded = true;
    session.mesh.mesh = cec::core::MeshBuilder::sphere(24, 16);
    session.mesh.parts.push_back({0, static_cast<unsigned>(session.mesh.mesh.indices.size()), 0});
    expect(!session.mesh.auto_lod_enabled, "automatic LOD is disabled by default");
    expect(session.addLodLevel() && session.mesh.lods.size() == 1,
           "add button appends the first simplified LOD level");
    const float first_threshold = session.mesh.lods[0].screen_size;
    expect(session.addLodLevel() && session.mesh.lods.size() == 2 &&
               session.mesh.lods[1].screen_size < first_threshold,
           "adding another LOD keeps trigger thresholds strictly decreasing");
    const float second_threshold = session.mesh.lods[1].screen_size;
    expect(session.setLodScreenSize(0, second_threshold) &&
               session.mesh.lods[0].screen_size > session.mesh.lods[1].screen_size,
           "editing a trigger threshold is clamped to keep preceding level ordering");
    float upper_min = 0.0f;
    float upper_max = 0.0f;
    float lower_min = 0.0f;
    float lower_max = 0.0f;
    expect(session.lodScreenSizeBounds(0, &upper_min, &upper_max) &&
               session.lodScreenSizeBounds(1, &lower_min, &lower_max) &&
               upper_min > session.mesh.lods[1].screen_size &&
               lower_max < session.mesh.lods[0].screen_size,
           "each LOD threshold bounds the adjustable ranges of its upper and lower sliders");
    expect(session.mesh.lods[0].triangle_ratio > session.mesh.lods[1].triangle_ratio &&
               session.mesh.lods[1].triangle_ratio > 0.0f,
           "added LOD levels have strictly decreasing simplification ratios");
    expect(session.setLodTriangleRatio(0, 0.6f) &&
               std::fabs(session.mesh.lods[0].triangle_ratio - 0.6f) < 1e-4f &&
               session.mesh.lods[0].triangle_ratio > session.mesh.lods[1].triangle_ratio,
           "editing a simplification ratio regenerates the LOD chain and keeps level ordering");
    expect(session.setLodTriangleRatio(0, 0.99f) &&
               session.mesh.lods[0].triangle_ratio <= 0.95f + 1e-5f &&
               session.mesh.lods[0].triangle_ratio > session.mesh.lods[1].triangle_ratio,
           "simplification ratio edits are clamped to the legal per-level bounds");
    session.lod_preview = 1;
    expect(session.previewMesh() == &session.mesh.mesh, "disabled automatic LOD previews the source mesh");
    session.mesh.auto_lod_enabled = true;
    expect(session.previewMesh() == &session.mesh.lods[0].mesh, "enabled automatic LOD previews the selected level");
    expect(session.removeLodLevel(0) && session.mesh.lods.size() == 1 && session.lod_preview == 0,
           "deleting the previewed LOD falls back to LOD0");
    StaticMeshEditorSession cap_session;
    cap_session.loaded = true;
    cap_session.mesh.mesh = cec::core::MeshBuilder::sphere(24, 16);
    cap_session.mesh.parts.push_back({0, static_cast<unsigned>(cap_session.mesh.mesh.indices.size()), 0});
    while (cap_session.mesh.lods.size() < 5 && cap_session.addLodLevel()) {
    }
    expect(cap_session.mesh.lods.size() == 5 && !cap_session.addLodLevel(),
           "automatic LOD editing caps the chain at five additional levels");
}

void testColliderPresetTemplatePersistence() {
    std::error_code ec;
    const std::filesystem::path new_syntax_path =
        std::filesystem::current_path(ec) / "stg_collider_preset_new_syntax.pdscript";
    {
        std::ofstream out(new_syntax_path, std::ios::binary);
        out << "package shape_check;\n\nclass ShapeCheck : Actor {\n}\n";
    }
    cec::core::Actor actor;
    auto collider = std::make_shared<cec::core::ColliderComponent>();
    collider->setName("capsule_collider_1");
    collider->setShapePreset(cec::core::ColliderShapePreset::Capsule);
    collider->setLocalScale(cec::core::Vec3(1.0f, 2.0f, 1.0f));
    actor.addComponent(collider);
    expect(cec::editor::saveScriptComponentParamsToScript(new_syntax_path, "ShapeCheck", actor),
           "new-syntax class template with capsule collider saves to script");
    {
        std::ifstream in(new_syntax_path, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        expect(text.find("capsule_collider_1.shape_preset = 2") != std::string::npos,
               "new-syntax class template stores the collider shape preset");
    }
    std::filesystem::remove(new_syntax_path, ec);

    const std::filesystem::path script_path =
        std::filesystem::current_path(ec) / "stg_collider_preset_pdclass.pdscript";
    {
        std::ofstream out(script_path, std::ios::binary);
        out << "package shape_check;\n\nclass ShapeCheck : Actor {\n    pdclass {\n    }\n}\n";
    }
    expect(cec::editor::savePdClassToScript(script_path, "ShapeCheck", actor),
           "pdclass template with capsule collider saves to script");
    cec::editor::PdClassData data;
    const bool read = cec::editor::readPdScriptClassData(script_path, "ShapeCheck", &data);
    expect(read && data.components.size() == 1 &&
               data.components[0].shape_preset == static_cast<int>(cec::core::ColliderShapePreset::Capsule) &&
               std::fabs(data.components[0].local_scale.y - 2.0f) < 1e-5f,
           "class template restores collider shape preset and local scale");
    cec::core::Actor restored;
    cec::editor::applyPdClassToActor(restored, data);
    expect(restored.getComponent<cec::core::ColliderComponent>() != nullptr &&
               restored.getComponent<cec::core::ColliderComponent>()->shapePreset() ==
                   cec::core::ColliderShapePreset::Capsule &&
               std::fabs(restored.getComponent<cec::core::ColliderComponent>()->localScale().y - 2.0f) < 1e-5f,
           "class template applies collider shape preset to an actor");
    cec::core::Actor cylinder_actor;
    auto cylinder = std::make_shared<cec::core::ColliderComponent>();
    cylinder->setName("cylinder_collider_1");
    cylinder->setShapePreset(cec::core::ColliderShapePreset::Cylinder);
    cylinder_actor.addComponent(cylinder);
    expect(cec::editor::savePdClassToScript(script_path, "ShapeCheck", cylinder_actor),
           "pdclass template with cylinder collider saves to script");
    cec::editor::PdClassData cylinder_data;
    const bool cylinder_read = cec::editor::readPdScriptClassData(script_path, "ShapeCheck", &cylinder_data);
    expect(cylinder_read && cylinder_data.components.size() == 1 &&
               cylinder_data.components[0].shape_preset ==
                   static_cast<int>(cec::core::ColliderShapePreset::Cylinder),
           "class template stores the cylinder collider shape preset");
    cec::core::Actor cylinder_restored;
    cec::editor::applyPdClassToActor(cylinder_restored, cylinder_data);
    expect(cylinder_restored.getComponent<cec::core::ColliderComponent>() != nullptr &&
               cylinder_restored.getComponent<cec::core::ColliderComponent>()->shapePreset() ==
                   cec::core::ColliderShapePreset::Cylinder,
           "class template applies the cylinder collider shape preset");
    std::filesystem::remove(script_path, ec);
}

void testMapLayoutUndo(TestEnv& env) {
    using namespace cec::core;
    World& world = env.document.world_;
    expect(world.init(16, 16, 4.0f) == 0 && world.expandMap(0, 1, 0, 0) && world.tilesX() == 2,
           "layout undo test world has two tiles");
    world.terrain().setHeightAt(24, 8, 33.5f);
    expect(world.terrainMaterials().addSlot("builtin:stone") == 1 &&
               world.terrainMaterials().paint(Vec3(64.0f, 0.0f, 0.0f), 10.0f, 4.0f, 1, 1.0f, false) > 0,
           "layout undo test paints material in the removable tile");
    const int cross = world.regions().createRegionAuto("Cross");
    const int inside = world.regions().createRegionAuto("Inside");
    const int kept = world.regions().createRegionAuto("Kept");
    world.regions().paintWorld(world.terrain(), Vec3(32.0f, 0.0f, 0.0f), 12.0f, cross);
    world.regions().paintWorld(world.terrain(), Vec3(70.0f, 0.0f, 0.0f), 10.0f, inside);
    world.regions().paintWorld(world.terrain(), Vec3(0.0f, 0.0f, 0.0f), 10.0f, kept);
    const int cross_cells = world.regions().cellCount(cross);
    world.refreshTileOwnership();
    env.history.clear();

    env.history.pushUndo(cec::editor::Str::UndoTerrainTileDelete);
    expect(world.deleteMapTile(TileCoord{1, 0}) && !world.tileIsActive(TileCoord{1, 0}),
           "layout undo test deletes a tile before undo");
    env.history.undo();
    expect(world.tilesX() == 2 && world.tilesZ() == 1 && world.tileIsActive(TileCoord{1, 0}) &&
               world.activeTileCount() == 2,
           "undo restores a deleted tile into the map layout");
    expect(world.regions().find(inside) != nullptr && world.regions().find(cross) != nullptr &&
               world.regions().find(kept) != nullptr && world.regions().cellCount(cross) == cross_cells,
           "undo restores regions that were removed or truncated by tile deletion");
    expect(world.terrain().cellActiveAt(24, 8) && world.terrain().cellActiveMask().size() == 32u * 16u &&
               std::fabs(world.terrain().worldHeight(64.0f, 0.0f) - 33.5f) < 1e-4f,
           "undo restores terrain heights and active cells");
    expect(world.terrainMaterials().weightAt(1, 8 * 32 + 24) > 0.0f,
           "undo restores terrain material weights");
    expect(world.tileOwnership().tilesOf(kTileResourceRegion, cross).size() == 2 &&
               world.tileOwnership().tilesOf(kTileResourceRegion, inside).size() == 1,
           "undo restores tile ownership for regions");
    world.terrain().rebuildIfDirty();
    expect(world.terrain().renderMesh().indices.size() == static_cast<size_t>(32 * 16 * 6),
           "undo restores the deleted tile to the terrain mesh");

    env.history.redo();
    expect(!world.tileIsActive(TileCoord{1, 0}) && world.activeTileCount() == 1 &&
               world.regions().find(inside) == nullptr && world.regions().cellCount(cross) < cross_cells,
           "redo deletes the tile again and removes or truncates its regions");
    world.terrain().rebuildIfDirty();
    expect(world.terrain().renderMesh().indices.size() == static_cast<size_t>((32 * 16 - 16 * 16) * 6),
           "redo restores the terrain hole");
    env.history.undo();
    expect(world.tileIsActive(TileCoord{1, 0}) && world.regions().find(inside) != nullptr &&
               world.regions().cellCount(cross) == cross_cells,
           "undo after redo restores the deleted tile again");

    env.history.clear();
    env.history.pushUndo(cec::editor::Str::UndoMapExpandTiles);
    expect(world.expandMap(0, 0, 1, 0) && world.tilesZ() == 2 && world.tilesX() == 2,
           "layout undo test expands one tile row");
    env.history.undo();
    expect(world.tilesX() == 2 && world.tilesZ() == 1 && world.terrain().cellsZ() == 16 &&
               world.terrain().cellsX() == 32 && !world.tileIsActive(TileCoord{0, 1}) &&
               world.activeTileCount() == 2,
           "undo restores the pre-expansion map size and layout");
    env.history.redo();
    expect(world.tilesX() == 2 && world.tilesZ() == 2 && world.terrain().cellsZ() == 32 &&
               world.tileIsActive(TileCoord{0, -1}) && world.tileIsActive(TileCoord{1, -1}) &&
               world.tileIsActive(TileCoord{1, 0}) &&
               world.activeTileCount() == 4,
           "redo restores the expanded map layout");

    env.history.clear();
    const int group_id = world.addGroup("UndoColor");
    const Vec3 old_color = world.findGroup(group_id)->color;
    env.history.pushUndo(cec::editor::Str::UndoGroupChange);
    expect(world.setGroupColor(group_id, Vec3(0.11f, 0.22f, 0.33f)), "layout undo test changes group color");
    env.history.undo();
    expect(length(world.findGroup(group_id)->color - old_color) < 1e-5f, "undo restores group color");
}

void testMapTileAddAnchors() {
    using namespace cec::core;
    using cec::editor::MapTileAddAnchor;
    World world;
    expect(world.init(8, 8, 4.0f) == 0, "expand anchor test world init");
    std::vector<MapTileAddAnchor> anchors;
    CanvasOverlayPanel::collectTileAddAnchors(world, &anchors);
    expect(anchors.size() == 4, "single tile exposes one add anchor on each of its four edges");
    bool right_anchor_ok = false;
    for (const MapTileAddAnchor& anchor : anchors) {
        if (anchor.target_x == 1 && anchor.target_z == 0) {
            right_anchor_ok = std::fabs(anchor.world_x - 16.0f) < 1e-3f && std::fabs(anchor.world_z) < 1e-3f;
        }
    }
    expect(right_anchor_ok, "edge add anchor sits at the shared tile edge midpoint");
    expect(world.addMapTile(TileCoord{1, 0}) && world.tilesX() == 2 && world.tilesZ() == 1 &&
               world.activeTileCount() == 2 && world.terrain().cellsX() == 16,
           "adding one adjacent tile expands only the required side");
    expect(world.canAddMapTile(TileCoord{1, 1}) && world.addMapTile(TileCoord{1, 1}) &&
               world.tilesX() == 2 && world.tilesZ() == 2 && world.activeTileCount() == 3 &&
               world.tileIsActive(TileCoord{1, 1}) && !world.tileIsActive(TileCoord{0, 1}),
           "adding a tile below one column leaves the other new column tile empty");
    expect(!world.terrain().cellActiveAt(0, 8) && world.terrain().cellActiveAt(8, 8),
           "newly exposed empty tile cells stay inactive while the added tile is active");
    CanvasOverlayPanel::collectTileAddAnchors(world, &anchors);
    int concave_target_edges = 0;
    for (const MapTileAddAnchor& anchor : anchors) {
        if (anchor.target_x == 0 && anchor.target_z == 1) ++concave_target_edges;
    }
    expect(concave_target_edges == 2,
           "a concave L-shape exposes add anchors on both edges around the missing tile");
    expect(world.canAddMapTile(TileCoord{0, 1}) && world.addMapTile(TileCoord{0, 1}) &&
               world.tilesX() == 2 && world.tilesZ() == 2 && world.activeTileCount() == 4 &&
               world.terrain().cellActiveAt(0, 8),
           "adding a tile inside a concave gap fills only that tile without changing grid bounds");
    CanvasOverlayPanel::collectTileAddAnchors(world, &anchors);
    expect(anchors.size() == 8, "a complete two-by-two tile block exposes eight edge add anchors");
    expect(world.addMapTile(TileCoord{-1, 0}) && world.tileOriginX() == -1 && world.tilesX() == 3 &&
               world.activeTileCount() == 5 && world.tileIsActive(TileCoord{-1, 0}) &&
               !world.tileIsActive(TileCoord{-1, 1}) && world.terrain().cellsX() == 24,
           "adding a tile on the left expands one column while leaving the other new slot empty");
    expect(!world.canAddMapTile(TileCoord{10, 10}) && !world.canAddMapTile(TileCoord{0, 0}),
           "non-adjacent or already active tiles cannot receive add anchors");
}

}  // namespace detail_workbench_host_check

using namespace detail_workbench_host_check;

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    TestEnv env;
    UiGroupNode layer;
    std::unique_ptr<LeftDockPanel> left_dock = std::make_unique<LeftDockPanel>(env.ctx);
    left_dock->addContent(static_cast<int>(ToolMode::Terrain), std::make_unique<TerrainSectionPanel>(env.ctx));
    left_dock->addContent(static_cast<int>(ToolMode::Region), std::make_unique<RegionSectionPanel>(env.ctx));
    left_dock->addContent(static_cast<int>(ToolMode::Object), std::make_unique<ObjectSectionPanel>(env.ctx));
    left_dock->addContent(3, std::make_unique<ObjectListPanel>(env.ctx));
    left_dock->addContent(4, std::make_unique<MaterialBrowserPanel>(env.ctx));
    std::unique_ptr<MainWorkbench> main = std::make_unique<MainWorkbench>(
        env.ctx, std::make_unique<CanvasOverlayPanel>(env.ctx), std::move(left_dock),
        std::make_unique<RightPanelPanel>(env.ctx));

    testMainThroughPorts(env, *main, layer);
    testEverythingThroughPorts(env, layer);
    testWorkbenchTabReorder(env, layer);
    testWorkbenchTabBarDrag(env);
    testAssetEditorBranches(env, layer);
    testAssetEditorFileBranches(env, layer);
    testZeroContextSafety(env);
    testDialogContexts(env);
    testClassEditorComponentCatalogAndSubmenu();
    testStaticMeshLodEditing();
    testColliderPresetTemplatePersistence();
    testMapLayoutUndo(env);
    testMapTileAddAnchors();

    main.reset();
    std::printf("workbench host check: %d check(s), %d failure(s)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
