#include "workbench/MaterialEditorWorkbench.h"
#include "workbench/MaterialEditorViews.h"
#include "workbench/MaterialEditorNodeHelpers.h"
#include "workbench/MaterialEditorNodeGraphHelpers.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <set>

#include "editor/EditorContext.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorDocument.h"
#include "editor/MaterialService.h"
#include "editor/TextureService.h"
#include "editor/EditorPreferences.h"
#include "editor/ViewportGrid.h"
#include "i18n/I18n.h"
#include "render/MaterialLibrary.h"
#include "render/MaterialNodeClass.h"
#include "render/TextureAsset.h"
#include "scene/MaterialSlot.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {


using namespace detail_material_editor;

MaterialEditorWorkbench::MaterialEditorWorkbench(EditorContext& ctx) : Workbench(ctx) {
    EditorViewContext view_ctx = EditorViewContext::from(ctx);
    preview_rasterizer_.setSharedDevice(ctx.window.d3dDevice(), ctx.window.d3dContext());
    preview_rasterizer_.setMaterialAutoQuality(true);
    for (int i = 0; i < 3; ++i) preview_meshes_[i] = &sharedPreviewMesh(i);
    {
        const float saved = ctx_.preferences.settings_.material_editor_graph_ratio;
        if (std::isfinite(saved)) graph_ratio_ = std::clamp(saved, 0.50f, 0.80f);
    }
    header_view_ = static_cast<MaterialEditorHeaderView*>(addChild(std::make_unique<MaterialEditorHeaderView>(
        view_ctx, session_, [this]() {
            viewport_camera_.reset();
            ctx_.workbenches.returnToMainWorkbench();
        })));
    properties_view_ = static_cast<MaterialEditorPropertiesView*>(
        addChild(std::make_unique<MaterialEditorPropertiesView>(view_ctx, session_, *this)));
    node_graph_view_ = static_cast<MaterialEditorNodeGraphView*>(
        addChild(std::make_unique<MaterialEditorNodeGraphView>(view_ctx, session_, *this)));
    viewport_overlay_view_ = static_cast<MaterialEditorViewportOverlayView*>(
        addChild(std::make_unique<MaterialEditorViewportOverlayView>(session_)));
    splitter_view_ = static_cast<MaterialEditorSplitterView*>(
        addChild(std::make_unique<MaterialEditorSplitterView>(view_ctx, session_)));
}

bool MaterialEditorWorkbench::splitterHot() const {
    if (!visible) return false;
    if (session_.resizing_splitter_) return true;
    const core::MouseState& mouse = ctx_.input.mouse;
    return mouse.x >= splitter_rect_.x - 2 && mouse.x < splitter_rect_.x + splitter_rect_.w + 2 &&
           mouse.y >= splitter_rect_.y && mouse.y < splitter_rect_.y + splitter_rect_.h;
}

MaterialEditorWorkbench::~MaterialEditorWorkbench() = default;

void MaterialEditorWorkbench::resetMaterial() {
    session_.material_ = core::MaterialAsset();
    session_.material_id_.clear();
    session_.read_only_ = true;
    session_.is_instance_ = false;
    session_.dirty_ = false;
    session_.selected_node_ = -1;
    session_.selected_nodes_.clear();
    session_.drag_node_ = -1;
    session_.drag_group_ = false;
    session_.box_selecting_ = false;
    session_.box_select_moved_ = false;
    session_.box_select_base_.clear();
    if (properties_view_) properties_view_->reset();
    session_.linking_ = false;
    session_.link_press_active_ = false;
    session_.link_dragging_ = false;
    session_.link_menu_open_ = false;
    session_.inline_edit_node_ = -1;
    session_.inline_color_node_ = -1;
    session_.drag_reroute_link_ = -1;
    session_.drag_reroute_point_ = -1;
    session_.show_add_menu_ = false;
    session_.context_menu_open_ = false;
    session_.context_submenu_open_ = false;
    session_.context_menu_node_ = -1;
    session_.context_search_.clear();
    session_.right_pan_candidate_ = false;
    session_.right_pan_dragging_ = false;
    session_.right_menu_pending_ = false;
    if (session_.color_palette_node_ >= 0) ctx_.ui.closePopup();
    session_.color_palette_node_ = -1;
    session_.drag_node_moved_ = false;
    session_.drag_guide_v_ = false;
    session_.drag_guide_h_ = false;
    session_.pan_x_ = 0.0f;
    session_.pan_y_ = 0.0f;
    session_.zoom_ = 1.0f;
    session_.fit_graph_pending_ = true;
    viewport_camera_.reset();
}

