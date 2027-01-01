#include "editor/EditorContext.h"
#include "editor/DockState.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/PlacementState.h"
#include "editor/PlacementController.h"
#include "editor/EditorViewState.h"
#include "editor/SunSkyController.h"
#include "editor/ScenePicker.h"
#include "editor/ViewportGizmoOverlay.h"
#include "editor/ViewportOverlayRenderer.h"
#include "editor/InteractionController.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

#include "app/EditorFormat.h"
#include "diagnostics/Log.h"
#include "editor/EditorActors.h"
#include "i18n/I18n.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"

namespace cec {
namespace editor {

InteractionController::Context::Context(EditorContext& ctx)
    :       dock(ctx.dock),
      document(ctx.document),
      gizmo(ctx.gizmo),
      history(ctx.history),
      input(ctx.input),
      layout(ctx.layout),
      overlay(ctx.overlay),
      picker(ctx.picker),
      placement(ctx.placement),
      selection(ctx.selection),
      status(ctx.status),
      sun_sky(ctx.sun_sky),
      tool(ctx.tool),
      view(ctx.view) {}

void InteractionController::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

void InteractionController::reset() {
    mode_ = InteractionMode::None;
    gizmo_axis_ = -1;
    gizmo_drag_axis_ = -1;
    gizmo_drag_direction_ = false;
    gizmo_drag_undo_ = false;
    light_direction_drag_moved_ = false;
    light_direction_drag_undo_ = false;
    light_drag_undo_ = false;
    light_drag_accum_ = 0.0f;
    light_radius_undo_ = false;
    light_axes_hidden_ = false;
    sky_icon_hover_ = false;
}

void InteractionController::applyTerrainMaterialStroke() {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        ctx_->tool.stroke_active_ = false;
        return;
    }
    // 这一笔能否起笔由输入路由在按下帧判定（落在画布上才置位，松开复位）：
    // 按下瞬间 hover 暂时无效（斜坡/背面等）也不丢掉整笔，后续帧 hover 有效时照样起笔；
    // 从 UI 槽列表按下后拖进画布（同一次按下）仍然不会绘制。
    if (!ctx_->tool.terrain_material_stroke_armed_) return;
    if (!ctx_->layout.canvas_.contains(m.x, m.y) || !hover_valid_) return;
    core::TerrainMaterialSet& layers = ctx_->document.world_.terrainMaterials();
    if (layers.slotCount() <= 1) {
        ctx_->status.setStatus(tr(Str::TerrainMaterialNeedMore));
        return;
    }
    const bool erase_brush = ctx_->tool.terrain_material_erase_;
    const bool erase = erase_brush || ctx_->input.shift;
    // 未选中任何材质槽（-1）时只能用擦除笔刷 / Shift 擦除，不能凭空给某个槽涂抹。
    const int selected = ctx_->tool.terrain_material_slot_;
    if (!erase && (selected < 1 || selected >= layers.slotCount())) return;
    if (!ctx_->tool.stroke_active_) {
        ctx_->history.pushUndo(erase_brush ? Str::UndoTerrainMaterialErase : Str::UndoTerrainMaterialPaint);
        ctx_->tool.stroke_active_ = true;
    }
    const int slot = erase ? 0 : selected;
    // 与雕刻模式共享同一个笔刷半径（brush_radius_）：半径按滑块原值生效（不被格大小撑大，也不被强度缩放），
    // 笔刷圈画多大就涂多大。雕刻用的「笔刷强度」对硬覆盖遮罩没有几何意义，不参与半径计算。
    // 涂抹语义与行政区一致：笔刷覆盖到的格子直接整格归属目标槽（硬覆盖），按下即生效，不按强度累积。
    const float radius = ctx_->tool.brush_radius_;
    const int painted = layers.paint(hover_point_, radius, ctx_->document.world_.terrain().cellSize(), slot,
                                     ctx_->tool.brush_strength_, erase);
    if (painted > 0) {
        if (slot == 0) {
            ctx_->status.setStatus(trf(Str::StatusTerrainMaterialErased, painted));
        } else {
            const std::string id = layers.slots()[static_cast<size_t>(slot)].material_id;
            ctx_->status.setStatus(trf(Str::StatusTerrainMaterialPainted, id.c_str(), painted));
        }
    }
}

void InteractionController::applyTerrainStroke() {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        ctx_->tool.stroke_active_ = false;
        return;
    }
    if (!ctx_->layout.canvas_.contains(m.x, m.y) || !hover_valid_) return;
    if (ctx_->tool.sculpt_mode_ == core::SculptMode::None) {
        ctx_->tool.stroke_active_ = false;
        return;
    }
    if (!ctx_->tool.stroke_active_) {
        ctx_->history.pushUndo(Str::UndoSculpt);
        ctx_->tool.stroke_active_ = true;
        ctx_->tool.flatten_target_ = hover_point_.y;
    }
    core::SculptMode sculpt_mode = ctx_->tool.sculpt_mode_;
    if (ctx_->input.shift) {
        if (sculpt_mode == core::SculptMode::Raise) sculpt_mode = core::SculptMode::Lower;
        else if (sculpt_mode == core::SculptMode::Lower) sculpt_mode = core::SculptMode::Raise;
        else if (sculpt_mode == core::SculptMode::Steepen) sculpt_mode = core::SculptMode::Smooth;
    }
    const float amount = ctx_->tool.brush_strength_ * ctx_->input.delta_time * 6.0f;
    const int changed = ctx_->document.world_.terrain().sculpt(
        hover_point_, ctx_->tool.brush_radius_, amount, sculpt_mode, ctx_->tool.flatten_target_);
    if (changed > 0) {
        ctx_->status.setStatus(trf(Str::StatusSculpt, tr(sculptModeLabel(static_cast<int>(sculpt_mode))), changed,
                                   static_cast<double>(hover_point_.y)));
    }
}

