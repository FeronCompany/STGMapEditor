#include "panels/CustomNodeBrowserView.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorPorts.h"
#include "editor/EditorStatus.h"
#include "editor/MaterialService.h"
#include "editor/ProjectModule.h"
#include "i18n/I18n.h"
#include "panels/AssetBrowserWidgets.h"
#include "render/MaterialLibrary.h"
#include "render/MaterialNodeClass.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_custom_node_browser {
constexpr int kIdNewNode = 2140020;
constexpr int kIdNodeNameField = 2140021;
constexpr int kIdNodeDisplayField = 2140022;
constexpr int kIdNodeBaseDropdown = 2140023;
constexpr int kIdNodeCreate = 2140024;
constexpr int kIdNodeCancel = 2140025;
constexpr int kIdAssetDelete = 2140030;
constexpr int kNodeRowIdBase = 2140200;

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

}  // namespace detail_custom_node_browser
using namespace detail_custom_node_browser;

CustomNodeBrowserView::CustomNodeBrowserView(EditorContext& ctx) : ctx_(ctx) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(29.0f);
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) { drawList(ui, cx, cy, cw, ch, scroll); });
}

void CustomNodeBrowserView::buildBaseOptions() {
    base_keys_.clear();
    base_labels_.clear();
    base_ptrs_.clear();
    const std::vector<core::MaterialNodeClassInfo> classes = core::listMaterialNodeClasses();
    for (const core::MaterialNodeClassInfo& info : classes) {
        if (core::materialNodeIsOutput(info.type_key)) continue;
        base_keys_.push_back(info.type_key);
        base_labels_.push_back(info.display_name + "  (" + info.type_key + ")");
    }
    for (const std::string& label : base_labels_) base_ptrs_.push_back(label.c_str());
    base_index_ = 0;
    for (int i = 0; i < static_cast<int>(base_keys_.size()); ++i) {
        if (base_keys_[static_cast<size_t>(i)] == "const_color") {
            base_index_ = i;
            break;
        }
    }
}

bool CustomNodeBrowserView::createScript() {
    if (ctx_.document.project_path_.empty()) {
        status_ = pick("请先保存项目后再添加材质节点", "Save the project before adding material nodes");
        return false;
    }
    const std::string class_name = trimText(name_edit_);
    if (!validIdentifier(class_name)) {
        status_ = pick("类名无效：需以字母/下划线开头，仅包含字母、数字、下划线",
                       "Invalid class name: start with a letter/underscore and use letters, digits, underscore only");
        return false;
    }
    if (base_keys_.empty() || base_index_ < 0 || base_index_ >= static_cast<int>(base_keys_.size())) {
        status_ = pick("请选择要继承的父节点类", "Choose a base material node class");
        return false;
    }
    const std::string base_key = base_keys_[static_cast<size_t>(base_index_)];
    std::string base_ref = base_key;
    if (base_ref.rfind("script:", 0) == 0) base_ref = base_ref.substr(7);
    std::string display_name = trimText(display_edit_);
    if (display_name.empty()) display_name = class_name;
    namespace fs = std::filesystem;
    const fs::path project_dir = fs::u8path(ctx_.document.project_path_).parent_path();
    const std::string script_rel = ctx_.document.project_.scriptDirectory().empty()
                                       ? std::string("script")
                                       : ctx_.document.project_.scriptDirectory();
    const fs::path dir = project_dir / fs::u8path(script_rel) / "material_nodes";
    const fs::path file = dir / fs::u8path(class_name + ".pdscript");
    std::error_code ec;
    if (fs::exists(file, ec)) {
        status_ = pick("已存在同名材质节点类文件", "A material node class file with this name already exists");
        return false;
    }
    fs::create_directories(dir, ec);
    if (ec) {
        status_ = pick("无法创建材质节点脚本目录", "Cannot create material node script directory");
        return false;
    }
    std::ofstream out(file, std::ios::binary);
    if (!out.is_open()) {
        status_ = pick("无法写入材质节点脚本文件", "Cannot write material node script file");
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
        status_ = pick("写入材质节点脚本文件失败", "Failed to write material node script file");
        return false;
    }
    out.close();
    std::string error;
    if (!loadProjectMaterialNodeScripts(project_dir, ctx_.document.project_, &error) || !error.empty()) {
        status_ = std::string(pick("材质节点加载失败：", "Material node load failed: ")) + error;
        return false;
    }
    selected_type_ = "script:" + class_name;
    form_open_ = false;
    name_edit_.clear();
    display_edit_.clear();
    status_ = pick("已创建材质节点类", "Material node class created");
    return true;
}

