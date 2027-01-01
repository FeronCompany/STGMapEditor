#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorHistory.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/PlacementState.h"
#include "editor/DockState.h"
#include "editor/PlacementController.h"
#include "editor/EditorViewState.h"
#include "editor/SunSkyController.h"
#include "editor/InteractionController.h"
#include "editor/ScenePicker.h"
#include "editor/EditorInputRouter.h"

#include "diagnostics/Log.h"
#include "i18n/I18n.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>

namespace cec {
namespace editor {

EditorInputRouter::Context::Context(EditorContext& ctx)
    :       dialogs(ctx.dialogs),
      dock(ctx.dock),
      document(ctx.document),
      history(ctx.history),
      input(ctx.input),
      interaction(ctx.interaction),
      layout(ctx.layout),
      picker(ctx.picker),
      placement(ctx.placement),
      preferences(ctx.preferences),
      project_workflow(ctx.project_workflow),
      selection(ctx.selection),
      status(ctx.status),
      sun_sky(ctx.sun_sky),
      tool(ctx.tool),
      ui(ctx.ui),
      view(ctx.view),
      window(ctx.window),
      workbench_runtime(ctx.workbench_runtime),
      workbenches(ctx.workbenches) {}

void EditorInputRouter::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

EditorInputRouter::EditorInputRouter(EditorContext& ctx) { ctx_.emplace(ctx); }

namespace detail_placement {
constexpr float kWheelRotateStep = 5.0f * core::kDegToRad;
constexpr float kWheelSizeFactor = 1.05f;
constexpr float kMinPlaceSize = 1.0f;
constexpr float kMaxPlaceSize = 24.0f;
}  // namespace detail_placement
using namespace detail_placement;

void EditorInputRouter::handleInput() {
    ctx_->dock.left_panel_resize_hover_ = false;
    if (ctx_->input.mouse.left_pressed) ++ctx_->history.class_undo_gesture_;
    if (ctx_->dialogs.modalOpen()) {
        ctx_->dialogs.handleModalInput();
        return;
    }
    if (handleGlobalShortcuts()) return;
    if (ctx_->workbenches.activeWorkbench() != WorkbenchKind::Main) {
        ctx_->workbench_runtime.handleActiveWorkbenchInput();
        return;
    }
    if (handlePanelResize()) return;
    const core::MouseState& m = ctx_->input.mouse;
    const bool over_popup = ctx_->ui.popupOpen() && ctx_->ui.popupContains(m.x, m.y);
    const bool over_speed_slider = ctx_->layout.camera_speed_rect_.contains(m.x, m.y);
    const bool over_viewport_menu = ctx_->layout.viewport_menu_rect_.contains(m.x, m.y);
    // UI 控件（面板/按钮/槽列表等）在上一帧登记的拦截区域，指针在其上时不得穿透到画布。
    const bool over_ui = ctx_->ui.isOverUi(m.x, m.y);
    const bool over_canvas = ctx_->layout.canvas_.contains(m.x, m.y) && !over_popup && !over_ui &&
                             !ctx_->dock.left_panel_resize_hover_ && !over_speed_slider && !over_viewport_menu;
    // 右键结束材质遮罩绘制 / 取消当前雕刻模式（只在地形工具下生效）。
    if (m.right_pressed && ctx_->tool.tool_ == ToolMode::Terrain) {
        if (ctx_->tool.vegetation_paint_) {
            ctx_->tool.vegetation_paint_ = false;
            ctx_->tool.vegetation_erase_ = false;
            ctx_->tool.stroke_active_ = false;
        }
        if (ctx_->tool.terrain_material_paint_) {
            ctx_->tool.terrain_material_paint_ = false;
            ctx_->tool.terrain_material_erase_ = false;
            ctx_->tool.stroke_active_ = false;
        }
        if (ctx_->tool.sculpt_mode_ != core::SculptMode::None) {
            ctx_->tool.sculpt_mode_ = core::SculptMode::None;
            ctx_->tool.stroke_active_ = false;
        }
    }
    // 材质涂抹的「起笔」判定：按下帧落在画布上才允许这一笔涂抹（从 UI 面板按下拖进画布不绘制），
    // 松开即复位。放在每帧必经的输入处理里，保证 UI 上按下/松开也不会残留可涂抹状态。
    if (m.left_pressed) {
        ctx_->tool.terrain_material_stroke_armed_ = over_canvas;
        ctx_->tool.vegetation_stroke_armed_ = over_canvas;
    } else if (!m.left) {
        ctx_->tool.terrain_material_stroke_armed_ = false;
        ctx_->tool.vegetation_stroke_armed_ = false;
    }
    const float dt = core::clampf(ctx_->input.delta_time, 0.001f, 0.05f);
    const bool typing = ctx_->ui.isEditingText();
    handleOrbitInput(over_canvas, dt, typing);
    handlePanAndPlacementWheel(over_canvas, dt, typing);
    handleKeyboardCameraMove(typing);
    handleHoverPicking(over_canvas);
    handleToolShortcuts(typing);
    handleLoadAndDeleteShortcuts(typing);
    handleActiveTool(over_popup, typing);
}

bool EditorInputRouter::handleGlobalShortcuts() {
    if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::Save, ctx_->input)) {
        const KeyChord save_chord = ctx_->preferences.shortcuts_.get(ShortcutAction::Save);
        if (save_chord.ctrl || save_chord.alt || save_chord.shift || !ctx_->ui.isEditingText()) {
            if (!ctx_->workbench_runtime.handleActiveWorkbenchSave()) ctx_->project_workflow.saveProject();
            return true;
        }
    }
    if (!ctx_->ui.isEditingText() &&
        ctx_->preferences.shortcuts_.pressed(ShortcutAction::PreviousWorkbench, ctx_->input)) {
        if (ctx_->ui.popupOpen()) {
            ctx_->ui.closePopup();
            ctx_->ui.cancelEditing();
        } else {
            ctx_->workbenches.switchToPreviousWorkbench();
        }
        return true;
    }
    if (!ctx_->ui.isEditingText() &&
        ctx_->preferences.shortcuts_.pressed(ShortcutAction::Undo, ctx_->input)) {
        if (ctx_->workbenches.activeWorkbench() == WorkbenchKind::TextureEditor ||
            ctx_->workbenches.activeWorkbench() == WorkbenchKind::AudioEditor) {
            ctx_->workbench_runtime.handleActiveWorkbenchUndo();
        } else {
            ctx_->history.undo();
        }
        return true;
    }
    return false;
}

