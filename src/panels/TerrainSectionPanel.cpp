#include "panels/TerrainSectionPanel.h"
#include "editor/EditorPorts.h"
#include "editor/EditorLayout.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

#include "editor/EditorLeftSectionContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorUiIds.h"
#include "editor/MaterialService.h"
#include "editor/EditorHistory.h"
#include "editor/EditorPreferences.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/ToolState.h"
#include "editor/DockState.h"
#include "editor/EditorViewState.h"
#include "editor/InteractionController.h"
#include "panels/VegetationBrowserView.h"
#include "app/EditorFormat.h"
#include "scene/TerrainMaterials.h"
#include "scene/World.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_terrain_panel {

constexpr int kTerrainParamCount = 5;
const char* const kTerrainParamNames[kTerrainParamCount] = {
    core::kTerrainSnowLineParam, core::kTerrainSnowBlendParam, core::kTerrainCliffThresholdParam,
    core::kTerrainCliffBlendParam, core::kTerrainDetailStrengthParam};
const Str kTerrainParamLabels[kTerrainParamCount] = {
    Str::TerrainSnowLineLabel, Str::TerrainSnowBlendLabel, Str::TerrainCliffThresholdLabel,
    Str::TerrainCliffBlendLabel, Str::TerrainDetailStrengthLabel};
const char* const kTerrainParamSuffixes[kTerrainParamCount] = {" m", " m", "", "", ""};
const float kTerrainParamDefaults[kTerrainParamCount] = {52.0f, 12.0f, 0.35f, 0.45f, 0.35f};
const float kTerrainParamMin[kTerrainParamCount] = {-50.0f, 1.0f, 0.05f, 0.05f, 0.0f};
const float kTerrainParamMax[kTerrainParamCount] = {200.0f, 60.0f, 0.95f, 0.80f, 1.0f};

}  // namespace detail_terrain_panel
using namespace detail_terrain_panel;

