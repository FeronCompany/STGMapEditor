#pragma once

#include <memory>
#include <string>

#include "scene/ActorClasses.h"

namespace cec {
namespace editor {

// 兼容别名：公共 Actor 基类已下沉到内核 core/，由 cec_core.dll 导出。
using BaseGeometry = core::BaseGeometry;
using CollisionVolume = core::CollisionVolume;

// 场景读档工厂：按场景中的 Actor 类型键重建 Actor。
// 历史类型键 "actor" 兼容映射为 BaseGeometry（再按根组件推断默认名）。
std::shared_ptr<core::Actor> createEditorActorForType(const std::string& type_key);

}  // namespace editor
}  // namespace cec
