#include "panels/MaterialBrowserPanel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/MaterialService.h"
#include "editor/MeshService.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/DockState.h"
#include "editor/ProjectModule.h"
#include "editor/SelectionState.h"
#include "i18n/I18n.h"
#include "panels/AudioBrowserView.h"
#include "panels/TextureBrowserView.h"
#include "render/Camera.h"
#include "render/MaterialLibrary.h"
#include "render/MaterialNodeClass.h"
#include "render/Mesh.h"
#include "render/TextureAsset.h"
#include "scene/Actor.h"
#include "scene/StaticMeshComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "script/ScriptInterpreter.h"
#include "ui/Theme.h"
#include "ui/UiScroll.h"

namespace cec {
namespace editor {

namespace detail_material_browser {
constexpr int kIdNew = 2140000;
constexpr int kIdDuplicate = 2140001;
constexpr int kIdDelete = 2140002;
constexpr int kIdCreateInstance = 2140003;
constexpr int kIdDeleteInstance = 2140004;
constexpr int kIdTabMaterials = 2140010;
constexpr int kIdTabInstances = 2140012;
constexpr int kIdTabNodes = 2140011;
constexpr int kIdTabTextures = 2140013;
constexpr int kIdTabMeshes = 2140014;
constexpr int kIdTabAudios = 2140015;
constexpr int kIdTabSkeletalMeshes = 2140016;
constexpr int kIdTabAnimations = 2140017;
constexpr int kIdNewNode = 2140020;
constexpr int kIdNodeNameField = 2140021;
constexpr int kIdNodeDisplayField = 2140022;
constexpr int kIdNodeBaseDropdown = 2140023;
constexpr int kIdNodeCreate = 2140024;
constexpr int kIdNodeCancel = 2140025;
constexpr int kIdAssetDelete = 2140030;
constexpr int kRowIdBase = 2140100;
constexpr int kNodeRowIdBase = 2140200;
constexpr int kMeshRowIdBase = 2140500;
constexpr int kSkeletalMeshRowIdBase = 2140800;
constexpr int kAnimationRowIdBase = 2140900;
constexpr int kIdMeshProjectHeader = 2140702;
constexpr int kIdMeshBuiltinHeader = 2140703;
constexpr int kIdMeshMenuEdit = 2140710;

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

bool validIdentifier(const std::string& name) {
    if (name.empty()) return false;
    const char first = name[0];
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') || first == '_')) return false;
    for (char c : name) {
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

std::string escapeScriptString(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        if (c == '\\' || c == '"') out.push_back('\\');
        if (c == '\n' || c == '\r') {
            out.push_back(' ');
            continue;
        }
        out.push_back(c);
    }
    return out;
}

std::string sourceLabel(core::MaterialNodeClassSource source) {
    switch (source) {
        case core::MaterialNodeClassSource::EngineCpp:
        case core::MaterialNodeClassSource::EditorCpp:
            return pick("内置", "Built-in");
        case core::MaterialNodeClassSource::ProjectCpp:
            return pick("项目 C++", "Project C++");
        case core::MaterialNodeClassSource::PdScript:
            return pick("脚本", "Script");
        case core::MaterialNodeClassSource::Custom:
            return pick("自定义", "Custom");
    }
    return "Custom";
}

unsigned long long hashBytes(unsigned long long seed, const void* data, size_t size) {
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) seed = (seed ^ bytes[i]) * 1099511628211ull;
    return seed;
}

unsigned long long hashString(unsigned long long seed, const std::string& text) {
    return hashBytes(seed, text.data(), text.size());
}

unsigned long long materialSignature(const core::MaterialAsset& material) {
    unsigned long long h = 1469598103934665603ull;
    h = hashString(h, material.name);
    const int blend = static_cast<int>(material.blend);
    const int shading = static_cast<int>(material.shading);
    h = hashBytes(h, &blend, sizeof(blend));
    h = hashBytes(h, &shading, sizeof(shading));
    h = hashBytes(h, &material.two_sided, sizeof(material.two_sided));
    h = hashBytes(h, &material.classic, sizeof(material.classic));
    for (const core::MaterialNode& node : material.graph.nodes) {
        h = hashBytes(h, &node.id, sizeof(node.id));
        h = hashString(h, node.type);
        h = hashString(h, node.name);
        const float value[4] = {node.value.x, node.value.y, node.value.z, node.value.w};
        h = hashBytes(h, value, sizeof(value));
        h = hashString(h, node.texture);
        h = hashBytes(h, &node.srgb, sizeof(node.srgb));
        h = hashBytes(h, &node.normal_map, sizeof(node.normal_map));
        h = hashBytes(h, &node.channel, sizeof(node.channel));
    }
    for (const core::MaterialLink& link : material.graph.links) {
        h = hashBytes(h, &link.from_node, sizeof(link.from_node));
        h = hashBytes(h, &link.from_pin, sizeof(link.from_pin));
        h = hashBytes(h, &link.to_node, sizeof(link.to_node));
        h = hashBytes(h, &link.to_pin, sizeof(link.to_pin));
        for (const core::Vec2& point : link.points) {
            const float xy[2] = {point.x, point.y};
            h = hashBytes(h, xy, sizeof(xy));
        }
    }
    return h;
}

std::string propertyKindLabel(core::MaterialNodePropertyKind kind) {
    switch (kind) {
        case core::MaterialNodePropertyKind::Float:
            return pick("数值", "Float");
        case core::MaterialNodePropertyKind::Color:
            return pick("颜色", "Color");
        case core::MaterialNodePropertyKind::ClampRange:
            return pick("范围", "Clamp Range");
        case core::MaterialNodePropertyKind::ChannelIndex:
            return pick("通道", "Channel");
        case core::MaterialNodePropertyKind::TexturePath:
            return pick("贴图", "Texture");
        case core::MaterialNodePropertyKind::None:
        case core::MaterialNodePropertyKind::Inherit:
            return pick("无", "None");
    }
    return pick("无", "None");
}

}  // namespace detail_material_browser
using namespace detail_material_browser;

MaterialBrowserPanel::MaterialBrowserPanel(EditorContext& ctx) : ctx_(ctx) {
    thumbnails_.bindContext(ctx_);
    texture_view_ = static_cast<TextureBrowserView*>(addChild(std::make_unique<TextureBrowserView>(ctx_)));
    auto audio_painter = [this](core::Ui& ui, int id, int x, int y, int w, int h, const std::string& label,
                                const std::string& tag, bool custom, bool active) {
        return drawTaggedRow(ui, id, x, y, w, h, label, tag, custom, active, false, nullptr, 146, true);
    };
    audio_view_ = static_cast<AudioBrowserView*>(addChild(std::make_unique<AudioBrowserView>(ctx_, audio_painter)));
}

void MaterialBrowserPanel::refreshRows() {
    rows_.clear();
    instance_rows_.clear();
    std::vector<const core::MaterialAsset*> builtins = ctx_.materials.materials_.builtinMaterials();
    std::vector<const core::MaterialAsset*> projects = ctx_.materials.materials_.projectMaterials();
    std::vector<const core::MaterialAsset*> instances = ctx_.materials.materials_.instanceMaterials();
    rows_.reserve(builtins.size() + projects.size());
    instance_rows_.reserve(instances.size());
    const std::string builtin_tag = pick("内置", "Built-in");
    const std::string project_tag = pick("项目", "Project");
    const std::string instance_tag = pick("实例", "Instance");
    for (const core::MaterialAsset* material : builtins) {
        if (!material) continue;
        rows_.push_back(Row{material->id, material->name, builtin_tag, true, 0, 0, 0, 0});
    }
    for (const core::MaterialAsset* material : projects) {
        if (!material) continue;
        rows_.push_back(Row{material->id, material->name, project_tag, false, 0, 0, 0, 0});
    }
    for (const core::MaterialAsset* material : instances) {
        if (!material) continue;
        instance_rows_.push_back(Row{material->id, material->name, instance_tag, false, 0, 0, 0, 0});
    }
    std::vector<std::string> live_ids;
    live_ids.reserve(rows_.size() + instance_rows_.size());
    for (const Row& row : rows_) live_ids.push_back(row.id);
    for (const Row& row : instance_rows_) live_ids.push_back(row.id);
    thumbnails_.pruneMaterials(live_ids);
}

bool MaterialBrowserPanel::drawTaggedRow(core::Ui& ui, int id, int x, int y, int w, int h, const std::string& label,
                                         const std::string& tag, bool custom, bool active, bool reserve_thumb,
                                         const AssetThumbnailService::Cache* thumbnail, int label_max_width, bool marquee) {
    const core::MouseState& mouse = ctx_.input.mouse;
    const bool inside = mouse.x >= x && mouse.y >= y && mouse.x < x + w && mouse.y < y + h;
    if (inside) {
        ui.blockRect(x, y, w, h);
        ui.setCursorHand(true);
        if (mouse.left_pressed) row_pressed_id_ = id;
    }
    bool clicked = false;
    if (mouse.left_released && row_pressed_id_ == id) {
        clicked = inside;
        row_pressed_id_ = 0;
    }

    // 内置内容按钮为灰白色，自定义材质与自定义节点按钮为浅蓝色。
    const core::Rgba base = custom ? core::rgba(96, 166, 220, 255) : core::rgba(164, 171, 182, 255);
    const core::Rgba hover = custom ? core::rgba(114, 184, 238, 255) : core::rgba(180, 187, 197, 255);
    const core::Rgba pressed_color = custom ? core::rgba(80, 148, 204, 255) : core::rgba(146, 153, 164, 255);
    const core::Rgba active_color = custom ? core::rgba(130, 198, 246, 255) : core::rgba(190, 196, 206, 255);
    const bool pressed = row_pressed_id_ == id && mouse.left && inside;
    core::Rgba background = active ? active_color : base;
    if (inside && row_pressed_id_ != id) background = hover;
    if (pressed) background = pressed_color;
    ui.fill(x, y, w, h, background);
    ui.stroke(x, y, w, h, active ? theme::palette().accent : theme::palette().button_border);

    int label_x = x + 10;
    if (reserve_thumb) {
        const int thumb_size = 24;
        const int thumb_x = x + 3;
        const int thumb_y = y + (h - thumb_size) / 2;
        if (thumbnail && !thumbnail->bgra.empty()) {
            ui.drawImage(thumbnail->image_id, thumb_x, thumb_y, thumb_size, thumb_size, thumbnail->bgra.data(),
                         thumb_size, thumb_size, thumbnail->version);
        } else {
            ui.fill(thumb_x, thumb_y, thumb_size, thumb_size, core::rgba(38, 44, 54, 255));
            ui.stroke(thumb_x, thumb_y, thumb_size, thumb_size, core::rgba(24, 30, 38, 160));
        }
        label_x = thumb_x + thumb_size + 6;
    }

    const core::Rgba text_color = core::rgba(22, 28, 36, 255);
    const int tag_font = 10;
    const std::string tag_text = tag;
    const int tag_w = tag.empty() ? 0 : (ui.textWidth(tag_text.c_str(), tag_font, true) + 10);
    const int tag_x = x + w - tag_w - 6;
    int label_max = std::max(10, (tag.empty() ? x + w - 10 : tag_x - 4) - label_x);
    if (label_max_width > 0) label_max = std::min(label_max, label_max_width);
    if (marquee) {
        ui.marqueeText(id, label_x, y + (h - 17) / 2, label.c_str(), text_color, 13, active, label_max, inside);
    } else {
        ui.text(label_x, y + (h - 17) / 2, label.c_str(), text_color, 13, active, label_max);
    }
    if (!tag.empty()) {
        const int tag_h = 16;
        const int tag_y = y + (h - tag_h) / 2;
        ui.fill(tag_x, tag_y, tag_w, tag_h, core::rgba(255, 255, 255, 120));
        ui.stroke(tag_x, tag_y, tag_w, tag_h, core::rgba(22, 28, 36, 90));
        ui.text(tag_x + 5, tag_y + 1, tag_text.c_str(), text_color, tag_font, true, std::max(4, tag_w - 8));
    }
    return clicked;
}

void MaterialBrowserPanel::buildNodeBaseOptions() {
    node_base_keys_.clear();
    node_base_labels_.clear();
    node_base_ptrs_.clear();
    const std::vector<core::MaterialNodeClassInfo> classes = core::listMaterialNodeClasses();
    for (const core::MaterialNodeClassInfo& info : classes) {
        if (core::materialNodeIsOutput(info.type_key)) continue;
        node_base_keys_.push_back(info.type_key);
        node_base_labels_.push_back(info.display_name + "  (" + info.type_key + ")");
    }
    for (const std::string& label : node_base_labels_) node_base_ptrs_.push_back(label.c_str());
    node_base_index_ = 0;
    for (int i = 0; i < static_cast<int>(node_base_keys_.size()); ++i) {
        if (node_base_keys_[static_cast<size_t>(i)] == "const_color") {
            node_base_index_ = i;
            break;
        }
    }
}

bool MaterialBrowserPanel::createCustomNodeScript() {
    if (ctx_.document.project_path_.empty()) {
        node_status_ = pick("请先保存项目后再添加材质节点", "Save the project before adding material nodes");
        return false;
    }
    const std::string class_name = trimText(node_name_edit_);
    if (!validIdentifier(class_name)) {
        node_status_ = pick("类名无效：需以字母/下划线开头，仅包含字母、数字、下划线",
                            "Invalid class name: start with a letter/underscore and use letters, digits, underscore only");
        return false;
    }
    if (node_base_keys_.empty() || node_base_index_ < 0 ||
        node_base_index_ >= static_cast<int>(node_base_keys_.size())) {
        node_status_ = pick("请选择要继承的父节点类", "Choose a base material node class");
        return false;
    }
    const std::string base_key = node_base_keys_[static_cast<size_t>(node_base_index_)];
    std::string base_ref = base_key;
    if (base_ref.rfind("script:", 0) == 0) base_ref = base_ref.substr(7);
    std::string display_name = trimText(node_display_edit_);
    if (display_name.empty()) display_name = class_name;

    namespace fs = std::filesystem;
    const fs::path project_dir = fs::u8path(ctx_.document.project_path_).parent_path();
    const std::string script_rel = ctx_.document.project_.scriptDirectory().empty() ? std::string("script")
                                                                             : ctx_.document.project_.scriptDirectory();
    const fs::path dir = project_dir / fs::u8path(script_rel) / "material_nodes";
    const fs::path file = dir / fs::u8path(class_name + ".pdscript");
    std::error_code ec;
    if (fs::exists(file, ec)) {
        node_status_ = pick("已存在同名材质节点类文件", "A material node class file with this name already exists");
        return false;
    }
    fs::create_directories(dir, ec);
    if (ec) {
        node_status_ = pick("无法创建材质节点脚本目录", "Cannot create material node script directory");
        return false;
    }
    std::ofstream out(file, std::ios::binary);
    if (!out.is_open()) {
        node_status_ = pick("无法写入材质节点脚本文件", "Cannot write material node script file");
        return false;
    }
    out << "package " << core::normalizeScriptPackageName(class_name) << ";\n\n";
    out << "class " << class_name << " : " << base_ref << " {\n";
    out << "    pdmatnode {\n";
    out << "        display_name = \"" << escapeScriptString(display_name) << "\"\n";
    out << "    }\n";
    out << "}\n";
    out.flush();
    if (!out.good()) {
        node_status_ = pick("写入材质节点脚本文件失败", "Failed to write material node script file");
        return false;
    }
    out.close();
    std::string error;
    if (!loadProjectMaterialNodeScripts(project_dir, ctx_.document.project_, &error) || !error.empty()) {
        node_status_ = std::string(pick("材质节点加载失败：", "Material node load failed: ")) + error;
        return false;
    }
    selected_node_type_ = "script:" + class_name;
    node_form_open_ = false;
    node_name_edit_.clear();
    node_display_edit_.clear();
    node_status_ = pick("已创建材质节点类", "Material node class created");
    return true;
}

void MaterialBrowserPanel::drawMaterialsTab(core::Ui& ui, int cx, int cy, int cw, int bottom) {
    if (ui.button(kIdNew, cx, cy, cw, 24, pick("新建材质", "New Material"), false)) {
        ctx_.materials.createProjectMaterial();
    }
    cy += 30;

    const core::MouseState& mouse = ctx_.input.mouse;
    if (!menu_material_id_.empty() && !ctx_.materials.materials_.find(menu_material_id_)) menu_material_id_.clear();

    const int view_h = std::max(20, bottom - cy);
    const int row_h = 26;
    const int row_gap = 3;
    const int row_step = row_h + row_gap;
    const int total = static_cast<int>(rows_.size());
    scroll_ = core::UiScroll::update(ctx_.input, cx, cy, cw, view_h, scroll_,
                                     static_cast<float>(total * row_step), static_cast<float>(view_h),
                                     static_cast<float>(row_step));
    // 缩略图按需逐个生成（每帧最多一个），避免滚动或打开面板时集中阻塞。
    int thumbnail_budget = 1;
    for (int i = 0; i < total; ++i) {
        Row& row = rows_[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(scroll_);
        row.x = cx;
        row.y = ry;
        row.w = cw;
        row.h = row_h;
        if (ry + row_h <= cy || ry >= bottom) continue;
        const bool active = ctx_.workbenches.editingMaterialId() == row.id;
        const AssetThumbnailService::Cache* thumbnail = thumbnails_.materialThumbnail(row.id, &thumbnail_budget);
        if (drawTaggedRow(ui, kRowIdBase + i, cx, ry, cw, row_h, row.label, row.tag, !row.builtin, active, true,
                          thumbnail) &&
            menu_material_id_.empty()) {
            ctx_.workbenches.openMaterialEditor(row.id);
        }
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h) {
            menu_material_id_ = row.id;
            menu_x_ = mouse.x;
            menu_y_ = mouse.y;
        }
    }
    core::UiScroll::drawBar(ui, cx + cw - 4, cy, 4, view_h, scroll_, static_cast<float>(total * row_step),
                            static_cast<float>(view_h));

    if (!menu_material_id_.empty()) {
        const bool builtin = ctx_.materials.materials_.isBuiltin(menu_material_id_);
        const int menu_w = 170;
        const int items = builtin ? 2 : 3;
        const int menu_h = items * 28 + 8;
        const int mx = std::clamp(menu_x_, cx, std::max(cx, cx + cw - menu_w));
        const int my = std::clamp(menu_y_, cy, std::max(cy, bottom - menu_h));
        menu_rect_x_ = mx;
        menu_rect_y_ = my;
        menu_rect_w_ = menu_w;
        menu_rect_h_ = menu_h;
        ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
        ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
        ui.blockRect(mx, my, menu_w, menu_h);
        int item_y = my + 4;
        if (ui.button(kIdDuplicate, mx + 4, item_y, menu_w - 8, 24,
                      builtin ? pick("复制为项目材质", "Duplicate as Project")
                              : pick("复制材质", "Duplicate"),
                      false)) {
            const std::string source = menu_material_id_;
            menu_material_id_.clear();
            const std::string created = ctx_.materials.duplicateMaterialToProject(source);
            if (!created.empty()) ctx_.workbenches.openMaterialEditor(created);
        }
        item_y += 28;
        if (ui.button(kIdCreateInstance, mx + 4, item_y, menu_w - 8, 24,
                      pick("创建材质实例", "Create Material Instance"), false)) {
            const std::string source = menu_material_id_;
            menu_material_id_.clear();
            const std::string created = ctx_.materials.createMaterialInstance(source);
            if (!created.empty()) {
                active_tab_ = 1;
                instance_scroll_ = 0.0f;
            }
        }
        item_y += 28;
        if (!builtin &&
            ui.button(kIdDelete, mx + 4, item_y, menu_w - 8, 24, pick("删除材质", "Delete Material"), false)) {
            const std::string target = menu_material_id_;
            menu_material_id_.clear();
            requestDeleteMaterial(target);
        }
        const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
        if (mouse.left_pressed && !inside_menu) menu_material_id_.clear();
    }
}

void MaterialBrowserPanel::drawInstancesTab(core::Ui& ui, int cx, int cy, int cw, int bottom) {
    const core::MouseState& mouse = ctx_.input.mouse;
    if (!menu_material_id_.empty() && !ctx_.materials.materials_.find(menu_material_id_)) menu_material_id_.clear();

    const int view_h = std::max(20, bottom - cy);
    const int row_h = 26;
    const int row_gap = 3;
    const int row_step = row_h + row_gap;
    const int total = static_cast<int>(instance_rows_.size());
    if (total == 0) {
        ui.text(cx, cy + 4,
                pick("暂无材质实例。在“材质”页签右键材质并选择“创建材质实例”。",
                     "No material instances yet. Right-click a material in the Materials tab and choose Create Material Instance."),
                theme::palette().text_faint, 11, false, cw);
        return;
    }
    instance_scroll_ = core::UiScroll::update(ctx_.input, cx, cy, cw, view_h, instance_scroll_,
                                              static_cast<float>(total * row_step), static_cast<float>(view_h),
                                              static_cast<float>(row_step));
    int thumbnail_budget = 1;
    for (int i = 0; i < total; ++i) {
        Row& row = instance_rows_[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(instance_scroll_);
        row.x = cx;
        row.y = ry;
        row.w = cw;
        row.h = row_h;
        if (ry + row_h <= cy || ry >= bottom) continue;
        const bool active = ctx_.workbenches.editingMaterialId() == row.id;
        const AssetThumbnailService::Cache* thumbnail = thumbnails_.materialThumbnail(row.id, &thumbnail_budget);
        if (drawTaggedRow(ui, kRowIdBase + 1000 + i, cx, ry, cw, row_h, row.label, row.tag, true, active, true,
                          thumbnail) &&
            menu_material_id_.empty()) {
            ctx_.workbenches.openMaterialEditor(row.id);
        }
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h) {
            menu_material_id_ = row.id;
            menu_x_ = mouse.x;
            menu_y_ = mouse.y;
        }
    }
    core::UiScroll::drawBar(ui, cx + cw - 4, cy, 4, view_h, instance_scroll_,
                            static_cast<float>(total * row_step), static_cast<float>(view_h));

    if (!menu_material_id_.empty() && ctx_.materials.materials_.isInstance(menu_material_id_)) {
        const int menu_w = 170;
        const int menu_h = 28 + 8;
        const int mx = std::clamp(menu_x_, cx, std::max(cx, cx + cw - menu_w));
        const int my = std::clamp(menu_y_, cy, std::max(cy, bottom - menu_h));
        menu_rect_x_ = mx;
        menu_rect_y_ = my;
        menu_rect_w_ = menu_w;
        menu_rect_h_ = menu_h;
        ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
        ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
        ui.blockRect(mx, my, menu_w, menu_h);
        if (ui.button(kIdDeleteInstance, mx + 4, my + 4, menu_w - 8, 24,
                      pick("删除实例", "Delete Instance"), false)) {
            const std::string target = menu_material_id_;
            menu_material_id_.clear();
            requestDeleteMaterial(target);
        }
        const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
        if (mouse.left_pressed && !inside_menu) menu_material_id_.clear();
    }
}

void MaterialBrowserPanel::drawCustomNodesTab(core::Ui& ui, int cx, int cy, int cw, int bottom) {
    if (ui.button(kIdNewNode, cx, cy, cw, 24, pick("+ 新建材质节点", "+ New Material Node"), node_form_open_)) {
        node_form_open_ = !node_form_open_;
        node_status_.clear();
        if (node_form_open_) {
            buildNodeBaseOptions();
            node_name_edit_ = "MyMaterialNode";
            node_display_edit_ = "My Material Node";
        }
    }
    cy += 30;

    if (node_form_open_) {
        ui.text(cx, cy, pick("节点类名（标识符）", "Node class name (identifier)"), theme::palette().text_dim, 11);
        cy += 16;
        ui.textField(kIdNodeNameField, cx, cy, cw, 20, &node_name_edit_);
        cy += 24;
        ui.text(cx, cy, pick("显示名", "Display name"), theme::palette().text_dim, 11);
        cy += 16;
        ui.textField(kIdNodeDisplayField, cx, cy, cw, 20, &node_display_edit_);
        cy += 24;
        ui.text(cx, cy, pick("继承父节点类", "Base node class"), theme::palette().text_dim, 11);
        cy += 16;
        if (!node_base_ptrs_.empty()) {
            node_base_index_ = std::clamp(node_base_index_, 0, static_cast<int>(node_base_ptrs_.size()) - 1);
            ui.dropdown(kIdNodeBaseDropdown, cx, cy, cw, 22, node_base_ptrs_.data(),
                        static_cast<int>(node_base_ptrs_.size()), &node_base_index_);
        }
        cy += 27;
        const int bw = (cw - 6) / 2;
        if (ui.button(kIdNodeCreate, cx, cy, bw, 22, pick("创建节点类", "Create"), false)) {
            createCustomNodeScript();
        }
        if (ui.button(kIdNodeCancel, cx + bw + 6, cy, cw - bw - 6, 22, pick("取消", "Cancel"), false)) {
            node_form_open_ = false;
            node_status_.clear();
        }
        cy += 28;
        if (!node_status_.empty()) {
            ui.text(cx, cy, node_status_.c_str(), theme::palette().text_faint, 10, false, cw);
            cy += 20;
        }
    } else if (!node_status_.empty()) {
        ui.text(cx, cy, node_status_.c_str(), theme::palette().text_faint, 10, false, cw);
        cy += 20;
    }

    std::vector<core::MaterialNodeClassInfo> custom_classes;
    for (const core::MaterialNodeClassInfo& info : core::listMaterialNodeClasses()) {
        if (info.source == core::MaterialNodeClassSource::EngineCpp ||
            info.source == core::MaterialNodeClassSource::EditorCpp) {
            continue;
        }
        custom_classes.push_back(info);
    }
    if (!selected_node_type_.empty() && !core::findMaterialNodeClassInfo(selected_node_type_)) {
        selected_node_type_.clear();
    }
    const core::MaterialNodeClassInfo* selected_info =
        selected_node_type_.empty() ? nullptr : core::findMaterialNodeClassInfo(selected_node_type_);
    const int detail_h = selected_info ? 118 : 0;
    const int list_bottom = bottom - detail_h;
    const int view_h = std::max(20, list_bottom - cy);
    const int list_top = cy;
    if (!menu_asset_key_.empty()) {
        const core::MaterialNodeClassInfo* menu_info = core::findMaterialNodeClassInfo(menu_asset_key_);
        if (!menu_info || (menu_info->source != core::MaterialNodeClassSource::PdScript &&
                           menu_info->source != core::MaterialNodeClassSource::Custom) ||
            menu_info->source_path.empty()) {
            menu_asset_key_.clear();
        }
    }
    const int row_h = 26;
    const int row_gap = 3;
    const int row_step = row_h + row_gap;
    const int total = static_cast<int>(custom_classes.size());
    if (total == 0) {
        ui.text(cx, cy + 4, pick("暂无自定义材质节点类。点击上方按钮可创建脚本衍生节点类。",
                                "No custom material node classes yet. Use the button above to add a script-derived class."),
                theme::palette().text_faint, 11, false, cw);
    } else {
        node_scroll_ = core::UiScroll::update(ctx_.input, cx, cy, cw, view_h, node_scroll_,
                                              static_cast<float>(total * row_step), static_cast<float>(view_h),
                                              static_cast<float>(row_step));
        const core::MouseState& mouse = ctx_.input.mouse;
        for (int i = 0; i < total; ++i) {
            const core::MaterialNodeClassInfo& info = custom_classes[static_cast<size_t>(i)];
            const int ry = cy + i * row_step - static_cast<int>(node_scroll_);
            if (ry + row_h <= cy || ry >= list_bottom) continue;
            const bool active = info.type_key == selected_node_type_;
            if (drawTaggedRow(ui, kNodeRowIdBase + i, cx, ry, cw, row_h, info.display_name,
                              sourceLabel(info.source), true, active) &&
                menu_asset_key_.empty()) {
                selected_node_type_ = info.type_key;
            }
            if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h) {
                selected_node_type_ = info.type_key;
                const bool deletable = (info.source == core::MaterialNodeClassSource::PdScript ||
                                        info.source == core::MaterialNodeClassSource::Custom) &&
                                       !info.source_path.empty();
                if (deletable) {
                    menu_asset_key_ = info.type_key;
                    menu_asset_x_ = mouse.x;
                    menu_asset_y_ = mouse.y;
                } else {
                    menu_asset_key_.clear();
                }
            }
        }
        core::UiScroll::drawBar(ui, cx + cw - 4, cy, 4, view_h, node_scroll_,
                                static_cast<float>(total * row_step), static_cast<float>(view_h));
    }