TerrainSectionPanel::TerrainSectionPanel(EditorLeftSectionContext ctx) : ctx_(ctx) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(36.0f);
    scroll_view_->setContentPainter(
        [this](core::Ui& ui, int vx, int vy, int vw, int vh, float scroll) { drawContent(ui, vx, vy, vw, vh, scroll); });
    subtab_terrain_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    subtab_terrain_->setOnClick([this]() {
        ctx_.tool.vegetation_browser_ = false;
        ctx_.tool.vegetation_paint_ = false;
        ctx_.tool.vegetation_erase_ = false;
        ctx_.tool.stroke_active_ = false;
    });
    subtab_vegetation_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    subtab_vegetation_->setOnClick([this]() {
        ctx_.tool.vegetation_browser_ = true;
        ctx_.tool.vegetation_paint_ = false;
        ctx_.tool.vegetation_erase_ = false;
        ctx_.tool.stroke_active_ = false;
        ctx_.tool.sculpt_mode_ = core::SculptMode::None;
        ctx_.tool.terrain_material_paint_ = false;
        ctx_.tool.terrain_material_erase_ = false;
    });
    vegetation_view_ = static_cast<VegetationBrowserView*>(
        addChild(std::make_unique<VegetationBrowserView>(ctx_)));
    core::UiNode& owner = *scroll_view_;
    header_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 6; ++i) {
        core::UiIconButton* icon_button = static_cast<core::UiIconButton*>(
            owner.addChild(std::make_unique<core::UiIconButton>([this, i](core::Ui& ui, int cx, int cy, int, int) {
                const bool active = sculpt_buttons_[i] && sculpt_buttons_[i]->active();
                drawSculptIcon(ui, i, cx, cy, active ? theme::palette().text_on_active : theme::palette().text);
            })));
        sculpt_buttons_[i] = icon_button;
        icon_button->setOnClick([this, i]() {
            // 选择雕刻模式即退出材质涂抹（含移除绘制），回到雕刻工具。
            ctx_.tool.sculpt_mode_ = static_cast<core::SculptMode>(i);
            ctx_.tool.terrain_material_paint_ = false;
            ctx_.tool.terrain_material_erase_ = false;
            ctx_.tool.vegetation_paint_ = false;
            ctx_.tool.vegetation_erase_ = false;
        });
    }

    radius_slider_ =
        static_cast<core::UiSlider*>(owner.addChild(std::make_unique<core::UiSlider>(&ctx_.tool.brush_radius_, 3.0f, 90.0f)));
    strength_slider_ = static_cast<core::UiSlider*>(
        owner.addChild(std::make_unique<core::UiSlider>(&ctx_.tool.brush_strength_, 0.05f, 3.0f)));

    hills_button_ = static_cast<core::UiButton*>(owner.addChild(std::make_unique<core::UiButton>("")));
    hills_button_->setOnClick([this]() {
        ctx_.history.pushUndo(Str::UndoGenerateHills);
        ctx_.document.world_.terrain().generateHills(16.0f, static_cast<int>(ctx_.history.undoStackSize()) * 7919 + 17);
        ctx_.status.setStatus(tr(Str::StatusHillsGenerated));
    });
    flatten_button_ = static_cast<core::UiButton*>(owner.addChild(std::make_unique<core::UiButton>("")));
    flatten_button_->setOnClick([this]() {
        ctx_.history.pushUndo(Str::UndoFlattenAll);
        ctx_.document.world_.terrain().reset(0.0f);
        ctx_.status.setStatus(tr(Str::StatusTerrainFlattened));
    });
    tile_header_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    tile_hint_label_ = static_cast<core::UiLabel*>(owner.addChild(std::make_unique<core::UiLabel>("", 11)));
    separator_ = static_cast<core::UiSeparator*>(owner.addChild(std::make_unique<core::UiSeparator>()));
    cursor_label_ = static_cast<core::UiLabel*>(owner.addChild(std::make_unique<core::UiLabel>("", 12)));
    peak_label_ = static_cast<core::UiLabel*>(owner.addChild(std::make_unique<core::UiLabel>("", 12)));

    // ---- 地形材质槽：通过涂抹覆盖区域决定每片区域使用的材质 ----
    mat_header_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    mat_label_ = static_cast<core::UiLabel*>(owner.addChild(std::make_unique<core::UiLabel>("", 11)));
    mat_dd_ = static_cast<core::UiDropdown*>(owner.addChild(std::make_unique<core::UiDropdown>(&mat_index_)));
    mat_add_ = static_cast<core::UiButton*>(owner.addChild(std::make_unique<core::UiButton>("")));
    mat_add_->setOnClick([this]() {
        core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
        if (layers.slotCount() >= core::kMaxTerrainMaterialSlots) {
            ctx_.status.setStatus(tr(Str::TerrainMaterialFull));
            return;
        }
        // 新槽优先选择尚未使用的内置材质，避免与已有槽重复。
        std::string candidate;
        for (const core::MaterialAsset* material : ctx_.materials.materials_.builtinMaterials()) {
            if (!material || material->id == "builtin:terrain" || material->id == "builtin:terrain_default" || material->id == "builtin:mesh_pbr") continue;
            bool used = false;
            for (const core::MaterialSlot& slot : layers.slots()) {
                if (slot.material_id == material->id) {
                    used = true;
                    break;
                }
            }
            if (!used) {
                candidate = material->id;
                break;
            }
        }
        if (candidate.empty()) candidate = "builtin:stone";
        ctx_.history.pushUndo(Str::UndoTerrainMaterialSlot);
        const int added = layers.addSlot(candidate);
        if (added < 0) {
            ctx_.status.setStatus(tr(Str::TerrainMaterialFull));
            return;
        }
        // 新槽默认开启中等强度的纹理打乱，避免贴图在远景下规则平铺的重复感（可在滑块上随时调回 0）。
        layers.setSlotUvJitter(added, 0.5f);
        ctx_.tool.terrain_material_slot_ = added;
        ctx_.tool.terrain_material_paint_ = true;
        ctx_.tool.terrain_material_erase_ = false;
        ctx_.tool.vegetation_paint_ = false;
        ctx_.tool.vegetation_erase_ = false;
        ctx_.status.setStatus(trf(Str::StatusTerrainMaterialSlotAdded, materialDisplayName(layers.slots()[static_cast<size_t>(added)].material_id).c_str()));
    });
    mat_remove_ = static_cast<core::UiButton*>(owner.addChild(std::make_unique<core::UiButton>("")));
    mat_remove_->setOnClick([this]() {
        core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
        const int slot = ctx_.tool.terrain_material_slot_;
        if (slot == 0) {
            // 底色槽是地形的默认材质（不需要涂抹遮罩即全场生效），不允许移除。
            ctx_.status.setStatus(tr(Str::TerrainMaterialBaseKept));
            return;
        }
        if (slot < 0 || slot >= layers.slotCount()) return;
        ctx_.history.pushUndo(Str::UndoTerrainMaterialSlot);
        if (!layers.removeSlot(slot)) return;
        ctx_.tool.terrain_material_slot_ = std::min(slot - 1, layers.slotCount() - 1);
        if (layers.slotCount() <= 1) {
            ctx_.tool.terrain_material_paint_ = false;
            ctx_.tool.terrain_material_erase_ = false;
        }
        ctx_.status.setStatus(tr(Str::StatusTerrainMaterialSlotRemoved));
    });
    // 移除绘制（擦除笔刷）：选中后左键涂抹把遮罩还原为底色（默认地形材质）；再点一次或右键结束。
    mat_erase_brush_ = static_cast<core::UiButton*>(owner.addChild(std::make_unique<core::UiButton>("")));
    mat_erase_brush_->setOnClick([this]() {
        const int slot_total = ctx_.document.world_.terrainMaterials().slotCount();
        if (slot_total <= 1) {
            ctx_.status.setStatus(tr(Str::TerrainMaterialNeedMore));
            return;
        }
        ctx_.tool.terrain_material_erase_ = !ctx_.tool.terrain_material_erase_;
        ctx_.tool.terrain_material_paint_ = ctx_.tool.terrain_material_erase_;
        ctx_.tool.vegetation_paint_ = false;
        ctx_.tool.vegetation_erase_ = false;
    });
    mat_name_label_ = static_cast<core::UiLabel*>(owner.addChild(std::make_unique<core::UiLabel>("", 11)));
    mat_name_field_ = static_cast<core::UiTextField*>(owner.addChild(std::make_unique<core::UiTextField>(&mat_name_edit_)));
    mat_name_field_->setOnChange([this](const std::string& value) {
        const int slot = selectedMaterialSlot();
        if (slot < 0) return;
        core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
        layers.setSlotName(slot, value);
        mat_name_synced_ = layers.slotName(slot);
    });
    mat_uv_jitter_slider_ =
        static_cast<core::UiSlider*>(owner.addChild(std::make_unique<core::UiSlider>(&mat_uv_jitter_, 0.0f, 1.0f)));
    mat_uv_jitter_slider_->setLabel(tr(Str::TerrainMaterialUvJitterLabel));
    mat_uv_jitter_slider_->setSuffix("");
    mat_uv_jitter_slider_->setOnChange([this](float value) { applyUvJitter(value); });
    mat_params_header_ = static_cast<core::UiHeader*>(owner.addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < kTerrainParamCount; ++i) {
        core::UiSlider* slider = static_cast<core::UiSlider*>(owner.addChild(std::make_unique<core::UiSlider>(
            &mat_param_values_[i], kTerrainParamMin[i], kTerrainParamMax[i])));
        mat_param_sliders_[i] = slider;
        slider->setSuffix(kTerrainParamSuffixes[i]);
        slider->setOnChange([this, i](float value) { applyTerrainParam(i, value); });
        slider->visible = false;
    }
    mat_params_hint_ = static_cast<core::UiLabel*>(owner.addChild(std::make_unique<core::UiLabel>("", 11)));
    mat_params_hint_->visible = false;
    mat_hint_ = static_cast<core::UiLabel*>(owner.addChild(std::make_unique<core::UiLabel>("", 11)));
    for (int i = 0; i < kMaxSlotRows; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(owner.addChild(std::make_unique<core::UiListRow>("")));
        mat_slot_rows_[i] = row;
        row->setOnClick([this, i]() {
            const core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
            if (i >= layers.slotCount()) return;
            ctx_.tool.terrain_material_slot_ = i;
            // 左键选中材质槽即进入涂抹模式（右键结束）；选中底色槽时涂抹为擦除。
            ctx_.tool.terrain_material_paint_ = true;
            ctx_.tool.terrain_material_erase_ = false;
            ctx_.tool.vegetation_paint_ = false;
            ctx_.tool.vegetation_erase_ = false;
        });
        row->visible = false;
    }
}

