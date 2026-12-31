#include "workbench/EverythingEditorViews.h"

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
#include "workbench/EverythingEditorSession.h"

namespace cec {
namespace editor {

namespace detail_everything_views {

constexpr int kIdBack = ui_id_ranges::kEverythingEditor.control(0);
constexpr int kIdPresetBase = ui_id_ranges::kEverythingEditor.control(10);
constexpr int kIdNameField = ui_id_ranges::kEverythingEditor.control(30);
constexpr int kIdSeedField = ui_id_ranges::kEverythingEditor.control(31);
constexpr int kIdSliderBase = ui_id_ranges::kEverythingEditor.control(40);
constexpr int kIdReset = ui_id_ranges::kEverythingEditor.control(60);
constexpr int kIdCreate = ui_id_ranges::kEverythingEditor.control(61);
constexpr int kIdMaterialDropdownBase = ui_id_ranges::kEverythingEditor.control(70);
constexpr int kIdSectionCountBase = ui_id_ranges::kEverythingEditor.control(80);
constexpr int kIdSaveSettings = ui_id_ranges::kEverythingEditor.control(90);
constexpr int kIdPreviewMeshWireframe = ui_id_ranges::kEverythingEditor.control(100);
constexpr int kIdPreviewXray = ui_id_ranges::kEverythingEditor.control(101);
constexpr int kIdLeafStyleBase = ui_id_ranges::kEverythingEditor.control(102);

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

int presetsContentHeight() {
    int height = 0;
    for (const PresetGroup& group : kPresetGroups) {
        height += kPresetHeaderH + group.count * kPresetRowStep + kPresetGroupGap;
    }
    return height;
}

}  // namespace detail_everything_views
using namespace detail_everything_views;

EverythingEditorHeaderView::EverythingEditorHeaderView(EditorViewContext ctx, const EverythingEditorSession& session,
                                                       std::function<void()> on_save, std::function<void()> on_back)
    : ctx_(ctx), session_(session), on_save_(std::move(on_save)), on_back_(std::move(on_back)) {}

void EverythingEditorHeaderView::drawSelf(core::Ui& ui) {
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
    const std::string save_label = std::string(pick("保存设置", "Save Settings")) + "  [" +
                                   ctx_.preferences.shortcuts_.get(ShortcutAction::Save).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    const int sw = std::max(126, ui.textWidth(save_label.c_str(), 13) + 28);
    const int text_max_w = std::max(100, rw - bw - sw - 56);
    const int back_x = rx + rw - bw - 12;
    const int save_x = back_x - sw - 8;
    const std::string title = std::string(pick("万物编辑器", "Everything Editor")) + " · " +
                              everythingTypeLabel(session_.params.type);
    ui.text(rx + 16, ry + 4, title.c_str(), theme::palette().text, 15, true, text_max_w);
    const bool has_error = session_.status_is_error || (!session_.error.empty() && session_.status.empty());
    const std::string sub =
        !session_.status.empty()
            ? session_.status
            : (!session_.error.empty()
                   ? session_.error
                   : std::string(pick("程序化自然物体 · 石头 / 小草 / 树木 · 实时三维预览",
                                      "Procedural nature objects · Rocks / Grass / Trees · Live 3D preview")));
    ui.text(rx + 17, ry + 25, sub.c_str(), has_error ? theme::palette().warning : theme::palette().text_faint, 11,
            false, text_max_w);
    if (ui.button(kIdSaveSettings, save_x, ry + (rh - 28) / 2, sw, 28, save_label.c_str(), false) && on_save_) {
        on_save_();
    }
    if (ui.button(kIdBack, back_x, ry + (rh - 28) / 2, bw, 28, back_label.c_str(), false) && on_back_) on_back_();
}

EverythingEditorPresetView::EverythingEditorPresetView(const EverythingEditorSession& session,
                                                       std::function<void(core::NaturalObjectType)> on_select)
    : session_(session), on_select_(std::move(on_select)) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(static_cast<float>(kPresetRowStep));
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) { drawContent(ui, cx, cy, cw, ch, scroll); });
}

