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
                    float ehx = 0.0f, ehy = 0.0f;
                    if (app_->projectToCanvas(app_->sunElevationKnobWorld(), &ehx, &ehy)) {
                        const int ex = app_->canvas_.x + static_cast<int>(ehx + 0.5f);
                        const int ey = app_->canvas_.y + static_cast<int>(ehy + 0.5f);
                        const core::MouseState& m = app_->input_.mouse;
                        const float mx = static_cast<float>(m.x - ex);
                        const float my = static_cast<float>(m.y - ey);
                        const bool hot = (mx * mx + my * my <= 14.0f * 14.0f) || app_->sun_drag_ring_ == 0 ||
                                         app_->sun_hover_ring_ == 0;
                        ui.fill(ex - 6, ey - 6, 12, 12, theme::palette().light_handle_bg);
                        ui.stroke(ex - 6, ey - 6, 12, 12, hot ? theme::palette().accent : theme::palette().accent_soft);
                        ui.fill(ex - 2, ey - 2, 4, 4, theme::palette().accent);
                    }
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
    const char* hint = tr(hint_id);
    const int tw = ui.textWidth(hint, 12);
    badge_x_ = app_->canvas_.x + 12;
    badge_y_ = app_->canvas_.y + 12;
    badge_w_ = tw + 20;
    badge_h_ = 24;
    hint_label_->setBounds(app_->canvas_.x + 22, app_->canvas_.y + 18, tw + 20, 0);
    hint_label_->setText(hint);
    hint_label_->setColorOverride(true, theme::palette().canvas_badge_text);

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