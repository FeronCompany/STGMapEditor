#include "panels/CanvasOverlayPanel.h"

#include <memory>
#include <string>

#include "app/EditorApp.h"
#include "app/EditorFormat.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

CanvasOverlayPanel::CanvasOverlayPanel(EditorApp* app) : app_(app) {
    hint_badge_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        ui.fill(badge_x_, badge_y_, badge_w_, badge_h_, theme::palette().canvas_badge_bg);
    })));
    hint_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    cursor_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    warning_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    screen_log_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (app_->run_mode_ != EditorApp::RunMode::Test || app_->screen_logs_.empty()) return;
        int log_y = app_->canvas_.y + 12;
        for (const EditorApp::ScreenLogEntry& entry : app_->screen_logs_) {
            const Rgba color = app_->screenLogColor(entry.level);
            const int text_w = ui.textWidth(entry.text.c_str(), 13);
            ui.fill(app_->canvas_.x + 12, log_y, text_w + 22, 22, theme::palette().canvas_badge_bg);
            ui.fill(app_->canvas_.x + 12, log_y, 3, 22, color);
            ui.text(app_->canvas_.x + 23, log_y + 3, entry.text.c_str(), color, 13);
            log_y += 24;
        }
    })));
    speed_badge_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        const EditorApp::Rect& r = app_->camera_speed_rect_;
        ui.fill(r.x, r.y, r.w, r.h, theme::palette().canvas_badge_bg);
        ui.stroke(r.x, r.y, r.w, r.h, theme::palette().panel_border);
        // 摄像机图标：机身 + 右侧梯形镜头，位于滑条左侧。
        const Rgba icon_color = theme::palette().text_dim;
        const int ix = r.x + 10;
        const int iy = r.y + (r.h - 12) / 2;
        ui.roundedRect(ix, iy, 13, 12, 2, icon_color);
        for (int c = 0; c < 7; ++c) {
            const int h = 12 - c;
            ui.fill(ix + 13 + c, iy + (c + 1) / 2, 1, h, icon_color);
        }
    })));
    camera_speed_slider_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&app_->camera_move_speed_, 0.1f, 50.0f)));
    camera_speed_slider_->setLabel(tr(Str::SliderCameraSpeed));
    camera_speed_slider_->setSuffix("x");
    camera_speed_slider_->setLogScale(true);
    gizmo_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (app_->tool_ == ToolMode::Object && app_->show_light_gizmos_) {
            float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
            if (app_->lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) {
                const int sx = app_->canvas_.x + static_cast<int>(hx + 0.5f);
                const int sy = app_->canvas_.y + static_cast<int>(hy + 0.5f);
                const core::MouseState& m = app_->input_.mouse;
                const float dx = static_cast<float>(m.x - sx);
                const float dy = static_cast<float>(m.y - sy);
                const bool hot = (dx * dx + dy * dy <= 12.0f * 12.0f) || app_->dragging_light_radius_;
                ui.fill(sx - 6, sy - 6, 12, 12, theme::palette().light_handle_bg);
                ui.stroke(sx - 6, sy - 6, 12, 12, hot ? theme::palette().accent : theme::palette().light_handle_ring);
                ui.fill(sx - 2, sy - 2, 4, 4, theme::palette().light_handle_fill);
            }
            float dhx = 0.0f, dhy = 0.0f;
            if (!app_->light_axes_hidden_ && app_->lightDirectionHandleScreen(&dhx, &dhy)) {
                const int dx_px = app_->canvas_.x + static_cast<int>(dhx + 0.5f);
                const int dy_px = app_->canvas_.y + static_cast<int>(dhy + 0.5f);
                const core::MouseState& m = app_->input_.mouse;
                const float mx = static_cast<float>(m.x - dx_px);
                const float my = static_cast<float>(m.y - dy_px);
                const bool hot = (mx * mx + my * my <= 14.0f * 14.0f);
                ui.fill(dx_px - 6, dy_px - 6, 12, 12, theme::palette().light_handle_bg);
                ui.stroke(dx_px - 6, dy_px - 6, 12, 12, hot ? theme::palette().accent : theme::palette().accent_soft);
                ui.fill(dx_px - 2, dy_px - 2, 4, 4, theme::palette().accent);
            }
            // 未布置太阳时不显示太阳方向手柄与旋转线滑块。
            if (app_->world_.sun().enabled) {
                float shx = 0.0f, shy = 0.0f;
                if (app_->sunDirectionHandleScreen(&shx, &shy)) {
                    const int sx = app_->canvas_.x + static_cast<int>(shx + 0.5f);
                    const int sy = app_->canvas_.y + static_cast<int>(shy + 0.5f);
                    const core::MouseState& m = app_->input_.mouse;
                    const float mx = static_cast<float>(m.x - sx);
                    const float my = static_cast<float>(m.y - sy);
                    const bool hot = (mx * mx + my * my <= 14.0f * 14.0f);
                    ui.fill(sx - 6, sy - 6, 12, 12, theme::palette().light_handle_bg);
                    ui.stroke(sx - 6, sy - 6, 12, 12,
                              (app_->sun_direction_active_ || hot) ? theme::palette().accent
                                                                   : theme::palette().accent_soft);
                    ui.fill(sx - 2, sy - 2, 4, 4, theme::palette().accent);
                }
                if (app_->sun_direction_active_) {
                    float nhx = 0.0f, nhy = 0.0f;
                    if (app_->projectToCanvas(app_->sunNorthSouthKnobWorld(), &nhx, &nhy)) {
                        const int nx = app_->canvas_.x + static_cast<int>(nhx + 0.5f);
                        const int ny = app_->canvas_.y + static_cast<int>(nhy + 0.5f);
                        const core::MouseState& m = app_->input_.mouse;
                        const float mx = static_cast<float>(m.x - nx);
                        const float my = static_cast<float>(m.y - ny);
                        const bool hot = (mx * mx + my * my <= 14.0f * 14.0f) || app_->sun_drag_ring_ == 1 ||
                                         app_->sun_hover_ring_ == 1;
                        ui.fill(nx - 6, ny - 6, 12, 12, theme::palette().light_handle_bg);
                        ui.stroke(nx - 6, ny - 6, 12, 12, hot ? theme::palette().accent : theme::palette().accent_soft);
                        ui.fill(nx - 2, ny - 2, 4, 4, theme::palette().accent);
                    }
                }
            }
        }
        app_->drawAxisIndicator();
    })));
}