void InteractionController::applyVegetationStroke() {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        ctx_->tool.stroke_active_ = false;
        return;
    }
    if (!ctx_->tool.vegetation_stroke_armed_) return;
    if (!ctx_->layout.canvas_.contains(m.x, m.y) || !hover_valid_) return;
    core::VegetationSystem& vegetation = ctx_->document.world_.vegetation();
    core::VegetationType* type = vegetation.findType(ctx_->tool.vegetation_type_id_);
    if (!type) {
        ctx_->tool.vegetation_paint_ = false;
        ctx_->tool.vegetation_erase_ = false;
        return;
    }
    if (type->meshes.empty()) {
        ctx_->status.setStatusTransient(
            pick("当前植被类型还没有网格体，请先在植被浏览器中添加。",
                 "This vegetation type has no meshes; add one in the Vegetation Browser first."),
            4.0f);
        return;
    }
    const bool erase = ctx_->tool.vegetation_erase_ || ctx_->input.shift;
    if (!ctx_->tool.stroke_active_) {
        ctx_->history.pushUndo(erase ? Str::UndoVegetationErase : Str::UndoVegetationPaint);
        ctx_->tool.stroke_active_ = true;
    }
    const int modified = vegetation.paintWorld(
        ctx_->document.world_.terrain(), hover_point_, ctx_->tool.brush_radius_, ctx_->tool.vegetation_type_id_, erase);
    if (modified <= 0) return;
    if (erase) {
        ctx_->status.setStatusTransient(
            std::string(pick("已移除植被覆盖：", "Vegetation coverage removed: ")) + type->name + pick("（", " (") +
                std::to_string(modified) + pick(" 格）", " cells)"),
            2.5f);
    } else {
        ctx_->status.setStatusTransient(
            std::string(pick("已铺设植被：", "Vegetation painted: ")) + type->name + pick("（", " (") +
                std::to_string(modified) + pick(" 格）", " cells)"),
            2.5f);
    }
}

