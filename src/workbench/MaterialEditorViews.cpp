#include "workbench/MaterialEditorViews.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "editor/EditorPorts.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/MaterialService.h"
#include "editor/TextureService.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"
#include "workbench/MaterialEditorNodeHelpers.h"
#include "workbench/MaterialEditorNodeGraphHelpers.h"
#include "workbench/MaterialEditorSession.h"
#include "workbench/MaterialEditorWorkbench.h"

namespace cec {
namespace editor {

using namespace detail_material_editor;

using NodeGraphLayout = MaterialEditorSession::NodeGraphLayout;
using PinHit = MaterialEditorSession::PinHit;
using NodeBox = MaterialEditorSession::NodeBox;
using RerouteHit = MaterialEditorSession::RerouteHit;
using SpacingGuideLine = MaterialEditorSession::SpacingGuideLine;
using NodeTexturePreview = MaterialEditorSession::NodeTexturePreview;

MaterialEditorHeaderView::MaterialEditorHeaderView(EditorViewContext ctx, const MaterialEditorSession& session,
                                                   std::function<void()> on_back)
    : ctx_(ctx), session_(session), on_back_(std::move(on_back)) {}

void MaterialEditorHeaderView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.fill(rx, ry, rw, rh, theme::palette().bar_bg);
    ui.fill(rx, ry + rh - 1, rw, 1, theme::palette().panel_border);
    ui.blockRect(rx, ry, rw, rh);
    const std::string title = std::string(pick("材质编辑器", "Material Editor")) + " · " +
                              (session_.material_.name.empty() ? session_.material_id_ : session_.material_.name);
    ui.text(rx + 16, ry + 4, title.c_str(), theme::palette().text, 15, true);
    if (session_.is_instance_ || session_.read_only_) {
        const char* tag =
            session_.is_instance_ ? pick("材质实例", "Material Instance") : tr(Str::ClassEditorReadOnlyTag);
        const core::Rgba tag_color = session_.is_instance_ ? theme::palette().accent : theme::palette().warning;
        const int title_w = ui.textWidth(title.c_str(), 15, true);
        const int tag_w = ui.textWidth(tag, 11, true);
        const int tx = rx + 16 + title_w + 12;
        ui.fill(tx, ry + 4, tag_w + 14, 20, theme::palette().panel_bg_soft);
        ui.stroke(tx, ry + 4, tag_w + 14, 20, tag_color);
        ui.text(tx + 7, ry + 7, tag, tag_color, 11, true);
    }
    const std::string sub =
        session_.compile_error_.empty()
            ? std::string(pick("材质图编译就绪", "Material graph ready"))
            : (std::string(pick("编译错误：", "Compile error: ")) + session_.compile_error_);
    ui.text(rx + 17, ry + 25, sub.c_str(),
            session_.compile_error_.empty() ? theme::palette().text_faint : theme::palette().warning, 11, false,
            std::max(100, rw - 260));
    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    if (ui.button(kIdBack, rx + rw - bw - 12, ry + (rh - 28) / 2, bw, 28, back_label.c_str(), false) && on_back_) {
        on_back_();
    }
}

void MaterialEditorPropertiesView::drawSelf(core::Ui& ui) {
    const WorkbenchRect r{x(), y(), width(), height()};
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    int cy = r.y + 10;
    ui.header(cx, cy, cw, tr(Str::MaterialHeader));
    cy += 22;

    {
        const bool terrain_class = core::materialInheritsClass(session_.material_, core::kTerrainMaterialClassKey);
        const std::string class_text =
            std::string(pick("材质类：", "Material class: ")) +
            (terrain_class ? pick("地形材质", "Terrain Material") : pick("材质", "Material"));
        ui.text(cx, cy, class_text.c_str(), terrain_class ? theme::palette().accent : theme::palette().text_dim, 10,
                false, cw);
        cy += 16;
    }

    ui.text(cx, cy, pick("材质名称", "Material name"), theme::palette().text_dim, 10);
    cy += 14;
    if (!session_.read_only_) {
        if (ui.textField(kIdNameField, cx, cy, cw, 22, &name_edit_)) {
            if (!name_edit_.empty() && name_edit_ != session_.material_.name) {
                const std::string old_id = session_.material_id_;
                const std::string new_id = (session_.is_instance_ ? "instance:" : "project:") + name_edit_;
                const int rename_result =
                    session_.is_instance_
                        ? ctx_.materials.materials_.renameProjectInstance(session_.material_.name, name_edit_,
                                                                          ctx_.materials.materialResourceDir())
                        : ctx_.materials.materials_.renameProjectMaterial(session_.material_.name, name_edit_,
                                                                          ctx_.materials.materialResourceDir());
                if (rename_result == 0) {
                    session_.material_.name = name_edit_;
                    session_.material_.id = new_id;
                    session_.material_id_ = new_id;
                    ctx_.materials.renameMaterialReferences(old_id, new_id);
                    ctx_.workbenches.notifyMaterialEditorIdChanged(old_id, new_id);
                    if (session_.is_instance_) {
                        session_.dirty_ = false;
                        session_.status_text_ = pick("实例已重命名", "Instance renamed");
                        ctx_.materials.materials_.touch();
                    } else {
                        workbench_.commitMaterial(false);
                    }
                } else {
                    name_edit_ = session_.material_.name;
                    session_.status_text_ = pick("重命名失败：名称为空或已存在", "Rename failed: empty or duplicate name");
                }
            }
        }
        cy += 26;
        if (session_.is_instance_) {
            const core::MaterialAsset* base = ctx_.materials.materials_.find(session_.material_.base_material_id);
            const std::string base_name = base ? base->name : session_.material_.base_material_id;
            ui.text(cx, cy,
                    (std::string(pick("基础材质：", "Base material: ")) + base_name).c_str(),
                    theme::palette().text_dim, 10, false, cw);
            cy += 16;
        }
    } else {
        ui.text(cx, cy + 3, session_.material_.name.c_str(), theme::palette().text, 12);
        cy += 24;
    }

    // 混合模式与光照模型合并为一行，腾出空间展示节点属性与暴露参数。
    {
        const int qw = (cw - 18) / 4;
        const bool opaque = session_.material_.blend == core::MaterialBlend::Opaque;
        const bool lit = session_.material_.shading == core::MaterialShading::Lit;
        if (ui.button(kIdBlendOpaque, cx, cy, qw, 22, "Opaque", opaque) && workbench_.canEditGraph() && !opaque) {
            session_.material_.blend = core::MaterialBlend::Opaque;
            workbench_.commitMaterial(false);
        }
        if (ui.button(kIdBlendCutout, cx + qw + 6, cy, qw, 22, "Cutout", !opaque) && workbench_.canEditGraph() && opaque) {
            session_.material_.blend = core::MaterialBlend::Cutout;
            workbench_.commitMaterial(false);
        }
        if (ui.button(kIdShadingLit, cx + (qw + 6) * 2, cy, qw, 22, "Lit", lit) && workbench_.canEditGraph() && !lit) {
            session_.material_.shading = core::MaterialShading::Lit;
            workbench_.commitMaterial(false);
        }
        if (ui.button(kIdShadingUnlit, cx + (qw + 6) * 3, cy, qw, 22, "Unlit", !lit) && workbench_.canEditGraph() && lit) {
            session_.material_.shading = core::MaterialShading::Unlit;
            workbench_.commitMaterial(false);
        }
    }
    cy += 28;

    {
        const int bw = cw / 2 - 4;
        bool two_sided = session_.material_.two_sided;
        if (ui.checkbox(kIdTwoSided, cx, cy, bw, pick("双面", "Two-sided"), &two_sided) && workbench_.canEditGraph()) {
            session_.material_.two_sided = two_sided;
            workbench_.commitMaterial(false);
        }
        if (!session_.read_only_) {
            if (ui.button(kIdSave, cx + bw + 8, cy, bw, 24,
                          session_.is_instance_ ? pick("保存实例", "Save Instance") : pick("保存材质", "Save Material"), false)) {
                workbench_.commitMaterial(true);
            }
        } else if (ui.button(kIdCopyBuiltin, cx + bw + 8, cy, bw, 24,
                              pick("复制为项目材质", "Duplicate as Project Material"), false)) {
            const std::string new_id = ctx_.materials.duplicateMaterialToProject(session_.material_id_);
            if (!new_id.empty()) ctx_.workbenches.openMaterialEditor(new_id);
            return;
        }
        cy += 28;
    }

    if (!session_.status_text_.empty()) {
        ui.text(cx, cy, session_.status_text_.c_str(), theme::palette().text_faint, 10, false, cw);
        cy += 16;
    }

    // 下方区域统一滚动：选中节点属性、暴露参数、纹理槽。
    const int scroll_top = cy + 2;
    const int scroll_h = r.y + r.h - 8 - scroll_top;
    if (scroll_h < 32) {
        props_content_height_ = 0.0f;
        if (scroll_view_) scroll_view_->visible = false;
        return;
    }
    ui.fill(cx, scroll_top - 2, cw, 1, theme::palette().panel_border);
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(r.x + 1, scroll_top, r.w - 2, scroll_h);
        scroll_view_->setContentHeight(props_content_height_);
    }
}



