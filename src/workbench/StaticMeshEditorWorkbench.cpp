#include "workbench/StaticMeshEditorWorkbench.h"
#include "workbench/StaticMeshEditorViews.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "editor/EditorViewContext.h"
#include "editor/EditorLayout.h"
#include "editor/EditorPorts.h"
#include "editor/EditorDocument.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/EditorViewState.h"
#include "editor/MeshService.h"
#include "editor/MaterialService.h"
#include "editor/ViewportGrid.h"
#include "editor/ViewportOverlayRenderer.h"
#include "i18n/I18n.h"
#include "render/MaterialLibrary.h"
#include "render/Mesh.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

StaticMeshEditorWorkbench::StaticMeshEditorWorkbench(EditorViewContext ctx) : Workbench(ctx) {
    preview_rasterizer_.setSharedDevice(ctx.window.d3dDevice(), ctx.window.d3dContext());
    preview_rasterizer_.setMaterialAutoQuality(true);
    preview_camera_.fov_y_deg = 38.0f;
    preview_camera_.near_plane = 0.02f;
    preview_camera_.far_plane = 500.0f;
    header_view_ = static_cast<StaticMeshEditorHeaderView*>(addChild(std::make_unique<StaticMeshEditorHeaderView>(
        ctx, session_, [this]() { saveMesh(); }, [this]() { returnToMain(); })));
    preview_overlay_view_ = static_cast<StaticMeshEditorPreviewOverlayView*>(
        addChild(std::make_unique<StaticMeshEditorPreviewOverlayView>(ctx, session_)));
    properties_view_ = static_cast<StaticMeshEditorPropertiesView*>(
        addChild(std::make_unique<StaticMeshEditorPropertiesView>(ctx, session_)));
}

int StaticMeshEditorWorkbench::openForMesh(const std::string& relative_path) {
    session_.loaded = false;
    if (relative_path.empty()) {
        session_.error = pick("网格体路径为空", "Mesh path is empty");
        return -1;
    }
    core::MeshAsset loaded;
    std::string error;
    if (!ctx_.meshes.loadAsset(relative_path, &loaded, &error)) {
        session_.error = error.empty() ? std::string(pick("无法读取网格体", "Cannot read mesh")) : error;
        return -1;
    }
    auto published = core::makeMeshAsset(std::move(loaded), &error);
    if (!published) {
        session_.error = error.empty() ? std::string(pick("网格体数据无效", "Invalid mesh data")) : error;
        return -1;
    }
    session_.relative_path = relative_path;
    session_.display_name = std::filesystem::u8path(relative_path).stem().u8string();
    if (session_.display_name.empty()) session_.display_name = relative_path;
    session_.mesh = *published;
    session_.mesh.mesh.revision = 0;
    ++session_.preview_mesh_version;
    session_.loaded = true;
    session_.dirty = false;
    session_.error.clear();
    session_.status.clear();
    session_.status_is_error = false;
    if (properties_view_) properties_view_->reset();
    session_.lod_preview = 0;
    session_.lod_message.clear();
    session_.lod_message_is_error = false;
    viewport_camera_.reset();
    preview_camera_.fov_y_deg = 38.0f;
    focusPreview();
    session_.rebuildColliderPreview();
    return 0;
}

void StaticMeshEditorWorkbench::prepare() {
    preview_rasterizer_.setSharedDevice(ctx_.window.d3dDevice(), ctx_.window.d3dContext());
    if (preview_rect_.w <= 0 || preview_rect_.h <= 0) {
        layoutWorkbench(ctx_.window.width(), ctx_.layout.bottom_bar_.y);
    }
}

void StaticMeshEditorWorkbench::onActivated() {
    if (properties_view_) properties_view_->invalidateMaterialChoices();
}

void StaticMeshEditorWorkbench::onDeactivated() { viewport_camera_.reset(); }

void StaticMeshEditorWorkbench::layoutWorkbench(int width, int height) {
    const int top = ctx_.layout.workbench_tabs_.h > 0
                        ? ctx_.layout.workbench_tabs_.y + ctx_.layout.workbench_tabs_.h
                        : ((ctx_.layout.top_bar_.h > 0) ? ctx_.layout.top_bar_.h : 46);
    const int header_h = 46;
    header_rect_ = WorkbenchRect{0, top, width, header_h};
    const int body_y = top + header_h;
    const int margin = 8;
    const int body_h = std::max(180, height - body_y - margin * 2);
    const int props_w = std::clamp(width / 4, 280, 400);
    const int props_x = width - margin - props_w;
    const int body_top = body_y + margin;
    preview_rect_ = WorkbenchRect{margin, body_top, std::max(120, props_x - margin - margin), body_h};
    props_rect_ = WorkbenchRect{props_x, body_top, props_w, body_h};
    if (header_view_) header_view_->setBounds(header_rect_.x, header_rect_.y, header_rect_.w, header_rect_.h);
    if (preview_overlay_view_) {
        preview_overlay_view_->setBounds(preview_rect_.x, preview_rect_.y, preview_rect_.w, preview_rect_.h);
    }
    if (properties_view_) properties_view_->setBounds(props_rect_.x, props_rect_.y, props_rect_.w, props_rect_.h);
    preview_camera_.setViewport(std::max(1, preview_rect_.w), std::max(1, preview_rect_.h));
}