std::string TerrainSectionPanel::materialDisplayName(const std::string& id) const {
    if (const core::MaterialAsset* material = ctx_.materials.materials_.find(id)) return material->name;
    return id;
}

int TerrainSectionPanel::selectedMaterialSlot() const {
    const int slot = ctx_.tool.terrain_material_slot_;
    const int count = ctx_.document.world_.terrainMaterials().slotCount();
    if (slot < 0 || slot >= count) return -1;
    return slot;
}

void TerrainSectionPanel::applyMaterialChoice(int index) {
    if (index < 0 || index >= static_cast<int>(mat_item_ids_.size())) return;
    const int slot = selectedMaterialSlot();
    if (slot < 0) return;  // 未选中材质槽时不允许改材质。
    core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
    const std::string chosen = mat_item_ids_[static_cast<size_t>(index)];
    if (chosen.empty() || layers.slots()[static_cast<size_t>(slot)].material_id == chosen) return;
    ctx_.history.pushUndo(Str::UndoTerrainMaterialSlot);
    // 换材质只清空材质参数覆盖，保留该槽的纹理打乱设置。
    const float keep_jitter = layers.slotUvJitter(slot);
    layers.slots()[static_cast<size_t>(slot)].material_id = chosen;
    layers.slots()[static_cast<size_t>(slot)].clearOverrides();
    layers.setSlotUvJitter(slot, keep_jitter);
    // 立即把下拉索引与本槽同步为一致状态，避免下一帧又被“槽 -> 下拉”的同步逻辑覆盖回去。
    mat_sync_slot_ = slot;
    mat_sync_slot_material_ = chosen;
    mat_index_ = index;
    ctx_.status.setStatus(trf(Str::StatusTerrainMaterialSlotAdded, materialDisplayName(chosen).c_str()));
}

void TerrainSectionPanel::applyUvJitter(float jitter) {
    const int slot = selectedMaterialSlot();
    if (slot < 0) return;
    core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
    const float value = std::clamp(jitter, 0.0f, 1.0f);
    const float previous = layers.slotUvJitter(slot);
    if (std::fabs(previous - value) <= 1e-4f) return;
    // 拖动滑块会连续触发：每次拖动（按下到松开）只在第一次变化时压入撤销。
    if (!mat_uv_jitter_dragging_) {
        ctx_.history.pushUndo(Str::UndoTerrainMaterialSlot);
        mat_uv_jitter_dragging_ = true;
    }
    layers.setSlotUvJitter(slot, value);
    mat_uv_jitter_slot_ = slot;
    mat_uv_jitter_synced_ = layers.slotUvJitter(slot);
    mat_uv_jitter_ = mat_uv_jitter_synced_;
}

bool TerrainSectionPanel::slotUsesTerrainMaterial(int slot) const {
    const core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
    if (slot < 0 || slot >= layers.slotCount()) return false;
    const std::string id = layers.slots()[static_cast<size_t>(slot)].material_id.empty()
                               ? std::string("builtin:terrain_default")
                               : layers.slots()[static_cast<size_t>(slot)].material_id;
    const core::MaterialAsset* material = ctx_.materials.materials_.find(id);
    return material && core::materialSupportsTerrainParameters(*material);
}

