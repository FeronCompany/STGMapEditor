#include "panels/CanvasOverlayPanel.h"
#include "editor/EditorLayout.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

#include "editor/EditorCanvasContext.h"
#include "editor/EditorUiIds.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorDocument.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/PlacementState.h"
#include "editor/PlacementController.h"
#include "editor/EditorViewState.h"
#include "editor/SunSkyController.h"
#include "editor/InteractionController.h"
#include "editor/EditorSession.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/ScenePicker.h"
#include "editor/ViewportGizmoOverlay.h"
#include "editor/ViewportOverlayRenderer.h"
#include "app/EditorFormat.h"
#include "scene/Actor.h"
#include "scene/CameraComponent.h"
#include "scene/SoundSourceComponent.h"
#include "ui/Theme.h"
#include "ui/ViewportWidgets.h"

namespace cec {
namespace editor {

namespace detail_canvasoverlay {
constexpr int kCameraSpeedSliderId = ui_id_ranges::kCanvasOverlay.control(1);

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

void drawCameraIconBadge(core::Ui& ui, int cx, int cy, bool selected, bool hot, float alpha_scale = 1.0f) {
    const auto alpha = [&](int a) { return static_cast<unsigned char>(core::clampf(a * alpha_scale, 0.0f, 255.0f)); };
    const core::Rgba border = selected ? core::rgba(255, 205, 80, alpha(235))
                                       : (hot ? theme::palette().accent : theme::palette().light_handle_ring);
    const core::Rgba bg = theme::palette().light_handle_bg;
    const core::Rgba glyph = selected ? core::rgba(255, 220, 110, alpha(255))
                                      : core::rgba(245, 248, 255, alpha(245));
    ui.disk(cx, cy, 17, core::rgba(14, 18, 24, alpha(200)));
    ui.disk(cx, cy, 15, core::rgba(bg.r, bg.g, bg.b, alpha(235)));
    ui.circle(cx, cy, 16, border);
    ui.roundedRect(cx - 10, cy - 4, 20, 11, 2, glyph);
    ui.fill(cx - 5, cy - 8, 7, 4, glyph);
    ui.fill(cx - 7, cy - 6, 11, 2, glyph);
    ui.disk(cx, cy + 1, 5, core::rgba(bg.r, bg.g, bg.b, alpha(255)));
    ui.disk(cx, cy + 1, 2, glyph);
}
}  // namespace detail_canvasoverlay
using namespace detail_canvasoverlay;

void CanvasOverlayPanel::collectTileAddAnchors(const core::World& world,
                                               std::vector<MapTileAddAnchor>* out_anchors) {
    if (!out_anchors) return;
    out_anchors->clear();
    const int tiles_x = world.tilesX();
    const int tiles_z = world.tilesZ();
    if (tiles_x <= 0 || tiles_z <= 0 || world.tileCellsX() <= 0 || world.tileCellsZ() <= 0) return;
    for (int iz = 0; iz < tiles_z; ++iz) {
        for (int ix = 0; ix < tiles_x; ++ix) {
            const core::TileCoord tile{world.tileOriginX() + ix, world.tileOriginZ() + iz};
            if (!world.tileIsActive(tile)) continue;
            float min_x = 0.0f, min_z = 0.0f, max_x = 0.0f, max_z = 0.0f;
            if (!world.tileWorldBounds(tile, &min_x, &min_z, &max_x, &max_z)) continue;
            const float center_x = (min_x + max_x) * 0.5f;
            const float center_z = (min_z + max_z) * 0.5f;
            auto append_anchor = [&](int dx, int dz, float world_x, float world_z) {
                const core::TileCoord target{tile.x + dx, tile.z + dz};
                if (!world.canAddMapTile(target)) return;
                MapTileAddAnchor anchor;
                anchor.target_x = target.x;
                anchor.target_z = target.z;
                anchor.world_x = world_x;
                anchor.world_z = world_z;
                out_anchors->push_back(anchor);
            };
            append_anchor(-1, 0, min_x, center_z);
            append_anchor(1, 0, max_x, center_z);
            append_anchor(0, -1, center_x, min_z);
            append_anchor(0, 1, center_x, max_z);
        }
    }
}

CanvasOverlayPanel::CanvasOverlayPanel(EditorCanvasContext ctx) : ctx_(ctx) {
    hint_badge_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        ui.fill(badge_x_, badge_y_, badge_w_, badge_h_, theme::palette().canvas_badge_bg);
    })));
    hint_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    cursor_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    warning_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    screen_log_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (ctx_.session.run_mode_ != RunMode::Test || ctx_.session.screen_logs_.empty()) return;
        int log_y = ctx_.layout.canvas_.y + 12;
        for (const EditorSession::ScreenLogEntry& entry : ctx_.session.screen_logs_) {
            const Rgba color = ctx_.session.screenLogColor(entry.level);
            const int text_w = ui.textWidth(entry.text.c_str(), 13);
            ui.fill(ctx_.layout.canvas_.x + 12, log_y, text_w + 22, 22, theme::palette().canvas_badge_bg);
            ui.fill(ctx_.layout.canvas_.x + 12, log_y, 3, 22, color);
            ui.text(ctx_.layout.canvas_.x + 23, log_y + 3, entry.text.c_str(), color, 13);
            log_y += 24;
        }
    })));
    // 视口显示内容多选下拉菜单：碰撞体 / 轮廓线 / 地图网格 / 音频范围 / 角度辅助线 / 网格体网格线 / 透视模式。
    viewport_menu_ = static_cast<core::UiMenu*>(addChild(std::make_unique<core::UiMenu>("")));
    viewport_menu_->setKeepOpenOnSelect(true);
    viewport_menu_->setOnSelect([this](int index) {
        if (index == 0) ctx_.preferences.setViewportShowColliders(!ctx_.view.show_colliders_);
        else if (index == 1) ctx_.preferences.setViewportShowObjectOutlines(!ctx_.view.show_object_outlines_);
        else if (index == 2) {
            ctx_.view.show_regions_ = !ctx_.view.show_regions_;
            ctx_.project_workflow.persistEditorMetadata();
        } else if (index == 3) ctx_.preferences.setViewportShowMapGrid(!ctx_.view.show_contours_);
        else if (index == 4) ctx_.preferences.setViewportShowAudioRanges(!ctx_.view.show_audio_ranges_);
        else if (index == 5) {
            ctx_.preferences.setViewportShowCameraAngleGuides(!ctx_.view.show_camera_angle_guides_);
        } else if (index == 6) {
            ctx_.preferences.setViewportShowMeshWireframe(!ctx_.view.show_mesh_wireframe_);
        } else if (index == 7) {
            ctx_.preferences.setViewportShowXray(!ctx_.view.show_xray_);
        }
    });
    // 太阳图标：纯 2D UI 图标（圆盘 + 放射光线），不再使用 3D 球体网格；
    // 同时绘制从太阳图标到太阳方向手柄的连线。
    sun_icon_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (!ctx_.view.show_light_gizmos_ || !ctx_.document.world_.sun().enabled) return;
        float sx = 0.0f, sy = 0.0f;
        if (!ctx_.picker.projectToCanvas(ctx_.gizmo.sunIconCenter(), &sx, &sy)) return;
        const int cx = ctx_.layout.canvas_.x + static_cast<int>(sx + 0.5f);
        const int cy = ctx_.layout.canvas_.y + static_cast<int>(sy + 0.5f);
        const int cull = static_cast<int>(kSunIconHitRadius) + 4;
        if (cx < ctx_.layout.canvas_.x - cull || cy < ctx_.layout.canvas_.y - cull ||
            cx > ctx_.layout.canvas_.x + ctx_.layout.canvas_.w + cull || cy > ctx_.layout.canvas_.y + ctx_.layout.canvas_.h + cull) {
            return;
        }
        float hx = 0.0f, hy = 0.0f;
        if (ctx_.gizmo.sunDirectionHandleScreen(&hx, &hy)) {
            const int hsx = ctx_.layout.canvas_.x + static_cast<int>(hx + 0.5f);
            const int hsy = ctx_.layout.canvas_.y + static_cast<int>(hy + 0.5f);
            ui.lineThick(static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(hsx),
                         static_cast<float>(hsy),
                         core::rgba(255, 202, 74, ctx_.sun_sky.sun_direction_active_ ? 235 : 130), 3);
        }
        const float mdx = static_cast<float>(ctx_.input.mouse.x - cx);
        const float mdy = static_cast<float>(ctx_.input.mouse.y - cy);
        const bool hot = ctx_.selection.sun_selected_ || ctx_.sun_sky.sun_direction_active_ ||
                         (mdx * mdx + mdy * mdy <= kSunIconHitRadius * kSunIconHitRadius);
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
        // 去掉太阳圆盘的深色描边环，直接绘制亮黄色圆盘。
        ui.disk(cx, cy, static_cast<int>(7.0f * s), fill);
        if (hot) {
            ui.circle(cx, cy, static_cast<int>(15.0f * s), theme::palette().accent);
        }
        ui.blockRect(cx - cull, cy - cull, cull * 2, cull * 2);
    })));

    // 点光源 / 圆锥光源 / 定向光源图标：与太阳图标一致的 2D UI 图标，不再使用 3D 球体/圆柱模型。
    light_icon_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (!ctx_.view.show_light_gizmos_) return;
        const auto& lights = ctx_.document.world_.lights();
        for (int i = 0; i < static_cast<int>(lights.size()); ++i) {
            const core::Light& light = lights[static_cast<size_t>(i)];
            float sx = 0.0f, sy = 0.0f;
            if (!ctx_.picker.projectToCanvas(light.position, &sx, &sy)) continue;
            const int cx = ctx_.layout.canvas_.x + static_cast<int>(sx + 0.5f);
            const int cy = ctx_.layout.canvas_.y + static_cast<int>(sy + 0.5f);
            if (cx < ctx_.layout.canvas_.x - 18 || cy < ctx_.layout.canvas_.y - 18 ||
                cx > ctx_.layout.canvas_.x + ctx_.layout.canvas_.w + 18 || cy > ctx_.layout.canvas_.y + ctx_.layout.canvas_.h + 18) {
                continue;
            }
            const float mdx = static_cast<float>(ctx_.input.mouse.x - cx);
            const float mdy = static_cast<float>(ctx_.input.mouse.y - cy);
            const bool selected = i == ctx_.selection.selected_light_;
            const bool hot = selected || (mdx * mdx + mdy * mdy <= 16.0f * 16.0f) ||
                             ctx_.interaction.lightRadiusDragging();
            drawLightIconBadge(ui, light.type, cx, cy, selected, hot);
        }
        // 放置预览：光源放置模式下在地面落点上方绘制对应类型的 UI 图标。
        if (ctx_.tool.tool_ == ToolMode::Object && ctx_.placement.place_enabled_ &&
            ctx_.tool.object_category_ == ObjectCategory::Light && ctx_.interaction.hover_valid_) {
            float sx = 0.0f, sy = 0.0f;
            if (ctx_.picker.projectToCanvas(ctx_.overlay.lightPlacementPosition(), &sx, &sy)) {
                const int cx = ctx_.layout.canvas_.x + static_cast<int>(sx + 0.5f);
                const int cy = ctx_.layout.canvas_.y + static_cast<int>(sy + 0.5f);
                drawLightIconBadge(ui, ctx_.placement.place_light_type_, cx, cy, false, true, 0.55f);
            }
        }
    })));

    // 音源对象的编辑器可视化图标：仅作为编辑器视口浮层绘制，游戏运行时没有该图标。
    sound_source_icon_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        for (const std::shared_ptr<core::Actor>& actor : ctx_.document.world_.actors()) {
            if (!actor) continue;
            const core::SoundSourceComponent* sound = actor->getComponent<core::SoundSourceComponent>();
            if (!sound) continue;
            const core::Vec3 world = sound->worldTransformMatrix(*actor).transformPoint(core::Vec3(0.0f));
            float sx = 0.0f, sy = 0.0f;
            if (!ctx_.picker.projectToCanvas(world, &sx, &sy)) continue;
            const int cx = ctx_.layout.canvas_.x + static_cast<int>(sx + 0.5f);
            const int cy = ctx_.layout.canvas_.y + static_cast<int>(sy + 0.5f);
            if (cx < ctx_.layout.canvas_.x - 24 || cy < ctx_.layout.canvas_.y - 24 ||
                cx > ctx_.layout.canvas_.x + ctx_.layout.canvas_.w + 24 ||
                cy > ctx_.layout.canvas_.y + ctx_.layout.canvas_.h + 24) {
                continue;
            }
            const float mdx = static_cast<float>(ctx_.input.mouse.x - cx);
            const float mdy = static_cast<float>(ctx_.input.mouse.y - cy);
            const bool selected = actor->id() == ctx_.selection.selected_object_id_;
            const bool hot = selected || (mdx * mdx + mdy * mdy <= 20.0f * 20.0f);
            const core::Rgba ring = selected ? core::rgba(255, 205, 80, 235)
                                             : (hot ? theme::palette().accent : theme::palette().light_handle_ring);
            const core::Rgba glyph = selected ? core::rgba(255, 220, 110, 255) : core::rgba(245, 248, 255, 245);
            ui.disk(cx, cy, 19, core::rgba(14, 18, 24, 205));
            ui.disk(cx, cy, 17, theme::palette().light_handle_bg);
            ui.circle(cx, cy, 18, ring);
            // 稍大的扬声器图标 + 两道声波。
            ui.fill(cx - 11, cy - 3, 6, 7, glyph);
            for (int dx = 0; dx < 8; ++dx) {
                const int half = 3 + (dx * 6) / 7;
                ui.fill(cx - 5 + dx, cy - half, 1, half * 2 + 1, glyph);
            }
            for (int radius : {6, 10}) {
                for (int y = -radius; y <= radius; ++y) {
                    if (std::abs(y) > (radius * 7) / 10) continue;
                    const int x = static_cast<int>(std::lround(std::sqrt(radius * radius - y * y)));
                    ui.fill(cx + 4 + x, cy + y, 2, 1, glyph);
                }
            }
            // 不限范围（全局）音源不绘制范围球，在扬声器图标旁显示醒目的 G 徽标。
            if (sound->playbackMode() == core::SoundPlaybackMode::Global) {
                const int gx = cx + 18;
                const int gy = cy - 17;
                ui.disk(gx, gy, 10, core::rgba(14, 18, 24, 240));
                ui.circle(gx, gy, 10, core::rgba(255, 200, 70, 255));
                const int gw = ui.textWidth("G", 12, true);
                ui.text(gx - gw / 2, gy - 8, "G", core::rgba(255, 220, 100, 255), 12, true);
            }
            ui.blockRect(cx - 22, cy - 28, 52, 50);
        }
    })));

    gizmo_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (ctx_.tool.tool_ == ToolMode::Object && ctx_.view.show_light_gizmos_) {
            float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
            if (ctx_.gizmo.lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) {
                const int sx = ctx_.layout.canvas_.x + static_cast<int>(hx + 0.5f);
                const int sy = ctx_.layout.canvas_.y + static_cast<int>(hy + 0.5f);
                const core::MouseState& m = ctx_.input.mouse;
                const float dx = static_cast<float>(m.x - sx);
                const float dy = static_cast<float>(m.y - sy);
                const bool hot = (dx * dx + dy * dy <= 12.0f * 12.0f) || ctx_.interaction.lightRadiusDragging();
                ui.fill(sx - 6, sy - 6, 12, 12, theme::palette().light_handle_bg);
                ui.stroke(sx - 6, sy - 6, 12, 12, hot ? theme::palette().accent : theme::palette().light_handle_ring);
                ui.fill(sx - 2, sy - 2, 4, 4, theme::palette().light_handle_fill);
            }
            float dhx = 0.0f, dhy = 0.0f;
            if (!ctx_.interaction.light_axes_hidden_ && ctx_.gizmo.lightDirectionHandleScreen(&dhx, &dhy)) {
                const int dx_px = ctx_.layout.canvas_.x + static_cast<int>(dhx + 0.5f);
                const int dy_px = ctx_.layout.canvas_.y + static_cast<int>(dhy + 0.5f);
                const core::MouseState& m = ctx_.input.mouse;
                const float mx = static_cast<float>(m.x - dx_px);
                const float my = static_cast<float>(m.y - dy_px);
                const bool hot = (mx * mx + my * my <= 14.0f * 14.0f);
                ui.fill(dx_px - 6, dy_px - 6, 12, 12, theme::palette().light_handle_bg);
                ui.stroke(dx_px - 6, dy_px - 6, 12, 12, hot ? theme::palette().accent : theme::palette().accent_soft);
                ui.fill(dx_px - 2, dy_px - 2, 4, 4, theme::palette().accent);
            }
            // 未布置太阳时不显示太阳方向手柄与旋转线滑块。
            if (ctx_.document.world_.sun().enabled) {
                float shx = 0.0f, shy = 0.0f;
                if (ctx_.gizmo.sunDirectionHandleScreen(&shx, &shy)) {
                    const int sx = ctx_.layout.canvas_.x + static_cast<int>(shx + 0.5f);
                    const int sy = ctx_.layout.canvas_.y + static_cast<int>(shy + 0.5f);
                    const core::MouseState& m = ctx_.input.mouse;
                    const float mx = static_cast<float>(m.x - sx);
                    const float my = static_cast<float>(m.y - sy);
                    const bool hot = (mx * mx + my * my <= 14.0f * 14.0f);
                    ui.fill(sx - 6, sy - 6, 12, 12, theme::palette().light_handle_bg);
                    ui.stroke(sx - 6, sy - 6, 12, 12,
                              (ctx_.sun_sky.sun_direction_active_ || hot) ? theme::palette().accent
                                                                   : theme::palette().accent_soft);
                    ui.fill(sx - 2, sy - 2, 4, 4, theme::palette().accent);
                }
                if (ctx_.sun_sky.sun_direction_active_) {
                    float nhx = 0.0f, nhy = 0.0f;
                    if (ctx_.picker.projectToCanvas(ctx_.gizmo.sunNorthSouthKnobWorld(), &nhx, &nhy)) {
                        const int nx = ctx_.layout.canvas_.x + static_cast<int>(nhx + 0.5f);
                        const int ny = ctx_.layout.canvas_.y + static_cast<int>(nhy + 0.5f);
                        const core::MouseState& m = ctx_.input.mouse;
                        const float mx = static_cast<float>(m.x - nx);
                        const float my = static_cast<float>(m.y - ny);
                        const bool hot = (mx * mx + my * my <= 14.0f * 14.0f) || ctx_.sun_sky.sun_drag_ring_ == 1 ||
                                         ctx_.sun_sky.sun_hover_ring_ == 1;
                        ui.fill(nx - 6, ny - 6, 12, 12, theme::palette().light_handle_bg);
                        ui.stroke(nx - 6, ny - 6, 12, 12, hot ? theme::palette().accent : theme::palette().accent_soft);
                        ui.fill(nx - 2, ny - 2, 4, 4, theme::palette().accent);
                    }
                }
            }
        }
        ctx_.overlay.drawAxisIndicator();
    })));

    // 相机组件图标最后绘制，始终显示在其它视口图标与手柄之上。
    camera_icon_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        for (const std::shared_ptr<core::Actor>& actor : ctx_.document.world_.actors()) {
            if (!actor) continue;
            const core::CameraComponent* camera = actor->getComponent<core::CameraComponent>();
            if (!camera) continue;
            float sx = 0.0f, sy = 0.0f;
            if (!ctx_.picker.projectToCanvas(camera->worldPosition(*actor), &sx, &sy)) continue;
            const int cx = ctx_.layout.canvas_.x + static_cast<int>(sx + 0.5f);
            const int cy = ctx_.layout.canvas_.y + static_cast<int>(sy + 0.5f);
            if (cx < ctx_.layout.canvas_.x - 20 || cy < ctx_.layout.canvas_.y - 20 ||
                cx > ctx_.layout.canvas_.x + ctx_.layout.canvas_.w + 20 ||
                cy > ctx_.layout.canvas_.y + ctx_.layout.canvas_.h + 20) {
                continue;
            }
            const float mdx = static_cast<float>(ctx_.input.mouse.x - cx);
            const float mdy = static_cast<float>(ctx_.input.mouse.y - cy);
            const bool selected = actor->id() == ctx_.selection.selected_object_id_;
            const bool hot = selected || (mdx * mdx + mdy * mdy <= 18.0f * 18.0f);
            drawCameraIconBadge(ui, cx, cy, selected, hot);
            ui.blockRect(cx - 20, cy - 20, 40, 40);
        }
        if (ctx_.tool.tool_ == ToolMode::Object && ctx_.placement.place_enabled_ &&
            ctx_.placement.place_camera_actor_ && ctx_.interaction.hover_valid_) {
            float sx = 0.0f, sy = 0.0f;
            if (ctx_.picker.projectToCanvas(ctx_.interaction.hover_point_, &sx, &sy)) {
                const int cx = ctx_.layout.canvas_.x + static_cast<int>(sx + 0.5f);
                const int cy = ctx_.layout.canvas_.y + static_cast<int>(sy + 0.5f);
                drawCameraIconBadge(ui, cx, cy, false, true, 0.55f);
            }
        }
    })));

    // 相机方向与视场角手柄：参考光源手柄，最后绘制在相机图标之上。
    camera_handle_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        if (ctx_.tool.tool_ != ToolMode::Object) return;
        const core::MouseState& mouse = ctx_.input.mouse;
        auto handle_hot = [&](int sx, int sy, bool dragging) {
            const float dx = static_cast<float>(mouse.x - sx);
            const float dy = static_cast<float>(mouse.y - sy);
            return dragging || dx * dx + dy * dy <= 14.0f * 14.0f;
        };
        CameraFovHandleScreen fov;
        if (ctx_.gizmo.cameraFovHandleScreen(&fov)) {
            const int sx = ctx_.layout.canvas_.x + static_cast<int>(fov.handle_x + 0.5f);
            const int sy = ctx_.layout.canvas_.y + static_cast<int>(fov.handle_y + 0.5f);
            const bool hot = handle_hot(sx, sy, ctx_.interaction.cameraFovDragging());
            ui.fill(sx - 6, sy - 6, 12, 12, theme::palette().light_handle_bg);
            ui.stroke(sx - 6, sy - 6, 12, 12, hot ? theme::palette().accent : theme::palette().accent_soft);
            ui.fill(sx - 2, sy - 2, 4, 4, theme::palette().accent);
        }
    })));
    core::Ui::ButtonColors transparent_button;
    transparent_button.background = core::rgba(0, 0, 0, 0);
    transparent_button.hover = core::rgba(0, 0, 0, 0);
    transparent_button.pressed = core::rgba(0, 0, 0, 0);
    transparent_button.border = core::rgba(0, 0, 0, 0);
    transparent_button.text = core::rgba(0, 0, 0, 0);
    for (int i = 0; i < kMaxExpandButtons; ++i) {
        auto button = std::make_unique<core::UiIconButton>([this](core::Ui& ui, int cx, int cy, int w, int h) {
            const bool hover = ui.mouseOver(cx - w / 2, cy - h / 2, w, h);
            const core::Rgba halo = core::rgba(255, 196, 48, hover ? 135 : 85);
            const core::Rgba shadow = core::rgba(0, 0, 0, 145);
            const core::Rgba ring = hover ? core::rgba(255, 255, 255, 255) : core::rgba(255, 246, 214, 255);
            const core::Rgba fill = hover ? core::rgba(255, 202, 48, 255) : core::rgba(255, 151, 18, 255);
            const core::Rgba plus_shadow = core::rgba(112, 46, 0, 225);
            const core::Rgba plus_color = core::rgba(255, 255, 255, 255);
            ui.disk(cx + 1, cy + 2, 21, shadow);
            ui.disk(cx, cy, 22, halo);
            ui.disk(cx, cy, 20, ring);
            ui.disk(cx, cy, 18, fill);
            ui.fill(cx - 10, cy - 1, 22, 6, plus_shadow);
            ui.fill(cx - 1, cy - 10, 6, 22, plus_shadow);
            ui.fill(cx - 11, cy - 3, 22, 6, plus_color);
            ui.fill(cx - 3, cy - 11, 6, 22, plus_color);
            ui.blockRect(cx - w / 2, cy - h / 2, w, h);
        });
        button->setButtonColors(transparent_button);
        expand_buttons_[i] = button.get();
        addChild(std::move(button));
        expand_buttons_[i]->setOnClick([this, i]() {
            if (!expand_target_valid_[i]) return;
            const core::TileCoord target{expand_target_x_[i], expand_target_z_[i]};
            expand_target_valid_[i] = false;
            if (!ctx_.document.world_.canAddMapTile(target)) {
                ctx_.status.setStatusTransient(
                    pick("该相邻地块当前无法添加。", "This adjacent tile cannot be added right now."), 3.0f);
                return;
            }
            ctx_.history.pushUndo(Str::UndoMapExpandTiles);
            if (ctx_.document.world_.addMapTile(target)) {
                ctx_.status.setStatusTransient(
                    formatString("%s(%d, %d)", pick("已添加相邻地块：", "Added adjacent tile: "), target.x, target.z),
                    3.0f);
            } else {
                ctx_.status.setStatus(tr(Str::StatusMapExpandLimit));
            }
        });
    }
    expand_hint_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
    hud_paint_ = static_cast<core::UiPaint*>(addChild(std::make_unique<core::UiPaint>([this](core::Ui& ui) {
        const EditorRect& speed_rect = ctx_.layout.camera_speed_rect_;
        drawCameraSpeedControl(ui, detail_canvasoverlay::kCameraSpeedSliderId, speed_rect.x, speed_rect.y, speed_rect.w,
                               speed_rect.h, &ctx_.view.camera_move_speed_, tr(Str::SliderCameraSpeed));
    })));
    if (std::unique_ptr<core::UiNode> menu_node = detachChild(viewport_menu_)) {
        viewport_menu_ = static_cast<core::UiMenu*>(addChild(std::move(menu_node)));
    }
}