MaterialEditorNodeGraphView::MaterialEditorNodeGraphView(EditorViewContext ctx, MaterialEditorSession& session,
                                                             MaterialEditorWorkbench& workbench)
    : ctx_(ctx), session_(session), workbench_(workbench) {
    canvas_view_ = static_cast<MaterialEditorNodeGraphCanvasView*>(
        addChild(std::make_unique<MaterialEditorNodeGraphCanvasView>(ctx_, session_, workbench_)));
}

void MaterialEditorNodeGraphView::drawSelf(core::Ui& ui) {
    const WorkbenchRect r{x(), y(), width(), height()};
    ui.panel(r.x, r.y, r.w, r.h);
    const int toolbar_h = 34;
    const int canvas_x = r.x + 1;
    const int canvas_y = r.y + toolbar_h;
    const int canvas_w = r.w - 2;
    const int canvas_h = r.h - toolbar_h - 1;
    if (canvas_w <= 10 || canvas_h <= 10) {
        if (canvas_view_) canvas_view_->visible = false;
        return;
    }
    ui.fill(canvas_x, canvas_y, canvas_w, canvas_h, theme::palette().panel_bg);
    if (canvas_view_) {
        canvas_view_->visible = true;
        canvas_view_->setBounds(canvas_x, canvas_y, canvas_w, canvas_h);
    }
    if (session_.fit_graph_pending_) {
        workbench_.fitGraphToView(canvas_x, canvas_y, canvas_w, canvas_h);
        session_.fit_graph_pending_ = false;
    }

    // 工具栏：添加节点 / 删除节点 / 操作提示。
    if (ui.button(kIdAddNode, r.x + 8, r.y + 5, 86, 24, pick("+ 添加节点", "+ Add Node"),
                  session_.show_add_menu_ && workbench_.canEditGraph()) &&
        workbench_.canEditGraph()) {
        session_.show_add_menu_ = !session_.show_add_menu_;
    }
    if (ui.button(kIdDeleteNode, r.x + 100, r.y + 5, 86, 24, pick("删除节点", "Delete Node"),
                  workbench_.canEditGraph() && (!session_.selected_nodes_.empty() || session_.selected_node_ >= 0)) &&
        workbench_.canEditGraph()) {
        std::vector<int> ids = session_.selected_nodes_;
        if (ids.empty() && session_.selected_node_ >= 0) ids.push_back(session_.selected_node_);
        for (int id : ids) workbench_.deleteNode(id);
        if (!ids.empty()) workbench_.commitMaterial(false);
    }
    if (ui.button(kIdFitGraph, r.x + 192, r.y + 5, 86, 24, pick("适应全图", "Fit All"), false)) {
        workbench_.fitGraphToView(canvas_x, canvas_y, canvas_w, canvas_h);
    }
    ui.text(r.x + 286, r.y + 10,
            pick("滚轮缩放 · 左键空白框选 / 拖动节点 · 右键空白添加 / 右键节点删除 · 双击连线加中继点（中键删除）",
                 "Wheel zoom · LMB blank box-select / drag nodes · RMB blank add / RMB node manage · Double-click wire for reroute (MMB removes)"),
            theme::palette().text_faint, 11, false, std::max(40, r.w - 294));
}