void TerrainSectionPanel::applyTerrainParam(int index, float value) {
    if (index < 0 || index >= kTerrainParamCount) return;
    const int selected = selectedMaterialSlot();
    const int slot = selected >= 0 ? selected : 0;
    if (slot < 0 || slot >= ctx_.document.world_.terrainMaterials().slotCount() || !slotUsesTerrainMaterial(slot)) {
        return;
    }
    const float clamped = std::clamp(value, kTerrainParamMin[index], kTerrainParamMax[index]);
    if (std::fabs(clamped - mat_param_synced_[index]) <= 1e-4f) return;
    if (!mat_param_dragging_) {
        ctx_.history.pushUndo(Str::UndoTerrainMaterialSlot);
        mat_param_dragging_ = true;
    }
    core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
    layers.slots()[static_cast<size_t>(slot)].setParam(kTerrainParamNames[index],
                                                       core::Vec4(clamped, clamped, clamped, 1.0f));
    mat_param_slot_ = slot;
    mat_param_synced_[index] = clamped;
    mat_param_values_[index] = clamped;
}

void TerrainSectionPanel::drawSculptIcon(core::Ui& ui, int index, int cx, int cy, core::Rgba color) {
    const int x0 = cx - 9;
    const int x1 = cx + 9;
    if (index == 0 || index == 1) {
        const int dir = index == 0 ? -1 : 1;
        const int tip_y = cy + dir * 8;
        const int base_y = cy - dir * 7;
        ui.lineThick(static_cast<float>(cx), static_cast<float>(base_y), static_cast<float>(cx),
                     static_cast<float>(tip_y), color, 2);
        ui.lineThick(static_cast<float>(cx), static_cast<float>(tip_y), static_cast<float>(cx - 5),
                     static_cast<float>(tip_y - dir * 6), color, 2);
        ui.lineThick(static_cast<float>(cx), static_cast<float>(tip_y), static_cast<float>(cx + 5),
                     static_cast<float>(tip_y - dir * 6), color, 2);
        return;
    }
    if (index == 2) {
        for (int x = x0; x < x1; ++x) {
            const float fx = static_cast<float>(x - cx) * 0.32f;
            const int y0 = cy + static_cast<int>(std::lround(std::sin(fx) * 4.0f));
            const int y1 = cy + static_cast<int>(std::lround(std::sin((fx + 0.32f)) * 4.0f));
            ui.lineThick(static_cast<float>(x), static_cast<float>(y0), static_cast<float>(x + 1),
                         static_cast<float>(y1), color, 2);
        }
        return;
    }
    if (index == 3) {
        ui.lineThick(static_cast<float>(x0), static_cast<float>(cy + 4), static_cast<float>(x1),
                     static_cast<float>(cy + 4), color, 2);
        ui.fill(cx - 6, cy - 1, 12, 3, color);
        ui.fill(cx - 9, cy - 1, 2, 4, color);
        ui.fill(cx + 7, cy - 1, 2, 4, color);
        return;
    }
    if (index == 4) {
        for (int i = 0; i < 5; ++i) {
            const int x = x0 + i * 4;
            const int h = (i % 2 == 0) ? 5 : 8;
            ui.fill(x, cy - h, 2, h * 2, color);
        }
        return;
    }
    // Steepen：陡坡与坡顶/坡底标记，表达坡度被放大。
    ui.lineThick(static_cast<float>(x0), static_cast<float>(cy + 7), static_cast<float>(x1 - 1),
                 static_cast<float>(cy - 8), color, 2);
    ui.lineThick(static_cast<float>(x0), static_cast<float>(cy + 7), static_cast<float>(x1),
                 static_cast<float>(cy + 7), color, 1);
    ui.lineThick(static_cast<float>(x1 - 3), static_cast<float>(cy - 8), static_cast<float>(x1),
                 static_cast<float>(cy - 8), color, 1);
    ui.lineThick(static_cast<float>(x0 - 1), static_cast<float>(cy + 3), static_cast<float>(x0 - 1),
                 static_cast<float>(cy + 7), color, 1);
}

void TerrainSectionPanel::postDraw() {
    if (!scroll_view_ || !scroll_view_->visible) return;
    const core::MouseState& mouse = ctx_.input.mouse;
    if (mouse.y < scroll_view_->y() || mouse.y >= scroll_view_->y() + scroll_view_->height()) return;
    const Str tooltips[6] = {Str::SculptRaise, Str::SculptLower, Str::SculptSmooth,
                             Str::SculptFlatten, Str::SculptNoise, Str::SculptSteepen};
    int hovered = -1;
    for (int i = 0; i < 6; ++i) {
        core::UiIconButton* button = sculpt_buttons_[i];
        if (!button || !button->visible) continue;
        if (mouse.x >= button->x() && mouse.x < button->x() + button->width() && mouse.y >= button->y() &&
            mouse.y < button->y() + button->height()) {
            hovered = i;
            break;
        }
    }
    if (hovered < 0) return;
    const char* text = tr(tooltips[hovered]);
    core::Ui& ui = ctx_.ui;
    const int text_w = ui.textWidth(text, 12);
    const int box_w = text_w + 16;
    const int box_h = 24;
    int bx = sculpt_buttons_[hovered]->x() + sculpt_buttons_[hovered]->width() / 2 - box_w / 2;
    bx = std::clamp(bx, 4, std::max(4, ctx_.ui.screenWidth() - box_w - 4));
    int by = sculpt_buttons_[hovered]->y() + sculpt_buttons_[hovered]->height() + 6;
    if (by + box_h > ctx_.ui.screenHeight() - 4) by = sculpt_buttons_[hovered]->y() - box_h - 6;
    ui.fill(bx + 2, by + 2, box_w, box_h, core::rgba(0, 0, 0, 90));
    ui.fill(bx, by, box_w, box_h, theme::palette().panel_bg_soft);
    ui.stroke(bx, by, box_w, box_h, theme::palette().panel_border);
    ui.text(bx + 8, by + 3, text, theme::palette().text, 12);
}