    if (selected_info) {
        const int dy = bottom - detail_h;
        ui.fill(cx, dy, cw, detail_h, theme::palette().panel_bg);
        ui.stroke(cx, dy, cw, detail_h, theme::palette().panel_border);
        int ty = dy + 6;
        ui.text(cx + 8, ty, selected_info->display_name.c_str(), theme::palette().text_bright, 12, true, cw - 16);
        ty += 18;
        const std::string key_line = std::string(pick("类型键：", "Type key: ")) + selected_info->type_key;
        ui.text(cx + 8, ty, key_line.c_str(), theme::palette().text_dim, 10, false, cw - 16);
        ty += 15;
        const std::string base_name =
            selected_info->base_type_key.empty() ? std::string(pick("材质节点基类", "Material Node base"))
                                                  : core::materialNodeDisplayName(selected_info->base_type_key);
        const std::string base_line = std::string(pick("继承自：", "Inherits: ")) + base_name;
        ui.text(cx + 8, ty, base_line.c_str(), theme::palette().text_dim, 10, false, cw - 16);
        ty += 15;
        const int in_count = core::materialNodeInputCount(selected_info->type_key);
        const int out_count = core::materialNodeOutputCount(selected_info->type_key);
        const std::string source_line = std::string(pick("来源：", "Source: ")) + sourceLabel(selected_info->source) +
                                        " · " + pick("输入 ", "In ") + std::to_string(in_count) + " / " +
                                        pick("输出 ", "Out ") + std::to_string(out_count) + " · " +
                                        propertyKindLabel(core::materialNodePropertyKind(selected_info->type_key));
        ui.text(cx + 8, ty, source_line.c_str(), theme::palette().text_faint, 10, false, cw - 16);
        ty += 15;
        if (!selected_info->source_path.empty()) {
            const std::string path_line = std::string(pick("文件：", "File: ")) + selected_info->source_path;
            ui.text(cx + 8, ty, path_line.c_str(), theme::palette().text_faint, 10, false, cw - 16);
        }
        ui.blockRect(cx, dy, cw, detail_h);
    }
    if (!menu_asset_key_.empty()) {
        std::string target;
        if (drawAssetDeleteMenu(ui, cx, list_top, cw, bottom, pick("删除节点脚本", "Delete Node Script"), &target)) {
            requestDeleteNode(target);
        }
    }
}

void MaterialBrowserPanel::refreshMeshRows() {
    project_mesh_rows_.clear();
    builtin_mesh_rows_.clear();
    seen_mesh_root_ = ctx_.meshes.meshResourceDir();
    for (const MeshAssetEntry& asset : ctx_.meshes.listMeshes()) {
        MeshRow row;
        row.relative_path = asset.relative_path;
        row.label = asset.display_name;
        row.tag = std::to_string(asset.triangle_count) + pick(" 三角形 · ", " tris · ") +
                  std::to_string(asset.material_count) + pick(" 材质", " mats");
        project_mesh_rows_.push_back(std::move(row));
    }
    for (int i = 0; i < core::primitiveKindCount(); ++i) {
        MeshRow row;
        row.label = primitiveLabel(i);
        row.tag = pick("内置 · 只读", "Built-in · Read-only");
        row.builtin = true;
        row.primitive = i;
        builtin_mesh_rows_.push_back(std::move(row));
    }
    seen_mesh_revision_ = ctx_.meshes.revision();
}

void MaterialBrowserPanel::refreshSkeletalMeshRows() {
    skeletal_mesh_rows_.clear();
    seen_skeletal_mesh_root_ = ctx_.meshes.skeletalMeshResourceDir();
    for (const SkeletalMeshAssetEntry& asset : ctx_.meshes.listSkeletalMeshes()) {
        SkeletalMeshRow row;
        row.relative_path = asset.relative_path;
        row.label = asset.display_name;
        row.tag = std::to_string(asset.triangle_count) + pick(" 三角形 · ", " tris · ") +
                  std::to_string(asset.joint_count) + pick(" 骨骼", " joints");
        skeletal_mesh_rows_.push_back(std::move(row));
    }
    seen_skeletal_mesh_revision_ = ctx_.meshes.revision();
}

void MaterialBrowserPanel::refreshAnimationRows() {
    animation_rows_.clear();
    seen_animation_root_ = ctx_.meshes.animationResourceDir();
    for (const AnimationAssetEntry& asset : ctx_.meshes.listAnimations()) {
        AnimationRow row;
        row.relative_path = asset.relative_path;
        row.label = asset.display_name;
        char duration[32] = {};
        std::snprintf(duration, sizeof(duration), "%.1fs", static_cast<double>(asset.total_duration));
        row.tag = std::to_string(asset.clip_count) + pick(" 动作 · ", " clips · ") + duration + " · " +
                  std::to_string(asset.joint_count) + pick(" 骨骼", " joints");
        animation_rows_.push_back(std::move(row));
    }
    seen_animation_revision_ = ctx_.meshes.revision();
}

void MaterialBrowserPanel::drawMeshesTab(core::Ui& ui, int cx, int cy, int cw, int bottom) {
    const std::string root = ctx_.meshes.meshResourceDir();
    if (ctx_.meshes.revision() != seen_mesh_revision_ || root != seen_mesh_root_) refreshMeshRows();
    if (!menu_asset_key_.empty() && !ctx_.meshes.exists(menu_asset_key_)) menu_asset_key_.clear();
    const core::MouseState& mouse = ctx_.input.mouse;
    if (mouse.right_pressed) menu_asset_key_.clear();
    const int list_top = cy;
    const int row_h = 30;
    const int row_gap = 4;
    const int row_step = row_h + row_gap;
    const int header_h = 26;
    const int section_gap = 6;
    const int available = std::max(0, bottom - cy);
    const int list_space = std::max(0, available - header_h * 2 - section_gap);
    const int project_want = mesh_project_expanded_
                                 ? std::max(22, static_cast<int>(project_mesh_rows_.size()) * row_step)
                                 : 0;
    const int builtin_want = mesh_builtin_expanded_
                                 ? std::max(22, static_cast<int>(builtin_mesh_rows_.size()) * row_step)
                                 : 0;
    int project_height = 0;
    int builtin_height = 0;
    if (mesh_project_expanded_ && mesh_builtin_expanded_) {
        if (project_want + builtin_want <= list_space) {
            project_height = project_want;
            builtin_height = builtin_want;
        } else if (project_want <= list_space / 2) {
            project_height = project_want;
            builtin_height = list_space - project_height;
        } else if (builtin_want <= list_space / 2) {
            builtin_height = builtin_want;
            project_height = list_space - builtin_height;
        } else {
            project_height = list_space / 2;
            builtin_height = list_space - project_height;
        }
    } else if (mesh_project_expanded_) {
        project_height = list_space;
    } else if (mesh_builtin_expanded_) {
        builtin_height = list_space;
    }
    core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
    core::StaticMeshComponent* mesh_component = nullptr;
    if (actor) {
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            auto* static_mesh = component ? dynamic_cast<core::StaticMeshComponent*>(component.get()) : nullptr;
            if (static_mesh && dynamic_cast<core::SkeletalMeshComponent*>(static_mesh) == nullptr) {
                mesh_component = static_mesh;
                break;
            }
        }
    }
    auto drawSection = [&](const char* title, const std::vector<MeshRow>& rows, bool* expanded, int id_header,
                           int id_base, float* scroll, int list_height, const char* empty_text,
                           bool project_section) {
        const std::string label = std::string(title) + " (" + std::to_string(rows.size()) + ")";
        if (ui.collapseHeader(id_header, cx, cy, cw, label.c_str(), *expanded)) *expanded = !*expanded;
        cy += header_h;
        if (!*expanded) return;
        const int view_h = std::max(20, list_height);
        const int total = static_cast<int>(rows.size());
        if (total == 0) {
            ui.text(cx, cy + 2, empty_text, theme::palette().text_faint, 11, false, cw);
            cy += view_h + section_gap;
            return;
        }
        *scroll = core::UiScroll::update(ctx_.input, cx, cy, cw, view_h, *scroll,
                                         static_cast<float>(total * row_step), static_cast<float>(view_h),
                                         static_cast<float>(row_step));
        const bool mesh_menu_open = !menu_asset_key_.empty();
        for (int i = 0; i < total; ++i) {
            const MeshRow& row = rows[static_cast<size_t>(i)];
            const int ry = cy + i * row_step - static_cast<int>(*scroll);
            if (ry + row_h <= cy || ry >= cy + view_h) continue;
            const bool active =
                mesh_component && (row.builtin ? (mesh_component->meshAssetId().empty() &&
                                                  static_cast<int>(mesh_component->mesh()) == row.primitive)
                                               : mesh_component->meshAssetId() == row.relative_path);
            if (drawTaggedRow(ui, id_base + i, cx, ry, cw, row_h, row.label, row.tag, !row.builtin, active) &&
                !mesh_menu_open && menu_asset_key_.empty()) {
                if (!mesh_component) {
                    ctx_.status.setStatusTransient(
                        pick("请先选中带静态网格体组件的对象，再点击网格应用。",
                             "Select an actor with a static mesh component first, then click a mesh to apply it."),
                        4.0f);
                    continue;
                }
                if (row.builtin) {
                    const auto kind = static_cast<core::PrimitiveKind>(row.primitive);
                    if (mesh_component->meshAssetId().empty() && mesh_component->mesh() == kind) {
                        ctx_.status.setStatusTransient(
                            std::string(pick("当前已使用内置网格体：", "Already using built-in mesh: ")) + row.label,
                            2.5f);
                        continue;
                    }
                    ctx_.history.pushUndo(Str::UndoClassComponentParam);
                    mesh_component->setMesh(kind);
                    ctx_.status.setStatusTransient(
                        std::string(pick("已应用内置网格体：", "Built-in mesh applied: ")) + row.label, 3.0f);
                    continue;
                }
                std::string error;
                if (!ctx_.history.setMeshAsset(*mesh_component, row.relative_path, &error)) {
                    ctx_.status.setStatusTransient(std::string(pick("网格加载失败：", "Mesh load failed: ")) + error,
                                                   5.0f);
                } else {
                    ctx_.status.setStatusTransient(
                        std::string(pick("已应用网格：", "Mesh applied: ")) + row.relative_path, 3.0f);
                }
            }
            if (mesh_menu_open && mouse.left_pressed) row_pressed_id_ = 0;
            if (project_section && mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw &&
                mouse.y < ry + row_h) {
                menu_asset_key_ = row.relative_path;
                menu_asset_x_ = mouse.x;
                menu_asset_y_ = mouse.y;
            }
            if (project_section && menu_asset_key_ == row.relative_path) {
                ui.stroke(cx, ry, cw, row_h, theme::palette().accent);
            }
        }
        core::UiScroll::drawBar(ui, cx + cw - 4, cy, 4, view_h, *scroll,
                                static_cast<float>(total * row_step), static_cast<float>(view_h));
        cy += view_h + section_gap;
    };
    drawSection(pick("项目网格体", "Project Meshes"), project_mesh_rows_, &mesh_project_expanded_,
                kIdMeshProjectHeader, kMeshRowIdBase, &project_mesh_scroll_, project_height,
                pick("暂无项目网格体。通过“文件 → 导入 → 导入静态网格体”添加。",
                     "No project meshes. Use File > Import > Import Static Mesh."),
                true);
    drawSection(pick("内置网格体", "Built-in Meshes"), builtin_mesh_rows_, &mesh_builtin_expanded_,
                kIdMeshBuiltinHeader, kMeshRowIdBase + 10000, &builtin_mesh_scroll_, builtin_height,
                pick("暂无内置网格体", "No built-in meshes"), false);
    if (!menu_asset_key_.empty()) {
        drawMeshMenu(ui, cx, list_top, cw, bottom);
    }
}