void InteractionController::applyRegionStroke() {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        ctx_->tool.stroke_active_ = false;
        return;
    }
    if (!ctx_->layout.canvas_.contains(m.x, m.y) || !hover_valid_) return;
    if (!ctx_->tool.stroke_active_) {
        ctx_->history.pushUndo(Str::UndoPaintRegion);
        ctx_->tool.stroke_active_ = true;
    }
    const int region_id = ctx_->input.shift ? 0 : ctx_->tool.active_region_id_;
    const int painted = ctx_->document.world_.regions().paintWorld(
        ctx_->document.world_.terrain(), hover_point_, ctx_->tool.brush_radius_, region_id);
    if (painted > 0) {
        const core::RegionInfo* info = ctx_->document.world_.regions().find(region_id);
        ctx_->status.setStatus(trf(Str::StatusPaint, info ? info->name.c_str() : tr(Str::NameNone), painted));
    }
}

void InteractionController::handleObjectTool() {
    const core::MouseState& m = ctx_->input.mouse;
    const int canvas_x = m.x - ctx_->layout.canvas_.x;
    const int canvas_y = m.y - ctx_->layout.canvas_.y;
    const int light_count = static_cast<int>(ctx_->document.world_.lights().size());
    if (updateActiveDrag(canvas_x, canvas_y, light_count)) return;
    if (!ctx_->layout.canvas_.contains(m.x, m.y)) {
        handleOutsideCanvas();
        return;
    }
    sky_icon_hover_ = ctx_->document.world_.sky().enabled && ctx_->gizmo.hitSkyIcon(canvas_x, canvas_y);
    if (handleSunDirectionInput(canvas_x, canvas_y)) return;
    if (m.left && lightDragging()) {
        updateLightMoveDrag(light_count);
        return;
    }
    if (handleGizmoHoverAndDrag(canvas_x, canvas_y)) return;
    if (m.left_pressed && handlePress(canvas_x, canvas_y, light_count)) return;
    updateObjectDrag();
    resetReleaseState();
}

bool InteractionController::updateActiveDrag(int canvas_x, int canvas_y, int light_count) {
    if (mode_ == InteractionMode::CameraFov) {
        updateCameraFovDrag(canvas_x, canvas_y);
        return true;
    }
    if (mode_ == InteractionMode::LightRadius) {
        updateLightRadiusDrag(canvas_x, canvas_y, light_count);
        return true;
    }
    if (mode_ == InteractionMode::LightDirection) {
        updateLightDirectionDrag(light_count);
        return true;
    }
    return false;
}

void InteractionController::updateLightRadiusDrag(int canvas_x, int canvas_y, int light_count) {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        mode_ = InteractionMode::None;
        light_radius_undo_ = false;
        return;
    }
    if (ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= light_count) return;
    core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(ctx_->selection.selected_light_)];
    const float max_radius = core::maxLightRange(light.type);
    float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
    if (!ctx_->gizmo.lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) return;
    const float dx = static_cast<float>(canvas_x) - cx;
    const float dy = static_cast<float>(canvas_y) - cy;
    const float radius = core::clampf(std::sqrt(dx * dx + dy * dy) / std::max(ppm, 1e-4f), 5.0f, max_radius);
    if (std::fabs(radius - light.radius) <= 0.01f) return;
    if (!light_radius_undo_) {
        ctx_->history.pushUndo(Str::UndoResizeLight);
        light_radius_undo_ = true;
    }
    light.radius = radius;
    ctx_->status.setStatus(trf(Str::StatusLightRadius, ctx_->selection.selected_light_ + 1, static_cast<double>(radius)));
}

