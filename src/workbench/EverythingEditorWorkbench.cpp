#include "workbench/EverythingEditorWorkbench.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include "workbench/EverythingEditorViews.h"
#include "editor/EditorContext.h"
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
#include "ui/UiScroll.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_everything_editor {

constexpr int kIdBack = 2150000;
constexpr int kIdPresetBase = 2150010;
constexpr int kIdNameField = 2150030;
constexpr int kIdSeedField = 2150031;
constexpr int kIdSliderBase = 2150040;
constexpr int kIdReset = 2150060;
constexpr int kIdCreate = 2150061;
constexpr int kIdMaterialDropdownBase = 2150070;
constexpr int kIdSectionCountBase = 2150080;
constexpr int kIdSaveSettings = 2150090;
constexpr int kIdPreviewMeshWireframe = 2150100;
constexpr int kIdPreviewXray = 2150101;
constexpr int kIdLeafStyleBase = 2150102;
constexpr const char* kEverythingSettingsFile = "everything_editor.pdscript";

constexpr int kPresetHeaderH = 24;
constexpr int kPresetRowH = 30;
constexpr int kPresetRowGap = 4;
constexpr int kPresetRowStep = kPresetRowH + kPresetRowGap;
constexpr int kPresetGroupGap = 8;
constexpr int kPropsHeaderH = 24;
constexpr int kPropsRowH = 26;
constexpr int kPropsRowStep = 32;

struct PresetGroup {
    core::NaturalObjectCategory category;
    core::NaturalObjectType types[3];
    int count = 0;
};

const PresetGroup kPresetGroups[] = {
    {core::NaturalObjectCategory::Rock,
     {core::NaturalObjectType::RockRounded, core::NaturalObjectType::RockSectioned, core::NaturalObjectType::RockLayered},
     3},
    {core::NaturalObjectCategory::Grass, {core::NaturalObjectType::GrassTuft, core::NaturalObjectType::GrassTall}, 2},
    {core::NaturalObjectCategory::Tree,
     {core::NaturalObjectType::TreeBroadleaf, core::NaturalObjectType::TreeConifer, core::NaturalObjectType::TreeShrub},
     3},
};

const char* categoryLabel(core::NaturalObjectCategory category) {
    switch (category) {
        case core::NaturalObjectCategory::Rock: return pick("石头", "Rocks");
        case core::NaturalObjectCategory::Grass: return pick("小草", "Grass");
        case core::NaturalObjectCategory::Tree: return pick("树木", "Trees");
    }
    return "";
}

core::Rgba categoryColor(core::NaturalObjectCategory category) {
    switch (category) {
        case core::NaturalObjectCategory::Rock: return core::rgba(164, 171, 182, 255);
        case core::NaturalObjectCategory::Grass: return core::rgba(116, 184, 104, 255);
        case core::NaturalObjectCategory::Tree: return core::rgba(86, 162, 126, 255);
    }
    return core::rgba(164, 171, 182, 255);
}

const char* typeLabel(core::NaturalObjectType type) {
    switch (type) {
        case core::NaturalObjectType::RockRounded: return pick("圆石", "Rounded Stone");
        case core::NaturalObjectType::RockSectioned: return pick("带截面岩块", "Sectioned Rock");
        case core::NaturalObjectType::RockLayered: return pick("层叠岩", "Layered Rock");
        case core::NaturalObjectType::GrassTuft: return pick("草丛", "Grass Tuft");
        case core::NaturalObjectType::GrassTall: return pick("高草", "Tall Grass");
        case core::NaturalObjectType::TreeBroadleaf: return pick("阔叶树", "Broadleaf Tree");
        case core::NaturalObjectType::TreeConifer: return pick("针叶树", "Conifer");
        case core::NaturalObjectType::TreeShrub: return pick("灌木", "Shrub");
        case core::NaturalObjectType::Count: break;
    }
    return "";
}

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

int presetsContentHeight() {
    int height = 0;
    for (const PresetGroup& group : kPresetGroups) height += kPresetHeaderH + group.count * kPresetRowStep + kPresetGroupGap;
    return height;
}

}  // namespace detail_everything_editor
using namespace detail_everything_editor;

