#include "workbench/StaticMeshEditorWorkbench.h"
#include "workbench/StaticMeshEditorViews.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "editor/EditorContext.h"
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
#include "physics/ColliderBuilder.h"
#include "render/MaterialLibrary.h"
#include "render/Mesh.h"
#include "render/MeshLod.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_static_mesh_editor {

constexpr int kIdBack = 2160000;
constexpr int kIdSave = 2160001;
constexpr int kIdCollisionBase = 2160010;
constexpr int kIdMaterialBase = 2160020;
constexpr int kIdPreviewMeshWireframe = 2160100;
constexpr int kIdPreviewXray = 2160101;
constexpr int kIdPreviewColliders = 2160102;
constexpr int kIdGenerateLods = 2160110;
constexpr int kIdLodPreviewBase = 2160120;
constexpr int kIdLodCountSlider = 2160130;
constexpr int kIdRemoveLods = 2160131;
constexpr int kRowStep = 52;

const char* collisionLabel(core::MeshDefaultCollision collision) {
    switch (collision) {
        case core::MeshDefaultCollision::Box: return pick("盒体", "Box");
        case core::MeshDefaultCollision::ComplexPolyhedron: return pick("复杂多面体", "Complex Poly");
        case core::MeshDefaultCollision::None: return pick("无", "None");
        case core::MeshDefaultCollision::Count: break;
    }
    return "";
}

}  // namespace detail_static_mesh_editor
using namespace detail_static_mesh_editor;

StaticMeshEditorWorkbench::StaticMeshEditorWorkbench(EditorContext& ctx) : Workbench(ctx) {
    preview_rasterizer_.setSharedDevice(ctx.window.d3dDevice(), ctx.window.d3dContext());
    preview_rasterizer_.setMaterialAutoQuality(true);
    preview_camera_.fov_y_deg = 38.0f;
    preview_camera_.near_plane = 0.02f;
    preview_camera_.far_plane = 500.0f;
    header_view_ = static_cast<StaticMeshEditorHeaderView*>(
        addChild(std::make_unique<StaticMeshEditorHeaderView>(*this)));
    preview_overlay_view_ = static_cast<StaticMeshEditorPreviewOverlayView*>(
        addChild(std::make_unique<StaticMeshEditorPreviewOverlayView>(*this)));
    properties_view_ = static_cast<StaticMeshEditorPropertiesView*>(
        addChild(std::make_unique<StaticMeshEditorPropertiesView>(*this)));
    props_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    props_scroll_view_->setRowStep(32.0f);
    props_scroll_view_->setContentPainter(
        [this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
            drawPropertiesContent(ui, x, y, w, h, scroll);
        });
}

int StaticMeshEditorWorkbench::openForMesh(const std::string& relative_path) {
    loaded_ = false;
    if (relative_path.empty()) {
        error_ = pick("网格体路径为空", "Mesh path is empty");
        return -1;
    }
    core::MeshAsset loaded;
    std::string error;
    if (!ctx_.meshes.loadAsset(relative_path, &loaded, &error)) {
        error_ = error.empty() ? std::string(pick("无法读取网格体", "Cannot read mesh")) : error;
        return -1;
    }
    auto published = core::makeMeshAsset(std::move(loaded), &error);
    if (!published) {
        error_ = error.empty() ? std::string(pick("网格体数据无效", "Invalid mesh data")) : error;
        return -1;
    }
    relative_path_ = relative_path;
    display_name_ = std::filesystem::u8path(relative_path).stem().u8string();
    if (display_name_.empty()) display_name_ = relative_path;
    mesh_ = *published;
    mesh_.mesh.revision = 0;
    ++preview_mesh_version_;
    loaded_ = true;
    dirty_ = false;
    error_.clear();
    status_.clear();
    status_is_error_ = false;
    if (props_scroll_view_) props_scroll_view_->resetScroll();
    lod_preview_ = 0;
    lod_message_.clear();
    viewport_camera_.reset();
    preview_camera_.fov_y_deg = 38.0f;
    focusPreview();
    rebuildColliderPreview();
    material_choices_revision_ = 0;
    material_ids_.clear();
    material_ptrs_.clear();
    material_indices_.clear();
    refreshMaterialChoices();
    return 0;
}