void MaterialEditorNodeGraphCanvasView::drawSelf(core::Ui& ui) {
    const int toolbar_h = 34;
    const WorkbenchRect r{x() - 1, y() - toolbar_h, width() + 2, height() + toolbar_h + 1};
    const int canvas_x = x();
    const int canvas_y = y();
    const int canvas_w = width();
    const int canvas_h = height();
    if (canvas_w <= 10 || canvas_h <= 10) return;

    // 节点调色盘的颜色变化实时写回节点并落盘。
    if (session_.color_palette_node_ >= 0 && workbench_.canEditGraph()) {
        if (ui.paletteChanged(kIdNodePalette)) {
            if (core::MaterialNode* node = core::findMaterialNode(session_.material_, session_.color_palette_node_)) {
                node->value = core::Vec4(session_.inline_color_.x, session_.inline_color_.y, session_.inline_color_.z, 1.0f);
                workbench_.commitMaterial(false);
            }
        }
        if (!ui.popupOpen()) session_.color_palette_node_ = -1;
    }

    if (session_.show_add_menu_) {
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
                if (workbench_.canEditGraph()) {
                    const int new_id = workbench_.nextNodeId();
                    workbench_.addNodeOfType(addable_types[static_cast<size_t>(i)].c_str(),
                                  40.0f + static_cast<float>((new_id * 37) % 220),
                                  30.0f + static_cast<float>((new_id * 71) % 220));
                }
                session_.show_add_menu_ = false;
            }
        }
        return;
    }

    const core::MouseState& mouse = ctx_.input.mouse;
    const bool over_canvas = mouse.x >= canvas_x && mouse.y >= canvas_y && mouse.x < canvas_x + canvas_w &&
                             mouse.y < canvas_y + canvas_h && !ctx_.ui.popupOpen();

    auto screenX = [&](float gx) { return canvas_x + 8 + static_cast<int>(session_.pan_x_ + gx * session_.zoom_); };
    auto screenY = [&](float gy) { return canvas_y + 8 + static_cast<int>(session_.pan_y_ + gy * session_.zoom_); };
    auto graphX = [&](int sx) { return (static_cast<float>(sx) - canvas_x - 8 - session_.pan_x_) / session_.zoom_; };
    auto graphY = [&](int sy) { return (static_cast<float>(sy) - canvas_y - 8 - session_.pan_y_) / session_.zoom_; };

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
        if (link_index >= session_.material_.graph.links.size()) return false;
        const core::MaterialLink& link = session_.material_.graph.links[link_index];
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
            const int inset = std::max(3, static_cast<int>(5.0f * session_.zoom_));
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
    if (session_.inline_edit_node_ >= 0 && workbench_.canEditGraph()) {
        const core::MaterialNode* inline_node = core::findMaterialNode(session_.material_, session_.inline_edit_node_);
        int iw = 0, ih = 0;
        const core::MaterialNodePropertyKind inline_kind =
            inline_node ? core::materialNodePropertyKind(inline_node->type) : core::MaterialNodePropertyKind::None;
        if (inline_node && inline_kind == core::MaterialNodePropertyKind::Float &&
            inline_node->type == "const_float") {
            // 常量数值节点：直接在节点头部数字位置编辑，不弹独立面板。
            if (inNodeFloatRect(session_.inline_edit_node_, &inline_rect)) {
                inline_in_node = true;
            }
        } else if (inline_node && inlineEditorSize(inline_node->type, &iw, &ih)) {
            for (const NodeBox& box : boxes) {
                if (box.id != session_.inline_edit_node_) continue;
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
        session_.inline_edit_node_ = -1;
        session_.inline_color_node_ = -1;
    };
    std::vector<std::string> link_menu_types;
    WorkbenchRect link_menu_rect{0, 0, 0, 0};
    if (session_.link_menu_open_) {
        link_menu_types = compatibleNodeTypesForPin(session_.link_from_output_);
        if (!link_menu_types.empty()) {
            const int menu_w = 180;
            const int item_h = 22;
            const int menu_h = static_cast<int>(link_menu_types.size()) * (item_h + 2) + 8;
            const int mx = std::clamp(session_.link_menu_x_, canvas_x + 4,
                                      std::max(canvas_x + 4, canvas_x + canvas_w - menu_w - 4));
            const int my = std::clamp(session_.link_menu_y_, canvas_y + 4,
                                      std::max(canvas_y + 4, canvas_y + canvas_h - menu_h - 4));
            link_menu_rect = WorkbenchRect{mx, my, menu_w, menu_h};
        }
    }
    const bool hover_active = over_canvas && !session_.read_only_;
    const int type_tag_extra = std::max(14, static_cast<int>(18.0f * session_.zoom_));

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
    for (size_t li = 0; li < session_.material_.graph.links.size(); ++li) {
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
                           theme::palette().accent, session_.zoom_);
        }
    }
    if (session_.linking_) {
        int ax = 0, ay = 0;
        if (pinPosition(session_.link_from_node_, session_.link_from_pin_, session_.link_from_output_, &ax, &ay)) {
            float ex = static_cast<float>(mouse.x);
            float ey = static_cast<float>(mouse.y);
            if (hover_pin && hover_pin->output != session_.link_from_output_) {
                ex = static_cast<float>(hover_pin->x);
                ey = static_cast<float>(hover_pin->y);
            }
            // 拖动接口时引出白色高亮的临时连线。
            drawBezierWire(ui, static_cast<float>(ax), static_cast<float>(ay), ex, ey, core::rgba(255, 255, 255, 255),
                           session_.zoom_, 3);
        }
    }


    // 绘制节点：阴影 + 双层圆角边框 + 顶部类型标签 + 头部信息区。
    for (const core::MaterialNode& node : session_.material_.graph.nodes) {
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
        const bool selected = workbench_.isNodeSelected(node.id);
        const bool hovered = hover_box && hover_box->id == node.id;
        const core::Rgba accent = theme::palette().accent;
        const core::Rgba soft = theme::palette().panel_bg_soft;

        // 节点上方类型标签。
        const std::string type_label = materialNodeTypeLabel(node.type);
        const int tag_font = session_.zoom_ < 0.75f ? 9 : 10;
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
        const int header_h = std::clamp(std::max(16, static_cast<int>(30.0f * session_.zoom_)), 1, std::max(1, box->h - 1));
        drawNodeSurface(ui, box->x, box->y, box->w, box->h, 7, header_h, shadeColor(soft, selected ? 30 : 20),
                        shadeColor(soft, 10), shadeColor(soft, 8), shadeColor(soft, -10),
                        selected ? accent : shadeColor(soft, 34));
        ui.fill(box->x + 7, box->y + 1, std::max(0, box->w - 14), 1, core::rgba(255, 255, 255, selected ? 52 : 26));

        // 头部信息：节点名 / 参数值 / 颜色预览。
        const int title_size = session_.zoom_ < 0.8f ? 10 : 11;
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
        const bool inline_float_editing = inline_in_node && session_.inline_edit_node_ == node.id;
        if (!title.empty() && !inline_float_editing) {
            ui.text(box->x + 8, box->y + std::max(6, static_cast<int>(8.0f * session_.zoom_)), title.c_str(),
                    selected ? theme::palette().text_bright : theme::palette().text, title_size, true, title_max_w);
        }
        if (color_node) {
            const int sw = std::max(10, static_cast<int>(16.0f * session_.zoom_));
            const int sh = std::max(8, static_cast<int>(11.0f * session_.zoom_));
            const int sx = box->x + box->w - sw - 7;
            const int sy = box->y + std::max(5, static_cast<int>(7.0f * session_.zoom_));
            ui.roundedRect(sx - 2, sy - 2, sw + 4, sh + 4, 3, core::rgba(8, 10, 14, 230));
            ui.roundedRect(sx - 1, sy - 1, sw + 2, sh + 2, 2, core::rgba(190, 200, 214, 190));
            const core::Rgba swatch = core::toRgba(core::Vec3(node.value.x, node.value.y, node.value.z));
            ui.roundedRect(sx, sy, sw, sh, 2, swatch);
            ui.fill(sx + 1, sy + 1, std::max(0, sw - 2), std::max(1, sh / 3), core::rgba(255, 255, 255, 46));
        }

        if (core::materialNodeIsTextureSample(node.type)) {
            const int margin_x = std::max(2, static_cast<int>(std::lround(8.0f * session_.zoom_)));
            const int preview_top = box->y + static_cast<int>(std::lround(56.0f * session_.zoom_));
            const int preview_bottom = box->y + box->h - std::max(2, static_cast<int>(std::lround(8.0f * session_.zoom_)));
            const int avail_w = std::max(1, box->w - margin_x * 2);
            const int avail_h = std::max(1, preview_bottom - preview_top);
            const int side = std::min(avail_w, avail_h);
            if (side >= 8) {
                const int px = box->x + (box->w - side) / 2;
                const int py = preview_top + (avail_h - side) / 2;
                ui.fill(px - 1, py - 1, side + 2, side + 2, core::rgba(10, 12, 16, 220));
                ui.stroke(px - 1, py - 1, side + 2, side + 2, selected ? accent : core::rgba(96, 108, 126, 210));
                const NodeTexturePreview* preview = workbench_.prepareNodeTexturePreview(node.texture);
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

        const int pin_r = std::max(3, static_cast<int>(std::lround(4.0f * session_.zoom_)));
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
    const int reroute_r = std::max(4, static_cast<int>(std::lround(5.0f * session_.zoom_)));
    for (size_t li = 0; li < session_.material_.graph.links.size(); ++li) {
        const core::MaterialLink& link = session_.material_.graph.links[li];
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
                session_.drag_reroute_link_ == static_cast<int>(li) && session_.drag_reroute_point_ == static_cast<int>(pi);
            ui.disk(px, py, reroute_r + 2, core::rgba(8, 10, 14, 235));
            ui.disk(px, py, reroute_r, hovered || dragging ? theme::palette().text_bright : theme::palette().accent);
            if (reroute_r >= 4) {
                ui.disk(px, py, std::max(1, reroute_r - 3), theme::palette().accent_soft);
            }
        }
    }

    // 框选矩形。
    if (session_.box_selecting_ && session_.box_select_moved_) {
        const int bx0 = std::clamp(std::min(session_.box_select_x0_, session_.box_select_x1_), canvas_x, canvas_x + canvas_w);
        const int bx1 = std::clamp(std::max(session_.box_select_x0_, session_.box_select_x1_), canvas_x, canvas_x + canvas_w);
        const int by0 = std::clamp(std::min(session_.box_select_y0_, session_.box_select_y1_), canvas_y, canvas_y + canvas_h);
        const int by1 = std::clamp(std::max(session_.box_select_y0_, session_.box_select_y1_), canvas_y, canvas_y + canvas_h);
        if (bx1 > bx0 && by1 > by0) {
            ui.fill(bx0, by0, bx1 - bx0, by1 - by0, core::rgba(255, 190, 60, 34));
            ui.stroke(bx0, by0, bx1 - bx0, by1 - by0, core::rgba(255, 208, 120, 220));
        }
    }

    // 拖动节点时的对齐与等间距辅助线。
    if (session_.drag_guide_v_ || session_.drag_guide_h_ || !session_.spacing_guides_.empty()) {
        const core::Rgba guide_line = core::rgba(255, 208, 120, 200);
        const core::Rgba guide_glow = core::rgba(255, 208, 120, 46);
        if (session_.drag_guide_v_) {
            const int gx = screenX(session_.drag_guide_x_);
            if (gx >= canvas_x && gx < canvas_x + canvas_w) {
                ui.fill(gx - 1, canvas_y, 3, canvas_h, guide_glow);
                ui.fill(gx, canvas_y, 1, canvas_h, guide_line);
            }
        }
        if (session_.drag_guide_h_) {
            const int gy = screenY(session_.drag_guide_y_);
            if (gy >= canvas_y && gy < canvas_y + canvas_h) {
                ui.fill(canvas_x, gy - 1, canvas_w, 3, guide_glow);
                ui.fill(canvas_x, gy, canvas_w, 1, guide_line);
            }
        }
        for (const SpacingGuideLine& guide : session_.spacing_guides_) {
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
    if (session_.inline_edit_node_ >= 0 && workbench_.canEditGraph() && inline_rect.w > 0) {
        if (core::MaterialNode* node = core::findMaterialNode(session_.material_, session_.inline_edit_node_)) {
            if (inline_in_node) {
                float value = node->value.x;
                if (ui.numberField(kIdInlineField, inline_rect.x, inline_rect.y, inline_rect.w, &value, 0.0f, 20.0f)) {
                    node->value = core::Vec4(value, value, value, 1.0f);
                    workbench_.commitMaterial(false);
                }
                const core::MouseState& inline_mouse = ctx_.input.mouse;
                const bool inside_field = inline_mouse.x >= inline_rect.x &&
                                          inline_mouse.x < inline_rect.x + inline_rect.w &&
                                          inline_mouse.y >= inline_rect.y &&
                                          inline_mouse.y < inline_rect.y + inline_rect.h;
                const bool close_key = ctx_.input.key_pressed[0x0D] || ctx_.input.key_pressed[0x1B];
                if ((inline_mouse.left_pressed && !inline_mouse.double_click && !inside_field) || close_key) {
                    session_.inline_edit_node_ = -1;
                    session_.inline_color_node_ = -1;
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
                float rgb[3] = {session_.inline_color_.x, session_.inline_color_.y, session_.inline_color_.z};
                const int fw = (iw - 12) / 3;
                bool changed = false;
                for (int i = 0; i < 3; ++i) {
                    if (ui.numberField(kIdInlineField + i, ix + i * (fw + 6), iy, fw, &rgb[i], 0.0f, 1.0f)) {
                        changed = true;
                    }
                }
                if (changed) {
                    session_.inline_color_ = core::Vec3(rgb[0], rgb[1], rgb[2]);
                    node->value = core::Vec4(rgb[0], rgb[1], rgb[2], 1.0f);
                    session_.inline_color_node_ = node->id;
                    workbench_.commitMaterial(false);
                }
                if (ui.colorPicker(kIdInlineColor, ix, iy + 24, 96, 20, &session_.inline_color_)) {
                    node->value = core::Vec4(session_.inline_color_.x, session_.inline_color_.y, session_.inline_color_.z, 1.0f);
                    session_.inline_color_node_ = node->id;
                    workbench_.commitMaterial(false);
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
                    workbench_.commitMaterial(false);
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
                    workbench_.commitMaterial(false);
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
                    workbench_.commitMaterial(false);
                }
            } else if (inline_prop == core::MaterialNodePropertyKind::ChannelIndex) {
                float channel = node->channel;
                if (ui.numberField(kIdInlineField, ix, iy, iw, &channel, 0.0f, 3.0f)) {
                    node->channel = std::round(channel);
                    workbench_.commitMaterial(false);
                }
            }
            }
        }
    }

    // 拖动未连接接口松手后弹出的“选择节点类型”菜单。
    if (session_.link_menu_open_) {
        const std::vector<std::string> menu_types = compatibleNodeTypesForPin(session_.link_from_output_);
        if (!menu_types.empty()) {
            const int menu_w = 180;
            const int item_h = 22;
            const int menu_h = static_cast<int>(menu_types.size()) * (item_h + 2) + 8;
            const int mx = std::clamp(session_.link_menu_x_, canvas_x + 4,
                                      std::max(canvas_x + 4, canvas_x + canvas_w - menu_w - 4));
            const int my = std::clamp(session_.link_menu_y_, canvas_y + 4,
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
                    const int new_id = workbench_.nextNodeId();
                    core::MaterialNode new_node = makeMaterialNode(type.c_str(), new_id, session_.link_create_x_, session_.link_create_y_);
                    session_.material_.graph.nodes.push_back(new_node);
                    if (session_.link_from_output_) {
                        if (core::materialNodeInputCount(type) > 0) {
                            core::MaterialLink link;
                            link.from_node = session_.link_from_node_;
                            link.from_pin = session_.link_from_pin_;
                            link.to_node = new_id;
                            link.to_pin = 0;
                            session_.material_.graph.links.push_back(link);
                        }
                    } else if (core::materialNodeOutputCount(type) > 0) {
                        session_.material_.graph.links.erase(
                            std::remove_if(session_.material_.graph.links.begin(), session_.material_.graph.links.end(),
                                           [&](const core::MaterialLink& link) {
                                               return link.to_node == session_.link_from_node_ && link.to_pin == session_.link_from_pin_;
                                           }),
                            session_.material_.graph.links.end());
                        core::MaterialLink link;
                        link.from_node = new_id;
                        link.from_pin = 0;
                        link.to_node = session_.link_from_node_;
                        link.to_pin = session_.link_from_pin_;
                        session_.material_.graph.links.push_back(link);
                    }
                    workbench_.selectSingleNode(new_id);
                    session_.linking_ = false;
                    session_.link_press_active_ = false;
                    session_.link_dragging_ = false;
                    session_.link_menu_open_ = false;
                    clearInlineEdit();
                    workbench_.commitMaterial(false);
                    break;
                }
            }
        }
    }
    // 节点图右键菜单：空白处弹出“添加”及其分类子菜单，节点上弹出删除/移除全部连接。
    if (session_.context_menu_open_) {
        const core::MouseState& menu_mouse = ctx_.input.mouse;
        const int menu_w = 168;
        const int item_h = 26;
        const int pad = 6;
        const bool on_node = session_.context_menu_node_ >= 0;
        const int item_count = on_node ? 2 : 1;
        const int menu_h = pad * 2 + item_count * item_h + (item_count - 1) * 2;
        const int mx = std::clamp(session_.context_menu_x_, canvas_x + 4,
                                  std::max(canvas_x + 4, canvas_x + canvas_w - menu_w - 4));
        const int my = std::clamp(session_.context_menu_y_, canvas_y + 4,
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
            const std::string query = lowerAsciiText(session_.context_search_);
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
                session_.context_submenu_open_ = true;
            } else if (session_.context_submenu_open_ && !in_rect(menu_rect, menu_mouse.x, menu_mouse.y) &&
                       !in_rect(sub_rect, menu_mouse.x, menu_mouse.y)) {
                session_.context_submenu_open_ = false;
                ctx_.ui.cancelEditing();
            }
        } else {
            session_.context_submenu_open_ = false;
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
                session_.context_submenu_open_ = true;
            }
            ui.text(mx + menu_w - 18, item_y + 4, ">", theme::palette().text_dim, 12, false);
            if (session_.context_submenu_open_) {
                drawMenuPanel(sub_rect);
                const int search_x = sub_x + sub_pad;
                const int search_y = sub_y + sub_pad;
                const int search_w = sub_w - sub_pad * 2;
                ui.textField(kIdContextSearch, search_x, search_y, search_w, sub_search_h, &session_.context_search_);
                if (session_.context_search_.empty()) {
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
                                    workbench_.addNodeOfType(sub_types[i].c_str(), session_.context_create_x_, session_.context_create_y_);
                                    close_menu = true;
                                }
                            }
                            cursor_y += sub_item_h;
                        }
                    }
                }
            }
            if (menu_mouse.left_pressed && !in_rect(menu_rect, menu_mouse.x, menu_mouse.y) &&
                !(session_.context_submenu_open_ && in_rect(sub_rect, menu_mouse.x, menu_mouse.y))) {
                close_menu = true;
            }
        } else {
            const int item0_y = my + pad;
            const int item1_y = item0_y + item_h + 2;
            if (ui.button(kIdContextDelete, mx + pad, item0_y, menu_w - pad * 2, item_h,
                          pick("删除节点", "Delete Node"), false)) {
                workbench_.deleteNode(session_.context_menu_node_);
                close_menu = true;
            }
            if (ui.button(kIdContextRemoveLinks, mx + pad, item1_y, menu_w - pad * 2, item_h,
                          pick("移除节点所有连接", "Remove All Links"), false)) {
                workbench_.removeNodeLinks(session_.context_menu_node_);
                close_menu = true;
            }
            if (menu_mouse.left_pressed && !in_rect(menu_rect, menu_mouse.x, menu_mouse.y)) close_menu = true;
        }
        if (close_menu) {
            session_.context_menu_open_ = false;
            session_.context_submenu_open_ = false;
            session_.context_menu_node_ = -1;
            session_.context_search_.clear();
            ctx_.ui.cancelEditing();
        }
    }
    ui.stroke(canvas_x, canvas_y, canvas_w, canvas_h, theme::palette().panel_border);
}



