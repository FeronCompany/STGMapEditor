#include "workbench/StaticMeshEditorViews.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "editor/EditorPorts.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorUiIds.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorViewState.h"
#include "editor/MaterialService.h"
#include "i18n/I18n.h"
#include "render/MaterialLibrary.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"
#include "workbench/StaticMeshEditorSession.h"

namespace cec {
namespace editor {

namespace detail_static_mesh_views {

constexpr int kIdBack = ui_id_ranges::kStaticMeshEditor.control(0);
constexpr int kIdSave = ui_id_ranges::kStaticMeshEditor.control(1);
constexpr int kIdCollisionBase = ui_id_ranges::kStaticMeshEditor.control(10);
constexpr int kIdMaterialBase = ui_id_ranges::kStaticMeshEditor.control(20);
constexpr int kIdPreviewMeshWireframe = ui_id_ranges::kStaticMeshEditor.control(100);
constexpr int kIdPreviewXray = ui_id_ranges::kStaticMeshEditor.control(101);
constexpr int kIdPreviewColliders = ui_id_ranges::kStaticMeshEditor.control(102);
constexpr int kIdGenerateLods = ui_id_ranges::kStaticMeshEditor.control(110);
constexpr int kIdLodPreviewBase = ui_id_ranges::kStaticMeshEditor.control(120);
constexpr int kIdLodCountSlider = ui_id_ranges::kStaticMeshEditor.control(130);
constexpr int kIdRemoveLods = ui_id_ranges::kStaticMeshEditor.control(131);
constexpr int kRowStep = 52;
constexpr int kLodRowStep = 44;

const char* collisionLabel(core::MeshDefaultCollision collision) {
    switch (collision) {
        case core::MeshDefaultCollision::Box: return pick("盒体", "Box");
        case core::MeshDefaultCollision::ComplexPolyhedron: return pick("复杂多面体", "Complex Poly");
        case core::MeshDefaultCollision::None: return pick("无", "None");
        case core::MeshDefaultCollision::Count: break;
    }
    return "";
}

}  // namespace detail_static_mesh_views
using namespace detail_static_mesh_views;

StaticMeshEditorHeaderView::StaticMeshEditorHeaderView(EditorViewContext ctx, const StaticMeshEditorSession& session,
                                                       std::function<void()> on_save, std::function<void()> on_back)
    : ctx_(ctx), session_(session), on_save_(std::move(on_save)), on_back_(std::move(on_back)) {}

void StaticMeshEditorHeaderView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.fill(rx, ry, rw, rh, theme::palette().bar_bg);
    ui.fill(rx, ry + rh - 1, rw, 1, theme::palette().panel_border);
    ui.blockRect(rx, ry, rw, rh);
    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const std::string save_label = std::string(pick("保存", "Save")) + "  [" +
                                   ctx_.preferences.shortcuts_.get(ShortcutAction::Save).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    const int sw = std::max(100, ui.textWidth(save_label.c_str(), 13) + 28);
    const int text_max_w = std::max(100, rw - bw - sw - 56);
    const int back_x = rx + rw - bw - 12;
    const int save_x = back_x - sw - 8;
    const std::string title = std::string(pick("静态网格体编辑器", "Static Mesh Editor")) + " · " +
                              (session_.display_name.empty() ? session_.relative_path : session_.display_name);
    ui.text(rx + 16, ry + 4, title.c_str(), theme::palette().text, 15, true, text_max_w);
    const bool has_error = session_.status_is_error || (!session_.error.empty() && session_.status.empty());
    const std::string sub =
        !session_.status.empty()
            ? session_.status
            : (!session_.error.empty()
                   ? session_.error
                   : session_.relative_path +
                         std::string(pick(" · 默认碰撞体与默认材质写回 .pdmesh 资产",
                                          " · Default collider and materials saved into the .pdmesh asset")));
    ui.text(rx + 17, ry + 25, sub.c_str(), has_error ? theme::palette().warning : theme::palette().text_faint, 11,
            false, text_max_w);
    if (ui.button(kIdSave, save_x, ry + (rh - 28) / 2, sw, 28, save_label.c_str(), false) && on_save_) on_save_();
    if (ui.button(kIdBack, back_x, ry + (rh - 28) / 2, bw, 28, back_label.c_str(), false) && on_back_) on_back_();
}

StaticMeshEditorPreviewOverlayView::StaticMeshEditorPreviewOverlayView(EditorViewContext ctx,
                                                                       const StaticMeshEditorSession& session)
    : ctx_(ctx), session_(session) {}

void StaticMeshEditorPreviewOverlayView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    if (rw <= 0 || rh <= 0) return;
    if (session_.loaded && !session_.mesh.mesh.empty()) {
        const std::string title = session_.display_name;
        const core::Mesh* shown_mesh = session_.previewMesh();
        char stats[180] = {};
        std::snprintf(stats, sizeof(stats), "LOD%d  |  %s%zu  |  %s%zu", session_.lod_preview,
                      pick("顶点 ", "Vertices "), shown_mesh ? shown_mesh->vertices.size() : 0,
                      pick("三角形 ", "Triangles "), shown_mesh ? shown_mesh->indices.size() / 3 : 0);
        const std::string slot_info =
            std::string("  |  ") + pick("材质槽 ", "Slots ") + std::to_string(session_.mesh.materials.size());
        const std::string stats_with_slots = std::string(stats) + slot_info;
        const std::string collision =
            std::string(pick("默认碰撞体：", "Default collider: ")) + collisionLabel(session_.mesh.default_collision);
        int info_w = std::max({ui.textWidth(title.c_str(), 12, true), ui.textWidth(stats, 10, false),
                               ui.textWidth(stats_with_slots.c_str(), 10, false),
                               ui.textWidth(collision.c_str(), 10, false)}) +
                     24;
        info_w = std::clamp(info_w, 210, std::max(120, rw - 24));
        ui.fill(rx + 12, ry + 12, info_w, 62, core::rgba(10, 14, 20, 195));
        ui.stroke(rx + 12, ry + 12, info_w, 62, core::rgba(255, 255, 255, 24));
        ui.text(rx + 24, ry + 18, title.c_str(), theme::palette().text, 12, true, info_w - 24);
        ui.text(rx + 24, ry + 36, stats_with_slots.c_str(), theme::palette().text_dim, 10, false, info_w - 24);
        ui.text(rx + 24, ry + 52, collision.c_str(), theme::palette().text_dim, 10, false, info_w - 24);
    } else {
        const int ew = std::min(std::max(180, rw - 48), 420);
        const int eh = 64;
        const int ex = rx + (rw - ew) / 2;
        const int ey = ry + (rh - eh) / 2;
        ui.fill(ex, ey, ew, eh, core::rgba(10, 14, 20, 215));
        ui.stroke(ex, ey, ew, eh, theme::palette().warning);
        ui.text(ex + 12, ey + 12, pick("无法显示网格体预览", "Mesh preview unavailable"), theme::palette().warning, 12,
                true, ew - 24);
        ui.text(ex + 12, ey + 32,
                session_.error.empty() ? pick("请检查资产文件是否有效", "Check that the asset file is valid")
                                       : session_.error.c_str(),
                theme::palette().text_dim, 10, false, ew - 24);
    }
    const char* wireframe_label = tr(Str::ViewportShowMeshWireframe);
    const char* xray_label = tr(Str::ViewportShowXray);
    const char* collider_label = tr(Str::ViewportShowColliders);
    const int collider_w = std::max(72, ui.textWidth(collider_label, 11) + 24);
    const int xray_w = std::max(72, ui.textWidth(xray_label, 11) + 24);
    const int wireframe_w = std::max(96, ui.textWidth(wireframe_label, 11) + 24);
    const int toggle_gap = 8;
    const int collider_x = rx + rw - 12 - collider_w;
    const int xray_x = collider_x - toggle_gap - xray_w;
    const int wireframe_x = xray_x - toggle_gap - wireframe_w;
    const int toggle_y = ry + 12;
    if (ui.button(kIdPreviewMeshWireframe, wireframe_x, toggle_y, wireframe_w, 26, wireframe_label,
                  ctx_.view.show_mesh_wireframe_)) {
        ctx_.preferences.setViewportShowMeshWireframe(!ctx_.view.show_mesh_wireframe_);
    }
    if (ui.button(kIdPreviewXray, xray_x, toggle_y, xray_w, 26, xray_label, ctx_.view.show_xray_)) {
        ctx_.preferences.setViewportShowXray(!ctx_.view.show_xray_);
    }
    if (ui.button(kIdPreviewColliders, collider_x, toggle_y, collider_w, 26, collider_label,
                  ctx_.view.show_colliders_)) {
        ctx_.preferences.setViewportShowColliders(!ctx_.view.show_colliders_);
    }
    const std::string hint = pick("右键拖动旋转 · 滚轮缩放 · 中键拖动平移",
                                  "Right-drag orbit · Wheel zoom · Middle-drag pan");
    const int hint_w = std::min(std::max(120, ui.textWidth(hint.c_str(), 10) + 20), std::max(60, rw - 24));
    ui.fill(rx + 12, ry + rh - 32, hint_w, 22, core::rgba(10, 14, 20, 180));
    ui.text(rx + 22, ry + rh - 29, hint.c_str(), theme::palette().text_dim, 10, false, hint_w - 20);
    ui.stroke(rx, ry, rw, rh, theme::palette().panel_border);
}