void CustomNodeBrowserView::drawSelf(core::Ui& ui) {
    const int cx = x();
    const int cw = width();
    int cy = y();
    const int bottom = y() + height();
    if (ui.button(kIdNewNode, cx, cy, cw, 24, pick("+ 新建材质节点", "+ New Material Node"), form_open_)) {
        form_open_ = !form_open_;
        status_.clear();
        if (form_open_) {
            buildBaseOptions();
            name_edit_ = "MyMaterialNode";
            display_edit_ = "My Material Node";
        }
    }
    cy += 30;
    if (form_open_) {
        ui.text(cx, cy, pick("节点类名（标识符）", "Node class name (identifier)"), theme::palette().text_dim, 11);
        cy += 16;
        ui.textField(kIdNodeNameField, cx, cy, cw, 20, &name_edit_);
        cy += 24;
        ui.text(cx, cy, pick("显示名", "Display name"), theme::palette().text_dim, 11);
        cy += 16;
        ui.textField(kIdNodeDisplayField, cx, cy, cw, 20, &display_edit_);
        cy += 24;
        ui.text(cx, cy, pick("继承父节点类", "Base node class"), theme::palette().text_dim, 11);
        cy += 16;
        if (!base_ptrs_.empty()) {
            base_index_ = std::clamp(base_index_, 0, static_cast<int>(base_ptrs_.size()) - 1);
            ui.dropdown(kIdNodeBaseDropdown, cx, cy, cw, 22, base_ptrs_.data(),
                        static_cast<int>(base_ptrs_.size()), &base_index_);
        }
        cy += 27;
        const int bw = (cw - 6) / 2;
        if (ui.button(kIdNodeCreate, cx, cy, bw, 22, pick("创建节点类", "Create"), false)) createScript();
        if (ui.button(kIdNodeCancel, cx + bw + 6, cy, cw - bw - 6, 22, pick("取消", "Cancel"), false)) {
            form_open_ = false;
            status_.clear();
        }
        cy += 28;
        if (!status_.empty()) {
            ui.text(cx, cy, status_.c_str(), theme::palette().text_faint, 10, false, cw);
            cy += 20;
        }
    } else if (!status_.empty()) {
        ui.text(cx, cy, status_.c_str(), theme::palette().text_faint, 10, false, cw);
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
    if (!selected_type_.empty() && !core::findMaterialNodeClassInfo(selected_type_)) selected_type_.clear();
    const core::MaterialNodeClassInfo* selected_info =
        selected_type_.empty() ? nullptr : core::findMaterialNodeClassInfo(selected_type_);
    const int detail_h = selected_info ? 118 : 0;
    const int list_bottom = bottom - detail_h;
    const int view_h = std::max(20, list_bottom - cy);
    if (!menu_asset_key_.empty()) {
        const core::MaterialNodeClassInfo* menu_info = core::findMaterialNodeClassInfo(menu_asset_key_);
        if (!menu_info || (menu_info->source != core::MaterialNodeClassSource::PdScript &&
                           menu_info->source != core::MaterialNodeClassSource::Custom) ||
            menu_info->source_path.empty()) {
            menu_asset_key_.clear();
        }
    }
    const int total = static_cast<int>(custom_classes.size());
    if (total == 0) {
        if (scroll_view_) scroll_view_->visible = false;
        ui.text(cx, cy + 4, pick("暂无自定义材质节点类。点击上方按钮可创建脚本衍生节点类。",
                                "No custom material node classes yet. Use the button above to add a script-derived class."),
                theme::palette().text_faint, 11, false, cw);
    } else {
        if (scroll_view_) {
            scroll_view_->visible = true;
            scroll_view_->setBounds(cx, cy, cw, view_h);
            scroll_view_->setContentHeight(static_cast<float>(total * 29));
        }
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
}

void CustomNodeBrowserView::drawList(core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) {
    std::vector<core::MaterialNodeClassInfo> custom_classes;
    for (const core::MaterialNodeClassInfo& info : core::listMaterialNodeClasses()) {
        if (info.source == core::MaterialNodeClassSource::EngineCpp ||
            info.source == core::MaterialNodeClassSource::EditorCpp) {
            continue;
        }
        custom_classes.push_back(info);
    }
    const int row_h = 26;
    const int row_step = row_h + 3;
    const int total = static_cast<int>(custom_classes.size());
    const core::MouseState& mouse = ctx_.input.mouse;
    for (int i = 0; i < total; ++i) {
        const core::MaterialNodeClassInfo& info = custom_classes[static_cast<size_t>(i)];
        const int ry = cy + i * row_step - static_cast<int>(scroll);
        if (ry + row_h <= cy || ry >= cy + ch) continue;
        const bool active = info.type_key == selected_type_;
        if (drawAssetBrowserRow(ctx_, row_pressed_id_, ui, kNodeRowIdBase + i, cx, ry, cw, row_h, info.display_name,
                                sourceLabel(info.source), true, active) &&
            menu_asset_key_.empty()) {
            selected_type_ = info.type_key;
        }
        if (mouse.right_pressed && mouse.x >= cx && mouse.y >= ry && mouse.x < cx + cw && mouse.y < ry + row_h &&
            ry >= cy && ry + row_h <= cy + ch) {
            selected_type_ = info.type_key;
            const bool deletable = (info.source == core::MaterialNodeClassSource::PdScript ||
                                    info.source == core::MaterialNodeClassSource::Custom) &&
                                   !info.source_path.empty();
            if (deletable) {
                menu_asset_key_ = info.type_key;
                menu_x_ = mouse.x;
                menu_y_ = mouse.y;
            } else {
                menu_asset_key_.clear();
            }
        }
    }
}

void CustomNodeBrowserView::postDraw() {
    if (!menu_asset_key_.empty()) drawDeleteMenu(ctx_.ui, x(), y(), width(), height());
}

void CustomNodeBrowserView::drawDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom) {
    if (menu_asset_key_.empty()) return;
    std::string target;
    if (drawAssetDeleteMenu(ctx_, ui, cx, top, cw, bottom, menu_x_, menu_y_, menu_asset_key_,
                            pick("删除节点脚本", "Delete Node Script"), &target)) {
        requestDelete(target);
    }
}

void CustomNodeBrowserView::requestDelete(const std::string& type_key) {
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
        if (selected_type_ == type_key) selected_type_.clear();
        if (!error.empty()) {
            status_ = std::string(pick("已删除节点脚本，但部分节点类重新加载失败：",
                                       "Node script deleted, but reloading some node classes failed: ")) +
                      error;
            ctx_.status.setStatusTransient(status_, 5.0f);
            return;
        }
        status_ = pick("已删除材质节点脚本", "Material node script deleted");
        ctx_.status.setStatusTransient(std::string(pick("已删除材质节点脚本：", "Material node script deleted: ")) +
                                           source_path,
                                       3.0f);
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

}  // namespace editor
}  // namespace cec