void MaterialBrowserPanel::drawSkeletalMeshesTab(core::Ui& ui, int cx, int cy, int cw, int bottom) {
    const std::string root = ctx_.meshes.skeletalMeshResourceDir();
    if (ctx_.meshes.revision() != seen_skeletal_mesh_revision_ || root != seen_skeletal_mesh_root_)
        refreshSkeletalMeshRows();
    if (!menu_asset_key_.empty() && !ctx_.meshes.exists(menu_asset_key_)) menu_asset_key_.clear();
    const core::MouseState& mouse = ctx_.input.mouse;
    const int list_top = cy;
    const int view_h = std::max(20, bottom - cy);
    const int row_h = 30;
    const int row_step = row_h + 4;
    const int total = static_cast<int>(skeletal_mesh_rows_.size());
    if (total == 0) {
        ui.text(cx, cy + 4,
                pick("暂无骨骼网格体。通过“文件 → 导入 → 导入模型”导入 FBX。",
                     "No skeletal meshes yet. Use File > Import > Import Model with an FBX."),
                theme::palette().text_faint, 11, false, cw);
        return;
    }
    skeletal_mesh_scroll_ =
        core::UiScroll::update(ctx_.input, cx, cy, cw, view_h, skeletal_mesh_scroll_,
                               static_cast<float>(total * row_step), static_cast<float>(view_h),
                               static_cast<float>(row_step));
    core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
    core::SkeletalMeshComponent* skeletal =
        actor ? actor->getComponent<core::SkeletalMeshComponent>() : nullptr;
    for (int i = 0; i < total; ++i) {
        const SkeletalMeshRow& row = skeletal_mesh_rows_[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(skeletal_mesh_scroll_);
        if (ry + row_h <= cy || ry >= bottom) continue;
        const bool active = skeletal && skeletal->meshAssetId() == row.relative_path;
        if (drawTaggedRow(ui, kSkeletalMeshRowIdBase + i, cx, ry, cw, row_h, row.label, row.tag, true, active) &&
            menu_asset_key_.empty()) {
            if (!actor) {
                ctx_.status.setStatusTransient(
                    pick("请先选中对象，再点击骨骼网格体应用。",
                         "Select an actor first, then click a skeletal mesh to apply it."),
                    4.0f);
                continue;
            }
            std::string error;
            if (!ctx_.history.assignSkeletalMeshAsset(*actor, row.relative_path, &error)) {
                ctx_.status.setStatusTransient(std::string(pick("骨骼网格体加载失败：", "Skeletal mesh load failed: ")) +
                                                   error,
                                               5.0f);
            } else {
                ctx_.status.setStatusTransient(
                    std::string(pick("已应用骨骼网格体：", "Skeletal mesh applied: ")) + row.relative_path, 3.0f);
                skeletal = actor->getComponent<core::SkeletalMeshComponent>();
            }
        }
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h) {
            menu_asset_key_ = row.relative_path;
            menu_asset_x_ = mouse.x;
            menu_asset_y_ = mouse.y;
        }
    }
    core::UiScroll::drawBar(ui, cx + cw - 4, cy, 4, view_h, skeletal_mesh_scroll_,
                            static_cast<float>(total * row_step), static_cast<float>(view_h));
    if (!menu_asset_key_.empty()) {
        std::string target;
        if (drawAssetDeleteMenu(ui, cx, list_top, cw, bottom, pick("删除骨骼网格体", "Delete Skeletal Mesh"),
                                &target)) {
            requestDeleteSkeletalMesh(target);
        }
    }
}

