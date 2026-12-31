#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ui/Ui.h"

#include "editor/EditorParamContext.h"
namespace cec {
namespace core {
class Actor;
class Component;
}
namespace editor {


// 组件参数视图：按组件树显示参数，持有组件参数缓存与交互状态。
class ComponentParamView {
public:
    explicit ComponentParamView(EditorParamContext ctx);

    // 绘制组件参数树，返回绘制结束后的纵向位置。
    int draw(core::Ui& ui, core::Actor* actor, int cx, int& cy, int cw, int scroll_top, int panel_bottom);

private:
    struct ComponentUiState {
        bool collapsed = false;
        int mesh_index = -1;
        int mesh_synced = -1;
        std::string mesh_synced_asset;
        unsigned long long mesh_list_revision = 0;
        std::string mesh_search;
        int material_slot = 0;
        int material_index = -1;
        unsigned long long material_revision = 0;
        std::string material_synced_id;
        int sound_audio_index = -1;
        std::string sound_audio_synced_ref;
        std::string sound_audio_search;
        int collider_shape_index = 0;
        int collider_shape_synced = -1;
        const char* collider_shape_items[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    };

    void syncSelection();
    void rebuildMaterialItems();
    void refreshMeshItems();
    void refreshClassDefaults(const core::Actor* actor);

    EditorParamContext ctx_;
    std::map<const core::Component*, ComponentUiState> component_states_;
    std::map<const core::Component*, int> component_slots_;
    int next_component_slot_ = 0;
    int component_state_actor_id_ = -1;
    std::vector<std::string> component_mesh_labels_;
    std::vector<std::string> component_mesh_search_items_;
    std::vector<std::string> component_mesh_details_;
    std::vector<std::string> component_mesh_asset_paths_;
    unsigned long long mesh_list_revision_ = 0;
    std::string mesh_list_root_;
    std::vector<std::string> mat_item_labels_;
    std::vector<std::string> mat_item_ids_;
    std::vector<const char*> mat_item_ptrs_;
    unsigned long long mat_list_revision_ = 0;
    std::shared_ptr<core::Actor> class_default_actor_;
    std::vector<const core::Component*> class_default_components_;
    std::string class_default_type_key_;
    int class_default_actor_id_ = -1;
    unsigned long long class_default_revision_ = 0;
};

}  // namespace editor
}  // namespace cec
