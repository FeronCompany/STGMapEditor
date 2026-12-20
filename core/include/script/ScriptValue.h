#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"

namespace cec {
namespace core {

class ScriptObject;
class ScriptClosure;

// PD Script 运行时值：弱类型，支持空值、布尔、整数、浮点、字符串、脚本对象、函数闭包与宿主原生句柄。
class CEC_CORE_API ScriptValue {
public:
    enum class Type { Null, Bool, Int, Double, String, Array, Object, Function, Native };

    ScriptValue();
    explicit ScriptValue(bool value);
    explicit ScriptValue(int value);
    explicit ScriptValue(long long value);
    explicit ScriptValue(double value);
    explicit ScriptValue(const std::string& value);
    explicit ScriptValue(std::string&& value);
    explicit ScriptValue(const char* value);
    explicit ScriptValue(std::vector<ScriptValue> items);

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isInt() const { return type_ == Type::Int; }
    bool isDouble() const { return type_ == Type::Double; }
    bool isNumber() const { return type_ == Type::Int || type_ == Type::Double; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }
    bool isFunction() const { return type_ == Type::Function; }
    bool isNative() const { return type_ == Type::Native; }

    // 按脚本真值规则转换当前值。
    bool asBool() const;
    // 读取整数视图，非整数类型按零值或截断处理。
    long long asInt() const;
    // 读取浮点视图，非数值类型按零值处理。
    double asDouble() const;
    // 读取字符串内容，非字符串类型返回空串。
    const std::string& asString() const;
    // 读取数组元素列表，非数组类型返回空列表。
    const std::vector<ScriptValue>& asArray() const { return array_; }
    // 读取脚本对象引用，非对象类型返回空指针。
    std::shared_ptr<ScriptObject> asObject() const { return object_; }
    // 读取脚本函数闭包引用，非函数类型返回空指针。
    std::shared_ptr<ScriptClosure> asFunction() const { return closure_; }
    // 读取宿主原生句柄指针与类型名。
    void* nativePointer() const { return native_pointer_; }
    const std::string& nativeTypeName() const { return native_type_; }
    // 原生对象的所有权保持者（例如组件字段的 shared_ptr<Component>），供宿主安全接管句柄。
    const std::shared_ptr<void>& nativeOwner() const { return native_owner_; }

    // 生成用于日志与字符串拼接的文本表示。
    std::string toString() const;
    // 按类型规则比较两个值是否相等。
    bool equals(const ScriptValue& other) const;

    // 由脚本对象引用构造值，供解释器内部使用。
    static ScriptValue makeObject(std::shared_ptr<ScriptObject> object);
    // 由脚本函数闭包构造值，供解释器内部使用。
    static ScriptValue makeFunction(std::shared_ptr<ScriptClosure> closure);
    // 由数组字面量元素构造值。
    static ScriptValue makeArray(std::vector<ScriptValue> items);
    // 由宿主指针与类型名构造原生对象值，句柄生命周期由宿主管理。
    static ScriptValue makeNative(void* pointer, const std::string& type_name);
    // 带 shared_ptr 所有权保持的原生对象值，用于脚本字段创建的组件等对象。
    static ScriptValue makeNative(void* pointer, const std::string& type_name, std::shared_ptr<void> owner);

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    long long int_ = 0;
    double double_ = 0.0;
    std::string string_;
    std::vector<ScriptValue> array_;
    std::shared_ptr<ScriptObject> object_;
    std::shared_ptr<ScriptClosure> closure_;
    void* native_pointer_ = nullptr;
    std::string native_type_;
    std::shared_ptr<void> native_owner_;
};

}  // namespace core
}  // namespace cec
