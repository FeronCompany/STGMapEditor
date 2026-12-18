#pragma once

#include <string>
#include <unordered_map>

#include "script/ScriptValue.h"

namespace cec {
namespace core {

// PD Script 类实例：保存类型名与字段表。
class ScriptObject {
public:
    std::string type_name;
    std::unordered_map<std::string, ScriptValue> fields;
};

}  // namespace core
}  // namespace cec