void StaticMeshEditorWorkbench::focusPreview() {
    if (!session_.loaded || !session_.mesh.bounds.valid()) return;
    const core::Aabb bounds = session_.mesh.bounds;
    const core::Vec3 center = (bounds.min + bounds.max) * 0.5f;
    const float extent = std::max({bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y,
                                   bounds.max.z - bounds.min.z, 0.1f});
    const float distance = std::max(0.55f, extent * 2.0f);
    preview_camera_.near_plane = std::max(0.01f, distance * 0.01f);
    preview_camera_.far_plane = std::max(100.0f, distance * 80.0f);
    preview_camera_.focus(center, distance);
    preview_camera_.yaw = -2.28f;
    preview_camera_.pitch = 0.30f;
}

void StaticMeshEditorWorkbench::returnToMain() {
    viewport_camera_.reset();
    ctx_.workbenches.returnToMainWorkbench();
}

bool StaticMeshEditorWorkbench::saveMesh() {
    if (!session_.loaded || session_.relative_path.empty()) return false;
    std::string error;
    if (!ctx_.meshes.saveEditedMesh(session_.relative_path, session_.mesh, &error)) {
        const std::string reason = error.empty() ? std::string(pick("未知错误", "Unknown error")) : error;
        session_.status = std::string(pick("保存网格体设置失败：", "Failed to save mesh settings: ")) + reason;
        session_.status_is_error = true;
        ctx_.status.setStatusTransient(session_.status, 4.5f);
        return false;
    }
    session_.dirty = false;
    session_.status = std::string(pick("已保存网格体设置（含 LOD 与默认碰撞体）：",
                                       "Mesh settings (LODs and default collider) saved: ")) +
                      session_.relative_path;
    session_.status_is_error = false;
    ctx_.status.setStatusTransient(session_.status, 3.5f);
    return true;
}

core::ShadeEnv StaticMeshEditorWorkbench::previewEnv(const core::Vec3& background) const {
    core::GraphicsSettings gfx;
    gfx.scale_percent = 100;
    gfx.aa = core::AntiAliasing::Fxaa;
    gfx.sun = core::SunShadows::Off;
    gfx.local_shadow_limit = 0;
    gfx.fog = false;
    gfx.clouds = false;
    gfx.hdr = false;
    gfx.bloom = false;
    gfx.contact_shadows = false;
    gfx.indirect = false;
    gfx.reflections = false;
    core::ShadeEnv env;
    env.graphics = gfx;
    env.mode = core::RenderMode::Lit;
    env.eye = preview_camera_.position();
    env.material_library = &ctx_.materials.materials_;
    env.asset_root = ctx_.document.world_.asset_root;
    env.sun.enabled = true;
    env.sun.direction = core::normalize(core::Vec3(-0.52f, -0.82f, -0.36f));
    env.sun.color = core::Vec3(1.0f, 0.97f, 0.92f);
    env.sun.intensity = 1.65f;
    env.ambient_sky = core::Vec3(0.46f, 0.52f, 0.60f);
    env.ambient_ground = core::Vec3(0.26f, 0.27f, 0.29f);
    env.fog_color = background;
    env.fog_density = 0.0f;
    env.sky_zenith = background;
    env.sky_ground = background;
    env.sky_visible = false;
    env.sun_brightness = 0.0f;
    env.sun_disc_scale = 0.0f;
    env.sun_halo_scale = 0.0f;
    env.sun_halo_alpha = 0.0f;
    env.sun_rays = 0.0f;
    env.cloud_density = 0.0f;
    env.debug_light = -1;
    return env;
}