void StaticMeshEditorWorkbench::prepare() {
    preview_rasterizer_.setSharedDevice(ctx_.window.d3dDevice(), ctx_.window.d3dContext());
    if (preview_rect_.w <= 0 || preview_rect_.h <= 0) {
        layoutWorkbench(ctx_.window.width(), ctx_.layout.bottom_bar_.y);
    }
}

void StaticMeshEditorWorkbench::onActivated() { material_choices_revision_ = 0; }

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
    if (!loaded_ || !mesh_.bounds.valid()) return;
    const core::Aabb bounds = mesh_.bounds;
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

void StaticMeshEditorWorkbench::rebuildColliderPreview() {
    collider_preview_shape_ = core::ColliderShape();
    collider_preview_valid_ = false;
    if (!loaded_ || mesh_.mesh.empty()) return;
    const core::MeshDefaultCollision collision = mesh_.default_collision;
    core::ColliderBuildSettings settings;
    if (collision == core::MeshDefaultCollision::Box) {
        core::Mesh bounds_mesh;
        bounds_mesh.vertices.reserve(8);
        for (int corner = 0; corner < 8; ++corner) {
            const core::Vec3 p((corner & 1) ? mesh_.bounds.max.x : mesh_.bounds.min.x,
                               (corner & 2) ? mesh_.bounds.max.y : mesh_.bounds.min.y,
                               (corner & 4) ? mesh_.bounds.max.z : mesh_.bounds.min.z);
            bounds_mesh.vertices.emplace_back(p, core::Vec3(0.0f, 1.0f, 0.0f));
        }
        settings.lod = 2;
        collider_preview_shape_ = core::buildMeshColliderShape(bounds_mesh, settings, core::Vec3(1.0f), core::Vec3(0.0f),
                                                               core::Vec3(0.0f), core::Vec3(1.0f));
    } else if (collision == core::MeshDefaultCollision::ComplexPolyhedron && !mesh_.mesh.vertices.empty()) {
        collider_preview_shape_ = core::buildComplexPolyhedronColliderShape(
            mesh_.mesh, settings, core::Vec3(1.0f), core::Vec3(0.0f), core::Vec3(0.0f), core::Vec3(1.0f));
    }
    collider_preview_segments_.clear();
    core::buildColliderShapeWireSegments(collider_preview_shape_, &collider_preview_segments_);
    collider_preview_valid_ = !collider_preview_segments_.empty();
}

void StaticMeshEditorWorkbench::regenerateLods() {
    lod_message_.clear();
    if (!loaded_) return;
    core::MeshLodGenerationSettings settings;
    settings.lod_count = std::clamp(lod_count_setting_, 1, 6);
    std::vector<core::MeshLod> lods;
    std::string error;
    if (!core::generateMeshLods(mesh_, settings, &lods, &error)) {
        lod_message_ = error.empty() ? std::string(pick("自动 LOD 生成失败", "Automatic LOD generation failed")) : error;
        status_is_error_ = true;
        return;
    }
    mesh_.lods = std::move(lods);
    lod_preview_ = 0;
    dirty_ = true;
    status_.clear();
    status_is_error_ = false;
    ++preview_mesh_version_;
}

const core::Mesh* StaticMeshEditorWorkbench::previewMesh() const {
    if (lod_preview_ > 0 && lod_preview_ <= static_cast<int>(mesh_.lods.size())) {
        return &mesh_.lods[static_cast<size_t>(lod_preview_ - 1)].mesh;
    }
    return &mesh_.mesh;
}

const std::vector<core::SubMesh>* StaticMeshEditorWorkbench::previewParts() const {
    if (lod_preview_ > 0 && lod_preview_ <= static_cast<int>(mesh_.lods.size())) {
        return &mesh_.lods[static_cast<size_t>(lod_preview_ - 1)].parts;
    }
    return &mesh_.parts;
}

int StaticMeshEditorWorkbench::findMaterialIndex(const std::string& material_id) const {
    for (int i = 0; i < static_cast<int>(material_ids_.size()); ++i) {
        if (material_ids_[static_cast<size_t>(i)] == material_id) return i;
    }
    return -1;
}

