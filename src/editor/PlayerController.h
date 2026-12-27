#pragma once

#include "input/KeyBindings.h"

namespace cec {
namespace core {
class World;
}
namespace editor {

// 第一人称玩家控制器：按项目键位绑定控制主角水平移动，鼠标增量控制偏航与俯仰。
class PlayerController {
public:
    // 绑定并控制场景中的主角（优先 PlayerActor，否则使用首个带摄像头组件的 Actor）；成功返回 true。
    bool update(core::World& world, const core::InputState& input, float dt,
                const core::PlayerKeyBindings& bindings);
    // 清除当前控制目标与视角状态，在会话开始/结束时调用。
    void reset();

private:
    int actor_id_ = 0;
    float yaw_ = 0.0f;
    float pitch_ = 0.0f;
};

}  // namespace editor
}  // namespace cec