int MaterialEditorWorkbench::openForMaterial(const std::string& material_id) {
    
    const core::MaterialAsset* found = ctx_.materials.materials_.find(material_id);
    if (!found) return -1;
    session_.material_ = *found;
    session_.material_id_ = session_.material_.id;
    session_.is_instance_ = session_.material_.is_instance;
    session_.read_only_ = !session_.is_instance_ && ctx_.materials.materials_.isReadOnly(session_.material_id_);
    session_.dirty_ = false;
    session_.selected_node_ = -1;
    session_.selected_nodes_.clear();
    session_.drag_node_ = -1;
    session_.drag_group_ = false;
    session_.box_selecting_ = false;
    session_.box_select_moved_ = false;
    session_.box_select_base_.clear();
    if (properties_view_) properties_view_->reset();
    session_.linking_ = false;
    session_.link_press_active_ = false;
    session_.link_dragging_ = false;
    session_.link_menu_open_ = false;
    session_.inline_edit_node_ = -1;
    session_.inline_color_node_ = -1;
    session_.drag_reroute_link_ = -1;
    session_.drag_reroute_point_ = -1;
    session_.show_add_menu_ = false;
    session_.context_menu_open_ = false;
    session_.context_submenu_open_ = false;
    session_.context_menu_node_ = -1;
    session_.context_search_.clear();
    session_.right_pan_candidate_ = false;
    session_.right_pan_dragging_ = false;
    session_.right_menu_pending_ = false;
    if (session_.color_palette_node_ >= 0) ctx_.ui.closePopup();
    session_.color_palette_node_ = -1;
    session_.drag_node_moved_ = false;
    session_.drag_guide_v_ = false;
    session_.drag_guide_h_ = false;
    session_.compile_error_.clear();
    session_.status_text_.clear();
    std::string error;
    if (core::generateMaterialPixelShader(session_.material_, &error).empty()) session_.compile_error_ = error;
    preview_camera_.fov_y_deg = 42.0f;
    preview_camera_.yaw = -2.35f;
    preview_camera_.pitch = 0.45f;
    preview_camera_.focus(core::Vec3(0.0f, 0.85f, 0.0f), 4.2f);
    session_.pan_x_ = 0.0f;
    session_.pan_y_ = 0.0f;
    session_.zoom_ = 1.0f;
    session_.fit_graph_pending_ = true;
    viewport_camera_.reset();
    return 0;
}

