#pragma once

#include <string>
#include <unordered_map>

#include "script/ScriptValue.h"

namespace cec {
namespace core {

// PD Script 类实例：保存类型名、字段表与绑定的宿主原生对象句柄。
class ScriptObject {
public:
    std::string type_name;
    std::unordered_map<std::string, ScriptValue> fields;
    // 绑定到宿主原生对象（如 Actor*）时保存，用于 `$::` 调用父 C++ 原生方法。
    void* native_handle = nullptr;
    std::string native_type;
};

}  // namespace core
}  // namespace cec