void CanvasOverlayPanel::drawSelf(core::Ui& ui) {
    Str hint_id = Str::HintTerrain;
    switch (app_->tool_) {
        case ToolMode::Terrain: hint_id = Str::HintTerrain; break;
        case ToolMode::Region: hint_id = Str::HintRegion; break;
        case ToolMode::Object:
            hint_id = app_->place_enabled_
                          ? (app_->object_category_ == ObjectCategory::Light ? Str::HintPlaceLight : Str::HintObject)
                          : Str::HintObjectIdle;
            break;
    }
    std::string hint = tr(hint_id);
    const auto mode = static_cast<core::RenderMode>(app_->render_mode_);
    if (mode != core::RenderMode::Lit) {
        hint = tr(static_cast<Str>(static_cast<int>(Str::RenderLit) + app_->render_mode_));
        if (!app_->rasterizer_.usingGpu()) {
            hint += std::string(" / CPU: ") + tr(Str::RenderUnavailable);
        } else if (mode == core::RenderMode::LocalVisibility || mode == core::RenderMode::LocalMap) {
            const int index = app_->selected_light_ >= 0 ? app_->selected_light_ : 0;
            hint += " / ";
            const auto& shadows = app_->render_result_.shadows;
            switch (shadows.debug_selection) {
                case core::ShadowSelection::Assigned:
                    hint += trf(Str::RenderLightSlot, index + 1, shadows.debug_slot);
                    break;
                case core::ShadowSelection::Disabled: hint += tr(Str::ShadowDisabled); break;
                case core::ShadowSelection::Invisible: hint += tr(Str::ShadowInvisible); break;
                case core::ShadowSelection::Budget: hint += trf(Str::ShadowBudget, shadows.debug_score); break;
                default: hint += tr(Str::RenderNoSlot); break;
            }
        } else if ((mode >= core::RenderMode::SunVisibility && mode <= core::RenderMode::ShadowFilter) ||
                   (mode >= core::RenderMode::GlobalMap && mode <= core::RenderMode::GroundMap)) {
            if (!app_->render_result_.global_shadow) hint += std::string(" / ") + tr(Str::RenderNoSun);
            else if (!app_->render_result_.ground_shadow) hint += std::string(" / ") + tr(Str::RenderGroundFallback);
        }
    }
    const int tw = ui.textWidth(hint.c_str(), 12);
    const int log_count = app_->run_mode_ == EditorApp::RunMode::Test
                              ? static_cast<int>(app_->screen_logs_.size())
                              : 0;
    badge_x_ = app_->canvas_.x + 12;
    badge_y_ = app_->canvas_.y + 12 + (log_count > 0 ? log_count * 24 + 4 : 0);
    badge_w_ = tw + 20;
    badge_h_ = 24;
    hint_label_->setBounds(app_->canvas_.x + 22, badge_y_ + 6, tw + 20, 0);
    hint_label_->setText(hint);
    hint_label_->setColorOverride(true, theme::palette().canvas_badge_text);

    if (app_->show_render_stats_) {
        const auto& stats = app_->render_result_.profile;
        const std::string gpu = stats.gpu_ms < 0.0 ? tr(Str::RenderUnavailable) : formatString("%.2f ms", stats.gpu_ms);
        std::vector<std::string> lines = {
            trf(Str::RenderTiming, stats.cpu_ms, gpu.c_str()),
            trf(Str::RenderDraws, stats.draws, stats.triangles, stats.instances, stats.lights),
            trf(Str::RenderShadows, stats.sun_maps, stats.local_faces, stats.readback_bytes / 1048576.0),
            trf(Str::ShadowCache, stats.shadows.reused, stats.shadows.redrawn, stats.shadows.cold, stats.shadows.reassigned),
            trf(Str::ShadowDirty, stats.shadows.projection, stats.shadows.geometry, stats.shadows.terrain, stats.shadows.forced)
        };
        if (stats.gpu_ms >= 0.0) {
            const double* times = stats.pass_ms;
            lines.push_back(trf(Str::RenderPasses, times[0], times[1], times[2]));
            lines.push_back(trf(Str::RenderLocalPasses, times[3], times[4], times[5]));
            lines.push_back(formatString("AO/Contact/TAA %.2f / %.2f / %.2f ms  Blur/Resolve %.2f / %.2f ms",
                times[5], times[6], times[7], times[8], times[10]));
        }
        int y = badge_y_ + badge_h_ + 12;
        for (const auto& line : lines) {
            if (y + 20 > app_->canvas_.y + app_->canvas_.h - 28) break;
            if (ui.textWidth(line.c_str(), 12) + 32 > app_->canvas_.w) continue;
            ui.fill(badge_x_, y, ui.textWidth(line.c_str(), 12) + 20, 20, theme::palette().canvas_badge_bg);
            ui.text(badge_x_ + 10, y + 2, line.c_str(), theme::palette().canvas_badge_text, 12);
            y += 20;
        }
    }

    // 视口上方的编辑器相机移动速度滑条（左侧留出摄像机图标位置）。
    const EditorApp::Rect& speed_rect = app_->camera_speed_rect_;
    camera_speed_slider_->setBounds(speed_rect.x + 34, speed_rect.y + 3, speed_rect.w - 42, 28);
    camera_speed_slider_->setLabel(tr(Str::SliderCameraSpeed));
    camera_speed_slider_->setSuffix("x");
    camera_speed_slider_->setRange(0.1f, 50.0f);

    cursor_label_->visible = app_->hover_valid_;
    if (app_->hover_valid_) {
        cursor_label_->setBounds(app_->canvas_.x + 12, app_->canvas_.y + app_->canvas_.h - 26, app_->canvas_.w, 0);
        cursor_label_->setText(trf(Str::CursorPos, static_cast<double>(app_->hover_point_.x),
                                   static_cast<double>(app_->hover_point_.y),
                                   static_cast<double>(app_->hover_point_.z)));
        cursor_label_->setColorOverride(true, theme::palette().canvas_text);
    }

    warning_label_->visible = !app_->show_regions_;
    if (!app_->show_regions_) {
        const char* hidden = tr(Str::RegionsHidden);
        const int hw = ui.textWidth(hidden, 12);
        warning_label_->setBounds(app_->canvas_.x + app_->canvas_.w - hw - 16, app_->canvas_.y + 18, hw + 16, 0);
        warning_label_->setText(hidden);
        warning_label_->setColorOverride(true, theme::palette().warning);
    }
}

}  // namespace editor
}  // namespace cec