#pragma once

#include <string>

#include "editor/EditorCamera.h"
#include "render/SceneRenderer.h"

namespace cec {
namespace editor {

// 视口视图状态：相机、显示开关、渲染视图模式、渲染结果与相机导航累积状态。
struct EditorViewState {
    EditorCamera camera_;
    float camera_move_speed_ = 1.0f;
    bool show_regions_ = true;
    bool show_contours_ = true;
    bool show_light_gizmos_ = true;
    bool show_audio_ranges_ = true;
    bool show_camera_angle_guides_ = true;
    bool show_mesh_wireframe_ = false;
    bool show_xray_ = false;
    bool show_colliders_ = false;
    bool show_object_outlines_ = false;
    int render_mode_ = 0;
    int effect_view_ = 0;
    core::MeshShadowMode mesh_shadows_ = core::MeshShadowMode::Compatible;
    bool show_render_stats_ = false;
    core::SceneRenderResult render_result_;
    float render_ms_ = 0.0f;
    float region_band_width_ = 0.0f;
    bool orbiting_ = false;
    bool suppress_right_orbit_ = false;
    bool panning_ = false;
    float orbit_pending_x_ = 0.0f;
    float orbit_pending_y_ = 0.0f;
    float pan_pending_x_ = 0.0f;
    float pan_pending_y_ = 0.0f;
    std::string pending_screenshot_;
};

}  // namespace editor
}  // namespace cec
