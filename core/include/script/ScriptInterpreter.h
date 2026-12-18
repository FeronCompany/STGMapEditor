#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "diagnostics/Log.h"
#include "script/ScriptValue.h"

namespace cec {
namespace core {

class ScriptInterpreter;

// 宿主原生函数调用上下文：arguments 为脚本传入参数，结果写入 result。
class CEC_CORE_API ScriptCallContext {
public:
    ScriptInterpreter* interpreter = nullptr;
    std::string function_name;
    std::vector<ScriptValue> arguments;
    ScriptValue result;
    std::string error;

    // 记录当前调用错误并返回非零错误码。
    int fail(const std::string& message);
};

// 宿主原生函数签名：返回 0 表示成功，非 0 时需通过 fail 填写错误信息。
using ScriptNativeFunction = std::function<int(ScriptCallContext&)>;

// PD Script 解释器：解析脚本文件与字符串，执行顶层声明并调用脚本或宿主函数。
class CEC_CORE_API ScriptInterpreter {
public:
    ScriptInterpreter();
    ~ScriptInterpreter();

    ScriptInterpreter(const ScriptInterpreter&) = delete;
    ScriptInterpreter& operator=(const ScriptInterpreter&) = delete;

    // 初始化运行时并注册内置日志函数。
    int init();
    // 释放全部脚本与宿主绑定状态。
    int destroy();
    // 清空已加载脚本与搜索路径，保留宿主原生函数绑定。
    int reset();
    // 暂停/恢复脚本执行；暂停期间函数调用会被跳过并返回空结果。
    int setPaused(bool paused);
    bool isPaused() const;
    // 设置屏幕日志回调：LOG_SCREEN_* 消息除写入 Logger 外同时转发日志等级与文本。
    int setScreenLogCallback(std::function<void(LogLevel, const std::string&)> callback);

    // 注册宿主原生函数，脚本内可按全局函数名调用。
    int registerNative(const std::string& name, const ScriptNativeFunction& function);
    // 移除已注册的宿主原生函数。
    int unregisterNative(const std::string& name);

    // 追加 import 语句的搜索目录。
    int addSearchPath(const std::string& directory);

    // 读取并执行脚本文件，import 按声明包名解析。
    int loadFile(const std::string& path);
    // 解析并执行一段源码，source_name 用于错误定位。
    int loadSource(const std::string& source_name, const std::string& source);

    // 调用脚本全局函数或宿主原生函数，结果可选写入 out_result。
    int runFunction(const std::string& name, const std::vector<ScriptValue>& args,
                    ScriptValue* out_result = nullptr);

    bool hasFunction(const std::string& name) const;
    bool hasClass(const std::string& name) const;
    bool hasGlobal(const std::string& name) const;
    // 读取全局变量值。
    int getGlobal(const std::string& name, ScriptValue* out_value) const;
    // 写入全局变量值，变量不存在时创建。
    int setGlobal(const std::string& name, const ScriptValue& value);

    // 最近一次失败的错误描述，格式为 file:line:column: message。
    const std::string& lastError() const;
    // 根脚本声明的包名。
    const std::string& packageName() const;
    void clearError();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace core
}  // namespace cec