EverythingEditorWorkbench::EverythingEditorWorkbench(EditorContext& ctx) : Workbench(ctx) {
    preview_rasterizer_.setSharedDevice(ctx.window.d3dDevice(), ctx.window.d3dContext());
    preview_rasterizer_.setMaterialAutoQuality(true);
    preview_camera_.fov_y_deg = 38.0f;
    preview_camera_.near_plane = 0.02f;
    preview_camera_.far_plane = 500.0f;
    if (!loadWorkingSettings()) selectPreset(core::NaturalObjectType::RockRounded);
    saved_settings_snapshot_ = core::serializeNaturalObjectSettings(params_, name_edit_);
    header_view_ = static_cast<EverythingEditorHeaderView*>(
        addChild(std::make_unique<EverythingEditorHeaderView>(*this)));
    preset_view_ = static_cast<EverythingEditorPresetView*>(
        addChild(std::make_unique<EverythingEditorPresetView>(*this)));
    preview_overlay_view_ = static_cast<EverythingEditorPreviewOverlayView*>(
        addChild(std::make_unique<EverythingEditorPreviewOverlayView>(*this)));
    properties_view_ = static_cast<EverythingEditorPropertiesView*>(
        addChild(std::make_unique<EverythingEditorPropertiesView>(*this)));
    presets_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    presets_scroll_view_->setRowStep(static_cast<float>(kPresetRowStep));
    presets_scroll_view_->setContentPainter([this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
        drawPresetContent(ui, x, y, w, h, scroll);
    });
    props_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    props_scroll_view_->setRowStep(static_cast<float>(kPropsRowStep));
    props_scroll_view_->setContentPainter([this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
        drawPropertiesContent(ui, x, y, w, h, scroll);
    });
    props_overlay_view_ = addChild(std::make_unique<core::UiFunctionNode>(
        [this](core::Ui& ui) { drawPropertiesOverlay(ui); }));
}

void EverythingEditorWorkbench::selectPreset(core::NaturalObjectType type) {
    params_ = core::defaultNaturalObjectParams(type);
    name_edit_ = typeLabel(type);
    preview_dirty_ = true;
    status_.clear();
    status_is_error_ = false;
    ensureMesh();
    focusPreview();
    if (props_scroll_view_) props_scroll_view_->resetScroll();
}

void EverythingEditorWorkbench::resetCurrent() {
    params_ = core::defaultNaturalObjectParams(params_.type);
    name_edit_ = typeLabel(params_.type);
    preview_dirty_ = true;
    status_.clear();
    status_is_error_ = false;
    ensureMesh();
    focusPreview();
    if (props_scroll_view_) props_scroll_view_->resetScroll();
}

void EverythingEditorWorkbench::randomizeSeed() {
    unsigned int next = params_.seed * 1664525u + 1013904223u;
    next ^= next >> 16;
    params_.seed = 1u + next % 99999u;
    markChanged();
}

void EverythingEditorWorkbench::markChanged() {
    preview_dirty_ = true;
    status_.clear();
    status_is_error_ = false;
}

void EverythingEditorWorkbench::refreshMaterialChoices() {
    const auto& library = ctx_.materials.materials_;
    if (material_choices_revision_ == library.revision() && !material_ids_.empty()) return;
    material_choices_revision_ = library.revision();
    material_labels_.clear();
    material_ids_.clear();
    material_ptrs_.clear();
    const std::string builtin_tag = std::string(" [") + pick("内置", "Built-in") + "]";
    const std::string project_tag = std::string(" [") + pick("项目", "Project") + "]";
    const std::string instance_tag = std::string(" [") + pick("实例", "Instance") + "]";
    auto append_material = [&](const core::MaterialAsset* material, const std::string& tag) {
        if (!material) return;
        material_labels_.push_back(material->name + tag);
        material_ids_.push_back(material->id);
    };
    for (const core::MaterialAsset* material : library.builtinMaterials()) append_material(material, builtin_tag);
    for (const core::MaterialAsset* material : library.projectMaterials()) append_material(material, project_tag);
    for (const core::MaterialAsset* material : library.instanceMaterials()) append_material(material, instance_tag);
    material_ptrs_.reserve(material_labels_.size());
    for (const std::string& label : material_labels_) material_ptrs_.push_back(label.c_str());
    material_synced_ids_[0].clear();
    material_synced_ids_[1].clear();
    material_indices_[0] = 0;
    material_indices_[1] = 0;
}

int EverythingEditorWorkbench::findMaterialIndex(const std::string& material_id) const {
    for (int i = 0; i < static_cast<int>(material_ids_.size()); ++i) {
        if (material_ids_[static_cast<size_t>(i)] == material_id) return i;
    }
    return -1;
}

std::string EverythingEditorWorkbench::settingsFilePath() const {
    if (ctx_.document.projectPath().empty()) return std::string();
    const std::filesystem::path project_root = std::filesystem::u8path(ctx_.document.projectPath()).parent_path();
    const std::string script_dir =
        ctx_.document.project_.scriptDirectory().empty() ? std::string("script") : ctx_.document.project_.scriptDirectory();
    return (project_root / std::filesystem::u8path(script_dir) / std::filesystem::u8path(kEverythingSettingsFile))
        .u8string();
}

bool EverythingEditorWorkbench::modified() const {
    return core::serializeNaturalObjectSettings(params_, name_edit_) != saved_settings_snapshot_;
}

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
        status_ = std::string(pick("读取万物编辑器设置失败：", "Failed to read Everything Editor settings: ")) +
                  (error.empty() ? path : error);
        status_is_error_ = true;
        preview_dirty_ = true;
        return false;
    }
    params_ = loaded;
    name_edit_ = trimText(loaded_name);
    if (name_edit_.empty()) name_edit_ = typeLabel(params_.type);
    preview_dirty_ = true;
    status_.clear();
    status_is_error_ = false;
    ensureMesh();
    focusPreview();
    if (props_scroll_view_) props_scroll_view_->resetScroll();
    saved_settings_snapshot_ = core::serializeNaturalObjectSettings(params_, name_edit_);
    return true;
}

