#include "project/ProjectModuleApi.h"

#include "diagnostics/Log.h"
#include "scene/ActorClasses.h"

namespace cec {
namespace core {
namespace project {

namespace detail_projectmodule {

int registerActorClassBridge(const char* type_key, const char* display_name, const char* base_type_key,
                             ProjectActorFactory factory) {
    if (!type_key || !*type_key) return -1;
    if (core::isBuiltinActorClass(type_key)) return -1;
    core::ActorClassFactory wrapped;
    if (factory) {
        const ProjectActorFactory raw = factory;
        wrapped = [raw]() { return raw(); };
    }
    core::registerProjectActorClass(type_key, display_name ? display_name : type_key,
                                    base_type_key ? base_type_key : "", std::move(wrapped));
    LOG_FILE_INFO("project actor class registered: {} (base: {})", type_key,
                  base_type_key && *base_type_key ? base_type_key : "actor");
    return 0;
}

void logInfoBridge(const char* message) {
    if (message) LOG_FILE_INFO("[project] {}", message);
}

void logWarnBridge(const char* message) {
    if (message) LOG_FILE_WARN("[project] {}", message);
}

}  // namespace detail_projectmodule
using namespace detail_projectmodule;

const HostApi& defaultHostApi() {
    static const HostApi api = HostApi{kProjectModuleApiVersion, &registerActorClassBridge, &logInfoBridge,
                                        &logWarnBridge};
    return api;
}

bool isHostApiCompatible(const HostApi* host) {
    return host != nullptr && host->api_version == kProjectModuleApiVersion && host->register_actor_class != nullptr;
}

}  // namespace project
}  // namespace core
}  // namespace cec
