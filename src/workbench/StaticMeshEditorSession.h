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
    // 在当前 LOD 链末尾添加一级，并保留已有级的触发阈值。
    bool addLodLevel();
    // 删除指定高级别 LOD（0 表示 LOD1）。
    bool removeLodLevel(int index);
    // 修改指定高级别 LOD 的屏幕占比触发阈值，并保持各级阈值严格递减。
    bool setLodScreenSize(int index, float screen_size);
    // 指定高级别 LOD 的触发阈值可调范围：由上级与下级阈值共同约束。
    bool lodScreenSizeBounds(int index, float* out_min, float* out_max) const;
    // 修改指定高级别 LOD 的目标三角形精简比例，并重建 LOD 链。
    bool setLodTriangleRatio(int index, float ratio);
    // 指定高级别 LOD 的精简比例可调范围：由上级与下级比例共同约束。
    bool lodTriangleRatioBounds(int index, float* out_min, float* out_max) const;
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
    std::string lod_message;
    bool lod_message_is_error = false;
    unsigned long long preview_mesh_version = 1;
    core::ColliderShape collider_preview_shape;
    std::vector<core::Vec3> collider_preview_segments;
    bool collider_preview_valid = false;
};

}  // namespace editor
}  // namespace cec