StaticMeshEditorPropertiesView::StaticMeshEditorPropertiesView(EditorViewContext ctx, StaticMeshEditorSession& session)
    : ctx_(ctx), session_(session) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(32.0f);
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) { drawContent(ui, cx, cy, cw, ch, scroll); });
}

void StaticMeshEditorPropertiesView::reset() {
    material_choices_revision_ = 0;
    material_labels_.clear();
    material_ids_.clear();
    material_ptrs_.clear();
    material_indices_.clear();
    material_synced_ids_.clear();
    if (scroll_view_) scroll_view_->resetScroll();
}

void StaticMeshEditorPropertiesView::invalidateMaterialChoices() { material_choices_revision_ = 0; }

void StaticMeshEditorPropertiesView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.panel(rx, ry, rw, rh);
    ui.blockRect(rx, ry, rw, rh);
    const int cx = rx + 12;
    const int cw = rw - 24;
    refreshMaterialChoices();
    int top = ry + 10;
    ui.header(cx, top, cw, pick("网格体设置", "Mesh Settings"));
    top += 28;
    const int scroll_top = top;
    const int scroll_h = std::max(0, ry + rh - 10 - scroll_top);
    if (scroll_h < 32) {
        if (scroll_view_) scroll_view_->visible = false;
        return;
    }
    const int slot_count = static_cast<int>(session_.mesh.materials.size());
    const int lod_row_count = 1 + static_cast<int>(session_.mesh.lods.size());
    const int lod_message_h = session_.lod_message.empty() ? 0 : 22;
    const int lod_section_h = 26 + 34 + 30 + 22 + lod_row_count * kLodRowStep + lod_message_h + 8;
    const int content_h = 70 + 26 + 34 + 74 + lod_section_h + 26 + slot_count * kRowStep + 50;
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(rx + 1, scroll_top, rw - 2, scroll_h);
        scroll_view_->setContentHeight(static_cast<float>(content_h));
    }
}