void InteractionController::updateLightDirectionDrag(int light_count) {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        mode_ = InteractionMode::None;
        if (!light_direction_drag_moved_) light_axes_hidden_ = true;
        light_direction_drag_moved_ = false;
        light_direction_drag_undo_ = false;
        return;
    }
    const float dx = static_cast<float>(m.x - light_direction_drag_x_);
    const float dy = static_cast<float>(m.y - light_direction_drag_y_);
    if (!light_direction_drag_moved_ && std::fabs(dx) + std::fabs(dy) <= 2.0f) return;
    if (ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= light_count) return;
    core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(ctx_->selection.selected_light_)];
    if (light.type == core::LightType::Point) return;
    if (!light_direction_drag_moved_) {
        if (!light_direction_drag_undo_) {
            ctx_->history.pushUndo(Str::UndoTransformLight);
            light_direction_drag_undo_ = true;
        }
        light_direction_drag_moved_ = true;
    }
    const core::Vec3 forward = core::normalize(ctx_->view.camera_.target - ctx_->view.camera_.position());
    core::Vec3 right = core::cross(forward, core::Vec3(0.0f, 1.0f, 0.0f));
    if (core::length(right) < 1e-4f) right = core::Vec3(1.0f, 0.0f, 0.0f);
    right = core::normalize(right);
    const core::Vec3 up = core::normalize(core::cross(right, forward));
    auto rotateAxis = [](const core::Vec3& v, const core::Vec3& axis, float angle) {
        const float c = std::cos(angle), s = std::sin(angle);
        return v * c + core::cross(axis, v) * s + axis * (core::dot(axis, v) * (1.0f - c));
    };
    const float k = 0.008f;
    core::Vec3 dir = rotateAxis(light_direction_drag_start_, up, -dx * k);
    dir = rotateAxis(dir, right, -dy * k);
    if (core::length(dir) <= 1e-5f) return;
    dir = core::normalize(dir);
    const core::Vec3 old = light.direction;
    light.direction = dir;
    if (core::length(dir - old) > 1e-5f) {
        ctx_->status.setStatus(trf(Str::StatusLightDirection, ctx_->selection.selected_light_ + 1,
                                   static_cast<double>(dir.x), static_cast<double>(dir.y), static_cast<double>(dir.z)));
    }
}

void InteractionController::updateCameraFovDrag(int canvas_x, int canvas_y) {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        mode_ = InteractionMode::None;
        camera_fov_undo_ = false;
        return;
    }
    core::Actor* actor = ctx_->gizmo.selectedRootCameraActor();
    core::CameraComponent* camera = ctx_->gizmo.selectedRootCamera();
    if (!actor || !camera) {
        mode_ = InteractionMode::None;
        return;
    }
    CameraFovHandleScreen info;
    if (!ctx_->gizmo.cameraFovHandleScreen(&info)) {
        mode_ = InteractionMode::None;
        return;
    }
    const float axis_x = info.unit_x - info.center_x;
    const float axis_y = info.unit_y - info.center_y;
    const float axis_len = std::sqrt(axis_x * axis_x + axis_y * axis_y);
    if (axis_len < 1e-3f || camera_fov_drag_start_pixels_ < 1.0f) return;
    const float ux = axis_x / axis_len;
    const float uy = axis_y / axis_len;
    const float current_pixels = (static_cast<float>(canvas_x) - info.center_x) * ux +
                                 (static_cast<float>(canvas_y) - info.center_y) * uy;
    const float tan_half =
        std::clamp(camera_fov_drag_start_tan_ * current_pixels / camera_fov_drag_start_pixels_,
                   std::tan(10.0f * core::kDegToRad * 0.5f), std::tan(170.0f * core::kDegToRad * 0.5f));
    const float fov = 2.0f * std::atan(tan_half) * core::kRadToDeg;
    if (std::fabs(fov - camera->fovDegrees()) <= 0.01f) return;
    if (!camera_fov_undo_) {
        ctx_->history.pushUndo(Str::UndoClassComponentParam);
        camera_fov_undo_ = true;
    }
    camera->setFovDegrees(fov);
    ctx_->status.setStatus(
        formatString(pick("相机 #%d 视场角 %.1f°", "Camera #%d FOV %.1f°"), actor->id(), camera->fovDegrees()));
}

