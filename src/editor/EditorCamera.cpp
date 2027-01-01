#include "editor/EditorCamera.h"

#include <algorithm>
#include <cmath>

#include "scene/Terrain.h"

namespace cec {
namespace editor {

core::Mat4 EditorCamera::projection() const {
    const float aspect = static_cast<float>(viewport_width) / static_cast<float>(viewport_height);
    const float far_dist = std::max(far_plane, distance * 2.0f + 1000.0f);
    return core::Mat4::perspective(fov_y_deg * core::kDegToRad, aspect, near_plane, far_dist);
}

core::Vec3 EditorCamera::terrainFocus(const core::Terrain& terrain) const {
    // 滚轮推进时 target 和视点同步移动，轨道半径不是镜头到地表的距离。
    const int rows[] = {viewport_height / 2, viewport_height * 3 / 4};
    for (int row : rows) {
        const core::Ray ray = rayFromScreen(viewport_width / 2, row);
        core::Vec3 hit;
        if (!terrain.raycast(ray, &hit)) continue;
        // worldHeight 在地图外会沿用边缘高度，不能把延长面当成可见地形。
        if (hit.x >= terrain.originX() && hit.x <= terrain.originX() + terrain.sizeX() &&
            hit.z >= terrain.originZ() && hit.z <= terrain.originZ() + terrain.sizeZ()) {
            hit.y = terrain.worldHeight(hit.x, hit.z);
            return hit;
        }
    }
    return core::Vec3(target.x, terrain.worldHeight(target.x, target.z), target.z);
}

void EditorCamera::advance(float amount) {
    if (amount == 0.0f) return;
    const core::Vec3 eye = position();
    core::Vec3 forward = target - eye;
    if (core::length(forward) < 1e-5f) return;
    forward = core::normalize(forward);
    target += forward * (amount * distance * 0.08f);
}

void EditorCamera::orbitAroundEye(float dx_pixels, float dy_pixels) {
    const core::Vec3 eye = position();
    orbit(dx_pixels, dy_pixels);
    const float cp = std::cos(pitch);
    const core::Vec3 offset(std::sin(yaw) * cp, std::sin(pitch), std::cos(yaw) * cp);
    target = eye - offset * distance;
}

}  // namespace editor
}  // namespace cec
