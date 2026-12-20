#include "workbench/MaterialEditorWorkbench.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "app/EditorApp.h"
#include "editor/ViewportGrid.h"
#include "i18n/I18n.h"
#include "render/MaterialLibrary.h"
#include "scene/MaterialSlot.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

namespace detail_material_editor {
constexpr int kIdBack = 2130000;
constexpr int kIdAddNode = 2130010;
constexpr int kIdDeleteNode = 2130011;
constexpr int kIdBlendOpaque = 2130020;
constexpr int kIdBlendCutout = 2130021;
constexpr int kIdShadingLit = 2130022;
constexpr int kIdShadingUnlit = 2130023;
constexpr int kIdTwoSided = 2130024;
constexpr int kIdSave = 2130025;
constexpr int kIdCopyBuiltin = 2130026;
constexpr int kIdShape = 2130030;
constexpr int kIdRename = 2130040;
constexpr int kIdNameField = 2130041;
constexpr int kIdNodeField = 2130050;
constexpr int kIdAddItem = 2130060;
constexpr int kIdNodeNameField = 2130100;
constexpr int kIdTextureField = 2130101;
constexpr int kIdSrgb = 2130102;
constexpr int kIdNormalMap = 2130103;
constexpr int kIdDisconnect = 2130104;

const char* const kAddableTypes[] = {"const_color", "const_float", "param_color", "param_float",
                                     "texcoord",    "vertex_color", "actor_color", "texture_sample",
                                     "add",         "subtract",    "multiply",  "divide",
                                     "lerp",        "clamp",       "channel"};

int nodeWidth() { return 168; }
int nodeHeight(const core::MaterialNode& node) {
    const int pins = std::max(1, core::materialNodeInputCount(node.type));
    return 34 + pins * 16;
}

}  // namespace detail_material_editor
using namespace detail_material_editor;

MaterialEditorWorkbench::MaterialEditorWorkbench(EditorApp* app) : Workbench(app) {
    preview_meshes_[0] = core::MeshBuilder::sphere(28, 18);
    preview_meshes_[1] = core::MeshBuilder::cube();
    preview_meshes_[2] = core::MeshBuilder::cylinder(64);
    if (app_) {
        const float saved = app_->settings_.material_editor_graph_ratio;
        if (std::isfinite(saved)) graph_ratio_ = std::clamp(saved, 0.50f, 0.80f);
    }
}

bool MaterialEditorWorkbench::splitterHot() const {
    if (!visible) return false;
    if (resizing_splitter_) return true;
    const core::MouseState& mouse = app_->input_.mouse;
    return mouse.x >= splitter_rect_.x - 2 && mouse.x < splitter_rect_.x + splitter_rect_.w + 2 &&
           mouse.y >= splitter_rect_.y && mouse.y < splitter_rect_.y + splitter_rect_.h;
}

MaterialEditorWorkbench::~MaterialEditorWorkbench() = default;

void MaterialEditorWorkbench::resetMaterial() {
    material_ = core::MaterialAsset();
    material_id_.clear();
    read_only_ = true;
    dirty_ = false;
    selected_node_ = -1;
    drag_node_ = -1;
    linking_ = false;
    show_add_menu_ = false;
    viewport_camera_.reset();
}

int MaterialEditorWorkbench::openForMaterial(const std::string& material_id) {
    if (!app_) return -1;
    const core::MaterialAsset* found = app_->materials_.find(material_id);
    if (!found) return -1;
    material_ = *found;
    material_id_ = material_.id;
    read_only_ = app_->materials_.isReadOnly(material_id_);
    dirty_ = false;
    selected_node_ = -1;
    drag_node_ = -1;
    linking_ = false;
    show_add_menu_ = false;
    compile_error_.clear();
    status_text_.clear();
    name_edit_ = material_.name;
    std::string error;
    if (core::generateMaterialPixelShader(material_, &error).empty()) compile_error_ = error;
    preview_camera_.fov_y_deg = 42.0f;
    preview_camera_.yaw = -2.35f;
    preview_camera_.pitch = 0.45f;
    preview_camera_.focus(core::Vec3(0.0f, 0.85f, 0.0f), 4.2f);
    viewport_camera_.reset();
    return 0;
}

void MaterialEditorWorkbench::persistMaterialData() {
    if (read_only_ || material_id_.rfind("project:", 0) != 0) return;
    if (material_id_.empty()) return;
    const std::string resource_dir = app_ ? app_->materialResourceDir() : std::string();
    if (resource_dir.empty()) return;
    if (app_->materials_.saveProjectMaterial(material_, resource_dir) == 0) dirty_ = false;
}