bool EverythingEditorWorkbench::saveWorkingSettings() {
    const std::string path = settingsFilePath();
    if (path.empty()) {
        status_ = pick("请先保存项目后再保存万物编辑器设置", "Save the project before saving Everything Editor settings");
        status_is_error_ = true;
        ctx_.status.setStatusTransient(status_, 4.0f);
        return false;
    }
    const std::filesystem::path target = std::filesystem::u8path(path);
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
        status_ = pick("无法创建脚本目录：", "Cannot create script directory: ") + target.parent_path().u8string();
        status_is_error_ = true;
        ctx_.status.setStatusTransient(status_, 4.0f);
        return false;
    }
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        status_ = pick("无法写入万物编辑器设置文件", "Cannot write Everything Editor settings file");
        status_is_error_ = true;
        ctx_.status.setStatusTransient(status_, 4.0f);
        return false;
    }
    const std::string serialized = core::serializeNaturalObjectSettings(params_, name_edit_);
    out << serialized;
    out.flush();
    if (!out.good()) {
        status_ = pick("保存万物编辑器设置失败", "Failed to save Everything Editor settings");
        status_is_error_ = true;
        ctx_.status.setStatusTransient(status_, 4.0f);
        return false;
    }
    saved_settings_snapshot_ = serialized;
    const std::string script_dir =
        ctx_.document.project_.scriptDirectory().empty() ? std::string("script") : ctx_.document.project_.scriptDirectory();
    const std::string relative = (std::filesystem::u8path(script_dir) / std::filesystem::u8path(kEverythingSettingsFile))
                                     .generic_u8string();
    status_ = std::string(pick("已保存设置：", "Settings saved: ")) + relative;
    status_is_error_ = false;
    ctx_.status.setStatusTransient(status_, 3.5f);
    return true;
}

void EverythingEditorWorkbench::ensureMesh() {
    if (!preview_dirty_) return;
    preview_dirty_ = false;
    core::MeshAsset generated;
    std::string error;
    if (core::buildNaturalObjectMesh(params_, &generated, &error)) {
        mesh_ = std::move(generated);
        // 预览网格每次参数变化都会在相同地址重建；保持修订号为 0 并递增预览版本号，
        // 避免同拓扑换种子/调尺寸时命中旧的索引网格缓存。
        mesh_.mesh.revision = 0;
        ++preview_mesh_version_;
        mesh_valid_ = true;
        error_.clear();
    } else {
        mesh_ = core::MeshAsset();
        mesh_valid_ = false;
        error_ = error.empty() ? std::string(pick("生成网格体失败", "Failed to generate mesh")) : error;
    }
}

void EverythingEditorWorkbench::focusPreview() {
    ensureMesh();
    if (!mesh_valid_) return;
    const core::Aabb bounds = mesh_.mesh.bounds();
    const core::Vec3 center = (bounds.min + bounds.max) * 0.5f;
    const float extent = std::max({bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y,
                                   bounds.max.z - bounds.min.z, 0.1f});
    const float distance = std::max(0.55f, extent * 2.0f);
    preview_camera_.near_plane = std::max(0.01f, distance * 0.01f);
    preview_camera_.far_plane = std::max(100.0f, distance * 80.0f);
    preview_camera_.focus(center, distance);
    preview_camera_.yaw = params_.type == core::NaturalObjectType::RockSectioned ? 2.30f : -2.28f;
    preview_camera_.pitch = 0.30f;
}

void EverythingEditorWorkbench::prepare() {
    preview_rasterizer_.setSharedDevice(ctx_.window.d3dDevice(), ctx_.window.d3dContext());
    if (preview_rect_.w <= 0 || preview_rect_.h <= 0) {
        layoutWorkbench(ctx_.window.width(), ctx_.layout.bottom_bar_.y);
    }
    ensureMesh();
}

void EverythingEditorWorkbench::onActivated() { ensureMesh(); }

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