const MaterialEditorSession::NodeTexturePreview* MaterialEditorWorkbench::prepareNodeTexturePreview(
    const std::string& reference) {
    if (reference.empty() || !core::isTextureAssetReference(reference)) return nullptr;
    std::string path;
    int layer = core::kTextureLayerColor;
    core::splitTextureReference(reference, &path, &layer);
    const std::string abs = ctx_.textures.absolutePath(path).u8string();
    const std::string root = ctx_.textures.textureResourceDir();
    const unsigned long long rev = core::textureAssetRevision();
    auto it = session_.node_texture_previews_.find(reference);
    if (it != session_.node_texture_previews_.end() && it->second.revision == rev && it->second.root == root &&
        it->second.abs == abs && it->second.layer == layer) {
        return it->second.bgra.empty() ? nullptr : &it->second;
    }
    MaterialEditorSession::NodeTexturePreview& cache = session_.node_texture_previews_[reference];
    if (cache.image_id == 0) cache.image_id = session_.next_node_preview_image_id_++;
    // 每次实际重载都递增版本号，保证即使全局修订号未变，UI 也会重新上传图像。
    ++cache.version;
    if (cache.version == 0u) ++cache.version;
    cache.width = kNodeTexturePreviewCanvas;
    cache.height = kNodeTexturePreviewCanvas;
    cache.revision = rev;
    cache.root = root;
    cache.abs = abs;
    cache.layer = layer;
    cache.bgra.clear();
    std::vector<unsigned char> rgba;
    int width = 0;
    int height = 0;
    std::string error;
    if (!core::loadTextureLayer(abs, layer, &rgba, &width, &height, &error)) return nullptr;
    buildNodePreviewBgra(rgba, width, height, theme::palette().panel_bg, &cache.bgra);
    return cache.bgra.empty() ? nullptr : &cache;
}

void MaterialEditorWorkbench::replaceTexturePath(const std::string& old_path, const std::string& new_path) {
    bool changed = false;
    for (core::MaterialNode& node : session_.material_.graph.nodes) {
        std::string replaced;
        if (core::replaceTextureReference(node.texture, old_path, new_path, &replaced)) {
            node.texture = replaced;
            changed = true;
        }
    }
    for (core::MaterialTextureOverride& item : session_.material_.instance_texture_overrides) {
        std::string replaced;
        if (core::replaceTextureReference(item.path, old_path, new_path, &replaced)) {
            item.path = replaced;
            changed = true;
        }
    }
    if (changed) {
        session_.compile_error_.clear();
        std::string error;
        if (core::generateMaterialPixelShader(session_.material_, &error).empty()) session_.compile_error_ = error;
        if (properties_view_) properties_view_->invalidateTextureChoices();
    }
}

void MaterialEditorWorkbench::persistMaterialData() {
    if (session_.read_only_) return;
    if (session_.material_id_.rfind("project:", 0) != 0 && session_.material_id_.rfind("instance:", 0) != 0) return;
    if (session_.material_id_.empty()) return;
    const std::string resource_dir = ctx_.materials.materialResourceDir();
    if (resource_dir.empty()) return;
    if (ctx_.materials.materials_.saveProjectMaterial(session_.material_, resource_dir) == 0) session_.dirty_ = false;
}

void MaterialEditorWorkbench::recordInstanceOverride(const std::string& name, const core::Vec4& value) {
    if (!session_.is_instance_) return;
    for (core::MaterialParamOverride& item : session_.material_.instance_overrides) {
        if (item.name == name) {
            item.value = value;
            return;
        }
    }
    session_.material_.instance_overrides.push_back(core::MaterialParamOverride{name, value});
}

void MaterialEditorWorkbench::recordInstanceTextureOverride(const std::string& name, const std::string& path) {
    if (!session_.is_instance_) return;
    for (core::MaterialTextureOverride& item : session_.material_.instance_texture_overrides) {
        if (item.name == name) {
            item.path = path;
            return;
        }
    }
    session_.material_.instance_texture_overrides.push_back(core::MaterialTextureOverride{name, path});
}

bool MaterialEditorWorkbench::isInstanceTextureOverridden(const std::string& name) const {
    for (const core::MaterialTextureOverride& item : session_.material_.instance_texture_overrides) {
        if (item.name == name) return true;
    }
    return false;
}

