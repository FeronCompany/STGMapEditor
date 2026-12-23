#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "render/Material.h"

namespace cec {
namespace core {

// 材质节点类来源：内核 C++、编辑器 C++、项目 C++ 模块、PD 脚本、自定义注册。
enum class MaterialNodeClassSource { EngineCpp = 0, EditorCpp, ProjectCpp, PdScript, Custom };

// 材质节点类的元数据（统一继承自 MaterialNodeClass 的类描述）。
struct CEC_CORE_API MaterialNodeClassInfo {
    std::string type_key;
    std::string display_name;
    MaterialNodeClassSource source = MaterialNodeClassSource::Custom;
    std::string base_type_key;  // 父节点类 type_key；根节点为空或 "material_node"
    std::string source_path;
    bool editor_read_only = false;
};

// 节点属性编辑类型（编辑器据此生成属性/内联控件，自定义节点可通过继承获得）。
enum class MaterialNodePropertyKind {
    Inherit = -1,
    None = 0,
    Float = 1,
    Color = 2,
    ClampRange = 3,
    ChannelIndex = 4,
    TexturePath = 5,
    Vector4 = 6
};

// 节点 HLSL 发射上下文：由材质编译器提供输入表达式与参数/纹理槽索引查询。
struct MaterialNodeEmitContext {
    bool shadow = false;
    std::string uv_expr = "i.uv";
    std::function<std::string(int node_id, int pin, const char* fallback)> input_expr;
    std::function<int(int node_id)> param_index;
    std::function<int(int node_id)> texture_index;
};

// 材质节点类基类：所有内置/项目 C++/脚本衍生节点类统一继承自此基类。
class CEC_CORE_API MaterialNodeClass {
public:
    virtual ~MaterialNodeClass() = default;

    virtual const char* typeKey() const = 0;
    virtual int inputCount() const = 0;
    virtual int outputCount() const = 0;
    virtual std::string inputLabel(int pin) const {
        (void)pin;
        return std::string();
    }
    virtual std::string outputLabel(int pin) const {
        (void)pin;
        return std::string();
    }
    // 为节点实例填充该类的默认参数（派生类先继承父类默认值，再覆盖自身默认值）。
    virtual void applyDefaults(MaterialNode& node) const = 0;
    // 生成节点 HLSL 语句（写入 out_var）；返回 false 时写 error。
    virtual bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                          std::string* out_code, std::string* error) const = 0;
    virtual MaterialNodePropertyKind propertyKind() const { return MaterialNodePropertyKind::None; }
    virtual bool isParameter() const { return false; }
    virtual bool isTextureSample() const { return false; }
    virtual bool isOutput() const { return false; }
};

using MaterialNodeClassPtr = std::shared_ptr<MaterialNodeClass>;

// 自定义（C++ 模块 / 脚本）节点类相对父类的可选覆盖项；未设置项继承父类。
struct CEC_CORE_API MaterialNodeClassOverrides {
    int input_count = -1;
    int output_count = -1;
    MaterialNodePropertyKind property_kind = MaterialNodePropertyKind::Inherit;
    int is_parameter = -1;
    int is_texture = -1;
    int has_default_value = 0;
    Vec4 default_value = Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    std::string default_name;
    std::string hlsl;
    std::vector<std::string> input_labels;
    std::vector<std::string> output_labels;
};

// 通用注册/查询/继承接口。
CEC_CORE_API void registerMaterialNodeClass(const MaterialNodeClassInfo& info, MaterialNodeClassPtr node_class);
CEC_CORE_API void ensureBuiltinMaterialNodeClasses();
CEC_CORE_API const MaterialNodeClassInfo* findMaterialNodeClassInfo(const std::string& type_key);
CEC_CORE_API const MaterialNodeClass* findMaterialNodeClass(const std::string& type_key);
CEC_CORE_API std::vector<MaterialNodeClassInfo> listMaterialNodeClasses();
CEC_CORE_API bool isBuiltinMaterialNodeClass(const std::string& type_key);
CEC_CORE_API bool materialNodeClassInheritsFrom(const std::string& type_key, const std::string& base_type_key);
CEC_CORE_API void removeMaterialNodeClassesBySource(MaterialNodeClassSource source);
// 按节点类初始化实例：写入 type 并应用该类默认值。
CEC_CORE_API bool instantiateMaterialNodeClass(const std::string& type_key, MaterialNode* node);

// 登记项目 C++ 模块或脚本衍生节点类：解析父类并按需继承端口/属性/HLSL。
CEC_CORE_API int registerProjectMaterialNodeClass(const std::string& type_key, const std::string& display_name,
                                                  const std::string& base_type_key,
                                                  const MaterialNodeClassOverrides& overrides);
CEC_CORE_API int registerScriptMaterialNodeClass(const std::string& type_key, const std::string& display_name,
                                                 const std::string& base_type_key,
                                                 const std::string& source_path,
                                                 const MaterialNodeClassOverrides& overrides);

// 节点元数据查询（统一走节点类注册表，内置与自定义节点行为一致）。
CEC_CORE_API std::string materialNodeDisplayName(const std::string& type_key);
CEC_CORE_API MaterialNodePropertyKind materialNodePropertyKind(const std::string& type_key);
CEC_CORE_API bool materialNodeIsParameter(const std::string& type_key);
CEC_CORE_API bool materialNodeIsTextureSample(const std::string& type_key);
CEC_CORE_API bool materialNodeIsOutput(const std::string& type_key);
CEC_CORE_API std::string materialNodeInputLabel(const std::string& type_key, int pin);

// 扫描脚本目录下的材质节点类脚本（script/material_nodes/*.pdscript）并登记为 PdScript 来源。
CEC_CORE_API bool loadMaterialNodeScripts(const std::string& script_dir, std::string* out_error);

}  // namespace core
}  // namespace cec