bool EverythingEditorWorkbench::exportObject() {
    ensureMesh();
    if (!mesh_valid_) {
        status_ = error_.empty() ? std::string(pick("当前参数无法生成网格体", "Cannot generate a mesh with these parameters"))
                                 : error_;
        status_is_error_ = true;
        ctx_.status.setStatusTransient(status_, 4.0f);
        return false;
    }
    std::string base_name = trimText(name_edit_);
    if (base_name.empty()) base_name = typeLabel(params_.type);
    base_name += "_" + std::to_string(params_.seed);
    std::string error;
    const std::string relative_path = ctx_.meshes.createGeneratedMesh(base_name, mesh_, &error);
    if (relative_path.empty()) {
        status_ = error.empty() ? std::string(pick("创建网格体失败", "Failed to create mesh")) : error;
        status_is_error_ = true;
        ctx_.status.setStatusTransient(status_, 4.0f);
        return false;
    }
    status_ = std::string(pick("已导出到项目：", "Exported to project: ")) + relative_path;
    status_is_error_ = false;
    ctx_.status.setStatusTransient(status_, 4.0f);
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
    ensureMesh();
    preview_frame_.resize(preview_rect_.w, preview_rect_.h);
    preview_camera_.setViewport(preview_rect_.w, preview_rect_.h);
    const core::Vec3 background(0.045f, 0.055f, 0.072f);
    preview_frame_.clear(background);
    core::ShadeEnv env = previewEnv(background);
    env.eye = preview_camera_.position();
    preview_rasterizer_.begin(preview_frame_, env, preview_camera_.view(), preview_camera_.projection());
    drawInfiniteViewportGrid(preview_rasterizer_, preview_camera_);
    if (mesh_valid_ && !mesh_.mesh.empty()) {
        for (size_t i = 0; i < mesh_.parts.size(); ++i) {
            const core::SubMesh& part = mesh_.parts[i];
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
            // drawInstancedMesh 以首个实例的索引范围作为整批绘制区间；多材质槽需要逐个子网格提交。
            preview_rasterizer_.drawInstancedMesh(mesh_.mesh, std::vector<core::MeshInstance>{instance});
        }
        const bool show_wireframe = ctx_.view.show_mesh_wireframe_;
        const bool xray = ctx_.view.show_xray_;
        if (show_wireframe || xray) {
            const core::Vec3 color = xray ? core::Vec3(0.35f, 0.86f, 1.0f) : core::Vec3(0.15f, 0.19f, 0.25f);
            const float front_alpha = xray ? (show_wireframe ? 0.82f : 0.60f) : 0.88f;
            const float back_alpha = show_wireframe ? 0.26f : 0.18f;
            drawMeshWireframeEdges(preview_rasterizer_, mesh_.mesh, core::Mat4(), preview_camera_.position(), color,
                                   front_alpha, back_alpha, !xray, xray ? 0.0f : 0.5f);
        }
    }
    preview_rasterizer_.end();
}

