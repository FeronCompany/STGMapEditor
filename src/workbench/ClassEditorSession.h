#pragma once

#include <memory>
#include <string>
#include <vector>

#include "editor/ActorClassRegistry.h"
#include "editor/TransformGizmo.h"
#include "scene/Actor.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

// 类编辑器会话：工作台与其子视图共享的类模板、组件选择、拖拽和参数控件状态。
struct ClassEditorSession {
    struct RowHit {
        core::Component* component = nullptr;
        int x = 0;
        int y = 0;
        int w = 0;
        int h = 0;
    };

    std::shared_ptr<core::Actor> template_actor_;
    float class_editor_camera_speed_ = 1.0f;
    std::string class_name_;
    std::string class_type_key_;
    std::string component_search_;
    ActorClassSource class_source_ = ActorClassSource::Custom;
    bool editor_read_only_ = false;
    bool modified_ = false;
    std::string base_class_display_;
    std::vector<const core::Component*> inherited_components_;
    core::Component* selected_component_ = nullptr;
    core::Component* scroll_component_ = nullptr;
    TransformMode component_transform_mode_ = TransformMode::Move;
    int component_gizmo_hover_ = -1;
    int component_drag_handle_ = -1;
    bool component_drag_active_ = false;
    bool component_drag_undo_recorded_ = false;
    TransformGizmoDragState component_gizmo_drag_;
    core::Mat4 component_drag_parent_inverse_linear_;
    core::Vec3 component_drag_start_offset_ = core::Vec3(0.0f);
    core::Vec3 component_drag_start_rotation_ = core::Vec3(0.0f);
    core::Vec3 component_drag_start_scale_ = core::Vec3(1.0f);
    WorkbenchRect component_mode_rects_[3];
    std::vector<RowHit> row_hits_;
    core::Component* drag_source_ = nullptr;
    bool drag_active_ = false;
    int drag_start_x_ = 0;
    int drag_start_y_ = 0;
    bool context_menu_open_ = false;
    bool context_submenu_open_ = false;
    bool context_root_ = false;
    core::Component* context_component_ = nullptr;
    int context_menu_x_ = 0;
    int context_menu_y_ = 0;
    float basic_scale_[3] = {1.0f, 1.0f, 1.0f};
    float collider_offset_[3] = {0.0f, 0.0f, 0.0f};
    float component_offset_[3] = {0.0f, 0.0f, 0.0f};
    float component_rotation_deg_[3] = {0.0f, 0.0f, 0.0f};
    float component_scale_[3] = {1.0f, 1.0f, 1.0f};
    int mesh_dropdown_index_ = 0;
    std::vector<std::string> mesh_items_storage_;
    std::vector<std::string> mesh_items_search_;
    std::vector<std::string> mesh_items_details_;
    std::vector<std::string> mesh_items_asset_paths_;
    std::string mesh_search_;
    int mesh_dropdown_synced_kind_ = -1;
    std::string mesh_dropdown_synced_asset_;
    unsigned long long mesh_dropdown_synced_revision_ = 0;
    unsigned long long mesh_items_revision_ = 0;
    std::string mesh_items_root_;
    std::vector<std::string> material_items_storage_;
    std::vector<std::string> material_items_ids_;
    std::vector<const char*> material_items_ptrs_;
    std::vector<int> material_dropdown_indices_;
    std::vector<std::string> material_synced_ids_;
    unsigned long long material_items_revision_ = 0;
    int sound_audio_index_ = -1;
    std::string sound_audio_synced_ref_;
    std::string sound_audio_search_;
    core::Component* collider_shape_component_ = nullptr;
    int collider_shape_index_ = 0;
    int collider_shape_synced_preset_ = -1;
    const char* collider_shape_items_[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    int component_content_height_ = 0;
    int basic_content_height_ = 0;
};

}  // namespace editor
}  // namespace cec