bool TerrainSectionPanel::drawTileDeleteButton(core::Ui& ui, int id, int x, int y, int w, int h, bool available) {
    core::Ui::ButtonColors transparent_button;
    transparent_button.background = core::rgba(0, 0, 0, 0);
    transparent_button.hover = core::rgba(0, 0, 0, 0);
    transparent_button.pressed = core::rgba(0, 0, 0, 0);
    transparent_button.border = core::rgba(0, 0, 0, 0);
    transparent_button.text = core::rgba(0, 0, 0, 0);
    const bool clicked = ui.buttonEnabled(id, x, y, w, h, "", false, &transparent_button, true);
    const bool hover = available && ui.mouseOver(x, y, w, h);
    const int cx = x + w / 2;
    const int cy = y + h / 2;
    const core::Rgba icon =
        available ? (hover ? core::rgba(128, 132, 139, 255) : core::rgba(94, 98, 105, 255))
                  : core::rgba(82, 84, 90, 150);
    ui.fill(cx - 6, cy - 6, 12, 2, icon);
    ui.fill(cx - 2, cy - 8, 4, 2, icon);
    ui.stroke(cx - 5, cy - 3, 10, 10, icon);
    ui.fill(cx - 2, cy - 1, 1, 6, icon);
    ui.fill(cx + 1, cy - 1, 1, 6, icon);
    return clicked;
}

void TerrainSectionPanel::requestDeleteTile(const core::TileCoord& tile) {
    if (!ctx_.document.world_.tileIsActive(tile)) {
        ctx_.status.setStatus(tr(Str::StatusTerrainTileNoSelection));
        return;
    }
    if (ctx_.document.world_.activeTileCount() <= 1) {
        ctx_.status.setStatus(tr(Str::StatusTerrainTileLast));
        return;
    }
    ConfirmRequest request;
    request.message = tr(Str::TerrainTileDeleteRisk);
    request.on_confirm = [this, tile](bool) {
        if (!ctx_.document.world_.tileIsActive(tile) || ctx_.document.world_.activeTileCount() <= 1) {
            ctx_.status.setStatus(tr(Str::StatusTerrainTileLast));
            return;
        }
        ctx_.history.pushUndo(Str::UndoTerrainTileDelete);
        if (!ctx_.document.world_.deleteMapTile(tile)) {
            ctx_.status.setStatus(tr(Str::StatusTerrainTileLast));
            return;
        }
        if (ctx_.tool.tile_selected_ && ctx_.tool.selected_tile_x_ == tile.x &&
            ctx_.tool.selected_tile_z_ == tile.z) {
            ctx_.tool.tile_selected_ = false;
        }
        ctx_.status.setStatus(trf(Str::StatusTerrainTileDeleted, tile.x, tile.z));
    };
    ctx_.dialogs.requestConfirm(std::move(request));
}

std::string TerrainSectionPanel::rebuildMaterialItems() {
    bool list_rebuilt = false;
    if (mat_list_revision_ != ctx_.materials.materials_.revision() || mat_item_ids_.empty()) {
        mat_list_revision_ = ctx_.materials.materials_.revision();
        mat_item_labels_.clear();
        mat_item_ids_.clear();
        const std::string builtin_tag = std::string(" [") + pick("内置", "Built-in") + "]";
        for (const core::MaterialAsset* material : ctx_.materials.materials_.builtinMaterials()) {
            if (!material || material->id == "builtin:mesh_pbr") continue;
            mat_item_labels_.push_back(material->name + builtin_tag);
            mat_item_ids_.push_back(material->id);
        }
        for (const core::MaterialAsset* material : ctx_.materials.materials_.projectMaterials()) {
            if (!material) continue;
            mat_item_labels_.push_back(material->name);
            mat_item_ids_.push_back(material->id);
        }
        const std::string instance_tag = std::string(" [") + pick("实例", "Instance") + "]";
        for (const core::MaterialAsset* material : ctx_.materials.materials_.instanceMaterials()) {
            if (!material) continue;
            mat_item_labels_.push_back(material->name + instance_tag);
            mat_item_ids_.push_back(material->id);
        }
        mat_item_ptrs_.clear();
        for (const std::string& label : mat_item_labels_) mat_item_ptrs_.push_back(label.c_str());
        mat_dd_->setRawItems(mat_item_ptrs_.data(), static_cast<int>(mat_item_ptrs_.size()));
        list_rebuilt = true;
    }
    const core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
    const int slot = selectedMaterialSlot();
    if (slot < 0) {
        // 未选中材质槽：下拉框留空，不擅自把底色槽当作选中项。
        mat_sync_slot_ = -1;
        mat_sync_slot_material_.clear();
        mat_index_ = -1;
        return std::string();
    }
    const std::string current_id = layers.slots()[static_cast<size_t>(slot)].material_id.empty()
                                       ? std::string("builtin:terrain_default")
                                       : layers.slots()[static_cast<size_t>(slot)].material_id;
    const int item_count = static_cast<int>(mat_item_ids_.size());
    int expected_index = 0;
    for (int i = 0; i < item_count; ++i) {
        if (mat_item_ids_[static_cast<size_t>(i)] == current_id) {
            expected_index = i;
            break;
        }
    }
    // 下拉弹出列表在本帧 UI 绘制末尾才写回 mat_index_，而本函数在面板绘制开头执行：
    // 若同一槽位/材质下 mat_index_ 被改成其它条目，说明用户在弹出列表里选择了新材质，
    // 立即应用到当前槽；否则（切槽、撤销、材质列表刷新等）按槽位状态回填下拉索引。
    const bool same_context = slot == mat_sync_slot_ && current_id == mat_sync_slot_material_;
    if (!list_rebuilt && same_context && mat_index_ >= 0 && mat_index_ < item_count &&
        mat_index_ != expected_index) {
        applyMaterialChoice(mat_index_);
        return current_id;
    }
    if (list_rebuilt || !same_context) {
        mat_sync_slot_ = slot;
        mat_sync_slot_material_ = current_id;
        mat_index_ = expected_index;
    }
    return current_id;
}