void EverythingEditorWorkbench::renderViewport() {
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

void EverythingEditorWorkbench::drawHeader(core::Ui& ui) {
    const WorkbenchRect& r = header_rect_;
    ui.fill(r.x, r.y, r.w, r.h, theme::palette().bar_bg);
    ui.fill(r.x, r.y + r.h - 1, r.w, 1, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const std::string save_label = std::string(pick("保存设置", "Save Settings")) + "  [" +
                                   ctx_.preferences.shortcuts_.get(ShortcutAction::Save).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    const int sw = std::max(126, ui.textWidth(save_label.c_str(), 13) + 28);
    const int text_max_w = std::max(100, r.w - bw - sw - 56);
    const int back_x = r.x + r.w - bw - 12;
    const int save_x = back_x - sw - 8;
    const std::string title = std::string(pick("万物编辑器", "Everything Editor")) + " · " + typeLabel(params_.type);
    ui.text(r.x + 16, r.y + 4, title.c_str(), theme::palette().text, 15, true, text_max_w);
    const bool has_error = status_is_error_ || (!error_.empty() && status_.empty());
    const std::string sub = !status_.empty()
                                ? status_
                                : (!error_.empty() ? error_
                                                   : std::string(pick("程序化自然物体 · 石头 / 小草 / 树木 · 实时三维预览",
                                                                      "Procedural nature objects · Rocks / Grass / Trees · Live 3D preview")));
    ui.text(r.x + 17, r.y + 25, sub.c_str(), has_error ? theme::palette().warning : theme::palette().text_faint, 11,
            false, text_max_w);
    if (ui.button(kIdSaveSettings, save_x, r.y + (r.h - 28) / 2, sw, 28, save_label.c_str(), false)) {
        saveWorkingSettings();
    }
    if (ui.button(kIdBack, back_x, r.y + (r.h - 28) / 2, bw, 28, back_label.c_str(), false)) {
        viewport_camera_.reset();
        ctx_.workbenches.returnToMainWorkbench();
    }
}

void EverythingEditorWorkbench::drawPresetPanel(core::Ui& ui) {
    const WorkbenchRect& r = presets_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    int top = r.y + 10;
    ui.header(cx, top, cw, pick("内置物体", "Built-in Objects"));
    top += 24;
    ui.text(cx, top, pick("石头 3 · 小草 2 · 树木 3", "Rocks 3 · Grass 2 · Trees 3"), theme::palette().text_faint, 10, false,
            cw);
    top += 18;
    const int scroll_top = top + 4;
    const int scroll_h = r.y + r.h - scroll_top - 8;
    const int content_h = presetsContentHeight();
    if (scroll_h < 32) {
        if (presets_scroll_view_) presets_scroll_view_->visible = false;
        return;
    }
    if (presets_scroll_view_) {
        presets_scroll_view_->visible = true;
        presets_scroll_view_->setBounds(r.x + 1, scroll_top, r.w - 2, scroll_h);
        presets_scroll_view_->setContentHeight(static_cast<float>(content_h));
    }
}

void EverythingEditorWorkbench::drawPresetContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                 int viewport_h, float scroll) {
    const int cx = viewport_x + 11;
    const int cw = viewport_w - 22;
    const int view_bottom = viewport_y + viewport_h;
    int y = viewport_y - static_cast<int>(std::lround(scroll));
    int picked_type = -1;
    const int row_w = cw - 10;
    for (const PresetGroup& group : kPresetGroups) {
        if (y + kPresetHeaderH > viewport_y && y < view_bottom) {
            const std::string count_label =
                std::string(categoryLabel(group.category)) + " (" + std::to_string(group.count) + ")";
            ui.fill(cx, y + 3, 4, 14, categoryColor(group.category));
            ui.text(cx + 12, y, count_label.c_str(), theme::palette().text, 12, true, cw - 12);
        }
        y += kPresetHeaderH;
        for (int i = 0; i < group.count; ++i) {
            const core::NaturalObjectType type = group.types[i];
            if (y + kPresetRowH > viewport_y && y < view_bottom) {
                const bool active = params_.type == type;
                if (ui.button(kIdPresetBase + static_cast<int>(type), cx, y, row_w, kPresetRowH, typeLabel(type), active)) {
                    picked_type = static_cast<int>(type);
                }
            }
            y += kPresetRowStep;
        }
        y += kPresetGroupGap;
    }
    if (picked_type >= 0) {
        const auto type = static_cast<core::NaturalObjectType>(picked_type);
        if (type != params_.type) selectPreset(type);
    }
}

void EverythingEditorWorkbench::drawPreviewOverlay(core::Ui& ui) {
    const WorkbenchRect& r = preview_rect_;
    if (r.w <= 0 || r.h <= 0) return;
    if (mesh_valid_) {
        const std::string title = std::string(pick("实时预览 · ", "Live Preview · ")) + typeLabel(params_.type);
        char stats[160] = {};
        std::snprintf(stats, sizeof(stats), "%s%zu  |  %s%zu", pick("顶点 ", "Vertices "),
                      mesh_.mesh.vertices.size(), pick("三角形 ", "Triangles "), mesh_.mesh.indices.size() / 3);
        int info_w = std::max(ui.textWidth(title.c_str(), 12, true), ui.textWidth(stats, 10, false)) + 24;
        info_w = std::clamp(info_w, 210, std::max(120, r.w - 24));
        ui.fill(r.x + 12, r.y + 12, info_w, 46, core::rgba(10, 14, 20, 195));
        ui.stroke(r.x + 12, r.y + 12, info_w, 46, core::rgba(255, 255, 255, 24));
        ui.text(r.x + 24, r.y + 18, title.c_str(), theme::palette().text, 12, true, info_w - 24);
        ui.text(r.x + 24, r.y + 36, stats, theme::palette().text_dim, 10, false, info_w - 24);
    } else {
        const int ew = std::min(std::max(180, r.w - 48), 420);
        const int eh = 64;
        const int ex = r.x + (r.w - ew) / 2;
        const int ey = r.y + (r.h - eh) / 2;
        ui.fill(ex, ey, ew, eh, core::rgba(10, 14, 20, 215));
        ui.stroke(ex, ey, ew, eh, theme::palette().warning);
        ui.text(ex + 12, ey + 12, pick("无法生成预览", "Preview unavailable"), theme::palette().warning, 12, true, ew - 24);
        ui.text(ex + 12, ey + 32, error_.empty() ? pick("请调整参数后重试", "Adjust the parameters and retry") : error_.c_str(),
                theme::palette().text_dim, 10, false, ew - 24);
    }
    const char* wireframe_label = tr(Str::ViewportShowMeshWireframe);
    const char* xray_label = tr(Str::ViewportShowXray);
    const int xray_w = std::max(86, ui.textWidth(xray_label, 11) + 24);
    const int wireframe_w = std::max(108, ui.textWidth(wireframe_label, 11) + 24);
    const int xray_x = r.x + r.w - 12 - xray_w;
    const int wireframe_x = xray_x - 8 - wireframe_w;
    const int toggle_y = r.y + 12;
    if (ui.button(kIdPreviewMeshWireframe, wireframe_x, toggle_y, wireframe_w, 26, wireframe_label,
                  ctx_.view.show_mesh_wireframe_)) {
        ctx_.preferences.setViewportShowMeshWireframe(!ctx_.view.show_mesh_wireframe_);
    }
    if (ui.button(kIdPreviewXray, xray_x, toggle_y, xray_w, 26, xray_label, ctx_.view.show_xray_)) {
        ctx_.preferences.setViewportShowXray(!ctx_.view.show_xray_);
    }
    const std::string hint = pick("右键拖动旋转 · 滚轮缩放 · 中键拖动平移",
                                  "Right-drag orbit · Wheel zoom · Middle-drag pan");
    const int hint_w = std::min(std::max(120, ui.textWidth(hint.c_str(), 10) + 20), std::max(60, r.w - 24));
    ui.fill(r.x + 12, r.y + r.h - 32, hint_w, 22, core::rgba(10, 14, 20, 180));
    ui.text(r.x + 22, r.y + r.h - 29, hint.c_str(), theme::palette().text_dim, 10, false, hint_w - 20);
    ui.stroke(r.x, r.y, r.w, r.h, theme::palette().panel_border);
}

void EverythingEditorWorkbench::drawProperties(core::Ui& ui) {
    const WorkbenchRect& r = props_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    const bool tree = core::naturalObjectCategory(params_.type) == core::NaturalObjectCategory::Tree;
    const bool sectioned = params_.type == core::NaturalObjectType::RockSectioned;
    int top = r.y + 10;
    ui.header(cx, top, cw, pick("物体参数", "Object Parameters"));
    top += kPropsHeaderH + 4;
    const int action_y = r.y + r.h - 40;
    const int scroll_top = top;
    const int scroll_h = std::max(0, action_y - 8 - scroll_top);
    const int content_h = 382 + (tree ? 90 : 0) + (sectioned ? 118 : 0);
    dice_tip_active_ = false;
    if (!props_scroll_view_) return;
    if (scroll_h < 32) {
        props_scroll_view_->visible = false;
        return;
    }
    props_scroll_view_->visible = true;
    props_scroll_view_->setBounds(r.x + 1, scroll_top, r.w - 2, scroll_h);
    props_scroll_view_->setContentHeight(static_cast<float>(content_h));
}

void EverythingEditorWorkbench::drawPropertiesContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                      int viewport_h, float scroll) {
    const int cx = viewport_x + 11;
    const int cw = viewport_w - 22;
    const bool rock = core::naturalObjectCategory(params_.type) == core::NaturalObjectCategory::Rock;
    const bool grass = core::naturalObjectCategory(params_.type) == core::NaturalObjectCategory::Grass;
    const bool tree = core::naturalObjectCategory(params_.type) == core::NaturalObjectCategory::Tree;
    const bool sectioned = params_.type == core::NaturalObjectType::RockSectioned;
    const core::NaturalObjectParams defaults = core::defaultNaturalObjectParams(params_.type);
    refreshMaterialChoices();
    const int row_w = cw - 10;
    const int view_bottom = viewport_y + viewport_h;
    int y = viewport_y - static_cast<int>(std::lround(scroll));
    bool changed = false;
    bool dice_hovered = false;
    int dice_tip_x = 0;
    int dice_tip_y = 0;
    auto rowVisible = [&](int row_y, int row_h) { return row_y + row_h > viewport_y && row_y < view_bottom; };
        if (rowVisible(y, 42)) {
            ui.text(cx, y, pick("资产名称", "Asset name"), theme::palette().text_dim, 10);
            ui.textField(kIdNameField, cx, y + 14, row_w, 24, &name_edit_);
        }
        y += 46;
        if (rowVisible(y, 42)) {
            ui.text(cx, y, pick("随机种子", "Random seed"), theme::palette().text_dim, 10);
            float seed_value = static_cast<float>(params_.seed);
            if (ui.numberField(kIdSeedField, cx, y + 14, row_w - 34, &seed_value, 1.0f, 99999.0f)) {
                params_.seed = static_cast<unsigned int>(std::lround(std::clamp(seed_value, 1.0f, 99999.0f)));
                changed = true;
            }
            const core::MouseState& mouse = ctx_.input.mouse;
            const int dice_size = 26;
            const int dice_x = cx + row_w - dice_size;
            const int dice_y = y + 13;
            const bool inside = mouse.x >= dice_x && mouse.y >= dice_y && mouse.x < dice_x + dice_size &&
                                mouse.y < dice_y + dice_size;
            const bool hovered = inside && !ctx_.ui.popupOpen();
            ui.blockRect(dice_x, dice_y, dice_size, dice_size);
            if (inside) ui.setCursorHand(true);
            bool dice_clicked = false;
            if (inside && mouse.left_pressed && !ctx_.ui.popupOpen()) random_dice_pressed_ = true;
            if (mouse.left_released && random_dice_pressed_) {
                dice_clicked = inside;
                random_dice_pressed_ = false;
            } else if (!mouse.left && !mouse.left_released) {
                random_dice_pressed_ = false;
            }
            if (hovered) {
                ui.roundedRect(dice_x, dice_y, dice_size, dice_size, 6, theme::palette().accent_soft);
            }
            const core::Rgba dice_color = dice_clicked || (random_dice_pressed_ && inside)
                                              ? theme::palette().text
                                              : (hovered ? theme::palette().accent : theme::palette().text_dim);
            const core::Rgba dice_face = hovered ? theme::palette().panel_bg_soft : theme::palette().panel_bg;
            const int icon_x = dice_x + (dice_size - 18) / 2;
            const int icon_y = dice_y + (dice_size - 18) / 2;
            ui.roundedRect(icon_x, icon_y, 18, 18, 4, dice_color);
            ui.roundedRect(icon_x + 2, icon_y + 2, 14, 14, 3, dice_face);
            ui.disk(icon_x + 5, icon_y + 5, 2, dice_color);
            ui.disk(icon_x + 13, icon_y + 5, 2, dice_color);
            ui.disk(icon_x + 9, icon_y + 9, 2, dice_color);
            ui.disk(icon_x + 5, icon_y + 13, 2, dice_color);
            ui.disk(icon_x + 13, icon_y + 13, 2, dice_color);
            if (hovered) {
                dice_hovered = true;
                dice_tip_x = dice_x + dice_size / 2;
                dice_tip_y = dice_y + dice_size + 4;
            }
            if (dice_clicked) {
                randomizeSeed();
                changed = true;
            }
        }
        y += 46;
        if (rowVisible(y, 20)) {
            ui.text(cx, y, pick("形状与细节", "Shape & Detail"), theme::palette().text, 12, true, row_w);
        }
        y += 22;
        auto drawSlider = [&](int index, const char* label, float* value, float lo, float hi, const char* suffix) {
            if (rowVisible(y, kPropsRowH)) {
                if (ui.slider(kIdSliderBase + index, cx, y, row_w, kPropsRowH, label, value, lo, hi, suffix)) {
                    changed = true;
                }
            }
            y += kPropsRowStep;
        };
        drawSlider(0, pick("整体大小", "Overall Size"), &params_.size, 0.25f, 3.0f, "x");
        drawSlider(1,
                   rock ? pick("高度比例", "Height Ratio") : (grass ? pick("草叶高度", "Blade Height") : pick("树高比例", "Tree Height")),
                   &params_.height, grass ? 0.40f : 0.30f, tree ? 2.20f : 2.00f, "");
        drawSlider(2,
                   rock ? pick("宽度比例", "Width Ratio") : (grass ? pick("展开宽度", "Spread") : pick("冠幅比例", "Crown Width")),
                   &params_.width, grass ? 0.30f : 0.25f, tree ? 2.20f : 2.00f, "");
        float detail_value = static_cast<float>(params_.detail);
        if (rowVisible(y, kPropsRowH)) {
            if (ui.slider(kIdSliderBase + 3, cx, y, row_w, kPropsRowH, pick("几何细节", "Geometry Detail"), &detail_value,
                          1.0f, 20.0f, "")) {
                const int detail = std::clamp(static_cast<int>(std::lround(detail_value)), 1, 20);
                if (detail != params_.detail) {
                    params_.detail = detail;
                    changed = true;
                }
            }
        }
        y += kPropsRowStep;
        drawSlider(4,
                   rock ? pick("表面粗糙度", "Surface Roughness")
                        : (grass ? pick("弯曲程度", "Bend") : pick("不规则度", "Irregularity")),
                   &params_.roughness, 0.0f, 1.0f, "");
        drawSlider(5,
                   rock ? pick("表面细碎度", "Surface Grit")
                        : (grass ? pick("草叶密度", "Blade Density") : pick("枝叶密度", "Foliage Density")),
                   &params_.density, 0.0f, 1.0f, "");
        if (tree) {
            if (rowVisible(y, 20)) {
                ui.text(cx, y, pick("树叶样式", "Foliage Style"), theme::palette().text_dim, 10, false, row_w);
            }
            y += 20;
            const int style_gap = 6;
            const int style_w = (row_w - style_gap) / 2;
            if (rowVisible(y, 28)) {
                if (ui.button(kIdLeafStyleBase, cx, y, style_w, 28, pick("凸面网格体", "Convex Mesh"),
                              params_.leaf_style == core::NaturalLeafStyle::ConvexCanopy)) {
                    if (params_.leaf_style != core::NaturalLeafStyle::ConvexCanopy) {
                        params_.leaf_style = core::NaturalLeafStyle::ConvexCanopy;
                        changed = true;
                    }
                }
                if (ui.button(kIdLeafStyleBase + 1, cx + style_w + style_gap, y, style_w, 28, pick("面片", "Cards"),
                              params_.leaf_style == core::NaturalLeafStyle::Cards)) {
                    if (params_.leaf_style != core::NaturalLeafStyle::Cards) {
                        params_.leaf_style = core::NaturalLeafStyle::Cards;
                        changed = true;
                    }
                }
            }
            y += 38;
        }
        if (sectioned) {
            if (rowVisible(y, 20)) {
                ui.text(cx, y, pick("截面", "Section"), theme::palette().text, 12, true, row_w);
            }
            y += 22;
            if (rowVisible(y, 28)) {
                ui.text(cx, y + 6, pick("截面数量", "Section Count"), theme::palette().text_dim, 10, false, row_w - 148);
                const int button_w = 68;
                const int button_x = cx + row_w - button_w * 2 - 4;
                if (ui.button(kIdSectionCountBase, button_x, y, button_w, 24, pick("单截面", "Single"),
                              params_.cut_count == 1)) {
                    if (params_.cut_count != 1) {
                        params_.cut_count = 1;
                        changed = true;
                    }
                }
                if (ui.button(kIdSectionCountBase + 1, button_x + button_w + 4, y, button_w, 24, pick("双截面", "Double"),
                              params_.cut_count == 2)) {
                    if (params_.cut_count != 2) {
                        params_.cut_count = 2;
                        changed = true;
                    }
                }
            }
            y += 32;
            drawSlider(6, pick("截面平整度", "Cut Flatness"), &params_.cut_flatness, 0.0f, 1.0f, "");
            drawSlider(7, pick("平整区域占比", "Flat Area Ratio"), &params_.cut_ratio, 0.0f, 1.0f, "");
        }
        if (rowVisible(y, 20)) {
            ui.text(cx, y, pick("材质", "Materials"), theme::palette().text, 12, true, row_w);
        }
        y += 22;
        auto drawMaterialRow = [&](int slot, const char* label, std::string* current, const std::string& fallback) {
            if (rowVisible(y, 28)) {
                ui.text(cx, y + 5, label, theme::palette().text_dim, 10, false, 112);
                if (material_synced_ids_[slot] != *current) {
                    material_synced_ids_[slot] = *current;
                    material_indices_[slot] = findMaterialIndex(*current);
                    if (material_indices_[slot] < 0 && !material_ids_.empty()) {
                        *current = fallback;
                        material_synced_ids_[slot] = fallback;
                        material_indices_[slot] = findMaterialIndex(fallback);
                        changed = true;
                    }
                    if (material_indices_[slot] < 0) material_indices_[slot] = 0;
                }
                ui.dropdown(kIdMaterialDropdownBase + slot, cx + 116, y, row_w - 116, 24, material_ptrs_.data(),
                            static_cast<int>(material_ptrs_.size()), &material_indices_[slot]);
                const int selected = material_indices_[slot];
                if (selected >= 0 && selected < static_cast<int>(material_ids_.size())) {
                    const std::string& chosen = material_ids_[static_cast<size_t>(selected)];
                    if (chosen != *current) {
                        *current = chosen;
                        material_synced_ids_[slot] = chosen;
                        changed = true;
                    }
                }
            }
            y += 32;
        };
        const char* primary_label = tree ? pick("树叶材质", "Leaf Material")
                                         : (grass ? pick("叶片材质", "Blade Material")
                                                  : pick("岩石材质", "Rock Material"));
        drawMaterialRow(0, primary_label, &params_.material_a, defaults.material_a);
        if (tree) drawMaterialRow(1, pick("树皮材质", "Bark Material"), &params_.material_b, defaults.material_b);
        if (rowVisible(y, 20)) {
            const std::string hint_text =
                ctx_.preferences.shortcuts_.get(ShortcutAction::Save).toString() +
                pick(" 保存设置 · 导出到项目后生成网格", " Save settings · Export to generate mesh");
            ui.text(cx, y, hint_text.c_str(), theme::palette().text_faint, 10, false, row_w);
        }
    dice_tip_active_ = dice_hovered;
    dice_tip_x_ = dice_tip_x;
    dice_tip_y_ = dice_tip_y;
    if (changed) markChanged();
}

