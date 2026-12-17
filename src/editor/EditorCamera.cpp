#include "editor/EditorCamera.h"

#include <algorithm>
#include <cmath>

namespace cec {
namespace editor {

core::Mat4 EditorCamera::projection() const {
    const float aspect = static_cast<float>(viewport_width) / static_cast<float>(viewport_height);
    const float far_dist = std::max(far_plane, distance * 2.0f + 1000.0f);
    return core::Mat4::perspective(fov_y_deg * core::kDegToRad, aspect, near_plane, far_dist);
}

void EditorCamera::advance(float amount) {
    if (amount == 0.0f) return;
    const core::Vec3 eye = position();
    core::Vec3 forward = target - eye;
    if (core::length(forward) < 1e-5f) return;
    forward = core::normalize(forward);
    target += forward * (amount * distance * 0.08f);
}

}  // namespace editor
}  // namespace cec