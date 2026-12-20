#pragma once

#include <string>

#include "Export.h"

namespace cec {
namespace core {

// 刚体运动类型：Static 固定、Dynamic 受重力与冲量、Kinematic 由脚本/移动指令驱动。
enum class ActorMotionType { Static = 0, Dynamic, Kinematic, Count };

CEC_CORE_API int actorMotionTypeCount();
CEC_CORE_API const char* actorMotionTypeName(ActorMotionType type);
CEC_CORE_API const char* actorMotionTypeKey(ActorMotionType type);
CEC_CORE_API ActorMotionType actorMotionTypeFromKey(const std::string& key);

}  // namespace core
}  // namespace cec