void InteractionController::handleOutsideCanvas() {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        gizmo_drag_axis_ = -1;
        gizmo_drag_direction_ = false;
        if (gizmoDragging()) mode_ = InteractionMode::None;
        ctx_->sun_sky.sun_drag_ring_ = -1;
        ctx_->sun_sky.sun_hover_ring_ = -1;
        if (lightDragging()) mode_ = InteractionMode::None;
        light_drag_undo_ = false;
    }
    if (objectDragging()) mode_ = InteractionMode::None;
    sky_icon_hover_ = false;
}

bool InteractionController::handleSunDirectionInput(int canvas_x, int canvas_y) {
    if (!ctx_->sun_sky.sun_direction_active_) return false;
    const core::MouseState& m = ctx_->input.mouse;
    int ring = -1;
    if (m.left && ctx_->sun_sky.sun_drag_ring_ >= 0) ring = ctx_->sun_sky.sun_drag_ring_;
    else if (!ctx_->gizmo.hitSunRing(canvas_x, canvas_y, &ring)) ring = -1;
    ctx_->sun_sky.sun_hover_ring_ = ring;
    if (m.left_pressed) {
        if (ring >= 0) {
            ctx_->gizmo.beginSunRingDrag(ring, canvas_x, canvas_y);
            return true;
        }
        ctx_->sun_sky.sun_direction_active_ = false;
        ctx_->sun_sky.sun_drag_ring_ = -1;
        ctx_->sun_sky.sun_hover_ring_ = -1;
        return false;
    }
    if (m.left && ctx_->sun_sky.sun_drag_ring_ >= 0) {
        ctx_->gizmo.updateSunRingDrag(canvas_x, canvas_y);
        return true;
    }
    if (!m.left) ctx_->sun_sky.sun_drag_ring_ = -1;
    return true;
}

bool InteractionController::updateLightMoveDrag(int light_count) {
    const core::MouseState& m = ctx_->input.mouse;
    if (mode_ == InteractionMode::LightPress) {
        light_drag_accum_ += std::fabs(static_cast<float>(m.delta_x)) + std::fabs(static_cast<float>(m.delta_y));
        if (light_drag_accum_ > 4.0f) mode_ = InteractionMode::LightMove;
    }
    if (mode_ == InteractionMode::LightMove && hover_valid_ && ctx_->selection.selected_light_ >= 0 &&
        ctx_->selection.selected_light_ < light_count) {
        core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(ctx_->selection.selected_light_)];
        const core::Vec3 target = hover_point_ + light_drag_offset_;
        if (core::length(target - light.position) > 0.01f) {
            if (!light_drag_undo_) {
                ctx_->history.pushUndo(Str::UndoMoveLight);
                light_drag_undo_ = true;
            }
            light.position = target;
            ctx_->status.setStatus(trf(Str::StatusLightMoved, ctx_->selection.selected_light_ + 1,
                                       static_cast<double>(target.x), static_cast<double>(target.y),
                                       static_cast<double>(target.z)));
        }
    }
    return false;
}

bool InteractionController::handleGizmoHoverAndDrag(int canvas_x, int canvas_y) {
    const core::MouseState& m = ctx_->input.mouse;
    gizmo_axis_ = (m.left && gizmo_drag_axis_ >= 0) ? gizmo_drag_axis_ : ctx_->gizmo.pickGizmoAxis(canvas_x, canvas_y);
    if (m.left && (gizmoDragging() || gizmo_drag_axis_ >= 0)) {
        ctx_->gizmo.updateGizmoDrag(canvas_x, canvas_y);
        return true;
    }
    return false;
}

bool InteractionController::handlePress(int canvas_x, int canvas_y, int light_count) {
    if (handleSkyIconClick(canvas_x, canvas_y)) return true;
    if (handleSunHandleClick(canvas_x, canvas_y)) return true;
    if (handleLightDirectionHandleClick(canvas_x, canvas_y, light_count)) return true;
    if (handleCameraFovHandleClick(canvas_x, canvas_y)) return true;
    if (handleGizmoClick(canvas_x, canvas_y)) return true;
    if (handleLightRangeHandleClick(canvas_x, canvas_y, light_count)) return true;
    if (handleShiftAddLight(light_count)) return true;
    handlePickOrPlaceClick(canvas_x, canvas_y, light_count);
    return true;
}

