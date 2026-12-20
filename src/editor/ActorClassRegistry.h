#pragma once

#include "scene/ActorClasses.h"

namespace cec {
namespace editor {

// 兼容别名：类注册表已下沉到内核 core/。
using ActorClassSource = core::ActorClassSource;
using ActorClassInfo = core::ActorClassInfo;
using ActorClassFactory = core::ActorClassFactory;
using core::findActorClass;
using core::isBuiltinActorClass;
using core::listActorClasses;
using core::registerActorClass;
using core::registerProjectActorClass;
using core::registerScriptActorClass;
using core::removeActorClassesBySource;
using core::ensureBuiltinActorClasses;
using core::createDefaultActorForClass;

}  // namespace editor
}  // namespace cec