void TerrainSectionPanel::drawSelf(core::Ui& ui) {
    (void)ui;
    const int tab_h = 28;
    const int gap = 4;
    const int tab_w = (width() - gap) / 2;
    if (subtab_terrain_) {
        subtab_terrain_->setBounds(x(), y(), tab_w, tab_h);
        subtab_terrain_->setLabel(pick("地形编辑", "Terrain"));
        subtab_terrain_->setActive(!ctx_.tool.vegetation_browser_);
    }
    if (subtab_vegetation_) {
        subtab_vegetation_->setBounds(x() + tab_w + gap, y(), width() - tab_w - gap, tab_h);
        subtab_vegetation_->setLabel(pick("植被浏览器", "Vegetation"));
        subtab_vegetation_->setActive(ctx_.tool.vegetation_browser_);
    }
    const int content_y = y() + tab_h + 6;
    const int content_h = std::max(0, height() - tab_h - 6);
    if (scroll_view_) {
        scroll_view_->visible = !ctx_.tool.vegetation_browser_;
        scroll_view_->setBounds(x(), content_y, width(), content_h);
    }
    if (vegetation_view_) {
        vegetation_view_->visible = ctx_.tool.vegetation_browser_;
        vegetation_view_->setBounds(x(), content_y, width(), content_h);
    }
}

