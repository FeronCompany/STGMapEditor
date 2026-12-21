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

// 项目自定义材质节点类描述（稳定 C 结构，供项目 C++ DLL 登记继承自材质节点基类的衍生节点类）。
// input_count/output_count/property_kind/is_parameter/is_texture 为 -1 时表示继承 base_type_key 对应父类。
// hlsl 支持占位符：{in0}/{in1}/...（可写成 {in0:默认HLSL} 指定未连接默认值）、{value.x..w}、{channel}、{uv}、{tex}、{out}。
struct MaterialNodeClassDesc {
    const char* type_key = nullptr;
    const char* display_name = nullptr;
    const char* base_type_key = nullptr;  // 内置节点类型键（如 "multiply"/"param_color"）或其它自定义节点键；空为根类
    int input_count = -1;
    int output_count = -1;
    int property_kind = -1;  // -1 继承 / 0 无 / 1 Float / 2 Color / 3 ClampRange / 4 ChannelIndex / 5 TexturePath
    int is_parameter = -1;
    int is_texture = -1;
    int has_default_value = 0;
    float default_value[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const char* default_name = nullptr;
    const char* hlsl = nullptr;
};

// 内核提供给项目模块的宿主接口函数表；由编辑器加载项目 DLL 时传入。
// 为兼容已编译的旧项目模块，结构体仅在末尾追加字段，api_version 保持 1。
struct HostApi {
    uint32_t api_version = kProjectModuleApiVersion;
    // 登记项目定义的 Actor 类；base_type_key 可为空（继承 core::Actor）。
    int (*register_actor_class)(const char* type_key, const char* display_name, const char* base_type_key,
                                ProjectActorFactory factory);
    // 输出日志到编辑器/内核日志系统。
    void (*log_info)(const char* message);
    void (*log_warn)(const char* message);
    // 登记项目 C++ 定义的衍生材质节点类；返回 0 成功，-1 参数/重名错误，-2 父类不存在。
    int (*register_material_node_class)(const MaterialNodeClassDesc* desc);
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
