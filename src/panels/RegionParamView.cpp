#include "panels/RegionParamView.h"

#include <memory>
#include <string>

#include "app/EditorFormat.h"
#include "editor/EditorParamContext.h"
#include "editor/EditorPorts.h"
#include "editor/EditorDocument.h"
#include "editor/EditorStatus.h"
#include "editor/ToolState.h"
#include "panels/EditorSectionShared.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

RegionParamView::RegionParamView(EditorParamContext ctx) : ctx_(ctx), commands_(ctx_) {
    header_region_name_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    region_name_field_ =
        static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&name_edit_)));
    region_name_field_->setOnChange([this](const std::string& value) { commands_.renameActiveRegion(value); });
    header_region_color_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    region_color_picker_ =
        static_cast<core::UiColorPicker*>(addChild(std::make_unique<core::UiColorPicker>(&picker_color_)));
    header_region_rgb_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 3; ++i) {
        core::UiNumberField* field = static_cast<core::UiNumberField*>(
            addChild(std::make_unique<core::UiNumberField>(&rgb_[i], 0.0f, 255.0f)));
        region_rgb_fields_[i] = field;
        field->setOnChange([this](float) {
            commands_.setActiveRegionColor(core::Vec3(core::clampf(rgb_[0] / 255.0f, 0.0f, 1.0f),
                                                      core::clampf(rgb_[1] / 255.0f, 0.0f, 1.0f),
                                                      core::clampf(rgb_[2] / 255.0f, 0.0f, 1.0f)));
        });
    }
    header_region_group_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    region_group_dd_ = static_cast<core::UiDropdown*>(addChild(std::make_unique<core::UiDropdown>(&group_index_)));
    delete_region_button_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_region_button_->setOnClick([this]() { commands_.deleteActiveRegion(); });
}

void RegionParamView::layoutSelf() {
    core::RegionInfo* info = nullptr;
    for (core::RegionInfo& region : ctx_.document.world_.regions().regions()) {
        if (region.id == ctx_.tool.active_region_id_) {
            info = &region;
            break;
        }
    }
    const bool has_info = info != nullptr && width() > 0 && height() > 0;
    header_region_name_->visible = has_info;
    region_name_field_->visible = has_info;
    header_region_color_->visible = has_info;
    region_color_picker_->visible = has_info;
    header_region_rgb_->visible = has_info;
    for (int i = 0; i < 3; ++i) region_rgb_fields_[i]->visible = has_info;
    header_region_group_->visible = has_info;
    region_group_dd_->visible = has_info;
    delete_region_button_->visible = has_info;
    if (!has_info) return;

    const int cx = x();
    const int cw = width();
    int cy = y();
    header_region_name_->setBounds(cx, cy, cw, 0);
    header_region_name_->setText(tr(Str::HeaderRegionName));
    cy += 16;
    name_edit_ = info->name;
    region_name_field_->setBounds(cx, cy, cw, 20);
    cy += 26;
    header_region_color_->setBounds(cx, cy, cw, 0);
    header_region_color_->setText(tr(Str::HeaderColor));
    cy += 18;
    region_color_picker_->setBounds(cx, cy, 24, 18);
    picker_color_ = info->color;
    cy += 30;
    header_region_rgb_->setBounds(cx, cy, cw, 0);
    header_region_rgb_->setText(tr(Str::HeaderRgb));
    cy += 16;
    const int fw = (cw - 12) / 3;
    rgb_[0] = info->color.x * 255.0f;
    rgb_[1] = info->color.y * 255.0f;
    rgb_[2] = info->color.z * 255.0f;
    for (int i = 0; i < 3; ++i) region_rgb_fields_[i]->setBounds(cx + i * (fw + 6), cy, fw, 18);
    cy += 26;
    header_region_group_->setBounds(cx, cy, cw, 0);
    header_region_group_->setText(tr(Str::HeaderRegionGroup));
    cy += 18;
    {
        const auto& groups = ctx_.document.world_.groups();
        std::string signature;
        for (const core::GroupInfo& group : groups) {
            signature += std::to_string(group.id) + ":" + group.name + "|";
        }
        if (signature != group_list_sig_) {
            group_list_sig_ = signature;
            group_labels_.clear();
            group_labels_.push_back(tr(Str::GroupUngrouped));
            for (const core::GroupInfo& group : groups) group_labels_.push_back(group.name);
            region_group_dd_->setItems(group_labels_);
            group_sync_region_ = -1;
        }
        int expected = 0;
        for (size_t i = 0; i < groups.size(); ++i) {
            if (groups[i].id == info->group_id) {
                expected = static_cast<int>(i) + 1;
                break;
            }
        }
        const int item_count = static_cast<int>(group_labels_.size());
        if (group_sync_region_ == info->id && group_sync_group_ == info->group_id && group_index_ >= 0 &&
            group_index_ < item_count && group_index_ != expected) {
            const int group_id = group_index_ == 0 ? 0 : groups[static_cast<size_t>(group_index_ - 1)].id;
            commands_.setActiveRegionGroup(group_id);
            expected = group_index_;
            group_sync_group_ = info->group_id;
        } else if (group_sync_region_ != info->id || group_sync_group_ != info->group_id) {
            group_sync_region_ = info->id;
            group_sync_group_ = info->group_id;
            group_index_ = expected;
        }
        region_group_dd_->setBounds(cx, cy, cw, 24);
        cy += 30;
    }
    delete_region_button_->setBounds(cx, cy, cw, 24);
    delete_region_button_->setLabel(tr(Str::ButtonDeleteRegion));
    picker_region_id_ = info->id;
}

void RegionParamView::drawSelf(core::Ui& ui) {
    (void)ui;
}

void RegionParamView::postDraw() {
    if (picker_region_id_ == 0) return;
    auto& regions = ctx_.document.world_.regions().regions();
    for (core::RegionInfo& info : regions) {
        if (info.id != picker_region_id_) continue;
        if (info.color.x != picker_color_.x || info.color.y != picker_color_.y || info.color.z != picker_color_.z) {
            info.color = picker_color_;
            ctx_.document.world_.regions().markDirty();
        }
        return;
    }
}

}  // namespace editor
}  // namespace cec