void CanvasOverlayPanel::beginDraw(core::Ui& ui) {
    const EditorRect& canvas = ctx_.layout.canvas_;
    ui.pushClipRect(canvas.x, canvas.y, canvas.w, canvas.h);
}

void CanvasOverlayPanel::endDraw(core::Ui& ui) {
    ui.popClipRect();
}

void CanvasOverlayPanel::inputSelf(core::Ui& ui) {
    (void)ui;
}

void CanvasOverlayPanel::drawSelf(core::Ui& ui) {
    Str hint_id = Str::HintTerrain;
    switch (ctx_.tool.tool_) {
        case ToolMode::Terrain:
            hint_id = ctx_.tool.terrain_material_paint_
                          ? (ctx_.tool.terrain_material_erase_ ? Str::HintTerrainMaterialEraseBrush
                                                               : Str::HintTerrainMaterialPaint)
                          : Str::HintTerrain;
            break;
        case ToolMode::Region: hint_id = Str::HintRegion; break;
        case ToolMode::Object:
            hint_id = ctx_.placement.place_enabled_
                          ? (ctx_.tool.object_category_ == ObjectCategory::Light ? Str::HintPlaceLight : Str::HintObject)
                          : Str::HintObjectIdle;
            break;
    }
    std::string hint = tr(hint_id);
    if (ctx_.tool.tool_ == ToolMode::Terrain && ctx_.tool.vegetation_paint_) {
        hint = ctx_.tool.vegetation_erase_
                   ? pick("植被删除笔刷：左键拖动批量移除当前类型的植被 · Shift 同样移除 · 右键结束",
                          "Vegetation erase brush: drag to remove this type · Shift also erases · right-click to end")
                   : pick("植被笔刷：左键拖动铺设当前类型 · Shift 移除 · 右键结束",
                          "Vegetation brush: drag to paint this type · Shift erases · right-click to end");
    }
    const auto mode = static_cast<core::RenderMode>(ctx_.view.render_mode_);
    if (mode != core::RenderMode::Lit) {
        hint = tr(static_cast<Str>(static_cast<int>(Str::RenderLit) + ctx_.view.render_mode_));
        if (!ctx_.rasterizer.usingGpu()) {
            hint += std::string(" / CPU: ") + tr(Str::RenderUnavailable);
        } else if (mode == core::RenderMode::LocalVisibility || mode == core::RenderMode::LocalMap) {
            const int index = ctx_.selection.selected_light_ >= 0 ? ctx_.selection.selected_light_ : 0;
            hint += " / ";
            const auto& shadows = ctx_.view.render_result_.shadows;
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
            if (!ctx_.view.render_result_.global_shadow) hint += std::string(" / ") + tr(Str::RenderNoSun);
            else if (!ctx_.view.render_result_.ground_shadow) hint += std::string(" / ") + tr(Str::RenderGroundFallback);
        }
    }
    const int tw = ui.textWidth(hint.c_str(), 12);
    const int log_count = ctx_.session.run_mode_ == RunMode::Test
                              ? static_cast<int>(ctx_.session.screen_logs_.size())
                              : 0;
    badge_x_ = ctx_.layout.canvas_.x + 12;
    badge_y_ = ctx_.layout.canvas_.y + 12 + (log_count > 0 ? log_count * 24 + 4 : 0);
    badge_w_ = tw + 20;
    badge_h_ = 24;
    hint_label_->setBounds(ctx_.layout.canvas_.x + 22, badge_y_ + 6, tw + 20, 0);
    hint_label_->setText(hint);
    hint_label_->setColorOverride(true, theme::palette().canvas_badge_text);

    if (ctx_.view.show_render_stats_) {
        const auto& stats = ctx_.view.render_result_.profile;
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
            if (y + 20 > ctx_.layout.canvas_.y + ctx_.layout.canvas_.h - 28) break;
            if (ui.textWidth(line.c_str(), 12) + 32 > ctx_.layout.canvas_.w) continue;
            ui.fill(badge_x_, y, ui.textWidth(line.c_str(), 12) + 20, 20, theme::palette().canvas_badge_bg);
            ui.text(badge_x_ + 10, y + 2, line.c_str(), theme::palette().canvas_badge_text, 12);
            y += 20;
        }
    }

    // 相机速度滑条与视口显示下拉框在浮层子节点中最后绘制，保证 HUD 始终压在视口图标之上。
    const EditorRect& menu_rect = ctx_.layout.viewport_menu_rect_;
    viewport_menu_items_[0] = tr(Str::ViewportShowColliders);
    viewport_menu_items_[1] = tr(Str::ViewportShowOutlines);
    viewport_menu_items_[2] = tr(Str::ViewportShowRegions);
    viewport_menu_items_[3] = tr(Str::ViewportShowMapGrid);
    viewport_menu_items_[4] = tr(Str::ViewportShowAudioRanges);
    viewport_menu_items_[5] = tr(Str::ViewportShowCameraAngleGuides);
    viewport_menu_items_[6] = tr(Str::ViewportShowMeshWireframe);
    viewport_menu_items_[7] = tr(Str::ViewportShowXray);
    viewport_menu_ptrs_[0] = viewport_menu_items_[0].c_str();
    viewport_menu_ptrs_[1] = viewport_menu_items_[1].c_str();
    viewport_menu_ptrs_[2] = viewport_menu_items_[2].c_str();
    viewport_menu_ptrs_[3] = viewport_menu_items_[3].c_str();
    viewport_menu_ptrs_[4] = viewport_menu_items_[4].c_str();
    viewport_menu_ptrs_[5] = viewport_menu_items_[5].c_str();
    viewport_menu_ptrs_[6] = viewport_menu_items_[6].c_str();
    viewport_menu_ptrs_[7] = viewport_menu_items_[7].c_str();
    viewport_menu_checked_[0] = ctx_.view.show_colliders_;
    viewport_menu_checked_[1] = ctx_.view.show_object_outlines_;
    viewport_menu_checked_[2] = ctx_.view.show_regions_;
    viewport_menu_checked_[3] = ctx_.view.show_contours_;
    viewport_menu_checked_[4] = ctx_.view.show_audio_ranges_;
    viewport_menu_checked_[5] = ctx_.view.show_camera_angle_guides_;
    viewport_menu_checked_[6] = ctx_.view.show_mesh_wireframe_;
    viewport_menu_checked_[7] = ctx_.view.show_xray_;
    viewport_menu_->setItems(viewport_menu_ptrs_, viewport_menu_checked_, 8);
    viewport_menu_->setLabel(tr(Str::ViewportShowMenu));
    viewport_menu_->setBounds(menu_rect.x, menu_rect.y + 4, menu_rect.w, 26);

    cursor_label_->visible = ctx_.interaction.hover_valid_;
    if (ctx_.interaction.hover_valid_) {
        const core::Vec3 user_hover = core::axisVectorFromInternal(ctx_.document.axisMode(), ctx_.interaction.hover_point_);
        cursor_label_->setBounds(ctx_.layout.canvas_.x + 12, ctx_.layout.canvas_.y + ctx_.layout.canvas_.h - 26, ctx_.layout.canvas_.w, 0);
        cursor_label_->setText(trf(Str::CursorPos, static_cast<double>(user_hover.x),
                                   static_cast<double>(user_hover.y), static_cast<double>(user_hover.z)));
        cursor_label_->setColorOverride(true, theme::palette().canvas_text);
    }

    warning_label_->visible = !ctx_.view.show_regions_;
    if (!ctx_.view.show_regions_) {
        const char* hidden = tr(Str::RegionsHidden);
        const int hw = ui.textWidth(hidden, 12);
        warning_label_->setBounds(ctx_.layout.canvas_.x + ctx_.layout.canvas_.w - hw - 16, ctx_.layout.canvas_.y + 18, hw + 16, 0);
        warning_label_->setText(hidden);
        warning_label_->setColorOverride(true, theme::palette().warning);
    }

    const bool show_expand = ctx_.tool.tool_ == ToolMode::Terrain && ctx_.session.run_mode_ == RunMode::None;
    for (int i = 0; i < kMaxExpandButtons; ++i) {
        expand_buttons_[i]->visible = false;
        expand_target_valid_[i] = false;
    }
    expand_hint_label_->visible = show_expand;
    if (show_expand) {
        const core::Terrain& terrain = ctx_.document.world_.terrain();
        const EditorRect& canvas = ctx_.layout.canvas_;
        constexpr int kButtonSize = 46;
        const float margin = static_cast<float>(kButtonSize) * 0.5f + 4.0f;
        std::vector<MapTileAddAnchor> anchors;
        collectTileAddAnchors(ctx_.document.world_, &anchors);
        int button_index = 0;
        for (const MapTileAddAnchor& anchor : anchors) {
            if (button_index >= kMaxExpandButtons) break;
            const core::Vec3 world(anchor.world_x, terrain.worldHeight(anchor.world_x, anchor.world_z),
                                   anchor.world_z);
            float sx = 0.0f, sy = 0.0f;
            if (!ctx_.picker.projectToCanvas(world, &sx, &sy)) continue;
            const float screen_x = static_cast<float>(canvas.x) + sx;
            const float screen_y = static_cast<float>(canvas.y) + sy;
            if (screen_x < static_cast<float>(canvas.x) + margin ||
                screen_x > static_cast<float>(canvas.x + canvas.w) - margin ||
                screen_y < static_cast<float>(canvas.y) + margin ||
                screen_y > static_cast<float>(canvas.y + canvas.h) - margin) {
                continue;
            }
            expand_buttons_[button_index]->visible = true;
            expand_buttons_[button_index]->setBounds(static_cast<int>(std::lround(screen_x)) - kButtonSize / 2,
                                                     static_cast<int>(std::lround(screen_y)) - kButtonSize / 2,
                                                     kButtonSize, kButtonSize);
            expand_target_x_[button_index] = anchor.target_x;
            expand_target_z_[button_index] = anchor.target_z;
            expand_target_valid_[button_index] = true;
            ++button_index;
        }
        const std::string expand_hint = tr(Str::HintMapExpand);
        const int hint_w = ui.textWidth(expand_hint.c_str(), 11);
        expand_hint_label_->setBounds(canvas.x + (canvas.w - hint_w) / 2, canvas.y + canvas.h - 48, hint_w + 4, 0);
        expand_hint_label_->setText(expand_hint);
        expand_hint_label_->setColorOverride(true, theme::palette().canvas_text);
    }
}

}  // namespace editor
}  // namespace cec