void MaterialEditorWorkbench::resetInstanceTextureOverride(const std::string& name, int node_id) {
    if (!session_.is_instance_) return;
    session_.material_.instance_texture_overrides.erase(
        std::remove_if(session_.material_.instance_texture_overrides.begin(), session_.material_.instance_texture_overrides.end(),
                       [&](const core::MaterialTextureOverride& item) { return item.name == name; }),
        session_.material_.instance_texture_overrides.end());
    const core::MaterialAsset* base = ctx_.materials.materials_.find(session_.material_.base_material_id);
    core::MaterialNode* node = core::findMaterialNode(session_.material_, node_id);
    if (base && node) {
        const std::vector<core::MaterialTextureInfo> base_textures = core::enumerateMaterialTextures(*base);
        for (const core::MaterialTextureInfo& info : base_textures) {
            if (info.name != name) continue;
            node->texture = info.path;
            node->srgb = info.srgb;
            node->normal_map = info.normal_map;
            break;
        }
    }
    commitMaterial(false);
}

int MaterialEditorWorkbench::nextNodeId() const {
    int max_id = 100;
    for (const core::MaterialNode& node : session_.material_.graph.nodes) max_id = std::max(max_id, node.id);
    return max_id + 1;
}

core::MaterialNode* MaterialEditorWorkbench::selectedNode() {
    if (session_.selected_node_ < 0) return nullptr;
    return core::findMaterialNode(session_.material_, session_.selected_node_);
}

void MaterialEditorWorkbench::clearNodeSelection() {
    session_.selected_node_ = -1;
    session_.selected_nodes_.clear();
}

void MaterialEditorWorkbench::selectSingleNode(int node_id) {
    session_.selected_nodes_.clear();
    if (node_id >= 0 && core::findMaterialNode(session_.material_, node_id)) {
        session_.selected_node_ = node_id;
        session_.selected_nodes_.push_back(node_id);
    } else {
        session_.selected_node_ = -1;
    }
}

bool MaterialEditorWorkbench::isNodeSelected(int node_id) const {
    return std::find(session_.selected_nodes_.begin(), session_.selected_nodes_.end(), node_id) != session_.selected_nodes_.end();
}

void MaterialEditorWorkbench::pruneNodeSelection() {
    session_.selected_nodes_.erase(
        std::remove_if(session_.selected_nodes_.begin(), session_.selected_nodes_.end(),
                       [this](int id) { return core::findMaterialNode(session_.material_, id) == nullptr; }),
        session_.selected_nodes_.end());
    if (session_.selected_node_ >= 0 && !isNodeSelected(session_.selected_node_)) {
        session_.selected_node_ = session_.selected_nodes_.empty() ? -1 : session_.selected_nodes_.back();
    }
    if (session_.selected_nodes_.empty()) session_.selected_node_ = -1;
}

void MaterialEditorWorkbench::commitMaterial(bool save_file) {
    session_.dirty_ = true;
    session_.compile_error_.clear();
    std::string error;
    if (core::generateMaterialPixelShader(session_.material_, &error).empty()) session_.compile_error_ = error;
    const bool project_material = session_.material_id_.rfind("project:", 0) == 0;
    const bool instance_material = session_.material_id_.rfind("instance:", 0) == 0;
    if (!save_file) {
        if (!session_.read_only_) {
            // 仅更新内存中的材质库以便预览与缩略图实时刷新，不写入磁盘。
            if (project_material || instance_material) {
                if (core::MaterialAsset* cached = ctx_.materials.materials_.findMutable(session_.material_id_)) {
                    *cached = session_.material_;
                }
                ctx_.materials.materials_.touch();
            }
            session_.status_text_ = pick("未保存", "Unsaved");
        }
        return;
    }
    if (save_file && !session_.read_only_ && (project_material || instance_material)) {
        const std::string resource_dir = ctx_.materials.materialResourceDir();
        if (!resource_dir.empty() &&
            ctx_.materials.materials_.saveProjectMaterial(session_.material_, resource_dir) == 0) {
            session_.dirty_ = false;
            session_.status_text_ = session_.is_instance_ ? pick("实例已保存", "Instance saved") : pick("已保存", "Saved");
        } else {
            session_.status_text_ = pick("保存失败：请先保存项目", "Save failed: save the project first");
        }
    }
}