void MaterialBrowserPanel::drawAnimationsTab(core::Ui& ui, int cx, int cy, int cw, int bottom) {
    const std::string root = ctx_.meshes.animationResourceDir();
    if (ctx_.meshes.revision() != seen_animation_revision_ || root != seen_animation_root_)
        refreshAnimationRows();
    if (!menu_asset_key_.empty() && !ctx_.meshes.exists(menu_asset_key_)) menu_asset_key_.clear();
    const core::MouseState& mouse = ctx_.input.mouse;
    const int list_top = cy;
    const int view_h = std::max(20, bottom - cy);
    const int row_h = 30;
    const int row_step = row_h + 4;
    const int total = static_cast<int>(animation_rows_.size());
    if (total == 0) {
        ui.text(cx, cy + 4,
                pick("暂无骨骼动作。通过“文件 → 导入 → 导入模型”导入 FBX。",
                     "No animations yet. Use File > Import > Import Model with an FBX."),
                theme::palette().text_faint, 11, false, cw);
        return;
    }
    animation_scroll_ = core::UiScroll::update(ctx_.input, cx, cy, cw, view_h, animation_scroll_,
                                               static_cast<float>(total * row_step), static_cast<float>(view_h),
                                               static_cast<float>(row_step));
    core::Actor* actor = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
    core::SkeletalMeshComponent* skeletal =
        actor ? actor->getComponent<core::SkeletalMeshComponent>() : nullptr;
    for (int i = 0; i < total; ++i) {
        const AnimationRow& row = animation_rows_[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(animation_scroll_);
        if (ry + row_h <= cy || ry >= bottom) continue;
        const bool active = skeletal && skeletal->animationAssetId() == row.relative_path;
        if (drawTaggedRow(ui, kAnimationRowIdBase + i, cx, ry, cw, row_h, row.label, row.tag, true, active) &&
            menu_asset_key_.empty()) {
            if (!skeletal) {
                ctx_.status.setStatusTransient(
                    pick("请先选中带骨骼网格体组件的对象，再点击动作应用。",
                         "Select an actor with a skeletal mesh component first, then click an animation."),
                    4.0f);
                continue;
            }
            std::string error;
            if (!ctx_.history.setAnimationAsset(*skeletal, row.relative_path, &error)) {
                ctx_.status.setStatusTransient(std::string(pick("骨骼动作加载失败：", "Animation load failed: ")) + error,
                                               5.0f);
            } else {
                ctx_.status.setStatusTransient(
                    std::string(pick("已应用骨骼动作：", "Animation applied: ")) + row.relative_path, 3.0f);
            }
        }
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h) {
            menu_asset_key_ = row.relative_path;
            menu_asset_x_ = mouse.x;
            menu_asset_y_ = mouse.y;
        }
    }
    core::UiScroll::drawBar(ui, cx + cw - 4, cy, 4, view_h, animation_scroll_,
                            static_cast<float>(total * row_step), static_cast<float>(view_h));
    if (!menu_asset_key_.empty()) {
        std::string target;
        if (drawAssetDeleteMenu(ui, cx, list_top, cw, bottom, pick("删除骨骼动作", "Delete Animation"), &target)) {
            requestDeleteAnimation(target);
        }
    }
}