bool InteractionController::handleSkyIconClick(int canvas_x, int canvas_y) {
    if (!ctx_->document.world_.sky().enabled || !ctx_->gizmo.hitSkyIcon(canvas_x, canvas_y)) return false;
    ctx_->selection.selectSky();
    ctx_->sun_sky.sun_direction_active_ = false;
    ctx_->sun_sky.sun_drag_ring_ = -1;
    ctx_->sun_sky.sun_hover_ring_ = -1;
    light_axes_hidden_ = false;
    mode_ = InteractionMode::None;
    ctx_->tool.object_category_ = ObjectCategory::Light;
    ctx_->dock.openParamPanel();
    ctx_->status.setStatus(tr(Str::StatusSkySelected));
    return true;
}

bool InteractionController::handleSunHandleClick(int canvas_x, int canvas_y) {
    if (!ctx_->view.show_light_gizmos_ || !ctx_->document.world_.sun().enabled) return false;
    float shx = 0.0f, shy = 0.0f;
    bool hit_sun = false;
    if (ctx_->gizmo.sunDirectionHandleScreen(&shx, &shy)) {
        const float dx = static_cast<float>(canvas_x) - shx;
        const float dy = static_cast<float>(canvas_y) - shy;
        hit_sun = dx * dx + dy * dy <= 14.0f * 14.0f;
    }
    float icx = 0.0f, icy = 0.0f;
    if (!hit_sun && ctx_->picker.projectToCanvas(ctx_->gizmo.sunIconCenter(), &icx, &icy)) {
        const float dx = static_cast<float>(canvas_x) - icx;
        const float dy = static_cast<float>(canvas_y) - icy;
        hit_sun = dx * dx + dy * dy <= 60.0f * 60.0f;
    }
    if (!hit_sun) return false;
    ctx_->selection.selectSun();
    ctx_->sun_sky.sun_direction_active_ = true;
    light_axes_hidden_ = false;
    mode_ = InteractionMode::None;
    ctx_->tool.object_category_ = ObjectCategory::Light;
    ctx_->dock.openParamPanel();
    const core::Vec3 dir = core::axisVectorFromInternal(ctx_->document.axisMode(),
                                                        ctx_->document.world_.sun().direction);
    ctx_->status.setStatus(trf(Str::StatusSunDirection, static_cast<double>(dir.x), static_cast<double>(dir.y),
                               static_cast<double>(dir.z)));
    return true;
}

bool InteractionController::handleLightDirectionHandleClick(int canvas_x, int canvas_y, int light_count) {
    if (light_axes_hidden_ || ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= light_count) {
        return false;
    }
    const core::MouseState& m = ctx_->input.mouse;
    float hx = 0.0f, hy = 0.0f;
    if (!ctx_->gizmo.lightDirectionHandleScreen(&hx, &hy)) return false;
    const float dx = static_cast<float>(canvas_x) - hx;
    const float dy = static_cast<float>(canvas_y) - hy;
    if (dx * dx + dy * dy > 14.0f * 14.0f) return false;
    const core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(ctx_->selection.selected_light_)];
    if (light.type == core::LightType::Point) {
        light_axes_hidden_ = true;
        return true;
    }
    mode_ = InteractionMode::LightDirection;
    light_direction_drag_moved_ = false;
    light_direction_drag_undo_ = false;
    light_direction_drag_x_ = m.x;
    light_direction_drag_y_ = m.y;
    light_direction_drag_start_ = light.direction;
    return true;
}