void MaterialEditorWorkbench::addNodeOfType(const char* type, float graph_x, float graph_y) {
    if (!canEditGraph() || !type) return;
    const int id = nextNodeId();
    core::MaterialNode node = makeMaterialNode(type, id, graph_x, graph_y);
    session_.material_.graph.nodes.push_back(node);
    selectSingleNode(node.id);
    commitMaterial(false);
}

void MaterialEditorWorkbench::fitGraphToView(int canvas_x, int canvas_y, int canvas_w, int canvas_h) {
    (void)canvas_x;
    (void)canvas_y;
    if (session_.material_.graph.nodes.empty()) {
        session_.pan_x_ = 0.0f;
        session_.pan_y_ = 0.0f;
        session_.zoom_ = 1.0f;
        return;
    }
    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float max_y = std::numeric_limits<float>::lowest();
    for (const core::MaterialNode& node : session_.material_.graph.nodes) {
        min_x = std::min(min_x, node.x);
        min_y = std::min(min_y, node.y - 20.0f);
        max_x = std::max(max_x, node.x + static_cast<float>(nodeWidth()));
        max_y = std::max(max_y, node.y + static_cast<float>(nodeHeight(node)));
    }
    const float pad = 24.0f;
    const float span_x = std::max(1.0f, max_x - min_x);
    const float span_y = std::max(1.0f, max_y - min_y);
    const float avail_w = std::max(40.0f, static_cast<float>(canvas_w) - pad * 2.0f);
    const float avail_h = std::max(40.0f, static_cast<float>(canvas_h) - pad * 2.0f);
    session_.zoom_ = std::clamp(std::min(avail_w / span_x, avail_h / span_y), 0.25f, 1.0f);
    const float center_x = (min_x + max_x) * 0.5f;
    const float center_y = (min_y + max_y) * 0.5f;
    session_.pan_x_ = static_cast<float>(canvas_w) * 0.5f - 8.0f - center_x * session_.zoom_;
    session_.pan_y_ = static_cast<float>(canvas_h) * 0.5f - 8.0f - center_y * session_.zoom_;
}

void MaterialEditorWorkbench::deleteNode(int node_id) {
    if (!canEditGraph() || node_id < 0) return;
    const core::MaterialNode* node = core::findMaterialNode(session_.material_, node_id);
    if (!node || node->type == "output") return;
    if (session_.color_palette_node_ == node_id) {
        ctx_.ui.closePopup();
        session_.color_palette_node_ = -1;
    }
    session_.material_.graph.nodes.erase(
        std::remove_if(session_.material_.graph.nodes.begin(), session_.material_.graph.nodes.end(),
                       [node_id](const core::MaterialNode& item) { return item.id == node_id; }),
        session_.material_.graph.nodes.end());
    removeNodeLinks(node_id);
    session_.selected_nodes_.erase(std::remove(session_.selected_nodes_.begin(), session_.selected_nodes_.end(), node_id), session_.selected_nodes_.end());
    if (session_.selected_node_ == node_id) session_.selected_node_ = session_.selected_nodes_.empty() ? -1 : session_.selected_nodes_.back();
    if (session_.drag_node_ == node_id) session_.drag_node_ = -1;
    if (session_.inline_edit_node_ == node_id) session_.inline_edit_node_ = -1;
    if (session_.inline_color_node_ == node_id) session_.inline_color_node_ = -1;
    if (session_.context_menu_node_ == node_id) session_.context_menu_node_ = -1;
}

void MaterialEditorWorkbench::removeNodeLinks(int node_id) {
    if (!canEditGraph() || node_id < 0) return;
    session_.material_.graph.links.erase(
        std::remove_if(session_.material_.graph.links.begin(), session_.material_.graph.links.end(),
                       [node_id](const core::MaterialLink& link) {
                           return link.from_node == node_id || link.to_node == node_id;
                       }),
        session_.material_.graph.links.end());
    commitMaterial(false);
}