bool EditorInputRouter::handlePanelResize() {
    const core::MouseState& m = ctx_->input.mouse;
    const int resize_x0 = ctx_->layout.left_panel_.x + ctx_->layout.left_panel_.w - 5;
    const bool over_resize_handle = m.x >= resize_x0 && m.x < resize_x0 + 10 &&
                                    m.y >= ctx_->layout.left_panel_.y &&
                                    m.y < ctx_->layout.left_panel_.y + ctx_->layout.left_panel_.h;
    ctx_->dock.left_panel_resize_hover_ = over_resize_handle;
    if (m.left_pressed && over_resize_handle) ctx_->dock.resizing_left_panel_ = true;
    if (!m.left) ctx_->dock.resizing_left_panel_ = false;
    if (!ctx_->dock.resizing_left_panel_) return false;
    const int max_left_w = std::max(272, ctx_->window.width() / 2);
    ctx_->dock.left_panel_width_ = std::clamp(m.x, 272, max_left_w);
    return true;
}

void EditorInputRouter::handleOrbitInput(bool over_canvas, float dt, bool typing) {
    const core::MouseState& m = ctx_->input.mouse;
    if (m.right_pressed && ctx_->tool.tool_ == ToolMode::Object && ctx_->placement.place_enabled_ &&
        over_canvas && !typing) {
        ctx_->placement.place_enabled_ = false;
        ctx_->view.suppress_right_orbit_ = true;
        ctx_->status.setStatus(tr(Str::StatusPlacementCancelled));
    }
    if (!m.right) ctx_->view.suppress_right_orbit_ = false;
    if (m.right && !ctx_->view.suppress_right_orbit_) {
        ctx_->view.orbit_pending_x_ += static_cast<float>(m.delta_x);
        ctx_->view.orbit_pending_y_ += static_cast<float>(m.delta_y);
        if (!typing && !ctx_->input.ctrl && !ctx_->input.alt) {
            const float boost = ctx_->input.shift ? 2.0f : 1.0f;
            const float yaw_px_per_s = 300.0f * boost;
            const float pitch_px_per_s = 240.0f * boost;
            if (ctx_->input.key_down[VK_LEFT]) ctx_->view.orbit_pending_x_ -= yaw_px_per_s * dt;
            if (ctx_->input.key_down[VK_RIGHT]) ctx_->view.orbit_pending_x_ += yaw_px_per_s * dt;
            if (ctx_->input.key_down[VK_UP]) ctx_->view.orbit_pending_y_ -= pitch_px_per_s * dt;
            if (ctx_->input.key_down[VK_DOWN]) ctx_->view.orbit_pending_y_ += pitch_px_per_s * dt;
        }
        ctx_->view.orbiting_ = true;
    } else {
        ctx_->view.orbiting_ = false;
    }
    float orbit_x = 0.0f, orbit_y = 0.0f;
    drainSmoothed(dt, &ctx_->view.orbit_pending_x_, &ctx_->view.orbit_pending_y_, &orbit_x, &orbit_y);
    if (orbit_x != 0.0f || orbit_y != 0.0f) ctx_->view.camera_.orbitAroundEye(orbit_x, orbit_y);
}

