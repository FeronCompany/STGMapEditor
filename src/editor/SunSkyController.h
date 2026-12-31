#pragma once

namespace cec {
namespace core {
  struct InputState;
  class Ui;
}
}

#include <optional>
#include "scene/World.h"

namespace cec {
namespace editor {
  class EditorDocument;
  class EditorHistory;
  class InteractionController;
  class SelectionState;
  class EditorStatus;

struct EditorContext;

// 太阳/天空编辑参数、角度换算、方向编辑与撤销差异轮询。
class SunSkyController {
public:
    float sun_north_south_ = 90.0f;
    float sun_elevation_ = 45.0f;
    float sun_latitude_ = 40.0f;
    float sun_longitude_ = 0.0f;
    float sun_time_ = 12.0f;
    core::DirectionalLight sun_last_state_;
    bool sun_change_active_ = false;
    core::SkyEffect sky_last_state_;
    bool sky_change_active_ = false;
    bool sun_direction_active_ = false;
    int sun_drag_ring_ = -1;
    int sun_hover_ring_ = -1;
    float sun_drag_start_ns_ = 90.0f;
    float sun_drag_start_el_ = 0.0f;
    float sun_drag_start_angle_ = 0.0f;
    bool sun_drag_angle_valid_ = false;

    void bindContext(EditorContext& ctx);
    void syncSunAngles();
    void applySolarDirection();
    void syncSolarFromDirection();
    core::Vec3 sunDirectionFromAngles(float north_south_deg, float elevation_deg) const;
    void sunAnglesFromDirection(const core::Vec3& direction, float* out_north_south, float* out_elevation) const;
    void pollSunUndo();
    void pollSkyUndo();
    // 布置太阳（每个地图一个，未添加天空时一并添加天空效果并选中太阳）。
    void placeSun();
    // 添加天空效果（每个地图一个）并选中天空。
    void addSky();
    void deleteSun();
    void deleteSky();

private:
    struct Context {
        EditorDocument& document;
        EditorHistory& history;
        core::InputState& input;
        InteractionController& interaction;
        SelectionState& selection;
        EditorStatus& status;
        core::Ui& ui;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec