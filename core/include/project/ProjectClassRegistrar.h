#pragma once

#include <memory>
#include <string>
#include <vector>

#include "project/ProjectModuleApi.h"
#include "scene/Actor.h"

// 项目侧头文件辅助：允许项目各 C++ 类通过静态注册对象登记到项目模块，无需手动修改入口文件。
// 用法（项目 cpp_source 内）：
//   static AutoRegisterActorClass g_register("my_class", "MyClass", "base_geometry", &createMyClass);
// 项目模块入口只需：
//   extern "C" __declspec(dllexport) int cec_project_register_module(const HostApi* host) {
//       return registerProjectClasses(host);
//   }
namespace cec {
namespace core {
namespace project {

struct ProjectClassRegistration {
    std::string type_key;
    std::string display_name;
    std::string base_type_key;
    ProjectActorFactory factory = nullptr;
};

inline std::vector<ProjectClassRegistration>& projectClassRegistry() {
    static std::vector<ProjectClassRegistration> registry;
    return registry;
}

class AutoRegisterActorClass {
public:
    AutoRegisterActorClass(const char* type_key, const char* display_name, const char* base_type_key,
                           ProjectActorFactory factory) {
        if (!type_key || !*type_key) return;
        projectClassRegistry().push_back(ProjectClassRegistration{
            type_key, display_name ? display_name : type_key, base_type_key ? base_type_key : "", factory});
    }
};

inline int registerProjectClasses(const HostApi* host) {
    if (!isHostApiCompatible(host)) return -1;
    for (const ProjectClassRegistration& entry : projectClassRegistry()) {
        if (host->register_actor_class(entry.type_key.c_str(), entry.display_name.c_str(),
                                       entry.base_type_key.c_str(), entry.factory) != 0) {
            return -2;
        }
    }
    return 0;
}

}  // namespace project
}  // namespace core
}  // namespace cec
