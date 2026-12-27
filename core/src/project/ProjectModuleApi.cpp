#include "project/ProjectModuleApi.h"

#include "diagnostics/Log.h"
#include "render/MaterialNodeClass.h"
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

int registerActorClassLegacyBridge(const char* type_key, const char* display_name, const char* base_type_key,
                                   ProjectActorFactory factory) {
    (void)display_name;
    (void)base_type_key;
    (void)factory;
    LOG_FILE_WARN("Legacy project module actor registration rejected for '{}': rebuild the project against the "
                  "current core SDK (InitEnv.bat build)",
                  type_key ? type_key : "");
    return -1;
}

int registerActorClassCheckedBridge(uint32_t core_abi_signature, const char* type_key, const char* display_name,
                                    const char* base_type_key, ProjectActorFactory factory) {
    if (core_abi_signature != projectModuleAbiSignature()) {
        LOG_FILE_WARN("Project module actor ABI mismatch for '{}': module={} core={}; rebuild the project against "
                      "the current core SDK",
                      type_key ? type_key : "", core_abi_signature, projectModuleAbiSignature());
        return -1;
    }
    return registerActorClassBridge(type_key, display_name, base_type_key, factory);
}

void logInfoBridge(const char* message) {
    if (message) LOG_FILE_INFO("[project] {}", message);
}

void logWarnBridge(const char* message) {
    if (message) LOG_FILE_WARN("[project] {}", message);
}

int registerMaterialNodeClassBridge(const MaterialNodeClassDesc* desc) {
    if (!desc || !desc->type_key || !*desc->type_key) return -1;
    if (core::isBuiltinMaterialNodeClass(desc->type_key)) return -1;
    core::MaterialNodeClassOverrides overrides;
    if (desc->input_count >= 0) overrides.input_count = desc->input_count;
    if (desc->output_count >= 0) overrides.output_count = desc->output_count;
    if (desc->property_kind >= -1 && desc->property_kind <= 5) {
        overrides.property_kind = static_cast<core::MaterialNodePropertyKind>(desc->property_kind);
    }
    if (desc->is_parameter >= 0) overrides.is_parameter = desc->is_parameter != 0 ? 1 : 0;
    if (desc->is_texture >= 0) overrides.is_texture = desc->is_texture != 0 ? 1 : 0;
    if (desc->has_default_value) {
        overrides.has_default_value = 1;
        overrides.default_value = core::Vec4(desc->default_value[0], desc->default_value[1],
                                             desc->default_value[2], desc->default_value[3]);
    }
    if (desc->default_name) overrides.default_name = desc->default_name;
    if (desc->hlsl) overrides.hlsl = desc->hlsl;
    const int result = core::registerProjectMaterialNodeClass(
        desc->type_key, desc->display_name ? desc->display_name : desc->type_key,
        desc->base_type_key ? desc->base_type_key : "", overrides);
    if (result == 0) {
        LOG_FILE_INFO("project material node class registered: {} (base: {})", desc->type_key,
                      desc->base_type_key && *desc->base_type_key ? desc->base_type_key : "material_node");
    } else {
        LOG_FILE_WARN("project material node class rejected: {} (code {})", desc->type_key, result);
    }
    return result;
}

}  // namespace detail_projectmodule
using namespace detail_projectmodule;

const HostApi& defaultHostApi() {
    static const HostApi api = HostApi{kProjectModuleApiVersion, &registerActorClassLegacyBridge, &logInfoBridge,
                                        &logWarnBridge, &registerMaterialNodeClassBridge,
                                        &registerActorClassCheckedBridge};
    return api;
}

bool isHostApiCompatible(const HostApi* host) {
    return host != nullptr && host->api_version == kProjectModuleApiVersion && host->register_actor_class != nullptr;
}

}  // namespace project
}  // namespace core
}  // namespace cec
