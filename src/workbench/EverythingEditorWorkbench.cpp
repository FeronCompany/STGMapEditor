#include "workbench/EverythingEditorWorkbench.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>

#include "workbench/EverythingEditorViews.h"
#include "editor/EditorContext.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/EditorViewState.h"
#include "editor/MaterialService.h"
#include "editor/MeshService.h"
#include "editor/ViewportGrid.h"
#include "editor/ViewportOverlayRenderer.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_everything_editor {

constexpr const char* kEverythingSettingsFile = "everything_editor.pdscript";

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

}  // namespace detail_everything_editor
using namespace detail_everything_editor;

EverythingEditorWorkbench::EverythingEditorWorkbench(EditorContext& ctx) : Workbench(ctx) {
    EditorViewContext view_ctx = EditorViewContext::from(ctx);
    preview_rasterizer_.setSharedDevice(ctx.window.d3dDevice(), ctx.window.d3dContext());
    preview_rasterizer_.setMaterialAutoQuality(true);
    preview_camera_.fov_y_deg = 38.0f;
    preview_camera_.near_plane = 0.02f;
    preview_camera_.far_plane = 500.0f;
    if (!loadWorkingSettings()) selectPreset(core::NaturalObjectType::RockRounded);
    session_.saved_settings_snapshot = core::serializeNaturalObjectSettings(session_.params, session_.name_edit);
    header_view_ = static_cast<EverythingEditorHeaderView*>(addChild(std::make_unique<EverythingEditorHeaderView>(
        view_ctx, session_, [this]() { saveWorkingSettings(); }, [this]() { returnToMain(); })));
    preset_view_ = static_cast<EverythingEditorPresetView*>(addChild(std::make_unique<EverythingEditorPresetView>(
        session_, [this](core::NaturalObjectType type) { selectPreset(type); })));
    preview_overlay_view_ = static_cast<EverythingEditorPreviewOverlayView*>(
        addChild(std::make_unique<EverythingEditorPreviewOverlayView>(view_ctx, session_)));
    properties_view_ = static_cast<EverythingEditorPropertiesView*>(addChild(std::make_unique<EverythingEditorPropertiesView>(
        view_ctx, session_, [this]() { resetCurrent(); }, [this]() { exportObject(); })));
}

void EverythingEditorWorkbench::selectPreset(core::NaturalObjectType type) {
    session_.params = core::defaultNaturalObjectParams(type);
    session_.name_edit = everythingTypeLabel(type);
    session_.preview_dirty = true;
    session_.status.clear();
    session_.status_is_error = false;
    session_.ensureMesh();
    focusPreview();
    if (properties_view_) properties_view_->resetScroll();
}

void EverythingEditorWorkbench::resetCurrent() {
    session_.params = core::defaultNaturalObjectParams(session_.params.type);
    session_.name_edit = everythingTypeLabel(session_.params.type);
    session_.preview_dirty = true;
    session_.status.clear();
    session_.status_is_error = false;
    session_.ensureMesh();
    focusPreview();
    if (properties_view_) properties_view_->resetScroll();
}

std::string EverythingEditorWorkbench::settingsFilePath() const {
    if (ctx_.document.projectPath().empty()) return std::string();
    const std::filesystem::path project_root = std::filesystem::u8path(ctx_.document.projectPath()).parent_path();
    const std::string script_dir = ctx_.document.project_.scriptDirectory().empty()
                                       ? std::string("script")
                                       : ctx_.document.project_.scriptDirectory();
    return (project_root / std::filesystem::u8path(script_dir) / std::filesystem::u8path(kEverythingSettingsFile))
        .u8string();
}

bool EverythingEditorWorkbench::modified() const { return session_.modified(); }

std::string EverythingEditorWorkbench::tabTitle() const { return pick("万物编辑器", "Everything Editor"); }

bool EverythingEditorWorkbench::loadWorkingSettings() {
    const std::string path = settingsFilePath();
    if (path.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(std::filesystem::u8path(path), ec)) return false;
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    core::NaturalObjectParams loaded;
    std::string loaded_name;
    std::string error;
    if (!core::parseNaturalObjectSettings(buffer.str(), &loaded, &loaded_name, &error)) {
        session_.status =
            std::string(pick("读取万物编辑器设置失败：", "Failed to read Everything Editor settings: ")) +
            (error.empty() ? path : error);
        session_.status_is_error = true;
        session_.preview_dirty = true;
        return false;
    }
    session_.params = loaded;
    session_.name_edit = trimText(loaded_name);
    if (session_.name_edit.empty()) session_.name_edit = everythingTypeLabel(session_.params.type);
    session_.preview_dirty = true;
    session_.status.clear();
    session_.status_is_error = false;
    session_.ensureMesh();
    focusPreview();
    if (properties_view_) properties_view_->resetScroll();
    session_.saved_settings_snapshot = core::serializeNaturalObjectSettings(session_.params, session_.name_edit);
    return true;
}

