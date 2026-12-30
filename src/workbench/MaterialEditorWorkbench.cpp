#include "workbench/MaterialEditorWorkbench.h"
#include "workbench/MaterialEditorViews.h"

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
constexpr int kIdFitGraph = 2130035;
constexpr int kIdRename = 2130040;
constexpr int kIdNameField = 2130041;
constexpr int kIdNodeField = 2130050;
constexpr int kIdAddItem = 2130060;
constexpr int kIdNodeNameField = 2130100;
constexpr int kIdTextureField = 2130101;
constexpr int kIdSrgb = 2130102;
constexpr int kIdNormalMap = 2130103;
constexpr int kIdDisconnect = 2130104;
constexpr int kIdInlineField = 2130120;
constexpr int kIdExposedParamField = 2140000;
constexpr int kIdTextureSlotDropdown = 2130160;
constexpr int kIdTextureSlotReset = 2130180;
constexpr int kIdInlineColor = 2130130;
constexpr int kIdNodePalette = 2130131;
constexpr int kIdLinkMenuItem = 2130200;
constexpr int kIdContextSearch = 2130310;
constexpr int kIdContextAdd = 2130300;
constexpr int kIdContextNodeItem = 2130320;
constexpr int kIdContextDelete = 2130400;
constexpr int kIdContextRemoveLinks = 2130401;

const char* const kBuiltinAddableOrder[] = {"const_color",  "const_float",  "param_color",   "param_float",
                                            "texcoord",     "vertex_color", "actor_color",   "texture_sample",
                                            "world_position", "normal_ws",  "value_noise",   "fbm_noise",
                                            "worley_noise", "smoothstep",   "bump_normal",   "uv_transform",
                                            "wood_rings",   "add",          "subtract",
                                            "multiply",     "divide",       "lerp",          "clamp",
                                            "channel"};

std::vector<std::string> addableMaterialNodeTypes() {
    std::vector<std::string> result;
    std::set<std::string> seen;
    for (const char* key : kBuiltinAddableOrder) {
        if (core::findMaterialNodeClass(key) && seen.insert(key).second) result.push_back(key);
    }
    for (const core::MaterialNodeClassInfo& info : core::listMaterialNodeClasses()) {
        if (info.source == core::MaterialNodeClassSource::EngineCpp ||
            info.source == core::MaterialNodeClassSource::EditorCpp) {
            continue;
        }
        if (core::materialNodeIsOutput(info.type_key)) continue;
        if (seen.insert(info.type_key).second) result.push_back(info.type_key);
    }
    return result;
}

struct MaterialNodeCategory {
    std::string label;
    std::string label_zh;
    std::string label_en;
    std::vector<std::string> types;
};

std::vector<MaterialNodeCategory> materialNodeCategories() {
    const std::vector<std::string> addable = addableMaterialNodeTypes();
    std::set<std::string> used;
    std::vector<MaterialNodeCategory> categories;
    auto pushCategory = [&](const char* zh, const char* en, std::initializer_list<const char*> keys) {
        MaterialNodeCategory category;
        category.label = pick(zh, en);
        category.label_zh = zh;
        category.label_en = en;
        for (const char* key : keys) {
            if (std::find(addable.begin(), addable.end(), key) == addable.end()) continue;
            category.types.push_back(key);
            used.insert(key);
        }
        if (!category.types.empty()) categories.push_back(category);
    };
    pushCategory("常量", "Constants", {"const_color", "const_float"});
    pushCategory("参数", "Parameters", {"param_color", "param_float"});
    pushCategory("输入", "Inputs", {"texcoord", "vertex_color", "actor_color", "texture_sample", "world_position",
                                    "normal_ws", "uv_transform"});
    pushCategory("程序化", "Procedural", {"value_noise", "fbm_noise", "worley_noise", "smoothstep", "bump_normal",
                                         "wood_rings"});
    pushCategory("运算", "Math", {"add", "subtract", "multiply", "divide", "lerp", "clamp", "channel"});
    MaterialNodeCategory custom;
    custom.label = pick("自定义", "Custom");
    custom.label_zh = "自定义";
    custom.label_en = "Custom";
    for (const std::string& type : addable) {
        if (!used.count(type)) custom.types.push_back(type);
    }
    if (!custom.types.empty()) categories.push_back(custom);
    return categories;
}

core::Rgba mixColor(core::Rgba a, core::Rgba b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto mix = [t](unsigned char x, unsigned char y) {
        const float value = static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t;
        return static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(value)), 0, 255));
    };
    return core::rgba(mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.a, b.a));
}

core::Rgba shadeColor(core::Rgba color, int delta) {
    auto shift = [delta](unsigned char c) {
        return static_cast<unsigned char>(std::clamp(static_cast<int>(c) + delta, 0, 255));
    };
    return core::rgba(shift(color.r), shift(color.g), shift(color.b), color.a);
}

int roundedCornerInset(int row, int height, int radius) {
    if (radius <= 0 || height <= 0) return 0;
    int dy = 0;
    if (row < radius) {
        dy = radius - row;
    } else if (row >= height - radius) {
        dy = row - (height - radius) + 1;
    } else {
        return 0;
    }
    const float offset = static_cast<float>(dy) - 0.5f;
    const float squared = static_cast<float>(radius * radius) - offset * offset;
    const float inset = static_cast<float>(radius) - std::sqrt(std::max(0.0f, squared));
    return static_cast<int>(std::lround(inset));
}

void drawNodeSurface(core::Ui& ui, int x, int y, int w, int h, int radius, int header_h, core::Rgba header_top,
                     core::Rgba header_bottom, core::Rgba body_top, core::Rgba body_bottom, core::Rgba separator) {
    for (int row = 0; row < h; ++row) {
        const int inset = roundedCornerInset(row, h, radius);
        core::Rgba color = body_bottom;
        if (row < header_h) {
            const int span = std::max(1, header_h - 1);
            color = mixColor(header_top, header_bottom, static_cast<float>(row) / static_cast<float>(span));
        } else if (row == header_h) {
            color = separator;
        } else {
            const int body_span = std::max(1, h - header_h - 1);
            color = mixColor(body_top, body_bottom, static_cast<float>(row - header_h - 1) / static_cast<float>(body_span));
        }
        ui.fill(x + inset, y + row, w - inset * 2, 1, color);
    }
}

int nodeWidth() { return 168; }
int nodePinSpacing(const std::string& type) { return core::materialNodeIsOutput(type) ? 22 : 16; }
constexpr int kNodeTexturePreviewCanvas = 96;
int nodePreviewExtraHeight(const core::MaterialNode& node) {
    return core::materialNodeIsTextureSample(node.type) ? 100 : 0;
}
int nodeHeight(const core::MaterialNode& node) {
    const int pins = std::max(1, core::materialNodeInputCount(node.type));
    return 34 + pins * nodePinSpacing(node.type) + nodePreviewExtraHeight(node);
}

void buildNodePreviewBgra(const std::vector<unsigned char>& rgba, int width, int height, core::Rgba background,
                          std::vector<unsigned char>* out_bgra) {
    out_bgra->assign(static_cast<size_t>(kNodeTexturePreviewCanvas) * kNodeTexturePreviewCanvas * 4u, 255u);
    for (size_t i = 0; i < out_bgra->size(); i += 4u) {
        (*out_bgra)[i + 0] = background.b;
        (*out_bgra)[i + 1] = background.g;
        (*out_bgra)[i + 2] = background.r;
        (*out_bgra)[i + 3] = 255u;
    }
    if (rgba.empty() || width <= 0 || height <= 0) return;
    if (static_cast<size_t>(width) * static_cast<size_t>(height) * 4u > rgba.size()) return;
    const float scale = std::min(static_cast<float>(kNodeTexturePreviewCanvas) / static_cast<float>(width),
                                 static_cast<float>(kNodeTexturePreviewCanvas) / static_cast<float>(height));
    const int dst_w = std::clamp(static_cast<int>(static_cast<float>(width) * scale), 1, kNodeTexturePreviewCanvas);
    const int dst_h = std::clamp(static_cast<int>(static_cast<float>(height) * scale), 1, kNodeTexturePreviewCanvas);
    const int offset_x = (kNodeTexturePreviewCanvas - dst_w) / 2;
    const int offset_y = (kNodeTexturePreviewCanvas - dst_h) / 2;
    for (int y = 0; y < dst_h; ++y) {
        const int sy = std::min(height - 1, (y * height) / dst_h);
        for (int x = 0; x < dst_w; ++x) {
            const int sx = std::min(width - 1, (x * width) / dst_w);
            const unsigned char* src = rgba.data() +
                                       (static_cast<size_t>(sy) * static_cast<size_t>(width) + static_cast<size_t>(sx)) * 4u;
            unsigned char* dst = out_bgra->data() +
                                 (static_cast<size_t>(offset_y + y) * kNodeTexturePreviewCanvas + (offset_x + x)) * 4u;
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = src[3];
        }
    }
}

std::string materialNodeTypeLabelLocalized(const std::string& type, bool chinese) {
    const core::MaterialNodeClassInfo* class_info = core::findMaterialNodeClassInfo(type);
    if (class_info && class_info->source != core::MaterialNodeClassSource::EngineCpp &&
        class_info->source != core::MaterialNodeClassSource::EditorCpp) {
        return class_info->display_name.empty() ? type : class_info->display_name;
    }
    auto choose = [chinese](const char* zh, const char* en) { return std::string(chinese ? zh : en); };
    if (type == "const_color") return choose("常量颜色", "Const Color");
    if (type == "const_float") return choose("常量数值", "Const Float");
    if (type == "param_color") return choose("颜色参数", "Color Param");
    if (type == "param_float") return choose("数值参数", "Float Param");
    if (type == "texcoord") return choose("纹理坐标", "TexCoord");
    if (type == "vertex_color") return choose("顶点色", "Vertex Color");
    if (type == "actor_color") return choose("对象颜色", "Actor Color");
    if (type == "texture_sample") return choose("纹理采样", "Texture Sample");
    if (type == "add") return choose("加法", "Add");
    if (type == "subtract") return choose("减法", "Subtract");
    if (type == "multiply") return choose("乘法", "Multiply");
    if (type == "divide") return choose("除法", "Divide");
    if (type == "lerp") return choose("插值", "Lerp");
    if (type == "clamp") return choose("钳制", "Clamp");
    if (type == "channel") return choose("通道", "Channel");
    if (type == "world_position") return choose("世界位置", "World Position");
    if (type == "normal_ws") return choose("世界法线", "World Normal");
    if (type == "value_noise") return choose("值噪声", "Noise");
    if (type == "fbm_noise") return choose("分形噪声", "FBM Noise");
    if (type == "worley_noise") return choose("细胞噪声", "Worley Noise");
    if (type == "smoothstep") return choose("平滑阶梯", "Smoothstep");
    if (type == "bump_normal") return choose("凹凸法线", "Bump Normal");
    if (type == "uv_transform") return choose("UV 变换", "UV Transform");
    if (type == "wood_rings") return choose("木纹年轮", "Wood Rings");
    if (type == "output") return choose("材质输出", "Material Output");
    return type;
}

std::string materialNodeTypeLabel(const std::string& type) {
    return materialNodeTypeLabelLocalized(type, languageIsChinese());
}

std::array<std::string, 4> vector4ParameterLabels(const std::string& type) {
    if (type == "fbm_noise") {
        return {pick("缩放", "Scale"), pick("倍频", "Octaves"), pick("粗糙度", "Roughness"), pick("种子", "Seed")};
    }
    return {"X", "Y", "Z", "W"};
}

void vector4ParameterRange(const std::string& type, int index, float* out_min, float* out_max) {
    if (type == "fbm_noise") {
        static constexpr float mins[4] = {0.001f, 1.0f, 0.0f, -1000.0f};
        static constexpr float maxs[4] = {50.0f, 8.0f, 1.0f, 1000.0f};
        const int i = std::clamp(index, 0, 3);
        *out_min = mins[i];
        *out_max = maxs[i];
        return;
    }
    *out_min = -100.0f;
    *out_max = 100.0f;
}

float bezierHandle(float ax, float ay, float bx, float by, float zoom) {
    const float scale = std::max(0.6f, zoom);
    return std::max(std::fabs(bx - ax) * 0.5f, 46.0f * scale) + std::min(std::fabs(by - ay) * 0.12f, 32.0f * scale);
}

core::Vec2 bezierPoint(float ax, float ay, float bx, float by, float handle, float t) {
    const float c1x = ax + handle;
    const float c2x = bx - handle;
    const float u = 1.0f - t;
    const float u2 = u * u;
    const float t2 = t * t;
    core::Vec2 point;
    point.x = u2 * u * ax + 3.0f * u2 * t * c1x + 3.0f * u * t2 * c2x + t2 * t * bx;
    point.y = u2 * u * ay + 3.0f * u2 * t * ay + 3.0f * u * t2 * by + t2 * t * by;
    return point;
}

void drawBezierWire(core::Ui& ui, float ax, float ay, float bx, float by, core::Rgba color, float zoom,
                    int thickness = 2) {
    const float handle = bezierHandle(ax, ay, bx, by, zoom);
    const int steps = 24;
    // 深色描边 + 彩色线芯，增强曲线层次与对比度。
    core::Vec2 prev{ax, ay};
    for (int i = 1; i <= steps; ++i) {
        const core::Vec2 point = bezierPoint(ax, ay, bx, by, handle, static_cast<float>(i) / static_cast<float>(steps));
        ui.lineThick(prev.x, prev.y, point.x, point.y, core::rgba(8, 10, 14, 120), thickness + 3);
        prev = point;
    }
    prev = core::Vec2{ax, ay};
    for (int i = 1; i <= steps; ++i) {
        const core::Vec2 point = bezierPoint(ax, ay, bx, by, handle, static_cast<float>(i) / static_cast<float>(steps));
        ui.lineThick(prev.x, prev.y, point.x, point.y, color, thickness);
        prev = point;
    }
}

std::vector<std::string> compatibleNodeTypesForPin(bool from_output) {
    std::vector<std::string> result;
    for (const std::string& type : addableMaterialNodeTypes()) {
        if (from_output) {
            if (core::materialNodeInputCount(type) > 0) result.push_back(type);
        } else if (core::materialNodeOutputCount(type) > 0) {
            result.push_back(type);
        }
    }
    return result;
}

core::MaterialNode makeMaterialNode(const char* type, int id, float x, float y) {
    core::MaterialNode node;
    node.id = id;
    node.type = type ? type : "const_float";
    node.x = x;
    node.y = y;
    if (const core::MaterialNodeClass* node_class = core::findMaterialNodeClass(node.type)) {
        node_class->applyDefaults(node);
    }
    node.id = id;
    node.type = type ? type : "const_float";
    node.x = x;
    node.y = y;
    return node;
}

const core::Mesh& sharedPreviewMesh(int shape) {
    static const core::Mesh meshes[3] = {
        core::MeshBuilder::sphere(28, 18),
        core::MeshBuilder::cube(),
        core::MeshBuilder::cylinder(64),
    };
    return meshes[std::clamp(shape, 0, 2)];
}

}  // namespace detail_material_editor
using namespace detail_material_editor;

MaterialEditorWorkbench::MaterialEditorWorkbench(EditorContext& ctx) : Workbench(ctx) {
    preview_rasterizer_.setSharedDevice(ctx.window.d3dDevice(), ctx.window.d3dContext());
    preview_rasterizer_.setMaterialAutoQuality(true);
    for (int i = 0; i < 3; ++i) preview_meshes_[i] = &sharedPreviewMesh(i);
    {
        const float saved = ctx_.preferences.settings_.material_editor_graph_ratio;
        if (std::isfinite(saved)) graph_ratio_ = std::clamp(saved, 0.50f, 0.80f);
    }
    header_view_ = static_cast<MaterialEditorHeaderView*>(
        addChild(std::make_unique<MaterialEditorHeaderView>(*this)));
    properties_view_ = static_cast<MaterialEditorPropertiesView*>(
        addChild(std::make_unique<MaterialEditorPropertiesView>(*this)));
    node_graph_view_ = static_cast<MaterialEditorNodeGraphView*>(
        addChild(std::make_unique<MaterialEditorNodeGraphView>(*this)));
    viewport_overlay_view_ = static_cast<MaterialEditorViewportOverlayView*>(
        addChild(std::make_unique<MaterialEditorViewportOverlayView>(*this)));
    splitter_view_ = static_cast<MaterialEditorSplitterView*>(
        addChild(std::make_unique<MaterialEditorSplitterView>(*this)));
    props_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    props_scroll_view_->setRowStep(44.0f);
    props_scroll_view_->setContentPainter([this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
        drawPropertiesContent(ui, x, y, w, h, scroll);
    });
}

bool MaterialEditorWorkbench::splitterHot() const {
    if (!visible) return false;
    if (resizing_splitter_) return true;
    const core::MouseState& mouse = ctx_.input.mouse;
    return mouse.x >= splitter_rect_.x - 2 && mouse.x < splitter_rect_.x + splitter_rect_.w + 2 &&
           mouse.y >= splitter_rect_.y && mouse.y < splitter_rect_.y + splitter_rect_.h;
}

MaterialEditorWorkbench::~MaterialEditorWorkbench() = default;

void MaterialEditorWorkbench::resetMaterial() {
    material_ = core::MaterialAsset();
    material_id_.clear();
    read_only_ = true;
    is_instance_ = false;
    dirty_ = false;
    selected_node_ = -1;
    selected_nodes_.clear();
    drag_node_ = -1;
    drag_group_ = false;
    box_selecting_ = false;
    box_select_moved_ = false;
    box_select_base_.clear();
    if (props_scroll_view_) props_scroll_view_->resetScroll();
    props_content_height_ = 0.0f;
    linking_ = false;
    link_press_active_ = false;
    link_dragging_ = false;
    link_menu_open_ = false;
    inline_edit_node_ = -1;
    inline_color_node_ = -1;
    drag_reroute_link_ = -1;
    drag_reroute_point_ = -1;
    show_add_menu_ = false;
    context_menu_open_ = false;
    context_submenu_open_ = false;
    context_menu_node_ = -1;
    context_search_.clear();
    right_pan_candidate_ = false;
    right_pan_dragging_ = false;
    right_menu_pending_ = false;
    if (color_palette_node_ >= 0) ctx_.ui.closePopup();
    color_palette_node_ = -1;
    drag_node_moved_ = false;
    drag_guide_v_ = false;
    drag_guide_h_ = false;
    pan_x_ = 0.0f;
    pan_y_ = 0.0f;
    zoom_ = 1.0f;
    fit_graph_pending_ = true;
    viewport_camera_.reset();
}