void MaterialEditorNodeGraphCanvasView::inputSelf(core::Ui& ui) {
    handleNodeGraphInput(ui);
    drawSelf(ui);
}

void MaterialEditorNodeGraphCanvasView::collectNodeGraphLayout(MaterialEditorSession::NodeGraphLayout* out) {
    if (!out) return;
    out->pins.clear();
    out->boxes.clear();
    out->reroutes.clear();
    const int canvas_x = x();
    const int canvas_y = y();
    auto screenX = [&](float gx) { return canvas_x + 8 + static_cast<int>(session_.pan_x_ + gx * session_.zoom_); };
    auto screenY = [&](float gy) { return canvas_y + 8 + static_cast<int>(session_.pan_y_ + gy * session_.zoom_); };
    for (const core::MaterialNode& node : session_.material_.graph.nodes) {
        const int nx = screenX(node.x);
        const int ny = screenY(node.y);
        const int nw = static_cast<int>(nodeWidth() * session_.zoom_);
        const int nh = static_cast<int>(nodeHeight(node) * session_.zoom_);
        out->boxes.push_back(NodeBox{node.id, nx, ny, nw, nh});
        const int pin_spacing = nodePinSpacing(node.type);
        const int pin_top = static_cast<int>(34 * session_.zoom_) + static_cast<int>(pin_spacing * 0.5f * session_.zoom_);
        const int in_count = core::materialNodeInputCount(node.type);
        for (int i = 0; i < in_count; ++i) {
            out->pins.push_back(
                PinHit{node.id, i, false, nx, ny + pin_top + i * static_cast<int>(pin_spacing * session_.zoom_)});
        }
        const int out_count = core::materialNodeOutputCount(node.type);
        for (int i = 0; i < out_count; ++i) {
            out->pins.push_back(
                PinHit{node.id, i, true, nx + nw, ny + pin_top + i * static_cast<int>(pin_spacing * session_.zoom_)});
        }
    }
    for (size_t li = 0; li < session_.material_.graph.links.size(); ++li) {
        const core::MaterialLink& link = session_.material_.graph.links[li];
        for (size_t pi = 0; pi < link.points.size(); ++pi) {
            out->reroutes.push_back(RerouteHit{static_cast<int>(li), static_cast<int>(pi),
                                               screenX(link.points[pi].x), screenY(link.points[pi].y)});
        }
    }
}