void TerrainSectionPanel::drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                      int viewport_h, float scroll) {
    (void)viewport_h;
    const int cx = viewport_x;
    const int cw = viewport_w;
    int cy = viewport_y - static_cast<int>(scroll);
    if (ctx_.ui.isInputPhase() && !ctx_.input.mouse.left) mat_param_dragging_ = false;

    // 材质槽不默认选中：未选中（-1）或越界时保持 -1，不擅自回退到底色槽 0；
    // 仅剩底色槽时退出涂抹（含移除绘制）；未选中槽但开着移除绘制时仍可涂抹擦除。
    {
        const int slot_total = ctx_.document.world_.terrainMaterials().slotCount();
        if (ctx_.tool.terrain_material_slot_ < 0 || ctx_.tool.terrain_material_slot_ >= slot_total) {
            ctx_.tool.terrain_material_slot_ = -1;
        }
        if (slot_total <= 1) {
            ctx_.tool.terrain_material_erase_ = false;
            ctx_.tool.terrain_material_paint_ = false;
        } else if (ctx_.tool.terrain_material_erase_) {
            ctx_.tool.terrain_material_paint_ = true;
        } else if (ctx_.tool.terrain_material_slot_ < 0) {
            ctx_.tool.terrain_material_paint_ = false;
        }
    }

    header_->setBounds(cx, cy, cw, 0);
    header_->setText(tr(Str::HeaderSculpt));
    cy += 18;

    const int bw = (cw - 5 * 4) / 6;
    const bool painting = ctx_.tool.terrain_material_paint_;
    for (int i = 0; i < 6; ++i) {
        const int bx = cx + i * (bw + 4);
        sculpt_buttons_[i]->setBounds(bx, cy, bw, 28);
        sculpt_buttons_[i]->setActive(!painting && static_cast<int>(ctx_.tool.sculpt_mode_) == i);
    }
    cy += 38;

    radius_slider_->setBounds(cx, cy, cw, 30);
    radius_slider_->setLabel(tr(Str::SliderBrushRadius));
    radius_slider_->setSuffix(" m");
    cy += 38;
    strength_slider_->setBounds(cx, cy, cw, 30);
    strength_slider_->setLabel(tr(Str::SliderBrushStrength));
    strength_slider_->setSuffix("");
    cy += 42;

    const int half = cw / 2 - 4;
    hills_button_->setBounds(cx, cy, half, 24);
    hills_button_->setLabel(tr(Str::ButtonGenerateHills));
    flatten_button_->setBounds(cx + half + 8, cy, half, 24);
    flatten_button_->setLabel(tr(Str::ButtonFlattenAll));
    cy += 32;

    if (ctx_.tool.tile_selected_) {
        const core::TileCoord selected{ctx_.tool.selected_tile_x_, ctx_.tool.selected_tile_z_};
        if (!ctx_.document.world_.tileIsActive(selected)) ctx_.tool.tile_selected_ = false;
    }
    tile_header_->setBounds(cx, cy, cw - 30, 0);
    tile_header_->setText(tr(Str::TerrainTileListHeader));
    cy += 22;
    const core::World& tile_world = ctx_.document.world_;
    const core::MouseState& tile_mouse = ctx_.input.mouse;
    const int active_tiles = tile_world.activeTileCount();
    const bool can_delete = active_tiles > 1;
    int tile_row = 0;
    for (int iz = 0; iz < tile_world.tilesZ(); ++iz) {
        for (int ix = 0; ix < tile_world.tilesX(); ++ix) {
            const core::TileCoord tile{tile_world.tileOriginX() + ix, tile_world.tileOriginZ() + iz};
            if (!tile_world.tileIsActive(tile)) continue;
            const std::string tile_label = trf(Str::TerrainTileRow, tile.x, tile.z);
            const bool selected = ctx_.tool.tile_selected_ && ctx_.tool.selected_tile_x_ == tile.x &&
                                  ctx_.tool.selected_tile_z_ == tile.z;
            const int row_id = ui_id_ranges::kTerrainPanel.row(tile_row);
            const int row_width = cw - 34;
            const bool row_clicked = ui.listRow(row_id, cx, cy, row_width, 24, tile_label.c_str(), selected);
            if (ui.isInputPhase() && row_clicked) {
                if (selected) {
                    ctx_.tool.tile_selected_ = false;
                } else {
                    ctx_.tool.tile_selected_ = true;
                    ctx_.tool.selected_tile_x_ = tile.x;
                    ctx_.tool.selected_tile_z_ = tile.z;
                }
            }
            if (selected && ui.isInputPhase() && tile_mouse.right_pressed && tile_mouse.x >= cx &&
                tile_mouse.x < cx + row_width && tile_mouse.y >= cy && tile_mouse.y < cy + 24) {
                ctx_.tool.tile_selected_ = false;
            }
            const int delete_id = ui_id_ranges::kTerrainPanel.secondaryRow(tile_row);
            if (drawTileDeleteButton(ui, delete_id, cx + cw - 30, cy, 28, 24, can_delete)) {
                ctx_.tool.tile_selected_ = true;
                ctx_.tool.selected_tile_x_ = tile.x;
                ctx_.tool.selected_tile_z_ = tile.z;
                requestDeleteTile(tile);
            }
            cy += 26;
            ++tile_row;
        }
    }
    cy += 4;
    tile_hint_label_->setBounds(cx, cy, cw, 0);
    tile_hint_label_->setText(tr(Str::TerrainTileDeleteHint));
    tile_hint_label_->setColorOverride(true, theme::palette().text_faint);
    cy += 20;

    // ---- 地形材质槽区 ----
    core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
    const int slot_count = layers.slotCount();
    rebuildMaterialItems();

    mat_header_->setBounds(cx, cy, cw, 0);
    mat_header_->setText(tr(Str::TerrainMaterialHeader));
    cy += 18;

    mat_label_->setBounds(cx, cy, cw, 16);
    mat_label_->setText(tr(Str::TerrainMaterialSlotLabel));
    mat_label_->setColorOverride(true, theme::palette().text_dim);
    cy += 18;
    mat_dd_->setBounds(cx, cy, cw, 24);
    cy += 30;

    // 添加/移除按钮（各占一半）。不可用时置灰：槽已满时禁用添加，选中底色槽或仅剩底色槽时禁用移除。
    {
        const int gap = 4;
        const int btn_w = (cw - gap) / 2;
        mat_add_->setBounds(cx, cy, btn_w, 24);
        mat_add_->setLabel(tr(Str::TerrainMaterialAdd));
        mat_add_->setEnabled(slot_count < core::kMaxTerrainMaterialSlots);
        mat_remove_->setBounds(cx + btn_w + gap, cy, btn_w, 24);
        mat_remove_->setLabel(tr(Str::TerrainMaterialRemove));
        mat_remove_->setEnabled(ctx_.tool.terrain_material_slot_ > 0 && slot_count > 1);
        cy += 30;
    }

    // 材质槽列表：每行一个槽（底色槽 0 也可选中，选中后涂抹即擦除）；自定义名称优先于材质名显示。
    int row_count = 0;
    for (int i = 0; i < kMaxSlotRows && i < slot_count; ++i) {
        core::UiListRow* row = mat_slot_rows_[i];
        const core::MaterialSlot& slot = layers.slots()[static_cast<size_t>(i)];
        const std::string custom = layers.slotName(i);
        const std::string shown = custom.empty() ? materialDisplayName(slot.material_id)
                                                  : custom + " (" + materialDisplayName(slot.material_id) + ")";
        std::string label = formatString("%d  %s", i + 1, shown.c_str());
        if (i == 0) label = std::string(tr(Str::TerrainMaterialBaseSlot)) + " · " + shown;
        row->visible = true;
        row->setBounds(cx, cy, cw, 20);
        row->setLabel(label.c_str());
        row->setActive(i == ctx_.tool.terrain_material_slot_);
        cy += 22;
        ++row_count;
    }
    for (int i = row_count; i < kMaxSlotRows; ++i) mat_slot_rows_[i]->visible = false;

    // 移除绘制（擦除笔刷）开关：选中后左键涂抹把遮罩移除并显示默认材质；仅剩底色槽时置灰。
    mat_erase_brush_->setBounds(cx, cy, cw, 24);
    mat_erase_brush_->setLabel(tr(Str::TerrainMaterialEraseBrush));
    mat_erase_brush_->setActive(ctx_.tool.terrain_material_erase_);
    mat_erase_brush_->setEnabled(slot_count > 1);
    cy += 30;

    // 当前选中槽的重命名：仅在选中槽或外部名称变化时回填输入框，不打断正在输入的文本。
    {
        const int slot = selectedMaterialSlot();
        const std::string current_name = slot >= 0 ? layers.slotName(slot) : std::string();
        if (slot != mat_name_slot_ || current_name != mat_name_synced_) {
            mat_name_slot_ = slot;
            mat_name_synced_ = current_name;
            mat_name_edit_ = current_name;
        }
        mat_name_label_->setBounds(cx, cy, cw, 14);
        mat_name_label_->setText(tr(Str::TerrainMaterialNameLabel));
        mat_name_label_->setColorOverride(true, theme::palette().text_dim);
        cy += 16;
        mat_name_field_->setBounds(cx, cy, cw, 20);
        cy += 26;
        // 当前槽的纹理打乱强度：仅在选中槽或外部值变化时回填，不打断正在拖动滑块。
        if (ctx_.ui.isInputPhase() && !ctx_.input.mouse.left) mat_uv_jitter_dragging_ = false;
        const float current_jitter = slot >= 0 ? layers.slotUvJitter(slot) : 0.0f;
        if (slot != mat_uv_jitter_slot_ || current_jitter != mat_uv_jitter_synced_) {
            mat_uv_jitter_slot_ = slot;
            mat_uv_jitter_synced_ = current_jitter;
            mat_uv_jitter_ = current_jitter;
        }
        mat_uv_jitter_slider_->setBounds(cx, cy, cw, 30);
        cy += 36;
        // 未选中材质槽时隐藏槽专属控件（重命名输入框、纹理打乱滑块），避免误改底色槽。
        const bool has_slot = slot >= 0;
        mat_name_label_->visible = has_slot;
        mat_name_field_->visible = has_slot;
        mat_uv_jitter_slider_->visible = has_slot;
    }

    mat_hint_->setBounds(cx, cy, cw, 0);
    if (painting) {
        mat_hint_->setText(tr(ctx_.tool.terrain_material_erase_ ? Str::HintTerrainMaterialEraseBrush
                                                                 : Str::HintTerrainMaterialPaint));
        mat_hint_->setColorOverride(true, theme::palette().accent);
    } else if (slot_count <= 1) {
        mat_hint_->setText(tr(Str::TerrainMaterialNeedMore));
        mat_hint_->setColorOverride(true, theme::palette().text_faint);
    } else {
        mat_hint_->setText("");
    }
    cy += 22;

    // ---- 内置地形材质参数（作用于当前选中的地形材质槽；未选槽时作用于底色槽） ----
    {
        const int selected = selectedMaterialSlot();
        const int param_slot = selected >= 0 ? selected : 0;
        const bool show_params = param_slot >= 0 && slotUsesTerrainMaterial(param_slot);
        mat_params_header_->visible = show_params;
        mat_params_hint_->visible = show_params;
        for (int i = 0; i < kTerrainParamCount; ++i) mat_param_sliders_[i]->visible = show_params;
        if (!show_params) {
            mat_param_slot_ = -2;
        } else {
            mat_params_header_->setBounds(cx, cy, cw, 0);
            mat_params_header_->setText(tr(Str::TerrainMaterialParamsHeader));
            cy += 18;
            const core::MaterialSlot& slot = layers.slots()[static_cast<size_t>(param_slot)];
            const std::string material_id =
                slot.material_id.empty() ? std::string("builtin:terrain_default") : slot.material_id;
            const core::MaterialAsset* material = ctx_.materials.materials_.find(material_id);
            for (int i = 0; i < kTerrainParamCount; ++i) {
                float default_value = kTerrainParamDefaults[i];
                if (material) {
                    for (const core::MaterialParamInfo& info : core::enumerateMaterialParams(*material)) {
                        if (info.name == kTerrainParamNames[i]) {
                            default_value = info.default_value.x;
                            break;
                        }
                    }
                }
                const core::MaterialParamOverride* override_value = slot.findParam(kTerrainParamNames[i]);
                const float current = override_value ? override_value->value.x : default_value;
                if (param_slot != mat_param_slot_ || std::fabs(current - mat_param_synced_[i]) > 1e-4f) {
                    mat_param_values_[i] = current;
                    mat_param_synced_[i] = current;
                }
                core::UiSlider* slider = mat_param_sliders_[i];
                slider->setLabel(tr(kTerrainParamLabels[i]));
                slider->setSuffix(kTerrainParamSuffixes[i]);
                slider->setBounds(cx, cy, cw, 30);
                cy += 34;
            }
            mat_param_slot_ = param_slot;
            mat_params_hint_->setBounds(cx, cy, cw, 0);
            mat_params_hint_->setText(pick("参数将随当前材质槽保存", "Saved with the selected material slot"));
            mat_params_hint_->setColorOverride(true, theme::palette().text_faint);
            cy += 18;
        }
    }

    separator_->setBounds(cx, cy, cw, 1);
    cy += 10;

    cursor_label_->setBounds(cx, cy, cw, 16);
    if (ctx_.interaction.hover_valid_) {
        cursor_label_->setText(trf(Str::CursorHeight, static_cast<double>(ctx_.interaction.hover_point_.y)));
        cursor_label_->setColorOverride(true, theme::palette().text_dim);
    } else {
        cursor_label_->setText(tr(Str::CursorOffTerrain));
        cursor_label_->setColorOverride(true, theme::palette().text_faint);
    }
    cy += 18;
    peak_label_->setBounds(cx, cy, cw, 16);
    peak_label_->setText(trf(Str::PeakHeight, static_cast<double>(ctx_.document.world_.terrain().maxHeight())));
    peak_label_->setColorOverride(true, theme::palette().text_faint);
    cy += 18;
    if (scroll_view_) scroll_view_->setContentHeight(static_cast<float>(cy + static_cast<int>(scroll) - viewport_y + 8));
}

}  // namespace editor
}  // namespace cec