void EverythingEditorPresetView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.panel(rx, ry, rw, rh);
    ui.blockRect(rx, ry, rw, rh);
    const int cx = rx + 12;
    const int cw = rw - 24;
    int top = ry + 10;
    ui.header(cx, top, cw, pick("内置物体", "Built-in Objects"));
    top += 24;
    ui.text(cx, top, pick("石头 3 · 小草 2 · 树木 3", "Rocks 3 · Grass 2 · Trees 3"), theme::palette().text_faint, 10, false,
            cw);
    top += 18;
    const int scroll_top = top + 4;
    const int scroll_h = ry + rh - scroll_top - 8;
    const int content_h = presetsContentHeight();
    if (scroll_h < 32) {
        if (scroll_view_) scroll_view_->visible = false;
        return;
    }
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(rx + 1, scroll_top, rw - 2, scroll_h);
        scroll_view_->setContentHeight(static_cast<float>(content_h));
    }
}

void EverythingEditorPresetView::drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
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
                const bool active = session_.params.type == type;
                if (ui.button(kIdPresetBase + static_cast<int>(type), cx, y, row_w, kPresetRowH,
                              everythingTypeLabel(type), active)) {
                    picked_type = static_cast<int>(type);
                }
            }
            y += kPresetRowStep;
        }
        y += kPresetGroupGap;
    }
    if (picked_type >= 0) {
        const auto type = static_cast<core::NaturalObjectType>(picked_type);
        if (type != session_.params.type && on_select_) on_select_(type);
    }
}

EverythingEditorPreviewOverlayView::EverythingEditorPreviewOverlayView(EditorViewContext ctx,
                                                                       const EverythingEditorSession& session)
    : ctx_(ctx), session_(session) {}

void EverythingEditorPreviewOverlayView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    if (rw <= 0 || rh <= 0) return;
    if (session_.mesh_valid) {
        const std::string title =
            std::string(pick("实时预览 · ", "Live Preview · ")) + everythingTypeLabel(session_.params.type);
        char stats[160] = {};
        std::snprintf(stats, sizeof(stats), "%s%zu  |  %s%zu", pick("顶点 ", "Vertices "),
                      session_.mesh.mesh.vertices.size(), pick("三角形 ", "Triangles "),
                      session_.mesh.mesh.indices.size() / 3);
        int info_w = std::max(ui.textWidth(title.c_str(), 12, true), ui.textWidth(stats, 10, false)) + 24;
        info_w = std::clamp(info_w, 210, std::max(120, rw - 24));
        ui.fill(rx + 12, ry + 12, info_w, 46, core::rgba(10, 14, 20, 195));
        ui.stroke(rx + 12, ry + 12, info_w, 46, core::rgba(255, 255, 255, 24));
        ui.text(rx + 24, ry + 18, title.c_str(), theme::palette().text, 12, true, info_w - 24);
        ui.text(rx + 24, ry + 36, stats, theme::palette().text_dim, 10, false, info_w - 24);
    } else {
        const int ew = std::min(std::max(180, rw - 48), 420);
        const int eh = 64;
        const int ex = rx + (rw - ew) / 2;
        const int ey = ry + (rh - eh) / 2;
        ui.fill(ex, ey, ew, eh, core::rgba(10, 14, 20, 215));
        ui.stroke(ex, ey, ew, eh, theme::palette().warning);
        ui.text(ex + 12, ey + 12, pick("无法生成预览", "Preview unavailable"), theme::palette().warning, 12, true,
                ew - 24);
        ui.text(ex + 12, ey + 32,
                session_.error.empty() ? pick("请调整参数后重试", "Adjust the parameters and retry")
                                       : session_.error.c_str(),
                theme::palette().text_dim, 10, false, ew - 24);
    }
    const char* wireframe_label = tr(Str::ViewportShowMeshWireframe);
    const char* xray_label = tr(Str::ViewportShowXray);
    const int xray_w = std::max(86, ui.textWidth(xray_label, 11) + 24);
    const int wireframe_w = std::max(108, ui.textWidth(wireframe_label, 11) + 24);
    const int xray_x = rx + rw - 12 - xray_w;
    const int wireframe_x = xray_x - 8 - wireframe_w;
    const int toggle_y = ry + 12;
    if (ui.button(kIdPreviewMeshWireframe, wireframe_x, toggle_y, wireframe_w, 26, wireframe_label,
                  ctx_.view.show_mesh_wireframe_)) {
        ctx_.preferences.setViewportShowMeshWireframe(!ctx_.view.show_mesh_wireframe_);
    }
    if (ui.button(kIdPreviewXray, xray_x, toggle_y, xray_w, 26, xray_label, ctx_.view.show_xray_)) {
        ctx_.preferences.setViewportShowXray(!ctx_.view.show_xray_);
    }
    const std::string hint = pick("右键拖动旋转 · 滚轮缩放 · 中键拖动平移",
                                  "Right-drag orbit · Wheel zoom · Middle-drag pan");
    const int hint_w = std::min(std::max(120, ui.textWidth(hint.c_str(), 10) + 20), std::max(60, rw - 24));
    ui.fill(rx + 12, ry + rh - 32, hint_w, 22, core::rgba(10, 14, 20, 180));
    ui.text(rx + 22, ry + rh - 29, hint.c_str(), theme::palette().text_dim, 10, false, hint_w - 20);
    ui.stroke(rx, ry, rw, rh, theme::palette().panel_border);
}