void MaterialBrowserPanel::clearMenus() {
    menu_material_id_.clear();
    menu_asset_key_.clear();
    row_pressed_id_ = 0;
    if (texture_view_) texture_view_->clearMenu();
    if (audio_view_) audio_view_->clearMenu();
}

void MaterialBrowserPanel::drawMeshMenu(core::Ui& ui, int cx, int top, int cw, int bottom) {
    if (menu_asset_key_.empty()) return;
    const core::MouseState& mouse = ctx_.input.mouse;
    const int menu_w = 190;
    const int item_h = 28;
    const int menu_h = item_h * 2 + 8;
    const int mx = std::clamp(menu_asset_x_, cx, std::max(cx, cx + cw - menu_w));
    const int my = std::clamp(menu_asset_y_, top, std::max(top, bottom - menu_h));
    ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(mx, my, menu_w, menu_h);
    int item_y = my + 4;
    if (ui.button(kIdMeshMenuEdit, mx + 4, item_y, menu_w - 8, 24, pick("编辑", "Edit"), false)) {
        const std::string target = menu_asset_key_;
        menu_asset_key_.clear();
        ctx_.workbenches.openStaticMeshEditor(target);
    }
    item_y += item_h;
    if (ui.button(kIdAssetDelete, mx + 4, item_y, menu_w - 8, 24, pick("删除网格体", "Delete Mesh"), false)) {
        const std::string target = menu_asset_key_;
        menu_asset_key_.clear();
        requestDeleteMesh(target);
    }
    const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
    if (mouse.left_pressed && !inside_menu) menu_asset_key_.clear();
}