int MaterialEditorWorkbench::openForMaterial(const std::string& material_id) {
    
    const core::MaterialAsset* found = ctx_.materials.materials_.find(material_id);
    if (!found) return -1;
    material_ = *found;
    material_id_ = material_.id;
    is_instance_ = material_.is_instance;
    read_only_ = !is_instance_ && ctx_.materials.materials_.isReadOnly(material_id_);
    dirty_ = false;
    selected_node_ = -1;
    selected_nodes_.clear();
    drag_node_ = -1;
    drag_group_ = false;
    box_selecting_ = false;
    box_select_moved_ = false;
    box_select_base_.clear();
    if (props_scroll_view_) props_scroll_view_->resetScroll();
    props_content_height_ = 0.0f;
    linking_ = false;
    link_press_active_ = false;
    link_dragging_ = false;
    link_menu_open_ = false;
    inline_edit_node_ = -1;
    inline_color_node_ = -1;
    drag_reroute_link_ = -1;
    drag_reroute_point_ = -1;
    show_add_menu_ = false;
    context_menu_open_ = false;
    context_submenu_open_ = false;
    context_menu_node_ = -1;
    context_search_.clear();
    right_pan_candidate_ = false;
    right_pan_dragging_ = false;
    right_menu_pending_ = false;
    if (color_palette_node_ >= 0) ctx_.ui.closePopup();
    color_palette_node_ = -1;
    drag_node_moved_ = false;
    drag_guide_v_ = false;
    drag_guide_h_ = false;
    compile_error_.clear();
    status_text_.clear();
    name_edit_ = material_.name;
    std::string error;
    if (core::generateMaterialPixelShader(material_, &error).empty()) compile_error_ = error;
    preview_camera_.fov_y_deg = 42.0f;
    preview_camera_.yaw = -2.35f;
    preview_camera_.pitch = 0.45f;
    preview_camera_.focus(core::Vec3(0.0f, 0.85f, 0.0f), 4.2f);
    pan_x_ = 0.0f;
    pan_y_ = 0.0f;
    zoom_ = 1.0f;
    fit_graph_pending_ = true;
    viewport_camera_.reset();
    texture_choices_dirty_ = true;
    texture_dropdown_node_ = -1;
    texture_dropdown_value_.clear();
    for (int i = 0; i < core::kMaxMaterialTextures; ++i) {
        texture_slot_selected_[i] = 0;
        texture_slot_last_[i] = -1;
        texture_slot_value_[i].clear();
    }
    return 0;
}

void MaterialEditorWorkbench::refreshTextureChoices() {
    texture_choice_items_.clear();
    texture_choice_values_.clear();
    texture_choice_ptrs_.clear();
    texture_choice_items_.push_back(pick("（未选择）", "(None)"));
    texture_choice_values_.push_back(std::string());
    const std::vector<TextureAssetEntry> assets = ctx_.textures.listTextures();
    for (const TextureAssetEntry& asset : assets) {
        texture_choice_items_.push_back(asset.display_name + pick("（基础颜色）", " (Base Color)"));
        texture_choice_values_.push_back(asset.relative_path);
        if (asset.has_normal) {
            texture_choice_items_.push_back(asset.display_name + pick("（法线）", " (Normal)"));
            texture_choice_values_.push_back(asset.relative_path + "#normal");
        }
        if (asset.has_roughness) {
            texture_choice_items_.push_back(asset.display_name + pick("（粗糙度）", " (Roughness)"));
            texture_choice_values_.push_back(asset.relative_path + "#roughness");
        }
    }
    texture_choice_ptrs_.reserve(texture_choice_items_.size());
    for (const std::string& item : texture_choice_items_) texture_choice_ptrs_.push_back(item.c_str());
    texture_choices_dirty_ = false;
    texture_dropdown_node_ = -1;
}

const MaterialEditorWorkbench::NodeTexturePreview* MaterialEditorWorkbench::prepareNodeTexturePreview(
    const std::string& reference) {
    if (reference.empty() || !core::isTextureAssetReference(reference)) return nullptr;
    std::string path;
    int layer = core::kTextureLayerColor;
    core::splitTextureReference(reference, &path, &layer);
    const std::string abs = ctx_.textures.absolutePath(path).u8string();
    const std::string root = ctx_.textures.textureResourceDir();
    const unsigned long long rev = core::textureAssetRevision();
    auto it = node_texture_previews_.find(reference);
    if (it != node_texture_previews_.end() && it->second.revision == rev && it->second.root == root &&
        it->second.abs == abs && it->second.layer == layer) {
        return it->second.bgra.empty() ? nullptr : &it->second;
    }
    NodeTexturePreview& cache = node_texture_previews_[reference];
    if (cache.image_id == 0) cache.image_id = next_node_preview_image_id_++;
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
    for (core::MaterialNode& node : material_.graph.nodes) {
        std::string replaced;
        if (core::replaceTextureReference(node.texture, old_path, new_path, &replaced)) {
            node.texture = replaced;
            changed = true;
        }
    }
    for (core::MaterialTextureOverride& item : material_.instance_texture_overrides) {
        std::string replaced;
        if (core::replaceTextureReference(item.path, old_path, new_path, &replaced)) {
            item.path = replaced;
            changed = true;
        }
    }
    if (changed) {
        compile_error_.clear();
        std::string error;
        if (core::generateMaterialPixelShader(material_, &error).empty()) compile_error_ = error;
        texture_choices_dirty_ = true;
        texture_dropdown_node_ = -1;
    }
}

void MaterialEditorWorkbench::persistMaterialData() {
    if (read_only_) return;
    if (material_id_.rfind("project:", 0) != 0 && material_id_.rfind("instance:", 0) != 0) return;
    if (material_id_.empty()) return;
    const std::string resource_dir = ctx_.materials.materialResourceDir();
    if (resource_dir.empty()) return;
    if (ctx_.materials.materials_.saveProjectMaterial(material_, resource_dir) == 0) dirty_ = false;
}

void MaterialEditorWorkbench::recordInstanceOverride(const std::string& name, const core::Vec4& value) {
    if (!is_instance_) return;
    for (core::MaterialParamOverride& item : material_.instance_overrides) {
        if (item.name == name) {
            item.value = value;
            return;
        }
    }
    material_.instance_overrides.push_back(core::MaterialParamOverride{name, value});
}

void MaterialEditorWorkbench::recordInstanceTextureOverride(const std::string& name, const std::string& path) {
    if (!is_instance_) return;
    for (core::MaterialTextureOverride& item : material_.instance_texture_overrides) {
        if (item.name == name) {
            item.path = path;
            return;
        }
    }
    material_.instance_texture_overrides.push_back(core::MaterialTextureOverride{name, path});
}

bool MaterialEditorWorkbench::isInstanceTextureOverridden(const std::string& name) const {
    for (const core::MaterialTextureOverride& item : material_.instance_texture_overrides) {
        if (item.name == name) return true;
    }
    return false;
}

void MaterialEditorWorkbench::resetInstanceTextureOverride(const std::string& name, int node_id) {
    if (!is_instance_) return;
    material_.instance_texture_overrides.erase(
        std::remove_if(material_.instance_texture_overrides.begin(), material_.instance_texture_overrides.end(),
                       [&](const core::MaterialTextureOverride& item) { return item.name == name; }),
        material_.instance_texture_overrides.end());
    const core::MaterialAsset* base = ctx_.materials.materials_.find(material_.base_material_id);
    core::MaterialNode* node = core::findMaterialNode(material_, node_id);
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
    for (const core::MaterialNode& node : material_.graph.nodes) max_id = std::max(max_id, node.id);
    return max_id + 1;
}

core::MaterialNode* MaterialEditorWorkbench::selectedNode() {
    if (selected_node_ < 0) return nullptr;
    return core::findMaterialNode(material_, selected_node_);
}

void MaterialEditorWorkbench::clearNodeSelection() {
    selected_node_ = -1;
    selected_nodes_.clear();
}

void MaterialEditorWorkbench::selectSingleNode(int node_id) {
    selected_nodes_.clear();
    if (node_id >= 0 && core::findMaterialNode(material_, node_id)) {
        selected_node_ = node_id;
        selected_nodes_.push_back(node_id);
    } else {
        selected_node_ = -1;
    }
}

bool MaterialEditorWorkbench::isNodeSelected(int node_id) const {
    return std::find(selected_nodes_.begin(), selected_nodes_.end(), node_id) != selected_nodes_.end();
}

void MaterialEditorWorkbench::pruneNodeSelection() {
    selected_nodes_.erase(
        std::remove_if(selected_nodes_.begin(), selected_nodes_.end(),
                       [this](int id) { return core::findMaterialNode(material_, id) == nullptr; }),
        selected_nodes_.end());
    if (selected_node_ >= 0 && !isNodeSelected(selected_node_)) {
        selected_node_ = selected_nodes_.empty() ? -1 : selected_nodes_.back();
    }
    if (selected_nodes_.empty()) selected_node_ = -1;
}

void MaterialEditorWorkbench::commitMaterial(bool save_file) {
    dirty_ = true;
    compile_error_.clear();
    std::string error;
    if (core::generateMaterialPixelShader(material_, &error).empty()) compile_error_ = error;
    const bool project_material = material_id_.rfind("project:", 0) == 0;
    const bool instance_material = material_id_.rfind("instance:", 0) == 0;
    if (!save_file) {
        if (!read_only_) {
            // 仅更新内存中的材质库以便预览与缩略图实时刷新，不写入磁盘。
            if (project_material || instance_material) {
                if (core::MaterialAsset* cached = ctx_.materials.materials_.findMutable(material_id_)) {
                    *cached = material_;
                }
                ctx_.materials.materials_.touch();
            }
            status_text_ = pick("未保存", "Unsaved");
        }
        return;
    }
    if (save_file && !read_only_ && (project_material || instance_material)) {
        const std::string resource_dir = ctx_.materials.materialResourceDir();
        if (!resource_dir.empty() &&
            ctx_.materials.materials_.saveProjectMaterial(material_, resource_dir) == 0) {
            dirty_ = false;
            status_text_ = is_instance_ ? pick("实例已保存", "Instance saved") : pick("已保存", "Saved");
        } else {
            status_text_ = pick("保存失败：请先保存项目", "Save failed: save the project first");
        }
    }
}

void MaterialEditorWorkbench::addNodeOfType(const char* type, float graph_x, float graph_y) {
    if (!canEditGraph() || !type) return;
    const int id = nextNodeId();
    core::MaterialNode node = makeMaterialNode(type, id, graph_x, graph_y);
    material_.graph.nodes.push_back(node);
    selectSingleNode(node.id);
    commitMaterial(false);
}

