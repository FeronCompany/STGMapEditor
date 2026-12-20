#pragma once

#include <cstdint>
#include <memory>

#include "Export.h"
#include "scene/Actor.h"
#include "scene/ActorClasses.h"

// 项目 C++ 动态库与内核/编辑器之间的稳定扩展入口。
// 约束：项目模块与编辑器必须使用同一 MSVC 工具集、同一 ABI 的 cec_core.dll、/MD、C++17。
namespace cec {
namespace core {
namespace project {

constexpr uint32_t kProjectModuleApiVersion = 1;

// 项目 Actor 工厂函数签名（返回内核 Actor 派生实例）。
using ProjectActorFactory = std::shared_ptr<core::Actor> (*)();

// 内核提供给项目模块的宿主接口函数表；由编辑器加载项目 DLL 时传入。
struct HostApi {
    uint32_t api_version = kProjectModuleApiVersion;
    // 登记项目定义的 Actor 类；base_type_key 可为空（继承 core::Actor）。
    int (*register_actor_class)(const char* type_key, const char* display_name, const char* base_type_key,
                                ProjectActorFactory factory);
    // 输出日志到编辑器/内核日志系统。
    void (*log_info)(const char* message);
    void (*log_warn)(const char* message);
};

// 项目运行库 DLL 需要导出的注册入口（extern "C"）。
// 项目侧定义示例：
//   extern "C" __declspec(dllexport) int cec_project_register_module(const HostApi* host) { ... }
using RegisterModuleFn = int (*)(const HostApi* host);

// 生成默认宿主接口（供编辑器/测试使用）。
CEC_CORE_API const HostApi& defaultHostApi();
// 检查宿主接口版本是否兼容。
CEC_CORE_API bool isHostApiCompatible(const HostApi* host);

}  // namespace project
}  // namespace core
}  // namespace cec
