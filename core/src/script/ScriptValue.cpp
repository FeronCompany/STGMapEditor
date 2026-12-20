#include "script/ScriptValue.h"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

#include "ScriptObject.h"

namespace cec {
namespace core {

ScriptValue::ScriptValue() = default;

ScriptValue::ScriptValue(bool value) : type_(Type::Bool), bool_(value) {}

ScriptValue::ScriptValue(int value) : type_(Type::Int), int_(value) {}

ScriptValue::ScriptValue(long long value) : type_(Type::Int), int_(value) {}

ScriptValue::ScriptValue(double value) : type_(Type::Double), double_(value) {}

ScriptValue::ScriptValue(const std::string& value) : type_(Type::String), string_(value) {}

ScriptValue::ScriptValue(std::string&& value) : type_(Type::String), string_(std::move(value)) {}

ScriptValue::ScriptValue(const char* value)
    : type_(Type::String), string_(value ? value : "") {}

ScriptValue::ScriptValue(std::vector<ScriptValue> items)
    : type_(Type::Array), array_(std::move(items)) {}

bool ScriptValue::asBool() const {
    switch (type_) {
        case Type::Null:
            return false;
        case Type::Bool:
            return bool_;
        case Type::Int:
            return int_ != 0;
        case Type::Double:
            return double_ != 0.0;
        case Type::String:
            return !string_.empty();
        case Type::Array:
            return !array_.empty();
        case Type::Object:
            return object_ != nullptr;
        case Type::Function:
            return closure_ != nullptr;
        case Type::Native:
            return native_pointer_ != nullptr;
    }
    return false;
}

long long ScriptValue::asInt() const {
    switch (type_) {
        case Type::Bool:
            return bool_ ? 1 : 0;
        case Type::Int:
            return int_;
        case Type::Double:
            return static_cast<long long>(double_);
        default:
            return 0;
    }
}

double ScriptValue::asDouble() const {
    switch (type_) {
        case Type::Bool:
            return bool_ ? 1.0 : 0.0;
        case Type::Int:
            return static_cast<double>(int_);
        case Type::Double:
            return double_;
        default:
            return 0.0;
    }
}

const std::string& ScriptValue::asString() const { return string_; }

std::string ScriptValue::toString() const {
    switch (type_) {
        case Type::Null:
            return "null";
        case Type::Bool:
            return bool_ ? "true" : "false";
        case Type::Int:
            return std::to_string(int_);
        case Type::Double: {
            if (std::isnan(double_)) return "nan";
            if (std::isinf(double_)) return double_ > 0.0 ? "inf" : "-inf";
            double normalized = (double_ == 0.0) ? 0.0 : double_;
            std::ostringstream out;
            out << std::setprecision(15) << normalized;
            return out.str();
        }
        case Type::String:
            return string_;
        case Type::Array: {
            std::string out = "{";
            for (size_t i = 0; i < array_.size(); ++i) {
                if (i != 0) out += ", ";
                out += array_[i].toString();
            }
            out += "}";
            return out;
        }
        case Type::Object:
            return object_ ? object_->type_name : std::string("null");
        case Type::Function:
            return "<lambda>";
        case Type::Native:
            return native_type_.empty() ? std::string("<native>") : "<" + native_type_ + ">";
    }
    return std::string();
}

bool ScriptValue::equals(const ScriptValue& other) const {
    if (isNumber() && other.isNumber()) {
        if (isInt() && other.isInt()) return int_ == other.int_;
        return asDouble() == other.asDouble();
    }
    if (type_ != other.type_) return false;
    switch (type_) {
        case Type::Null:
            return true;
        case Type::Bool:
            return bool_ == other.bool_;
        case Type::Int:
            return int_ == other.int_;
        case Type::Double:
            return double_ == other.double_;
        case Type::String:
            return string_ == other.string_;
        case Type::Array:
            if (array_.size() != other.array_.size()) return false;
            for (size_t i = 0; i < array_.size(); ++i) {
                if (!array_[i].equals(other.array_[i])) return false;
            }
            return true;
        case Type::Object:
            return object_ == other.object_;
        case Type::Function:
            return closure_ == other.closure_;
        case Type::Native:
            return native_pointer_ == other.native_pointer_;
    }
    return false;
}

ScriptValue ScriptValue::makeObject(std::shared_ptr<ScriptObject> object) {
    ScriptValue value;
    value.type_ = Type::Object;
    value.object_ = std::move(object);
    return value;
}

ScriptValue ScriptValue::makeFunction(std::shared_ptr<ScriptClosure> closure) {
    ScriptValue value;
    value.type_ = Type::Function;
    value.closure_ = std::move(closure);
    return value;
}

ScriptValue ScriptValue::makeArray(std::vector<ScriptValue> items) {
    return ScriptValue(std::move(items));
}

ScriptValue ScriptValue::makeNative(void* pointer, const std::string& type_name) {
    return makeNative(pointer, type_name, std::shared_ptr<void>());
}

ScriptValue ScriptValue::makeNative(void* pointer, const std::string& type_name,
                                    std::shared_ptr<void> owner) {
    ScriptValue value;
    value.type_ = Type::Native;
    value.native_pointer_ = pointer;
    value.native_type_ = type_name;
    value.native_owner_ = std::move(owner);
    return value;
}

}  // namespace core
}  // namespace cec
