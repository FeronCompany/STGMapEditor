#pragma once

#include "editor/EditorTypes.h"
#include "editor/TransformGizmo.h"
#include "scene/Terrain.h"

namespace cec {
namespace editor {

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

}  // namespace editor
}  // namespace cec