#include "workbench/StaticMeshEditorSession.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

#include "i18n/I18n.h"
#include "physics/ColliderBuilder.h"
#include "render/Mesh.h"
#include "render/MeshLod.h"

namespace cec {
namespace editor {

namespace detail_static_mesh_session {
constexpr float kLodScreenMargin = 0.0005f;
constexpr float kLodRatioMargin = 0.0005f;
constexpr float kLodRatioMin = 0.01f;
constexpr float kLodRatioMax = 0.95f;
}
using namespace detail_static_mesh_session;

void StaticMeshEditorSession::rebuildColliderPreview() {
    collider_preview_shape = core::ColliderShape();
    collider_preview_valid = false;
    if (!loaded || mesh.mesh.empty()) return;
    const core::MeshDefaultCollision collision = mesh.default_collision;
    core::ColliderBuildSettings settings;
    if (collision == core::MeshDefaultCollision::Box) {
        core::Mesh bounds_mesh;
        bounds_mesh.vertices.reserve(8);
        for (int corner = 0; corner < 8; ++corner) {
            const core::Vec3 p((corner & 1) ? mesh.bounds.max.x : mesh.bounds.min.x,
                               (corner & 2) ? mesh.bounds.max.y : mesh.bounds.min.y,
                               (corner & 4) ? mesh.bounds.max.z : mesh.bounds.min.z);
            bounds_mesh.vertices.emplace_back(p, core::Vec3(0.0f, 1.0f, 0.0f));
        }
        settings.lod = 2;
        collider_preview_shape = core::buildMeshColliderShape(bounds_mesh, settings, core::Vec3(1.0f), core::Vec3(0.0f),
                                                              core::Vec3(0.0f), core::Vec3(1.0f));
    } else if (collision == core::MeshDefaultCollision::ComplexPolyhedron && !mesh.mesh.vertices.empty()) {
        collider_preview_shape = core::buildComplexPolyhedronColliderShape(
            mesh.mesh, settings, core::Vec3(1.0f), core::Vec3(0.0f), core::Vec3(0.0f), core::Vec3(1.0f));
    }
    collider_preview_segments.clear();
    core::buildColliderShapeWireSegments(collider_preview_shape, &collider_preview_segments);
    collider_preview_valid = !collider_preview_segments.empty();
}

bool StaticMeshEditorSession::addLodLevel() {
    lod_message.clear();
    lod_message_is_error = false;
    if (!loaded) return false;
    if (mesh.lods.size() >= 5) {
        lod_message = pick("最多支持 5 个高级别 LOD（LOD1–LOD5）。", "Up to 5 additional LODs (LOD1-LOD5) are supported.");
        lod_message_is_error = true;
        return false;
    }
    std::vector<float> previous_sizes;
    std::vector<float> previous_ratios;
    previous_sizes.reserve(mesh.lods.size());
    previous_ratios.reserve(mesh.lods.size());
    for (const core::MeshLod& lod : mesh.lods) {
        previous_sizes.push_back(lod.screen_size);
        previous_ratios.push_back(lod.triangle_ratio);
    }
    core::MeshLodGenerationSettings settings;
    settings.lod_count = static_cast<int>(mesh.lods.size()) + 2;
    for (size_t i = 0; i < previous_ratios.size(); ++i) settings.triangle_ratios[i] = previous_ratios[i];
    const size_t new_index = mesh.lods.size();
    const float upper_ratio = previous_ratios.empty() ? 1.0f : previous_ratios.back();
    float new_ratio = std::min(settings.triangle_ratios[new_index], upper_ratio * 0.5f);
    new_ratio = std::max(kLodRatioMin, new_ratio);
    if (!(new_ratio > 0.0f && new_ratio < upper_ratio)) {
        lod_message = pick("无法再添加 LOD：最后一级的精简比例已接近最小值。",
                           "Cannot add another LOD: the last simplification ratio is already at its minimum.");
        lod_message_is_error = true;
        return false;
    }
    settings.triangle_ratios[new_index] = new_ratio;
    std::vector<core::MeshLod> lods;
    std::string error;
    if (!core::generateMeshLods(mesh, settings, &lods, &error) || lods.size() <= mesh.lods.size()) {
        lod_message = error.empty() ? std::string(pick("当前网格无法生成更多 LOD 级。",
                                                      "No additional LOD level can be generated for this mesh."))
                                    : error;
        lod_message_is_error = true;
        return false;
    }
    for (size_t i = 0; i < previous_sizes.size(); ++i) lods[i].screen_size = previous_sizes[i];
    const float upper = previous_sizes.empty() ? 1.0f : previous_sizes.back();
    float new_screen = std::min(lods[new_index].screen_size, upper * 0.5f);
    new_screen = std::max(kLodScreenMargin, new_screen);
    if (!(new_screen > 0.0f && new_screen < upper)) {
        lod_message = pick("无法再添加 LOD：最后一级的触发阈值已接近最小值。",
                           "Cannot add another LOD: the last trigger threshold is already at its minimum.");
        lod_message_is_error = true;
        return false;
    }
    lods[new_index].screen_size = new_screen;
    float previous = 1.0f;
    float previous_ratio = 1.0f;
    for (const core::MeshLod& lod : lods) {
        if (!(lod.screen_size > 0.0f && lod.screen_size < previous)) {
            lod_message = pick("添加 LOD 后触发阈值顺序无效。", "LOD trigger thresholds are invalid after adding a level.");
            lod_message_is_error = true;
            return false;
        }
        previous = lod.screen_size;
        if (!(lod.triangle_ratio > 0.0f && lod.triangle_ratio < previous_ratio)) {
            lod_message = pick("添加 LOD 后精简比例顺序无效。", "LOD simplification ratios are invalid after adding a level.");
            lod_message_is_error = true;
            return false;
        }
        previous_ratio = lod.triangle_ratio;
    }
    mesh.lods = std::move(lods);
    lod_preview = 0;
    dirty = true;
    status.clear();
    status_is_error = false;
    ++preview_mesh_version;
    char message[160] = {};
    std::snprintf(message, sizeof(message),
                  pick("已添加 LOD%zu（触发阈值 %.3g，精简比例 %.3g）。",
                       "Added LOD%zu (trigger %.3g, simplification ratio %.3g)."),
                  new_index + 1, new_screen, new_ratio);
    lod_message = message;
    return true;
}

bool StaticMeshEditorSession::removeLodLevel(int index) {
    if (index < 0 || index >= static_cast<int>(mesh.lods.size())) return false;
    mesh.lods.erase(mesh.lods.begin() + index);
    if (lod_preview == index + 1) {
        lod_preview = 0;
    } else if (lod_preview > index + 1) {
        --lod_preview;
    }
    dirty = true;
    status.clear();
    status_is_error = false;
    lod_message_is_error = false;
    ++preview_mesh_version;
    char message[96] = {};
    std::snprintf(message, sizeof(message), pick("已删除 LOD%d。", "Removed LOD%d."), index + 1);
    lod_message = message;
    return true;
}

bool StaticMeshEditorSession::setLodScreenSize(int index, float screen_size) {
    float lower = 0.0f;
    float upper = 0.0f;
    if (!lodScreenSizeBounds(index, &lower, &upper)) return false;
    const float clamped = std::clamp(screen_size, lower, upper);
    core::MeshLod& lod = mesh.lods[static_cast<size_t>(index)];
    if (std::fabs(clamped - lod.screen_size) <= 1e-6f) return false;
    lod.screen_size = clamped;
    dirty = true;
    status.clear();
    status_is_error = false;
    lod_message.clear();
    lod_message_is_error = false;
    return true;
}

bool StaticMeshEditorSession::lodScreenSizeBounds(int index, float* out_min, float* out_max) const {
    if (index < 0 || index >= static_cast<int>(mesh.lods.size())) return false;
    const float lower = index + 1 < static_cast<int>(mesh.lods.size())
                            ? mesh.lods[static_cast<size_t>(index + 1)].screen_size + kLodScreenMargin
                            : kLodScreenMargin;
    const float upper = index == 0 ? 1.0f - kLodScreenMargin
                                   : mesh.lods[static_cast<size_t>(index - 1)].screen_size - kLodScreenMargin;
    if (lower > upper) return false;
    if (out_min) *out_min = lower;
    if (out_max) *out_max = upper;
    return true;
}

bool StaticMeshEditorSession::setLodTriangleRatio(int index, float ratio) {
    float lower = 0.0f;
    float upper = 0.0f;
    if (!lodTriangleRatioBounds(index, &lower, &upper)) return false;
    const float clamped = std::clamp(ratio, lower, upper);
    if (std::fabs(clamped - mesh.lods[static_cast<size_t>(index)].triangle_ratio) <= 1e-6f) return false;
    std::vector<float> ratios;
    ratios.reserve(mesh.lods.size());
    for (const core::MeshLod& lod : mesh.lods) ratios.push_back(lod.triangle_ratio);
    ratios[static_cast<size_t>(index)] = clamped;
    core::MeshLodGenerationSettings settings;
    settings.lod_count = static_cast<int>(ratios.size()) + 1;
    for (size_t i = 0; i < ratios.size(); ++i) settings.triangle_ratios[i] = ratios[i];
    std::vector<core::MeshLod> lods;
    std::string error;
    if (!core::generateMeshLods(mesh, settings, &lods, &error) || lods.size() != mesh.lods.size()) {
        lod_message = error.empty() ? std::string(pick("无法按当前精简比例生成 LOD 链。",
                                                      "Cannot regenerate the LOD chain with the current simplification ratios."))
                                    : error;
        lod_message_is_error = true;
        return false;
    }
    for (size_t i = 0; i < lods.size(); ++i) {
        lods[i].screen_size = mesh.lods[i].screen_size;
        lods[i].triangle_ratio = ratios[i];
    }
    mesh.lods = std::move(lods);
    dirty = true;
    status.clear();
    status_is_error = false;
    ++preview_mesh_version;
    char message[160] = {};
    std::snprintf(message, sizeof(message),
                  pick("已更新 LOD%d 精简比例：%.3g。", "Updated LOD%d simplification ratio: %.3g."), index + 1,
                  clamped);
    lod_message = message;
    lod_message_is_error = false;
    return true;
}

bool StaticMeshEditorSession::lodTriangleRatioBounds(int index, float* out_min, float* out_max) const {
    if (index < 0 || index >= static_cast<int>(mesh.lods.size())) return false;
    const float lower = index + 1 < static_cast<int>(mesh.lods.size())
                            ? mesh.lods[static_cast<size_t>(index + 1)].triangle_ratio + kLodRatioMargin
                            : kLodRatioMin;
    const float upper = index == 0 ? kLodRatioMax
                                   : mesh.lods[static_cast<size_t>(index - 1)].triangle_ratio - kLodRatioMargin;
    if (lower > upper) return false;
    if (out_min) *out_min = lower;
    if (out_max) *out_max = upper;
    return true;
}

const core::Mesh* StaticMeshEditorSession::previewMesh() const {
    if (!mesh.auto_lod_enabled) return &mesh.mesh;
    if (lod_preview > 0 && lod_preview <= static_cast<int>(mesh.lods.size())) {
        return &mesh.lods[static_cast<size_t>(lod_preview - 1)].mesh;
    }
    return &mesh.mesh;
}

const std::vector<core::SubMesh>* StaticMeshEditorSession::previewParts() const {
    if (!mesh.auto_lod_enabled) return &mesh.parts;
    if (lod_preview > 0 && lod_preview <= static_cast<int>(mesh.lods.size())) {
        return &mesh.lods[static_cast<size_t>(lod_preview - 1)].parts;
    }
    return &mesh.parts;
}

}  // namespace editor
}  // namespace cec
