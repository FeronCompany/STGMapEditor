#include "editor/RegionEditCommands.h"

#include <string>

#include "editor/EditorParamContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/ToolState.h"
#include "panels/EditorSectionShared.h"
#include "scene/World.h"

namespace cec {
namespace editor {

core::RegionInfo* RegionEditCommands::activeRegion() {
    if (ctx_.tool.active_region_id_ == 0) return nullptr;
    for (core::RegionInfo& info : ctx_.document.world_.regions().regions()) {
        if (info.id == ctx_.tool.active_region_id_) return &info;
    }
    return nullptr;
}

bool RegionEditCommands::renameActiveRegion(const std::string& name) {
    core::RegionInfo* info = activeRegion();
    if (!info) return false;
    const std::string trimmed = trimName(name);
    if (trimmed.empty()) {
        ctx_.status.setStatus(tr(Str::StatusNameEmpty));
        return false;
    }
    const std::string key = lowerAscii(trimmed);
    for (const core::RegionInfo& other : ctx_.document.world_.regions().regions()) {
        if (other.id != info->id && lowerAscii(trimName(other.name)) == key) {
            ctx_.status.setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
            return false;
        }
    }
    if (trimmed == info->name) return true;
    ctx_.history.pushUndo(Str::UndoRegionChange);
    info->name = trimmed;
    ctx_.status.setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
    return true;
}

void RegionEditCommands::setActiveRegionColor(const core::Vec3& rgb) {
    core::RegionInfo* info = activeRegion();
    if (!info) return;
    if (info->color.x == rgb.x && info->color.y == rgb.y && info->color.z == rgb.z) return;
    ctx_.history.pushUndo(Str::UndoRegionChange);
    info->color = rgb;
    ctx_.document.world_.regions().markDirty();
}

void RegionEditCommands::setActiveRegionGroup(int group_id) {
    core::RegionInfo* info = activeRegion();
    if (!info || info->group_id == group_id) return;
    if (group_id != 0 && !ctx_.document.world_.findGroup(group_id)) return;
    ctx_.history.pushUndo(Str::UndoGroupChange);
    info->group_id = group_id;
    ctx_.document.world_.regions().markDirty();
}

void RegionEditCommands::deleteActiveRegion() {
    const int region_id = ctx_.tool.active_region_id_;
    if (region_id == 0) return;
    ctx_.history.pushUndo(Str::UndoRegionChange);
    if (!ctx_.document.world_.regions().removeRegion(region_id)) return;
    const auto& regions = ctx_.document.world_.regions().regions();
    ctx_.tool.active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
    ctx_.status.setStatus(tr(Str::StatusRegionDeleted));
}

}  // namespace editor
}  // namespace cec
