#include "panels/CanvasOverlayPanel.h"

#include <cmath>
#include <memory>
#include <string>

#include "app/EditorApp.h"
#include "app/EditorFormat.h"
#include "ui/Theme.h"
#include "ui/ViewportWidgets.h"

namespace cec {
namespace editor {

namespace detail_canvasoverlay {
constexpr int kCameraSpeedSliderId = 1500001;

constexpr float kSunIconScale = 4.0f;
constexpr float kSunIconHitRadius = 60.0f;

// 光源类型 UI 图标：以 (cx, cy) 为中心绘制带底圆徽章的矢量图标。
void drawLightTypeGlyph(core::Ui& ui, core::LightType type, int cx, int cy, const core::Rgba& color) {
    switch (type) {
        case core::LightType::Point: {
            ui.disk(cx, cy, 3, color);
            for (int i = 0; i < 8; ++i) {
                const float angle = 6.2831853f * static_cast<float>(i) / 8.0f;
                const float dx = std::cos(angle);
                const float dy = std::sin(angle);
                const bool major = (i % 2 == 0);
                const float inner = major ? 5.5f : 5.0f;
                const float outer = major ? 9.0f : 7.5f;
                ui.lineThick(static_cast<float>(cx) + dx * inner, static_cast<float>(cy) + dy * inner,
                             static_cast<float>(cx) + dx * outer, static_cast<float>(cy) + dy * outer, color,
                             major ? 2 : 1);
            }
            break;
        }
        case core::LightType::Spot:
            ui.disk(cx - 5, cy, 3, color);
            ui.lineThick(static_cast<float>(cx - 4), static_cast<float>(cy), static_cast<float>(cx + 8),
                         static_cast<float>(cy - 6), color, 2);
            ui.lineThick(static_cast<float>(cx - 4), static_cast<float>(cy), static_cast<float>(cx + 8),
                         static_cast<float>(cy + 6), color, 2);
            ui.lineThick(static_cast<float>(cx + 8), static_cast<float>(cy - 6), static_cast<float>(cx + 8),
                         static_cast<float>(cy + 6), color, 2);
            break;
        case core::LightType::Directional:
            for (int row = -1; row <= 1; ++row) {
                const int yy = cy + row * 6;
                ui.lineThick(static_cast<float>(cx - 8), static_cast<float>(yy), static_cast<float>(cx + 7),
                             static_cast<float>(yy), color, 2);
                ui.lineThick(static_cast<float>(cx + 7), static_cast<float>(yy), static_cast<float>(cx + 3),
                             static_cast<float>(yy - 3), color, 2);
                ui.lineThick(static_cast<float>(cx + 7), static_cast<float>(yy), static_cast<float>(cx + 3),
                             static_cast<float>(yy + 3), color, 2);
            }
            break;
    }
}

void drawLightIconBadge(core::Ui& ui, core::LightType type, int cx, int cy, bool selected, bool hot,
                        float alpha_scale = 1.0f) {
    const auto alpha = [&](int a) { return static_cast<unsigned char>(core::clampf(a * alpha_scale, 0.0f, 255.0f)); };
    const core::Rgba border = selected ? core::rgba(255, 205, 80, alpha(235))
                                       : (hot ? theme::palette().accent : theme::palette().light_handle_ring);
    const core::Rgba bg = theme::palette().light_handle_bg;
    const core::Rgba glyph = selected ? core::rgba(255, 220, 110, alpha(255))
                                      : core::rgba(245, 248, 255, alpha(245));
    ui.disk(cx, cy, 15, core::rgba(14, 18, 24, alpha(200)));
    ui.disk(cx, cy, 13, core::rgba(bg.r, bg.g, bg.b, alpha(235)));
    ui.circle(cx, cy, 14, border);
    drawLightTypeGlyph(ui, type, cx, cy, glyph);
}
}  // namespace detail_canvasoverlay
using namespace detail_canvasoverlay;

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
    // 视口显示内容多选下拉菜单：碰撞体 / 物体轮廓线。
    viewport_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    viewport_menu_->setOnSelect([this](int index) {
        if (index == 0) app_->show_colliders_ = !app_->show_colliders_;
        else if (index == 1) app_->show_object_outlines_ = !app_->show_object_outlines_;
        else if (index == 2) app_->show_contours_ = !app_->show_contours_;
        app_->saveSettings();
    });
    // 太阳图标：纯 2D UI 图标（圆盘 + 放射光线），不再使用 3D 球体网格；
    // 同时绘制从太阳图标到太阳方向手柄的连线。
    sun_icon_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (!app_->show_light_gizmos_ || !app_->world_.sun().enabled) return;
        float sx = 0.0f, sy = 0.0f;
        if (!app_->projectToCanvas(app_->sunIconCenter(), &sx, &sy)) return;
        const int cx = app_->canvas_.x + static_cast<int>(sx + 0.5f);
        const int cy = app_->canvas_.y + static_cast<int>(sy + 0.5f);
        const int cull = static_cast<int>(kSunIconHitRadius) + 4;
        if (cx < app_->canvas_.x - cull || cy < app_->canvas_.y - cull ||
            cx > app_->canvas_.x + app_->canvas_.w + cull || cy > app_->canvas_.y + app_->canvas_.h + cull) {
            return;
        }
        float hx = 0.0f, hy = 0.0f;
        if (app_->sunDirectionHandleScreen(&hx, &hy)) {
            const int hsx = app_->canvas_.x + static_cast<int>(hx + 0.5f);
            const int hsy = app_->canvas_.y + static_cast<int>(hy + 0.5f);
            ui.lineThick(static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(hsx),
                         static_cast<float>(hsy),
                         core::rgba(255, 202, 74, app_->sun_direction_active_ ? 235 : 130), 3);
        }
        const float mdx = static_cast<float>(app_->input_.mouse.x - cx);
        const float mdy = static_cast<float>(app_->input_.mouse.y - cy);
        const bool hot = app_->sun_selected_ || app_->sun_direction_active_ ||
                         (mdx * mdx + mdy * mdy <= kSunIconHitRadius * kSunIconHitRadius);
        const core::Rgba outline = core::rgba(40, 30, 10, 225);
        const core::Rgba fill = core::rgba(255, 208, 74, 255);
        const core::Rgba ray = core::rgba(255, 198, 64, 245);
        const float s = kSunIconScale;
        for (int i = 0; i < 8; ++i) {
            const float angle = 6.2831853f * static_cast<float>(i) / 8.0f;
            const float dx = std::cos(angle);
            const float dy = std::sin(angle);
            const bool major = (i % 2 == 0);
            const float inner = (major ? 9.5f : 9.0f) * s;
            const float outer = (major ? 14.0f : 12.0f) * s;
            ui.lineThick(static_cast<float>(cx) + dx * inner, static_cast<float>(cy) + dy * inner,
                         static_cast<float>(cx) + dx * outer, static_cast<float>(cy) + dy * outer, ray,
                         major ? 4 : 2);
        }
        ui.disk(cx, cy, static_cast<int>(7.0f * s), outline);
        ui.disk(cx, cy, static_cast<int>(5.0f * s), fill);
        if (hot) {
            ui.circle(cx, cy, static_cast<int>(15.0f * s), theme::palette().accent);
        }
        ui.blockRect(cx - cull, cy - cull, cull * 2, cull * 2);
    })));

    // 点光源 / 圆锥光源 / 定向光源图标：与太阳图标一致的 2D UI 图标，不再使用 3D 球体/圆柱模型。
    light_icon_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (!app_->show_light_gizmos_) return;
        const auto& lights = app_->world_.lights();
        for (int i = 0; i < static_cast<int>(lights.size()); ++i) {
            const core::Light& light = lights[static_cast<size_t>(i)];
            float sx = 0.0f, sy = 0.0f;
            if (!app_->projectToCanvas(light.position, &sx, &sy)) continue;
            const int cx = app_->canvas_.x + static_cast<int>(sx + 0.5f);
            const int cy = app_->canvas_.y + static_cast<int>(sy + 0.5f);
            if (cx < app_->canvas_.x - 18 || cy < app_->canvas_.y - 18 ||
                cx > app_->canvas_.x + app_->canvas_.w + 18 || cy > app_->canvas_.y + app_->canvas_.h + 18) {
                continue;
            }
            const float mdx = static_cast<float>(app_->input_.mouse.x - cx);
            const float mdy = static_cast<float>(app_->input_.mouse.y - cy);
            const bool selected = i == app_->selected_light_;
            const bool hot = selected || (mdx * mdx + mdy * mdy <= 16.0f * 16.0f) ||
                             app_->dragging_light_radius_;
            drawLightIconBadge(ui, light.type, cx, cy, selected, hot);
        }
        // 放置预览：光源放置模式下在地面落点上方绘制对应类型的 UI 图标。
        if (app_->tool_ == ToolMode::Object && app_->place_enabled_ &&
            app_->object_category_ == ObjectCategory::Light && app_->hover_valid_) {
            float sx = 0.0f, sy = 0.0f;
            if (app_->projectToCanvas(app_->lightPlacementPosition(), &sx, &sy)) {
                const int cx = app_->canvas_.x + static_cast<int>(sx + 0.5f);
                const int cy = app_->canvas_.y + static_cast<int>(sy + 0.5f);
                drawLightIconBadge(ui, app_->place_light_type_, cx, cy, false, true, 0.55f);
            }
        }
    })));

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

    // 视口上方的编辑器相机移动速度滑条（共用 HUD 控件实现）。
    const EditorApp::Rect& speed_rect = app_->camera_speed_rect_;
    drawCameraSpeedControl(ui, detail_canvasoverlay::kCameraSpeedSliderId, speed_rect.x, speed_rect.y, speed_rect.w,
                           speed_rect.h, &app_->camera_move_speed_, tr(Str::SliderCameraSpeed));

    // 相机速度滑条右侧的视口显示内容下拉框（多选：碰撞体 / 物体轮廓线）。
    const EditorApp::Rect& menu_rect = app_->viewport_menu_rect_;
    viewport_menu_items_[0] = tr(Str::ViewportShowColliders);
    viewport_menu_items_[1] = tr(Str::ViewportShowOutlines);
    viewport_menu_items_[2] = tr(Str::ViewportShowMapGrid);
    viewport_menu_ptrs_[0] = viewport_menu_items_[0].c_str();
    viewport_menu_ptrs_[1] = viewport_menu_items_[1].c_str();
    viewport_menu_ptrs_[2] = viewport_menu_items_[2].c_str();
    viewport_menu_checked_[0] = app_->show_colliders_;
    viewport_menu_checked_[1] = app_->show_object_outlines_;
    viewport_menu_checked_[2] = app_->show_contours_;
    viewport_menu_->setItems(viewport_menu_ptrs_, viewport_menu_checked_, 3);
    viewport_menu_->setLabel(tr(Str::ViewportShowMenu));
    viewport_menu_->setBounds(menu_rect.x, menu_rect.y + 4, menu_rect.w, 26);

    cursor_label_->visible = app_->hover_valid_;
    if (app_->hover_valid_) {
        const core::Vec3 user_hover = core::axisVectorFromInternal(app_->axisMode(), app_->hover_point_);
        cursor_label_->setBounds(app_->canvas_.x + 12, app_->canvas_.y + app_->canvas_.h - 26, app_->canvas_.w, 0);
        cursor_label_->setText(trf(Str::CursorPos, static_cast<double>(user_hover.x),
                                   static_cast<double>(user_hover.y), static_cast<double>(user_hover.z)));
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