int MaterialEditorWorkbench::nextNodeId() const {
    int max_id = 100;
    for (const core::MaterialNode& node : material_.graph.nodes) max_id = std::max(max_id, node.id);
    return max_id + 1;
}

core::MaterialNode* MaterialEditorWorkbench::selectedNode() {
    if (selected_node_ < 0) return nullptr;
    return core::findMaterialNode(material_, selected_node_);
}

void MaterialEditorWorkbench::commitMaterial(bool save_file) {
    dirty_ = true;
    compile_error_.clear();
    std::string error;
    if (core::generateMaterialPixelShader(material_, &error).empty()) compile_error_ = error;
    if (save_file && !read_only_ && material_id_.rfind("project:", 0) == 0) {
        const std::string resource_dir = app_ ? app_->materialResourceDir() : std::string();
        if (!resource_dir.empty() &&
            app_->materials_.saveProjectMaterial(material_, resource_dir) == 0) {
            dirty_ = false;
            status_text_ = pick("已保存", "Saved");
        } else {
            status_text_ = pick("保存失败：请先保存项目", "Save failed: save the project first");
        }
    }
}

void MaterialEditorWorkbench::addNodeOfType(const char* type) {
    if (read_only_ || !type) return;
    core::MaterialNode node;
    node.id = nextNodeId();
    node.type = type;
    node.x = 40.0f + static_cast<float>((node.id * 37) % 220);
    node.y = 30.0f + static_cast<float>((node.id * 71) % 220);
    if (std::string(type) == "const_color") {
        node.value = core::Vec4(0.8f, 0.8f, 0.8f, 1.0f);
    } else if (std::string(type) == "param_float" || std::string(type) == "const_float") {
        node.value = core::Vec4(0.5f, 0.5f, 0.5f, 1.0f);
        if (std::string(type) == "param_float") node.name = "param";
    } else if (std::string(type) == "param_color") {
        node.value = core::Vec4(0.8f, 0.8f, 0.8f, 1.0f);
        node.name = "color";
    } else if (std::string(type) == "texture_sample") {
        node.name = "texture";
        node.srgb = true;
    } else if (std::string(type) == "clamp") {
        node.value = core::Vec4(0.0f, 1.0f, 0.0f, 1.0f);
    }
    material_.graph.nodes.push_back(node);
    selected_node_ = node.id;
    commitMaterial(true);
}

void MaterialEditorWorkbench::layoutWorkbench(int width, int height) {
    const int top_h = (app_ && app_->top_bar_.h > 0) ? app_->top_bar_.h : 46;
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
    const int bw = 58;
    const int gap = 4;
    const int bx = viewport_rect_.x + 10;
    const int by = viewport_rect_.y + 10;
    for (int i = 0; i < 3; ++i) shape_rects_[i] = WorkbenchRect{bx + i * (bw + gap), by, bw, 24};
}

void MaterialEditorWorkbench::handleInput() {
    if (!visible || material_id_.empty()) return;
    const core::InputState& input = app_->input_;
    const core::MouseState& mouse = input.mouse;
    const bool typing = app_->ui_.isEditingText();
    if (!typing && app_->shortcuts_.pressed(ShortcutAction::BackToMainWorkbench, input)) {
        if (app_->ui_.popupOpen()) {
            app_->ui_.closePopup();
            app_->ui_.cancelEditing();
            return;
        }
        persistMaterialData();
        viewport_camera_.reset();
        app_->returnToMainWorkbench();
        return;
    }
    if (typing) return;
    const bool over_popup = app_->ui_.popupOpen() && app_->ui_.popupContains(mouse.x, mouse.y);
    const bool over_splitter = !over_popup && mouse.x >= splitter_rect_.x - 2 &&
                               mouse.x < splitter_rect_.x + splitter_rect_.w + 2 &&
                               mouse.y >= splitter_rect_.y && mouse.y < splitter_rect_.y + splitter_rect_.h;
    const bool was_resizing = resizing_splitter_;
    if (mouse.left_pressed && over_splitter) resizing_splitter_ = true;
    if (!mouse.left) resizing_splitter_ = false;
    if (resizing_splitter_) {
        const int margin = 8;
        const int avail_w = std::max(200, app_->window_.width() - margin * 2);
        const int left_w = std::max(0, mouse.x - margin);
        const float ratio = static_cast<float>(avail_w - left_w - margin) / static_cast<float>(avail_w);
        const float clamped = std::clamp(ratio, 0.50f, 0.80f);
        if (std::fabs(clamped - graph_ratio_) > 1e-4f) {
            graph_ratio_ = clamped;
            app_->settings_.material_editor_graph_ratio = graph_ratio_;
            layoutWorkbench(app_->window_.width(), app_->bottom_bar_.y);
        }
    } else if (was_resizing) {
        app_->saveSettings();
    }
    const bool inside_viewport = !over_popup && !resizing_splitter_ && mouse.x >= viewport_rect_.x &&
                                 mouse.y >= viewport_rect_.y && mouse.x < viewport_rect_.x + viewport_rect_.w &&
                                 mouse.y < viewport_rect_.y + viewport_rect_.h;
    ViewportCameraControl control;
    control.pointer_in_viewport = inside_viewport;
    control.allow_keyboard = inside_viewport && !app_->ui_.popupOpen();
    control.dt = input.delta_time;
    control.speed = 0.6f;
    viewport_camera_.update(preview_camera_, input, control);
}