void StaticMeshEditorWorkbench::refreshMaterialChoices() {
    const core::MaterialLibrary& library = ctx_.materials.materials_;
    const size_t slot_count = mesh_.materials.size();
    if (material_choices_revision_ == library.revision() && !material_ids_.empty()) {
        if (material_indices_.size() != slot_count) material_indices_.assign(slot_count, 0);
        return;
    }
    material_choices_revision_ = library.revision();
    material_labels_.clear();
    material_ids_.clear();
    material_ptrs_.clear();
    const std::string builtin_tag = std::string(" [") + pick("内置", "Built-in") + "]";
    const std::string project_tag = std::string(" [") + pick("项目", "Project") + "]";
    const std::string instance_tag = std::string(" [") + pick("实例", "Instance") + "]";
    auto append = [&](const core::MaterialAsset* material, const std::string& tag) {
        if (!material) return;
        material_labels_.push_back(material->name + tag);
        material_ids_.push_back(material->id);
    };
    for (const core::MaterialAsset* material : library.builtinMaterials()) append(material, builtin_tag);
    for (const core::MaterialAsset* material : library.projectMaterials()) append(material, project_tag);
    for (const core::MaterialAsset* material : library.instanceMaterials()) append(material, instance_tag);
    for (const core::MaterialSlot& slot : mesh_.materials) {
        if (findMaterialIndex(slot.material_id) >= 0) continue;
        const std::string shown = slot.material_id.empty() ? std::string(pick("（空）", "(Empty)")) : slot.material_id;
        material_labels_.push_back(shown + std::string(pick(" [缺失]", " [Missing]")));
        material_ids_.push_back(slot.material_id);
    }
    material_ptrs_.reserve(material_labels_.size());
    for (const std::string& label : material_labels_) material_ptrs_.push_back(label.c_str());
    material_indices_.assign(slot_count, 0);
    material_synced_ids_.assign(slot_count, std::string());
}

