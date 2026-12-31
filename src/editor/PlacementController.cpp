#include "editor/EditorContext.h"
#include "editor/DockState.h"
#include "editor/EditorDocument.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/SunSkyController.h"
#include "editor/ToolState.h"
#include "editor/PlacementState.h"
#include "editor/InteractionController.h"
#include "editor/ViewportOverlayRenderer.h"
#include "editor/PlacementController.h"

#include <memory>
#include <string>

#include "editor/EditorActors.h"
#include "i18n/I18n.h"
#include "scene/ActorClasses.h"

namespace cec {
namespace editor {

PlacementController::Context::Context(EditorContext& ctx)
    :       dock(ctx.dock),
      document(ctx.document),
      history(ctx.history),
      interaction(ctx.interaction),
      overlay(ctx.overlay),
      selection(ctx.selection),
      status(ctx.status),
      sun_sky(ctx.sun_sky),
      tool(ctx.tool) {}

void PlacementController::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

bool PlacementController::placeAtHover(int hover_object_kind, bool hover_valid) {
    (void)hover_object_kind;
    if (!ctx_ || !place_enabled_ || !hover_valid) return false;
    ctx_->sun_sky.sun_direction_active_ = false;
    core::World& world = ctx_->document.world_;
    if (!place_custom_class_key_.empty()) {
        ctx_->history.pushUndo(Str::UndoPlaceObject);
        std::shared_ptr<core::Actor> actor = ctx_->document.createActorForClass(place_custom_class_key_);
        if (!actor) actor = std::make_shared<core::Actor>();
        actor->setRotation(core::Vec3(0.0f, place_rotation_y_, 0.0f));
        const core::Aabb bounds = world.objectBounds(*actor);
        const core::Vec3 position =
            ctx_->interaction.hover_point_ + core::Vec3(0.0f, -bounds.min.y * actor->scale().y, 0.0f);
        actor->setPosition(position);
        core::Actor& placed_actor = world.addActor(actor);
        const core::ActorClassInfo* info = core::findActorClass(place_custom_class_key_);
        const std::string label = info ? info->display_name : place_custom_class_key_;
        ctx_->selection.selectObject(placed_actor.id());
        ctx_->interaction.mode_ = InteractionMode::None;
        ctx_->dock.openParamPanel();
        ctx_->status.setStatus(trf(Str::StatusObjectPlaced, label.c_str(), placed_actor.id()));
        return true;
    }
    if (ctx_->tool.object_category_ == ObjectCategory::Light) {
        ctx_->history.pushUndo(Str::UndoAddLight);
        world.addLight(place_light_type_, ctx_->overlay.lightPlacementPosition());
        ctx_->selection.selectLight(static_cast<int>(world.lights().size()) - 1);
        ctx_->interaction.mode_ = InteractionMode::None;
        ctx_->interaction.light_axes_hidden_ = false;
        ctx_->dock.openParamPanel();
        ctx_->status.setStatus(trf(Str::StatusLightAdded, ctx_->selection.selected_light_ + 1));
        return true;
    }
    if (place_player_actor_) {
        ctx_->history.pushUndo(Str::UndoPlaceObject);
        auto player = std::make_shared<core::PlayerActor>();
        player->setRotation(core::Vec3(0.0f, place_rotation_y_, 0.0f));
        const core::Aabb bounds = world.objectBounds(*player);
        player->setPosition(ctx_->interaction.hover_point_ + core::Vec3(0.0f, -bounds.min.y, 0.0f));
        core::Actor& placed = world.addActor(player);
        ctx_->selection.selectObject(placed.id());
        ctx_->interaction.mode_ = InteractionMode::None;
        ctx_->dock.openParamPanel();
        ctx_->status.setStatus(trf(Str::StatusObjectPlaced, pick("主角", "Player"), placed.id()));
        return true;
    }
    if (place_camera_actor_) {
        ctx_->history.pushUndo(Str::UndoPlaceObject);
        auto camera_actor = std::make_shared<core::CameraActor>();
        camera_actor->setRotation(core::Vec3(0.0f, place_rotation_y_, 0.0f));
        camera_actor->setPosition(ctx_->interaction.hover_point_);
        core::Actor& placed = world.addActor(camera_actor);
        ctx_->selection.selectObject(placed.id());
        ctx_->interaction.mode_ = InteractionMode::None;
        ctx_->dock.openParamPanel();
        ctx_->status.setStatus(trf(Str::StatusObjectPlaced, pick("相机", "Camera"), placed.id()));
        return true;
    }
    if (place_audio_source_) {
        ctx_->history.pushUndo(Str::UndoPlaceObject);
        auto source = std::make_shared<core::AudioSource>();
        source->setRotation(core::Vec3(0.0f, place_rotation_y_, 0.0f));
        source->setPosition(ctx_->interaction.hover_point_);
        core::Actor& placed = world.addActor(source);
        ctx_->selection.selectObject(placed.id());
        ctx_->interaction.mode_ = InteractionMode::None;
        ctx_->dock.openParamPanel();
        ctx_->status.setStatus(trf(Str::StatusObjectPlaced, pick("音源", "Sound Source"), placed.id()));
        return true;
    }
    ctx_->history.pushUndo(Str::UndoPlaceObject);
    const bool flat_plane = !place_collision_volume_ && place_kind_ == core::PrimitiveKind::Plane;
    const core::Vec3 position =
        ctx_->interaction.hover_point_ + core::Vec3(0.0f, flat_plane ? 0.0f : place_size_ * 0.5f, 0.0f);
    const char* placed_label = primitiveLabel(static_cast<int>(place_kind_));
    core::Actor* placed_actor = nullptr;
    if (place_collision_volume_) {
        auto volume = std::make_shared<CollisionVolume>(position);
        volume->setScale(core::Vec3(place_size_));
        volume->setRotation(core::Vec3(0.0f, place_rotation_y_, 0.0f));
        placed_actor = &world.addActor(volume);
        placed_label = tr(Str::PrimitiveCollisionVolume);
    } else {
        auto geometry = std::make_shared<BaseGeometry>(place_kind_, position);
        geometry->setScale(core::Vec3(place_size_));
        geometry->setRotation(core::Vec3(0.0f, place_rotation_y_, 0.0f));
        geometry->setColor(core::Vec3(0.82f, 0.80f, 0.78f));
        placed_actor = &world.addActor(geometry);
    }
    ctx_->selection.selectObject(placed_actor->id());
    ctx_->interaction.mode_ = InteractionMode::None;
    ctx_->dock.openParamPanel();
    ctx_->status.setStatus(trf(Str::StatusObjectPlaced, placed_label, placed_actor->id()));
    return true;
}

void PlacementController::cancelPlacement() {
    place_enabled_ = false;
    place_collision_volume_ = false;
    place_audio_source_ = false;
    place_player_actor_ = false;
    place_camera_actor_ = false;
    place_custom_class_key_.clear();
}

}  // namespace editor
}  // namespace cec