void MaterialEditorWorkbench::fitGraphToView(int canvas_x, int canvas_y, int canvas_w, int canvas_h) {
    (void)canvas_x;
    (void)canvas_y;
    if (material_.graph.nodes.empty()) {
        pan_x_ = 0.0f;
        pan_y_ = 0.0f;
        zoom_ = 1.0f;
        return;
    }
    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float max_y = std::numeric_limits<float>::lowest();
    for (const core::MaterialNode& node : material_.graph.nodes) {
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
    zoom_ = std::clamp(std::min(avail_w / span_x, avail_h / span_y), 0.25f, 1.0f);
    const float center_x = (min_x + max_x) * 0.5f;
    const float center_y = (min_y + max_y) * 0.5f;
    pan_x_ = static_cast<float>(canvas_w) * 0.5f - 8.0f - center_x * zoom_;
    pan_y_ = static_cast<float>(canvas_h) * 0.5f - 8.0f - center_y * zoom_;
}

void MaterialEditorWorkbench::deleteNode(int node_id) {
    if (!canEditGraph() || node_id < 0) return;
    const core::MaterialNode* node = core::findMaterialNode(material_, node_id);
    if (!node || node->type == "output") return;
    if (color_palette_node_ == node_id) {
        ctx_.ui.closePopup();
        color_palette_node_ = -1;
    }
    material_.graph.nodes.erase(
        std::remove_if(material_.graph.nodes.begin(), material_.graph.nodes.end(),
                       [node_id](const core::MaterialNode& item) { return item.id == node_id; }),
        material_.graph.nodes.end());
    removeNodeLinks(node_id);
    selected_nodes_.erase(std::remove(selected_nodes_.begin(), selected_nodes_.end(), node_id), selected_nodes_.end());
    if (selected_node_ == node_id) selected_node_ = selected_nodes_.empty() ? -1 : selected_nodes_.back();
    if (drag_node_ == node_id) drag_node_ = -1;
    if (inline_edit_node_ == node_id) inline_edit_node_ = -1;
    if (inline_color_node_ == node_id) inline_color_node_ = -1;
    if (context_menu_node_ == node_id) context_menu_node_ = -1;
}

void MaterialEditorWorkbench::removeNodeLinks(int node_id) {
    if (!canEditGraph() || node_id < 0) return;
    material_.graph.links.erase(
        std::remove_if(material_.graph.links.begin(), material_.graph.links.end(),
                       [node_id](const core::MaterialLink& link) {
                           return link.from_node == node_id || link.to_node == node_id;
                       }),
        material_.graph.links.end());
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
    const int bw = 58;
    const int gap = 4;
    const int bx = viewport_rect_.x + 10;
    const int by = viewport_rect_.y + 10;
    for (int i = 0; i < 3; ++i) shape_rects_[i] = WorkbenchRect{bx + i * (bw + gap), by, bw, 24};
    if (header_view_) header_view_->setBounds(header_rect_.x, header_rect_.y, header_rect_.w, header_rect_.h);
    if (properties_view_) properties_view_->setBounds(props_rect_.x, props_rect_.y, props_rect_.w, props_rect_.h);
    if (node_graph_view_) node_graph_view_->setBounds(graph_rect_.x, graph_rect_.y, graph_rect_.w, graph_rect_.h);
    if (viewport_overlay_view_) {
        viewport_overlay_view_->setBounds(viewport_rect_.x, viewport_rect_.y, viewport_rect_.w, viewport_rect_.h);
    }
    if (splitter_view_) splitter_view_->setBounds(splitter_rect_.x, splitter_rect_.y, splitter_rect_.w, splitter_rect_.h);
}

void MaterialEditorWorkbench::handleInput() {
    if (!visible || material_id_.empty()) return;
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
        std::vector<int> ids = selected_nodes_;
        if (ids.empty() && selected_node_ >= 0) ids.push_back(selected_node_);
        bool deleted = false;
        for (int id : ids) {
            const core::MaterialNode* node = core::findMaterialNode(material_, id);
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
        !ctx_.ui.popupOpen() && !resizing_splitter_ && mouse.x >= graph_rect_.x + 1 &&
        mouse.x < graph_rect_.x + graph_rect_.w - 1 && mouse.y >= graph_rect_.y + toolbar_h &&
        mouse.y < graph_rect_.y + graph_rect_.h - 1;
    if (over_graph_canvas && !input.wheel_consumed && mouse.wheel != 0) {
        zoom_ = std::clamp(zoom_ + static_cast<float>(mouse.wheel) * 0.1f, 0.25f, 2.0f);
    }
    const bool was_resizing = resizing_splitter_;
    if (mouse.left_pressed && over_splitter) resizing_splitter_ = true;
    if (!mouse.left) resizing_splitter_ = false;
    if (resizing_splitter_) {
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
    const bool inside_viewport = !over_popup && !resizing_splitter_ && mouse.x >= viewport_rect_.x &&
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
    if (material_id_.empty() || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return;
    preview_frame_.resize(viewport_rect_.w, viewport_rect_.h);
    preview_camera_.setViewport(viewport_rect_.w, viewport_rect_.h);
    const core::Vec3 background(0.075f, 0.085f, 0.10f);
    preview_frame_.clear(background);
    core::ShadeEnv env = previewEnv(background);
    preview_rasterizer_.begin(preview_frame_, env, preview_camera_.view(), preview_camera_.projection());
    drawInfiniteViewportGrid(preview_rasterizer_, preview_camera_);
    const std::string preview_id = ctx_.materials.materials_.find(material_.id) ? material_.id : material_id_;
    core::MeshInstance inst;
    inst.position = core::Vec3(0.0f, 0.85f, 0.0f);
    inst.scale = core::Vec3(1.6f);
    inst.albedo = core::Vec3(0.8f, 0.8f, 0.8f);
    inst.material.material_id = preview_id;
    preview_rasterizer_.drawInstancedMesh(*preview_meshes_[std::clamp(preview_shape_, 0, 2)],
                                           std::vector<core::MeshInstance>{inst});
    preview_rasterizer_.end();
}

void MaterialEditorWorkbench::prepare() {
    if (material_id_.empty()) return;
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
        const std::string preview_id = ctx_.materials.materials_.find(material_.id) ? material_.id : material_id_;
        core::MeshInstance inst;
        inst.position = core::Vec3(0.0f, 0.85f, 0.0f);
        inst.scale = core::Vec3(1.6f);
        inst.albedo = core::Vec3(0.8f, 0.8f, 0.8f);
        inst.material.material_id = preview_id;
        preview_rasterizer_.drawInstancedMesh(*preview_meshes_[std::clamp(preview_shape_, 0, 2)],
                                               std::vector<core::MeshInstance>{inst});
    }
    preview_rasterizer_.end();
}

void MaterialEditorWorkbench::renderViewport() {
    if (!visible || material_id_.empty() || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return;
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
}

void MaterialEditorWorkbench::drawHeader(core::Ui& ui) {
    const WorkbenchRect& r = header_rect_;
    ui.fill(r.x, r.y, r.w, r.h, theme::palette().bar_bg);
    ui.fill(r.x, r.y + r.h - 1, r.w, 1, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);
    const std::string title = std::string(pick("材质编辑器", "Material Editor")) + " · " +
                              (material_.name.empty() ? material_id_ : material_.name);
    ui.text(r.x + 16, r.y + 4, title.c_str(), theme::palette().text, 15, true);
    if (is_instance_ || read_only_) {
        const char* tag = is_instance_ ? pick("材质实例", "Material Instance") : tr(Str::ClassEditorReadOnlyTag);
        const core::Rgba tag_color = is_instance_ ? theme::palette().accent : theme::palette().warning;
        const int title_w = ui.textWidth(title.c_str(), 15, true);
        const int tag_w = ui.textWidth(tag, 11, true);
        const int tx = r.x + 16 + title_w + 12;
        ui.fill(tx, r.y + 4, tag_w + 14, 20, theme::palette().panel_bg_soft);
        ui.stroke(tx, r.y + 4, tag_w + 14, 20, tag_color);
        ui.text(tx + 7, r.y + 7, tag, tag_color, 11, true);
    }
    const std::string sub = compile_error_.empty()
                                ? std::string(pick("材质图编译就绪", "Material graph ready"))
                                : (std::string(pick("编译错误：", "Compile error: ")) + compile_error_);
    ui.text(r.x + 17, r.y + 25, sub.c_str(), compile_error_.empty() ? theme::palette().text_faint : theme::palette().warning,
            11, false, std::max(100, r.w - 260));
    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    if (ui.button(kIdBack, r.x + r.w - bw - 12, r.y + (r.h - 28) / 2, bw, 28, back_label.c_str(), false)) {
        viewport_camera_.reset();
        ctx_.workbenches.returnToMainWorkbench();
    }
}

void MaterialEditorWorkbench::drawProperties(core::Ui& ui) {
    const WorkbenchRect& r = props_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    int cy = r.y + 10;
    ui.header(cx, cy, cw, tr(Str::MaterialHeader));
    cy += 22;

    ui.text(cx, cy, pick("材质名称", "Material name"), theme::palette().text_dim, 10);
    cy += 14;
    if (!read_only_) {
        if (ui.textField(kIdNameField, cx, cy, cw, 22, &name_edit_)) {
            if (!name_edit_.empty() && name_edit_ != material_.name) {
                const std::string old_id = material_id_;
                const std::string new_id = (is_instance_ ? "instance:" : "project:") + name_edit_;
                const int rename_result =
                    is_instance_
                        ? ctx_.materials.materials_.renameProjectInstance(material_.name, name_edit_,
                                                                          ctx_.materials.materialResourceDir())
                        : ctx_.materials.materials_.renameProjectMaterial(material_.name, name_edit_,
                                                                          ctx_.materials.materialResourceDir());
                if (rename_result == 0) {
                    material_.name = name_edit_;
                    material_.id = new_id;
                    material_id_ = new_id;
                    ctx_.materials.renameMaterialReferences(old_id, new_id);
                    ctx_.workbenches.notifyMaterialEditorIdChanged(old_id, new_id);
                    if (is_instance_) {
                        dirty_ = false;
                        status_text_ = pick("实例已重命名", "Instance renamed");
                        ctx_.materials.materials_.touch();
                    } else {
                        commitMaterial(false);
                    }
                } else {
                    name_edit_ = material_.name;
                    status_text_ = pick("重命名失败：名称为空或已存在", "Rename failed: empty or duplicate name");
                }
            }
        }
        cy += 26;
        if (is_instance_) {
            const core::MaterialAsset* base = ctx_.materials.materials_.find(material_.base_material_id);
            const std::string base_name = base ? base->name : material_.base_material_id;
            ui.text(cx, cy,
                    (std::string(pick("基础材质：", "Base material: ")) + base_name).c_str(),
                    theme::palette().text_dim, 10, false, cw);
            cy += 16;
        }
    } else {
        ui.text(cx, cy + 3, material_.name.c_str(), theme::palette().text, 12);
        cy += 24;
    }

    // 混合模式与光照模型合并为一行，腾出空间展示节点属性与暴露参数。
    {
        const int qw = (cw - 18) / 4;
        const bool opaque = material_.blend == core::MaterialBlend::Opaque;
        const bool lit = material_.shading == core::MaterialShading::Lit;
        if (ui.button(kIdBlendOpaque, cx, cy, qw, 22, "Opaque", opaque) && canEditGraph() && !opaque) {
            material_.blend = core::MaterialBlend::Opaque;
            commitMaterial(false);
        }
        if (ui.button(kIdBlendCutout, cx + qw + 6, cy, qw, 22, "Cutout", !opaque) && canEditGraph() && opaque) {
            material_.blend = core::MaterialBlend::Cutout;
            commitMaterial(false);
        }
        if (ui.button(kIdShadingLit, cx + (qw + 6) * 2, cy, qw, 22, "Lit", lit) && canEditGraph() && !lit) {
            material_.shading = core::MaterialShading::Lit;
            commitMaterial(false);
        }
        if (ui.button(kIdShadingUnlit, cx + (qw + 6) * 3, cy, qw, 22, "Unlit", !lit) && canEditGraph() && lit) {
            material_.shading = core::MaterialShading::Unlit;
            commitMaterial(false);
        }
    }
    cy += 28;

    {
        const int bw = cw / 2 - 4;
        bool two_sided = material_.two_sided;
        if (ui.checkbox(kIdTwoSided, cx, cy, bw, pick("双面", "Two-sided"), &two_sided) && canEditGraph()) {
            material_.two_sided = two_sided;
            commitMaterial(false);
        }
        if (!read_only_) {
            if (ui.button(kIdSave, cx + bw + 8, cy, bw, 24,
                          is_instance_ ? pick("保存实例", "Save Instance") : pick("保存材质", "Save Material"), false)) {
                commitMaterial(true);
            }
        } else if (ui.button(kIdCopyBuiltin, cx + bw + 8, cy, bw, 24,
                              pick("复制为项目材质", "Duplicate as Project Material"), false)) {
            const std::string new_id = ctx_.materials.duplicateMaterialToProject(material_id_);
            if (!new_id.empty()) ctx_.workbenches.openMaterialEditor(new_id);
            return;
        }
        cy += 28;
    }

    if (!status_text_.empty()) {
        ui.text(cx, cy, status_text_.c_str(), theme::palette().text_faint, 10, false, cw);
        cy += 16;
    }

    // 下方区域统一滚动：选中节点属性、暴露参数、纹理槽。
    const int scroll_top = cy + 2;
    const int scroll_h = r.y + r.h - 8 - scroll_top;
    if (scroll_h < 32) {
        props_content_height_ = 0.0f;
        if (props_scroll_view_) props_scroll_view_->visible = false;
        return;
    }
    ui.fill(cx, scroll_top - 2, cw, 1, theme::palette().panel_border);
    if (props_scroll_view_) {
        props_scroll_view_->visible = true;
        props_scroll_view_->setBounds(r.x + 1, scroll_top, r.w - 2, scroll_h);
        props_scroll_view_->setContentHeight(props_content_height_);
    }
}

void MaterialEditorWorkbench::drawPropertiesContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                     int viewport_h, float scroll) {
    const int cx = viewport_x + 11;
    const int cw = viewport_w - 22;
    const int view_bottom = viewport_y + viewport_h;
    const int scroll_px = static_cast<int>(std::lround(scroll));
    int y = viewport_y - scroll_px;
    const int row_x = cx;
    const int row_w = cw - 10;
    auto rowVisible = [&](int top, int height) { return top >= viewport_y && top + height <= view_bottom; };

    // 选中节点参数。
    core::MaterialNode* node = selectedNode();
    if (node) {
        if (rowVisible(y, 22)) {
            std::string head =
                std::string(pick("节点 #", "Node #")) + std::to_string(node->id) + " · " +
                materialNodeTypeLabel(node->type);
            if (selected_nodes_.size() > 1) {
                head += " · " + std::string(pick("已选 ", "Selected ")) + std::to_string(selected_nodes_.size());
            }
            ui.text(row_x, y, head.c_str(), theme::palette().text, 12, true, row_w);
        }
        y += 24;
        if (canEditGraph()) {
            const core::MaterialNodePropertyKind prop = core::materialNodePropertyKind(node->type);
            // 所有节点都可以命名，参数节点名称同时作为暴露参数名称。
            if (rowVisible(y, 38)) {
                ui.text(row_x, y,
                        core::materialNodeIsParameter(node->type) ? pick("参数名", "Parameter name")
                                                                  : pick("节点名称", "Node name"),
                        theme::palette().text_dim, 10);
                std::string node_name = node->name;
                if (ui.textField(kIdNodeNameField, row_x, y + 14, row_w, 20, &node_name) && node_name != node->name) {
                    node->name = node_name;
                    commitMaterial(false);
                }
            }
            y += 42;
            if (prop == core::MaterialNodePropertyKind::Color) {
                if (rowVisible(y, 20)) {
                    float rgb[3] = {node->value.x, node->value.y, node->value.z};
                    bool changed = false;
                    const int fw = (row_w - 12) / 3;
                    for (int i = 0; i < 3; ++i) {
                        if (ui.numberField(kIdNodeField + i, row_x + i * (fw + 6), y, fw, &rgb[i], 0.0f, 1.0f)) {
                            changed = true;
                        }
                    }
                    if (changed) {
                        node->value.x = rgb[0];
                        node->value.y = rgb[1];
                        node->value.z = rgb[2];
                        node->value.w = 1.0f;
                        commitMaterial(false);
                    }
                }
                y += 26;
            } else if (prop == core::MaterialNodePropertyKind::Float) {
                if (rowVisible(y, 20)) {
                    float value = node->value.x;
                    if (ui.numberField(kIdNodeField, row_x, y, row_w, &value, -1000.0f, 1000.0f)) {
                        if (node->type == "value_noise" || node->type == "worley_noise") {
                            node->value.x = value;
                        } else {
                            node->value = core::Vec4(value, value, value, 1.0f);
                        }
                        commitMaterial(false);
                    }
                }
                y += 26;
            } else if (prop == core::MaterialNodePropertyKind::Vector4) {
                if (rowVisible(y, 80)) {
                    const auto labels = vector4ParameterLabels(node->type);
                    float values[4] = {node->value.x, node->value.y, node->value.z, node->value.w};
                    bool changed = false;
                    const int fw = (row_w - 8) / 2;
                    for (int i = 0; i < 4; ++i) {
                        float lo = -100.0f, hi = 100.0f;
                        vector4ParameterRange(node->type, i, &lo, &hi);
                        const int fx = row_x + (i % 2) * (fw + 8);
                        const int fy = y + (i / 2) * 40;
                        ui.text(fx, fy, labels[static_cast<size_t>(i)].c_str(), theme::palette().text_dim, 10);
                        if (ui.numberField(kIdNodeField + i, fx, fy + 12, fw, &values[i], lo, hi)) changed = true;
                    }
                    if (changed) {
                        node->value = core::Vec4(values[0], values[1], values[2], values[3]);
                        commitMaterial(false);
                    }
                }
                y += 82;
            } else if (prop == core::MaterialNodePropertyKind::ClampRange) {
                if (rowVisible(y, 20)) {
                    float lo = node->value.x;
                    float hi = node->value.y;
                    bool changed = false;
                    const int fw = row_w / 2 - 4;
                    if (ui.numberField(kIdNodeField, row_x, y, fw, &lo, -10.0f, 10.0f)) changed = true;
                    if (ui.numberField(kIdNodeField + 1, row_x + fw + 8, y, fw, &hi, -10.0f, 10.0f)) changed = true;
                    if (changed) {
                        node->value.x = lo;
                        node->value.y = hi;
                        commitMaterial(false);
                    }
                }
                y += 26;
            } else if (prop == core::MaterialNodePropertyKind::ChannelIndex) {
                if (rowVisible(y, 20)) {
                    float channel = node->channel;
                    if (ui.numberField(kIdNodeField, row_x, y, row_w, &channel, 0.0f, 3.0f)) {
                        node->channel = std::round(channel);
                        commitMaterial(false);
                    }
                }
                y += 26;
            } else if (prop == core::MaterialNodePropertyKind::TexturePath) {
                if (rowVisible(y, 126)) {
                    if (texture_choices_dirty_ && !ctx_.ui.popupOpen()) refreshTextureChoices();
                    if (texture_choice_ptrs_.empty()) refreshTextureChoices();
                    const int item_count = static_cast<int>(texture_choice_ptrs_.size());
                    auto findChoiceIndex = [&](const std::string& value) {
                        for (int i = 0; i < item_count; ++i) {
                            if (texture_choice_values_[static_cast<size_t>(i)] == value) return i;
                        }
                        return -1;
                    };
                    ui.text(row_x, y, pick("导入纹理", "Imported texture"), theme::palette().text_dim, 10);
                    if (texture_dropdown_node_ != node->id) {
                        texture_dropdown_node_ = node->id;
                        texture_dropdown_selected_ = std::max(0, findChoiceIndex(node->texture));
                        texture_dropdown_last_index_ = texture_dropdown_selected_;
                        texture_dropdown_value_ = node->texture;
                    } else if (texture_dropdown_value_ != node->texture) {
                        texture_dropdown_selected_ = std::max(0, findChoiceIndex(node->texture));
                        texture_dropdown_last_index_ = texture_dropdown_selected_;
                        texture_dropdown_value_ = node->texture;
                    }
                    if (texture_dropdown_selected_ < 0 || texture_dropdown_selected_ >= item_count) {
                        texture_dropdown_selected_ = 0;
                        texture_dropdown_last_index_ = 0;
                    }
                    ui.dropdown(kIdTextureField, row_x, y + 14, row_w, 22, texture_choice_ptrs_.data(), item_count,
                                &texture_dropdown_selected_);
                    if (texture_dropdown_selected_ != texture_dropdown_last_index_ &&
                        texture_dropdown_selected_ >= 0 && texture_dropdown_selected_ < item_count) {
                        const std::string value =
                            texture_choice_values_[static_cast<size_t>(texture_dropdown_selected_)];
                        node->texture = value;
                        std::string path;
                        int layer = core::kTextureLayerColor;
                        core::splitTextureReference(value, &path, &layer);
                        if (layer == core::kTextureLayerNormal) {
                            node->normal_map = true;
                            node->srgb = false;
                        } else if (layer == core::kTextureLayerRoughness) {
                            node->normal_map = false;
                            node->srgb = false;
                        } else if (!value.empty()) {
                            node->normal_map = false;
                            node->srgb = true;
                        }
                        texture_dropdown_last_index_ = texture_dropdown_selected_;
                        texture_dropdown_value_ = node->texture;
                        commitMaterial(false);
                    }
                    const bool invalid_ref = !node->texture.empty() && !core::isTextureAssetReference(node->texture);
                    int offset = 40;
                    if (invalid_ref) {
                        ui.text(row_x, y + offset,
                                pick("当前贴图不是导入纹理，不允许直接读取图片文件，请重新选择。",
                                     "Current texture is not an imported texture; direct image files are not allowed."),
                                theme::palette().warning, 10, false, row_w);
                        offset += 30;
                    } else {
                        if (!node->texture.empty()) {
                            ui.text(row_x, y + offset, node->texture.c_str(), theme::palette().text_dim, 10, false,
                                    row_w);
                        }
                        offset += 18;
                    }
                    bool srgb = node->srgb;
                    if (ui.checkbox(kIdSrgb, row_x, y + offset, row_w, pick("sRGB 颜色贴图", "sRGB color map"), &srgb) &&
                        srgb != node->srgb) {
                        node->srgb = srgb;
                        commitMaterial(false);
                    }
                    offset += 20;
                    bool normal_map = node->normal_map;
                    if (ui.checkbox(kIdNormalMap, row_x, y + offset, row_w, pick("法线贴图", "Normal map"), &normal_map) &&
                        normal_map != node->normal_map) {
                        node->normal_map = normal_map;
                        commitMaterial(false);
                    }
                }
                y += 126;
            }
            if (rowVisible(y, 20)) {
                if (ui.button(kIdDisconnect, row_x, y, row_w, 20,
                              pick("断开该节点连线", "Disconnect node links"), false)) {
                    removeNodeLinks(node->id);
                }
            }
            y += 26;
        } else {
            if (!node->name.empty() && rowVisible(y, 18)) {
                ui.text(row_x, y, node->name.c_str(), theme::palette().text, 11, false, row_w);
            }
            y += 22;
            if (is_instance_ && rowVisible(y, 18)) {
                ui.text(row_x, y, pick("材质实例仅允许修改下方开放参数与纹理槽，节点与其它属性只读。",
                                       "Material instance only allows editing exposed parameters and texture slots; nodes and other properties are read-only."),
                        theme::palette().text_faint, 10, false, row_w);
            }
            y += 22;
        }
    } else {
        if (rowVisible(y, 34)) {
            ui.text(row_x, y,
                    pick("点击节点查看/编辑参数；点击输出端口再点击输入端口连线。",
                         "Click a node to edit; click an output pin then an input pin to link."),
                    theme::palette().text_faint, 11, false, row_w);
        }
        y += 38;
    }

    // 暴露参数（可直接编辑材质默认值，等价于修改对应参数节点数值）与纹理槽。
    if (rowVisible(y, 8)) ui.fill(row_x, y, row_w, 1, theme::palette().panel_border);
    y += 10;
    const auto params = core::enumerateMaterialParams(material_);
    const auto textures = core::enumerateMaterialTextures(material_);
    if (rowVisible(y, 18)) {
        ui.text(row_x, y, (std::string(pick("暴露参数", "Parameters")) + " (" + std::to_string(params.size()) + "/16)").c_str(),
                theme::palette().text_dim, 11);
    }
    y += 20;
    if (params.empty()) {
        if (rowVisible(y, 18)) {
            ui.text(row_x, y, pick("当前材质没有暴露参数", "No exposed parameters"), theme::palette().text_faint, 11);
        }
        y += 22;
    }
    for (size_t i = 0; i < params.size(); ++i) {
        const core::MaterialParamInfo& info = params[i];
        core::MaterialNode* param_node = core::findMaterialNode(material_, info.node_id);
        const int row_h = info.is_color ? 44 : 26;
        if (param_node && rowVisible(y, row_h - 2)) {
            const int label_w = std::min(150, std::max(76, row_w / 2));
            if (info.is_color) {
                ui.text(row_x, y, info.name.c_str(), theme::palette().text, 11, false, row_w);
                if (read_only_) {
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), "R %.3f   G %.3f   B %.3f", static_cast<double>(param_node->value.x),
                                  static_cast<double>(param_node->value.y), static_cast<double>(param_node->value.z));
                    ui.text(row_x, y + 16, buf, theme::palette().text_dim, 11);
                } else {
                    float rgb[3] = {param_node->value.x, param_node->value.y, param_node->value.z};
                    bool changed = false;
                    const int fw = (row_w - 12) / 3;
                    for (int c = 0; c < 3; ++c) {
                        if (ui.numberField(kIdExposedParamField + static_cast<int>(i) * 4 + c,
                                           row_x + c * (fw + 6), y + 16, fw, &rgb[c], 0.0f, 1.0f)) {
                            changed = true;
                        }
                    }
                    if (changed) {
                        param_node->value.x = rgb[0];
                        param_node->value.y = rgb[1];
                        param_node->value.z = rgb[2];
                        param_node->value.w = 1.0f;
                        recordInstanceOverride(info.name, param_node->value);
                        commitMaterial(false);
                    }
                }
            } else {
                ui.text(row_x, y + 3, info.name.c_str(), theme::palette().text, 11, false, label_w - 6);
                if (read_only_) {
                    char buf[40];
                    std::snprintf(buf, sizeof(buf), "%.4g", static_cast<double>(param_node->value.x));
                    ui.text(row_x + label_w, y + 3, buf, theme::palette().text_dim, 11);
                } else {
                    float value = param_node->value.x;
                    if (ui.numberField(kIdExposedParamField + static_cast<int>(i) * 4, row_x + label_w, y,
                                       row_w - label_w, &value, -1000.0f, 1000.0f)) {
                        param_node->value = core::Vec4(value, value, value, 1.0f);
                        recordInstanceOverride(info.name, param_node->value);
                        commitMaterial(false);
                    }
                }
            }
        }
        y += row_h;
    }
    if (rowVisible(y, 8)) ui.fill(row_x, y, row_w, 1, theme::palette().panel_border);
    y += 10;
    if (rowVisible(y, 18)) {
        ui.text(row_x, y, (std::string(pick("纹理槽", "Textures")) + " (" + std::to_string(textures.size()) + "/8)").c_str(),
                theme::palette().text_dim, 11);
    }
    y += 20;
    if ((texture_choices_dirty_ || texture_choice_ptrs_.empty()) && !ctx_.ui.popupOpen()) refreshTextureChoices();
    for (size_t ti = 0; ti < textures.size(); ++ti) {
        const core::MaterialTextureInfo& info = textures[ti];
        const int slot_index = static_cast<int>(ti);
        if (is_instance_) {
            core::MaterialNode* node = core::findMaterialNode(material_, info.node_id);
            const bool overridden = isInstanceTextureOverridden(info.name);
            const int row_h = 46;
            if (node && rowVisible(y, row_h)) {
                const int item_count = static_cast<int>(texture_choice_ptrs_.size());
                auto findChoiceIndex = [&](const std::string& current_value) {
                    for (int k = 0; k < item_count; ++k) {
                        if (texture_choice_values_[static_cast<size_t>(k)] == current_value) return k;
                    }
                    return -1;
                };
                const std::string label =
                    "· " + info.name + (overridden ? pick("（已覆盖）", " (Overridden)") : std::string());
                const int reset_w = 52;
                ui.text(row_x, y, label.c_str(), overridden ? theme::palette().accent : theme::palette().text, 11,
                        false, row_w - (overridden ? reset_w + 4 : 0));
                if (overridden && ui.button(kIdTextureSlotReset + slot_index, row_x + row_w - reset_w, y - 2,
                                            reset_w, 18, pick("重置", "Reset"), false)) {
                    resetInstanceTextureOverride(info.name, info.node_id);
                }
                int& selected = texture_slot_selected_[slot_index];
                int& last = texture_slot_last_[slot_index];
                std::string& pending_value = texture_slot_value_[slot_index];
                const std::string current = node->texture;
                const int current_index = std::max(0, findChoiceIndex(current));
                if (last < 0 || pending_value != current) {
                    selected = current_index;
                    last = current_index;
                    pending_value = current;
                }
                if (selected < 0 || selected >= item_count) {
                    selected = current_index;
                    last = selected;
                    pending_value = current;
                }
                ui.dropdown(kIdTextureSlotDropdown + slot_index, row_x, y + 16, row_w, 22,
                            texture_choice_ptrs_.data(), item_count, &selected);
                if (selected != last && selected >= 0 && selected < item_count) {
                    const std::string chosen = texture_choice_values_[static_cast<size_t>(selected)];
                    node->texture = chosen;
                    recordInstanceTextureOverride(info.name, chosen);
                    last = selected;
                    pending_value = chosen;
                    commitMaterial(false);
                }
            }
            y += row_h;
        } else {
            if (rowVisible(y, 16)) {
                const std::string label = "· " + info.name + (info.path.empty() ? std::string() : (" = " + info.path));
                ui.text(row_x, y, label.c_str(), theme::palette().text, 11, false, row_w);
            }
            y += 18;
        }
    }
    props_content_height_ = static_cast<float>(std::max(0, y - viewport_y + scroll_px));
    if (props_scroll_view_) props_scroll_view_->setContentHeight(props_content_height_);
}

void MaterialEditorWorkbench::drawNodeGraph(core::Ui& ui) {
    const WorkbenchRect& r = graph_rect_;
    ui.panel(r.x, r.y, r.w, r.h);
    const int toolbar_h = 34;
    const int canvas_x = r.x + 1;
    const int canvas_y = r.y + toolbar_h;
    const int canvas_w = r.w - 2;
    const int canvas_h = r.h - toolbar_h - 1;
    if (canvas_w <= 10 || canvas_h <= 10) {
        if (node_graph_view_ && node_graph_view_->canvasView()) node_graph_view_->canvasView()->visible = false;
        return;
    }
    ui.fill(canvas_x, canvas_y, canvas_w, canvas_h, theme::palette().panel_bg);
    if (node_graph_view_ && node_graph_view_->canvasView()) {
        node_graph_view_->canvasView()->visible = true;
        node_graph_view_->canvasView()->setBounds(canvas_x, canvas_y, canvas_w, canvas_h);
    }
    if (fit_graph_pending_) {
        fitGraphToView(canvas_x, canvas_y, canvas_w, canvas_h);
        fit_graph_pending_ = false;
    }

    // 工具栏：添加节点 / 删除节点 / 操作提示。
    if (ui.button(kIdAddNode, r.x + 8, r.y + 5, 86, 24, pick("+ 添加节点", "+ Add Node"),
                  show_add_menu_ && canEditGraph()) &&
        canEditGraph()) {
        show_add_menu_ = !show_add_menu_;
    }
    if (ui.button(kIdDeleteNode, r.x + 100, r.y + 5, 86, 24, pick("删除节点", "Delete Node"),
                  canEditGraph() && (!selected_nodes_.empty() || selected_node_ >= 0)) &&
        canEditGraph()) {
        std::vector<int> ids = selected_nodes_;
        if (ids.empty() && selected_node_ >= 0) ids.push_back(selected_node_);
        for (int id : ids) deleteNode(id);
        if (!ids.empty()) commitMaterial(false);
    }
    if (ui.button(kIdFitGraph, r.x + 192, r.y + 5, 86, 24, pick("适应全图", "Fit All"), false)) {
        fitGraphToView(canvas_x, canvas_y, canvas_w, canvas_h);
    }
    ui.text(r.x + 286, r.y + 10,
            pick("滚轮缩放 · 左键空白框选 / 拖动节点 · 右键空白添加 / 右键节点删除 · 双击连线加中继点（中键删除）",
                 "Wheel zoom · LMB blank box-select / drag nodes · RMB blank add / RMB node manage · Double-click wire for reroute (MMB removes)"),
            theme::palette().text_faint, 11, false, std::max(40, r.w - 294));
}

void MaterialEditorWorkbench::collectNodeGraphLayout(NodeGraphLayout* out) {
    if (!out) return;
    out->pins.clear();
    out->boxes.clear();
    out->reroutes.clear();
    const WorkbenchRect& r = graph_rect_;
    const int canvas_x = r.x + 1;
    const int canvas_y = r.y + 34;
    auto screenX = [&](float gx) { return canvas_x + 8 + static_cast<int>(pan_x_ + gx * zoom_); };
    auto screenY = [&](float gy) { return canvas_y + 8 + static_cast<int>(pan_y_ + gy * zoom_); };
    for (const core::MaterialNode& node : material_.graph.nodes) {
        const int nx = screenX(node.x);
        const int ny = screenY(node.y);
        const int nw = static_cast<int>(nodeWidth() * zoom_);
        const int nh = static_cast<int>(nodeHeight(node) * zoom_);
        out->boxes.push_back(NodeBox{node.id, nx, ny, nw, nh});
        const int pin_spacing = nodePinSpacing(node.type);
        const int pin_top = static_cast<int>(34 * zoom_) + static_cast<int>(pin_spacing * 0.5f * zoom_);
        const int in_count = core::materialNodeInputCount(node.type);
        for (int i = 0; i < in_count; ++i) {
            out->pins.push_back(
                PinHit{node.id, i, false, nx, ny + pin_top + i * static_cast<int>(pin_spacing * zoom_)});
        }
        const int out_count = core::materialNodeOutputCount(node.type);
        for (int i = 0; i < out_count; ++i) {
            out->pins.push_back(
                PinHit{node.id, i, true, nx + nw, ny + pin_top + i * static_cast<int>(pin_spacing * zoom_)});
        }
    }
    for (size_t li = 0; li < material_.graph.links.size(); ++li) {
        const core::MaterialLink& link = material_.graph.links[li];
        for (size_t pi = 0; pi < link.points.size(); ++pi) {
            out->reroutes.push_back(RerouteHit{static_cast<int>(li), static_cast<int>(pi),
                                               screenX(link.points[pi].x), screenY(link.points[pi].y)});
        }
    }
}

void MaterialEditorWorkbench::drawNodeGraphCanvas(core::Ui& ui) {
    const WorkbenchRect& r = graph_rect_;
    const int toolbar_h = 34;
    const int canvas_x = r.x + 1;
    const int canvas_y = r.y + toolbar_h;
    const int canvas_w = r.w - 2;
    const int canvas_h = r.h - toolbar_h - 1;
    if (canvas_w <= 10 || canvas_h <= 10) return;

    // 节点调色盘的颜色变化实时写回节点并落盘。
    if (color_palette_node_ >= 0 && canEditGraph()) {
        if (ui.paletteChanged(kIdNodePalette)) {
            if (core::MaterialNode* node = core::findMaterialNode(material_, color_palette_node_)) {
                node->value = core::Vec4(inline_color_.x, inline_color_.y, inline_color_.z, 1.0f);
                commitMaterial(false);
            }
        }
        if (!ui.popupOpen()) color_palette_node_ = -1;
    }

    if (show_add_menu_) {
        const std::vector<std::string> addable_types = addableMaterialNodeTypes();
        const int menu_w = 180;
        const int item_h = 24;
        const int count = static_cast<int>(addable_types.size());
        const int menu_h = count * (item_h + 2) + 8;
        const int mx = r.x + 8;
        const int my = r.y + toolbar_h + 4;
        ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
        ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
        ui.blockRect(mx, my, menu_w, menu_h);
        for (int i = 0; i < count; ++i) {
            const std::string label = materialNodeTypeLabel(addable_types[static_cast<size_t>(i)]);
            if (ui.button(kIdAddItem + i, mx + 4, my + 4 + i * (item_h + 2), menu_w - 8, item_h, label.c_str(),
                          false)) {
                if (canEditGraph()) {
                    const int new_id = nextNodeId();
                    addNodeOfType(addable_types[static_cast<size_t>(i)].c_str(),
                                  40.0f + static_cast<float>((new_id * 37) % 220),
                                  30.0f + static_cast<float>((new_id * 71) % 220));
                }
                show_add_menu_ = false;
            }
        }
        return;
    }

    const core::MouseState& mouse = ctx_.input.mouse;
    const bool over_canvas = mouse.x >= canvas_x && mouse.y >= canvas_y && mouse.x < canvas_x + canvas_w &&
                             mouse.y < canvas_y + canvas_h && !ctx_.ui.popupOpen();

    auto screenX = [&](float gx) { return canvas_x + 8 + static_cast<int>(pan_x_ + gx * zoom_); };
    auto screenY = [&](float gy) { return canvas_y + 8 + static_cast<int>(pan_y_ + gy * zoom_); };
    auto graphX = [&](int sx) { return (static_cast<float>(sx) - canvas_x - 8 - pan_x_) / zoom_; };
    auto graphY = [&](int sy) { return (static_cast<float>(sy) - canvas_y - 8 - pan_y_) / zoom_; };

    // 节点图背景网格：随画布平移缩放，主网格线稍明显。
    {
        const int grid_step = 20;
        const int major_every = 5;
        const core::Rgba border = theme::palette().panel_border;
        const core::Rgba minor_grid = core::rgba(border.r, border.g, border.b, 24);
        const core::Rgba major_grid = core::rgba(border.r, border.g, border.b, 46);
        const int first_x = static_cast<int>(std::floor(graphX(canvas_x) / grid_step));
        const int last_x = static_cast<int>(std::ceil(graphX(canvas_x + canvas_w) / grid_step));
        for (int gi = first_x; gi <= last_x; ++gi) {
            const int sx = screenX(static_cast<float>(gi * grid_step));
            if (sx < canvas_x || sx >= canvas_x + canvas_w) continue;
            ui.fill(sx, canvas_y, 1, canvas_h, (gi % major_every) == 0 ? major_grid : minor_grid);
        }
        const int first_y = static_cast<int>(std::floor(graphY(canvas_y) / grid_step));
        const int last_y = static_cast<int>(std::ceil(graphY(canvas_y + canvas_h) / grid_step));
        for (int gi = first_y; gi <= last_y; ++gi) {
            const int sy = screenY(static_cast<float>(gi * grid_step));
            if (sy < canvas_y || sy >= canvas_y + canvas_h) continue;
            ui.fill(canvas_x, sy, canvas_w, 1, (gi % major_every) == 0 ? major_grid : minor_grid);
        }
    }

    NodeGraphLayout layout;
    collectNodeGraphLayout(&layout);
    std::vector<PinHit>& pins = layout.pins;
    std::vector<NodeBox>& boxes = layout.boxes;
    std::vector<RerouteHit>& reroutes = layout.reroutes;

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

    auto linkAnchors = [&](size_t link_index, std::vector<core::Vec2>* out) -> bool {
        if (link_index >= material_.graph.links.size()) return false;
        const core::MaterialLink& link = material_.graph.links[link_index];
        int ax = 0, ay = 0, bx = 0, by = 0;
        if (!pinPosition(link.from_node, link.from_pin, true, &ax, &ay)) return false;
        if (!pinPosition(link.to_node, link.to_pin, false, &bx, &by)) return false;
        out->clear();
        out->push_back(core::Vec2{static_cast<float>(ax), static_cast<float>(ay)});
        for (const core::Vec2& point : link.points) {
            out->push_back(core::Vec2{static_cast<float>(screenX(point.x)), static_cast<float>(screenY(point.y))});
        }
        out->push_back(core::Vec2{static_cast<float>(bx), static_cast<float>(by)});
        return true;
    };

    auto inlineEditorSize = [&](const std::string& type, int* out_w, int* out_h) -> bool {
        const core::MaterialNodePropertyKind prop = core::materialNodePropertyKind(type);
        if (prop == core::MaterialNodePropertyKind::Color) {
            *out_w = 224;
            *out_h = 58;
            return true;
        }
        if (prop == core::MaterialNodePropertyKind::Float && type != "const_float") {
            *out_w = 180;
            *out_h = 34;
            return true;
        }
        if (prop == core::MaterialNodePropertyKind::ChannelIndex) {
            *out_w = 180;
            *out_h = 34;
            return true;
        }
        if (prop == core::MaterialNodePropertyKind::ClampRange) {
            *out_w = 190;
            *out_h = 34;
            return true;
        }
        if (prop == core::MaterialNodePropertyKind::Vector4) {
            *out_w = 300;
            *out_h = 76;
            return true;
        }
        return false;
    };
    auto inNodeFloatRect = [&](int node_id, WorkbenchRect* out) -> bool {
        for (const NodeBox& box : boxes) {
            if (box.id != node_id) continue;
            const int inset = std::max(3, static_cast<int>(5.0f * zoom_));
            out->x = box.x + inset;
            out->y = box.y + inset;
            out->w = std::max(40, box.w - inset * 2);
            out->h = 18;
            return true;
        }
        return false;
    };
    bool inline_in_node = false;
    WorkbenchRect inline_rect{0, 0, 0, 0};
    if (inline_edit_node_ >= 0 && canEditGraph()) {
        const core::MaterialNode* inline_node = core::findMaterialNode(material_, inline_edit_node_);
        int iw = 0, ih = 0;
        const core::MaterialNodePropertyKind inline_kind =
            inline_node ? core::materialNodePropertyKind(inline_node->type) : core::MaterialNodePropertyKind::None;
        if (inline_node && inline_kind == core::MaterialNodePropertyKind::Float &&
            inline_node->type == "const_float") {
            // 常量数值节点：直接在节点头部数字位置编辑，不弹独立面板。
            if (inNodeFloatRect(inline_edit_node_, &inline_rect)) {
                inline_in_node = true;
            }
        } else if (inline_node && inlineEditorSize(inline_node->type, &iw, &ih)) {
            for (const NodeBox& box : boxes) {
                if (box.id != inline_edit_node_) continue;
                int ix = box.x;
                int iy = box.y + box.h + 8;
                ix = std::clamp(ix, canvas_x + 4, std::max(canvas_x + 4, canvas_x + canvas_w - iw - 4));
                iy = std::clamp(iy, canvas_y + 4, std::max(canvas_y + 4, canvas_y + canvas_h - ih - 4));
                inline_rect = WorkbenchRect{ix, iy, iw, ih};
                break;
            }
        }
    }
    auto clearInlineEdit = [&]() {
        if (inline_in_node) return;  // 节点内数值编辑在绘制阶段提交并收起，避免丢失未提交输入
        inline_edit_node_ = -1;
        inline_color_node_ = -1;
    };
    std::vector<std::string> link_menu_types;
    WorkbenchRect link_menu_rect{0, 0, 0, 0};
    if (link_menu_open_) {
        link_menu_types = compatibleNodeTypesForPin(link_from_output_);
        if (!link_menu_types.empty()) {
            const int menu_w = 180;
            const int item_h = 22;
            const int menu_h = static_cast<int>(link_menu_types.size()) * (item_h + 2) + 8;
            const int mx = std::clamp(link_menu_x_, canvas_x + 4,
                                      std::max(canvas_x + 4, canvas_x + canvas_w - menu_w - 4));
            const int my = std::clamp(link_menu_y_, canvas_y + 4,
                                      std::max(canvas_y + 4, canvas_y + canvas_h - menu_h - 4));
            link_menu_rect = WorkbenchRect{mx, my, menu_w, menu_h};
        }
    }
    const bool hover_active = over_canvas && !read_only_;
    const int type_tag_extra = std::max(14, static_cast<int>(18.0f * zoom_));

    PinHit* hover_pin = nullptr;
    RerouteHit* hover_reroute = nullptr;
    NodeBox* hover_box = nullptr;
    if (hover_active) {
        for (PinHit& hit : pins) {
            const int dx = mouse.x - hit.x;
            const int dy = mouse.y - hit.y;
            if (dx * dx + dy * dy <= 100) {
                hover_pin = &hit;
                break;
            }
        }
        if (!hover_pin) {
            for (RerouteHit& hit : reroutes) {
                const int dx = mouse.x - hit.x;
                const int dy = mouse.y - hit.y;
                if (dx * dx + dy * dy <= 12 * 12) {
                    hover_reroute = &hit;
                    break;
                }
            }
        }
        if (!hover_pin && !hover_reroute) {
            for (NodeBox& box : boxes) {
                if (mouse.x >= box.x && mouse.x < box.x + box.w && mouse.y >= box.y - type_tag_extra &&
                    mouse.y < box.y + box.h) {
                    hover_box = &box;
                    break;
                }
            }
        }
    }
    if (hover_active && (hover_pin || hover_reroute)) ui.setCursorHand(true);

    // 绘制连线：每段都使用类似 UE5 的柔和三次贝塞尔曲线，中继点作为曲线锚点。
    std::vector<core::Vec2> anchors;
    for (size_t li = 0; li < material_.graph.links.size(); ++li) {
        if (!linkAnchors(li, &anchors) || anchors.size() < 2) continue;
        bool any_visible = false;
        for (const core::Vec2& point : anchors) {
            if (point.x >= canvas_x - 80 && point.x <= canvas_x + canvas_w + 80 && point.y >= canvas_y - 80 &&
                point.y <= canvas_y + canvas_h + 80) {
                any_visible = true;
                break;
            }
        }
        if (!any_visible) continue;
        for (size_t i = 0; i + 1 < anchors.size(); ++i) {
            drawBezierWire(ui, anchors[i].x, anchors[i].y, anchors[i + 1].x, anchors[i + 1].y,
                           theme::palette().accent, zoom_);
        }
    }
    if (linking_) {
        int ax = 0, ay = 0;
        if (pinPosition(link_from_node_, link_from_pin_, link_from_output_, &ax, &ay)) {
            float ex = static_cast<float>(mouse.x);
            float ey = static_cast<float>(mouse.y);
            if (hover_pin && hover_pin->output != link_from_output_) {
                ex = static_cast<float>(hover_pin->x);
                ey = static_cast<float>(hover_pin->y);
            }
            // 拖动接口时引出白色高亮的临时连线。
            drawBezierWire(ui, static_cast<float>(ax), static_cast<float>(ay), ex, ey, core::rgba(255, 255, 255, 255),
                           zoom_, 3);
        }
    }


    // 绘制节点：阴影 + 双层圆角边框 + 顶部类型标签 + 头部信息区。
    for (const core::MaterialNode& node : material_.graph.nodes) {
        NodeBox* box = nullptr;
        for (NodeBox& candidate : boxes) {
            if (candidate.id == node.id) {
                box = &candidate;
                break;
            }
        }
        if (!box) continue;
        if (box->x > canvas_x + canvas_w + type_tag_extra || box->x + box->w < canvas_x - type_tag_extra ||
            box->y > canvas_y + canvas_h || box->y + box->h + type_tag_extra < canvas_y) {
            continue;
        }
        const bool selected = isNodeSelected(node.id);
        const bool hovered = hover_box && hover_box->id == node.id;
        const core::Rgba accent = theme::palette().accent;
        const core::Rgba soft = theme::palette().panel_bg_soft;

        // 节点上方类型标签。
        const std::string type_label = materialNodeTypeLabel(node.type);
        const int tag_font = zoom_ < 0.75f ? 9 : 10;
        const int tag_w = std::min(box->w, std::max(34, ui.textWidth(type_label.c_str(), tag_font, true) + 16));
        const int tag_h = tag_font + 9;
        const int tag_x = box->x;
        const int tag_y = box->y - tag_h - 4;
        if (tag_y >= canvas_y - 2) {
            ui.roundedRect(tag_x + 1, tag_y + 2, tag_w, tag_h, 4, core::rgba(0, 0, 0, 70));
            ui.roundedRect(tag_x, tag_y, tag_w, tag_h, 4, selected ? accent : theme::palette().accent_soft);
            ui.roundedRect(tag_x + 1, tag_y + 1, tag_w - 2, tag_h - 2, 3, theme::palette().panel_bg);
            ui.text(tag_x + 7, tag_y + 4, type_label.c_str(), selected ? accent : theme::palette().text, tag_font, true,
                    std::max(10, tag_w - 12));
        }

        // 柔和双层投影与选中外发光。
        ui.roundedRect(box->x + 2, box->y + 6, box->w, box->h, 9, core::rgba(0, 0, 0, 55));
        ui.roundedRect(box->x + 1, box->y + 3, box->w, box->h, 8, core::rgba(0, 0, 0, 95));
        if (selected) {
            ui.roundedRect(box->x - 7, box->y - 7, box->w + 14, box->h + 14, 12, core::rgba(255, 190, 60, 26));
            ui.roundedRect(box->x - 4, box->y - 4, box->w + 8, box->h + 8, 9, core::rgba(255, 190, 60, 66));
        }
        // 外框、亮边与带渐变的圆角主体。
        const core::Rgba outer_border = selected ? core::rgba(250, 252, 255, 255)
                                                : (hovered ? core::rgba(156, 170, 190, 255) : core::rgba(96, 108, 126, 255));
        const core::Rgba rim = selected ? core::rgba(255, 226, 170, 150) : core::rgba(255, 255, 255, 36);
        ui.roundedRect(box->x - 2, box->y - 2, box->w + 4, box->h + 4, 9, outer_border);
        ui.roundedRect(box->x - 1, box->y - 1, box->w + 2, box->h + 2, 8, rim);
        const int header_h = std::clamp(std::max(16, static_cast<int>(30.0f * zoom_)), 1, std::max(1, box->h - 1));
        drawNodeSurface(ui, box->x, box->y, box->w, box->h, 7, header_h, shadeColor(soft, selected ? 30 : 20),
                        shadeColor(soft, 10), shadeColor(soft, 8), shadeColor(soft, -10),
                        selected ? accent : shadeColor(soft, 34));
        ui.fill(box->x + 7, box->y + 1, std::max(0, box->w - 14), 1, core::rgba(255, 255, 255, selected ? 52 : 26));

        // 头部信息：节点名 / 参数值 / 颜色预览。
        const int title_size = zoom_ < 0.8f ? 10 : 11;
        const core::MaterialNodePropertyKind prop_kind = core::materialNodePropertyKind(node.type);
        const bool color_node = prop_kind == core::MaterialNodePropertyKind::Color;
        const bool float_node = prop_kind == core::MaterialNodePropertyKind::Float;
        const bool output_node = core::materialNodeIsOutput(node.type);
        std::string title = node.name;
        if (title.empty()) {
            if (float_node) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(node.value.x));
                title = buf;
            } else if (color_node) {
                title = "RGB";
            } else if (core::materialNodeIsTextureSample(node.type) ||
                       prop_kind == core::MaterialNodePropertyKind::TexturePath) {
                title = node.texture.empty() ? std::string(pick("贴图", "Texture")) : node.texture;
            } else if (!output_node) {
                title = "#" + std::to_string(node.id);
            }
        }
        const int title_max_w = std::max(10, box->w - (color_node ? 34 : 16));
        const bool inline_float_editing = inline_in_node && inline_edit_node_ == node.id;
        if (!title.empty() && !inline_float_editing) {
            ui.text(box->x + 8, box->y + std::max(6, static_cast<int>(8.0f * zoom_)), title.c_str(),
                    selected ? theme::palette().text_bright : theme::palette().text, title_size, true, title_max_w);
        }
        if (color_node) {
            const int sw = std::max(10, static_cast<int>(16.0f * zoom_));
            const int sh = std::max(8, static_cast<int>(11.0f * zoom_));
            const int sx = box->x + box->w - sw - 7;
            const int sy = box->y + std::max(5, static_cast<int>(7.0f * zoom_));
            ui.roundedRect(sx - 2, sy - 2, sw + 4, sh + 4, 3, core::rgba(8, 10, 14, 230));
            ui.roundedRect(sx - 1, sy - 1, sw + 2, sh + 2, 2, core::rgba(190, 200, 214, 190));
            const core::Rgba swatch = core::toRgba(core::Vec3(node.value.x, node.value.y, node.value.z));
            ui.roundedRect(sx, sy, sw, sh, 2, swatch);
            ui.fill(sx + 1, sy + 1, std::max(0, sw - 2), std::max(1, sh / 3), core::rgba(255, 255, 255, 46));
        }

        if (core::materialNodeIsTextureSample(node.type)) {
            const int margin_x = std::max(2, static_cast<int>(std::lround(8.0f * zoom_)));
            const int preview_top = box->y + static_cast<int>(std::lround(56.0f * zoom_));
            const int preview_bottom = box->y + box->h - std::max(2, static_cast<int>(std::lround(8.0f * zoom_)));
            const int avail_w = std::max(1, box->w - margin_x * 2);
            const int avail_h = std::max(1, preview_bottom - preview_top);
            const int side = std::min(avail_w, avail_h);
            if (side >= 8) {
                const int px = box->x + (box->w - side) / 2;
                const int py = preview_top + (avail_h - side) / 2;
                ui.fill(px - 1, py - 1, side + 2, side + 2, core::rgba(10, 12, 16, 220));
                ui.stroke(px - 1, py - 1, side + 2, side + 2, selected ? accent : core::rgba(96, 108, 126, 210));
                const NodeTexturePreview* preview = prepareNodeTexturePreview(node.texture);
                if (preview && !preview->bgra.empty()) {
                    ui.drawImage(preview->image_id, px, py, side, side, preview->bgra.data(), preview->width,
                                 preview->height, preview->version);
                } else {
                    ui.fill(px, py, side, side, core::rgba(22, 26, 34, 255));
                    if (side >= 28) {
                        const char* placeholder =
                            node.texture.empty() ? pick("无贴图", "No texture") : pick("无预览", "No preview");
                        const int tw = ui.textWidth(placeholder, 9);
                        ui.text(px + std::max(2, (side - tw) / 2), py + (side - 12) / 2, placeholder,
                                theme::palette().text_faint, 9, false);
                    }
                }
            }
        }

        const int pin_r = std::max(3, static_cast<int>(std::lround(4.0f * zoom_)));
        const int in_count = core::materialNodeInputCount(node.type);
        for (int i = 0; i < in_count; ++i) {
            int px = box->x, py = 0;
            if (pinPosition(node.id, i, false, &px, &py)) {
                const bool hovered = hover_pin && !hover_pin->output && hover_pin->node_id == node.id &&
                                     hover_pin->pin == i;
                ui.disk(px, py, pin_r + 2, core::rgba(8, 10, 14, 225));
                ui.disk(px, py, pin_r, hovered ? theme::palette().text_bright : theme::palette().accent_soft);
                std::string input_label = core::materialNodeInputLabel(node.type, i);
                if (core::materialNodeIsOutput(node.type)) {
                    if (input_label.empty()) input_label = core::materialOutputInputKey(i);
                }
                if (!input_label.empty()) {
                    ui.text(px + 10, py - 6, input_label.c_str(), theme::palette().text_dim, 10, false,
                            std::max(20, box->w - 20));
                }
            }
        }
        const int out_count = core::materialNodeOutputCount(node.type);
        for (int i = 0; i < out_count; ++i) {
            int px = 0, py = 0;
            if (pinPosition(node.id, i, true, &px, &py)) {
                const bool hovered = hover_pin && hover_pin->output && hover_pin->node_id == node.id &&
                                     hover_pin->pin == i;
                ui.disk(px, py, pin_r + 2, core::rgba(8, 10, 14, 225));
                ui.disk(px, py, pin_r, hovered ? theme::palette().text_bright : accent);
            }
        }
    }

    // 绘制中继点：深色外圈 + 彩色圆点，悬停/拖动时高亮。
    const int reroute_r = std::max(4, static_cast<int>(std::lround(5.0f * zoom_)));
    for (size_t li = 0; li < material_.graph.links.size(); ++li) {
        const core::MaterialLink& link = material_.graph.links[li];
        for (size_t pi = 0; pi < link.points.size(); ++pi) {
            const int px = screenX(link.points[pi].x);
            const int py = screenY(link.points[pi].y);
            if (px < canvas_x - reroute_r || px > canvas_x + canvas_w + reroute_r || py < canvas_y - reroute_r ||
                py > canvas_y + canvas_h + reroute_r) {
                continue;
            }
            const float dx = static_cast<float>(mouse.x - px);
            const float dy = static_cast<float>(mouse.y - py);
            const bool hovered = dx * dx + dy * dy <= 12.0f * 12.0f;
            const bool dragging =
                drag_reroute_link_ == static_cast<int>(li) && drag_reroute_point_ == static_cast<int>(pi);
            ui.disk(px, py, reroute_r + 2, core::rgba(8, 10, 14, 235));
            ui.disk(px, py, reroute_r, hovered || dragging ? theme::palette().text_bright : theme::palette().accent);
            if (reroute_r >= 4) {
                ui.disk(px, py, std::max(1, reroute_r - 3), theme::palette().accent_soft);
            }
        }
    }

    // 框选矩形。
    if (box_selecting_ && box_select_moved_) {
        const int bx0 = std::clamp(std::min(box_select_x0_, box_select_x1_), canvas_x, canvas_x + canvas_w);
        const int bx1 = std::clamp(std::max(box_select_x0_, box_select_x1_), canvas_x, canvas_x + canvas_w);
        const int by0 = std::clamp(std::min(box_select_y0_, box_select_y1_), canvas_y, canvas_y + canvas_h);
        const int by1 = std::clamp(std::max(box_select_y0_, box_select_y1_), canvas_y, canvas_y + canvas_h);
        if (bx1 > bx0 && by1 > by0) {
            ui.fill(bx0, by0, bx1 - bx0, by1 - by0, core::rgba(255, 190, 60, 34));
            ui.stroke(bx0, by0, bx1 - bx0, by1 - by0, core::rgba(255, 208, 120, 220));
        }
    }

    // 拖动节点时的对齐与等间距辅助线。
    if (drag_guide_v_ || drag_guide_h_ || !spacing_guides_.empty()) {
        const core::Rgba guide_line = core::rgba(255, 208, 120, 200);
        const core::Rgba guide_glow = core::rgba(255, 208, 120, 46);
        if (drag_guide_v_) {
            const int gx = screenX(drag_guide_x_);
            if (gx >= canvas_x && gx < canvas_x + canvas_w) {
                ui.fill(gx - 1, canvas_y, 3, canvas_h, guide_glow);
                ui.fill(gx, canvas_y, 1, canvas_h, guide_line);
            }
        }
        if (drag_guide_h_) {
            const int gy = screenY(drag_guide_y_);
            if (gy >= canvas_y && gy < canvas_y + canvas_h) {
                ui.fill(canvas_x, gy - 1, canvas_w, 3, guide_glow);
                ui.fill(canvas_x, gy, canvas_w, 1, guide_line);
            }
        }
        for (const SpacingGuideLine& guide : spacing_guides_) {
            const int sx1 = screenX(guide.x1);
            const int sy1 = screenY(guide.y1);
            const int sx2 = screenX(guide.x2);
            const int sy2 = screenY(guide.y2);
            char label[32];
            std::snprintf(label, sizeof(label), "%.0f", static_cast<double>(guide.gap));
            if (guide.horizontal) {
                const int left = std::min(sx1, sx2);
                const int right = std::max(sx1, sx2);
                if (right - left < 2) continue;
                ui.fill(left, sy1, right - left + 1, 1, guide_line);
                ui.fill(left, sy1 - 4, 1, 9, guide_line);
                ui.fill(right, sy1 - 4, 1, 9, guide_line);
                const int tw = ui.textWidth(label, 9, true);
                ui.text((left + right) / 2 - tw / 2, sy1 - 15, label, guide_line, 9, true);
            } else {
                const int top = std::min(sy1, sy2);
                const int bottom = std::max(sy1, sy2);
                if (bottom - top < 2) continue;
                ui.fill(sx1, top, 1, bottom - top + 1, guide_line);
                ui.fill(sx1 - 4, top, 9, 1, guide_line);
                ui.fill(sx1 - 4, bottom, 9, 1, guide_line);
                ui.text(sx1 + 6, (top + bottom) / 2 - 6, label, guide_line, 9, true);
            }
        }
    }

    // 双击节点后的内联编辑：常量数值节点在节点内数字处编辑，其余节点弹出内联面板。
    if (inline_edit_node_ >= 0 && canEditGraph() && inline_rect.w > 0) {
        if (core::MaterialNode* node = core::findMaterialNode(material_, inline_edit_node_)) {
            if (inline_in_node) {
                float value = node->value.x;
                if (ui.numberField(kIdInlineField, inline_rect.x, inline_rect.y, inline_rect.w, &value, 0.0f, 20.0f)) {
                    node->value = core::Vec4(value, value, value, 1.0f);
                    commitMaterial(false);
                }
                const core::MouseState& inline_mouse = ctx_.input.mouse;
                const bool inside_field = inline_mouse.x >= inline_rect.x &&
                                          inline_mouse.x < inline_rect.x + inline_rect.w &&
                                          inline_mouse.y >= inline_rect.y &&
                                          inline_mouse.y < inline_rect.y + inline_rect.h;
                const bool close_key = ctx_.input.key_pressed[0x0D] || ctx_.input.key_pressed[0x1B];
                if ((inline_mouse.left_pressed && !inline_mouse.double_click && !inside_field) || close_key) {
                    inline_edit_node_ = -1;
                    inline_color_node_ = -1;
                }
            } else {
                ui.roundedRect(inline_rect.x + 3, inline_rect.y + 4, inline_rect.w, inline_rect.h, 6,
                               core::rgba(0, 0, 0, 90));
                ui.roundedRect(inline_rect.x - 2, inline_rect.y - 2, inline_rect.w + 4, inline_rect.h + 4, 7,
                               core::rgba(210, 216, 224, 255));
                ui.roundedRect(inline_rect.x, inline_rect.y, inline_rect.w, inline_rect.h, 5,
                               theme::palette().panel_bg_soft);
                ui.blockRect(inline_rect.x, inline_rect.y, inline_rect.w, inline_rect.h);
                const int ix = inline_rect.x + 8;
                const int iy = inline_rect.y + 8;
                const int iw = inline_rect.w - 16;
                const core::MaterialNodePropertyKind inline_prop = core::materialNodePropertyKind(node->type);
                if (inline_prop == core::MaterialNodePropertyKind::Color) {
                float rgb[3] = {inline_color_.x, inline_color_.y, inline_color_.z};
                const int fw = (iw - 12) / 3;
                bool changed = false;
                for (int i = 0; i < 3; ++i) {
                    if (ui.numberField(kIdInlineField + i, ix + i * (fw + 6), iy, fw, &rgb[i], 0.0f, 1.0f)) {
                        changed = true;
                    }
                }
                if (changed) {
                    inline_color_ = core::Vec3(rgb[0], rgb[1], rgb[2]);
                    node->value = core::Vec4(rgb[0], rgb[1], rgb[2], 1.0f);
                    inline_color_node_ = node->id;
                    commitMaterial(false);
                }
                if (ui.colorPicker(kIdInlineColor, ix, iy + 24, 96, 20, &inline_color_)) {
                    node->value = core::Vec4(inline_color_.x, inline_color_.y, inline_color_.z, 1.0f);
                    inline_color_node_ = node->id;
                    commitMaterial(false);
                }
                ui.text(ix + 106, iy + 28, pick("点击颜色弹出调色板", "Click color for palette"),
                        theme::palette().text_faint, 10, false, iw - 106);
            } else if (inline_prop == core::MaterialNodePropertyKind::Float) {
                float value = node->value.x;
                if (ui.numberField(kIdInlineField, ix, iy, iw, &value, 0.0f, 20.0f)) {
                    if (node->type == "value_noise" || node->type == "worley_noise") {
                        node->value.x = value;
                    } else {
                        node->value = core::Vec4(value, value, value, 1.0f);
                    }
                    commitMaterial(false);
                }
            } else if (inline_prop == core::MaterialNodePropertyKind::Vector4) {
                const auto labels = vector4ParameterLabels(node->type);
                float values[4] = {node->value.x, node->value.y, node->value.z, node->value.w};
                bool changed = false;
                const int fw = (iw - 8) / 2;
                for (int i = 0; i < 4; ++i) {
                    float lo = -100.0f, hi = 100.0f;
                    vector4ParameterRange(node->type, i, &lo, &hi);
                    const int fx = ix + (i % 2) * (fw + 8);
                    const int fy = iy + (i / 2) * 34;
                    ui.text(fx, fy, labels[static_cast<size_t>(i)].c_str(), theme::palette().text_dim, 10);
                    if (ui.numberField(kIdInlineField + i, fx, fy + 12, fw, &values[i], lo, hi)) changed = true;
                }
                if (changed) {
                    node->value = core::Vec4(values[0], values[1], values[2], values[3]);
                    commitMaterial(false);
                }
            } else if (inline_prop == core::MaterialNodePropertyKind::ClampRange) {
                float lo = node->value.x;
                float hi = node->value.y;
                const int fw = (iw - 8) / 2;
                bool changed = false;
                if (ui.numberField(kIdInlineField, ix, iy, fw, &lo, -10.0f, 10.0f)) changed = true;
                if (ui.numberField(kIdInlineField + 1, ix + fw + 8, iy, fw, &hi, -10.0f, 10.0f)) changed = true;
                if (changed) {
                    node->value.x = lo;
                    node->value.y = hi;
                    commitMaterial(false);
                }
            } else if (inline_prop == core::MaterialNodePropertyKind::ChannelIndex) {
                float channel = node->channel;
                if (ui.numberField(kIdInlineField, ix, iy, iw, &channel, 0.0f, 3.0f)) {
                    node->channel = std::round(channel);
                    commitMaterial(false);
                }
            }
            }
        }
    }

    // 拖动未连接接口松手后弹出的“选择节点类型”菜单。
    if (link_menu_open_) {
        const std::vector<std::string> menu_types = compatibleNodeTypesForPin(link_from_output_);
        if (!menu_types.empty()) {
            const int menu_w = 180;
            const int item_h = 22;
            const int menu_h = static_cast<int>(menu_types.size()) * (item_h + 2) + 8;
            const int mx = std::clamp(link_menu_x_, canvas_x + 4,
                                      std::max(canvas_x + 4, canvas_x + canvas_w - menu_w - 4));
            const int my = std::clamp(link_menu_y_, canvas_y + 4,
                                      std::max(canvas_y + 4, canvas_y + canvas_h - menu_h - 4));
            ui.roundedRect(mx + 3, my + 4, menu_w, menu_h, 6, core::rgba(0, 0, 0, 100));
            ui.roundedRect(mx - 2, my - 2, menu_w + 4, menu_h + 4, 7, core::rgba(210, 216, 224, 255));
            ui.roundedRect(mx, my, menu_w, menu_h, 5, theme::palette().panel_bg_soft);
            ui.blockRect(mx, my, menu_w, menu_h);
            for (int i = 0; i < static_cast<int>(menu_types.size()); ++i) {
                const std::string& type = menu_types[static_cast<size_t>(i)];
                const std::string label = materialNodeTypeLabel(type);
                if (ui.button(kIdLinkMenuItem + i, mx + 6, my + 4 + i * (item_h + 2), menu_w - 12, item_h,
                              label.c_str(), false)) {
                    const int new_id = nextNodeId();
                    core::MaterialNode new_node = makeMaterialNode(type.c_str(), new_id, link_create_x_, link_create_y_);
                    material_.graph.nodes.push_back(new_node);
                    if (link_from_output_) {
                        if (core::materialNodeInputCount(type) > 0) {
                            core::MaterialLink link;
                            link.from_node = link_from_node_;
                            link.from_pin = link_from_pin_;
                            link.to_node = new_id;
                            link.to_pin = 0;
                            material_.graph.links.push_back(link);
                        }
                    } else if (core::materialNodeOutputCount(type) > 0) {
                        material_.graph.links.erase(
                            std::remove_if(material_.graph.links.begin(), material_.graph.links.end(),
                                           [&](const core::MaterialLink& link) {
                                               return link.to_node == link_from_node_ && link.to_pin == link_from_pin_;
                                           }),
                            material_.graph.links.end());
                        core::MaterialLink link;
                        link.from_node = new_id;
                        link.from_pin = 0;
                        link.to_node = link_from_node_;
                        link.to_pin = link_from_pin_;
                        material_.graph.links.push_back(link);
                    }
                    selectSingleNode(new_id);
                    linking_ = false;
                    link_press_active_ = false;
                    link_dragging_ = false;
                    link_menu_open_ = false;
                    clearInlineEdit();
                    commitMaterial(false);
                    break;
                }
            }
        }
    }
    // 节点图右键菜单：空白处弹出“添加”及其分类子菜单，节点上弹出删除/移除全部连接。
    if (context_menu_open_) {
        const core::MouseState& menu_mouse = ctx_.input.mouse;
        const int menu_w = 168;
        const int item_h = 26;
        const int pad = 6;
        const bool on_node = context_menu_node_ >= 0;
        const int item_count = on_node ? 2 : 1;
        const int menu_h = pad * 2 + item_count * item_h + (item_count - 1) * 2;
        const int mx = std::clamp(context_menu_x_, canvas_x + 4,
                                  std::max(canvas_x + 4, canvas_x + canvas_w - menu_w - 4));
        const int my = std::clamp(context_menu_y_, canvas_y + 4,
                                  std::max(canvas_y + 4, canvas_y + canvas_h - menu_h - 4));
        const WorkbenchRect menu_rect{mx, my, menu_w, menu_h};
        auto in_rect = [](const WorkbenchRect& rect, int px, int py) {
            return px >= rect.x && px < rect.x + rect.w && py >= rect.y && py < rect.y + rect.h;
        };

        const int sub_w = 210;
        const int sub_item_h = 22;
        const int sub_header_h = 18;
        const int sub_pad = 6;
        const int sub_search_h = 22;
        const int sub_search_gap = 6;
        std::vector<std::string> sub_labels;
        std::vector<std::string> sub_types;
        std::vector<bool> sub_headers;
        int sub_full_h = sub_pad * 2;
        int sub_h = sub_pad * 2;
        if (!on_node) {
            auto lowerAsciiText = [](const std::string& text) {
                std::string out;
                out.reserve(text.size());
                for (char c : text) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
                return out;
            };
            const std::string query = lowerAsciiText(context_search_);
            auto matches = [&](const std::string& text) {
                if (query.empty()) return true;
                return lowerAsciiText(text).find(query) != std::string::npos;
            };
            const std::vector<MaterialNodeCategory> categories = materialNodeCategories();
            sub_full_h = sub_pad * 2 + sub_search_h + sub_search_gap;
            for (const MaterialNodeCategory& category : categories) {
                sub_full_h += 2 + sub_header_h + static_cast<int>(category.types.size()) * sub_item_h;
            }
            sub_h = sub_pad * 2 + sub_search_h + sub_search_gap;
            for (const MaterialNodeCategory& category : categories) {
                const bool category_match = matches(category.label) || matches(category.label_zh) ||
                                            matches(category.label_en);
                std::vector<std::string> visible_types;
                for (const std::string& type : category.types) {
                    if (query.empty() || category_match || matches(materialNodeTypeLabelLocalized(type, true)) ||
                        matches(materialNodeTypeLabelLocalized(type, false)) || matches(type)) {
                        visible_types.push_back(type);
                    }
                }
                if (visible_types.empty()) continue;
                sub_labels.push_back(pick(category.label_zh.c_str(), category.label_en.c_str()));
                sub_types.push_back(std::string());
                sub_headers.push_back(true);
                sub_h += 2 + sub_header_h;
                for (const std::string& type : visible_types) {
                    sub_labels.push_back(materialNodeTypeLabel(type));
                    sub_types.push_back(type);
                    sub_headers.push_back(false);
                    sub_h += sub_item_h;
                }
            }
            if (sub_types.empty()) sub_h += 24;
        }
        int sub_x = mx + menu_w + 4;
        if (sub_x + sub_w > canvas_x + canvas_w - 4) sub_x = mx - sub_w - 4;
        sub_x = std::clamp(sub_x, canvas_x + 4, std::max(canvas_x + 4, canvas_x + canvas_w - sub_w - 4));
        const int sub_anchor_h = on_node ? sub_h : std::max(sub_h, sub_full_h);
        const int sub_y = std::clamp(my, canvas_y + 4,
                                     std::max(canvas_y + 4, canvas_y + canvas_h - sub_anchor_h - 4));
        const WorkbenchRect sub_rect{sub_x, sub_y, sub_w, sub_h};

        const bool add_hover = !on_node && in_rect(menu_rect, menu_mouse.x, menu_mouse.y) &&
                               menu_mouse.y < my + pad + item_h;
        if (!on_node) {
            if (add_hover) {
                context_submenu_open_ = true;
            } else if (context_submenu_open_ && !in_rect(menu_rect, menu_mouse.x, menu_mouse.y) &&
                       !in_rect(sub_rect, menu_mouse.x, menu_mouse.y)) {
                context_submenu_open_ = false;
                ctx_.ui.cancelEditing();
            }
        } else {
            context_submenu_open_ = false;
        }

        auto drawMenuPanel = [&](const WorkbenchRect& rect) {
            ui.roundedRect(rect.x + 3, rect.y + 5, rect.w, rect.h, 7, core::rgba(0, 0, 0, 105));
            ui.roundedRect(rect.x - 2, rect.y - 2, rect.w + 4, rect.h + 4, 8, core::rgba(196, 205, 218, 255));
            ui.roundedRect(rect.x, rect.y, rect.w, rect.h, 6, theme::palette().panel_bg_soft);
            ui.blockRect(rect.x, rect.y, rect.w, rect.h);
        };
        drawMenuPanel(menu_rect);

        bool close_menu = false;
        if (!on_node) {
            const int item_y = my + pad;
            if (ui.button(kIdContextAdd, mx + pad, item_y, menu_w - pad * 2, item_h, pick("添加", "Add"), false)) {
                context_submenu_open_ = true;
            }
            ui.text(mx + menu_w - 18, item_y + 4, ">", theme::palette().text_dim, 12, false);
            if (context_submenu_open_) {
                drawMenuPanel(sub_rect);
                const int search_x = sub_x + sub_pad;
                const int search_y = sub_y + sub_pad;
                const int search_w = sub_w - sub_pad * 2;
                ui.textField(kIdContextSearch, search_x, search_y, search_w, sub_search_h, &context_search_);
                if (context_search_.empty()) {
                    ui.text(search_x + 6, search_y + 2, pick("搜索节点...", "Search nodes..."),
                            theme::palette().text_faint, 11, false, std::max(10, search_w - 12));
                }
                int cursor_y = search_y + sub_search_h + sub_search_gap;
                if (sub_types.empty()) {
                    ui.text(sub_x + 10, cursor_y + 4, pick("无匹配节点", "No matching nodes"),
                            theme::palette().text_faint, 11, false, sub_w - 20);
                } else {
                    for (size_t i = 0; i < sub_labels.size(); ++i) {
                        if (sub_headers[i]) {
                            cursor_y += 2;
                            if (cursor_y + sub_header_h <= canvas_y + canvas_h - 2) {
                                ui.text(sub_x + 10, cursor_y + 2, sub_labels[i].c_str(), theme::palette().accent, 10,
                                        true, sub_w - 20);
                            }
                            cursor_y += sub_header_h;
                        } else {
                            if (cursor_y + sub_item_h <= canvas_y + canvas_h - 2) {
                                if (ui.button(kIdContextNodeItem + static_cast<int>(i), sub_x + 4, cursor_y, sub_w - 8,
                                              sub_item_h, sub_labels[i].c_str(), false)) {
                                    addNodeOfType(sub_types[i].c_str(), context_create_x_, context_create_y_);
                                    close_menu = true;
                                }
                            }
                            cursor_y += sub_item_h;
                        }
                    }
                }
            }
            if (menu_mouse.left_pressed && !in_rect(menu_rect, menu_mouse.x, menu_mouse.y) &&
                !(context_submenu_open_ && in_rect(sub_rect, menu_mouse.x, menu_mouse.y))) {
                close_menu = true;
            }
        } else {
            const int item0_y = my + pad;
            const int item1_y = item0_y + item_h + 2;
            if (ui.button(kIdContextDelete, mx + pad, item0_y, menu_w - pad * 2, item_h,
                          pick("删除节点", "Delete Node"), false)) {
                deleteNode(context_menu_node_);
                close_menu = true;
            }
            if (ui.button(kIdContextRemoveLinks, mx + pad, item1_y, menu_w - pad * 2, item_h,
                          pick("移除节点所有连接", "Remove All Links"), false)) {
                removeNodeLinks(context_menu_node_);
                close_menu = true;
            }
            if (menu_mouse.left_pressed && !in_rect(menu_rect, menu_mouse.x, menu_mouse.y)) close_menu = true;
        }
        if (close_menu) {
            context_menu_open_ = false;
            context_submenu_open_ = false;
            context_menu_node_ = -1;
            context_search_.clear();
            ctx_.ui.cancelEditing();
        }
    }
    ui.stroke(canvas_x, canvas_y, canvas_w, canvas_h, theme::palette().panel_border);
}