bool MaterialBrowserPanel::drawAssetDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom, const char* label,
                                               std::string* out_key) {
    if (menu_asset_key_.empty()) return false;
    const core::MouseState& mouse = ctx_.input.mouse;
    const int menu_w = 190;
    const int menu_h = 28 + 8;
    const int mx = std::clamp(menu_asset_x_, cx, std::max(cx, cx + cw - menu_w));
    const int my = std::clamp(menu_asset_y_, top, std::max(top, bottom - menu_h));
    ui.fill(mx, my, menu_w, menu_h, theme::palette().panel_bg_soft);
    ui.stroke(mx, my, menu_w, menu_h, theme::palette().panel_border);
    ui.blockRect(mx, my, menu_w, menu_h);
    bool clicked = false;
    if (ui.button(kIdAssetDelete, mx + 4, my + 4, menu_w - 8, 24, label, false)) {
        if (out_key) *out_key = menu_asset_key_;
        menu_asset_key_.clear();
        clicked = true;
    }
    const bool inside_menu = mouse.x >= mx && mouse.x < mx + menu_w && mouse.y >= my && mouse.y < my + menu_h;
    if (!clicked && mouse.left_pressed && !inside_menu) menu_asset_key_.clear();
    return clicked;
}

void MaterialBrowserPanel::requestDeleteMaterial(const std::string& material_id) {
    if (material_id.empty() || ctx_.materials.materials_.isReadOnly(material_id)) return;
    const core::MaterialAsset* material = ctx_.materials.materials_.find(material_id);
    if (!material) return;
    const bool is_instance = material->is_instance;
    const std::string material_name = material->name;
    int derived_instances = 0;
    if (!is_instance) {
        for (const core::MaterialAsset* instance : ctx_.materials.materials_.instanceMaterials()) {
            if (instance && instance->base_material_id == material_id) ++derived_instances;
        }
    }
    const int references = ctx_.materials.referenceCountInCurrentMap(material_id);
    std::string message = std::string(is_instance ? pick("确定删除材质实例 ", "Delete material instance ")
                                                  : pick("确定删除材质 ", "Delete material ")) +
                          material_name + pick(" 吗？", "?");
    if (derived_instances > 0) {
        message += std::string(" ") + pick("同时将删除 ", "This also deletes ") + std::to_string(derived_instances) +
                   pick(" 个派生材质实例。", " derived material instance(s).");
    }
    if (references > 0) {
        message += std::string(" ") + pick("当前地图有 ", "The current map has ") + std::to_string(references) +
                   pick(" 个材质槽正在引用该材质，删除后这些槽将回退为内置默认材质。",
                        " material slot(s) referencing it; they will fall back to the built-in default material.");
    }
    message += std::string(" ") + pick("此操作无法撤销。", "This cannot be undone.");
    ConfirmRequest request;
    request.message = std::move(message);
    request.on_confirm = [this, material_id](bool) { ctx_.materials.deleteProjectMaterial(material_id); };
    ctx_.dialogs.requestConfirm(std::move(request));
}