bool EverythingEditorWorkbench::saveWorkingSettings() {
    const std::string path = settingsFilePath();
    if (path.empty()) {
        session_.status = pick("请先保存项目后再保存万物编辑器设置",
                               "Save the project before saving Everything Editor settings");
        session_.status_is_error = true;
        ctx_.status.setStatusTransient(session_.status, 4.0f);
        return false;
    }
    const std::filesystem::path target = std::filesystem::u8path(path);
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
        session_.status =
            pick("无法创建脚本目录：", "Cannot create script directory: ") + target.parent_path().u8string();
        session_.status_is_error = true;
        ctx_.status.setStatusTransient(session_.status, 4.0f);
        return false;
    }
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        session_.status = pick("无法写入万物编辑器设置文件", "Cannot write Everything Editor settings file");
        session_.status_is_error = true;
        ctx_.status.setStatusTransient(session_.status, 4.0f);
        return false;
    }
    const std::string serialized = core::serializeNaturalObjectSettings(session_.params, session_.name_edit);
    out << serialized;
    out.flush();
    if (!out.good()) {
        session_.status = pick("保存万物编辑器设置失败", "Failed to save Everything Editor settings");
        session_.status_is_error = true;
        ctx_.status.setStatusTransient(session_.status, 4.0f);
        return false;
    }
    session_.saved_settings_snapshot = serialized;
    const std::string script_dir = ctx_.document.project_.scriptDirectory().empty()
                                       ? std::string("script")
                                       : ctx_.document.project_.scriptDirectory();
    const std::string relative = (std::filesystem::u8path(script_dir) / std::filesystem::u8path(kEverythingSettingsFile))
                                     .generic_u8string();
    session_.status = std::string(pick("已保存设置：", "Settings saved: ")) + relative;
    session_.status_is_error = false;
    ctx_.status.setStatusTransient(session_.status, 3.5f);
    return true;
}

void EverythingEditorWorkbench::focusPreview() {
    session_.ensureMesh();
    if (!session_.mesh_valid) return;
    const core::Aabb bounds = session_.mesh.mesh.bounds();
    const core::Vec3 center = (bounds.min + bounds.max) * 0.5f;
    const float extent = std::max({bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y,
                                   bounds.max.z - bounds.min.z, 0.1f});
    const float distance = std::max(0.55f, extent * 2.0f);
    preview_camera_.near_plane = std::max(0.01f, distance * 0.01f);
    preview_camera_.far_plane = std::max(100.0f, distance * 80.0f);
    preview_camera_.focus(center, distance);
    preview_camera_.yaw = session_.params.type == core::NaturalObjectType::RockSectioned ? 2.30f : -2.28f;
    preview_camera_.pitch = 0.30f;
}

void EverythingEditorWorkbench::prepare() {
    preview_rasterizer_.setSharedDevice(ctx_.window.d3dDevice(), ctx_.window.d3dContext());
    if (preview_rect_.w <= 0 || preview_rect_.h <= 0) {
        layoutWorkbench(ctx_.window.width(), ctx_.layout.bottom_bar_.y);
    }
    session_.ensureMesh();
}

void EverythingEditorWorkbench::onActivated() { session_.ensureMesh(); }

void EverythingEditorWorkbench::onDeactivated() { viewport_camera_.reset(); }

void EverythingEditorWorkbench::layoutWorkbench(int width, int height) {
    const int top = ctx_.layout.workbench_tabs_.h > 0
                        ? ctx_.layout.workbench_tabs_.y + ctx_.layout.workbench_tabs_.h
                        : ((ctx_.layout.top_bar_.h > 0) ? ctx_.layout.top_bar_.h : 46);
    const int header_h = 46;
    header_rect_ = WorkbenchRect{0, top, width, header_h};
    const int body_y = top + header_h;
    const int margin = 8;
    const int body_h = std::max(180, height - body_y - margin * 2);
    const int side_w = std::clamp(width / 5, 190, 300);
    const int props_w = std::clamp((width * 24) / 100, 260, 380);
    const int body_top = body_y + margin;
    presets_rect_ = WorkbenchRect{margin, body_top, side_w, body_h};
    const int preview_x = margin + side_w + margin;
    const int props_x = width - margin - props_w;
    preview_rect_ = WorkbenchRect{preview_x, body_top, std::max(80, props_x - margin - preview_x), body_h};
    props_rect_ = WorkbenchRect{props_x, body_top, props_w, body_h};
    if (header_view_) header_view_->setBounds(header_rect_.x, header_rect_.y, header_rect_.w, header_rect_.h);
    if (preset_view_) preset_view_->setBounds(presets_rect_.x, presets_rect_.y, presets_rect_.w, presets_rect_.h);
    if (preview_overlay_view_) {
        preview_overlay_view_->setBounds(preview_rect_.x, preview_rect_.y, preview_rect_.w, preview_rect_.h);
    }
    if (properties_view_) properties_view_->setBounds(props_rect_.x, props_rect_.y, props_rect_.w, props_rect_.h);
    preview_camera_.setViewport(std::max(1, preview_rect_.w), std::max(1, preview_rect_.h));
}

