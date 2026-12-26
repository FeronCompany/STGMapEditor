#include "panels/TerrainSectionPanel.h"

#include <algorithm>
#include <memory>
#include <string>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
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
#include "app/EditorFormat.h"
#include "scene/TerrainMaterials.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

TerrainSectionPanel::TerrainSectionPanel(EditorContext& ctx) : ctx_(ctx) {
    header_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 5; ++i) {
        core::UiButton* button =
            static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
        sculpt_buttons_[i] = button;
        button->setOnClick([this, i]() {
            // 选择雕刻模式即退出材质涂抹（含移除绘制），回到雕刻工具。
            ctx_.tool.sculpt_mode_ = static_cast<core::SculptMode>(i);
            ctx_.tool.terrain_material_paint_ = false;
            ctx_.tool.terrain_material_erase_ = false;
        });
    }

    radius_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(&ctx_.tool.brush_radius_, 3.0f, 90.0f)));
    strength_slider_ = static_cast<core::UiSlider*>(
        addChild(std::make_unique<core::UiSlider>(&ctx_.tool.brush_strength_, 0.05f, 3.0f)));

    hills_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    hills_button_->setOnClick([this]() {
        ctx_.history.pushUndo(Str::UndoGenerateHills);
        ctx_.document.world_.terrain().generateHills(16.0f, static_cast<int>(ctx_.history.undoStackSize()) * 7919 + 17);
        ctx_.status.setStatus(tr(Str::StatusHillsGenerated));
    });
    flatten_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    flatten_button_->setOnClick([this]() {
        ctx_.history.pushUndo(Str::UndoFlattenAll);
        ctx_.document.world_.terrain().reset(0.0f);
        ctx_.status.setStatus(tr(Str::StatusTerrainFlattened));
    });
    undo_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    undo_button_->setOnClick([this]() { ctx_.history.undo(); });

    show_regions_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    show_regions_box_->setOnChange([this](bool value) {
        ctx_.view.show_regions_ = value;
        ctx_.project_workflow.persistEditorMetadata();
    });
    show_contours_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    show_contours_box_->setOnChange([this](bool value) {
        ctx_.view.show_contours_ = value;
        ctx_.project_workflow.persistEditorMetadata();
    });
    antialias_box_ = static_cast<core::UiCheckbox*>(addChild(std::make_unique<core::UiCheckbox>("", false)));
    antialias_box_->setOnChange([this](bool value) { ctx_.preferences.setAntialiasEnabled(value); });

    separator_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));
    cursor_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    peak_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));

    // ---- 地形材质槽：通过涂抹覆盖区域决定每片区域使用的材质 ----
    mat_header_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    mat_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
    mat_dd_ = static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&mat_index_)));
    mat_add_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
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
        ctx_.status.setStatus(trf(Str::StatusTerrainMaterialSlotAdded, materialDisplayName(layers.slots()[static_cast<size_t>(added)].material_id).c_str()));
    });
    mat_remove_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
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
    mat_erase_brush_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    mat_erase_brush_->setOnClick([this]() {
        const int slot_total = ctx_.document.world_.terrainMaterials().slotCount();
        if (slot_total <= 1) {
            ctx_.status.setStatus(tr(Str::TerrainMaterialNeedMore));
            return;
        }
        ctx_.tool.terrain_material_erase_ = !ctx_.tool.terrain_material_erase_;
        ctx_.tool.terrain_material_paint_ = ctx_.tool.terrain_material_erase_;
    });
    mat_name_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
    mat_name_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&mat_name_edit_)));
    mat_name_field_->setOnChange([this](const std::string& value) {
        const int slot = selectedMaterialSlot();
        if (slot < 0) return;
        core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
        layers.setSlotName(slot, value);
        mat_name_synced_ = layers.slotName(slot);
    });
    mat_uv_jitter_slider_ =
        static_cast<core::UiSlider*>(addChild(std::make_unique<core::UiSlider>(&mat_uv_jitter_, 0.0f, 1.0f)));
    mat_uv_jitter_slider_->setLabel(tr(Str::TerrainMaterialUvJitterLabel));
    mat_uv_jitter_slider_->setSuffix("");
    mat_uv_jitter_slider_->setOnChange([this](float value) { applyUvJitter(value); });
    mat_hint_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
    for (int i = 0; i < kMaxSlotRows; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
        mat_slot_rows_[i] = row;
        row->setOnClick([this, i]() {
            const core::TerrainMaterialSet& layers = ctx_.document.world_.terrainMaterials();
            if (i >= layers.slotCount()) return;
            ctx_.tool.terrain_material_slot_ = i;
            // 左键选中材质槽即进入涂抹模式（右键结束）；选中底色槽时涂抹为擦除。
            ctx_.tool.terrain_material_paint_ = true;
            ctx_.tool.terrain_material_erase_ = false;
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
    int cx = ctx_.layout.left_panel_.x + 14;
    int cw = ctx_.layout.left_panel_.w - 28;
    int cy = ctx_.dock.docker_content_y_;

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

    const Str modes[5] = {Str::SculptRaise, Str::SculptLower, Str::SculptSmooth, Str::SculptFlatten, Str::SculptNoise};
    const int bw = cw / 3 - 4;
    const bool painting = ctx_.tool.terrain_material_paint_;
    for (int i = 0; i < 5; ++i) {
        const int bx = cx + (i % 3) * (bw + 6);
        const int by = cy + (i / 3) * 28;
        sculpt_buttons_[i]->setBounds(bx, by, bw, 24);
        sculpt_buttons_[i]->setLabel(tr(modes[i]));
        sculpt_buttons_[i]->setActive(!painting && static_cast<int>(ctx_.tool.sculpt_mode_) == i);
    }
    cy += 62;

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

    undo_button_->setBounds(cx, cy, cw, 24);
    undo_button_->setLabel(trf(Str::ButtonUndo, static_cast<int>(ctx_.history.undoStackSize())));
    cy += 34;

    show_regions_box_->setBounds(cx, cy, cw, 18);
    show_regions_box_->setLabel(tr(Str::CheckShowRegions));
    show_regions_box_->setValue(ctx_.view.show_regions_);
    cy += 24;
    show_contours_box_->setBounds(cx, cy, cw, 18);
    show_contours_box_->setLabel(tr(Str::CheckShowGrid));
    show_contours_box_->setValue(ctx_.view.show_contours_);
    cy += 24;
    antialias_box_->setBounds(cx, cy, cw, 18);
    antialias_box_->setLabel(tr(Str::CheckAntiAlias));
    antialias_box_->setValue(ctx_.preferences.effectiveGraphics().aa != core::AntiAliasing::Off);
    cy += 28;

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
        if (!ctx_.input.mouse.left) mat_uv_jitter_dragging_ = false;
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
}

}  // namespace editor
}  // namespace cec
