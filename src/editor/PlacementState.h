#pragma once

#include <string>

#include "render/Rasterizer.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace editor {

// 放置状态：对象面板写入、画布浮层读取。
class PlacementState {
public:
    bool place_enabled_ = false;
    bool place_collision_volume_ = false;
    bool place_audio_source_ = false;
    bool place_player_actor_ = false;
    bool place_camera_actor_ = false;
    core::PrimitiveKind place_kind_ = core::PrimitiveKind::Cube;
    core::LightType place_light_type_ = core::LightType::Point;
    std::string place_custom_class_key_;
    float place_size_ = 6.0f;
    float place_rotation_y_ = 0.0f;

    bool active() const { return place_enabled_; }
    void cancel() {
        place_enabled_ = false;
        place_collision_volume_ = false;
        place_audio_source_ = false;
        place_player_actor_ = false;
        place_camera_actor_ = false;
        place_custom_class_key_.clear();
    }
};

}  // namespace editor
}  // namespace cec