void EverythingEditorWorkbench::handleInput() {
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

bool EverythingEditorWorkbench::exportObject() {
    session_.ensureMesh();
    if (!session_.mesh_valid) {
        session_.status = session_.error.empty()
                              ? std::string(pick("当前参数无法生成网格体", "Cannot generate a mesh with these parameters"))
                              : session_.error;
        session_.status_is_error = true;
        ctx_.status.setStatusTransient(session_.status, 4.0f);
        return false;
    }
    std::string base_name = trimText(session_.name_edit);
    if (base_name.empty()) base_name = everythingTypeLabel(session_.params.type);
    base_name += "_" + std::to_string(session_.params.seed);
    std::string error;
    const std::string relative_path = ctx_.meshes.createGeneratedMesh(base_name, session_.mesh, &error);
    if (relative_path.empty()) {
        session_.status = error.empty() ? std::string(pick("创建网格体失败", "Failed to create mesh")) : error;
        session_.status_is_error = true;
        ctx_.status.setStatusTransient(session_.status, 4.0f);
        return false;
    }
    session_.status = std::string(pick("已导出到项目：", "Exported to project: ")) + relative_path;
    session_.status_is_error = false;
    ctx_.status.setStatusTransient(session_.status, 4.0f);
    return true;
}

core::ShadeEnv EverythingEditorWorkbench::previewEnv(const core::Vec3& background) const {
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

void EverythingEditorWorkbench::renderPreviewFrame() {
    if (preview_rect_.w <= 0 || preview_rect_.h <= 0) return;
    session_.ensureMesh();
    preview_frame_.resize(preview_rect_.w, preview_rect_.h);
    preview_camera_.setViewport(preview_rect_.w, preview_rect_.h);
    const core::Vec3 background(0.045f, 0.055f, 0.072f);
    preview_frame_.clear(background);
    core::ShadeEnv env = previewEnv(background);
    env.eye = preview_camera_.position();
    preview_rasterizer_.begin(preview_frame_, env, preview_camera_.view(), preview_camera_.projection());
    drawInfiniteViewportGrid(preview_rasterizer_, preview_camera_);
    if (session_.mesh_valid && !session_.mesh.mesh.empty()) {
        for (size_t i = 0; i < session_.mesh.parts.size(); ++i) {
            const core::SubMesh& part = session_.mesh.parts[i];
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
            // drawInstancedMesh 以首个实例的索引范围作为整批绘制区间；多材质槽需要逐个子网格提交。
            preview_rasterizer_.drawInstancedMesh(session_.mesh.mesh, std::vector<core::MeshInstance>{instance});
        }
        const bool show_wireframe = ctx_.view.show_mesh_wireframe_;
        const bool xray = ctx_.view.show_xray_;
        if (show_wireframe || xray) {
            const core::Vec3 color = xray ? core::Vec3(0.35f, 0.86f, 1.0f) : core::Vec3(0.15f, 0.19f, 0.25f);
            const float front_alpha = xray ? (show_wireframe ? 0.82f : 0.60f) : 0.88f;
            const float back_alpha = show_wireframe ? 0.26f : 0.18f;
            drawMeshWireframeEdges(preview_rasterizer_, session_.mesh.mesh, core::Mat4(), preview_camera_.position(),
                                   color, front_alpha, back_alpha, !xray, xray ? 0.0f : 0.5f);
        }
    }
    preview_rasterizer_.end();
}

bool EverythingEditorWorkbench::renderViewport() {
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

void EverythingEditorWorkbench::returnToMain() {
    viewport_camera_.reset();
    ctx_.workbenches.returnToMainWorkbench();
}

void EverythingEditorWorkbench::drawSelf(core::Ui& ui) {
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
