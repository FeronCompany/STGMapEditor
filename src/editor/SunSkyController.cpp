#include "editor/SunSkyController.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/InteractionController.h"

#include <algorithm>
#include <cmath>
#include "i18n/I18n.h"

#include "diagnostics/Log.h"
#include "render/Sun.h"

namespace cec {
namespace editor {



core::Vec3 SunSkyController::sunDirectionFromAngles(float north_south_deg, float elevation_deg) const {
    return core::sunDirectionFromArcAngles(north_south_deg, elevation_deg);
}

void SunSkyController::sunAnglesFromDirection(const core::Vec3& direction, float* out_north_south,
                                       float* out_elevation) const {
    core::solarArcAnglesFromDirection(direction, out_north_south, out_elevation);
}

void SunSkyController::applySolarDirection() {
    const core::Vec3 dir = core::sunDirectionFromSolar(sun_latitude_, sun_longitude_, sun_time_);
    ctx_->document.world_.sun().direction = dir;
    core::solarArcAnglesFromDirection(dir, &sun_north_south_, &sun_elevation_);
}

void SunSkyController::syncSolarFromDirection() {
    sun_latitude_ = core::sunLatitudeFromArcAngle(sun_north_south_);
    sun_time_ = core::sunTimeFromArcAngle(sun_elevation_, sun_longitude_);
}

void SunSkyController::syncSunAngles() {
    sunAnglesFromDirection(ctx_->document.world_.sun().direction, &sun_north_south_, &sun_elevation_);
    syncSolarFromDirection();
}

void SunSkyController::pollSunUndo() {
    if (!ctx_->input.mouse.left && !ctx_->ui.isEditingText()) sun_change_active_ = false;
    const core::DirectionalLight& sun = ctx_->document.world_.sun();
    const core::DirectionalLight& last = sun_last_state_;
    const bool changed =
        std::fabs(sun.intensity - last.intensity) > 1e-4f ||
        std::fabs(sun.color.x - last.color.x) > 1e-4f ||
        std::fabs(sun.color.y - last.color.y) > 1e-4f ||
        std::fabs(sun.color.z - last.color.z) > 1e-4f ||
        std::fabs(sun.direction.x - last.direction.x) > 1e-4f ||
        std::fabs(sun.direction.y - last.direction.y) > 1e-4f ||
        std::fabs(sun.direction.z - last.direction.z) > 1e-4f;
    if (!changed) return;
    if (!sun_change_active_) {
        ctx_->history.pushUndoWithSun(Str::UndoAdjustSun, sun_last_state_);
        sun_change_active_ = true;
    }
    sun_last_state_ = sun;
}

void SunSkyController::pollSkyUndo() {
    if (!ctx_->input.mouse.left && !ctx_->ui.isEditingText()) sky_change_active_ = false;
    const core::CloudSettings& clouds = ctx_->document.world_.sky().clouds;
    const core::CloudSettings& last = sky_last_state_.clouds;
    const bool changed =
        std::fabs(clouds.size - last.size) > 1e-4f || std::fabs(clouds.density - last.density) > 1e-4f ||
        std::fabs(clouds.thickness - last.thickness) > 1e-4f ||
        std::fabs(clouds.clarity - last.clarity) > 1e-4f ||
        std::fabs(clouds.color.x - last.color.x) > 1e-4f ||
        std::fabs(clouds.color.y - last.color.y) > 1e-4f ||
        std::fabs(clouds.color.z - last.color.z) > 1e-4f;
    if (!changed) return;
    if (!sky_change_active_) {
        ctx_->history.pushUndoWithSky(Str::UndoAdjustSky, sky_last_state_);
        sky_change_active_ = true;
    }
    sky_last_state_ = ctx_->document.world_.sky();
}

void SunSkyController::deleteSun() {
    if (!ctx_->document.world_.sun().enabled) return;
    ctx_->history.pushUndo(Str::UndoDeleteSun);
    ctx_->document.world_.sun().enabled = false;
    ctx_->selection.sun_selected_ = false;
    sun_direction_active_ = false;
    sun_drag_ring_ = -1;
    sun_hover_ring_ = -1;
    ctx_->status.setStatus(tr(Str::StatusSunDeleted));
}

void SunSkyController::deleteSky() {
    if (!ctx_->document.world_.sky().enabled) return;
    ctx_->history.pushUndo(Str::UndoDeleteSky);
    ctx_->document.world_.sky().enabled = false;
    sky_last_state_ = ctx_->document.world_.sky();
    sky_change_active_ = false;
    ctx_->selection.sky_selected_ = false;
    ctx_->interaction.sky_icon_hover_ = false;
    ctx_->status.setStatus(tr(Str::StatusSkyDeleted));
}
}  // namespace editor
}  // namespace cec