bool InteractionController::handleCameraFovHandleClick(int canvas_x, int canvas_y) {
    core::Actor* actor = ctx_->gizmo.selectedRootCameraActor();
    core::CameraComponent* camera = ctx_->gizmo.selectedRootCamera();
    if (!actor || !camera) return false;
    CameraFovHandleScreen info;
    if (!ctx_->gizmo.cameraFovHandleScreen(&info)) return false;
    const float dx = static_cast<float>(canvas_x) - info.handle_x;
    const float dy = static_cast<float>(canvas_y) - info.handle_y;
    if (dx * dx + dy * dy > 14.0f * 14.0f) return false;
    const float axis_x = info.unit_x - info.center_x;
    const float axis_y = info.unit_y - info.center_y;
    const float axis_len = std::sqrt(axis_x * axis_x + axis_y * axis_y);
    if (axis_len < 1e-3f) return false;
    const float ux = axis_x / axis_len;
    const float uy = axis_y / axis_len;
    const float start_pixels =
        (info.handle_x - info.center_x) * ux + (info.handle_y - info.center_y) * uy;
    if (start_pixels < 1.0f) return false;
    camera_fov_drag_start_tan_ = std::tan(std::clamp(camera->fovDegrees(), 10.0f, 170.0f) * core::kDegToRad * 0.5f);
    camera_fov_drag_start_pixels_ = start_pixels;
    camera_fov_undo_ = false;
    mode_ = InteractionMode::CameraFov;
    return true;
}

bool InteractionController::handleGizmoClick(int canvas_x, int canvas_y) {
    const int axis = ctx_->gizmo.pickGizmoAxis(canvas_x, canvas_y);
    if (axis < 0) return false;
    ctx_->gizmo.beginGizmoDrag(axis, canvas_x, canvas_y);
    if (gizmo_drag_axis_ >= 0) mode_ = InteractionMode::GizmoDrag;
    ctx_->status.setStatus(tr(Str::HintGizmo));
    return true;
}

bool InteractionController::handleLightRangeHandleClick(int canvas_x, int canvas_y, int light_count) {
    if (ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= light_count) return false;
    float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
    if (!ctx_->gizmo.lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) return false;
    const float dx = static_cast<float>(canvas_x) - hx;
    const float dy = static_cast<float>(canvas_y) - hy;
    if (dx * dx + dy * dy > 14.0f * 14.0f) return false;
    mode_ = InteractionMode::LightRadius;
    light_radius_undo_ = false;
    return true;
}

bool InteractionController::handleShiftAddLight(int light_count) {
    if (!ctx_->input.shift || !hover_valid_ || ctx_->placement.place_enabled_) return false;
    ctx_->history.pushUndo(Str::UndoAddLight);
    ctx_->document.world_.addLight(ctx_->placement.place_light_type_, ctx_->overlay.lightPlacementPosition());
    ctx_->selection.selectLight(light_count);
    ctx_->sun_sky.sun_direction_active_ = false;
    ctx_->tool.object_category_ = ObjectCategory::Light;
    ctx_->dock.openParamPanel();
    light_axes_hidden_ = false;
    if (ctx_->tool.transform_mode_ == TransformMode::Scale) ctx_->tool.transform_mode_ = TransformMode::Move;
    mode_ = InteractionMode::None;
    ctx_->status.setStatus(trf(Str::StatusLightAdded, ctx_->selection.selected_light_ + 1));
    return true;
}