void MaterialBrowserPanel::requestDeleteMesh(const std::string& relative_path) {
    if (relative_path.empty() || !ctx_.meshes.exists(relative_path)) return;
    const int references = ctx_.meshes.staticMeshReferenceCount(relative_path);
    ConfirmRequest request;
    if (references > 0) {
        request.message = std::string(pick("该网格体正被当前地图的 ", "This mesh is used by ")) +
                          std::to_string(references) +
                          pick(" 个静态网格体组件使用，删除后这些组件将回退为各自的内置图元。仍要删除吗？",
                               " static mesh component(s) in this map and they will fall back to their built-in "
                               "primitives. Delete anyway?");
    } else {
        request.message = std::string(pick("确定删除网格体 ", "Delete mesh ")) + relative_path +
                          pick(" 吗？此操作无法撤销。", "? This cannot be undone.");
    }
    request.on_confirm = [this, relative_path](bool) {
        std::string error;
        if (!ctx_.meshes.deleteMeshAsset(relative_path, &error)) {
            ctx_.status.setStatusTransient(std::string(pick("删除网格体失败：", "Failed to delete mesh: ")) + error,
                                           4.0f);
            return;
        }
        ctx_.workbenches.resetStaticMeshEditorForDeletedMesh(relative_path);
        ctx_.status.setStatusTransient(std::string(pick("已删除网格体：", "Mesh deleted: ")) + relative_path, 3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

void MaterialBrowserPanel::requestDeleteSkeletalMesh(const std::string& relative_path) {
    if (relative_path.empty() || !ctx_.meshes.exists(relative_path)) return;
    const int references = ctx_.meshes.skeletalMeshReferenceCount(relative_path);
    ConfirmRequest request;
    if (references > 0) {
        request.message = std::string(pick("该骨骼网格体正被当前地图的 ", "This skeletal mesh is used by ")) +
                          std::to_string(references) +
                          pick(" 个组件使用，删除后这些组件将清除骨骼网格体引用。仍要删除吗？",
                               " component(s) in this map and their skeletal mesh references will be cleared. Delete "
                               "anyway?");
    } else {
        request.message = std::string(pick("确定删除骨骼网格体 ", "Delete skeletal mesh ")) + relative_path +
                          pick(" 吗？此操作无法撤销。", "? This cannot be undone.");
    }
    request.on_confirm = [this, relative_path](bool) {
        std::string error;
        if (!ctx_.meshes.deleteSkeletalMeshAsset(relative_path, &error)) {
            ctx_.status.setStatusTransient(
                std::string(pick("删除骨骼网格体失败：", "Failed to delete skeletal mesh: ")) + error, 4.0f);
            return;
        }
        ctx_.status.setStatusTransient(
            std::string(pick("已删除骨骼网格体：", "Skeletal mesh deleted: ")) + relative_path, 3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

void MaterialBrowserPanel::requestDeleteAnimation(const std::string& relative_path) {
    if (relative_path.empty() || !ctx_.meshes.exists(relative_path)) return;
    const int references = ctx_.meshes.animationReferenceCount(relative_path);
    ConfirmRequest request;
    if (references > 0) {
        request.message = std::string(pick("该骨骼动作正被当前地图的 ", "This animation is used by ")) +
                          std::to_string(references) +
                          pick(" 个组件使用，删除后这些组件的动作绑定将被解除。仍要删除吗？",
                               " component(s) in this map and their animation binding will be cleared. Delete anyway?");
    } else {
        request.message = std::string(pick("确定删除骨骼动作 ", "Delete animation ")) + relative_path +
                          pick(" 吗？此操作无法撤销。", "? This cannot be undone.");
    }
    request.on_confirm = [this, relative_path](bool) {
        std::string error;
        if (!ctx_.meshes.deleteAnimationAsset(relative_path, &error)) {
            ctx_.status.setStatusTransient(
                std::string(pick("删除骨骼动作失败：", "Failed to delete animation: ")) + error, 4.0f);
            return;
        }
        ctx_.status.setStatusTransient(std::string(pick("已删除骨骼动作：", "Animation deleted: ")) + relative_path,
                                       3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

void MaterialBrowserPanel::requestDeleteNode(const std::string& type_key) {
    const core::MaterialNodeClassInfo* info = core::findMaterialNodeClassInfo(type_key);
    if (!info || (info->source != core::MaterialNodeClassSource::PdScript &&
                  info->source != core::MaterialNodeClassSource::Custom) ||
        info->source_path.empty()) {
        return;
    }
    if (ctx_.document.project_path_.empty()) return;
    const std::filesystem::path project_dir = std::filesystem::u8path(ctx_.document.project_path_).parent_path();
    const std::string source_path = info->source_path;
    const std::string display_name = info->display_name.empty() ? type_key : info->display_name;
    int derived_classes = 0;
    for (const core::MaterialNodeClassInfo& other : core::listMaterialNodeClasses()) {
        if (other.type_key != type_key && core::materialNodeClassInheritsFrom(other.type_key, type_key)) {
            ++derived_classes;
        }
    }
    int material_references = 0;
    auto materialUsesType = [&](const core::MaterialAsset* material) {
        if (!material) return false;
        for (const core::MaterialNode& node : material->graph.nodes) {
            if (node.type == type_key) return true;
        }
        return false;
    };
    for (const core::MaterialAsset* material : ctx_.materials.materials_.projectMaterials()) {
        if (materialUsesType(material)) ++material_references;
    }
    for (const core::MaterialAsset* material : ctx_.materials.materials_.instanceMaterials()) {
        if (materialUsesType(material)) ++material_references;
    }
    std::string message = std::string(pick("确定删除材质节点脚本 ", "Delete material node script ")) + display_name +
                          pick(" 吗？", "?");
    if (derived_classes > 0) {
        message += std::string(" ") + pick("同时影响 ", "This also affects ") + std::to_string(derived_classes) +
                   pick(" 个派生节点类，删除后这些类可能无法加载。",
                        " derived node class(es); they may fail to load after deletion.");
    }
    if (material_references > 0) {
        message += std::string(" ") + pick("有 ", "There are ") + std::to_string(material_references) +
                   pick(" 个材质正在使用该节点类。", " material(s) using this node class.");
    }
    message += std::string(" ") + pick("此操作无法撤销。", "This cannot be undone.");
    ConfirmRequest request;
    request.message = std::move(message);
    request.on_confirm = [this, project_dir, source_path, type_key](bool) {
        std::string error;
        if (!deleteProjectMaterialNodeScript(project_dir, ctx_.document.project_, source_path, &error)) {
            ctx_.status.setStatusTransient(
                std::string(pick("删除节点脚本失败：", "Failed to delete node script: ")) + error, 4.0f);
            return;
        }
        if (selected_node_type_ == type_key) selected_node_type_.clear();
        if (!error.empty()) {
            node_status_ =
                std::string(pick("已删除节点脚本，但部分节点类重新加载失败：",
                                 "Node script deleted, but reloading some node classes failed: ")) +
                error;
            ctx_.status.setStatusTransient(node_status_, 5.0f);
            return;
        }
        node_status_ = pick("已删除材质节点脚本", "Material node script deleted");
        ctx_.status.setStatusTransient(std::string(pick("已删除材质节点脚本：", "Material node script deleted: ")) +
                                           source_path,
                                       3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

void MaterialBrowserPanel::drawSelf(core::Ui& ui) {
    const int cx = x();
    const int cw = width();
    int cy = y();

    ui.header(cx, cy, cw, pick("内容浏览器", "Content Browser"));
    cy += 22;

    if (ctx_.materials.materials_.revision() != seen_revision_) {
        seen_revision_ = ctx_.materials.materials_.revision();
        refreshRows();
    }
    if (rows_.empty() && instance_rows_.empty()) refreshRows();

    const int tab_gap = 4;
    const int tab_w = (cw - tab_gap) / 2;
    const int material_tabs_y = cy;
    if (ui.button(kIdTabMaterials, cx, cy, tab_w, 24, pick("材质", "Materials"), active_tab_ == 0)) {
        active_tab_ = 0;
        clearMenus();
    }
    if (ui.button(kIdTabInstances, cx + tab_w + tab_gap, cy, cw - tab_w - tab_gap, 24,
                  pick("材质实例", "Instances"), active_tab_ == 1)) {
        active_tab_ = 1;
        clearMenus();
    }
    cy += 28;
    if (ui.button(kIdTabNodes, cx, cy, tab_w, 24, pick("自定义节点", "Custom Nodes"), active_tab_ == 2)) {
        active_tab_ = 2;
        clearMenus();
    }
    if (ui.button(kIdTabTextures, cx + tab_w + tab_gap, cy, cw - tab_w - tab_gap, 24,
                  pick("纹理浏览器", "Textures"), active_tab_ == 3)) {
        active_tab_ = 3;
        clearMenus();
    }
    ui.stroke(cx - 3, material_tabs_y - 3, cw + 6, 58, theme::palette().panel_border);
    cy += 30;
    if (ui.button(kIdTabMeshes, cx, cy, tab_w, 24, pick("网格体", "Meshes"), active_tab_ == 4)) {
        active_tab_ = 4;
        clearMenus();
    }
    if (ui.button(kIdTabAudios, cx + tab_w + tab_gap, cy, cw - tab_w - tab_gap, 24,
                  pick("音频", "Audio"), active_tab_ == 5)) {
        active_tab_ = 5;
        clearMenus();
    }
    cy += 30;
    if (ui.button(kIdTabSkeletalMeshes, cx, cy, tab_w, 24, pick("骨骼网格体", "Skeletal Meshes"),
                  active_tab_ == 6)) {
        active_tab_ = 6;
        clearMenus();
    }
    if (ui.button(kIdTabAnimations, cx + tab_w + tab_gap, cy, cw - tab_w - tab_gap, 24,
                  pick("骨骼动作", "Animations"), active_tab_ == 7)) {
        active_tab_ = 7;
        clearMenus();
    }
    cy += 30;

    const int bottom = y() + height();
    if (texture_view_) {
        const bool show_textures = active_tab_ == 3;
        texture_view_->visible = show_textures;
        if (show_textures) texture_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
    if (audio_view_) {
        const bool show_audios = active_tab_ == 5;
        audio_view_->visible = show_audios;
        if (show_audios) audio_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
    if (active_tab_ == 0) {
        drawMaterialsTab(ui, cx, cy, cw, bottom);
    } else if (active_tab_ == 1) {
        drawInstancesTab(ui, cx, cy, cw, bottom);
    } else if (active_tab_ == 2) {
        drawCustomNodesTab(ui, cx, cy, cw, bottom);
    } else if (active_tab_ == 4) {
        drawMeshesTab(ui, cx, cy, cw, bottom);
    } else if (active_tab_ == 6) {
        drawSkeletalMeshesTab(ui, cx, cy, cw, bottom);
    } else if (active_tab_ == 7) {
        drawAnimationsTab(ui, cx, cy, cw, bottom);
    }
}

}  // namespace editor
}  // namespace cec
