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
    core::SculptMode sculpt_mode_ = core::SculptMode::None;
    float brush_radius_ = 24.0f;
    float brush_strength_ = 0.9f;
    int active_region_id_ = 1;
    float flatten_target_ = 0.0f;
    bool stroke_active_ = false;
    // 地形材质涂抹状态：开启后地形工具左键涂抹当前选中的材质槽，Shift 擦除。
    bool terrain_material_paint_ = false;
    // 擦除笔刷：开启后左键涂抹把遮罩还原为底色（默认地形材质），不改当前选中的材质槽。
    bool terrain_material_erase_ = false;
    // 当前选中的地形材质槽；-1 表示尚未选中任何槽（不默认选中）。
    int terrain_material_slot_ = -1;
    // 本次按下是否起笔于画布（按下帧 hover 暂时无效时可在这笔后续帧补上，避免整笔涂抹无效）。
    bool terrain_material_stroke_armed_ = false;
    // 植被浏览器子面板与植被笔刷状态：植被类型用稳定 id 记录，避免撤销/重排后错选。
    bool vegetation_browser_ = false;
    bool vegetation_paint_ = false;
    bool vegetation_erase_ = false;
    bool vegetation_stroke_armed_ = false;
    int vegetation_type_id_ = 0;
    // 地形面板地块列表选中的稳定地块坐标；未选中时不显示地块高亮。
    bool tile_selected_ = false;
    int selected_tile_x_ = 0;
    int selected_tile_z_ = 0;
};

}  // namespace editor
}  // namespace cec