void EditorInputRouter::handlePanAndPlacementWheel(bool over_canvas, float dt, bool typing) {
    const core::MouseState& m = ctx_->input.mouse;
    const bool wheel_used = m.wheel != 0 && !ctx_->input.wheel_consumed;
    const bool placing_object = ctx_->tool.tool_ == ToolMode::Object && ctx_->placement.place_enabled_ &&
                                ctx_->tool.object_category_ != ObjectCategory::Light && over_canvas && !typing;
    const bool place_rotate_mode = placing_object && ctx_->input.shift;
    const bool middle_rotate = place_rotate_mode && m.middle;
    const bool wheel_rotate = placing_object && !ctx_->input.alt && wheel_used;
    const bool wheel_resize = placing_object && ctx_->input.alt && wheel_used;

    if ((m.middle && !middle_rotate) || (m.left && ctx_->input.alt)) {
        ctx_->view.pan_pending_x_ += static_cast<float>(m.delta_x);
        ctx_->view.pan_pending_y_ += static_cast<float>(m.delta_y);
        ctx_->view.panning_ = true;
    } else {
        ctx_->view.panning_ = false;
    }
    float pan_x = 0.0f, pan_y = 0.0f;
    drainSmoothed(dt, &ctx_->view.pan_pending_x_, &ctx_->view.pan_pending_y_, &pan_x, &pan_y);
    if (pan_x != 0.0f || pan_y != 0.0f) {
        ctx_->view.camera_.pan(pan_x * ctx_->view.camera_move_speed_, pan_y * ctx_->view.camera_move_speed_);
    }
    if (over_canvas && wheel_used && !wheel_rotate && !wheel_resize) {
        ctx_->view.camera_.advance(static_cast<float>(m.wheel) * ctx_->view.camera_move_speed_);
    }
    if (middle_rotate || wheel_rotate) {
        float delta_angle = 0.0f;
        if (middle_rotate) delta_angle += static_cast<float>(m.delta_x) * 0.012f;
        if (wheel_rotate) delta_angle += static_cast<float>(m.wheel) * detail_placement::kWheelRotateStep;
        if (delta_angle != 0.0f) {
            ctx_->placement.place_rotation_y_ += delta_angle;
            while (ctx_->placement.place_rotation_y_ > core::kPi) ctx_->placement.place_rotation_y_ -= 2.0f * core::kPi;
            while (ctx_->placement.place_rotation_y_ < -core::kPi) ctx_->placement.place_rotation_y_ += 2.0f * core::kPi;
            float deg = ctx_->placement.place_rotation_y_ * core::kRadToDeg;
            if (deg < 0.0f) deg += 360.0f;
            ctx_->status.setStatus(trf(Str::StatusPlaceRotate, static_cast<double>(deg)));
        }
    }
    if (wheel_resize) {
        const float factor = std::pow(detail_placement::kWheelSizeFactor, static_cast<float>(m.wheel));
        ctx_->placement.place_size_ = std::clamp(ctx_->placement.place_size_ * factor,
                                                 detail_placement::kMinPlaceSize, detail_placement::kMaxPlaceSize);
        ctx_->status.setStatus(trf(Str::StatusPlaceSize, static_cast<double>(ctx_->placement.place_size_)));
    }
}