void MaterialEditorWorkbench::handleNodeGraphInput(core::Ui& ui) {
    const WorkbenchRect& r = graph_rect_;
    const int toolbar_h = 34;
    const int canvas_x = r.x + 1;
    const int canvas_y = r.y + toolbar_h;
    const int canvas_w = r.w - 2;
    const int canvas_h = r.h - toolbar_h - 1;
    if (canvas_w <= 10 || canvas_h <= 10) return;

    const core::MouseState& mouse = ctx_.input.mouse;
    const bool input_phase = !ctx_.input.ui_draw_phase;
    const bool over_canvas = mouse.x >= canvas_x && mouse.y >= canvas_y && mouse.x < canvas_x + canvas_w &&
                             mouse.y < canvas_y + canvas_h && !ctx_.ui.popupOpen();
    // 右键：按住拖动画布平移，按下后未移动便松手则弹出节点图右键菜单。
    if (input_phase && mouse.right_pressed) {
        if (context_menu_open_) {
            context_menu_open_ = false;
            context_submenu_open_ = false;
            context_menu_node_ = -1;
            context_search_.clear();
            ctx_.ui.cancelEditing();
        }
        right_pan_candidate_ = over_canvas;
        right_pan_dragging_ = false;
        right_menu_pending_ = false;
        right_press_x_ = mouse.x;
        right_press_y_ = mouse.y;
    }
    if (input_phase && right_pan_candidate_ && mouse.right) {
        if (!right_pan_dragging_ &&
            (std::abs(mouse.x - right_press_x_) > 4 || std::abs(mouse.y - right_press_y_) > 4)) {
            right_pan_dragging_ = true;
        }
        if (right_pan_dragging_ && over_canvas) {
            pan_x_ += static_cast<float>(mouse.delta_x);
            pan_y_ += static_cast<float>(mouse.delta_y);
        }
    }
    if (input_phase && right_pan_candidate_ && !mouse.right) {
        if (!right_pan_dragging_ && over_canvas && canEditGraph()) right_menu_pending_ = true;
        right_pan_candidate_ = false;
        right_pan_dragging_ = false;
    }
    auto screenX = [&](float gx) { return canvas_x + 8 + static_cast<int>(pan_x_ + gx * zoom_); };
    auto screenY = [&](float gy) { return canvas_y + 8 + static_cast<int>(pan_y_ + gy * zoom_); };
    auto graphX = [&](int sx) { return (static_cast<float>(sx) - canvas_x - 8 - pan_x_) / zoom_; };
    auto graphY = [&](int sy) { return (static_cast<float>(sy) - canvas_y - 8 - pan_y_) / zoom_; };

    NodeGraphLayout layout;
    collectNodeGraphLayout(&layout);
    std::vector<PinHit>& pins = layout.pins;
    std::vector<NodeBox>& boxes = layout.boxes;
    std::vector<RerouteHit>& reroutes = layout.reroutes;

    if (right_menu_pending_) {
        right_menu_pending_ = false;
        context_menu_open_ = true;
        context_submenu_open_ = false;
        context_search_.clear();
        context_menu_x_ = right_press_x_;
        context_menu_y_ = right_press_y_;
        context_menu_node_ = -1;
        const int tag_extra = std::max(14, static_cast<int>(18.0f * zoom_));
        for (const NodeBox& box : boxes) {
            if (right_press_x_ >= box.x && right_press_x_ < box.x + box.w && right_press_y_ >= box.y - tag_extra &&
                right_press_y_ < box.y + box.h) {
                context_menu_node_ = box.id;
                break;
            }
        }
        context_create_x_ = graphX(right_press_x_) - 20.0f;
        context_create_y_ = graphY(right_press_y_) - 16.0f;
        drag_node_ = -1;
        box_selecting_ = false;
        box_select_base_.clear();
        linking_ = false;
        link_press_active_ = false;
        link_dragging_ = false;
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

    auto linkAnchors = [&](size_t link_index, std::vector<core::Vec2>* out) -> bool {
        if (link_index >= material_.graph.links.size()) return false;
        const core::MaterialLink& link = material_.graph.links[link_index];
        int ax = 0, ay = 0, bx = 0, by = 0;
        if (!pinPosition(link.from_node, link.from_pin, true, &ax, &ay)) return false;
        if (!pinPosition(link.to_node, link.to_pin, false, &bx, &by)) return false;
        out->clear();
        out->push_back(core::Vec2{static_cast<float>(ax), static_cast<float>(ay)});
        for (const core::Vec2& point : link.points) {
            out->push_back(core::Vec2{static_cast<float>(screenX(point.x)), static_cast<float>(screenY(point.y))});
        }
        out->push_back(core::Vec2{static_cast<float>(bx), static_cast<float>(by)});
        return true;
    };

    auto connectPins = [&](int from_node, int from_pin, int to_node, int to_pin) {
        material_.graph.links.erase(
            std::remove_if(material_.graph.links.begin(), material_.graph.links.end(),
                           [&](const core::MaterialLink& link) {
                               return link.to_node == to_node && link.to_pin == to_pin;
                           }),
            material_.graph.links.end());
        core::MaterialLink link;
        link.from_node = from_node;
        link.from_pin = from_pin;
        link.to_node = to_node;
        link.to_pin = to_pin;
        material_.graph.links.push_back(link);
        commitMaterial(false);
    };
    auto inputConnected = [&](int node_id, int pin) {
        for (const core::MaterialLink& link : material_.graph.links) {
            if (link.to_node == node_id && link.to_pin == pin) return true;
        }
        return false;
    };
    auto inlineEditorSize = [&](const std::string& type, int* out_w, int* out_h) -> bool {
        const core::MaterialNodePropertyKind prop = core::materialNodePropertyKind(type);
        if (prop == core::MaterialNodePropertyKind::Color) {
            *out_w = 224;
            *out_h = 58;
            return true;
        }
        if (prop == core::MaterialNodePropertyKind::Float && type != "const_float") {
            *out_w = 180;
            *out_h = 34;
            return true;
        }
        if (prop == core::MaterialNodePropertyKind::ChannelIndex) {
            *out_w = 180;
            *out_h = 34;
            return true;
        }
        if (prop == core::MaterialNodePropertyKind::ClampRange) {
            *out_w = 190;
            *out_h = 34;
            return true;
        }
        if (prop == core::MaterialNodePropertyKind::Vector4) {
            *out_w = 300;
            *out_h = 76;
            return true;
        }
        return false;
    };
    auto inNodeFloatRect = [&](int node_id, WorkbenchRect* out) -> bool {
        for (const NodeBox& box : boxes) {
            if (box.id != node_id) continue;
            const int inset = std::max(3, static_cast<int>(5.0f * zoom_));
            out->x = box.x + inset;
            out->y = box.y + inset;
            out->w = std::max(40, box.w - inset * 2);
            out->h = 18;
            return true;
        }
        return false;
    };
    bool inline_in_node = false;
    WorkbenchRect inline_rect{0, 0, 0, 0};
    if (inline_edit_node_ >= 0 && canEditGraph()) {
        const core::MaterialNode* inline_node = core::findMaterialNode(material_, inline_edit_node_);
        int iw = 0, ih = 0;
        const core::MaterialNodePropertyKind inline_kind =
            inline_node ? core::materialNodePropertyKind(inline_node->type) : core::MaterialNodePropertyKind::None;
        if (inline_node && inline_kind == core::MaterialNodePropertyKind::Float &&
            inline_node->type == "const_float") {
            // 常量数值节点：直接在节点头部数字位置编辑，不弹独立面板。
            if (inNodeFloatRect(inline_edit_node_, &inline_rect)) {
                inline_in_node = true;
            } else {
                inline_edit_node_ = -1;
            }
        } else if (inline_node && inlineEditorSize(inline_node->type, &iw, &ih)) {
            for (const NodeBox& box : boxes) {
                if (box.id != inline_edit_node_) continue;
                int ix = box.x;
                int iy = box.y + box.h + 8;
                ix = std::clamp(ix, canvas_x + 4, std::max(canvas_x + 4, canvas_x + canvas_w - iw - 4));
                iy = std::clamp(iy, canvas_y + 4, std::max(canvas_y + 4, canvas_y + canvas_h - ih - 4));
                inline_rect = WorkbenchRect{ix, iy, iw, ih};
                break;
            }
            if (inline_rect.w == 0) inline_edit_node_ = -1;
        } else {
            inline_edit_node_ = -1;
        }
    }
    auto clearInlineEdit = [&]() {
        if (inline_in_node) return;  // 节点内数值编辑在绘制阶段提交并收起，避免丢失未提交输入
        inline_edit_node_ = -1;
        inline_color_node_ = -1;
    };
    const bool over_inline_editor = inline_rect.w > 0 && mouse.x >= inline_rect.x &&
                                    mouse.x < inline_rect.x + inline_rect.w && mouse.y >= inline_rect.y &&
                                    mouse.y < inline_rect.y + inline_rect.h;
    struct SpacingNodeBox {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };
    spacing_guides_.clear();

    std::vector<std::string> link_menu_types;
    WorkbenchRect link_menu_rect{0, 0, 0, 0};
    if (link_menu_open_) {
        link_menu_types = compatibleNodeTypesForPin(link_from_output_);
        if (!link_menu_types.empty()) {
            const int menu_w = 180;
            const int item_h = 22;
            const int menu_h = static_cast<int>(link_menu_types.size()) * (item_h + 2) + 8;
            const int mx = std::clamp(link_menu_x_, canvas_x + 4,
                                      std::max(canvas_x + 4, canvas_x + canvas_w - menu_w - 4));
            const int my = std::clamp(link_menu_y_, canvas_y + 4,
                                      std::max(canvas_y + 4, canvas_y + canvas_h - menu_h - 4));
            link_menu_rect = WorkbenchRect{mx, my, menu_w, menu_h};
        } else {
            link_menu_open_ = false;
            linking_ = false;
        }
    }
    const bool hover_active = over_canvas && !read_only_;
    const bool active_input = input_phase && hover_active;
    const int type_tag_extra = std::max(14, static_cast<int>(18.0f * zoom_));
    PinHit* hover_pin = nullptr;
    RerouteHit* hover_reroute = nullptr;
    NodeBox* hover_box = nullptr;
    if (hover_active) {
        for (PinHit& hit : pins) {
            const int dx = mouse.x - hit.x;
            const int dy = mouse.y - hit.y;
            if (dx * dx + dy * dy <= 100) {
                hover_pin = &hit;
                break;
            }
        }
        if (!hover_pin) {
            for (RerouteHit& hit : reroutes) {
                const int dx = mouse.x - hit.x;
                const int dy = mouse.y - hit.y;
                if (dx * dx + dy * dy <= 12 * 12) {
                    hover_reroute = &hit;
                    break;
                }
            }
        }
        if (!hover_pin && !hover_reroute) {
            for (NodeBox& box : boxes) {
                if (mouse.x >= box.x && mouse.x < box.x + box.w && mouse.y >= box.y - type_tag_extra &&
                    mouse.y < box.y + box.h) {
                    hover_box = &box;
                    break;
                }
            }
        }
    }
    if (hover_active && (hover_pin || hover_reroute)) ui.setCursorHand(true);
    if (input_phase && linking_ && link_press_active_ && mouse.left) {
        const float dx = static_cast<float>(mouse.x) - link_press_x_;
        const float dy = static_cast<float>(mouse.y) - link_press_y_;
        if (dx * dx + dy * dy > 36.0f) link_dragging_ = true;
    }
    // 拖动接口松手：落在相反类型接口上直接连线；落在空白处弹出可选节点类型菜单。
    if (input_phase && link_press_active_ && !link_menu_open_ && (mouse.left_released || !mouse.left)) {
        const bool was_dragging = link_dragging_;
        link_press_active_ = false;
        link_dragging_ = false;
        if (was_dragging) {
            if (over_canvas && hover_pin && hover_pin->output != link_from_output_) {
                if (link_from_output_) {
                    connectPins(link_from_node_, link_from_pin_, hover_pin->node_id, hover_pin->pin);
                } else {
                    connectPins(hover_pin->node_id, hover_pin->pin, link_from_node_, link_from_pin_);
                }
                linking_ = false;
            } else if (over_canvas && !over_inline_editor) {
                link_menu_open_ = true;
                link_menu_x_ = mouse.x;
                link_menu_y_ = mouse.y;
                link_create_x_ = graphX(mouse.x) - 20.0f;
                link_create_y_ = graphY(mouse.y) - 16.0f;
            } else {
                linking_ = false;
            }
        } else if (!link_from_output_) {
            linking_ = false;
        }
    }

    std::vector<core::Vec2> anchors;
    if (active_input) {
        if (context_menu_open_) {
            // 右键菜单打开时屏蔽画布拖动/连线交互，菜单项在下方绘制阶段响应。
            drag_node_ = -1;
            drag_reroute_link_ = -1;
            drag_reroute_point_ = -1;
            linking_ = false;
            link_press_active_ = false;
            link_dragging_ = false;
        } else if (link_menu_open_) {
            const bool inside_menu = link_menu_rect.w > 0 && mouse.x >= link_menu_rect.x &&
                                     mouse.x < link_menu_rect.x + link_menu_rect.w && mouse.y >= link_menu_rect.y &&
                                     mouse.y < link_menu_rect.y + link_menu_rect.h;
            if ((mouse.left_pressed && !inside_menu) || mouse.right_pressed) {
                link_menu_open_ = false;
                linking_ = false;
                link_press_active_ = false;
                link_dragging_ = false;
            }
        } else if (over_inline_editor) {
            // 内联编辑器区域内的点击交给其控件处理。
            if (mouse.left_pressed) {
                link_press_active_ = false;
                link_dragging_ = false;
            }
        } else {
            auto eraseReroute = [&](int link_index, int point_index) {
                if (link_index < 0 || link_index >= static_cast<int>(material_.graph.links.size())) return;
                auto& points = material_.graph.links[static_cast<size_t>(link_index)].points;
                if (point_index < 0 || point_index >= static_cast<int>(points.size())) return;
                points.erase(points.begin() + point_index);
                commitMaterial(false);
            };
            if (mouse.double_click && hover_box) {
                // 双击节点：常量数值节点直接在节点内数字处编辑，其余节点打开内联面板。
                selectSingleNode(hover_box->id);
                box_selecting_ = false;
                if (canEditGraph()) {
                    inline_edit_node_ = hover_box->id;
                    inline_color_node_ = hover_box->id;
                    inline_in_node = false;
                    if (const core::MaterialNode* node = core::findMaterialNode(material_, hover_box->id)) {
                        inline_color_ = core::Vec3(node->value.x, node->value.y, node->value.z);
                        if (node->type == "const_float") {
                            inline_in_node = inNodeFloatRect(hover_box->id, &inline_rect);
                        }
                    }
                }
                drag_node_ = -1;
                drag_reroute_link_ = -1;
                drag_reroute_point_ = -1;
                linking_ = false;
                link_press_active_ = false;
                link_dragging_ = false;
            } else if (hover_reroute && mouse.middle && canEditGraph()) {
                eraseReroute(hover_reroute->link_index, hover_reroute->point_index);
                hover_reroute = nullptr;
            } else if (mouse.double_click && hover_reroute && canEditGraph()) {
                eraseReroute(hover_reroute->link_index, hover_reroute->point_index);
                hover_reroute = nullptr;
            } else if (mouse.left_pressed && hover_pin && canEditGraph()) {
                clearInlineEdit();
                if (hover_pin->output) {
                    linking_ = true;
                    link_from_output_ = true;
                    link_from_node_ = hover_pin->node_id;
                    link_from_pin_ = hover_pin->pin;
                    link_press_active_ = true;
                    link_dragging_ = false;
                    link_press_x_ = static_cast<float>(mouse.x);
                    link_press_y_ = static_cast<float>(mouse.y);
                    link_menu_open_ = false;
                    drag_node_ = -1;
                    drag_reroute_link_ = -1;
                    drag_reroute_point_ = -1;
                } else if (linking_ && link_from_output_) {
                    connectPins(link_from_node_, link_from_pin_, hover_pin->node_id, hover_pin->pin);
                    linking_ = false;
                    link_press_active_ = false;
                    link_dragging_ = false;
                } else if (!inputConnected(hover_pin->node_id, hover_pin->pin)) {
                    linking_ = true;
                    link_from_output_ = false;
                    link_from_node_ = hover_pin->node_id;
                    link_from_pin_ = hover_pin->pin;
                    link_press_active_ = true;
                    link_dragging_ = false;
                    link_press_x_ = static_cast<float>(mouse.x);
                    link_press_y_ = static_cast<float>(mouse.y);
                    link_menu_open_ = false;
                    drag_node_ = -1;
                    drag_reroute_link_ = -1;
                    drag_reroute_point_ = -1;
                }
            } else if (mouse.left_pressed && hover_reroute && canEditGraph()) {
                clearNodeSelection();
                drag_node_ = -1;
                drag_reroute_link_ = hover_reroute->link_index;
                drag_reroute_point_ = hover_reroute->point_index;
                drag_reroute_last_x_ = static_cast<float>(mouse.x);
                drag_reroute_last_y_ = static_cast<float>(mouse.y);
                linking_ = false;
                link_press_active_ = false;
                link_dragging_ = false;
                clearInlineEdit();
            } else if (mouse.left_pressed && hover_box) {
                const bool additive = ctx_.input.ctrl || ctx_.input.shift;
                if (additive) {
                    if (!isNodeSelected(hover_box->id)) selected_nodes_.push_back(hover_box->id);
                    selected_node_ = hover_box->id;
                } else if (!isNodeSelected(hover_box->id)) {
                    selectSingleNode(hover_box->id);
                } else {
                    // 保持当前多选组，便于直接拖动任一已选节点整体移动。
                    selected_node_ = hover_box->id;
                }
                if (!isNodeSelected(hover_box->id)) selectSingleNode(hover_box->id);
                drag_node_ = canEditGraph() ? hover_box->id : -1;
                drag_group_ = selected_nodes_.size() > 1;
                box_selecting_ = false;
                drag_node_moved_ = false;
                drag_last_x_ = static_cast<float>(mouse.x);
                drag_last_y_ = static_cast<float>(mouse.y);
                drag_reroute_link_ = -1;
                drag_reroute_point_ = -1;
                linking_ = false;
                link_press_active_ = false;
                link_dragging_ = false;
                if (inline_edit_node_ != hover_box->id) clearInlineEdit();
            } else if (mouse.double_click && !hover_pin && !hover_reroute && !hover_box) {
                // 双击连线：找到最近的曲线段并在点击位置插入中继点。
                int best_link = -1;
                int best_segment = 0;
                float best_t = 0.5f;
                float best_dist2 = 12.0f * 12.0f;
                for (size_t li = 0; li < material_.graph.links.size(); ++li) {
                    if (!linkAnchors(li, &anchors) || anchors.size() < 2) continue;
                    for (size_t si = 0; si + 1 < anchors.size(); ++si) {
                        const core::Vec2 a = anchors[si];
                        const core::Vec2 b = anchors[si + 1];
                        const float handle = bezierHandle(a.x, a.y, b.x, b.y, zoom_);
                        const int steps = 24;
                        for (int k = 0; k <= steps; ++k) {
                            const float t = static_cast<float>(k) / static_cast<float>(steps);
                            const core::Vec2 p = bezierPoint(a.x, a.y, b.x, b.y, handle, t);
                            const float dx = static_cast<float>(mouse.x) - p.x;
                            const float dy = static_cast<float>(mouse.y) - p.y;
                            const float dist2 = dx * dx + dy * dy;
                            if (dist2 < best_dist2) {
                                best_dist2 = dist2;
                                best_link = static_cast<int>(li);
                                best_segment = static_cast<int>(si);
                                best_t = t;
                            }
                        }
                    }
                }
                if (best_link >= 0 && canEditGraph()) {
                    core::MaterialLink& link = material_.graph.links[static_cast<size_t>(best_link)];
                    const int insert_index = std::clamp(best_segment + (best_t > 0.5f ? 1 : 0), 0,
                                                        static_cast<int>(link.points.size()));
                    link.points.insert(link.points.begin() + insert_index,
                                       core::Vec2{graphX(mouse.x), graphY(mouse.y)});
                    clearNodeSelection();
                    linking_ = false;
                    commitMaterial(false);
                } else {
                    clearNodeSelection();
                    linking_ = false;
                }
                clearInlineEdit();
            } else if (mouse.left_pressed) {
                // 左键拖动画布空白区域开始框选节点；按住 Ctrl/Shift 可追加框选。
                linking_ = false;
                link_press_active_ = false;
                link_dragging_ = false;
                clearInlineEdit();
                if (!(ctx_.input.ctrl || ctx_.input.shift)) clearNodeSelection();
                box_selecting_ = true;
                box_select_moved_ = false;
                box_select_x0_ = box_select_x1_ = mouse.x;
                box_select_y0_ = box_select_y1_ = mouse.y;
                box_select_base_ = selected_nodes_;
            }
            if (box_selecting_) {
                if (!mouse.left) {
                    box_selecting_ = false;
                    box_select_base_.clear();
                } else {
                    box_select_x1_ = mouse.x;
                    box_select_y1_ = mouse.y;
                    if (std::abs(box_select_x1_ - box_select_x0_) > 3 ||
                        std::abs(box_select_y1_ - box_select_y0_) > 3) {
                        box_select_moved_ = true;
                    }
                    if (box_select_moved_) {
                        const int sel_left = std::clamp(std::min(box_select_x0_, box_select_x1_), canvas_x, canvas_x + canvas_w);
                        const int sel_right = std::clamp(std::max(box_select_x0_, box_select_x1_), canvas_x, canvas_x + canvas_w);
                        const int sel_top = std::clamp(std::min(box_select_y0_, box_select_y1_), canvas_y, canvas_y + canvas_h);
                        const int sel_bottom = std::clamp(std::max(box_select_y0_, box_select_y1_), canvas_y, canvas_y + canvas_h);
                        selected_nodes_ = box_select_base_;
                        selected_node_ = selected_nodes_.empty() ? -1 : selected_nodes_.back();
                        for (const NodeBox& box : boxes) {
                            if (box.x < sel_right && box.x + box.w > sel_left && box.y < sel_bottom &&
                                box.y + box.h > sel_top) {
                                if (!isNodeSelected(box.id)) selected_nodes_.push_back(box.id);
                                selected_node_ = box.id;
                            }
                        }
                    }
                }
            }
            if (!mouse.left) {
                if (drag_reroute_link_ >= 0 && drag_reroute_point_ >= 0 && dirty_) commitMaterial(false);
                drag_reroute_link_ = -1;
                drag_reroute_point_ = -1;
            } else if (drag_reroute_link_ >= 0 && drag_reroute_point_ >= 0 &&
                       drag_reroute_link_ < static_cast<int>(material_.graph.links.size())) {
                core::MaterialLink& link = material_.graph.links[static_cast<size_t>(drag_reroute_link_)];
                if (drag_reroute_point_ < static_cast<int>(link.points.size())) {
                    core::Vec2& point = link.points[static_cast<size_t>(drag_reroute_point_)];
                    const float dx = (static_cast<float>(mouse.x) - drag_reroute_last_x_) / zoom_;
                    const float dy = (static_cast<float>(mouse.y) - drag_reroute_last_y_) / zoom_;
                    if (dx != 0.0f || dy != 0.0f) {
                        point.x += dx;
                        point.y += dy;
                        drag_reroute_last_x_ = static_cast<float>(mouse.x);
                        drag_reroute_last_y_ = static_cast<float>(mouse.y);
                        dirty_ = true;
                    }
                }
            }
            if (drag_node_ >= 0 && mouse.left) {
                if (core::MaterialNode* node = core::findMaterialNode(material_, drag_node_)) {
                    auto moveSelectedNodes = [&](float mx, float my) {
                        if (selected_nodes_.empty()) {
                            node->x += mx;
                            node->y += my;
                            return;
                        }
                        for (int id : selected_nodes_) {
                            if (core::MaterialNode* selected = core::findMaterialNode(material_, id)) {
                                selected->x += mx;
                                selected->y += my;
                            }
                        }
                        if (!isNodeSelected(drag_node_)) {
                            // 容错：拖动节点必须始终属于选择集合。
                            node->x += mx;
                            node->y += my;
                        }
                    };
                    const float dx = (static_cast<float>(mouse.x) - drag_last_x_) / zoom_;
                    const float dy = (static_cast<float>(mouse.y) - drag_last_y_) / zoom_;
                    if (dx != 0.0f || dy != 0.0f) {
                        moveSelectedNodes(dx, dy);
                        drag_last_x_ = static_cast<float>(mouse.x);
                        drag_last_y_ = static_cast<float>(mouse.y);
                        drag_node_moved_ = true;
                        dirty_ = true;
                    }
                    // 与其他节点做左/中/右、上/中/下对齐检测并吸附，同时记录辅助线位置。
                    drag_guide_v_ = false;
                    drag_guide_h_ = false;
                    if (drag_node_moved_) {
                        const float own_w = static_cast<float>(nodeWidth());
                        const float own_h = static_cast<float>(nodeHeight(*node));
                        const float snap_dist = 4.0f / zoom_;
                        const float hint_dist = 12.0f / zoom_;
                        // 仅与屏幕距离较近的节点做对齐匹配，避免远距离节点产生跨图辅助线。
                        const float near_range = 200.0f / std::clamp(zoom_, 0.25f, 2.0f);
                        auto axisGap = [](float a_start, float a_len, float b_start, float b_len) {
                            return std::max(0.0f, std::max(a_start, b_start) - std::min(a_start + a_len, b_start + b_len));
                        };
                        auto isNearbyNode = [&](const core::MaterialNode& other, float other_h) {
                            return axisGap(node->x, own_w, other.x, own_w) <= near_range &&
                                   axisGap(node->y, own_h, other.y, other_h) <= near_range;
                        };
                        float best_x_dist = hint_dist + 0.001f;
                        float best_x_shift = 0.0f;
                        float best_x_guide = 0.0f;
                        float best_y_dist = hint_dist + 0.001f;
                        float best_y_shift = 0.0f;
                        float best_y_guide = 0.0f;
                        const float own_xs[3] = {node->x, node->x + own_w * 0.5f, node->x + own_w};
                        const float own_ys[3] = {node->y, node->y + own_h * 0.5f, node->y + own_h};
                        for (const core::MaterialNode& other : material_.graph.nodes) {
                            if (other.id == node->id || isNodeSelected(other.id)) continue;
                            const float other_w = static_cast<float>(nodeWidth());
                            const float other_h = static_cast<float>(nodeHeight(other));
                            if (!isNearbyNode(other, other_h)) continue;
                            const float other_xs[3] = {other.x, other.x + other_w * 0.5f, other.x + other_w};
                            const float other_ys[3] = {other.y, other.y + other_h * 0.5f, other.y + other_h};
                            for (int a = 0; a < 3; ++a) {
                                for (int b = 0; b < 3; ++b) {
                                    const float shift_x = other_xs[b] - own_xs[a];
                                    const float dist_x = std::fabs(shift_x);
                                    if (dist_x < best_x_dist) {
                                        best_x_dist = dist_x;
                                        best_x_shift = shift_x;
                                        best_x_guide = other_xs[b];
                                    }
                                    const float shift_y = other_ys[b] - own_ys[a];
                                    const float dist_y = std::fabs(shift_y);
                                    if (dist_y < best_y_dist) {
                                        best_y_dist = dist_y;
                                        best_y_shift = shift_y;
                                        best_y_guide = other_ys[b];
                                    }
                                }
                            }
                        }
                        const bool x_edge_snapped = best_x_dist <= snap_dist;
                        const bool y_edge_snapped = best_y_dist <= snap_dist;
                        if (best_x_dist <= hint_dist) {
                            if (x_edge_snapped) moveSelectedNodes(best_x_shift, 0.0f);
                            drag_guide_v_ = true;
                            drag_guide_x_ = best_x_guide;
                        }
                        if (best_y_dist <= hint_dist) {
                            if (y_edge_snapped) moveSelectedNodes(0.0f, best_y_shift);
                            drag_guide_h_ = true;
                            drag_guide_y_ = best_y_guide;
                        }
                        auto spacingOverlap = [](float a_start, float a_len, float b_start, float b_len) {
                            return std::min(a_start + a_len, b_start + b_len) - std::max(a_start, b_start);
                        };
                        auto spacingCenter = [](float a_start, float a_len, float b_start, float b_len) {
                            const float overlap_start = std::max(a_start, b_start);
                            const float overlap_end = std::min(a_start + a_len, b_start + b_len);
                            if (overlap_end > overlap_start) return (overlap_start + overlap_end) * 0.5f;
                            return (a_start + a_len * 0.5f + b_start + b_len * 0.5f) * 0.5f;
                        };
                        // 横向等间距：同一行相邻节点之间的间隔匹配或居中。
                        if (!x_edge_snapped) {
                            std::vector<SpacingNodeBox> row;
                            for (const core::MaterialNode& other : material_.graph.nodes) {
                                if (other.id == node->id || isNodeSelected(other.id)) continue;
                                const float oh = static_cast<float>(nodeHeight(other));
                                if (!isNearbyNode(other, oh)) continue;
                                if (spacingOverlap(node->y, own_h, other.y, oh) <= 1.0f) continue;
                                row.push_back(SpacingNodeBox{other.x, other.y, own_w, oh});
                            }
                            std::sort(row.begin(), row.end(),
                                      [](const SpacingNodeBox& a, const SpacingNodeBox& b) { return a.x < b.x; });
                            auto overlapsRow = [&](float left) {
                                for (const SpacingNodeBox& item : row) {
                                    if (left < item.x + item.w - 0.5f && left + own_w > item.x + 0.5f) return true;
                                }
                                return false;
                            };
                            float best_shift = 0.0f;
                            float best_abs = snap_dist + 0.0001f;
                            std::vector<SpacingGuideLine> best_guides;
                            auto consider = [&](float shift, const std::vector<SpacingGuideLine>& guides) {
                                const float dist = std::fabs(shift);
                                if (dist < best_abs) {
                                    best_abs = dist;
                                    best_shift = shift;
                                    best_guides = guides;
                                }
                            };
                            for (size_t i = 0; i + 1 < row.size(); ++i) {
                                const SpacingNodeBox& a = row[i];
                                const SpacingNodeBox& b = row[i + 1];
                                if (spacingOverlap(a.y, a.h, b.y, b.h) <= 1.0f) continue;
                                const float gap = b.x - (a.x + a.w);
                                if (gap <= 0.5f) continue;
                                const float existing_y = spacingCenter(a.y, a.h, b.y, b.h);
                                const SpacingGuideLine existing{true, a.x + a.w, existing_y, b.x, existing_y, gap};
                                const float right_left = b.x + b.w + gap;
                                if (!overlapsRow(right_left)) {
                                    const float gy = spacingCenter(b.y, b.h, node->y, own_h);
                                    consider(right_left - node->x,
                                             {existing, SpacingGuideLine{true, b.x + b.w, gy, right_left, gy, gap}});
                                }
                                const float left_left = a.x - gap - own_w;
                                if (!overlapsRow(left_left)) {
                                    const float gy = spacingCenter(node->y, own_h, a.y, a.h);
                                    consider(left_left - node->x,
                                             {existing, SpacingGuideLine{true, left_left + own_w, gy, a.x, gy, gap}});
                                }
                                if (b.x - (a.x + a.w) >= own_w + 0.5f) {
                                    const float center_left = (a.x + a.w + b.x - own_w) * 0.5f;
                                    if (!overlapsRow(center_left)) {
                                        const float left_gap = center_left - (a.x + a.w);
                                        const float right_gap = b.x - (center_left + own_w);
                                        const float gy1 = spacingCenter(a.y, a.h, node->y, own_h);
                                        const float gy2 = spacingCenter(node->y, own_h, b.y, b.h);
                                        consider(center_left - node->x,
                                                 {SpacingGuideLine{true, a.x + a.w, gy1, center_left, gy1, left_gap},
                                                  SpacingGuideLine{true, center_left + own_w, gy2, b.x, gy2,
                                                                   right_gap}});
                                    }
                                }
                            }
                            if (!best_guides.empty()) {
                                moveSelectedNodes(best_shift, 0.0f);
                                drag_guide_v_ = false;
                                for (const SpacingGuideLine& guide : best_guides) spacing_guides_.push_back(guide);
                            }
                        }
                        // 纵向等间距：同一列相邻节点之间的间隔匹配或居中。
                        if (!y_edge_snapped) {
                            std::vector<SpacingNodeBox> column;
                            for (const core::MaterialNode& other : material_.graph.nodes) {
                                if (other.id == node->id || isNodeSelected(other.id)) continue;
                                const float oh = static_cast<float>(nodeHeight(other));
                                if (!isNearbyNode(other, oh)) continue;
                                if (spacingOverlap(node->x, own_w, other.x, own_w) <= 1.0f) continue;
                                column.push_back(SpacingNodeBox{other.x, other.y, own_w, oh});
                            }
                            std::sort(column.begin(), column.end(),
                                      [](const SpacingNodeBox& a, const SpacingNodeBox& b) { return a.y < b.y; });
                            auto overlapsColumn = [&](float top) {
                                for (const SpacingNodeBox& item : column) {
                                    if (top < item.y + item.h - 0.5f && top + own_h > item.y + 0.5f) return true;
                                }
                                return false;
                            };
                            float best_shift = 0.0f;
                            float best_abs = snap_dist + 0.0001f;
                            std::vector<SpacingGuideLine> best_guides;
                            auto consider = [&](float shift, const std::vector<SpacingGuideLine>& guides) {
                                const float dist = std::fabs(shift);
                                if (dist < best_abs) {
                                    best_abs = dist;
                                    best_shift = shift;
                                    best_guides = guides;
                                }
                            };
                            for (size_t i = 0; i + 1 < column.size(); ++i) {
                                const SpacingNodeBox& a = column[i];
                                const SpacingNodeBox& b = column[i + 1];
                                if (spacingOverlap(a.x, a.w, b.x, b.w) <= 1.0f) continue;
                                const float gap = b.y - (a.y + a.h);
                                if (gap <= 0.5f) continue;
                                const float existing_x = spacingCenter(a.x, a.w, b.x, b.w);
                                const SpacingGuideLine existing{false, existing_x, a.y + a.h, existing_x, b.y, gap};
                                const float below_top = b.y + b.h + gap;
                                if (!overlapsColumn(below_top)) {
                                    const float gx = spacingCenter(b.x, b.w, node->x, own_w);
                                    consider(below_top - node->y,
                                             {existing, SpacingGuideLine{false, gx, b.y + b.h, gx, below_top, gap}});
                                }
                                const float above_top = a.y - gap - own_h;
                                if (!overlapsColumn(above_top)) {
                                    const float gx = spacingCenter(node->x, own_w, a.x, a.w);
                                    consider(above_top - node->y,
                                             {existing, SpacingGuideLine{false, gx, above_top + own_h, gx, a.y, gap}});
                                }
                                if (b.y - (a.y + a.h) >= own_h + 0.5f) {
                                    const float center_top = (a.y + a.h + b.y - own_h) * 0.5f;
                                    if (!overlapsColumn(center_top)) {
                                        const float top_gap = center_top - (a.y + a.h);
                                        const float bottom_gap = b.y - (center_top + own_h);
                                        const float gx1 = spacingCenter(a.x, a.w, node->x, own_w);
                                        const float gx2 = spacingCenter(node->x, own_w, b.x, b.w);
                                        consider(center_top - node->y,
                                                 {SpacingGuideLine{false, gx1, a.y + a.h, gx1, center_top, top_gap},
                                                  SpacingGuideLine{false, gx2, center_top + own_h, gx2, b.y,
                                                                   bottom_gap}});
                                    }
                                }
                            }
                            if (!best_guides.empty()) {
                                moveSelectedNodes(0.0f, best_shift);
                                drag_guide_h_ = false;
                                for (const SpacingGuideLine& guide : best_guides) spacing_guides_.push_back(guide);
                            }
                        }
                    }
                }
            } else if (drag_node_ < 0) {
                drag_guide_v_ = false;
                drag_guide_h_ = false;
            }
            if (!mouse.left) {
                const int clicked_node = drag_node_;
                const bool clicked_only = drag_node_ >= 0 && !drag_node_moved_;
                if (drag_node_ >= 0 && dirty_) commitMaterial(false);
                drag_node_ = -1;
                drag_group_ = false;
                drag_guide_v_ = false;
                drag_guide_h_ = false;
                if (clicked_only && clicked_node >= 0 && canEditGraph()) {
                    if (core::MaterialNode* node = core::findMaterialNode(material_, clicked_node)) {
                        if (core::materialNodePropertyKind(node->type) == core::MaterialNodePropertyKind::Color) {
                            // 单击 RGB 颜色节点直接打开调色盘。
                            inline_color_ = core::Vec3(node->value.x, node->value.y, node->value.z);
                            color_palette_node_ = node->id;
                            clearInlineEdit();
                            int anchor_x = mouse.x;
                            int anchor_y = mouse.y + 8;
                            for (const NodeBox& box : boxes) {
                                if (box.id == node->id) {
                                    anchor_x = box.x + box.w / 2;
                                    anchor_y = box.y + box.h + 8;
                                    break;
                                }
                            }
                            ui.openPalette(kIdNodePalette, anchor_x, anchor_y, &inline_color_);
                        }
                    }
                }
            }
        }
    }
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

void MaterialEditorWorkbench::drawSplitter(core::Ui& ui) {
    const core::MouseState& mouse = ctx_.input.mouse;
    const bool splitter_hot = resizing_splitter_ ||
                              (mouse.x >= splitter_rect_.x - 2 && mouse.x < splitter_rect_.x + splitter_rect_.w + 2 &&
                               mouse.y >= splitter_rect_.y && mouse.y < splitter_rect_.y + splitter_rect_.h);
    ui.fill(splitter_rect_.x + 2, splitter_rect_.y, 3, splitter_rect_.h,
            splitter_hot ? theme::palette().accent : theme::palette().accent_soft);
}

void MaterialEditorWorkbench::onActivated() { texture_choices_dirty_ = true; }

void MaterialEditorWorkbench::onDeactivated() {}
}  // namespace editor
}  // namespace cec