void MaterialEditorWorkbench::layoutWorkbench(int width, int height) {
    const int top_h = ctx_.layout.workbench_tabs_.h > 0
                          ? ctx_.layout.workbench_tabs_.y + ctx_.layout.workbench_tabs_.h
                          : ((ctx_.layout.top_bar_.h > 0) ? ctx_.layout.top_bar_.h : 46);
    const int header_h = 46;
    header_rect_ = WorkbenchRect{0, top_h, width, header_h};
    const int body_y = top_h + header_h;
    const int margin = 8;
    const int avail_h = std::max(0, height - body_y - margin * 2);
    const int avail_w = std::max(200, width - margin * 2);
    // outer horizontal: left column = vertical { preview viewport, material params }, right = node graph.
    graph_ratio_ = std::clamp(graph_ratio_, 0.50f, 0.80f);
    const int graph_w = std::clamp(static_cast<int>(static_cast<float>(avail_w) * graph_ratio_), 160, avail_w);
    const int left_w = std::max(180, avail_w - graph_w - margin);
    const int view_h = std::clamp(avail_h * 58 / 100, 170, 640);
    viewport_rect_ = WorkbenchRect{margin, body_y + margin, left_w, view_h};
    const int props_y = viewport_rect_.y + viewport_rect_.h + margin;
    props_rect_ = WorkbenchRect{margin, props_y, left_w, std::max(120, body_y + margin + avail_h - props_y)};
    const int graph_x = margin + left_w + margin;
    graph_rect_ = WorkbenchRect{graph_x, body_y + margin, std::max(160, avail_w - left_w - margin), avail_h};
    splitter_rect_ = WorkbenchRect{margin + left_w + 1, body_y + margin, 6, avail_h};
    preview_camera_.setViewport(std::max(1, viewport_rect_.w), std::max(1, viewport_rect_.h));
    if (header_view_) header_view_->setBounds(header_rect_.x, header_rect_.y, header_rect_.w, header_rect_.h);
    if (properties_view_) properties_view_->setBounds(props_rect_.x, props_rect_.y, props_rect_.w, props_rect_.h);
    if (node_graph_view_) node_graph_view_->setBounds(graph_rect_.x, graph_rect_.y, graph_rect_.w, graph_rect_.h);
    if (viewport_overlay_view_) {
        viewport_overlay_view_->setBounds(viewport_rect_.x, viewport_rect_.y, viewport_rect_.w, viewport_rect_.h);
    }
    if (splitter_view_) splitter_view_->setBounds(splitter_rect_.x, splitter_rect_.y, splitter_rect_.w, splitter_rect_.h);
}