EverythingEditorPropertiesView::EverythingEditorPropertiesView(EditorViewContext ctx, EverythingEditorSession& session,
                                                               std::function<void()> on_reset,
                                                               std::function<void()> on_export)
    : ctx_(ctx), session_(session), on_reset_(std::move(on_reset)), on_export_(std::move(on_export)) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(static_cast<float>(kPropsRowStep));
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int cx, int cy, int cw, int ch, float scroll) { drawContent(ui, cx, cy, cw, ch, scroll); });
    footer_view_ = addChild(std::make_unique<core::UiFunctionNode>([this](core::Ui& ui) { drawFooter(ui); }));
}

void EverythingEditorPropertiesView::resetScroll() {
    if (scroll_view_) scroll_view_->resetScroll();
}

void EverythingEditorPropertiesView::invalidateMaterialChoices() { material_choices_revision_ = 0; }

void EverythingEditorPropertiesView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.panel(rx, ry, rw, rh);
    ui.blockRect(rx, ry, rw, rh);
    const int cx = rx + 12;
    const int cw = rw - 24;
    const bool tree = core::naturalObjectCategory(session_.params.type) == core::NaturalObjectCategory::Tree;
    const bool sectioned = session_.params.type == core::NaturalObjectType::RockSectioned;
    int top = ry + 10;
    ui.header(cx, top, cw, pick("物体参数", "Object Parameters"));
    top += kPropsHeaderH + 4;
    const int action_y = ry + rh - 40;
    const int scroll_top = top;
    const int scroll_h = std::max(0, action_y - 8 - scroll_top);
    const int content_h = 382 + (tree ? 90 : 0) + (sectioned ? 118 : 0);
    dice_tip_active_ = false;
    if (footer_view_) footer_view_->setBounds(rx, ry, rw, rh);
    if (!scroll_view_) return;
    if (scroll_h < 32) {
        scroll_view_->visible = false;
        return;
    }
    scroll_view_->visible = true;
    scroll_view_->setBounds(rx + 1, scroll_top, rw - 2, scroll_h);
    scroll_view_->setContentHeight(static_cast<float>(content_h));
}

