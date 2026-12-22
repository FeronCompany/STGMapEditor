#include "editor/EditorContext.h"
#include "editor/EditorInputRouter.h"
#include "i18n/I18n.h"
#include "diagnostics/Log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>

namespace cec {
namespace editor {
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
    }    // 保存快捷键在所有工作台下生效；带 Ctrl/Alt 的保存快捷键在文本编辑中也生效。
    if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::Save, ctx_->input)) {
        const KeyChord save_chord = ctx_->preferences.shortcuts_.get(ShortcutAction::Save);
        if (save_chord.ctrl || save_chord.alt || save_chord.shift || !ctx_->ui.isEditingText()) {
            ctx_->document.saveProject();
            return;
        }
    }
    // 上一个工作台切换快捷键在主工作台与类编辑器工作台都生效。
    if (!ctx_->ui.isEditingText() && ctx_->preferences.shortcuts_.pressed(ShortcutAction::PreviousWorkbench, ctx_->input)) {
        if (ctx_->ui.popupOpen()) {
            ctx_->ui.closePopup();
            ctx_->ui.cancelEditing();
        } else {
            ctx_->workbenches.switchToPreviousWorkbench();
            return;
        }
        return;
    }
    // 撤销快捷键在所有工作台下生效，并共享同一份操作记忆栈。
    if (!ctx_->ui.isEditingText() && ctx_->preferences.shortcuts_.pressed(ShortcutAction::Undo, ctx_->input)) {
        ctx_->history.undo();
        return;
    }
    if (ctx_->workbenches.activeWorkbench() != WorkbenchKind::Main) {
        ctx_->workbenches.handleActiveWorkbenchInput();
        return;
    }
    const core::MouseState& m = ctx_->input.mouse;

    // 左侧面板右边缘拖动：调整宽度（最小 272，最大窗口宽度的一半）。
    const int resize_x0 = ctx_->layout.left_panel_.x + ctx_->layout.left_panel_.w - 5;
    const bool over_resize_handle = m.x >= resize_x0 && m.x < resize_x0 + 10 &&
                                    m.y >= ctx_->layout.left_panel_.y && m.y < ctx_->layout.left_panel_.y + ctx_->layout.left_panel_.h;
    ctx_->dock.left_panel_resize_hover_ = over_resize_handle;
    if (m.left_pressed && over_resize_handle) ctx_->dock.resizing_left_panel_ = true;
    if (!m.left) ctx_->dock.resizing_left_panel_ = false;
    if (ctx_->dock.resizing_left_panel_) {
        const int max_left_w = std::max(272, ctx_->window.width() / 2);
        ctx_->dock.left_panel_width_ = std::clamp(m.x, 272, max_left_w);
        return;
    }

    // 下拉浮层展开时，浮层区域内的点击不能被画布工具吃掉；面板右边缘拖拽区、相机速度滑条同理。
    const bool over_popup = ctx_->ui.popupOpen() && ctx_->ui.popupContains(m.x, m.y);
    const bool over_speed_slider = ctx_->layout.camera_speed_rect_.contains(m.x, m.y);
    const bool over_viewport_menu = ctx_->layout.viewport_menu_rect_.contains(m.x, m.y);
    const bool over_canvas = ctx_->layout.canvas_.contains(m.x, m.y) && !over_popup && !over_resize_handle &&
                             !over_speed_slider && !over_viewport_menu;

    // ---- camera navigation -------------------------------------------------
    // 鼠标消息频率（~125Hz）与渲染帧率不一致，直接用 delta 会在画面上出现一帧大、一帧小的台阶。
    // 这里把增量先累积，再按时间常数摊平到多帧，手感明显更顺。
    const float dt = core::clampf(ctx_->input.delta_time, 0.001f, 0.05f);
    // 正在数值输入框里打字时，屏蔽所有快捷键与相机移动，避免输入 "3" 反而切了工具。
    const bool typing = ctx_->ui.isEditingText();
    // 放置模式下右键结束放置（虚影仍随鼠标显示时），并吞掉本次右键避免顺带转动视角。
    if (m.right_pressed && ctx_->tool.tool_ == ToolMode::Object && ctx_->placement.place_enabled_ && over_canvas && !typing) {
        ctx_->placement.place_enabled_ = false;
        ctx_->view.suppress_right_orbit_ = true;
        ctx_->status.setStatus(tr(Str::StatusPlacementCancelled));
    }
    if (!m.right) ctx_->view.suppress_right_orbit_ = false;
    if (m.right && !ctx_->view.suppress_right_orbit_) {
        ctx_->view.orbit_pending_x_ += static_cast<float>(m.delta_x);
        ctx_->view.orbit_pending_y_ += static_cast<float>(m.delta_y);
        // 类 UE5 运镜：按住右键时方向键转动视角（左右偏航、上下俯仰），Shift 加速。
        // 与鼠标右键拖动共用平滑队列与绕相机自身旋转逻辑，视点位置保持不变。
        if (!typing && !ctx_->input.ctrl && !ctx_->input.alt) {
            const float boost = ctx_->input.shift ? 2.0f : 1.0f;
            const float yaw_px_per_s = 300.0f * boost;    // 300px/s * 0.006 rad/px ≈ 1.8 rad/s
            const float pitch_px_per_s = 240.0f * boost;  // 240px/s * 0.005 rad/px ≈ 1.2 rad/s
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

    // 放置普通物体（基础图元/碰撞体积）时：滚轮旋转朝向，Alt+滚轮缩放尺寸，均不触发相机缩放；
    // Shift+中键拖动仍保留用于快速水平旋转。
    const bool placing_object = ctx_->tool.tool_ == ToolMode::Object && ctx_->placement.place_enabled_ &&
                                ctx_->tool.object_category_ != ObjectCategory::Light && over_canvas && !ctx_->ui.isEditingText();
    const bool place_rotate_mode = placing_object && ctx_->input.shift;
    const bool middle_rotate = place_rotate_mode && m.middle;
    const bool wheel_rotate = placing_object && !ctx_->input.alt && m.wheel != 0;
    const bool wheel_resize = placing_object && ctx_->input.alt && m.wheel != 0;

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

    if (over_canvas && m.wheel != 0 && !wheel_rotate && !wheel_resize) {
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
        const float factor =
            std::pow(detail_placement::kWheelSizeFactor, static_cast<float>(m.wheel));
        ctx_->placement.place_size_ = std::clamp(ctx_->placement.place_size_ * factor, detail_placement::kMinPlaceSize,
                                 detail_placement::kMaxPlaceSize);
        ctx_->status.setStatus(trf(Str::StatusPlaceSize, static_cast<double>(ctx_->placement.place_size_)));
    }

    // 按住 Ctrl 时（如 Ctrl+S 保存）暂时屏蔽 WASD/QE 的相机移动，避免组合键顺带把视角推走。
    if (!typing && !ctx_->input.ctrl) {
        const core::Vec3 view_delta = ctx_->view.camera_.target - ctx_->view.camera_.position();
        core::Vec3 forward_h = view_delta;
        forward_h.y = 0.0f;
        forward_h = core::normalize(forward_h);
        core::Vec3 right = core::normalize(core::cross(forward_h, core::Vec3(0.0f, 1.0f, 0.0f)));
        // 类 UE5 飞行：按住右键时 W/S 沿完整视线方向前进/后退（含俯仰），Shift 加速；
        // 未按右键时保持原来的水平移动行为。
        core::Vec3 forward = forward_h;
        float boost = 1.0f;
        if (m.right) {
            if (core::length(view_delta) > 1e-5f) forward = core::normalize(view_delta);
            if (ctx_->input.shift) boost = 2.5f;
        }
        float speed = ctx_->view.camera_.distance * 0.9f * ctx_->input.delta_time * ctx_->view.camera_move_speed_ * boost;
        core::Vec3 move(0.0f);
        if (ctx_->input.key_down['W']) move += forward;
        if (ctx_->input.key_down['S']) move -= forward;
        if (ctx_->input.key_down['A']) move -= right;
        if (ctx_->input.key_down['D']) move += right;
        if (ctx_->input.key_down['E']) move.y += 1.0f;
        if (ctx_->input.key_down['Q']) move.y -= 1.0f;
        if (core::length(move) > 0.0f) ctx_->view.camera_.target += move * speed;
    }

    // ---- hover picking -----------------------------------------------------
    ctx_->interaction.hover_valid_ = false;
    ctx_->interaction.hover_region_id_ = 0;
    ctx_->interaction.hover_object_id_ = 0;
    if (over_canvas) {
        core::Ray ray = ctx_->view.camera_.rayFromScreen(m.x - ctx_->layout.canvas_.x, m.y - ctx_->layout.canvas_.y);
        ctx_->interaction.hover_valid_ = ctx_->document.world_.terrain().raycast(ray, &ctx_->interaction.hover_point_);
        if (ctx_->interaction.hover_valid_ && ctx_->view.show_regions_) {
            const core::Terrain& terrain = ctx_->document.world_.terrain();
            const int cx = static_cast<int>(std::floor((ctx_->interaction.hover_point_.x + terrain.sizeX() * 0.5f) / terrain.cellSize()));
            const int cz = static_cast<int>(std::floor((ctx_->interaction.hover_point_.z + terrain.sizeZ() * 0.5f) / terrain.cellSize()));
            ctx_->interaction.hover_region_id_ = ctx_->document.world_.regions().regionAt(cx, cz);
        }
        if (!m.left && !m.right && !m.middle) {
            ctx_->interaction.hover_object_id_ = ctx_->interaction.pickHoverObject(m.x - ctx_->layout.canvas_.x, m.y - ctx_->layout.canvas_.y);
        }
    }

    // ---- shortcuts ---------------------------------------------------------
    if (!typing) {
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::ToolTerrain, ctx_->input)) ctx_->dock.openDockPanel(ToolMode::Terrain);
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::ToolRegion, ctx_->input)) ctx_->dock.openDockPanel(ToolMode::Region);
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::ToolObject, ctx_->input)) ctx_->dock.openDockPanel(ToolMode::Object);
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::ToggleRegions, ctx_->input)) ctx_->view.show_regions_ = !ctx_->view.show_regions_;
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::ToggleLightGizmos, ctx_->input)) ctx_->view.show_light_gizmos_ = !ctx_->view.show_light_gizmos_;
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::ToggleContours, ctx_->input)) ctx_->view.show_contours_ = !ctx_->view.show_contours_;
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::BrushShrink, ctx_->input)) ctx_->tool.brush_radius_ = std::max(2.0f, ctx_->tool.brush_radius_ - 3.0f);
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::BrushGrow, ctx_->input)) ctx_->tool.brush_radius_ = std::min(120.0f, ctx_->tool.brush_radius_ + 3.0f);
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::Focus, ctx_->input) && ctx_->interaction.hover_valid_) ctx_->view.camera_.focus(ctx_->interaction.hover_point_, ctx_->view.camera_.distance);
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::Screenshot, ctx_->input)) ctx_->view.pending_screenshot_ = "screenshot.png";
        if (ctx_->preferences.shortcuts_.pressed(ShortcutAction::ToggleLanguage, ctx_->input)) {
            const int count = languageCount();
            if (count > 0) {
                setLanguageByIndex((currentLanguageIndex() + 1) % count);
                ctx_->preferences.applyLanguage();
            }
        }
    }

    if (!typing && ctx_->preferences.shortcuts_.pressed(ShortcutAction::Load, ctx_->input)) ctx_->dialogs.openProject(ProjectDialogMode::Load);

    if (!typing && ctx_->preferences.shortcuts_.pressed(ShortcutAction::Delete, ctx_->input)) {
        if (ctx_->tool.tool_ == ToolMode::Object && ctx_->selection.selected_light_ >= 0) {
            ctx_->interaction.deleteSelectedLight();
        } else if (ctx_->tool.tool_ == ToolMode::Object && ctx_->selection.selected_object_id_ != 0) {
            ctx_->interaction.deleteSelectedObject();
        } else if (ctx_->tool.tool_ == ToolMode::Object && ctx_->selection.sun_selected_) {
            ctx_->sun_sky.deleteSun();
        } else if (ctx_->tool.tool_ == ToolMode::Object && ctx_->selection.sky_selected_) {
            ctx_->sun_sky.deleteSky();
        }
    }

    // ---- active tool -------------------------------------------------------
    if (!over_popup && !typing) {
        switch (ctx_->tool.tool_) {
            case ToolMode::Terrain: ctx_->interaction.applyTerrainStroke(); break;
            case ToolMode::Region: ctx_->interaction.applyRegionStroke(); break;
            case ToolMode::Object: ctx_->interaction.handleObjectTool(); break;
        }
    }
}

void EditorInputRouter::drainSmoothed(float dt, float* pending_x, float* pending_y, float* out_x, float* out_y) {
    *out_x = 0.0f;
    *out_y = 0.0f;
    if (*pending_x == 0.0f && *pending_y == 0.0f) return;

    // 时间常数 30ms：约 3~4 帧内吃掉一笔增量，既跟手又看不出台阶。
    const float alpha = 1.0f - std::exp(-dt / 0.030f);
    *out_x = *pending_x * alpha;
    *out_y = *pending_y * alpha;
    *pending_x -= *out_x;
    *pending_y -= *out_y;

    // 残余小于 0.02 像素就丢弃，避免永远收敛不了的无穷小残留。
    if (std::fabs(*pending_x) < 0.02f) *pending_x = 0.0f;
    if (std::fabs(*pending_y) < 0.02f) *pending_y = 0.0f;
}
}  // namespace editor
}  // namespace cec