bool StaticMeshEditorWorkbench::saveMesh() {
    if (!loaded_ || relative_path_.empty()) return false;
    std::string error;
    if (!ctx_.meshes.saveEditedMesh(relative_path_, mesh_, &error)) {
        const std::string reason = error.empty() ? std::string(pick("未知错误", "Unknown error")) : error;
        status_ = std::string(pick("保存网格体设置失败：", "Failed to save mesh settings: ")) + reason;
        status_is_error_ = true;
        ctx_.status.setStatusTransient(status_, 4.5f);
        return false;
    }
    dirty_ = false;
    status_ = std::string(pick("已保存网格体设置（含 LOD 与默认碰撞体）：", "Mesh settings (LODs and default collider) saved: ")) +
              relative_path_;
    status_is_error_ = false;
    ctx_.status.setStatusTransient(status_, 3.5f);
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
    const core::Mesh* displayed_mesh = previewMesh();
    const std::vector<core::SubMesh>* displayed_parts = previewParts();
    if (loaded_ && displayed_mesh && !displayed_mesh->empty() && displayed_parts) {
        for (size_t i = 0; i < displayed_parts->size(); ++i) {
            const core::SubMesh& part = (*displayed_parts)[i];
            core::MeshInstance instance;
            instance.position = core::Vec3(0.0f);
            instance.scale = core::Vec3(1.0f);
            instance.instance_id = static_cast<unsigned long long>(i + 1);
            instance.mesh_version = preview_mesh_version_;
            instance.first_index = part.first_index;
            instance.index_count = part.index_count;
            instance.part_id = static_cast<unsigned int>(i);
            instance.resource = &mesh_;
            if (part.material_slot < mesh_.materials.size()) instance.material = mesh_.materials[part.material_slot];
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
        if (ctx_.view.show_colliders_ && collider_preview_valid_) {
            const core::Vec3 collider_color(0.25f, 0.85f, 0.95f);
            for (size_t i = 0; i + 1 < collider_preview_segments_.size(); i += 2) {
                preview_rasterizer_.drawLine(collider_preview_segments_[i], collider_preview_segments_[i + 1],
                                             collider_color, 0.92f, false, 0.0f, 0.0f, 0.0f, 1);
            }
        }
    }
    preview_rasterizer_.end();
}

void StaticMeshEditorWorkbench::renderViewport() {
    if (!visible || preview_rect_.w <= 0 || preview_rect_.h <= 0) return;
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
        viewport_camera_.reset();
        ctx_.workbenches.returnToMainWorkbench();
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

void StaticMeshEditorWorkbench::drawHeader(core::Ui& ui) {
    const WorkbenchRect& r = header_rect_;
    ui.fill(r.x, r.y, r.w, r.h, theme::palette().bar_bg);
    ui.fill(r.x, r.y + r.h - 1, r.w, 1, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const std::string save_label = std::string(pick("保存", "Save")) + "  [" +
                                   ctx_.preferences.shortcuts_.get(ShortcutAction::Save).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    const int sw = std::max(100, ui.textWidth(save_label.c_str(), 13) + 28);
    const int text_max_w = std::max(100, r.w - bw - sw - 56);
    const int back_x = r.x + r.w - bw - 12;
    const int save_x = back_x - sw - 8;
    const std::string title =
        std::string(pick("静态网格体编辑器", "Static Mesh Editor")) + " · " + (display_name_.empty() ? relative_path_ : display_name_);
    ui.text(r.x + 16, r.y + 4, title.c_str(), theme::palette().text, 15, true, text_max_w);
    const bool has_error = status_is_error_ || (!error_.empty() && status_.empty());
    const std::string sub =
        !status_.empty()
            ? status_
            : (!error_.empty() ? error_
                               : relative_path_ + std::string(pick(" · 默认碰撞体与默认材质写回 .pdmesh 资产",
                                                                    " · Default collider and materials saved into the .pdmesh asset")));
    ui.text(r.x + 17, r.y + 25, sub.c_str(), has_error ? theme::palette().warning : theme::palette().text_faint, 11,
            false, text_max_w);
    if (ui.button(kIdSave, save_x, r.y + (r.h - 28) / 2, sw, 28, save_label.c_str(), false)) saveMesh();
    if (ui.button(kIdBack, back_x, r.y + (r.h - 28) / 2, bw, 28, back_label.c_str(), false)) {
        viewport_camera_.reset();
        ctx_.workbenches.returnToMainWorkbench();
    }
}

void StaticMeshEditorWorkbench::drawProperties(core::Ui& ui) {
    const WorkbenchRect& r = props_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    refreshMaterialChoices();
    int top = r.y + 10;
    ui.header(cx, top, cw, pick("网格体设置", "Mesh Settings"));
    top += 28;
    const int scroll_top = top;
    const int scroll_h = std::max(0, r.y + r.h - 10 - scroll_top);
    if (scroll_h < 32) {
        if (props_scroll_view_) props_scroll_view_->visible = false;
        return;
    }
    const int slot_count = static_cast<int>(mesh_.materials.size());
    const int content_h = 70 + 26 + 34 + 74 + 26 + 160 + slot_count * kRowStep + 50;
    if (props_scroll_view_) {
        props_scroll_view_->visible = true;
        props_scroll_view_->setBounds(r.x + 1, scroll_top, r.w - 2, scroll_h);
        props_scroll_view_->setContentHeight(static_cast<float>(content_h));
    }
}

void StaticMeshEditorWorkbench::drawPropertiesContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                      int viewport_h, float scroll) {
    const int cx = viewport_x + 11;
    const int cw = viewport_w - 22;
    const int row_w = cw - 10;
    const int slot_count = static_cast<int>(mesh_.materials.size());
    const int view_bottom = viewport_y + viewport_h;
    int y = viewport_y - static_cast<int>(std::lround(scroll));
    auto rowVisible = [&](int row_y, int row_h) { return row_y + row_h > viewport_y && row_y < view_bottom; };

    if (rowVisible(y, 56)) {
        ui.text(cx, y, pick("资产", "Asset"), theme::palette().text_dim, 10, false, row_w);
        ui.text(cx, y + 15, relative_path_.c_str(), theme::palette().text, 11, true, row_w);
        char info[220] = {};
        std::snprintf(info, sizeof(info), "%s%zu  |  %s%zu  |  %s%zu", pick("顶点 ", "Verts "),
                      mesh_.mesh.vertices.size(), pick("三角形 ", "Tris "), mesh_.mesh.indices.size() / 3,
                      pick("材质槽 ", "Slots "), mesh_.materials.size());
        ui.text(cx, y + 37, info, theme::palette().text_faint, 10, false, row_w);
    }
    y += 70;

    if (rowVisible(y, 24)) ui.header(cx, y, row_w, pick("默认碰撞体", "Default Collider"));
    y += 26;
    const int button_gap = 6;
    const int button_w = std::max(48, (row_w - button_gap * 2) / 3);
    if (rowVisible(y, 32)) {
        static const core::MeshDefaultCollision kCollisions[3] = {
            core::MeshDefaultCollision::None, core::MeshDefaultCollision::Box,
            core::MeshDefaultCollision::ComplexPolyhedron};
        for (int i = 0; i < 3; ++i) {
            const bool active = mesh_.default_collision == kCollisions[i];
            if (ui.button(kIdCollisionBase + i, cx + i * (button_w + button_gap), y, button_w, 28,
                          collisionLabel(kCollisions[i]), active) &&
                !active) {
                mesh_.default_collision = kCollisions[i];
                rebuildColliderPreview();
                dirty_ = true;
                status_.clear();
                status_is_error_ = false;
            }
        }
    }
    y += 34;
    if (rowVisible(y, 56)) {
        ui.text(cx, y, pick("无：不生成内置碰撞体；盒体：包围盒；",
                            "None: no builtin collider; Box: bounds;"),
                theme::palette().text_faint, 10, false, row_w);
        ui.text(cx, y + 14, pick("复杂多面体：按空间块裁切外表面并提取真实凸包外轮廓；手动覆写不受影响。",
                                 "Complex Poly: voxel solid decomposition into adaptive convex hulls; overrides stay."),
                theme::palette().text_faint, 10, false, row_w);
    }
    y += 74;

    if (rowVisible(y, 24)) ui.header(cx, y, row_w, pick("自动 LOD", "Automatic LOD"));
    y += 26;
    const int action_gap = 6;
    const int action_w = std::max(72, (row_w - action_gap) / 2);
    if (rowVisible(y, 32)) {
        if (ui.button(kIdGenerateLods, cx, y, action_w, 28,
                      pick("生成 LOD", "Generate LODs"))) {
            regenerateLods();
        }
        if (ui.buttonEnabled(kIdRemoveLods, cx + action_w + action_gap, y, row_w - action_w - action_gap, 28,
                             pick("清除 LOD", "Clear LODs"), false, nullptr, !mesh_.lods.empty())) {
            mesh_.lods.clear();
            lod_preview_ = 0;
            dirty_ = true;
            ++preview_mesh_version_;
            lod_message_.clear();
        }
    }
    y += 34;
    if (rowVisible(y, 28)) {
        float count_value = static_cast<float>(lod_count_setting_);
        if (ui.slider(kIdLodCountSlider, cx, y, row_w - 24, 24, pick("LOD 总级数（含 LOD0）", "LOD count (incl. LOD0)"),
                      &count_value, 2.0f, 6.0f)) {
            const int count = std::clamp(static_cast<int>(std::lround(count_value)), 2, 6);
            if (count != lod_count_setting_) {
                lod_count_setting_ = count;
                if (auto_regenerate_lods_) regenerateLods();
            }
        }
    }
    y += 30;
    const int preview_count = 1 + static_cast<int>(mesh_.lods.size());
    const int preview_button_w = std::max(40, (row_w - 4 * 5) / 5);
    if (rowVisible(y, 28)) {
        for (int i = 0; i < preview_count && i < 6; ++i) {
            char label[16] = {};
            std::snprintf(label, sizeof(label), "LOD%d", i);
            if (ui.button(kIdLodPreviewBase + i, cx + i * (preview_button_w + 4), y, preview_button_w, 26,
                          label, lod_preview_ == i)) {
                lod_preview_ = i;
                ++preview_mesh_version_;
            }
        }
    }
    y += 30;
    {
        const core::Mesh* shown = previewMesh();
        const size_t shown_tris = shown ? shown->indices.size() / 3 : 0;
        char info[180] = {};
        std::snprintf(info, sizeof(info), "%s LOD%d  |  %s%zu", pick("当前预览", "Preview"), lod_preview_,
                      pick("三角形 ", "Tris "), shown_tris);
        if (rowVisible(y, 20)) ui.text(cx, y, info, theme::palette().text_dim, 10, false, row_w);
    }
    y += 18;
    if (!lod_message_.empty() && rowVisible(y, 20)) {
        ui.text(cx, y, lod_message_.c_str(), theme::palette().warning, 10, false, row_w);
    }
    y += 22;

    if (rowVisible(y, 24)) ui.header(cx, y, row_w, pick("默认材质", "Default Materials"));
    y += 26;
    for (int slot_index = 0; slot_index < slot_count; ++slot_index) {
        if (rowVisible(y, 48)) {
            core::MaterialSlot& material = mesh_.materials[static_cast<size_t>(slot_index)];
            const std::string current = material.material_id;
            int index = findMaterialIndex(current);
            if (index < 0) index = 0;
            if (material_indices_.size() != mesh_.materials.size()) material_indices_.assign(mesh_.materials.size(), 0);
            if (material_synced_ids_.size() != mesh_.materials.size()) {
                material_synced_ids_.assign(mesh_.materials.size(), std::string());
            }
            if (material_synced_ids_[static_cast<size_t>(slot_index)] != current) {
                material_synced_ids_[static_cast<size_t>(slot_index)] = current;
                material_indices_[static_cast<size_t>(slot_index)] = index;
            }
            const std::string label =
                slot_count == 1 ? std::string(pick("默认材质", "Default Material"))
                                : (std::string(pick("材质槽 ", "Slot ")) + std::to_string(slot_index + 1));
            ui.text(cx, y, label.c_str(), theme::palette().text_dim, 10, false, row_w);
            if (!material_ptrs_.empty()) {
                ui.dropdown(kIdMaterialBase + slot_index, cx, y + 16, row_w, 24, material_ptrs_.data(),
                            static_cast<int>(material_ptrs_.size()),
                            &material_indices_[static_cast<size_t>(slot_index)]);
                const int picked = material_indices_[static_cast<size_t>(slot_index)];
                if (picked >= 0 && picked < static_cast<int>(material_ids_.size())) {
                    const std::string& chosen = material_ids_[static_cast<size_t>(picked)];
                    if (chosen != current) {
                        material.material_id = chosen;
                        material.clearOverrides();
                        material_synced_ids_[static_cast<size_t>(slot_index)] = chosen;
                        dirty_ = true;
                        status_.clear();
                        status_is_error_ = false;
                    }
                }
            }
        }
        y += kRowStep;
    }
    if (rowVisible(y, 42)) {
        ui.text(cx, y, pick("保存后立即刷新引用组件；组件上已单独覆盖的材质槽保持不变。",
                            "Referencing components refresh after saving; per-component overrides stay."),
                theme::palette().text_faint, 10, false, row_w);
    }
}

void StaticMeshEditorWorkbench::drawPreviewOverlay(core::Ui& ui) {
    const WorkbenchRect& r = preview_rect_;
    if (r.w <= 0 || r.h <= 0) return;
    if (loaded_ && !mesh_.mesh.empty()) {
        const std::string title = display_name_;
        const core::Mesh* shown_mesh = previewMesh();
        char stats[180] = {};
        std::snprintf(stats, sizeof(stats), "LOD%d  |  %s%zu  |  %s%zu", lod_preview_, pick("顶点 ", "Vertices "),
                      shown_mesh ? shown_mesh->vertices.size() : 0, pick("三角形 ", "Triangles "),
                      shown_mesh ? shown_mesh->indices.size() / 3 : 0);
        const std::string slot_info = std::string("  |  ") + pick("材质槽 ", "Slots ") + std::to_string(mesh_.materials.size());
        const std::string stats_with_slots = std::string(stats) + slot_info;
        const std::string collision =
            std::string(pick("默认碰撞体：", "Default collider: ")) + collisionLabel(mesh_.default_collision);
        int info_w = std::max({ui.textWidth(title.c_str(), 12, true), ui.textWidth(stats, 10, false),
                               ui.textWidth(stats_with_slots.c_str(), 10, false),
                               ui.textWidth(collision.c_str(), 10, false)}) + 24;
        info_w = std::clamp(info_w, 210, std::max(120, r.w - 24));
        ui.fill(r.x + 12, r.y + 12, info_w, 62, core::rgba(10, 14, 20, 195));
        ui.stroke(r.x + 12, r.y + 12, info_w, 62, core::rgba(255, 255, 255, 24));
        ui.text(r.x + 24, r.y + 18, title.c_str(), theme::palette().text, 12, true, info_w - 24);
        ui.text(r.x + 24, r.y + 36, stats_with_slots.c_str(), theme::palette().text_dim, 10, false, info_w - 24);
        ui.text(r.x + 24, r.y + 52, collision.c_str(), theme::palette().text_dim, 10, false, info_w - 24);
    } else {
        const int ew = std::min(std::max(180, r.w - 48), 420);
        const int eh = 64;
        const int ex = r.x + (r.w - ew) / 2;
        const int ey = r.y + (r.h - eh) / 2;
        ui.fill(ex, ey, ew, eh, core::rgba(10, 14, 20, 215));
        ui.stroke(ex, ey, ew, eh, theme::palette().warning);
        ui.text(ex + 12, ey + 12, pick("无法显示网格体预览", "Mesh preview unavailable"), theme::palette().warning,
                12, true, ew - 24);
        ui.text(ex + 12, ey + 32, error_.empty() ? pick("请检查资产文件是否有效", "Check that the asset file is valid")
                                                 : error_.c_str(),
                theme::palette().text_dim, 10, false, ew - 24);
    }
    const char* wireframe_label = tr(Str::ViewportShowMeshWireframe);
    const char* xray_label = tr(Str::ViewportShowXray);
    const char* collider_label = tr(Str::ViewportShowColliders);
    const int collider_w = std::max(72, ui.textWidth(collider_label, 11) + 24);
    const int xray_w = std::max(72, ui.textWidth(xray_label, 11) + 24);
    const int wireframe_w = std::max(96, ui.textWidth(wireframe_label, 11) + 24);
    const int toggle_gap = 8;
    const int collider_x = r.x + r.w - 12 - collider_w;
    const int xray_x = collider_x - toggle_gap - xray_w;
    const int wireframe_x = xray_x - toggle_gap - wireframe_w;
    const int toggle_y = r.y + 12;
    if (ui.button(kIdPreviewMeshWireframe, wireframe_x, toggle_y, wireframe_w, 26, wireframe_label,
                  ctx_.view.show_mesh_wireframe_)) {
        ctx_.preferences.setViewportShowMeshWireframe(!ctx_.view.show_mesh_wireframe_);
    }
    if (ui.button(kIdPreviewXray, xray_x, toggle_y, xray_w, 26, xray_label, ctx_.view.show_xray_)) {
        ctx_.preferences.setViewportShowXray(!ctx_.view.show_xray_);
    }
    if (ui.button(kIdPreviewColliders, collider_x, toggle_y, collider_w, 26, collider_label, ctx_.view.show_colliders_)) {
        ctx_.preferences.setViewportShowColliders(!ctx_.view.show_colliders_);
    }
    const std::string hint = pick("右键拖动旋转 · 滚轮缩放 · 中键拖动平移",
                                  "Right-drag orbit · Wheel zoom · Middle-drag pan");
    const int hint_w = std::min(std::max(120, ui.textWidth(hint.c_str(), 10) + 20), std::max(60, r.w - 24));
    ui.fill(r.x + 12, r.y + r.h - 32, hint_w, 22, core::rgba(10, 14, 20, 180));
    ui.text(r.x + 22, r.y + r.h - 29, hint.c_str(), theme::palette().text_dim, 10, false, hint_w - 20);
    ui.stroke(r.x, r.y, r.w, r.h, theme::palette().panel_border);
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