void MaterialEditorWorkbench::handleInput() {
    if (!visible || session_.material_id_.empty()) return;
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
    if (!ctx_.ui.popupOpen() && canEditGraph() &&
        ctx_.preferences.shortcuts_.pressed(ShortcutAction::Delete, input)) {
        std::vector<int> ids = session_.selected_nodes_;
        if (ids.empty() && session_.selected_node_ >= 0) ids.push_back(session_.selected_node_);
        bool deleted = false;
        for (int id : ids) {
            const core::MaterialNode* node = core::findMaterialNode(session_.material_, id);
            if (!node || node->type == "output") continue;
            deleteNode(id);
            deleted = true;
        }
        if (deleted) commitMaterial(false);
    }
    const bool over_popup = ctx_.ui.popupOpen() && ctx_.ui.popupContains(mouse.x, mouse.y);
    const bool over_splitter = !over_popup && mouse.x >= splitter_rect_.x - 2 &&
                               mouse.x < splitter_rect_.x + splitter_rect_.w + 2 &&
                               mouse.y >= splitter_rect_.y && mouse.y < splitter_rect_.y + splitter_rect_.h;
    const int toolbar_h = 34;
    const bool over_graph_canvas =
        !ctx_.ui.popupOpen() && !session_.resizing_splitter_ && mouse.x >= graph_rect_.x + 1 &&
        mouse.x < graph_rect_.x + graph_rect_.w - 1 && mouse.y >= graph_rect_.y + toolbar_h &&
        mouse.y < graph_rect_.y + graph_rect_.h - 1;
    if (over_graph_canvas && !input.wheel_consumed && mouse.wheel != 0) {
        session_.zoom_ = std::clamp(session_.zoom_ + static_cast<float>(mouse.wheel) * 0.1f, 0.25f, 2.0f);
    }
    const bool was_resizing = session_.resizing_splitter_;
    if (mouse.left_pressed && over_splitter) session_.resizing_splitter_ = true;
    if (!mouse.left) session_.resizing_splitter_ = false;
    if (session_.resizing_splitter_) {
        const int margin = 8;
        const int avail_w = std::max(200, ctx_.window.width() - margin * 2);
        const int left_w = std::max(0, mouse.x - margin);
        const float ratio = static_cast<float>(avail_w - left_w - margin) / static_cast<float>(avail_w);
        const float clamped = std::clamp(ratio, 0.50f, 0.80f);
        if (std::fabs(clamped - graph_ratio_) > 1e-4f) {
            graph_ratio_ = clamped;
            ctx_.preferences.settings_.material_editor_graph_ratio = graph_ratio_;
            layoutWorkbench(ctx_.window.width(), ctx_.layout.bottom_bar_.y);
        }
    } else if (was_resizing) {
        ctx_.preferences.saveSettings();
    }
    const bool inside_viewport = !over_popup && !session_.resizing_splitter_ && mouse.x >= viewport_rect_.x &&
                                 mouse.y >= viewport_rect_.y && mouse.x < viewport_rect_.x + viewport_rect_.w &&
                                 mouse.y < viewport_rect_.y + viewport_rect_.h;
    ViewportCameraControl control;
    control.pointer_in_viewport = inside_viewport;
    control.allow_keyboard = inside_viewport && !ctx_.ui.popupOpen();
    control.dt = input.delta_time;
    control.speed = 0.6f;
    viewport_camera_.update(preview_camera_, input, control);
}