void EverythingEditorPropertiesView::drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                  int viewport_h, float scroll) {
    const int cx = viewport_x + 11;
    const int cw = viewport_w - 22;
    const bool rock = core::naturalObjectCategory(session_.params.type) == core::NaturalObjectCategory::Rock;
    const bool grass = core::naturalObjectCategory(session_.params.type) == core::NaturalObjectCategory::Grass;
    const bool tree = core::naturalObjectCategory(session_.params.type) == core::NaturalObjectCategory::Tree;
    const bool sectioned = session_.params.type == core::NaturalObjectType::RockSectioned;
    const core::NaturalObjectParams defaults = core::defaultNaturalObjectParams(session_.params.type);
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
        ui.textField(kIdNameField, cx, y + 14, row_w, 24, &session_.name_edit);
    }
    y += 46;
    if (rowVisible(y, 42)) {
        ui.text(cx, y, pick("随机种子", "Random seed"), theme::palette().text_dim, 10);
        float seed_value = static_cast<float>(session_.params.seed);
        if (ui.numberField(kIdSeedField, cx, y + 14, row_w - 34, &seed_value, 1.0f, 99999.0f)) {
            session_.params.seed = static_cast<unsigned int>(std::lround(std::clamp(seed_value, 1.0f, 99999.0f)));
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
            unsigned int next = session_.params.seed * 1664525u + 1013904223u;
            next ^= next >> 16;
            session_.params.seed = 1u + next % 99999u;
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
    drawSlider(0, pick("整体大小", "Overall Size"), &session_.params.size, 0.25f, 3.0f, "x");
    drawSlider(1,
               rock ? pick("高度比例", "Height Ratio")
                    : (grass ? pick("草叶高度", "Blade Height") : pick("树高比例", "Tree Height")),
               &session_.params.height, grass ? 0.40f : 0.30f, tree ? 2.20f : 2.00f, "");
    drawSlider(2,
               rock ? pick("宽度比例", "Width Ratio")
                    : (grass ? pick("展开宽度", "Spread") : pick("冠幅比例", "Crown Width")),
               &session_.params.width, grass ? 0.30f : 0.25f, tree ? 2.20f : 2.00f, "");
    float detail_value = static_cast<float>(session_.params.detail);
    if (rowVisible(y, kPropsRowH)) {
        if (ui.slider(kIdSliderBase + 3, cx, y, row_w, kPropsRowH, pick("几何细节", "Geometry Detail"), &detail_value,
                      1.0f, 20.0f, "")) {
            const int detail = std::clamp(static_cast<int>(std::lround(detail_value)), 1, 20);
            if (detail != session_.params.detail) {
                session_.params.detail = detail;
                changed = true;
            }
        }
    }
    y += kPropsRowStep;
    drawSlider(4,
               rock ? pick("表面粗糙度", "Surface Roughness")
                    : (grass ? pick("弯曲程度", "Bend") : pick("不规则度", "Irregularity")),
               &session_.params.roughness, 0.0f, 1.0f, "");
    drawSlider(5,
               rock ? pick("表面细碎度", "Surface Grit")
                    : (grass ? pick("草叶密度", "Blade Density") : pick("枝叶密度", "Foliage Density")),
               &session_.params.density, 0.0f, 1.0f, "");
    if (tree) {
        if (rowVisible(y, 20)) {
            ui.text(cx, y, pick("树叶样式", "Foliage Style"), theme::palette().text_dim, 10, false, row_w);
        }
        y += 20;
        const int style_gap = 6;
        const int style_w = (row_w - style_gap) / 2;
        if (rowVisible(y, 28)) {
            if (ui.button(kIdLeafStyleBase, cx, y, style_w, 28, pick("凸面网格体", "Convex Mesh"),
                          session_.params.leaf_style == core::NaturalLeafStyle::ConvexCanopy)) {
                if (session_.params.leaf_style != core::NaturalLeafStyle::ConvexCanopy) {
                    session_.params.leaf_style = core::NaturalLeafStyle::ConvexCanopy;
                    changed = true;
                }
            }
            if (ui.button(kIdLeafStyleBase + 1, cx + style_w + style_gap, y, style_w, 28, pick("面片", "Cards"),
                          session_.params.leaf_style == core::NaturalLeafStyle::Cards)) {
                if (session_.params.leaf_style != core::NaturalLeafStyle::Cards) {
                    session_.params.leaf_style = core::NaturalLeafStyle::Cards;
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
                          session_.params.cut_count == 1)) {
                if (session_.params.cut_count != 1) {
                    session_.params.cut_count = 1;
                    changed = true;
                }
            }
            if (ui.button(kIdSectionCountBase + 1, button_x + button_w + 4, y, button_w, 24,
                          pick("双截面", "Double"), session_.params.cut_count == 2)) {
                if (session_.params.cut_count != 2) {
                    session_.params.cut_count = 2;
                    changed = true;
                }
            }
        }
        y += 32;
        drawSlider(6, pick("截面平整度", "Cut Flatness"), &session_.params.cut_flatness, 0.0f, 1.0f, "");
        drawSlider(7, pick("平整区域占比", "Flat Area Ratio"), &session_.params.cut_ratio, 0.0f, 1.0f, "");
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
    drawMaterialRow(0, primary_label, &session_.params.material_a, defaults.material_a);
    if (tree) {
        drawMaterialRow(1, pick("树皮材质", "Bark Material"), &session_.params.material_b, defaults.material_b);
    }
    if (rowVisible(y, 20)) {
        const std::string hint_text =
            ctx_.preferences.shortcuts_.get(ShortcutAction::Save).toString() +
            pick(" 保存设置 · 导出到项目后生成网格", " Save settings · Export to generate mesh");
        ui.text(cx, y, hint_text.c_str(), theme::palette().text_faint, 10, false, row_w);
    }
    dice_tip_active_ = dice_hovered;
    dice_tip_x_ = dice_tip_x;
    dice_tip_y_ = dice_tip_y;
    if (changed) session_.markChanged();
}

void EverythingEditorPropertiesView::drawFooter(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    const int cx = rx + 12;
    const int cw = rw - 24;
    const int action_y = ry + rh - 40;
    if (dice_tip_active_) {
        const char* tip = pick("随机生成一个新种子", "Generate a new random seed");
        const int tip_w = ui.textWidth(tip, 11) + 16;
        const int tip_x = std::clamp(dice_tip_x_ - tip_w / 2, rx + 4, std::max(rx + 4, rx + rw - tip_w - 4));
        const int tip_y = std::min(dice_tip_y_, action_y - 26);
        ui.fill(tip_x, tip_y, tip_w, 22, theme::palette().panel_bg_soft);
        ui.stroke(tip_x, tip_y, tip_w, 22, theme::palette().panel_border);
        ui.text(tip_x + 8, tip_y + 3, tip, theme::palette().text, 11, false, tip_w - 16);
    }
    ui.fill(cx, action_y - 8, cw, 1, theme::palette().panel_border);
    const int reset_w = 96;
    if (ui.button(kIdReset, cx, action_y, reset_w, 28, pick("恢复默认", "Reset Defaults"), false) && on_reset_) {
        on_reset_();
    }
    if (ui.buttonEnabled(kIdCreate, cx + reset_w + 8, action_y, cw - reset_w - 8, 28,
                         pick("导出到项目", "Export to Project"), true, nullptr, session_.mesh_valid) &&
        on_export_) {
        on_export_();
    }
}

int EverythingEditorPropertiesView::findMaterialIndex(const std::string& material_id) const {
    for (int i = 0; i < static_cast<int>(material_ids_.size()); ++i) {
        if (material_ids_[static_cast<size_t>(i)] == material_id) return i;
    }
    return -1;
}

void EverythingEditorPropertiesView::refreshMaterialChoices() {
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

}  // namespace editor
}  // namespace cec
