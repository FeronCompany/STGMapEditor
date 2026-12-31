#pragma once

#include <string>
#include <vector>

#include "physics/ColliderShape.h"
#include "render/MeshAsset.h"

namespace cec {
namespace editor {

// 静态网格体编辑会话：工作台与其子视图共享的资产编辑状态。
struct StaticMeshEditorSession {
    // 依据当前网格体重建碰撞体预览线。
    void rebuildColliderPreview();
    // 按当前设置重新生成 LOD 列表。
    void regenerateLods();
    // 当前选中的预览 LOD 网格。
    const core::Mesh* previewMesh() const;
    // 当前选中的预览 LOD 分段。
    const std::vector<core::SubMesh>* previewParts() const;

    std::string relative_path;
    std::string display_name;
    core::MeshAsset mesh;
    bool loaded = false;
    bool dirty = false;
    std::string error;
    std::string status;
    bool status_is_error = false;
    int lod_preview = 0;
    int lod_count_setting = 4;
    bool auto_regenerate_lods = true;
    std::string lod_message;
    bool lod_message_is_error = false;
    unsigned long long preview_mesh_version = 1;
    core::ColliderShape collider_preview_shape;
    std::vector<core::Vec3> collider_preview_segments;
    bool collider_preview_valid = false;
};

}  // namespace editor
}  // namespace cec
