#include "workbench/EverythingEditorSession.h"

#include <string>
#include <utility>

#include "i18n/I18n.h"

namespace cec {
namespace editor {

void EverythingEditorSession::ensureMesh() {
    if (!preview_dirty) return;
    preview_dirty = false;
    core::MeshAsset generated;
    std::string build_error;
    if (core::buildNaturalObjectMesh(params, &generated, &build_error)) {
        mesh = std::move(generated);
        // 预览网格每次参数变化都会在相同地址重建；保持修订号为 0 并递增预览版本号，
        // 避免同拓扑换种子/调尺寸时命中旧的索引网格缓存。
        mesh.mesh.revision = 0;
        ++preview_mesh_version;
        mesh_valid = true;
        error.clear();
    } else {
        mesh = core::MeshAsset();
        mesh_valid = false;
        error = build_error.empty() ? std::string(pick("生成网格体失败", "Failed to generate mesh")) : build_error;
    }
}

void EverythingEditorSession::markChanged() {
    preview_dirty = true;
    status.clear();
    status_is_error = false;
}

bool EverythingEditorSession::modified() const {
    return core::serializeNaturalObjectSettings(params, name_edit) != saved_settings_snapshot;
}

const char* everythingTypeLabel(core::NaturalObjectType type) {
    switch (type) {
        case core::NaturalObjectType::RockRounded: return pick("圆石", "Rounded Stone");
        case core::NaturalObjectType::RockSectioned: return pick("带截面岩块", "Sectioned Rock");
        case core::NaturalObjectType::RockLayered: return pick("层叠岩", "Layered Rock");
        case core::NaturalObjectType::GrassTuft: return pick("草丛", "Grass Tuft");
        case core::NaturalObjectType::GrassTall: return pick("高草", "Tall Grass");
        case core::NaturalObjectType::TreeBroadleaf: return pick("阔叶树", "Broadleaf Tree");
        case core::NaturalObjectType::TreeConifer: return pick("针叶树", "Conifer");
        case core::NaturalObjectType::TreeShrub: return pick("灌木", "Shrub");
        case core::NaturalObjectType::Count: break;
    }
    return "";
}

}  // namespace editor
}  // namespace cec