void EditorInputRouter::handleKeyboardCameraMove(bool typing) {
    if (typing || ctx_->input.ctrl) return;
    const core::MouseState& m = ctx_->input.mouse;
    const core::Vec3 view_delta = ctx_->view.camera_.target - ctx_->view.camera_.position();
    core::Vec3 forward_h = view_delta;
    forward_h.y = 0.0f;
    forward_h = core::normalize(forward_h);
    core::Vec3 right = core::normalize(core::cross(forward_h, core::Vec3(0.0f, 1.0f, 0.0f)));
    core::Vec3 forward = forward_h;
    float boost = 1.0f;
    if (m.right) {
        if (core::length(view_delta) > 1e-5f) forward = core::normalize(view_delta);
        if (ctx_->input.shift) boost = 2.5f;
    }
    const float speed =
        ctx_->view.camera_.distance * 0.9f * ctx_->input.delta_time * ctx_->view.camera_move_speed_ * boost;
    core::Vec3 move(0.0f);
    if (ctx_->input.key_down['W']) move += forward;
    if (ctx_->input.key_down['S']) move -= forward;
    if (ctx_->input.key_down['A']) move -= right;
    if (ctx_->input.key_down['D']) move += right;
    if (ctx_->input.key_down['E']) move.y += 1.0f;
    if (ctx_->input.key_down['Q']) move.y -= 1.0f;
    if (core::length(move) > 0.0f) ctx_->view.camera_.target += move * speed;
}

void EditorInputRouter::handleHoverPicking(bool over_canvas) {
    const core::MouseState& m = ctx_->input.mouse;
    ctx_->interaction.hover_valid_ = false;
    ctx_->interaction.hover_region_id_ = 0;
    ctx_->interaction.hover_object_id_ = 0;
    if (!over_canvas) return;
    core::Ray ray = ctx_->view.camera_.rayFromScreen(m.x - ctx_->layout.canvas_.x, m.y - ctx_->layout.canvas_.y);
    ctx_->interaction.hover_valid_ = ctx_->document.world_.terrain().raycast(ray, &ctx_->interaction.hover_point_);
    if (ctx_->interaction.hover_valid_ && ctx_->view.show_regions_) {
        const core::Terrain& terrain = ctx_->document.world_.terrain();
        const int cx = static_cast<int>(std::floor((ctx_->interaction.hover_point_.x - terrain.originX()) /
                                                   terrain.cellSize()));
        const int cz = static_cast<int>(std::floor((ctx_->interaction.hover_point_.z - terrain.originZ()) /
                                                   terrain.cellSize()));
        ctx_->interaction.hover_region_id_ = ctx_->document.world_.regions().regionAt(cx, cz);
    }
    if (!m.left && !m.right && !m.middle) {
        ctx_->interaction.hover_object_id_ =
            ctx_->picker.pickHoverObject(m.x - ctx_->layout.canvas_.x, m.y - ctx_->layout.canvas_.y);
    }
}

