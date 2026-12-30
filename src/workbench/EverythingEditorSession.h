#pragma once

#include <string>

#include "render/MeshAsset.h"
#include "render/ProceduralObject.h"

namespace cec {
namespace editor {

// 万物编辑器会话：工作台与其子视图共享的参数、网格体与保存状态。
struct EverythingEditorSession {
    // 参数或名称变化后重建预览网格。
    void ensureMesh();
    // 标记参数已修改并清理旧的错误状态。
    void markChanged();
    // 当前设置是否与上次读取/保存的快照不同。
    bool modified() const;

    core::NaturalObjectParams params;
    core::MeshAsset mesh;
    bool mesh_valid = false;
    bool preview_dirty = true;
    std::string error;
    std::string status;
    bool status_is_error = false;
    std::string name_edit;
    std::string saved_settings_snapshot;
    unsigned long long preview_mesh_version = 1;
};

// 自然物体类型的内置显示名称。
const char* everythingTypeLabel(core::NaturalObjectType type);

}  // namespace editor
}  // namespace cec