void StaticMeshEditorWorkbench::renderPreviewFrame() {
    if (preview_rect_.w <= 0 || preview_rect_.h <= 0) return;
    preview_frame_.resize(preview_rect_.w, preview_rect_.h);
    preview_camera_.setViewport(preview_rect_.w, preview_rect_.h);
    const core::Vec3 background(0.045f, 0.055f, 0.072f);
    preview_frame_.clear(background);
    core::ShadeEnv env = previewEnv(background);
    env.eye = preview_camera_.position();
    preview_rasterizer_.begin(preview_frame_, env, preview_camera_.view(), preview_camera_.projection());
    drawInfiniteViewportGrid(preview_rasterizer_, preview_camera_);
    const core::Mesh* displayed_mesh = session_.previewMesh();
    const std::vector<core::SubMesh>* displayed_parts = session_.previewParts();
    if (session_.loaded && displayed_mesh && !displayed_mesh->empty() && displayed_parts) {
        for (size_t i = 0; i < displayed_parts->size(); ++i) {
            const core::SubMesh& part = (*displayed_parts)[i];
            core::MeshInstance instance;
            instance.position = core::Vec3(0.0f);
            instance.scale = core::Vec3(1.0f);
            instance.instance_id = static_cast<unsigned long long>(i + 1);
            instance.mesh_version = session_.preview_mesh_version;
            instance.first_index = part.first_index;
            instance.index_count = part.index_count;
            instance.part_id = static_cast<unsigned int>(i);
            instance.resource = &session_.mesh;
            if (part.material_slot < session_.mesh.materials.size()) {
                instance.material = session_.mesh.materials[part.material_slot];
            }
            preview_rasterizer_.drawInstancedMesh(*displayed_mesh, std::vector<core::MeshInstance>{instance});
        }
        const bool show_wireframe = ctx_.view.show_mesh_wireframe_;
        const bool xray = ctx_.view.show_xray_;
        if (show_wireframe || xray) {
            const core::Vec3 color = xray ? core::Vec3(0.35f, 0.86f, 1.0f) : core::Vec3(0.15f, 0.19f, 0.25f);
            const float front_alpha = xray ? (show_wireframe ? 0.82f : 0.60f) : 0.88f;
            const float back_alpha = show_wireframe ? 0.26f : 0.18f;
            drawMeshWireframeEdges(preview_rasterizer_, *displayed_mesh, core::Mat4(), preview_camera_.position(), color,
                                   front_alpha, back_alpha, !xray, xray ? 0.0f : 0.5f);
        }
        if (ctx_.view.show_colliders_ && session_.collider_preview_valid) {
            const core::Vec3 collider_color(0.25f, 0.85f, 0.95f);
            std::vector<core::Vec3> visible_segments;
            core::buildColliderShapeVisibleWireSegments(session_.collider_preview_shape,
                                                        preview_camera_.position(), &visible_segments);
            for (size_t i = 0; i + 1 < visible_segments.size(); i += 2) {
                preview_rasterizer_.drawLine(visible_segments[i], visible_segments[i + 1], collider_color, 0.92f,
                                             false, 0.0f, 0.0f, 0.0f, 1);
            }
        }
    }
    preview_rasterizer_.end();
}

bool StaticMeshEditorWorkbench::renderViewport() {
    if (!visible || preview_rect_.w <= 0 || preview_rect_.h <= 0) return true;
    renderPreviewFrame();
    unsigned char* surface = ctx_.window.surface();
    const int surface_w = ctx_.window.width();
    const int surface_h = ctx_.window.height();
    const bool gpu_canvas = preview_rasterizer_.usingGpu();
    if (!gpu_canvas || !preview_rasterizer_.copyGpuCanvasTo(surface, surface_w, surface_h, preview_rect_.x,
                                                           preview_rect_.y)) {
        if (!gpu_canvas) preview_frame_.applyAntiAlias();
        preview_frame_.resolveToBgra(surface, surface_w, surface_h, preview_rect_.x, preview_rect_.y);
    }
    return true;
}

void StaticMeshEditorWorkbench::handleInput() {
    if (!visible) return;
    const core::InputState& input = ctx_.input;
    const core::MouseState& mouse = input.mouse;
    const bool typing = ctx_.ui.isEditingText();
    if (!typing && ctx_.preferences.shortcuts_.pressed(ShortcutAction::BackToMainWorkbench, input)) {
        if (ctx_.ui.popupOpen()) {
            ctx_.ui.closePopup();
            ctx_.ui.cancelEditing();
            return;
        }
        returnToMain();
        return;
    }
    if (typing) return;
    const bool popup_open = ctx_.ui.popupOpen();
    const bool inside_viewport = !popup_open && mouse.x >= preview_rect_.x && mouse.y >= preview_rect_.y &&
                                 mouse.x < preview_rect_.x + preview_rect_.w &&
                                 mouse.y < preview_rect_.y + preview_rect_.h && !ctx_.ui.isOverUi(mouse.x, mouse.y);
    ViewportCameraControl control;
    control.pointer_in_viewport = inside_viewport;
    control.allow_keyboard = inside_viewport && !popup_open;
    control.dt = input.delta_time;
    control.speed = 0.55f;
    viewport_camera_.update(preview_camera_, input, control);
}

void StaticMeshEditorWorkbench::drawSelf(core::Ui& ui) {
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const int body_y = header_rect_.y + header_rect_.h;
    const int vp_left = preview_rect_.x;
    const int vp_right = preview_rect_.x + preview_rect_.w;
    const int vp_top = preview_rect_.y;
    const int vp_bottom = preview_rect_.y + preview_rect_.h;
    if (vp_top > body_y) ui.fill(0, body_y, screen_w, vp_top - body_y, theme::palette().panel_bg);
    if (vp_bottom < screen_h) ui.fill(0, vp_bottom, screen_w, screen_h - vp_bottom, theme::palette().panel_bg);
    if (vp_left > 0) ui.fill(0, vp_top, vp_left, std::max(0, vp_bottom - vp_top), theme::palette().panel_bg);
    if (vp_right < screen_w) {
        ui.fill(vp_right, vp_top, screen_w - vp_right, std::max(0, vp_bottom - vp_top), theme::palette().panel_bg);
    }
}

}  // namespace editor
}  // namespace cec
