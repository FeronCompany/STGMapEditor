#pragma once

#include <algorithm>

#include "editor/EditorTypes.h"
#include "editor/TransformGizmo.h"
#include "render/Rasterizer.h"
#include "scene/StaticMeshComponent.h"
#include "scene/Terrain.h"

namespace cec {
namespace editor {

// 选中状态：对象、光源、太阳、天空互斥，统一由本类维护不变量。
class SelectionState {
public:
    int selected_object_id_ = 0;
    int selected_light_ = -1;
    bool sun_selected_ = false;
    bool sky_selected_ = false;

    void clear() {
        selected_object_id_ = 0;
        selected_light_ = -1;
        sun_selected_ = false;
        sky_selected_ = false;
    }
    void selectObject(int id) {
        selected_object_id_ = id;
        selected_light_ = -1;
        sun_selected_ = false;
        sky_selected_ = false;
    }
    void selectLight(int index) {
        selected_light_ = index;
        selected_object_id_ = 0;
        sun_selected_ = false;
        sky_selected_ = false;
    }
    void selectSun() {
        sun_selected_ = true;
        selected_object_id_ = 0;
        selected_light_ = -1;
        sky_selected_ = false;
    }
    void selectSky() {
        sky_selected_ = true;
        selected_object_id_ = 0;
        selected_light_ = -1;
        sun_selected_ = false;
    }
    void clearObjectAndLight() {
        selected_object_id_ = 0;
        selected_light_ = -1;
    }
};

// 工具状态：当前工具、对象分类、变换模式、地形笔刷参数与笔画瞬时状态。
class ToolState {
public:
    ToolMode tool_ = ToolMode::Object;
    ObjectCategory object_category_ = ObjectCategory::Basic;
    TransformMode transform_mode_ = TransformMode::Move;
    core::SculptMode sculpt_mode_ = core::SculptMode::Raise;
    float brush_radius_ = 24.0f;
    float brush_strength_ = 0.9f;
    int active_region_id_ = 1;
    float flatten_target_ = 0.0f;
    bool stroke_active_ = false;
};

// 放置状态：对象面板写入、画布浮层读取。
class PlacementState {
public:
    bool place_enabled_ = false;
    bool place_collision_volume_ = false;
    core::PrimitiveKind place_kind_ = core::PrimitiveKind::Cube;
    core::LightType place_light_type_ = core::LightType::Point;
    std::string place_custom_class_key_;
    float place_size_ = 6.0f;
    float place_rotation_y_ = 0.0f;

    bool active() const { return place_enabled_; }
    void cancel() {
        place_enabled_ = false;
        place_collision_volume_ = false;
        place_custom_class_key_.clear();
    }
};

// 停靠布局与面板折叠状态。
class DockState {
public:
    bool dock_open_[5] = {true, true, true, true, true};
    int active_dock_panel_ = 2;
    int docker_content_y_ = 0;
    int left_panel_width_ = 272;
    bool resizing_left_panel_ = false;
    bool left_panel_resize_hover_ = false;
    bool right_panel_collapsed_ = false;

    void bind(ToolState* tool_state) { tool_state_ = tool_state; }

    void openDockPanel(ToolMode mode) {
        const int index = static_cast<int>(mode);
        if (index < 0 || index >= 3) return;
        dock_open_[index] = true;
        if (tool_state_) tool_state_->tool_ = mode;
        active_dock_panel_ = index;
    }
    void openParamPanel() {
        dock_open_[3] = true;
        active_dock_panel_ = 3;
    }
    void openMaterialBrowser() {
        dock_open_[4] = true;
        active_dock_panel_ = 4;
    }
    void closeDockPanel(ToolMode mode) { closeDockPanelAt(static_cast<int>(mode)); }
    void closeDockPanelAt(int index) {
        ToolMode tool = tool_state_ ? tool_state_->tool_ : ToolMode::Object;
        if (index < 0 || index >= 5 || !dock_open_[index]) return;
        dock_open_[index] = false;
        if (active_dock_panel_ != index) return;
        if (dock_open_[static_cast<int>(tool)]) {
            active_dock_panel_ = static_cast<int>(tool);
            return;
        }
        for (int i = 0; i < 5; ++i) {
            if (!dock_open_[i]) continue;
            active_dock_panel_ = i;
            if (i < 3 && tool_state_) tool_state_->tool_ = static_cast<ToolMode>(i);
            return;
        }
        active_dock_panel_ = static_cast<int>(tool);
    }
    void normalizeDockPanels() {
        ToolMode tool = tool_state_ ? tool_state_->tool_ : ToolMode::Object;
        if (active_dock_panel_ >= 0 && active_dock_panel_ < 5 && dock_open_[active_dock_panel_]) return;
        if (dock_open_[static_cast<int>(tool)]) {
            active_dock_panel_ = static_cast<int>(tool);
            return;
        }
        for (int i = 0; i < 5; ++i) {
            if (!dock_open_[i]) continue;
            active_dock_panel_ = i;
            if (i < 3 && tool_state_) tool_state_->tool_ = static_cast<ToolMode>(i);
            return;
        }
        active_dock_panel_ = static_cast<int>(tool);
    }

private:
    ToolState* tool_state_ = nullptr;
};

}  // namespace editor
}  // namespace cec
