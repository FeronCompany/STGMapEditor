#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorViewState.h"
#include "editor/ScenePicker.h"

#include <cmath>
#include <memory>
#include <vector>

#include "scene/Actor.h"
#include "scene/ActorClasses.h"
#include "scene/World.h"

namespace cec {
namespace editor {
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
}  // namespace editor
}  // namespace cec