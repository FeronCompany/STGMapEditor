#include "workbench/StaticMeshEditorSession.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>

#include "i18n/I18n.h"
#include "physics/ColliderBuilder.h"
#include "render/Mesh.h"
#include "render/MeshLod.h"

namespace cec {
namespace editor {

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

void StaticMeshEditorSession::regenerateLods() {
    lod_message.clear();
    lod_message_is_error = false;
    if (!loaded) return;
    core::MeshLodGenerationSettings settings;
    settings.lod_count = std::clamp(lod_count_setting, 1, 6);
    std::vector<core::MeshLod> lods;
    std::string error;
    if (!core::generateMeshLods(mesh, settings, &lods, &error)) {
        lod_message = error.empty() ? std::string(pick("自动 LOD 生成失败", "Automatic LOD generation failed")) : error;
        lod_message_is_error = true;
        status_is_error = true;
        return;
    }
    mesh.lods = std::move(lods);
    lod_preview = 0;
    dirty = true;
    status.clear();
    status_is_error = false;
    if (mesh.lods.empty()) {
        lod_message = pick("当前网格没有可继续简化的层级，已按 LOD0 完整显示。",
                           "No further simplification is possible; the mesh is shown at full LOD0 detail.");
    } else {
        char message[128] = {};
        std::snprintf(message, sizeof(message),
                      pick("已生成 %zu 个高级别 LOD（LOD1–LOD%zu）。", "Generated %zu additional LODs (LOD1-LOD%zu)."),
                      mesh.lods.size(), mesh.lods.size());
        lod_message = message;
    }
    ++preview_mesh_version;
}

const core::Mesh* StaticMeshEditorSession::previewMesh() const {
    if (lod_preview > 0 && lod_preview <= static_cast<int>(mesh.lods.size())) {
        return &mesh.lods[static_cast<size_t>(lod_preview - 1)].mesh;
    }
    return &mesh.mesh;
}

const std::vector<core::SubMesh>* StaticMeshEditorSession::previewParts() const {
    if (lod_preview > 0 && lod_preview <= static_cast<int>(mesh.lods.size())) {
        return &mesh.lods[static_cast<size_t>(lod_preview - 1)].parts;
    }
    return &mesh.parts;
}

}  // namespace editor
}  // namespace cec