void MaterialEditorWorkbench::renderViewport() {
    if (!visible || material_id_.empty() || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return;
    preview_frame_.resize(viewport_rect_.w, viewport_rect_.h);
    preview_camera_.setViewport(viewport_rect_.w, viewport_rect_.h);
    const core::Vec3 background(0.075f, 0.085f, 0.10f);
    preview_frame_.clear(background);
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
    env.material_library = &app_->materials_;
    env.asset_root = app_->world_.asset_root;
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
    preview_rasterizer_.begin(preview_frame_, env, preview_camera_.view(), preview_camera_.projection());
    drawInfiniteViewportGrid(preview_rasterizer_, preview_camera_);
    const std::string preview_id = app_->materials_.find(material_.id) ? material_.id : material_id_;
    core::MeshInstance inst;
    inst.position = core::Vec3(0.0f, 0.85f, 0.0f);
    inst.scale = core::Vec3(1.6f);
    inst.albedo = core::Vec3(0.8f, 0.8f, 0.8f);
    inst.material.material_id = preview_id;
    preview_rasterizer_.drawInstancedMesh(preview_meshes_[std::clamp(preview_shape_, 0, 2)],
                                           std::vector<core::MeshInstance>{inst});
    preview_rasterizer_.end();
    unsigned char* surface = app_->window_.surface();
    const int surface_w = app_->window_.width();
    const int surface_h = app_->window_.height();
    const bool gpu_canvas = preview_rasterizer_.usingGpu();
    if (!gpu_canvas || !preview_rasterizer_.copyGpuCanvasTo(surface, surface_w, surface_h, viewport_rect_.x,
                                                            viewport_rect_.y)) {
        if (!gpu_canvas) preview_frame_.applyAntiAlias();
        preview_frame_.resolveToBgra(surface, surface_w, surface_h, viewport_rect_.x, viewport_rect_.y);
    }
}

void MaterialEditorWorkbench::drawHeader(core::Ui& ui) {
    const WorkbenchRect& r = header_rect_;
    ui.fill(r.x, r.y, r.w, r.h, theme::palette().bar_bg);
    ui.fill(r.x, r.y + r.h - 1, r.w, 1, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const std::string title = std::string(pick("材质编辑器", "Material Editor")) + " · " +
                              (material_.name.empty() ? material_id_ : material_.name);
    ui.text(r.x + 16, r.y + 4, title.c_str(), theme::palette().text, 15, true);
    if (read_only_) {
        const char* tag = tr(Str::ClassEditorReadOnlyTag);
        const int title_w = ui.textWidth(title.c_str(), 15, true);
        const int tag_w = ui.textWidth(tag, 11, true);
        const int tx = r.x + 16 + title_w + 12;
        ui.fill(tx, r.y + 4, tag_w + 14, 20, theme::palette().panel_bg_soft);
        ui.stroke(tx, r.y + 4, tag_w + 14, 20, theme::palette().warning);
        ui.text(tx + 7, r.y + 7, tag, theme::palette().warning, 11, true);
    }
    const std::string sub = compile_error_.empty()
                                ? std::string(pick("材质图编译就绪", "Material graph ready"))
                                : (std::string(pick("编译错误：", "Compile error: ")) + compile_error_);
    ui.text(r.x + 17, r.y + 25, sub.c_str(), compile_error_.empty() ? theme::palette().text_faint : theme::palette().warning,
            11, false, std::max(100, r.w - 260));
    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        app_->shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    if (ui.button(kIdBack, r.x + r.w - bw - 12, r.y + (r.h - 28) / 2, bw, 28, back_label.c_str(), false)) {
        persistMaterialData();
        viewport_camera_.reset();
        app_->returnToMainWorkbench();
    }
}

void MaterialEditorWorkbench::drawProperties(core::Ui& ui) {
    const WorkbenchRect& r = props_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    int cy = r.y + 10;
    ui.header(cx, cy, cw, tr(Str::MaterialHeader));
    cy += 24;

    ui.text(cx, cy, pick("材质名称", "Material name"), theme::palette().text_dim, 11);
    cy += 16;
    if (!read_only_) {
        if (ui.textField(kIdNameField, cx, cy, cw, 22, &name_edit_)) {
            if (!name_edit_.empty() && name_edit_ != material_.name) {
                const std::string old_id = material_id_;
                const std::string new_id = "project:" + name_edit_;
                if (app_->materials_.renameProjectMaterial(material_.name, name_edit_, app_->materialResourceDir()) == 0) {
                    material_.name = name_edit_;
                    material_.id = new_id;
                    material_id_ = new_id;
                    app_->renameMaterialReferences(old_id, new_id);
                    commitMaterial(true);
                } else {
                    name_edit_ = material_.name;
                    status_text_ = pick("重命名失败：名称为空或已存在", "Rename failed: empty or duplicate name");
                }
            }
        }
    } else {
        ui.text(cx, cy + 3, material_.name.c_str(), theme::palette().text, 12);
        cy += 22;
    }
    cy += 28;

    ui.text(cx, cy, pick("混合模式", "Blend mode"), theme::palette().text_dim, 11);
    cy += 16;
    {
        const int bw = cw / 2 - 4;
        const bool opaque = material_.blend == core::MaterialBlend::Opaque;
        if (ui.button(kIdBlendOpaque, cx, cy, bw, 24, "Opaque", opaque) && !read_only_ && !opaque) {
            material_.blend = core::MaterialBlend::Opaque;
            commitMaterial(true);
        }
        if (ui.button(kIdBlendCutout, cx + bw + 8, cy, bw, 24, "Cutout", !opaque) && !read_only_ && opaque) {
            material_.blend = core::MaterialBlend::Cutout;
            commitMaterial(true);
        }
    }
    cy += 32;

    ui.text(cx, cy, pick("光照模型", "Shading"), theme::palette().text_dim, 11);
    cy += 16;
    {
        const int bw = cw / 2 - 4;
        const bool lit = material_.shading == core::MaterialShading::Lit;
        if (ui.button(kIdShadingLit, cx, cy, bw, 24, "Lit", lit) && !read_only_ && !lit) {
            material_.shading = core::MaterialShading::Lit;
            commitMaterial(true);
        }
        if (ui.button(kIdShadingUnlit, cx + bw + 8, cy, bw, 24, "Unlit", !lit) && !read_only_ && lit) {
            material_.shading = core::MaterialShading::Unlit;
            commitMaterial(true);
        }
    }
    cy += 32;

    bool two_sided = material_.two_sided;
    if (ui.checkbox(kIdTwoSided, cx, cy, cw, pick("双面", "Two-sided"), &two_sided) && !read_only_) {
        material_.two_sided = two_sided;
        commitMaterial(true);
    }
    cy += 26;

    if (!read_only_) {
        if (ui.button(kIdSave, cx, cy, cw, 24, pick("保存材质", "Save Material"), false)) {
            commitMaterial(true);
        }
        cy += 30;
    } else {
        if (ui.button(kIdCopyBuiltin, cx, cy, cw, 26, pick("复制为项目材质", "Duplicate as Project Material"), false)) {
            const std::string new_id = app_->duplicateMaterialToProject(material_id_);
            if (!new_id.empty()) app_->openMaterialEditor(new_id);
            return;
        }
        cy += 32;
    }

    if (!status_text_.empty()) {
        ui.text(cx, cy, status_text_.c_str(), theme::palette().text_faint, 11, false, cw);
        cy += 18;
    }

    // 选中节点参数。
    core::MaterialNode* node = selectedNode();
    if (node) {
        ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
        cy += 8;
        const std::string head = std::string(pick("节点 #", "Node #")) + std::to_string(node->id) + " · " + node->type;
        ui.text(cx, cy, head.c_str(), theme::palette().text, 12, true, cw);
        cy += 22;
        if (!read_only_) {
            if (node->type == "param_float" || node->type == "param_color" || node->type == "texture_sample") {
                ui.text(cx, cy, pick("参数名", "Parameter name"), theme::palette().text_dim, 11);
                cy += 16;
                std::string node_name = node->name;
                if (ui.textField(kIdNodeNameField, cx, cy, cw, 20, &node_name) && node_name != node->name) {
                    node->name = node_name;
                    commitMaterial(true);
                }
                cy += 26;
            }
            if (node->type == "const_color" || node->type == "param_color") {
                float rgb[3] = {node->value.x, node->value.y, node->value.z};
                bool changed = false;
                const int fw = (cw - 12) / 3;
                for (int i = 0; i < 3; ++i) {
                    if (ui.numberField(kIdNodeField + i, cx + i * (fw + 6), cy, fw, &rgb[i], 0.0f, 1.0f)) changed = true;
                }
                if (changed) {
                    node->value.x = rgb[0];
                    node->value.y = rgb[1];
                    node->value.z = rgb[2];
                    node->value.w = 1.0f;
                    commitMaterial(true);
                }
                cy += 26;
            } else if (node->type == "const_float" || node->type == "param_float") {
                float value = node->value.x;
                if (ui.numberField(kIdNodeField, cx, cy, cw, &value, 0.0f, 20.0f)) {
                    node->value = core::Vec4(value, value, value, 1.0f);
                    commitMaterial(true);
                }
                cy += 26;
            } else if (node->type == "clamp") {
                float lo = node->value.x;
                float hi = node->value.y;
                bool changed = false;
                const int fw = cw / 2 - 4;
                if (ui.numberField(kIdNodeField, cx, cy, fw, &lo, -10.0f, 10.0f)) changed = true;
                if (ui.numberField(kIdNodeField + 1, cx + fw + 8, cy, fw, &hi, -10.0f, 10.0f)) changed = true;
                if (changed) {
                    node->value.x = lo;
                    node->value.y = hi;
                    commitMaterial(true);
                }
                cy += 26;
            } else if (node->type == "channel") {
                float channel = node->channel;
                if (ui.numberField(kIdNodeField, cx, cy, cw, &channel, 0.0f, 3.0f)) {
                    node->channel = std::round(channel);
                    commitMaterial(true);
                }
                cy += 26;
            } else if (node->type == "texture_sample") {
                ui.text(cx, cy, pick("贴图路径", "Texture path"), theme::palette().text_dim, 11);
                cy += 16;
                texture_edit_ = node->texture;
                if (ui.textField(kIdTextureField, cx, cy, cw, 20, &texture_edit_) && texture_edit_ != node->texture) {
                    node->texture = texture_edit_;
                    commitMaterial(true);
                }
                cy += 24;
                bool srgb = node->srgb;
                if (ui.checkbox(kIdSrgb, cx, cy, cw, pick("sRGB 颜色贴图", "sRGB color map"), &srgb) && srgb != node->srgb) {
                    node->srgb = srgb;
                    commitMaterial(true);
                }
                cy += 20;
                bool normal_map = node->normal_map;
                if (ui.checkbox(kIdNormalMap, cx, cy, cw, pick("法线贴图", "Normal map"), &normal_map) &&
                    normal_map != node->normal_map) {
                    node->normal_map = normal_map;
                    commitMaterial(true);
                }
                cy += 24;
            }
            if (ui.button(kIdDisconnect, cx, cy, cw, 22, pick("断开该节点连线", "Disconnect node links"), false)) {
                material_.graph.links.erase(
                    std::remove_if(material_.graph.links.begin(), material_.graph.links.end(),
                                   [&](const core::MaterialLink& link) {
                                       return link.from_node == node->id || link.to_node == node->id;
                                   }),
                    material_.graph.links.end());
                commitMaterial(true);
            }
            cy += 28;
        }
    } else {
        ui.text(cx, cy, pick("点击节点查看/编辑参数；点击输出端口再点击输入端口连线。",
                            "Click a node to edit; click an output pin then an input pin to link."),
                theme::palette().text_faint, 11, false, cw);
        cy += 32;
    }

    // 暴露参数与纹理槽摘要。
    ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 8;
    const auto params = core::enumerateMaterialParams(material_);
    const auto textures = core::enumerateMaterialTextures(material_);
    ui.text(cx, cy, (std::string(pick("暴露参数", "Parameters")) + " (" + std::to_string(params.size()) + "/16)").c_str(),
            theme::palette().text_dim, 11);
    cy += 18;
    for (const core::MaterialParamInfo& info : params) {
        if (cy > r.y + r.h - 20) break;
        ui.text(cx, cy, ("· " + info.name).c_str(), theme::palette().text, 12);
        cy += 18;
    }
    if (cy > r.y + r.h - 20) return;
    ui.text(cx, cy, (std::string(pick("纹理槽", "Textures")) + " (" + std::to_string(textures.size()) + "/8)").c_str(),
            theme::palette().text_dim, 11);
    cy += 18;
    for (const core::MaterialTextureInfo& info : textures) {
        if (cy > r.y + r.h - 18) break;
        const std::string label = "· " + info.name + (info.path.empty() ? std::string() : (" = " + info.path));
        ui.text(cx, cy, label.c_str(), theme::palette().text, 11, false, cw);
        cy += 16;
    }
}

void MaterialEditorWorkbench::drawNodeGraph(core::Ui& ui) {
    const WorkbenchRect& r = graph_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    const int toolbar_h = 34;
    const int canvas_x = r.x + 1;
    const int canvas_y = r.y + toolbar_h;
    const int canvas_w = r.w - 2;
    const int canvas_h = r.h - toolbar_h - 1;
    if (canvas_w <= 10 || canvas_h <= 10) return;
    ui.fill(canvas_x, canvas_y, canvas_w, canvas_h, theme::palette().panel_bg);

    // 工具栏：添加节点 / 删除节点 / 平移缩放提示。
    if (ui.button(kIdAddNode, r.x + 8, r.y + 5, 86, 24, pick("+ 添加节点", "+ Add Node"), show_add_menu_)) {
        show_add_menu_ = !show_add_menu_;
    }
    if (ui.button(kIdDeleteNode, r.x + 100, r.y + 5, 86, 24, pick("删除节点", "Delete Node"),
                  selected_node_ >= 0) &&
        !read_only_) {
        if (core::MaterialNode* node = selectedNode()) {
            if (node->type != "output") {
                const int id = node->id;
                material_.graph.nodes.erase(
                    std::remove_if(material_.graph.nodes.begin(), material_.graph.nodes.end(),
                                   [id](const core::MaterialNode& item) { return item.id == id; }),
                    material_.graph.nodes.end());
                material_.graph.links.erase(
                    std::remove_if(material_.graph.links.begin(), material_.graph.links.end(),
                                   [id](const core::MaterialLink& link) {
                                       return link.from_node == id || link.to_node == id;
                                   }),
                    material_.graph.links.end());
                selected_node_ = -1;
                commitMaterial(true);
            }
        }
    }
    ui.text(r.x + 196, r.y + 10, pick("滚轮缩放 · 右键拖动平移 · 左键拖动节点", "Wheel zoom · RMB pan · LMB drag node"),
            theme::palette().text_faint, 11, false, std::max(40, r.w - 204));

    if (show_add_menu_) {
        const int menu_w = 160;
        const int item_h = 24;
        const int count = static_cast<int>(sizeof(kAddableTypes) / sizeof(kAddableTypes[0]));
        const int menu_h = count * (item_h + 2) + 8;
        const int mx = r.x + 8;
        const int my = r.y + toolbar_h + 4;
        ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
        ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
        ui.blockRect(mx, my, menu_w, menu_h);
        for (int i = 0; i < count; ++i) {
            if (ui.button(kIdAddItem + i, mx + 4, my + 4 + i * (item_h + 2), menu_w - 8, item_h, kAddableTypes[i],
                          false)) {
                if (!read_only_) addNodeOfType(kAddableTypes[i]);
                show_add_menu_ = false;
            }
        }
        return;
    }

    const core::MouseState& mouse = app_->input_.mouse;
    const bool over_canvas = mouse.x >= canvas_x && mouse.y >= canvas_y && mouse.x < canvas_x + canvas_w &&
                             mouse.y < canvas_y + canvas_h && !app_->ui_.popupOpen();
    if (over_canvas && mouse.wheel != 0) {
        zoom_ = std::clamp(zoom_ + static_cast<float>(mouse.wheel) * 0.1f, 0.6f, 1.8f);
    }
    if (over_canvas && mouse.right) {
        pan_x_ += static_cast<float>(mouse.delta_x);
        pan_y_ += static_cast<float>(mouse.delta_y);
    }

    auto screenX = [&](float gx) { return canvas_x + 8 + static_cast<int>(pan_x_ + gx * zoom_); };
    auto screenY = [&](float gy) { return canvas_y + 8 + static_cast<int>(pan_y_ + gy * zoom_); };
    auto graphX = [&](int sx) { return (static_cast<float>(sx) - canvas_x - 8 - pan_x_) / zoom_; };
    auto graphY = [&](int sy) { return (static_cast<float>(sy) - canvas_y - 8 - pan_y_) / zoom_; };

    std::vector<PinHit> pins;
    struct NodeBox {
        int id = 0;
        int x = 0, y = 0, w = 0, h = 0;
    };
    std::vector<NodeBox> boxes;
    for (const core::MaterialNode& node : material_.graph.nodes) {
        const int nx = screenX(node.x);
        const int ny = screenY(node.y);
        const int nw = static_cast<int>(nodeWidth() * zoom_);
        const int nh = static_cast<int>(nodeHeight(node) * zoom_);
        boxes.push_back(NodeBox{node.id, nx, ny, nw, nh});
        const int in_count = core::materialNodeInputCount(node.type);
        for (int i = 0; i < in_count; ++i) {
            pins.push_back(PinHit{node.id, i, false, nx, ny + static_cast<int>(34 * zoom_) + i * static_cast<int>(16 * zoom_) +
                                                               static_cast<int>(8 * zoom_)});
        }
        const int out_count = core::materialNodeOutputCount(node.type);
        for (int i = 0; i < out_count; ++i) {
            pins.push_back(PinHit{node.id, i, true, nx + nw, ny + static_cast<int>(34 * zoom_) + i * static_cast<int>(16 * zoom_) +
                                                              static_cast<int>(8 * zoom_)});
        }
    }

    auto pinPosition = [&](int node_id, int pin, bool output, int* out_x, int* out_y) {
        for (const PinHit& hit : pins) {
            if (hit.node_id == node_id && hit.pin == pin && hit.output == output) {
                *out_x = hit.x;
                *out_y = hit.y;
                return true;
            }
        }
        return false;
    };

    // 连线。
    for (const core::MaterialLink& link : material_.graph.links) {
        int ax = 0, ay = 0, bx = 0, by = 0;
        if (!pinPosition(link.from_node, link.from_pin, true, &ax, &ay)) continue;
        if (!pinPosition(link.to_node, link.to_pin, false, &bx, &by)) continue;
        if (ax < canvas_x || ax > canvas_x + canvas_w || bx < canvas_x || bx > canvas_x + canvas_w) continue;
        ui.lineThick(static_cast<float>(ax), static_cast<float>(ay), static_cast<float>(bx), static_cast<float>(by),
                     theme::palette().accent, 2);
    }
    if (linking_) {
        int ax = 0, ay = 0;
        if (pinPosition(link_from_node_, link_from_pin_, true, &ax, &ay)) {
            ui.lineThick(static_cast<float>(ax), static_cast<float>(ay), static_cast<float>(mouse.x),
                         static_cast<float>(mouse.y), theme::palette().warning, 2);
        }
    }

    const bool active_input = over_canvas && !read_only_;
    PinHit* hover_pin = nullptr;
    NodeBox* hover_box = nullptr;
    if (active_input) {
        for (PinHit& hit : pins) {
            const int dx = mouse.x - hit.x;
            const int dy = mouse.y - hit.y;
            if (dx * dx + dy * dy <= 81) {
                hover_pin = &hit;
                break;
            }
        }
        if (!hover_pin) {
            for (NodeBox& box : boxes) {
                if (mouse.x >= box.x && mouse.y >= box.y && mouse.x < box.x + box.w && mouse.y < box.y + box.h) {
                    hover_box = &box;
                    break;
                }
            }
        }
    }

    if (active_input) {
        if (mouse.left_pressed && hover_pin) {
            if (hover_pin->output) {
                linking_ = true;
                link_from_node_ = hover_pin->node_id;
                link_from_pin_ = hover_pin->pin;
            } else if (linking_) {
                const int target_node = hover_pin->node_id;
                const int target_pin = hover_pin->pin;
                material_.graph.links.erase(
                    std::remove_if(material_.graph.links.begin(), material_.graph.links.end(),
                                   [&](const core::MaterialLink& link) {
                                       return link.to_node == target_node && link.to_pin == target_pin;
                                   }),
                    material_.graph.links.end());
                core::MaterialLink link;
                link.from_node = link_from_node_;
                link.from_pin = link_from_pin_;
                link.to_node = target_node;
                link.to_pin = target_pin;
                material_.graph.links.push_back(link);
                linking_ = false;
                commitMaterial(true);
            }
        } else if (mouse.left_pressed && hover_box) {
            selected_node_ = hover_box->id;
            drag_node_ = hover_box->id;
            drag_last_x_ = static_cast<float>(mouse.x);
            drag_last_y_ = static_cast<float>(mouse.y);
            linking_ = false;
        } else if (mouse.left_pressed) {
            selected_node_ = -1;
            linking_ = false;
        }
        if (drag_node_ >= 0 && mouse.left) {
            if (core::MaterialNode* node = core::findMaterialNode(material_, drag_node_)) {
                const float dx = (static_cast<float>(mouse.x) - drag_last_x_) / zoom_;
                const float dy = (static_cast<float>(mouse.y) - drag_last_y_) / zoom_;
                if (dx != 0.0f || dy != 0.0f) {
                    node->x += dx;
                    node->y += dy;
                    drag_last_x_ = static_cast<float>(mouse.x);
                    drag_last_y_ = static_cast<float>(mouse.y);
                    dirty_ = true;
                }
            }
        }
        if (!mouse.left) {
            if (drag_node_ >= 0 && dirty_) commitMaterial(true);
            drag_node_ = -1;
        }
    }

    // 绘制节点。
    for (const core::MaterialNode& node : material_.graph.nodes) {
        NodeBox* box = nullptr;
        for (NodeBox& candidate : boxes) {
            if (candidate.id == node.id) {
                box = &candidate;
                break;
            }
        }
        if (!box) continue;
        if (box->x > canvas_x + canvas_w || box->x + box->w < canvas_x || box->y > canvas_y + canvas_h ||
            box->y + box->h < canvas_y) {
            continue;
        }
        const bool selected = node.id == selected_node_;
        ui.fill(box->x, box->y, box->w, box->h, theme::palette().panel_bg_soft);
        ui.stroke(box->x, box->y, box->w, box->h, selected ? theme::palette().accent : theme::palette().panel_border);
        const int title_size = zoom_ < 0.8f ? 10 : 12;
        const std::string title = node.type + (node.name.empty() ? std::string() : (" · " + node.name));
        ui.text(box->x + 6, box->y + 6, title.c_str(), selected ? theme::palette().text : theme::palette().text_dim,
                title_size, selected, std::max(20, box->w - 12));
        const int in_count = core::materialNodeInputCount(node.type);
        for (int i = 0; i < in_count; ++i) {
            int px = box->x, py = 0;
            if (pinPosition(node.id, i, false, &px, &py)) {
                ui.disk(px, py, 4, theme::palette().accent_soft);
                if (node.type == "output") {
                    ui.text(px + 10, py - 7, core::materialOutputInputKey(i), theme::palette().text_faint, 10, false,
                            std::max(20, box->w - 20));
                }
            }
        }
        const int out_count = core::materialNodeOutputCount(node.type);
        for (int i = 0; i < out_count; ++i) {
            int px = 0, py = 0;
            if (pinPosition(node.id, i, true, &px, &py)) {
                ui.disk(px, py, 4, theme::palette().accent);
            }
        }
    }
    ui.stroke(canvas_x, canvas_y, canvas_w, canvas_h, theme::palette().panel_border);
}

void MaterialEditorWorkbench::drawViewportOverlay(core::Ui& ui) {
    const char* labels[3] = {pick("球体", "Sphere"), pick("立方体", "Cube"), pick("圆柱", "Cylinder")};
    for (int i = 0; i < 3; ++i) {
        const WorkbenchRect& rect = shape_rects_[i];
        if (ui.button(kIdShape + i, rect.x, rect.y, rect.w, rect.h, labels[i], preview_shape_ == i)) {
            preview_shape_ = i;
        }
    }
    ui.stroke(viewport_rect_.x, viewport_rect_.y, viewport_rect_.w, viewport_rect_.h, theme::palette().panel_border);
}

void MaterialEditorWorkbench::drawSelf(core::Ui& ui) {
    if (material_id_.empty()) return;
    const int screen_w = app_->window_.width();
    const int screen_h = app_->window_.height();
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
    drawHeader(ui);
    drawProperties(ui);
    drawNodeGraph(ui);
    drawViewportOverlay(ui);
    const core::MouseState& mouse = app_->input_.mouse;
    const bool splitter_hot = resizing_splitter_ ||
                              (mouse.x >= splitter_rect_.x - 2 && mouse.x < splitter_rect_.x + splitter_rect_.w + 2 &&
                               mouse.y >= splitter_rect_.y && mouse.y < splitter_rect_.y + splitter_rect_.h);
    ui.fill(splitter_rect_.x + 2, splitter_rect_.y, 3, splitter_rect_.h,
            splitter_hot ? theme::palette().accent : theme::palette().accent_soft);
}

}  // namespace editor
}  // namespace cec