void EverythingEditorWorkbench::drawPropertiesOverlay(core::Ui& ui) {
    const WorkbenchRect& r = props_rect_;
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    const int action_y = r.y + r.h - 40;
    if (dice_tip_active_) {
        const char* tip = pick("随机生成一个新种子", "Generate a new random seed");
        const int tip_w = ui.textWidth(tip, 11) + 16;
        const int tip_x = std::clamp(dice_tip_x_ - tip_w / 2, r.x + 4,
                                     std::max(r.x + 4, r.x + r.w - tip_w - 4));
        const int tip_y = std::min(dice_tip_y_, action_y - 26);
        ui.fill(tip_x, tip_y, tip_w, 22, theme::palette().panel_bg_soft);
        ui.stroke(tip_x, tip_y, tip_w, 22, theme::palette().panel_border);
        ui.text(tip_x + 8, tip_y + 3, tip, theme::palette().text, 11, false, tip_w - 16);
    }
    ui.fill(cx, action_y - 8, cw, 1, theme::palette().panel_border);
    const int reset_w = 96;
    if (ui.button(kIdReset, cx, action_y, reset_w, 28, pick("恢复默认", "Reset Defaults"), false)) resetCurrent();
    if (ui.buttonEnabled(kIdCreate, cx + reset_w + 8, action_y, cw - reset_w - 8, 28, pick("导出到项目", "Export to Project"),
                         true, nullptr, mesh_valid_)) {
        exportObject();
    }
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