core::ShadeEnv MaterialEditorWorkbench::previewEnv(const core::Vec3& background) const {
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
    env.sun.direction = core::normalize(core::Vec3(-0.45f, -0.85f, -0.35f));
    env.sun.color = core::Vec3(1.0f, 0.98f, 0.95f);
    env.sun.intensity = 1.8f;
    env.ambient_sky = core::Vec3(0.52f, 0.55f, 0.60f);
    env.ambient_ground = core::Vec3(0.32f, 0.33f, 0.36f);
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

void MaterialEditorWorkbench::renderPreviewFrame() {
    if (session_.material_id_.empty() || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return;
    preview_frame_.resize(viewport_rect_.w, viewport_rect_.h);
    preview_camera_.setViewport(viewport_rect_.w, viewport_rect_.h);
    const core::Vec3 background(0.075f, 0.085f, 0.10f);
    preview_frame_.clear(background);
    core::ShadeEnv env = previewEnv(background);
    preview_rasterizer_.begin(preview_frame_, env, preview_camera_.view(), preview_camera_.projection());
    drawInfiniteViewportGrid(preview_rasterizer_, preview_camera_);
    const std::string preview_id = ctx_.materials.materials_.find(session_.material_.id) ? session_.material_.id : session_.material_id_;
    core::MeshInstance inst;
    inst.position = core::Vec3(0.0f, 0.85f, 0.0f);
    inst.scale = core::Vec3(1.6f);
    inst.albedo = core::Vec3(0.8f, 0.8f, 0.8f);
    inst.material.material_id = preview_id;
    preview_rasterizer_.drawInstancedMesh(*preview_meshes_[std::clamp(session_.preview_shape_, 0, 2)],
                                           std::vector<core::MeshInstance>{inst});
    preview_rasterizer_.end();
}

void MaterialEditorWorkbench::prepare() {
    if (session_.material_id_.empty()) return;
    if (viewport_rect_.w <= 0 || viewport_rect_.h <= 0) {
        layoutWorkbench(ctx_.window.width(), ctx_.layout.bottom_bar_.y);
    }
    constexpr int kWarmSize = 64;
    const core::Vec3 background(0.075f, 0.085f, 0.10f);
    core::FrameBuffer warm_frame;
    warm_frame.resize(kWarmSize, kWarmSize);
    warm_frame.clear(background);
    core::OrbitCamera warm_camera = preview_camera_;
    warm_camera.setViewport(kWarmSize, kWarmSize);
    core::ShadeEnv env = previewEnv(background);
    env.eye = warm_camera.position();
    preview_rasterizer_.begin(warm_frame, env, warm_camera.view(), warm_camera.projection());
    if (preview_rasterizer_.usingGpu()) {
        const std::string preview_id = ctx_.materials.materials_.find(session_.material_.id) ? session_.material_.id : session_.material_id_;
        core::MeshInstance inst;
        inst.position = core::Vec3(0.0f, 0.85f, 0.0f);
        inst.scale = core::Vec3(1.6f);
        inst.albedo = core::Vec3(0.8f, 0.8f, 0.8f);
        inst.material.material_id = preview_id;
        preview_rasterizer_.drawInstancedMesh(*preview_meshes_[std::clamp(session_.preview_shape_, 0, 2)],
                                               std::vector<core::MeshInstance>{inst});
    }
    preview_rasterizer_.end();
}

bool MaterialEditorWorkbench::renderViewport() {
    if (!visible || session_.material_id_.empty() || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return true;
    renderPreviewFrame();
    unsigned char* surface = ctx_.window.surface();
    const int surface_w = ctx_.window.width();
    const int surface_h = ctx_.window.height();
    const bool gpu_canvas = preview_rasterizer_.usingGpu();
    if (!gpu_canvas || !preview_rasterizer_.copyGpuCanvasTo(surface, surface_w, surface_h, viewport_rect_.x,
                                                           viewport_rect_.y)) {
        if (!gpu_canvas) preview_frame_.applyAntiAlias();
        preview_frame_.resolveToBgra(surface, surface_w, surface_h, viewport_rect_.x, viewport_rect_.y);
    }
    return true;
}

void MaterialEditorWorkbench::drawSelf(core::Ui& ui) {
    if (session_.material_id_.empty()) return;
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const int body_y = header_rect_.y + header_rect_.h;
    const int vp_left = viewport_rect_.x;
    const int vp_right = viewport_rect_.x + viewport_rect_.w;
    const int vp_top = viewport_rect_.y;
    const int vp_bottom = viewport_rect_.y + viewport_rect_.h;
    if (vp_top > body_y) ui.fill(0, body_y, screen_w, vp_top - body_y, theme::palette().panel_bg);
    if (vp_bottom < screen_h) ui.fill(0, vp_bottom, screen_w, screen_h - vp_bottom, theme::palette().panel_bg);
    if (vp_left > 0) ui.fill(0, vp_top, vp_left, std::max(0, vp_bottom - vp_top), theme::palette().panel_bg);
    if (vp_right < screen_w) {
        ui.fill(vp_right, vp_top, screen_w - vp_right, std::max(0, vp_bottom - vp_top), theme::palette().panel_bg);
    }
}

void MaterialEditorWorkbench::onActivated() {
    if (properties_view_) properties_view_->invalidateTextureChoices();
}

void MaterialEditorWorkbench::onDeactivated() {}
}  // namespace editor
}  // namespace cec
