#include "editor/EditorActors.h"

#include "scene/ActorClasses.h"

namespace cec {
namespace editor {

std::shared_ptr<core::Actor> createEditorActorForType(const std::string& type_key) {
    // 历史类型键 "actor" 兼容映射为 BaseGeometry（再按根组件推断默认名）。
    if (type_key == "actor") return std::make_shared<core::BaseGeometry>();
    core::ensureBuiltinActorClasses();
    if (core::findActorClass(type_key)) {
        if (std::shared_ptr<core::Actor> actor = core::createDefaultActorForClass(type_key)) return actor;
    }
    return std::make_shared<core::Actor>();
}

}  // namespace editor
}  // namespace cec