void MaterialEditorNodeGraphCanvasView::handleNodeGraphInput(core::Ui& ui) {
    const int toolbar_h = 34;
    const WorkbenchRect r{x() - 1, y() - toolbar_h, width() + 2, height() + toolbar_h + 1};
    const int canvas_x = x();
    const int canvas_y = y();
    const int canvas_w = width();
    const int canvas_h = height();
    if (canvas_w <= 10 || canvas_h <= 10) return;

    const core::MouseState& mouse = ctx_.input.mouse;
    const bool over_canvas = mouse.x >= canvas_x && mouse.y >= canvas_y && mouse.x < canvas_x + canvas_w &&
                             mouse.y < canvas_y + canvas_h && !ctx_.ui.popupOpen();
    // 右键：按住拖动画布平移，按下后未移动便松手则弹出节点图右键菜单。
    if (mouse.right_pressed) {
        if (session_.context_menu_open_) {
            session_.context_menu_open_ = false;
            session_.context_submenu_open_ = false;
            session_.context_menu_node_ = -1;
            session_.context_search_.clear();
            ctx_.ui.cancelEditing();
        }
        session_.right_pan_candidate_ = over_canvas;
        session_.right_pan_dragging_ = false;
        session_.right_menu_pending_ = false;
        session_.right_press_x_ = mouse.x;
        session_.right_press_y_ = mouse.y;
    }
    if (session_.right_pan_candidate_ && mouse.right) {
        if (!session_.right_pan_dragging_ &&
            (std::abs(mouse.x - session_.right_press_x_) > 4 || std::abs(mouse.y - session_.right_press_y_) > 4)) {
            session_.right_pan_dragging_ = true;
        }
        if (session_.right_pan_dragging_ && over_canvas) {
            session_.pan_x_ += static_cast<float>(mouse.delta_x);
            session_.pan_y_ += static_cast<float>(mouse.delta_y);
        }
    }
    if (session_.right_pan_candidate_ && !mouse.right) {
        if (!session_.right_pan_dragging_ && over_canvas && workbench_.canEditGraph()) session_.right_menu_pending_ = true;
        session_.right_pan_candidate_ = false;
        session_.right_pan_dragging_ = false;
    }
    auto screenX = [&](float gx) { return canvas_x + 8 + static_cast<int>(session_.pan_x_ + gx * session_.zoom_); };
    auto screenY = [&](float gy) { return canvas_y + 8 + static_cast<int>(session_.pan_y_ + gy * session_.zoom_); };
    auto graphX = [&](int sx) { return (static_cast<float>(sx) - canvas_x - 8 - session_.pan_x_) / session_.zoom_; };
    auto graphY = [&](int sy) { return (static_cast<float>(sy) - canvas_y - 8 - session_.pan_y_) / session_.zoom_; };

    NodeGraphLayout layout;
    collectNodeGraphLayout(&layout);
    std::vector<PinHit>& pins = layout.pins;
    std::vector<NodeBox>& boxes = layout.boxes;
    std::vector<RerouteHit>& reroutes = layout.reroutes;

    if (session_.right_menu_pending_) {
        session_.right_menu_pending_ = false;
        session_.context_menu_open_ = true;
        session_.context_submenu_open_ = false;
        session_.context_search_.clear();
        session_.context_menu_x_ = session_.right_press_x_;
        session_.context_menu_y_ = session_.right_press_y_;
        session_.context_menu_node_ = -1;
        const int tag_extra = std::max(14, static_cast<int>(18.0f * session_.zoom_));
        for (const NodeBox& box : boxes) {
            if (session_.right_press_x_ >= box.x && session_.right_press_x_ < box.x + box.w && session_.right_press_y_ >= box.y - tag_extra &&
                session_.right_press_y_ < box.y + box.h) {
                session_.context_menu_node_ = box.id;
                break;
            }
        }
        session_.context_create_x_ = graphX(session_.right_press_x_) - 20.0f;
        session_.context_create_y_ = graphY(session_.right_press_y_) - 16.0f;
        session_.drag_node_ = -1;
        session_.box_selecting_ = false;
        session_.box_select_base_.clear();
        session_.linking_ = false;
        session_.link_press_active_ = false;
        session_.link_dragging_ = false;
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
        if (link_index >= session_.material_.graph.links.size()) return false;
        const core::MaterialLink& link = session_.material_.graph.links[link_index];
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
        session_.material_.graph.links.erase(
            std::remove_if(session_.material_.graph.links.begin(), session_.material_.graph.links.end(),
                           [&](const core::MaterialLink& link) {
                               return link.to_node == to_node && link.to_pin == to_pin;
                           }),
            session_.material_.graph.links.end());
        core::MaterialLink link;
        link.from_node = from_node;
        link.from_pin = from_pin;
        link.to_node = to_node;
        link.to_pin = to_pin;
        session_.material_.graph.links.push_back(link);
        workbench_.commitMaterial(false);
    };
    auto inputConnected = [&](int node_id, int pin) {
        for (const core::MaterialLink& link : session_.material_.graph.links) {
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
            const int inset = std::max(3, static_cast<int>(5.0f * session_.zoom_));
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
    if (session_.inline_edit_node_ >= 0 && workbench_.canEditGraph()) {
        const core::MaterialNode* inline_node = core::findMaterialNode(session_.material_, session_.inline_edit_node_);
        int iw = 0, ih = 0;
        const core::MaterialNodePropertyKind inline_kind =
            inline_node ? core::materialNodePropertyKind(inline_node->type) : core::MaterialNodePropertyKind::None;
        if (inline_node && inline_kind == core::MaterialNodePropertyKind::Float &&
            inline_node->type == "const_float") {
            // 常量数值节点：直接在节点头部数字位置编辑，不弹独立面板。
            if (inNodeFloatRect(session_.inline_edit_node_, &inline_rect)) {
                inline_in_node = true;
            } else {
                session_.inline_edit_node_ = -1;
            }
        } else if (inline_node && inlineEditorSize(inline_node->type, &iw, &ih)) {
            for (const NodeBox& box : boxes) {
                if (box.id != session_.inline_edit_node_) continue;
                int ix = box.x;
                int iy = box.y + box.h + 8;
                ix = std::clamp(ix, canvas_x + 4, std::max(canvas_x + 4, canvas_x + canvas_w - iw - 4));
                iy = std::clamp(iy, canvas_y + 4, std::max(canvas_y + 4, canvas_y + canvas_h - ih - 4));
                inline_rect = WorkbenchRect{ix, iy, iw, ih};
                break;
            }
            if (inline_rect.w == 0) session_.inline_edit_node_ = -1;
        } else {
            session_.inline_edit_node_ = -1;
        }
    }
    auto clearInlineEdit = [&]() {
        if (inline_in_node) return;  // 节点内数值编辑在绘制阶段提交并收起，避免丢失未提交输入
        session_.inline_edit_node_ = -1;
        session_.inline_color_node_ = -1;
    };
    const bool over_inline_editor = inline_rect.w > 0 && mouse.x >= inline_rect.x &&
                                    mouse.x < inline_rect.x + inline_rect.w && mouse.y >= inline_rect.y &&
                                    mouse.y < inline_rect.y + inline_rect.h;
    struct SpacingNodeBox {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };
    session_.spacing_guides_.clear();

    std::vector<std::string> link_menu_types;
    WorkbenchRect link_menu_rect{0, 0, 0, 0};
    if (session_.link_menu_open_) {
        link_menu_types = compatibleNodeTypesForPin(session_.link_from_output_);
        if (!link_menu_types.empty()) {
            const int menu_w = 180;
            const int item_h = 22;
            const int menu_h = static_cast<int>(link_menu_types.size()) * (item_h + 2) + 8;
            const int mx = std::clamp(session_.link_menu_x_, canvas_x + 4,
                                      std::max(canvas_x + 4, canvas_x + canvas_w - menu_w - 4));
            const int my = std::clamp(session_.link_menu_y_, canvas_y + 4,
                                      std::max(canvas_y + 4, canvas_y + canvas_h - menu_h - 4));
            link_menu_rect = WorkbenchRect{mx, my, menu_w, menu_h};
        } else {
            session_.link_menu_open_ = false;
            session_.linking_ = false;
        }
    }
    const bool hover_active = over_canvas && !session_.read_only_;
    const int type_tag_extra = std::max(14, static_cast<int>(18.0f * session_.zoom_));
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
    if (session_.linking_ && session_.link_press_active_ && mouse.left) {
        const float dx = static_cast<float>(mouse.x) - session_.link_press_x_;
        const float dy = static_cast<float>(mouse.y) - session_.link_press_y_;
        if (dx * dx + dy * dy > 36.0f) session_.link_dragging_ = true;
    }
    // 拖动接口松手：落在相反类型接口上直接连线；落在空白处弹出可选节点类型菜单。
    if (session_.link_press_active_ && !session_.link_menu_open_ && (mouse.left_released || !mouse.left)) {
        const bool was_dragging = session_.link_dragging_;
        session_.link_press_active_ = false;
        session_.link_dragging_ = false;
        if (was_dragging) {
            if (over_canvas && hover_pin && hover_pin->output != session_.link_from_output_) {
                if (session_.link_from_output_) {
                    connectPins(session_.link_from_node_, session_.link_from_pin_, hover_pin->node_id, hover_pin->pin);
                } else {
                    connectPins(hover_pin->node_id, hover_pin->pin, session_.link_from_node_, session_.link_from_pin_);
                }
                session_.linking_ = false;
            } else if (over_canvas && !over_inline_editor) {
                session_.link_menu_open_ = true;
                session_.link_menu_x_ = mouse.x;
                session_.link_menu_y_ = mouse.y;
                session_.link_create_x_ = graphX(mouse.x) - 20.0f;
                session_.link_create_y_ = graphY(mouse.y) - 16.0f;
            } else {
                session_.linking_ = false;
            }
        } else if (!session_.link_from_output_) {
            session_.linking_ = false;
        }
    }

    std::vector<core::Vec2> anchors;
    if (hover_active) {
        if (session_.context_menu_open_) {
            // 右键菜单打开时屏蔽画布拖动/连线交互，菜单项在下方绘制阶段响应。
            session_.drag_node_ = -1;
            session_.drag_reroute_link_ = -1;
            session_.drag_reroute_point_ = -1;
            session_.linking_ = false;
            session_.link_press_active_ = false;
            session_.link_dragging_ = false;
        } else if (session_.link_menu_open_) {
            const bool inside_menu = link_menu_rect.w > 0 && mouse.x >= link_menu_rect.x &&
                                     mouse.x < link_menu_rect.x + link_menu_rect.w && mouse.y >= link_menu_rect.y &&
                                     mouse.y < link_menu_rect.y + link_menu_rect.h;
            if ((mouse.left_pressed && !inside_menu) || mouse.right_pressed) {
                session_.link_menu_open_ = false;
                session_.linking_ = false;
                session_.link_press_active_ = false;
                session_.link_dragging_ = false;
            }
        } else if (over_inline_editor) {
            // 内联编辑器区域内的点击交给其控件处理。
            if (mouse.left_pressed) {
                session_.link_press_active_ = false;
                session_.link_dragging_ = false;
            }
        } else {
            auto eraseReroute = [&](int link_index, int point_index) {
                if (link_index < 0 || link_index >= static_cast<int>(session_.material_.graph.links.size())) return;
                auto& points = session_.material_.graph.links[static_cast<size_t>(link_index)].points;
                if (point_index < 0 || point_index >= static_cast<int>(points.size())) return;
                points.erase(points.begin() + point_index);
                workbench_.commitMaterial(false);
            };
            if (mouse.double_click && hover_box) {
                // 双击节点：常量数值节点直接在节点内数字处编辑，其余节点打开内联面板。
                workbench_.selectSingleNode(hover_box->id);
                session_.box_selecting_ = false;
                if (workbench_.canEditGraph()) {
                    session_.inline_edit_node_ = hover_box->id;
                    session_.inline_color_node_ = hover_box->id;
                    inline_in_node = false;
                    if (const core::MaterialNode* node = core::findMaterialNode(session_.material_, hover_box->id)) {
                        session_.inline_color_ = core::Vec3(node->value.x, node->value.y, node->value.z);
                        if (node->type == "const_float") {
                            inline_in_node = inNodeFloatRect(hover_box->id, &inline_rect);
                        }
                    }
                }
                session_.drag_node_ = -1;
                session_.drag_reroute_link_ = -1;
                session_.drag_reroute_point_ = -1;
                session_.linking_ = false;
                session_.link_press_active_ = false;
                session_.link_dragging_ = false;
            } else if (hover_reroute && mouse.middle && workbench_.canEditGraph()) {
                eraseReroute(hover_reroute->link_index, hover_reroute->point_index);
                hover_reroute = nullptr;
            } else if (mouse.double_click && hover_reroute && workbench_.canEditGraph()) {
                eraseReroute(hover_reroute->link_index, hover_reroute->point_index);
                hover_reroute = nullptr;
            } else if (mouse.left_pressed && hover_pin && workbench_.canEditGraph()) {
                clearInlineEdit();
                if (hover_pin->output) {
                    session_.linking_ = true;
                    session_.link_from_output_ = true;
                    session_.link_from_node_ = hover_pin->node_id;
                    session_.link_from_pin_ = hover_pin->pin;
                    session_.link_press_active_ = true;
                    session_.link_dragging_ = false;
                    session_.link_press_x_ = static_cast<float>(mouse.x);
                    session_.link_press_y_ = static_cast<float>(mouse.y);
                    session_.link_menu_open_ = false;
                    session_.drag_node_ = -1;
                    session_.drag_reroute_link_ = -1;
                    session_.drag_reroute_point_ = -1;
                } else if (session_.linking_ && session_.link_from_output_) {
                    connectPins(session_.link_from_node_, session_.link_from_pin_, hover_pin->node_id, hover_pin->pin);
                    session_.linking_ = false;
                    session_.link_press_active_ = false;
                    session_.link_dragging_ = false;
                } else if (!inputConnected(hover_pin->node_id, hover_pin->pin)) {
                    session_.linking_ = true;
                    session_.link_from_output_ = false;
                    session_.link_from_node_ = hover_pin->node_id;
                    session_.link_from_pin_ = hover_pin->pin;
                    session_.link_press_active_ = true;
                    session_.link_dragging_ = false;
                    session_.link_press_x_ = static_cast<float>(mouse.x);
                    session_.link_press_y_ = static_cast<float>(mouse.y);
                    session_.link_menu_open_ = false;
                    session_.drag_node_ = -1;
                    session_.drag_reroute_link_ = -1;
                    session_.drag_reroute_point_ = -1;
                }
            } else if (mouse.left_pressed && hover_reroute && workbench_.canEditGraph()) {
                workbench_.clearNodeSelection();
                session_.drag_node_ = -1;
                session_.drag_reroute_link_ = hover_reroute->link_index;
                session_.drag_reroute_point_ = hover_reroute->point_index;
                session_.drag_reroute_last_x_ = static_cast<float>(mouse.x);
                session_.drag_reroute_last_y_ = static_cast<float>(mouse.y);
                session_.linking_ = false;
                session_.link_press_active_ = false;
                session_.link_dragging_ = false;
                clearInlineEdit();
            } else if (mouse.left_pressed && hover_box) {
                const bool additive = ctx_.input.ctrl || ctx_.input.shift;
                if (additive) {
                    if (!workbench_.isNodeSelected(hover_box->id)) session_.selected_nodes_.push_back(hover_box->id);
                    session_.selected_node_ = hover_box->id;
                } else if (!workbench_.isNodeSelected(hover_box->id)) {
                    workbench_.selectSingleNode(hover_box->id);
                } else {
                    // 保持当前多选组，便于直接拖动任一已选节点整体移动。
                    session_.selected_node_ = hover_box->id;
                }
                if (!workbench_.isNodeSelected(hover_box->id)) workbench_.selectSingleNode(hover_box->id);
                session_.drag_node_ = workbench_.canEditGraph() ? hover_box->id : -1;
                session_.drag_group_ = session_.selected_nodes_.size() > 1;
                session_.box_selecting_ = false;
                session_.drag_node_moved_ = false;
                session_.drag_last_x_ = static_cast<float>(mouse.x);
                session_.drag_last_y_ = static_cast<float>(mouse.y);
                session_.drag_reroute_link_ = -1;
                session_.drag_reroute_point_ = -1;
                session_.linking_ = false;
                session_.link_press_active_ = false;
                session_.link_dragging_ = false;
                if (session_.inline_edit_node_ != hover_box->id) clearInlineEdit();
            } else if (mouse.double_click && !hover_pin && !hover_reroute && !hover_box) {
                // 双击连线：找到最近的曲线段并在点击位置插入中继点。
                int best_link = -1;
                int best_segment = 0;
                float best_t = 0.5f;
                float best_dist2 = 12.0f * 12.0f;
                for (size_t li = 0; li < session_.material_.graph.links.size(); ++li) {
                    if (!linkAnchors(li, &anchors) || anchors.size() < 2) continue;
                    for (size_t si = 0; si + 1 < anchors.size(); ++si) {
                        const core::Vec2 a = anchors[si];
                        const core::Vec2 b = anchors[si + 1];
                        const float handle = bezierHandle(a.x, a.y, b.x, b.y, session_.zoom_);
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
                if (best_link >= 0 && workbench_.canEditGraph()) {
                    core::MaterialLink& link = session_.material_.graph.links[static_cast<size_t>(best_link)];
                    const int insert_index = std::clamp(best_segment + (best_t > 0.5f ? 1 : 0), 0,
                                                        static_cast<int>(link.points.size()));
                    link.points.insert(link.points.begin() + insert_index,
                                       core::Vec2{graphX(mouse.x), graphY(mouse.y)});
                    workbench_.clearNodeSelection();
                    session_.linking_ = false;
                    workbench_.commitMaterial(false);
                } else {
                    workbench_.clearNodeSelection();
                    session_.linking_ = false;
                }
                clearInlineEdit();
            } else if (mouse.left_pressed) {
                // 左键拖动画布空白区域开始框选节点；按住 Ctrl/Shift 可追加框选。
                session_.linking_ = false;
                session_.link_press_active_ = false;
                session_.link_dragging_ = false;
                clearInlineEdit();
                if (!(ctx_.input.ctrl || ctx_.input.shift)) workbench_.clearNodeSelection();
                session_.box_selecting_ = true;
                session_.box_select_moved_ = false;
                session_.box_select_x0_ = session_.box_select_x1_ = mouse.x;
                session_.box_select_y0_ = session_.box_select_y1_ = mouse.y;
                session_.box_select_base_ = session_.selected_nodes_;
            }
            if (session_.box_selecting_) {
                if (!mouse.left) {
                    session_.box_selecting_ = false;
                    session_.box_select_base_.clear();
                } else {
                    session_.box_select_x1_ = mouse.x;
                    session_.box_select_y1_ = mouse.y;
                    if (std::abs(session_.box_select_x1_ - session_.box_select_x0_) > 3 ||
                        std::abs(session_.box_select_y1_ - session_.box_select_y0_) > 3) {
                        session_.box_select_moved_ = true;
                    }
                    if (session_.box_select_moved_) {
                        const int sel_left = std::clamp(std::min(session_.box_select_x0_, session_.box_select_x1_), canvas_x, canvas_x + canvas_w);
                        const int sel_right = std::clamp(std::max(session_.box_select_x0_, session_.box_select_x1_), canvas_x, canvas_x + canvas_w);
                        const int sel_top = std::clamp(std::min(session_.box_select_y0_, session_.box_select_y1_), canvas_y, canvas_y + canvas_h);
                        const int sel_bottom = std::clamp(std::max(session_.box_select_y0_, session_.box_select_y1_), canvas_y, canvas_y + canvas_h);
                        session_.selected_nodes_ = session_.box_select_base_;
                        session_.selected_node_ = session_.selected_nodes_.empty() ? -1 : session_.selected_nodes_.back();
                        for (const NodeBox& box : boxes) {
                            if (box.x < sel_right && box.x + box.w > sel_left && box.y < sel_bottom &&
                                box.y + box.h > sel_top) {
                                if (!workbench_.isNodeSelected(box.id)) session_.selected_nodes_.push_back(box.id);
                                session_.selected_node_ = box.id;
                            }
                        }
                    }
                }
            }
            if (!mouse.left) {
                if (session_.drag_reroute_link_ >= 0 && session_.drag_reroute_point_ >= 0 && session_.dirty_) workbench_.commitMaterial(false);
                session_.drag_reroute_link_ = -1;
                session_.drag_reroute_point_ = -1;
            } else if (session_.drag_reroute_link_ >= 0 && session_.drag_reroute_point_ >= 0 &&
                       session_.drag_reroute_link_ < static_cast<int>(session_.material_.graph.links.size())) {
                core::MaterialLink& link = session_.material_.graph.links[static_cast<size_t>(session_.drag_reroute_link_)];
                if (session_.drag_reroute_point_ < static_cast<int>(link.points.size())) {
                    core::Vec2& point = link.points[static_cast<size_t>(session_.drag_reroute_point_)];
                    const float dx = (static_cast<float>(mouse.x) - session_.drag_reroute_last_x_) / session_.zoom_;
                    const float dy = (static_cast<float>(mouse.y) - session_.drag_reroute_last_y_) / session_.zoom_;
                    if (dx != 0.0f || dy != 0.0f) {
                        point.x += dx;
                        point.y += dy;
                        session_.drag_reroute_last_x_ = static_cast<float>(mouse.x);
                        session_.drag_reroute_last_y_ = static_cast<float>(mouse.y);
                        session_.dirty_ = true;
                    }
                }
            }
            if (session_.drag_node_ >= 0 && mouse.left) {
                if (core::MaterialNode* node = core::findMaterialNode(session_.material_, session_.drag_node_)) {
                    auto moveSelectedNodes = [&](float mx, float my) {
                        if (session_.selected_nodes_.empty()) {
                            node->x += mx;
                            node->y += my;
                            return;
                        }
                        for (int id : session_.selected_nodes_) {
                            if (core::MaterialNode* selected = core::findMaterialNode(session_.material_, id)) {
                                selected->x += mx;
                                selected->y += my;
                            }
                        }
                        if (!workbench_.isNodeSelected(session_.drag_node_)) {
                            // 容错：拖动节点必须始终属于选择集合。
                            node->x += mx;
                            node->y += my;
                        }
                    };
                    const float dx = (static_cast<float>(mouse.x) - session_.drag_last_x_) / session_.zoom_;
                    const float dy = (static_cast<float>(mouse.y) - session_.drag_last_y_) / session_.zoom_;
                    if (dx != 0.0f || dy != 0.0f) {
                        moveSelectedNodes(dx, dy);
                        session_.drag_last_x_ = static_cast<float>(mouse.x);
                        session_.drag_last_y_ = static_cast<float>(mouse.y);
                        session_.drag_node_moved_ = true;
                        session_.dirty_ = true;
                    }
                    // 与其他节点做左/中/右、上/中/下对齐检测并吸附，同时记录辅助线位置。
                    session_.drag_guide_v_ = false;
                    session_.drag_guide_h_ = false;
                    if (session_.drag_node_moved_) {
                        const float own_w = static_cast<float>(nodeWidth());
                        const float own_h = static_cast<float>(nodeHeight(*node));
                        const float snap_dist = 4.0f / session_.zoom_;
                        const float hint_dist = 12.0f / session_.zoom_;
                        // 仅与屏幕距离较近的节点做对齐匹配，避免远距离节点产生跨图辅助线。
                        const float near_range = 200.0f / std::clamp(session_.zoom_, 0.25f, 2.0f);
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
                        for (const core::MaterialNode& other : session_.material_.graph.nodes) {
                            if (other.id == node->id || workbench_.isNodeSelected(other.id)) continue;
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
                            session_.drag_guide_v_ = true;
                            session_.drag_guide_x_ = best_x_guide;
                        }
                        if (best_y_dist <= hint_dist) {
                            if (y_edge_snapped) moveSelectedNodes(0.0f, best_y_shift);
                            session_.drag_guide_h_ = true;
                            session_.drag_guide_y_ = best_y_guide;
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
                            for (const core::MaterialNode& other : session_.material_.graph.nodes) {
                                if (other.id == node->id || workbench_.isNodeSelected(other.id)) continue;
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
                                session_.drag_guide_v_ = false;
                                for (const SpacingGuideLine& guide : best_guides) session_.spacing_guides_.push_back(guide);
                            }
                        }
                        // 纵向等间距：同一列相邻节点之间的间隔匹配或居中。
                        if (!y_edge_snapped) {
                            std::vector<SpacingNodeBox> column;
                            for (const core::MaterialNode& other : session_.material_.graph.nodes) {
                                if (other.id == node->id || workbench_.isNodeSelected(other.id)) continue;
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
                                session_.drag_guide_h_ = false;
                                for (const SpacingGuideLine& guide : best_guides) session_.spacing_guides_.push_back(guide);
                            }
                        }
                    }
                }
            } else if (session_.drag_node_ < 0) {
                session_.drag_guide_v_ = false;
                session_.drag_guide_h_ = false;
            }
            if (!mouse.left) {
                const int clicked_node = session_.drag_node_;
                const bool clicked_only = session_.drag_node_ >= 0 && !session_.drag_node_moved_;
                if (session_.drag_node_ >= 0 && session_.dirty_) workbench_.commitMaterial(false);
                session_.drag_node_ = -1;
                session_.drag_group_ = false;
                session_.drag_guide_v_ = false;
                session_.drag_guide_h_ = false;
                if (clicked_only && clicked_node >= 0 && workbench_.canEditGraph()) {
                    if (core::MaterialNode* node = core::findMaterialNode(session_.material_, clicked_node)) {
                        if (core::materialNodePropertyKind(node->type) == core::MaterialNodePropertyKind::Color) {
                            // 单击 RGB 颜色节点直接打开调色盘。
                            session_.inline_color_ = core::Vec3(node->value.x, node->value.y, node->value.z);
                            session_.color_palette_node_ = node->id;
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
                            ui.openPalette(kIdNodePalette, anchor_x, anchor_y, &session_.inline_color_);
                        }
                    }
                }
            }
        }
    }
}



void MaterialEditorViewportOverlayView::drawSelf(core::Ui& ui) {
    const char* labels[3] = {pick("球体", "Sphere"), pick("立方体", "Cube"), pick("圆柱", "Cylinder")};
    const int bx = x() + 10;
    const int by = y() + 10;
    const int bw = 58;
    const int gap = 4;
    for (int i = 0; i < 3; ++i) {
        const int rx = bx + i * (bw + gap);
        if (ui.button(kIdShape + i, rx, by, bw, 24, labels[i], session_.preview_shape_ == i)) {
            session_.preview_shape_ = i;
        }
    }
    ui.stroke(x(), y(), width(), height(), theme::palette().panel_border);
}

void MaterialEditorSplitterView::drawSelf(core::Ui& ui) {
    const core::MouseState& mouse = ctx_.input.mouse;
    const bool splitter_hot =
        session_.resizing_splitter_ ||
        (mouse.x >= x() - 2 && mouse.x < x() + width() + 2 && mouse.y >= y() && mouse.y < y() + height());
    ui.fill(x() + 2, y(), 3, height(), splitter_hot ? theme::palette().accent : theme::palette().accent_soft);
}

MaterialEditorPropertiesView::MaterialEditorPropertiesView(EditorViewContext ctx, MaterialEditorSession& session,
                                                                MaterialEditorWorkbench& workbench)
    : ctx_(ctx), session_(session), workbench_(workbench) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(44.0f);
    scroll_view_->setContentPainter([this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
        drawContent(ui, x, y, w, h, scroll);
    });
}

void MaterialEditorPropertiesView::reset() {
    name_edit_ = session_.material_.name;
    if (scroll_view_) scroll_view_->resetScroll();
    props_content_height_ = 0.0f;
    texture_choices_dirty_ = true;
    texture_dropdown_node_ = -1;
    texture_dropdown_value_.clear();
    texture_dropdown_selected_ = 0;
    texture_dropdown_last_index_ = 0;
    for (int i = 0; i < core::kMaxMaterialTextures; ++i) {
        texture_slot_selected_[i] = 0;
        texture_slot_last_[i] = -1;
        texture_slot_value_[i].clear();
    }
}

void MaterialEditorPropertiesView::invalidateTextureChoices() {
    texture_choices_dirty_ = true;
    texture_dropdown_node_ = -1;
}

void MaterialEditorPropertiesView::drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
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
    core::MaterialNode* node = workbench_.selectedNode();
    if (node) {
        if (rowVisible(y, 22)) {
            std::string head =
                std::string(pick("节点 #", "Node #")) + std::to_string(node->id) + " · " +
                materialNodeTypeLabel(node->type);
            if (session_.selected_nodes_.size() > 1) {
                head += " · " + std::string(pick("已选 ", "Selected ")) + std::to_string(session_.selected_nodes_.size());
            }
            ui.text(row_x, y, head.c_str(), theme::palette().text, 12, true, row_w);
        }
        y += 24;
        if (workbench_.canEditGraph()) {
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
                    workbench_.commitMaterial(false);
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
                        workbench_.commitMaterial(false);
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
                        workbench_.commitMaterial(false);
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
                        workbench_.commitMaterial(false);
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
                        workbench_.commitMaterial(false);
                    }
                }
                y += 26;
            } else if (prop == core::MaterialNodePropertyKind::ChannelIndex) {
                if (rowVisible(y, 20)) {
                    float channel = node->channel;
                    if (ui.numberField(kIdNodeField, row_x, y, row_w, &channel, 0.0f, 3.0f)) {
                        node->channel = std::round(channel);
                        workbench_.commitMaterial(false);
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
                        workbench_.commitMaterial(false);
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
                        workbench_.commitMaterial(false);
                    }
                    offset += 20;
                    bool normal_map = node->normal_map;
                    if (ui.checkbox(kIdNormalMap, row_x, y + offset, row_w, pick("法线贴图", "Normal map"), &normal_map) &&
                        normal_map != node->normal_map) {
                        node->normal_map = normal_map;
                        workbench_.commitMaterial(false);
                    }
                }
                y += 126;
            }
            if (rowVisible(y, 20)) {
                if (ui.button(kIdDisconnect, row_x, y, row_w, 20,
                              pick("断开该节点连线", "Disconnect node links"), false)) {
                    workbench_.removeNodeLinks(node->id);
                }
            }
            y += 26;
        } else {
            if (!node->name.empty() && rowVisible(y, 18)) {
                ui.text(row_x, y, node->name.c_str(), theme::palette().text, 11, false, row_w);
            }
            y += 22;
            if (session_.is_instance_ && rowVisible(y, 18)) {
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
    const auto params = core::enumerateMaterialParams(session_.material_);
    const auto textures = core::enumerateMaterialTextures(session_.material_);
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
        core::MaterialNode* param_node = core::findMaterialNode(session_.material_, info.node_id);
        const int row_h = info.is_color ? 44 : 26;
        if (param_node && rowVisible(y, row_h - 2)) {
            const int label_w = std::min(150, std::max(76, row_w / 2));
            if (info.is_color) {
                ui.text(row_x, y, info.name.c_str(), theme::palette().text, 11, false, row_w);
                if (session_.read_only_) {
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
                        workbench_.recordInstanceOverride(info.name, param_node->value);
                        workbench_.commitMaterial(false);
                    }
                }
            } else {
                ui.text(row_x, y + 3, info.name.c_str(), theme::palette().text, 11, false, label_w - 6);
                if (session_.read_only_) {
                    char buf[40];
                    std::snprintf(buf, sizeof(buf), "%.4g", static_cast<double>(param_node->value.x));
                    ui.text(row_x + label_w, y + 3, buf, theme::palette().text_dim, 11);
                } else {
                    float value = param_node->value.x;
                    if (ui.numberField(kIdExposedParamField + static_cast<int>(i) * 4, row_x + label_w, y,
                                       row_w - label_w, &value, -1000.0f, 1000.0f)) {
                        param_node->value = core::Vec4(value, value, value, 1.0f);
                        workbench_.recordInstanceOverride(info.name, param_node->value);
                        workbench_.commitMaterial(false);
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
        if (session_.is_instance_) {
            core::MaterialNode* node = core::findMaterialNode(session_.material_, info.node_id);
            const bool overridden = workbench_.isInstanceTextureOverridden(info.name);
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
                    workbench_.resetInstanceTextureOverride(info.name, info.node_id);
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
                    workbench_.recordInstanceTextureOverride(info.name, chosen);
                    last = selected;
                    pending_value = chosen;
                    workbench_.commitMaterial(false);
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
    if (scroll_view_) scroll_view_->setContentHeight(props_content_height_);
}



void MaterialEditorPropertiesView::refreshTextureChoices() {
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


}  // namespace editor
}  // namespace cec