void StaticMeshEditorPropertiesView::drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                 int viewport_h, float scroll) {
    const int cx = viewport_x + 11;
    const int cw = viewport_w - 22;
    const int row_w = cw - 10;
    const int slot_count = static_cast<int>(session_.mesh.materials.size());
    const int view_bottom = viewport_y + viewport_h;
    int y = viewport_y - static_cast<int>(std::lround(scroll));
    auto rowVisible = [&](int row_y, int row_h) { return row_y + row_h > viewport_y && row_y < view_bottom; };

    if (rowVisible(y, 56)) {
        ui.text(cx, y, pick("资产", "Asset"), theme::palette().text_dim, 10, false, row_w);
        ui.text(cx, y + 15, session_.relative_path.c_str(), theme::palette().text, 11, true, row_w);
        char info[220] = {};
        std::snprintf(info, sizeof(info), "%s%zu  |  %s%zu  |  %s%zu", pick("顶点 ", "Verts "),
                      session_.mesh.mesh.vertices.size(), pick("三角形 ", "Tris "),
                      session_.mesh.mesh.indices.size() / 3, pick("材质槽 ", "Slots "),
                      session_.mesh.materials.size());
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
            const bool active = session_.mesh.default_collision == kCollisions[i];
            if (ui.button(kIdCollisionBase + i, cx + i * (button_w + button_gap), y, button_w, 28,
                          collisionLabel(kCollisions[i]), active) &&
                !active) {
                session_.mesh.default_collision = kCollisions[i];
                session_.rebuildColliderPreview();
                session_.dirty = true;
                session_.status.clear();
                session_.status_is_error = false;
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
        if (ui.button(kIdGenerateLods, cx, y, action_w, 28, pick("生成 LOD", "Generate LODs"))) {
            session_.regenerateLods();
        }
        if (ui.buttonEnabled(kIdRemoveLods, cx + action_w + action_gap, y, row_w - action_w - action_gap, 28,
                             pick("清除 LOD", "Clear LODs"), false, nullptr, !session_.mesh.lods.empty())) {
            session_.mesh.lods.clear();
            session_.lod_preview = 0;
            session_.dirty = true;
            ++session_.preview_mesh_version;
            session_.lod_message.clear();
            session_.lod_message_is_error = false;
        }
    }
    y += 34;
    if (rowVisible(y, 28)) {
        float count_value = static_cast<float>(session_.lod_count_setting);
        if (ui.slider(kIdLodCountSlider, cx, y, row_w - 24, 24, pick("LOD 总级数（含 LOD0）", "LOD count (incl. LOD0)"),
                      &count_value, 2.0f, 6.0f)) {
            const int count = std::clamp(static_cast<int>(std::lround(count_value)), 2, 6);
            if (count != session_.lod_count_setting) {
                session_.lod_count_setting = count;
                if (session_.auto_regenerate_lods) session_.regenerateLods();
            }
        }
    }
    y += 30;
    const int source_triangles = static_cast<int>(session_.mesh.mesh.indices.size() / 3);
    const int lod_rows = 1 + static_cast<int>(session_.mesh.lods.size());
    {
        char summary[220] = {};
        if (session_.mesh.lods.empty()) {
            std::snprintf(summary, sizeof(summary),
                          pick("层级：1（仅 LOD0） · 源网格 %d 三角形 · 点击上方按钮生成",
                               "Levels: 1 (LOD0 only) · source mesh %d triangles · use Generate above"),
                          source_triangles);
        } else {
            const size_t last_triangles = session_.mesh.lods.back().mesh.indices.size() / 3;
            std::snprintf(summary, sizeof(summary),
                          pick("层级：%d（LOD0–LOD%d） · %d → %zu 三角形",
                               "Levels: %d (LOD0-LOD%d) · %d -> %zu triangles"),
                          lod_rows, lod_rows - 1, source_triangles, last_triangles);
        }
        if (rowVisible(y, 20)) ui.text(cx, y, summary, theme::palette().text_dim, 10, false, row_w);
    }
    y += 22;
    for (int i = 0; i < lod_rows; ++i) {
        const bool is_source = i == 0;
        const size_t triangles = is_source ? static_cast<size_t>(source_triangles)
                                           : session_.mesh.lods[static_cast<size_t>(i - 1)].mesh.indices.size() / 3;
        char label[80] = {};
        if (is_source) {
            std::snprintf(label, sizeof(label), "%s", pick("LOD0  ·  源网格（完整）", "LOD0  ·  Source mesh (full)"));
        } else {
            std::snprintf(label, sizeof(label), "LOD%d  ·  %s", i, pick("简化层级", "Simplified"));
        }
        if (rowVisible(y, 26)) {
            if (ui.button(kIdLodPreviewBase + i, cx, y, row_w, 26, label, session_.lod_preview == i)) {
                session_.lod_preview = i;
                ++session_.preview_mesh_version;
            }
        }
        y += 26;
        char stats[200] = {};
        if (is_source) {
            std::snprintf(stats, sizeof(stats), pick("三角形 %zu · 100%% · 始终显示", "Triangles %zu · 100%% · Always visible"),
                          triangles);
        } else {
            const core::MeshLod& lod = session_.mesh.lods[static_cast<size_t>(i - 1)];
            const float percent =
                source_triangles > 0 ? 100.0f * static_cast<float>(triangles) / static_cast<float>(source_triangles) : 0.0f;
            std::snprintf(stats, sizeof(stats),
                          pick("三角形 %zu · %.0f%% · 屏幕占比 < %.3g 时切换",
                               "Triangles %zu · %.0f%% · switch when screen size < %.3g"),
                          triangles, percent, lod.screen_size);
        }
        if (rowVisible(y, 14)) ui.text(cx + 2, y, stats, theme::palette().text_faint, 10, false, row_w - 4);
        y += 18;
    }
    if (!session_.lod_message.empty()) {
        if (rowVisible(y, 20)) {
            ui.text(cx, y, session_.lod_message.c_str(),
                    session_.lod_message_is_error ? theme::palette().warning : theme::palette().text_dim, 10, false, row_w);
        }
        y += 22;
    }
    y += 8;

    if (rowVisible(y, 24)) ui.header(cx, y, row_w, pick("默认材质", "Default Materials"));
    y += 26;
    for (int slot_index = 0; slot_index < slot_count; ++slot_index) {
        if (rowVisible(y, 48)) {
            core::MaterialSlot& material = session_.mesh.materials[static_cast<size_t>(slot_index)];
            const std::string current = material.material_id;
            int index = findMaterialIndex(current);
            if (index < 0) index = 0;
            if (material_indices_.size() != session_.mesh.materials.size()) {
                material_indices_.assign(session_.mesh.materials.size(), 0);
            }
            if (material_synced_ids_.size() != session_.mesh.materials.size()) {
                material_synced_ids_.assign(session_.mesh.materials.size(), std::string());
            }
            if (material_synced_ids_[static_cast<size_t>(slot_index)] != current) {
                material_synced_ids_[static_cast<size_t>(slot_index)] = current;
                material_indices_[static_cast<size_t>(slot_index)] = index;
            }
            const std::string label = slot_count == 1
                                          ? std::string(pick("默认材质", "Default Material"))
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
                        session_.dirty = true;
                        session_.status.clear();
                        session_.status_is_error = false;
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

int StaticMeshEditorPropertiesView::findMaterialIndex(const std::string& material_id) const {
    for (int i = 0; i < static_cast<int>(material_ids_.size()); ++i) {
        if (material_ids_[static_cast<size_t>(i)] == material_id) return i;
    }
    return -1;
}

void StaticMeshEditorPropertiesView::refreshMaterialChoices() {
    const core::MaterialLibrary& library = ctx_.materials.materials_;
    const size_t slot_count = session_.mesh.materials.size();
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
    for (const core::MaterialSlot& slot : session_.mesh.materials) {
        if (findMaterialIndex(slot.material_id) >= 0) continue;
        const std::string shown =
            slot.material_id.empty() ? std::string(pick("（空）", "(Empty)")) : slot.material_id;
        material_labels_.push_back(shown + std::string(pick(" [缺失]", " [Missing]")));
        material_ids_.push_back(slot.material_id);
    }
    material_ptrs_.reserve(material_labels_.size());
    for (const std::string& label : material_labels_) material_ptrs_.push_back(label.c_str());
    material_indices_.assign(slot_count, 0);
    material_synced_ids_.assign(slot_count, std::string());
}

}  // namespace editor
}  // namespace cec
