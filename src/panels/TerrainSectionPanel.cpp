#include "panels/TerrainSectionPanel.h"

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
#include "ui/Theme.h"

namespace cec {
namespace editor {

TerrainSectionPanel::TerrainSectionPanel(EditorContext& ctx) : ctx_(ctx) {
    header_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 5; ++i) {
        core::UiButton* button =
            static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
        sculpt_buttons_[i] = button;
        button->setOnClick([this, i]() { ctx_.tool.sculpt_mode_ = static_cast<core::SculptMode>(i); });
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
    mat_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 11)));
    mat_dd_ = static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&mat_index_)));
    mat_dd_->setOnChange([this](int index) {
        if (index < 0 || index >= static_cast<int>(mat_item_ids_.size())) return;
        ctx_.document.world_.terrainMaterial().material_id = mat_item_ids_[static_cast<size_t>(index)];
        ctx_.document.world_.terrainMaterial().clearOverrides();
    });
    mat_edit_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    mat_edit_->setOnClick([this]() {
        std::string id = ctx_.document.world_.terrainMaterial().material_id;
        if (id.empty()) id = "builtin:terrain";
        ctx_.workbenches.openMaterialEditor(id);
    });
}

void TerrainSectionPanel::rebuildMaterialItems() {
    if (mat_list_revision_ == ctx_.materials.materials_.revision() && !mat_item_ids_.empty()) return;
    mat_list_revision_ = ctx_.materials.materials_.revision();
    mat_item_labels_.clear();
    mat_item_ids_.clear();
    const std::string builtin_tag = std::string(" [") + pick("内置", "Built-in") + "]";
    for (const core::MaterialAsset* material : ctx_.materials.materials_.builtinMaterials()) {
        if (!material) continue;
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
}

void TerrainSectionPanel::drawSelf(core::Ui& ui) {
    (void)ui;
    int cx = ctx_.layout.left_panel_.x + 14;
    int cw = ctx_.layout.left_panel_.w - 28;
    int cy = ctx_.dock.docker_content_y_;

    header_->setBounds(cx, cy, cw, 0);
    header_->setText(tr(Str::HeaderSculpt));
    cy += 18;

    const Str modes[5] = {Str::SculptRaise, Str::SculptLower, Str::SculptSmooth, Str::SculptFlatten, Str::SculptNoise};
    const int bw = cw / 3 - 4;
    for (int i = 0; i < 5; ++i) {
        const int bx = cx + (i % 3) * (bw + 6);
        const int by = cy + (i / 3) * 28;
        sculpt_buttons_[i]->setBounds(bx, by, bw, 24);
        sculpt_buttons_[i]->setLabel(tr(modes[i]));
        sculpt_buttons_[i]->setActive(static_cast<int>(ctx_.tool.sculpt_mode_) == i);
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
    cy += 26;

    rebuildMaterialItems();
    {
        std::string current_id = ctx_.document.world_.terrainMaterial().material_id;
        if (current_id.empty()) current_id = "builtin:terrain";
        mat_index_ = 0;
        for (int i = 0; i < static_cast<int>(mat_item_ids_.size()); ++i) {
            if (mat_item_ids_[static_cast<size_t>(i)] == current_id) {
                mat_index_ = i;
                break;
            }
        }
        mat_label_->setBounds(cx, cy, cw, 16);
        mat_label_->setText(pick("地形材质槽", "Terrain material slot"));
        mat_label_->setColorOverride(true, theme::palette().text_dim);
        cy += 18;
        mat_dd_->setBounds(cx, cy, cw, 24);
        cy += 30;
        mat_edit_->setBounds(cx, cy, cw, 24);
        mat_edit_->setLabel(pick("编辑材质", "Edit Material"));
        cy += 30;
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
}

}  // namespace editor
}  // namespace cec