void EditorInputRouter::handleToolShortcuts(bool typing) {
    if (typing) return;
    auto pressed = [this](ShortcutAction action) {
        return ctx_->preferences.shortcuts_.pressed(action, ctx_->input);
    };
    if (pressed(ShortcutAction::ToolTerrain)) ctx_->dock.openDockPanel(ToolMode::Terrain);
    if (pressed(ShortcutAction::ToolRegion)) ctx_->dock.openDockPanel(ToolMode::Region);
    if (pressed(ShortcutAction::ToolObject)) ctx_->dock.openDockPanel(ToolMode::Object);
    if (pressed(ShortcutAction::ToggleRegions)) ctx_->view.show_regions_ = !ctx_->view.show_regions_;
    if (pressed(ShortcutAction::ToggleLightGizmos)) ctx_->view.show_light_gizmos_ = !ctx_->view.show_light_gizmos_;
    if (pressed(ShortcutAction::ToggleContours)) {
        ctx_->preferences.setViewportShowMapGrid(!ctx_->view.show_contours_);
    }
    if (pressed(ShortcutAction::BrushShrink)) ctx_->tool.brush_radius_ = std::max(2.0f, ctx_->tool.brush_radius_ - 3.0f);
    if (pressed(ShortcutAction::BrushGrow)) ctx_->tool.brush_radius_ = std::min(120.0f, ctx_->tool.brush_radius_ + 3.0f);
    if (pressed(ShortcutAction::Focus) && ctx_->interaction.hover_valid_) {
        ctx_->view.camera_.focus(ctx_->interaction.hover_point_, ctx_->view.camera_.distance);
    }
    if (pressed(ShortcutAction::Screenshot)) ctx_->view.pending_screenshot_ = "screenshot.png";
    if (pressed(ShortcutAction::ToggleLanguage)) {
        const int count = languageCount();
        if (count > 0) {
            setLanguageByIndex((currentLanguageIndex() + 1) % count);
            ctx_->preferences.applyLanguage();
        }
    }
}

void EditorInputRouter::handleLoadAndDeleteShortcuts(bool typing) {
    if (typing) return;
    if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::Load, ctx_->input)) {
        ctx_->dialogs.openProject(ProjectDialogMode::Load);
    }
    if (!ctx_->preferences.shortcuts_.pressed(ShortcutAction::Delete, ctx_->input)) return;
    if (ctx_->tool.tool_ != ToolMode::Object) return;
    if (ctx_->selection.selected_light_ >= 0) {
        ctx_->interaction.deleteSelectedLight();
    } else if (ctx_->selection.selected_object_id_ != 0) {
        ctx_->interaction.deleteSelectedObject();
    } else if (ctx_->selection.sun_selected_) {
        ctx_->sun_sky.deleteSun();
    } else if (ctx_->selection.sky_selected_) {
        ctx_->sun_sky.deleteSky();
    }
}

void EditorInputRouter::handleActiveTool(bool over_popup, bool typing) {
    if (over_popup || typing) return;
    const core::MouseState& m = ctx_->input.mouse;
    // 指针在 UI 上时拦截新的按下（已有笔画允许继续收尾）；防止选中材质槽/点击面板时穿透到画布。
    const bool over_ui_block = ctx_->ui.isOverUi(m.x, m.y) && !ctx_->tool.stroke_active_;
    switch (ctx_->tool.tool_) {
        case ToolMode::Terrain:
            if (ctx_->tool.vegetation_paint_) {
                if (!over_ui_block) ctx_->interaction.applyVegetationStroke();
            } else if (ctx_->tool.terrain_material_paint_) {
                // 指针在 UI 上时拦截，防止选中材质槽/点击面板时同一次按下穿透到地图上。
                if (!over_ui_block) ctx_->interaction.applyTerrainMaterialStroke();
            } else if (!over_ui_block) {
                ctx_->interaction.applyTerrainStroke();
            }
            break;
        case ToolMode::Region: ctx_->interaction.applyRegionStroke(); break;
        case ToolMode::Object: ctx_->interaction.handleObjectTool(); break;
    }
}

void EditorInputRouter::drainSmoothed(float dt, float* pending_x, float* pending_y, float* out_x, float* out_y) {
    *out_x = 0.0f;
    *out_y = 0.0f;
    if (*pending_x == 0.0f && *pending_y == 0.0f) return;
    const float alpha = 1.0f - std::exp(-dt / 0.030f);
    *out_x = *pending_x * alpha;
    *out_y = *pending_y * alpha;
    *pending_x -= *out_x;
    *pending_y -= *out_y;
    if (std::fabs(*pending_x) < 0.02f) *pending_x = 0.0f;
    if (std::fabs(*pending_y) < 0.02f) *pending_y = 0.0f;
}

}  // namespace editor
}  // namespace cec