bool InteractionController::handlePickOrPlaceClick(int canvas_x, int canvas_y, int light_count) {
    int picked_light = -1;
    if (ctx_->picker.pickLight(canvas_x, canvas_y, &picked_light)) {
        ctx_->selection.selectLight(picked_light);
        ctx_->sun_sky.sun_direction_active_ = false;
        ctx_->sun_sky.sun_drag_ring_ = -1;
        ctx_->sun_sky.sun_hover_ring_ = -1;
        ctx_->tool.object_category_ = ObjectCategory::Light;
        ctx_->dock.openParamPanel();
        light_axes_hidden_ = false;
        if (ctx_->tool.transform_mode_ == TransformMode::Scale) ctx_->tool.transform_mode_ = TransformMode::Move;
        mode_ = InteractionMode::LightPress;
        light_drag_undo_ = false;
        light_drag_accum_ = 0.0f;
        const core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(picked_light)];
        light_drag_offset_ = hover_valid_ ? (light.position - hover_point_)
                                          : core::Vec3(0.0f, std::max(6.0f, light.position.y), 0.0f);
        ctx_->status.setStatus(trf(Str::StatusLightSelected, picked_light + 1));
        return true;
    }
    int picked = 0;
    if (ctx_->picker.pickObject(canvas_x, canvas_y, &picked)) {
        ctx_->selection.selectObject(picked);
        ctx_->sun_sky.sun_direction_active_ = false;
        ctx_->sun_sky.sun_drag_ring_ = -1;
        ctx_->sun_sky.sun_hover_ring_ = -1;
        light_axes_hidden_ = false;
        if (ctx_->tool.object_category_ == ObjectCategory::Light) ctx_->tool.object_category_ = ObjectCategory::Basic;
        ctx_->dock.openParamPanel();
        core::Actor* obj = ctx_->document.world_.findActor(picked);
        if (obj && hover_valid_) {
            mode_ = InteractionMode::ObjectDrag;
            drag_start_object_pos_ = obj->position();
            drag_start_hit_ = hover_point_;
        }
        ctx_->status.setStatus(trf(Str::StatusObjectSelected, picked));
        return true;
    }
    if (hover_valid_ && ctx_->placement.place_enabled_ && ctx_->placement.placeAtHover(0, true)) {
        return true;
    }
    clearSelectionOnEmptyClick();
    return false;
}

void InteractionController::clearSelectionOnEmptyClick() {
    ctx_->selection.clear();
    ctx_->sun_sky.sun_direction_active_ = false;
    ctx_->sun_sky.sun_drag_ring_ = -1;
    ctx_->sun_sky.sun_hover_ring_ = -1;
    light_axes_hidden_ = false;
    if (objectDragging()) mode_ = InteractionMode::None;
    if (ctx_->placement.place_enabled_) {
        ctx_->placement.cancelPlacement();
        ctx_->status.setStatus(tr(Str::StatusPlacementCancelled));
    }
}

void InteractionController::updateObjectDrag() {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left || !objectDragging()) return;
    core::Actor* obj = ctx_->document.world_.findActor(ctx_->selection.selected_object_id_);
    if (!obj || !hover_valid_) return;
    const core::Vec3 delta = hover_point_ - drag_start_hit_;
    obj->setPosition(drag_start_object_pos_ + core::Vec3(delta.x, 0.0f, delta.z));
}

void InteractionController::resetReleaseState() {
    if (ctx_->input.mouse.left) return;
    if (mode_ != InteractionMode::LightRadius && mode_ != InteractionMode::LightDirection) {
        mode_ = InteractionMode::None;
    }
    camera_fov_undo_ = false;
    gizmo_drag_axis_ = -1;
    gizmo_drag_direction_ = false;
    gizmo_drag_undo_ = false;
    light_drag_undo_ = false;
}

void InteractionController::deleteSelectedObject() {
    if (ctx_->selection.selected_object_id_ == 0) return;
    ctx_->history.pushUndo(Str::UndoDeleteObject);
    ctx_->document.world_.removeActor(ctx_->selection.selected_object_id_);
    ctx_->selection.selected_object_id_ = 0;
    ctx_->status.setStatus(tr(Str::StatusObjectDeleted));
}

void InteractionController::deleteSelectedLight() {
    if (ctx_->selection.selected_light_ < 0 ||
        ctx_->selection.selected_light_ >= static_cast<int>(ctx_->document.world_.lights().size())) {
        return;
    }
    ctx_->history.pushUndo(Str::UndoDeleteLight);
    ctx_->document.world_.removeLight(ctx_->selection.selected_light_);
    ctx_->selection.selected_light_ = -1;
    light_axes_hidden_ = false;
    ctx_->status.setStatus(tr(Str::StatusLightDeleted));
}

}  // namespace editor
}  // namespace cec
