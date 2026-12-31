#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorViewState.h"
#include "editor/ScenePicker.h"

#include <cmath>
#include <memory>
#include <vector>

#include "scene/Actor.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/SoundSourceComponent.h"
#include "scene/World.h"

namespace cec {
namespace editor {

ScenePicker::Context::Context(EditorContext& ctx)
    :       document(ctx.document),
      layout(ctx.layout),
      view(ctx.view) {}

void ScenePicker::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }
bool ScenePicker::projectToCanvas(const core::Vec3& world, float* out_x, float* out_y) const {
    core::Vec4 clip = ctx_->view.camera_.projection() * ctx_->view.camera_.view() * core::Vec4(world, 1.0f);
    if (clip.w <= 1e-4f) return false;
    float ndc_x = clip.x / clip.w;
    float ndc_y = clip.y / clip.w;
    *out_x = (ndc_x * 0.5f + 0.5f) * static_cast<float>(ctx_->layout.canvas_.w);
    *out_y = (0.5f - ndc_y * 0.5f) * static_cast<float>(ctx_->layout.canvas_.h);
    return true;
}

bool ScenePicker::pickLight(int canvas_x, int canvas_y, int* out_light_index) const {
    // 相机图标绘制在光源图标之上，命中时优先选中相机 Actor。
    if (pickCameraIcon(canvas_x, canvas_y) != 0) return false;
    const auto& lights = ctx_->document.world_.lights();
    if (lights.empty()) return false;

    // 屏幕空间命中：光源本体是小光点，用 20px 半径做拾取最直观。
    core::Mat4 vp = ctx_->view.camera_.projection() * ctx_->view.camera_.view();
    const float radius = 20.0f;
    float best = radius * radius;
    int best_index = -1;
    for (int i = 0; i < static_cast<int>(lights.size()); ++i) {
        core::Vec4 clip = vp * core::Vec4(lights[i].position, 1.0f);
        if (clip.w <= 0.001f) continue;
        float sx = (clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(ctx_->layout.canvas_.w);
        float sy = (0.5f - clip.y / clip.w * 0.5f) * static_cast<float>(ctx_->layout.canvas_.h);
        float dx = sx - static_cast<float>(canvas_x);
        float dy = sy - static_cast<float>(canvas_y);
        float d2 = dx * dx + dy * dy;
        if (d2 < best) {
            best = d2;
            best_index = i;
        }
    }
    if (best_index >= 0 && out_light_index) *out_light_index = best_index;
    return best_index >= 0;
}

bool ScenePicker::pickObject(int canvas_x, int canvas_y, int* out_object_id) const {
    const int camera_id = pickCameraIcon(canvas_x, canvas_y);
    if (camera_id != 0) {
        if (out_object_id) *out_object_id = camera_id;
        return true;
    }
    const int icon_id = pickSoundSourceIcon(canvas_x, canvas_y);
    if (icon_id != 0) {
        if (out_object_id) *out_object_id = icon_id;
        return true;
    }
    core::Ray ray = ctx_->view.camera_.rayFromScreen(canvas_x, canvas_y);
    float best_t = 1e30f;
    int best_id = 0;
    for (const std::shared_ptr<core::Actor>& obj : ctx_->document.world_.actors()) {
        if (!obj) continue;
        core::Aabb box = ctx_->document.world_.objectBounds(*obj);
        float t = 0.0f;
        if (core::rayAabb(ray, box, &t) && t < best_t) {
            best_t = t;
            best_id = obj->id();
        }
    }
    if (best_id != 0 && out_object_id) *out_object_id = best_id;
    return best_id != 0;
}

int ScenePicker::pickHoverObject(int canvas_x, int canvas_y) const {
    const int camera_id = pickCameraIcon(canvas_x, canvas_y);
    if (camera_id != 0) return camera_id;
    const int icon_id = pickSoundSourceIcon(canvas_x, canvas_y);
    if (icon_id != 0) return icon_id;
    core::Ray ray = ctx_->view.camera_.rayFromScreen(canvas_x, canvas_y);
    float terrain_t = 1e30f;
    core::Vec3 terrain_hit(0.0f);
    if (ctx_->document.world_.terrain().raycast(ray, &terrain_hit)) terrain_t = core::length(terrain_hit - ray.origin);

    float best_t = 1e30f;
    int best_id = 0;
    for (const std::shared_ptr<core::Actor>& obj : ctx_->document.world_.actors()) {
        if (!obj) continue;
        core::Aabb box = ctx_->document.world_.objectBounds(*obj);
        float t = 0.0f;
        if (core::rayAabb(ray, box, &t) && t < best_t && t <= terrain_t + 0.5f) {
            best_t = t;
            best_id = obj->id();
        }
    }
    return best_id;
}

int ScenePicker::pickCameraIcon(int canvas_x, int canvas_y) const {
    constexpr float kHitRadius = 19.0f;
    float best = kHitRadius * kHitRadius;
    int best_id = 0;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        const core::CameraComponent* camera = actor->getComponent<core::CameraComponent>();
        if (!camera) continue;
        float sx = 0.0f, sy = 0.0f;
        if (!projectToCanvas(camera->worldPosition(*actor), &sx, &sy)) continue;
        const float dx = sx - static_cast<float>(canvas_x);
        const float dy = sy - static_cast<float>(canvas_y);
        const float d2 = dx * dx + dy * dy;
        if (d2 <= best) {
            best = d2;
            best_id = actor->id();
        }
    }
    return best_id;
}

int ScenePicker::pickSoundSourceIcon(int canvas_x, int canvas_y) const {
    constexpr float kHitRadius = 23.0f;
    float best = kHitRadius * kHitRadius;
    int best_id = 0;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        const core::SoundSourceComponent* sound = actor->getComponent<core::SoundSourceComponent>();
        if (!sound) continue;
        const core::Vec3 world = sound->worldTransformMatrix(*actor).transformPoint(core::Vec3(0.0f));
        float sx = 0.0f, sy = 0.0f;
        if (!projectToCanvas(world, &sx, &sy)) continue;
        const float dx = sx - static_cast<float>(canvas_x);
        const float dy = sy - static_cast<float>(canvas_y);
        const float d2 = dx * dx + dy * dy;
        const float badge_dx = sx + 18.0f - static_cast<float>(canvas_x);
        const float badge_dy = sy - 17.0f - static_cast<float>(canvas_y);
        const bool badge_hit = sound->playbackMode() == core::SoundPlaybackMode::Global &&
                               badge_dx * badge_dx + badge_dy * badge_dy <= 11.0f * 11.0f;
        if (badge_hit || d2 <= best) {
            best = badge_hit ? 0.0f : d2;
            best_id = actor->id();
        }
    }
    return best_id;
}
}  // namespace editor
}  // namespace cec
