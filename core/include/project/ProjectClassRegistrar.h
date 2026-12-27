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

// 项目侧材质节点类登记结构：可继承内置或其它项目/脚本节点类，并覆盖 HLSL/默认值/端口/属性类型。
struct ProjectMaterialNodeRegistration {
    std::string type_key;
    std::string display_name;
    std::string base_type_key;
    int input_count = -1;
    int output_count = -1;
    int property_kind = -1;
    int is_parameter = -1;
    int is_texture = -1;
    int has_default_value = 0;
    float default_value[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    std::string default_name;
    std::string hlsl;
};

inline std::vector<ProjectMaterialNodeRegistration>& projectMaterialNodeRegistry() {
    static std::vector<ProjectMaterialNodeRegistration> registry;
    return registry;
}

// 用法（项目 cpp_source 内）：
//   static AutoRegisterMaterialNodeClass g_tint("project_tint", "Project Tint", "param_color",
//       "float4({value.x}, {value.y}, {value.z}, 1.0)");
class AutoRegisterMaterialNodeClass {
public:
    AutoRegisterMaterialNodeClass(const char* type_key, const char* display_name, const char* base_type_key,
                                  const char* hlsl = nullptr, int input_count = -1, int output_count = -1,
                                  int property_kind = -1, int has_default_value = 0, float r = 1.0f, float g = 1.0f,
                                  float b = 1.0f, float a = 1.0f, const char* default_name = nullptr) {
        if (!type_key || !*type_key) return;
        ProjectMaterialNodeRegistration entry;
        entry.type_key = type_key;
        entry.display_name = display_name ? display_name : type_key;
        entry.base_type_key = base_type_key ? base_type_key : "";
        entry.input_count = input_count;
        entry.output_count = output_count;
        entry.property_kind = property_kind;
        entry.has_default_value = has_default_value;
        entry.default_value[0] = r;
        entry.default_value[1] = g;
        entry.default_value[2] = b;
        entry.default_value[3] = a;
        entry.default_name = default_name ? default_name : "";
        entry.hlsl = hlsl ? hlsl : "";
        projectMaterialNodeRegistry().push_back(std::move(entry));
    }
};

inline int registerProjectClasses(const HostApi* host) {
    if (!isHostApiCompatible(host)) return -1;
    if (!host->register_actor_class_checked) return -1;
    for (const ProjectClassRegistration& entry : projectClassRegistry()) {
        if (host->register_actor_class_checked(projectModuleAbiSignature(), entry.type_key.c_str(),
                                               entry.display_name.c_str(), entry.base_type_key.c_str(),
                                               entry.factory) != 0) {
            return -2;
        }
    }
    if (host->register_material_node_class) {
        for (const ProjectMaterialNodeRegistration& entry : projectMaterialNodeRegistry()) {
            MaterialNodeClassDesc desc;
            desc.type_key = entry.type_key.c_str();
            desc.display_name = entry.display_name.c_str();
            desc.base_type_key = entry.base_type_key.c_str();
            desc.input_count = entry.input_count;
            desc.output_count = entry.output_count;
            desc.property_kind = entry.property_kind;
            desc.is_parameter = entry.is_parameter;
            desc.is_texture = entry.is_texture;
            desc.has_default_value = entry.has_default_value;
            for (int i = 0; i < 4; ++i) desc.default_value[i] = entry.default_value[i];
            desc.default_name = entry.default_name.empty() ? nullptr : entry.default_name.c_str();
            desc.hlsl = entry.hlsl.empty() ? nullptr : entry.hlsl.c_str();
            if (host->register_material_node_class(&desc) != 0) return -3;
        }
    }
    return 0;
}

}  // namespace project
}  // namespace core
}  // namespace cec
