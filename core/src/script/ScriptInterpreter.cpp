#include "script/ScriptInterpreter.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "ScriptAst.h"
#include "ScriptObject.h"
#include "concurrency/Timer.h"
#include "diagnostics/Log.h"
#include "scene/Actor.h"
#include "scene/ColliderComponent.h"
#include "scene/Component.h"
#include "scene/SoundSourceComponent.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace core {

std::string normalizeScriptPackageName(const std::string& name) {
    std::string out;
    const size_t n = name.size();
    auto pushSeparator = [&out]() {
        if (!out.empty() && out.back() != '_') out.push_back('_');
    };
    for (size_t i = 0; i < n; ++i) {
        const unsigned char ch = static_cast<unsigned char>(name[i]);
        if (ch >= 0x80) {
            out.push_back(static_cast<char>(ch));
            continue;
        }
        if (ch >= 'A' && ch <= 'Z') {
            const unsigned char prev = i > 0 ? static_cast<unsigned char>(name[i - 1]) : 0;
            const unsigned char next = i + 1 < n ? static_cast<unsigned char>(name[i + 1]) : 0;
            const bool prev_lower_or_digit = (prev >= 'a' && prev <= 'z') || (prev >= '0' && prev <= '9');
            const bool prev_upper = prev >= 'A' && prev <= 'Z';
            const bool next_lower = next >= 'a' && next <= 'z';
            if (prev_lower_or_digit || (prev_upper && next_lower)) pushSeparator();
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
            continue;
        }
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            out.push_back(static_cast<char>(ch));
            continue;
        }
        pushSeparator();
    }
    while (!out.empty() && out.front() == '_') out.erase(out.begin());
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? std::string("script") : out;
}

class ScriptClosure {
public:
    std::shared_ptr<detail_pdscript::LambdaDecl> decl;
    std::unordered_map<std::string, ScriptValue> captured;
    std::shared_ptr<ScriptObject> this_object;
};

int ScriptCallContext::fail(const std::string& message) {
    error = message;
    return -1;
}

namespace detail_pdscript {

bool readTextFile(const std::filesystem::path& path, std::string* out_text) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (!in.good() && !in.eof()) return false;
    if (out_text) *out_text = buffer.str();
    return true;
}

std::string lowerAscii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

bool formatLogMessage(const std::string& format, const std::vector<ScriptValue>& args, size_t start_index,
                      std::string* out_text, std::string* out_error) {
    out_text->clear();
    size_t argument_index = start_index;
    for (size_t i = 0; i < format.size(); ++i) {
        const char c = format[i];
        if (c == '{' && i + 1 < format.size() && format[i + 1] == '}') {
            if (argument_index >= args.size()) {
                if (out_error) *out_error = "not enough arguments for format placeholders";
                return false;
            }
            out_text->append(args[argument_index].toString());
            ++argument_index;
            ++i;
            continue;
        }
        if (c == '{' && i + 1 < format.size() && format[i + 1] == '{') {
            out_text->push_back('{');
            ++i;
            continue;
        }
        if (c == '}' && i + 1 < format.size() && format[i + 1] == '}') {
            out_text->push_back('}');
            ++i;
            continue;
        }
        out_text->push_back(c);
    }
    return true;
}

}  // namespace detail_pdscript

using namespace detail_pdscript;

struct ScriptInterpreter::Impl {
    struct ClassInfo;
    struct FunctionInfo {
        const FunctionDecl* decl = nullptr;
        const ClassInfo* owner = nullptr;
    };
    struct ClassInfo {
        const ClassDecl* decl = nullptr;
        std::map<std::string, const FunctionDecl*> methods;
        std::string package;
        std::string source_name;
    };
    struct LoadedModule {
        std::shared_ptr<Module> ast;
        std::string key;
        std::string source_name;
        std::string package_name;
        std::filesystem::path directory;
        bool loading = false;
        bool executed = false;
    };
    struct PackageSymbols {
        std::map<std::string, FunctionInfo> functions;
        std::map<std::string, ClassInfo> classes;
        std::set<std::string> globals;
    };
    struct ExecContext {
        Impl* impl = nullptr;
        std::shared_ptr<ScriptObject> this_object;
        const ClassInfo* this_class = nullptr;
        std::string function_name;
        bool inside_function = false;
        bool returns_value = true;
        bool is_top_level = false;
        std::unordered_map<std::string, ScriptValue> locals;
        std::unordered_map<std::string, ScriptValue> captured;
    };

    explicit Impl(ScriptInterpreter* interpreter) : owner(interpreter) {}

    ScriptInterpreter* owner = nullptr;
    std::map<std::string, FunctionInfo> functions;
    std::map<std::string, ClassInfo> classes;
    std::map<std::string, PackageSymbols> packages;
    std::map<std::string, ScriptValue> globals;
    std::set<std::string> declared_globals;
    std::map<std::string, ScriptNativeFunction> natives;
    std::map<std::string, std::map<std::string, ScriptNativeFunction>> native_methods;
    std::map<std::string, std::unique_ptr<LoadedModule>> modules;
    std::map<std::string, std::map<std::string, std::string>> package_index;
    std::set<std::string> loading_packages;
    std::set<std::string> loaded_packages;
    std::vector<std::string> search_paths;
    std::string root_package;
    std::string last_error;
    bool paused = false;
    int call_depth = 0;
    std::function<void(LogLevel, const std::string&)> screen_log_callback;
    std::unordered_set<TimerId> timers;

    static constexpr int kMaxCallDepth = 256;

    void cancelScriptTimers() {
        if (timers.empty()) return;
        for (TimerId id : timers) Timer::instance().cancel(id);
        timers.clear();
    }

    void resetScriptState() {
        cancelScriptTimers();
        functions.clear();
        classes.clear();
        packages.clear();
        globals.clear();
        declared_globals.clear();
        modules.clear();
        package_index.clear();
        loading_packages.clear();
        loaded_packages.clear();
        search_paths.clear();
        root_package.clear();
        last_error.clear();
        paused = false;
        call_depth = 0;
    }

    void reset() {
        resetScriptState();
        natives.clear();
        native_methods.clear();
        screen_log_callback = nullptr;
    }

    int fail(const std::string& message) {
        last_error = message;
        return -1;
    }

    template <typename Fn>
    int guard(Fn&& fn) {
        last_error.clear();
        try {
            return fn();
        } catch (const ScriptError& error) {
            last_error = error.format();
            LOG_FILE_ERROR("script error: {}", last_error);
            return -1;
        } catch (const std::exception& error) {
            last_error = error.what();
            LOG_FILE_ERROR("script error: {}", last_error);
            return -1;
        } catch (...) {
            last_error = "unknown script error";
            LOG_FILE_ERROR("script error: {}", last_error);
            return -1;
        }
    }

    void registerBuiltins() {
        registerLogBuiltin("logScreenDebug", LogLevel::Debug, false);
        registerLogBuiltin("logScreenInfo", LogLevel::Info, false);
        registerLogBuiltin("logScreenWarn", LogLevel::Warn, false);
        registerLogBuiltin("logScreenError", LogLevel::Error, false);
        registerLogBuiltin("logFileDebug", LogLevel::Debug, true);
        registerLogBuiltin("logFileInfo", LogLevel::Info, true);
        registerLogBuiltin("logFileWarn", LogLevel::Warn, true);
        registerLogBuiltin("logFileError", LogLevel::Error, true);
        registerTimerBuiltins();
        registerActorNativeBuiltins();
    }

    void registerActorNativeBuiltins() {
        auto componentFromArgument = [](const ScriptValue& value) -> std::shared_ptr<Component> {
            if (!value.isNative() || !value.nativeOwner()) return nullptr;
            return std::static_pointer_cast<Component>(value.nativeOwner());
        };
        native_methods["Actor"]["addComponent"] = [componentFromArgument](ScriptCallContext& context) -> int {
            Actor* actor = static_cast<Actor*>(context.self_native);
            if (!actor) return context.fail("Actor.addComponent requires a bound actor instance");
            if (context.arguments.size() != 1) return context.fail("Actor.addComponent expects 1 component argument");
            std::shared_ptr<Component> component = componentFromArgument(context.arguments[0]);
            if (!component) return context.fail("Actor.addComponent expects a native component value");
            Component* added = actor->addComponent(component);
            if (!added) return context.fail("Actor.addComponent failed (component already owned)");
            context.result = ScriptValue::makeNative(added, context.arguments[0].nativeTypeName(), component);
            return 0;
        };
        native_methods["Actor"]["addChildComponent"] = [componentFromArgument](ScriptCallContext& context) -> int {
            Actor* actor = static_cast<Actor*>(context.self_native);
            if (!actor) return context.fail("Actor.addChildComponent requires a bound actor instance");
            if (context.arguments.size() != 2) {
                return context.fail("Actor.addChildComponent expects (parent, child) component arguments");
            }
            if (!context.arguments[0].isNative() || !context.arguments[0].nativePointer()) {
                return context.fail("Actor.addChildComponent parent must be a native component value");
            }
            Component* parent = static_cast<Component*>(context.arguments[0].nativePointer());
            std::shared_ptr<Component> child = componentFromArgument(context.arguments[1]);
            if (!child) return context.fail("Actor.addChildComponent child must be a native component value");
            Component* added = actor->addChildComponent(parent, child);
            if (!added) return context.fail("Actor.addChildComponent failed");
            context.result = ScriptValue::makeNative(added, context.arguments[1].nativeTypeName(), child);
            return 0;
        };
        native_methods["SoundSourceComponent"]["playOnce"] = [](ScriptCallContext& context) -> int {
            auto* sound = static_cast<SoundSourceComponent*>(context.self_native);
            if (!sound) return context.fail("SoundSourceComponent.playOnce requires a bound component instance");
            context.result = ScriptValue(sound->playOnce());
            return 0;
        };
        native_methods["SoundSourceComponent"]["playLoop"] = [](ScriptCallContext& context) -> int {
            auto* sound = static_cast<SoundSourceComponent*>(context.self_native);
            if (!sound) return context.fail("SoundSourceComponent.playLoop requires a bound component instance");
            context.result = ScriptValue(sound->playLoop());
            return 0;
        };
        native_methods["SoundSourceComponent"]["stop"] = [](ScriptCallContext& context) -> int {
            auto* sound = static_cast<SoundSourceComponent*>(context.self_native);
            if (!sound) return context.fail("SoundSourceComponent.stop requires a bound component instance");
            sound->stop();
            return 0;
        };
        native_methods["SoundSourceComponent"]["isPlaying"] = [](ScriptCallContext& context) -> int {
            auto* sound = static_cast<SoundSourceComponent*>(context.self_native);
            if (!sound) return context.fail("SoundSourceComponent.isPlaying requires a bound component instance");
            context.result = ScriptValue(sound->isPlaying());
            return 0;
        };
    }

    bool isLifecycleMethod(const std::string& name) const {
        return name == "init" || name == "destroy" || name == "onGameStart";
    }

    const ScriptNativeFunction* findNativeMethod(const std::string& type_name, const std::string& method_name) const {
        auto type_it = native_methods.find(type_name);
        if (type_it != native_methods.end()) {
            auto method_it = type_it->second.find(method_name);
            if (method_it != type_it->second.end()) return &method_it->second;
        }
        // 未单独注册的衍生 Actor 类型回退到 Actor 基础原生方法。
        if (type_name != "Actor") {
            auto base_it = native_methods.find("Actor");
            if (base_it != native_methods.end()) {
                auto method_it = base_it->second.find(method_name);
                if (method_it != base_it->second.end()) return &method_it->second;
            }
        }
        return nullptr;
    }

    int registerNativeMethodInternal(const std::string& type_name, const std::string& method_name,
                                     const ScriptNativeFunction& function) {
        if (type_name.empty() || method_name.empty()) return fail("native method type/name cannot be empty");
        if (!function) return fail("native method '" + method_name + "' is not callable");
        native_methods[type_name][method_name] = function;
        return 0;
    }

    bool resolveTimerCallback(const ScriptValue& value, std::string* out_name,
                              std::shared_ptr<ScriptClosure>* out_closure, const char* api_name,
                              std::string* out_error) const {
        if (value.isString()) {
            const std::string callback_name = value.asString();
            if (!functions.count(callback_name) && !natives.count(callback_name)) {
                *out_error = std::string(api_name) + " callback function not found: " + callback_name;
                return false;
            }
            *out_name = callback_name;
            return true;
        }
        if (value.isFunction() && value.asFunction()) {
            *out_closure = value.asFunction();
            return true;
        }
        *out_error = std::string(api_name) + " callback must be a function name or lambda";
        return false;
    }

    TimerId addScriptTimer(bool repeat, double seconds, const std::string& callback_name,
                           const std::shared_ptr<ScriptClosure>& closure) {
        auto id_box = std::make_shared<TimerId>(0);
        std::function<void()> callback = [this, id_box, callback_name, closure, repeat]() {
            if (!repeat && *id_box != 0) timers.erase(*id_box);
            if (closure) {
                (void)guard([&]() {
                    callScriptClosure(closure, {}, SourceLoc());
                    return 0;
                });
                return;
            }
            if (owner->runFunction(callback_name, {}, nullptr) != 0) {
                LOG_FILE_ERROR("timer callback '{}' failed: {}", callback_name, last_error);
            }
        };
        const TimerId id = repeat ? Timer::instance().repeat(seconds, std::move(callback))
                                  : Timer::instance().delay(seconds, std::move(callback));
        if (id == 0) return 0;
        *id_box = id;
        timers.insert(id);
        return id;
    }

    void registerTimerBuiltins() {
        natives["setTimer"] = [this](ScriptCallContext& context) -> int {
            if (context.arguments.size() != 2 ||
                (!context.arguments[0].isString() && !context.arguments[0].isFunction()) ||
                !context.arguments[1].isNumber()) {
                return context.fail("setTimer expects (callback_name_or_lambda, interval_seconds)");
            }
            const double interval = context.arguments[1].asDouble();
            if (!std::isfinite(interval) || interval <= 0.0) {
                return context.fail("setTimer interval must be > 0");
            }
            std::string callback_name;
            std::shared_ptr<ScriptClosure> closure;
            std::string error;
            if (!resolveTimerCallback(context.arguments[0], &callback_name, &closure, "setTimer", &error)) {
                return context.fail(error);
            }
            const TimerId id = addScriptTimer(true, interval, callback_name, closure);
            if (id == 0) return context.fail("setTimer failed to schedule timer");
            context.result = ScriptValue(static_cast<long long>(id));
            return 0;
        };
        natives["setTimeout"] = [this](ScriptCallContext& context) -> int {
            if (context.arguments.size() != 2 ||
                (!context.arguments[0].isString() && !context.arguments[0].isFunction()) ||
                !context.arguments[1].isNumber()) {
                return context.fail("setTimeout expects (callback_name_or_lambda, delay_seconds)");
            }
            const double delay = context.arguments[1].asDouble();
            if (!std::isfinite(delay) || delay < 0.0) {
                return context.fail("setTimeout delay must be >= 0");
            }
            std::string callback_name;
            std::shared_ptr<ScriptClosure> closure;
            std::string error;
            if (!resolveTimerCallback(context.arguments[0], &callback_name, &closure, "setTimeout", &error)) {
                return context.fail(error);
            }
            const TimerId id = addScriptTimer(false, delay, callback_name, closure);
            if (id == 0) return context.fail("setTimeout failed to schedule timer");
            context.result = ScriptValue(static_cast<long long>(id));
            return 0;
        };
        natives["postAsync"] = [this](ScriptCallContext& context) -> int {
            if (context.arguments.size() != 1 ||
                (!context.arguments[0].isString() && !context.arguments[0].isFunction())) {
                return context.fail("postAsync expects (callback_name_or_lambda)");
            }
            std::string callback_name;
            std::shared_ptr<ScriptClosure> closure;
            std::string error;
            if (!resolveTimerCallback(context.arguments[0], &callback_name, &closure, "postAsync", &error)) {
                return context.fail(error);
            }
            const TimerId id = addScriptTimer(false, 0.0, callback_name, closure);
            if (id == 0) return context.fail("postAsync failed to schedule task");
            context.result = ScriptValue(static_cast<long long>(id));
            return 0;
        };
        natives["cancelTimer"] = [this](ScriptCallContext& context) -> int {
            if (context.arguments.size() != 1 || !context.arguments[0].isNumber()) {
                return context.fail("cancelTimer expects (timer_id)");
            }
            const long long raw = context.arguments[0].asInt();
            const TimerId id = raw > 0 ? static_cast<TimerId>(raw) : 0;
            if (id == 0 || !timers.erase(id)) {
                context.result = ScriptValue(false);
                return 0;
            }
            Timer::instance().cancel(id);
            context.result = ScriptValue(true);
            return 0;
        };
    }

    void registerLogBuiltin(const char* name, LogLevel level, bool write_file) {
        ScriptNativeFunction function = [this, level, write_file](ScriptCallContext& context) -> int {
            if (context.arguments.empty() || !context.arguments[0].isString()) {
                return context.fail("log function requires a format string as the first argument");
            }
            std::string message;
            std::string error;
            if (!formatLogMessage(context.arguments[0].asString(), context.arguments, 1, &message, &error)) {
                return context.fail(error);
            }
            if (write_file) {
                Logger::instance().log(level, "pdscript", message);
            } else {
                Logger::instance().logScreenOnly(level, "pdscript", message);
                if (screen_log_callback) screen_log_callback(level, message);
            }
            context.result = ScriptValue();
            return 0;
        };
        natives[name] = function;
    }

    int registerNative(const std::string& name, const ScriptNativeFunction& function) {
        last_error.clear();
        if (name.empty()) return fail("native function name cannot be empty");
        if (!function) return fail("native function '" + name + "' is not callable");
        if (functions.count(name) || classes.count(name) || declared_globals.count(name)) {
            return fail("symbol '" + name + "' is already defined");
        }
        natives[name] = function;
        return 0;
    }

    int unregisterNative(const std::string& name) {
        last_error.clear();
        auto found = natives.find(name);
        if (found == natives.end()) return fail("native function '" + name + "' is not registered");
        natives.erase(found);
        return 0;
    }

    int addSearchPath(const std::string& directory) {
        last_error.clear();
        if (directory.empty()) return fail("search path cannot be empty");
        search_paths.push_back(directory);
        return 0;
    }

    int loadFile(const std::string& path) {
        return guard([this, &path]() { return loadFileInternal(path); });
    }

    int loadSource(const std::string& source_name, const std::string& source) {
        return guard([this, &source_name, &source]() { return loadSourceInternal(source_name, source); });
    }

    int runFunction(const std::string& name, const std::vector<ScriptValue>& args, ScriptValue* out_result) {
        return guard([this, &name, &args, out_result]() { return runFunctionInternal(name, args, out_result); });
    }

    int loadFileInternal(const std::string& path) {
        const std::filesystem::path given = std::filesystem::u8path(path);
        std::string text;
        if (!readTextFile(given, &text)) return fail("cannot open script file: " + path);
        std::error_code ec;
        std::filesystem::path absolute = std::filesystem::absolute(given, ec);
        if (ec) absolute = given;
        absolute = absolute.lexically_normal();
        const std::string key = absolute.u8string();
        auto found = modules.find(key);
        if (found != modules.end()) {
            root_package = found->second->package_name;
            return 0;
        }
        return loadModule(key, path, text, absolute.parent_path(), std::string(), true);
    }

    int loadSourceInternal(const std::string& source_name, const std::string& source) {
        const std::string key = "memory:" + source_name;
        auto found = modules.find(key);
        if (found != modules.end()) {
            root_package = found->second->package_name;
            return 0;
        }
        std::filesystem::path directory;
        const std::filesystem::path name_path = std::filesystem::u8path(source_name);
        if (!name_path.parent_path().empty()) {
            std::error_code ec;
            std::filesystem::path absolute = std::filesystem::absolute(name_path, ec);
            directory = (ec ? name_path : absolute).parent_path();
        } else {
            std::error_code ec;
            directory = std::filesystem::current_path(ec);
            if (ec) directory.clear();
        }
        return loadModule(key, source_name, source, directory, std::string(), true);
    }

    int runFunctionInternal(const std::string& name, const std::vector<ScriptValue>& args, ScriptValue* out_result) {
        if (paused) {
            if (out_result) *out_result = ScriptValue();
            return 0;
        }
        auto function_it = functions.find(name);
        if (function_it != functions.end()) {
            ScriptValue result = callScriptFunction(function_it->second, nullptr, nullptr, args, SourceLoc());
            if (out_result) *out_result = result;
            return 0;
        }
        auto native_it = natives.find(name);
        if (native_it != natives.end()) {
            ScriptValue result = callNativeFunction(name, native_it->second, args, SourceLoc());
            if (out_result) *out_result = result;
            return 0;
        }
        return fail("undefined function '" + name + "'");
    }

    std::string fallbackPackageName(const std::string& source_name) const {
        std::string stem = std::filesystem::u8path(source_name).stem().u8string();
        if (stem.empty()) stem = "script";
        return stem;
    }

    std::string canonicalKey(const std::filesystem::path& path) const {
        std::error_code ec;
        std::filesystem::path canonical = std::filesystem::canonical(path, ec);
        if (ec) {
            canonical = std::filesystem::absolute(path, ec);
            if (ec) canonical = path;
            canonical = canonical.lexically_normal();
        }
        return canonical.u8string();
    }

    int loadModule(const std::string& key, const std::string& source_name, const std::string& source,
                   const std::filesystem::path& directory, const std::string& expected_package, bool is_root) {
        std::shared_ptr<Module> ast = parseScriptModule(source_name, source);
        std::string package = ast->package_name;
        if (!expected_package.empty() && !package.empty() && package != expected_package) {
            SourceLoc loc = ast->package_loc;
            if (loc.source.empty()) loc.source = source_name;
            throw ScriptError(loc, "package '" + package + "' does not match import '" + expected_package + "'");
        }
        if (package.empty()) package = expected_package.empty() ? fallbackPackageName(source_name) : expected_package;
        if (loading_packages.count(package)) {
            SourceLoc loc{source_name, 1, 1};
            if (!ast->package_loc.source.empty()) loc = ast->package_loc;
            if (!is_root) return 0;
            throw ScriptError(loc, "package '" + package + "' is already loaded");
        }
        if (loaded_packages.count(package)) {
            SourceLoc loc{source_name, 1, 1};
            if (!ast->package_loc.source.empty()) loc = ast->package_loc;
            if (!is_root) return 0;
            // 项目类扫描可依次加载多个声明同一 package 的类文件，将其符号合并到同一包。
        }

        std::unique_ptr<LoadedModule> module = std::make_unique<LoadedModule>();
        module->ast = ast;
        module->key = key;
        module->source_name = source_name;
        module->package_name = package;
        module->directory = directory;
        module->loading = true;
        module->executed = false;
        LoadedModule* module_ptr = module.get();
        modules[key] = std::move(module);
        loading_packages.insert(package);
        std::vector<std::string> registered_functions;
        std::vector<std::string> registered_classes;
        std::vector<std::string> registered_globals;

        try {
            for (const ImportDecl& import : ast->imports) {
                importModule(import.name, directory, import.loc);
            }
            for (const std::unique_ptr<ModuleItem>& item : ast->items) {
                if (item->kind == ModuleItem::Kind::Function) {
                    registerFunction(item->function.get(), package);
                    registered_functions.push_back(item->function->name);
                } else if (item->kind == ModuleItem::Kind::Class) {
                    registerClass(item->klass.get(), package, source_name);
                    registered_classes.push_back(item->klass->name);
                } else if (item->kind == ModuleItem::Kind::Global) {
                    declareGlobal(item->global.get(), package);
                    registered_globals.push_back(item->global->name);
                }
            }
            validateClassHierarchy(package);
            ExecContext context;
            context.impl = this;
            context.is_top_level = true;
            for (const std::unique_ptr<ModuleItem>& item : ast->items) {
                if (item->kind == ModuleItem::Kind::Global) {
                    if (item->global->initializer) {
                        globals[item->global->name] = evalExpr(*item->global->initializer, context);
                    }
                } else if (item->kind == ModuleItem::Kind::Statement) {
                    ScriptValue return_value;
                    if (execStatement(*item->statement, context, &return_value)) {
                        throw ScriptError(item->statement->loc, "return is not allowed at top level");
                    }
                }
            }
        } catch (...) {
            loading_packages.erase(package);
            modules.erase(key);
            for (const std::string& name : registered_functions) functions.erase(name);
            for (const std::string& name : registered_classes) classes.erase(name);
            for (const std::string& name : registered_globals) {
                declared_globals.erase(name);
                globals.erase(name);
            }
            auto package_it = packages.find(package);
            if (package_it != packages.end()) {
                for (const std::string& name : registered_functions) package_it->second.functions.erase(name);
                for (const std::string& name : registered_classes) package_it->second.classes.erase(name);
                for (const std::string& name : registered_globals) package_it->second.globals.erase(name);
            }
            throw;
        }

        module_ptr->loading = false;
        module_ptr->executed = true;
        loading_packages.erase(package);
        loaded_packages.insert(package);
        if (is_root) root_package = package;
        return 0;
    }

    void importModule(const std::string& name, const std::filesystem::path& from_dir, const SourceLoc& loc) {
        if (loaded_packages.count(name) || loading_packages.count(name)) return;
        std::filesystem::path resolved;
        std::string error;
        if (!resolveImport(name, from_dir, &resolved, &error)) throw ScriptError(loc, error);
        const std::string key = canonicalKey(resolved);
        auto found = modules.find(key);
        if (found != modules.end()) {
            const LoadedModule* existing = found->second.get();
            if (existing->package_name != name) {
                throw ScriptError(loc, "script '" + resolved.u8string() + "' is already loaded as package '" +
                                           existing->package_name + "'");
            }
            if (existing->executed) loaded_packages.insert(name);
            return;
        }
        std::string text;
        if (!readTextFile(resolved, &text)) {
            throw ScriptError(loc, "cannot read imported script '" + resolved.u8string() + "'");
        }
        loadModule(key, resolved.u8string(), text, resolved.parent_path(), name, false);
    }

    const std::map<std::string, std::string>& packageIndexFor(const std::filesystem::path& directory) {
        const std::string key = directory.lexically_normal().u8string();
        auto found = package_index.find(key);
        if (found != package_index.end()) return found->second;

        std::map<std::string, std::string> index;
        std::vector<std::filesystem::path> files;
        std::error_code ec;
        std::filesystem::directory_iterator it(directory,
                                               std::filesystem::directory_options::skip_permission_denied, ec);
        std::filesystem::directory_iterator end;
        while (!ec && it != end) {
            std::error_code type_ec;
            if (it->is_regular_file(type_ec)) {
                const std::filesystem::path candidate = it->path();
                if (lowerAscii(candidate.extension().u8string()) == ".pdscript") files.push_back(candidate);
            }
            it.increment(ec);
        }
        std::sort(files.begin(), files.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
            return a.filename().u8string() < b.filename().u8string();
        });
        for (const std::filesystem::path& file : files) {
            std::string text;
            if (!readTextFile(file, &text)) continue;
            std::string package;
            if (!scanScriptPackageName(text, &package) || package.empty()) continue;
            if (!index.count(package)) index[package] = file.u8string();
        }
        auto inserted = package_index.emplace(key, std::move(index));
        return inserted.first->second;
    }

    bool resolveImport(const std::string& name, const std::filesystem::path& from_dir,
                       std::filesystem::path* out_path, std::string* out_error) {
        std::vector<std::filesystem::path> directories;
        auto addDirectory = [&directories](const std::filesystem::path& directory) {
            if (directory.empty()) return;
            const std::string key = directory.lexically_normal().u8string();
            for (const std::filesystem::path& existing : directories) {
                if (existing.lexically_normal().u8string() == key) return;
            }
            directories.push_back(directory);
        };
        addDirectory(from_dir);
        for (const std::string& path : search_paths) addDirectory(std::filesystem::u8path(path));
        std::error_code cwd_ec;
        addDirectory(std::filesystem::current_path(cwd_ec));

        for (const std::filesystem::path& directory : directories) {
            std::error_code dir_ec;
            if (!std::filesystem::is_directory(directory, dir_ec)) continue;
            const std::map<std::string, std::string>& index = packageIndexFor(directory);
            auto found = index.find(name);
            if (found != index.end()) {
                const std::filesystem::path candidate = std::filesystem::u8path(found->second);
                std::error_code file_ec;
                if (std::filesystem::is_regular_file(candidate, file_ec)) {
                    *out_path = candidate;
                    return true;
                }
            }
            const std::filesystem::path direct = directory / std::filesystem::u8path(name + ".pdscript");
            std::error_code direct_ec;
            if (std::filesystem::is_regular_file(direct, direct_ec)) {
                std::string text;
                if (readTextFile(direct, &text)) {
                    std::string declared;
                    const bool has_package = scanScriptPackageName(text, &declared);
                    if (!has_package || declared.empty() || declared == name) {
                        *out_path = direct;
                        return true;
                    }
                }
            }
        }
        if (out_error) *out_error = "cannot resolve import '" + name + "'";
        return false;
    }

    void ensureSymbolAvailable(const std::string& name, const SourceLoc& loc) const {
        if (functions.count(name) || classes.count(name) || declared_globals.count(name) || natives.count(name)) {
            throw ScriptError(loc, "symbol '" + name + "' is already defined");
        }
    }

    void registerFunction(const FunctionDecl* decl, const std::string& package) {
        ensureSymbolAvailable(decl->name, decl->loc);
        FunctionInfo info;
        info.decl = decl;
        info.owner = nullptr;
        functions[decl->name] = info;
        packages[package].functions[decl->name] = info;
    }

    void registerClass(const ClassDecl* decl, const std::string& package, const std::string& source_name) {
        ensureSymbolAvailable(decl->name, decl->loc);
        if (!decl->base_name.empty() && decl->base_name == decl->name) {
            throw ScriptError(decl->loc, "class '" + decl->name + "' cannot inherit from itself");
        }
        ClassInfo info;
        info.decl = decl;
        info.package = package;
        info.source_name = source_name;
        for (const std::unique_ptr<FunctionDecl>& method : decl->methods) {
            if (info.methods.count(method->name)) {
                throw ScriptError(method->loc, "duplicate method '" + method->name + "'");
            }
            info.methods[method->name] = method.get();
        }
        packages[package].classes[decl->name] = info;
        classes[decl->name] = std::move(info);
    }

    // 解析脚本类的脚本基类；基类为 C++ 原生类或不存在时返回空。
    const ClassInfo* resolveScriptBase(const ClassInfo* info) const {
        if (!info || !info->decl || info->decl->base_name.empty()) return nullptr;
        const ClassDecl* decl = info->decl;
        if (!decl->base_qualifier.empty()) {
            auto package_it = packages.find(decl->base_qualifier);
            if (package_it == packages.end() || !package_it->second.classes.count(decl->base_name)) return nullptr;
        }
        auto class_it = classes.find(decl->base_name);
        if (class_it == classes.end()) return nullptr;
        return &class_it->second;
    }

    // 沿继承链查找方法；owner 返回定义该方法的类。
    const FunctionDecl* lookupMethod(const ClassInfo* start, const std::string& name,
                                     const ClassInfo** out_owner) const {
        const ClassInfo* info = start;
        for (int depth = 0; info && depth < 64; ++depth) {
            auto method_it = info->methods.find(name);
            if (method_it != info->methods.end()) {
                if (out_owner) *out_owner = info;
                return method_it->second;
            }
            info = resolveScriptBase(info);
        }
        return nullptr;
    }

    void collectClassFields(const ClassInfo* info, std::vector<const FieldDecl*>* out, int depth = 0) const {
        if (!info || !out || depth > 63) return;
        const ClassInfo* base = resolveScriptBase(info);
        if (base) collectClassFields(base, out, depth + 1);
        if (info->decl) {
            for (const FieldDecl& field : info->decl->fields) out->push_back(&field);
        }
    }

    void validateClassHierarchy(const std::string& package) const {
        auto package_it = packages.find(package);
        if (package_it == packages.end()) return;
        for (const auto& entry : package_it->second.classes) {
            const ClassInfo* info = &entry.second;
            const ClassInfo* current = info;
            for (int depth = 0; current && depth < 64; ++depth) {
                const ClassInfo* base = resolveScriptBase(current);
                if (base == info) {
                    throw ScriptError(info->decl ? info->decl->loc : SourceLoc(),
                                      "circular class inheritance involving '" + info->decl->name + "'");
                }
                current = base;
            }
        }
    }

    void declareGlobal(const GlobalDecl* decl, const std::string& package) {
        ensureSymbolAvailable(decl->name, decl->loc);
        declared_globals.insert(decl->name);
        globals[decl->name] = ScriptValue();
        packages[package].globals.insert(decl->name);
    }

    ScriptValue evalExpr(const Expr& expr, ExecContext& context) {
        switch (expr.kind) {
            case ExprKind::Literal:
                return expr.literal;
            case ExprKind::Identifier:
                return evalIdentifier(expr, context);
            case ExprKind::Qualified:
                return evalQualified(expr, context);
            case ExprKind::Unary:
                return evalUnary(expr, context);
            case ExprKind::Binary:
                return evalBinary(expr, context);
            case ExprKind::Call:
                return evalCall(expr, context);
            case ExprKind::Member:
                return evalMember(expr, context);
            case ExprKind::New:
                return evalNew(expr, context);
            case ExprKind::Lambda:
                return evalLambda(expr, context);
            case ExprKind::ArrayLiteral: {
                std::vector<ScriptValue> items;
                items.reserve(expr.arguments.size());
                for (const ExprPtr& item : expr.arguments) {
                    items.push_back(evalExpr(*item, context));
                }
                return ScriptValue::makeArray(std::move(items));
            }
        }
        throw ScriptError(expr.loc, "invalid expression");
    }

    ScriptValue evalLambda(const Expr& expr, ExecContext& context) {
        if (!expr.lambda) throw ScriptError(expr.loc, "invalid lambda expression");
        std::shared_ptr<ScriptClosure> closure = std::make_shared<ScriptClosure>();
        closure->decl = expr.lambda;
        closure->captured = context.captured;
        for (const auto& entry : context.locals) closure->captured[entry.first] = entry.second;
        closure->this_object = context.this_object;
        return ScriptValue::makeFunction(std::move(closure));
    }

    ScriptValue evalIdentifier(const Expr& expr, ExecContext& context) {
        if (expr.name == "this") {
            if (!context.this_object) {
                throw ScriptError(expr.loc, "'this' can only be used inside a class method");
            }
            return ScriptValue::makeObject(context.this_object);
        }
        if (expr.name == "super") {
            throw ScriptError(expr.loc, "'super' can only be used to call a base class method (super.method())");
        }
        auto local = context.locals.find(expr.name);
        if (local != context.locals.end()) return local->second;
        auto captured = context.captured.find(expr.name);
        if (captured != context.captured.end()) return captured->second;
        if (context.this_object) {
            auto field = context.this_object->fields.find(expr.name);
            if (field != context.this_object->fields.end()) return field->second;
        }
        auto global = globals.find(expr.name);
        if (global != globals.end()) return global->second;
        throw ScriptError(expr.loc, "undefined identifier '" + expr.name + "'");
    }

    ScriptValue evalQualified(const Expr& expr, ExecContext& context) {
        (void)context;
        if (expr.system_qualified) {
            throw ScriptError(expr.loc, "system name '::" + expr.name + "' must be called as a function");
        }
        auto package_it = packages.find(expr.qualifier);
        if (package_it == packages.end()) {
            throw ScriptError(expr.loc, "unknown package '" + expr.qualifier + "'");
        }
        if (package_it->second.globals.count(expr.name)) {
            auto global = globals.find(expr.name);
            if (global != globals.end()) return global->second;
        }
        throw ScriptError(expr.loc, "package '" + expr.qualifier + "' has no variable '" + expr.name + "'");
    }

    ScriptValue evalUnary(const Expr& expr, ExecContext& context) {
        ScriptValue operand = evalExpr(*expr.left, context);
        if (expr.op == "-") {
            if (operand.isInt()) return ScriptValue(-operand.asInt());
            if (operand.isDouble()) return ScriptValue(-operand.asDouble());
            throw ScriptError(expr.loc, "unary '-' requires a numeric operand");
        }
        if (expr.op == "!") return ScriptValue(!operand.asBool());
        throw ScriptError(expr.loc, "unknown unary operator '" + expr.op + "'");
    }

    ScriptValue evalBinary(const Expr& expr, ExecContext& context) {
        if (expr.op == "&&") {
            const ScriptValue left = evalExpr(*expr.left, context);
            if (!left.asBool()) return ScriptValue(false);
            const ScriptValue right = evalExpr(*expr.right, context);
            return ScriptValue(right.asBool());
        }
        if (expr.op == "||") {
            const ScriptValue left = evalExpr(*expr.left, context);
            if (left.asBool()) return ScriptValue(true);
            const ScriptValue right = evalExpr(*expr.right, context);
            return ScriptValue(right.asBool());
        }
        const ScriptValue left = evalExpr(*expr.left, context);
        const ScriptValue right = evalExpr(*expr.right, context);
        if (expr.op == "==") return ScriptValue(left.equals(right));
        if (expr.op == "!=") return ScriptValue(!left.equals(right));
        if (expr.op == "<" || expr.op == "<=" || expr.op == ">" || expr.op == ">=") {
            return evalComparison(expr, left, right);
        }
        return evalArithmetic(expr, left, right);
    }

    ScriptValue evalComparison(const Expr& expr, const ScriptValue& left, const ScriptValue& right) {
        int order = 0;
        if (left.isNumber() && right.isNumber()) {
            if (left.isInt() && right.isInt()) {
                const long long a = left.asInt();
                const long long b = right.asInt();
                order = a < b ? -1 : (a > b ? 1 : 0);
            } else {
                const double a = left.asDouble();
                const double b = right.asDouble();
                order = a < b ? -1 : (a > b ? 1 : 0);
            }
        } else if (left.isString() && right.isString()) {
            const int compared = left.asString().compare(right.asString());
            order = compared < 0 ? -1 : (compared > 0 ? 1 : 0);
        } else {
            throw ScriptError(expr.loc, "operator '" + expr.op + "' cannot compare these values");
        }
        if (expr.op == "<") return ScriptValue(order < 0);
        if (expr.op == "<=") return ScriptValue(order <= 0);
        if (expr.op == ">") return ScriptValue(order > 0);
        return ScriptValue(order >= 0);
    }

    ScriptValue evalArithmetic(const Expr& expr, const ScriptValue& left, const ScriptValue& right) {
        if (expr.op == "+" && (left.isString() || right.isString())) {
            return ScriptValue(left.toString() + right.toString());
        }
        if (!left.isNumber() || !right.isNumber()) {
            throw ScriptError(expr.loc, "operator '" + expr.op + "' requires numeric operands");
        }
        const bool both_int = left.isInt() && right.isInt();
        if (expr.op == "+" || expr.op == "-" || expr.op == "*") {
            if (both_int) {
                const long long a = left.asInt();
                const long long b = right.asInt();
                if (expr.op == "+") return ScriptValue(a + b);
                if (expr.op == "-") return ScriptValue(a - b);
                return ScriptValue(a * b);
            }
            const double a = left.asDouble();
            const double b = right.asDouble();
            if (expr.op == "+") return ScriptValue(a + b);
            if (expr.op == "-") return ScriptValue(a - b);
            return ScriptValue(a * b);
        }
        if (expr.op == "/") {
            if (both_int) {
                const long long divisor = right.asInt();
                if (divisor == 0) throw ScriptError(expr.loc, "division by zero");
                return ScriptValue(left.asInt() / divisor);
            }
            const double divisor = right.asDouble();
            if (divisor == 0.0) throw ScriptError(expr.loc, "division by zero");
            return ScriptValue(left.asDouble() / divisor);
        }
        if (expr.op == "%") {
            if (both_int) {
                const long long divisor = right.asInt();
                if (divisor == 0) throw ScriptError(expr.loc, "division by zero");
                return ScriptValue(left.asInt() % divisor);
            }
            const double divisor = right.asDouble();
            if (divisor == 0.0) throw ScriptError(expr.loc, "division by zero");
            return ScriptValue(std::fmod(left.asDouble(), divisor));
        }
        throw ScriptError(expr.loc, "unknown binary operator '" + expr.op + "'");
    }

    ScriptValue evalMember(const Expr& expr, ExecContext& context) {
        const ScriptValue target = evalExpr(*expr.left, context);
        if (!target.isObject() || !target.asObject()) {
            throw ScriptError(expr.loc, "cannot access member '" + expr.name + "' on a non-object value");
        }
        const std::shared_ptr<ScriptObject> object = target.asObject();
        auto field = object->fields.find(expr.name);
        if (field == object->fields.end()) {
            throw ScriptError(expr.loc, "class '" + object->type_name + "' has no field '" + expr.name + "'");
        }
        return field->second;
    }

    std::vector<ScriptValue> evalArguments(const std::vector<ExprPtr>& argument_exprs, ExecContext& context) {
        std::vector<ScriptValue> args;
        args.reserve(argument_exprs.size());
        for (const ExprPtr& argument : argument_exprs) {
            args.push_back(evalExpr(*argument, context));
        }
        return args;
    }

    ScriptValue defaultFieldValue(const std::string& type_name, const std::string& field_name) const {
        if (type_name.empty()) return ScriptValue();
        if (type_name == "StaticMeshComponent") {
            auto component = std::make_shared<StaticMeshComponent>(PrimitiveKind::Cube);
            component->setName(field_name);
            return ScriptValue::makeNative(component.get(), type_name, component);
        }
        if (type_name == "ColliderComponent") {
            auto component = std::make_shared<ColliderComponent>();
            component->setName(field_name);
            return ScriptValue::makeNative(component.get(), type_name, component);
        }
        if (type_name == "SoundSourceComponent") {
            auto component = std::make_shared<SoundSourceComponent>();
            component->setName(field_name);
            return ScriptValue::makeNative(component.get(), type_name, component);
        }
        if (type_name == "int" || type_name == "long") return ScriptValue(static_cast<long long>(0));
        if (type_name == "float" || type_name == "double") return ScriptValue(0.0);
        if (type_name == "bool") return ScriptValue(false);
        if (type_name == "string" || type_name == "String") return ScriptValue(std::string());
        return ScriptValue();
    }

    std::shared_ptr<ScriptObject> instantiateClassObject(const ClassInfo& class_info) {
        std::shared_ptr<ScriptObject> object = std::make_shared<ScriptObject>();
        object->type_name = class_info.decl ? class_info.decl->name : std::string();
        std::vector<const FieldDecl*> fields;
        collectClassFields(&class_info, &fields);
        for (const FieldDecl* field : fields) {
            if (!field) continue;
            object->fields[field->name] =
                field->declared_type.empty() ? ScriptValue() : defaultFieldValue(field->declared_type, field->name);
        }
        ExecContext init_context;
        init_context.impl = this;
        init_context.this_object = object;
        init_context.this_class = &class_info;
        for (const FieldDecl* field : fields) {
            if (field && field->initializer) {
                object->fields[field->name] = evalExpr(*field->initializer, init_context);
            }
        }
        return object;
    }

    ScriptValue callNativeMethod(const std::string& type_name, const std::string& method_name,
                                 const ScriptNativeFunction& function, const std::shared_ptr<ScriptObject>& self,
                                 std::vector<ScriptValue> args, const SourceLoc& call_loc) {
        if (paused) return ScriptValue();
        if (!function) throw ScriptError(call_loc, "native method '" + method_name + "' is not callable");
        ScriptCallContext context;
        context.interpreter = owner;
        context.function_name = method_name;
        context.arguments = std::move(args);
        context.self_object = self;
        if (self) {
            context.self_native = self->native_handle;
            context.self_native_type = self->native_type;
        }
        const int result_code = function(context);
        if (result_code != 0) {
            const std::string message =
                context.error.empty() ? ("native method '" + method_name + "' failed") : context.error;
            throw ScriptError(call_loc, message);
        }
        return context.result;
    }

    ScriptValue callNativeValueMethod(const std::string& type_name, const std::string& method_name,
                                      const ScriptNativeFunction& function, const ScriptValue& self,
                                      std::vector<ScriptValue> args, const SourceLoc& call_loc) {
        if (paused) return ScriptValue();
        if (!function) throw ScriptError(call_loc, "native method '" + method_name + "' is not callable");
        ScriptCallContext context;
        context.interpreter = owner;
        context.function_name = method_name;
        context.arguments = std::move(args);
        context.self_native = self.nativePointer();
        context.self_native_type = self.nativeTypeName();
        const int result_code = function(context);
        if (result_code != 0) {
            const std::string message =
                context.error.empty() ? ("native method '" + method_name + "' failed") : context.error;
            throw ScriptError(call_loc, message);
        }
        return context.result;
    }

    std::string nativeRootBaseName(const ClassInfo* info) const {
        const ClassInfo* current = info;
        for (int depth = 0; current && depth < 64; ++depth) {
            const ClassInfo* base = resolveScriptBase(current);
            if (base) {
                current = base;
                continue;
            }
            if (current->decl && !current->decl->base_name.empty()) return current->decl->base_name;
            break;
        }
        return "Actor";
    }

    ScriptValue evalParentCall(const std::string& method_name, const std::shared_ptr<ScriptObject>& this_obj,
                               const ClassInfo* current_class, std::vector<ScriptValue> args,
                               const SourceLoc& call_loc) {
        if (paused) return ScriptValue();
        if (!this_obj || !current_class) {
            throw ScriptError(call_loc, "'$::' can only be used inside a class method");
        }
        // 1) 父脚本类方法（含继承链上的覆写）。
        const ClassInfo* base = resolveScriptBase(current_class);
        if (base) {
            const ClassInfo* owner = nullptr;
            const FunctionDecl* decl = lookupMethod(base, method_name, &owner);
            if (decl) {
                FunctionInfo info;
                info.decl = decl;
                info.owner = owner;
                return callScriptFunction(info, this_obj, owner, args, call_loc);
            }
            if (isLifecycleMethod(method_name)) return ScriptValue();
            const std::string native_base = nativeRootBaseName(current_class);
            if (const ScriptNativeFunction* fn = findNativeMethod(native_base, method_name)) {
                return callNativeMethod(native_base, method_name, *fn, this_obj, std::move(args), call_loc);
            }
            throw ScriptError(call_loc, "base class has no method '" + method_name + "'");
        }
        // 2) 父 C++ 类原生方法（如 Actor.addComponent / addChildComponent）。
        const std::string base_name =
            (current_class->decl && !current_class->decl->base_name.empty()) ? current_class->decl->base_name
                                                                            : std::string("Actor");
        if (const ScriptNativeFunction* fn = findNativeMethod(base_name, method_name)) {
            return callNativeMethod(base_name, method_name, *fn, this_obj, std::move(args), call_loc);
        }
        if (isLifecycleMethod(method_name)) return ScriptValue();
        throw ScriptError(call_loc, "base class '" + base_name + "' has no method '" + method_name + "'");
    }

    ScriptValue evalCall(const Expr& expr, ExecContext& context) {
        const Expr& callee = *expr.left;
        if (callee.kind == ExprKind::Qualified) {
            if (callee.system_qualified) {
                auto native_it = natives.find(callee.name);
                if (native_it == natives.end()) {
                    throw ScriptError(expr.loc, "undefined system function '::" + callee.name + "'");
                }
                std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                return callNativeFunction(callee.name, native_it->second, std::move(args), expr.loc);
            }
            if (callee.qualifier == "$") {
                std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                return evalParentCall(callee.name, context.this_object, context.this_class, std::move(args), expr.loc);
            }
            auto package_it = packages.find(callee.qualifier);
            if (package_it == packages.end()) {
                throw ScriptError(expr.loc, "unknown package '" + callee.qualifier + "'");
            }
            auto function_it = package_it->second.functions.find(callee.name);
            if (function_it == package_it->second.functions.end()) {
                throw ScriptError(expr.loc, "package '" + callee.qualifier + "' has no function '" + callee.name +
                                               "'");
            }
            std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
            return callScriptFunction(function_it->second, nullptr, nullptr, args, expr.loc);
        }
        if (callee.kind == ExprKind::Member) {
            if (callee.left->kind == ExprKind::Identifier && callee.left->name == "super") {
                if (!context.this_object || !context.this_class) {
                    throw ScriptError(expr.loc, "'super' can only be used inside a class method");
                }
                const ClassInfo* base = resolveScriptBase(context.this_class);
                const ClassInfo* owner = nullptr;
                const FunctionDecl* decl = base ? lookupMethod(base, callee.name, &owner) : nullptr;
                if (!decl) {
                    if (isLifecycleMethod(callee.name)) return ScriptValue();
                    throw ScriptError(expr.loc, "base class has no method '" + callee.name + "'");
                }
                std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                FunctionInfo info;
                info.decl = decl;
                info.owner = owner;
                return callScriptFunction(info, context.this_object, owner, args, expr.loc);
            }
            const ScriptValue target = evalExpr(*callee.left, context);
            if (target.isNative()) {
                const std::string native_type =
                    target.nativeTypeName().empty() ? std::string("Actor") : target.nativeTypeName();
                if (const ScriptNativeFunction* native_method = findNativeMethod(native_type, callee.name)) {
                    std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                    return callNativeValueMethod(native_type, callee.name, *native_method, target, std::move(args),
                                                 expr.loc);
                }
                throw ScriptError(expr.loc, "native type '" + native_type + "' has no method '" + callee.name + "'");
            }
            if (!target.isObject() || !target.asObject()) {
                throw ScriptError(expr.loc, "cannot call method '" + callee.name + "' on a non-object value");
            }
            const std::shared_ptr<ScriptObject> object = target.asObject();
            auto class_it = classes.find(object->type_name);
            if (class_it == classes.end()) {
                throw ScriptError(expr.loc, "unknown class '" + object->type_name + "'");
            }
            const ClassInfo* owner = nullptr;
            const FunctionDecl* decl = lookupMethod(&class_it->second, callee.name, &owner);
            if (!decl) {
                auto field_it = object->fields.find(callee.name);
                if (field_it != object->fields.end() && field_it->second.isFunction()) {
                    std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                    return callScriptClosure(field_it->second.asFunction(), args, expr.loc);
                }
                if (isLifecycleMethod(callee.name)) return ScriptValue();
                const std::string native_type = object->native_type.empty() ? "Actor" : object->native_type;
                if (const ScriptNativeFunction* native_method = findNativeMethod(native_type, callee.name)) {
                    std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                    return callNativeMethod(native_type, callee.name, *native_method, object, std::move(args),
                                            expr.loc);
                }
                throw ScriptError(expr.loc, "class '" + object->type_name + "' has no method '" + callee.name + "'");
            }
            std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
            FunctionInfo info;
            info.decl = decl;
            info.owner = owner;
            return callScriptFunction(info, object, owner, args, expr.loc);
        }
        if (callee.kind == ExprKind::Identifier) {
            const std::string& name = callee.name;
            auto local = context.locals.find(name);
            if (local != context.locals.end() && local->second.isFunction()) {
                std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                return callScriptClosure(local->second.asFunction(), args, expr.loc);
            }
            auto captured = context.captured.find(name);
            if (captured != context.captured.end() && captured->second.isFunction()) {
                std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                return callScriptClosure(captured->second.asFunction(), args, expr.loc);
            }
            if (context.this_object) {
                auto field = context.this_object->fields.find(name);
                if (field != context.this_object->fields.end() && field->second.isFunction()) {
                    std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                    return callScriptClosure(field->second.asFunction(), args, expr.loc);
                }
            }
            auto function_it = functions.find(name);
            if (function_it != functions.end()) {
                std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                return callScriptFunction(function_it->second, nullptr, nullptr, args, expr.loc);
            }
            if (context.this_object && context.this_class) {
                const ClassInfo* owner = nullptr;
                const FunctionDecl* decl = lookupMethod(context.this_class, name, &owner);
                if (decl) {
                    std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
                    FunctionInfo info;
                    info.decl = decl;
                    info.owner = owner;
                    return callScriptFunction(info, context.this_object, owner, args, expr.loc);
                }
                if (isLifecycleMethod(name)) return ScriptValue();
            }
            throw ScriptError(expr.loc, "undefined function '" + name + "'");
        }
        const ScriptValue callable = evalExpr(callee, context);
        if (callable.isFunction()) {
            std::vector<ScriptValue> args = evalArguments(expr.arguments, context);
            return callScriptClosure(callable.asFunction(), args, expr.loc);
        }
        throw ScriptError(expr.loc, "expression is not callable");
    }

    ScriptValue evalNew(const Expr& expr, ExecContext& context) {
        if (!expr.arguments.empty()) {
            throw ScriptError(expr.loc, "class '" + expr.name + "' does not accept constructor arguments");
        }
        const ClassInfo* class_info_ptr = nullptr;
        if (!expr.qualifier.empty()) {
            auto package_it = packages.find(expr.qualifier);
            if (package_it == packages.end()) {
                throw ScriptError(expr.loc, "unknown package '" + expr.qualifier + "'");
            }
            auto class_it = package_it->second.classes.find(expr.name);
            if (class_it == package_it->second.classes.end()) {
                throw ScriptError(expr.loc, "package '" + expr.qualifier + "' has no class '" + expr.name + "'");
            }
            class_info_ptr = &class_it->second;
        } else {
            auto class_it = classes.find(expr.name);
            if (class_it == classes.end()) throw ScriptError(expr.loc, "undefined class '" + expr.name + "'");
            class_info_ptr = &class_it->second;
        }
        const ClassInfo& class_info = *class_info_ptr;
        (void)context;
        return ScriptValue::makeObject(instantiateClassObject(class_info));
    }

    bool execStatement(const Stmt& stmt, ExecContext& context, ScriptValue* out_return) {
        switch (stmt.kind) {
            case StmtKind::LocalDecl: {
                if (context.locals.count(stmt.name)) {
                    throw ScriptError(stmt.loc, "local variable '" + stmt.name + "' is already defined");
                }
                ScriptValue value;
                if (stmt.value) value = evalExpr(*stmt.value, context);
                context.locals[stmt.name] = value;
                return false;
            }
            case StmtKind::Return: {
                if (context.is_top_level || !context.inside_function) {
                    throw ScriptError(stmt.loc, "return is only allowed inside functions");
                }
                if (!context.returns_value && stmt.value) {
                    throw ScriptError(stmt.loc, "void function '" + context.function_name +
                                                    "' cannot return a value");
                }
                if (stmt.value) {
                    *out_return = evalExpr(*stmt.value, context);
                } else {
                    *out_return = ScriptValue();
                }
                return true;
            }
            case StmtKind::ExprStmt:
                evalExpr(*stmt.value, context);
                return false;
            case StmtKind::Assign: {
                const ScriptValue value = evalExpr(*stmt.value, context);
                assignTarget(*stmt.target, value, context);
                return false;
            }
        }
        throw ScriptError(stmt.loc, "invalid statement");
    }

    void assignTarget(const Expr& target, const ScriptValue& value, ExecContext& context) {
        if (target.kind == ExprKind::Identifier) {
            if (target.name == "this") throw ScriptError(target.loc, "'this' cannot be assigned");
            auto local = context.locals.find(target.name);
            if (local != context.locals.end()) {
                local->second = value;
                return;
            }
            auto captured = context.captured.find(target.name);
            if (captured != context.captured.end()) {
                captured->second = value;
                return;
            }
            if (context.this_object) {
                auto field = context.this_object->fields.find(target.name);
                if (field != context.this_object->fields.end()) {
                    field->second = value;
                    return;
                }
            }
            if (declared_globals.count(target.name)) {
                globals[target.name] = value;
                return;
            }
            throw ScriptError(target.loc, "assignment to undefined variable '" + target.name + "'");
        }
        if (target.kind == ExprKind::Member) {
            const ScriptValue object_value = evalExpr(*target.left, context);
            if (!object_value.isObject() || !object_value.asObject()) {
                throw ScriptError(target.loc, "cannot assign member '" + target.name + "' on a non-object value");
            }
            const std::shared_ptr<ScriptObject> object = object_value.asObject();
            auto field = object->fields.find(target.name);
            if (field == object->fields.end()) {
                throw ScriptError(target.loc, "class '" + object->type_name + "' has no field '" + target.name + "'");
            }
            field->second = value;
            return;
        }
        throw ScriptError(target.loc, "invalid assignment target");
    }

    ScriptValue callScriptFunction(const FunctionInfo& info, const std::shared_ptr<ScriptObject>& this_object,
                                   const ClassInfo* this_class, const std::vector<ScriptValue>& args,
                                   const SourceLoc& call_loc) {
        if (paused) return ScriptValue();
        const FunctionDecl* decl = info.decl;
        if (!decl) throw ScriptError(call_loc, "invalid script function");
        if (args.size() != decl->params.size()) {
            throw ScriptError(call_loc, "function '" + decl->name + "' expects " +
                                            std::to_string(decl->params.size()) + " argument(s), got " +
                                            std::to_string(args.size()));
        }
        if (call_depth >= kMaxCallDepth) {
            throw ScriptError(call_loc, "call depth limit exceeded while calling '" + decl->name + "'");
        }
        ++call_depth;
        ScriptValue result;
        try {
            ExecContext child;
            child.impl = this;
            child.this_object = this_object;
            child.this_class = this_class;
            child.function_name = decl->name;
            child.inside_function = true;
            child.returns_value = decl->returns_value;
            child.is_top_level = false;
            for (size_t i = 0; i < decl->params.size(); ++i) {
                child.locals[decl->params[i].name] = args[i];
            }
            for (const StmtPtr& stmt : decl->body) {
                if (execStatement(*stmt, child, &result)) break;
            }
        } catch (...) {
            --call_depth;
            throw;
        }
        --call_depth;
        if (!decl->returns_value) return ScriptValue();
        return result;
    }

    ScriptValue callScriptClosure(const std::shared_ptr<ScriptClosure>& closure,
                                  const std::vector<ScriptValue>& args, const SourceLoc& call_loc) {
        if (paused) return ScriptValue();
        if (!closure || !closure->decl) throw ScriptError(call_loc, "invalid lambda");
        const LambdaDecl& decl = *closure->decl;
        if (args.size() != decl.params.size()) {
            throw ScriptError(call_loc, "lambda expects " + std::to_string(decl.params.size()) +
                                            " argument(s), got " + std::to_string(args.size()));
        }
        if (call_depth >= kMaxCallDepth) {
            throw ScriptError(call_loc, "call depth limit exceeded while calling lambda");
        }
        ++call_depth;
        ScriptValue result;
        try {
            ExecContext child;
            child.impl = this;
            child.this_object = closure->this_object;
            if (closure->this_object) {
                auto class_it = classes.find(closure->this_object->type_name);
                if (class_it != classes.end()) child.this_class = &class_it->second;
            }
            child.function_name = "<lambda>";
            child.inside_function = true;
            child.returns_value = true;
            child.is_top_level = false;
            child.captured = closure->captured;
            for (size_t i = 0; i < decl.params.size(); ++i) {
                child.locals[decl.params[i].name] = args[i];
            }
            for (const StmtPtr& stmt : decl.body) {
                if (execStatement(*stmt, child, &result)) break;
            }
        } catch (...) {
            --call_depth;
            throw;
        }
        --call_depth;
        return result;
    }

    int createClassInstanceInternal(const std::string& class_name, void* native_handle,
                                    const std::string& native_type, ScriptValue* out_instance) {
        auto class_it = classes.find(class_name);
        if (class_it == classes.end()) return fail("undefined class '" + class_name + "'");
        std::shared_ptr<ScriptObject> object = instantiateClassObject(class_it->second);
        object->native_handle = native_handle;
        object->native_type = native_type;
        if (out_instance) *out_instance = ScriptValue::makeObject(object);
        return 0;
    }

    int callClassMethodInternal(const ScriptValue& instance, const std::string& method_name,
                                const std::vector<ScriptValue>& args, ScriptValue* out_result) {
        if (!instance.isObject() || !instance.asObject()) return fail("class instance is required for method call");
        const std::shared_ptr<ScriptObject> object = instance.asObject();
        auto class_it = classes.find(object->type_name);
        if (class_it == classes.end()) return fail("unknown class '" + object->type_name + "'");
        const ClassInfo* owner = nullptr;
        const FunctionDecl* decl = lookupMethod(&class_it->second, method_name, &owner);
        if (decl) {
            FunctionInfo info;
            info.decl = decl;
            info.owner = owner;
            ScriptValue result = callScriptFunction(info, object, owner, args, SourceLoc());
            if (out_result) *out_result = result;
            return 0;
        }
        if (isLifecycleMethod(method_name)) {
            if (out_result) *out_result = ScriptValue();
            return 0;
        }
        const std::string native_type = object->native_type.empty() ? "Actor" : object->native_type;
        if (const ScriptNativeFunction* fn = findNativeMethod(native_type, method_name)) {
            ScriptValue result = callNativeMethod(native_type, method_name, *fn, object, args, SourceLoc());
            if (out_result) *out_result = result;
            return 0;
        }
        return fail("class '" + object->type_name + "' has no method '" + method_name + "'");
    }

    bool hasClassMethodInternal(const std::string& class_name, const std::string& method_name) const {
        if (isLifecycleMethod(method_name)) return true;
        auto class_it = classes.find(class_name);
        if (class_it == classes.end()) return false;
        const ClassInfo* owner = nullptr;
        return lookupMethod(&class_it->second, method_name, &owner) != nullptr;
    }

    bool getInstanceFieldInternal(const ScriptValue& instance, const std::string& field_name,
                                  ScriptValue* out_value) const {
        if (!instance.isObject() || !instance.asObject()) return false;
        const std::shared_ptr<ScriptObject> object = instance.asObject();
        auto it = object->fields.find(field_name);
        if (it == object->fields.end()) return false;
        if (out_value) *out_value = it->second;
        return true;
    }

    ScriptValue callNativeFunction(const std::string& name, const ScriptNativeFunction& function,
                                   std::vector<ScriptValue> args, const SourceLoc& call_loc) {
        if (paused) return ScriptValue();
        if (!function) throw ScriptError(call_loc, "native function '" + name + "' is not callable");
        ScriptCallContext context;
        context.interpreter = owner;
        context.function_name = name;
        context.arguments = std::move(args);
        const int result_code = function(context);
        if (result_code != 0) {
            const std::string message =
                context.error.empty() ? ("native function '" + name + "' failed") : context.error;
            throw ScriptError(call_loc, message);
        }
        return context.result;
    }
};

ScriptInterpreter::ScriptInterpreter() : impl_(std::make_unique<Impl>(this)) {
    impl_->registerBuiltins();
}

ScriptInterpreter::~ScriptInterpreter() {
    if (impl_) impl_->cancelScriptTimers();
}

int ScriptInterpreter::init() {
    impl_->reset();
    impl_->registerBuiltins();
    return 0;
}

int ScriptInterpreter::destroy() {
    impl_->reset();
    return 0;
}

int ScriptInterpreter::reset() {
    impl_->resetScriptState();
    return 0;
}

int ScriptInterpreter::setPaused(bool paused) {
    impl_->paused = paused;
    return 0;
}

bool ScriptInterpreter::isPaused() const { return impl_->paused; }

int ScriptInterpreter::setScreenLogCallback(std::function<void(LogLevel, const std::string&)> callback) {
    impl_->screen_log_callback = std::move(callback);
    return 0;
}

int ScriptInterpreter::registerNative(const std::string& name, const ScriptNativeFunction& function) {
    return impl_->registerNative(name, function);
}

int ScriptInterpreter::unregisterNative(const std::string& name) { return impl_->unregisterNative(name); }

int ScriptInterpreter::registerNativeMethod(const std::string& type_name, const std::string& method_name,
                                            const ScriptNativeFunction& function) {
    impl_->last_error.clear();
    return impl_->registerNativeMethodInternal(type_name, method_name, function);
}

int ScriptInterpreter::createClassInstance(const std::string& class_name, void* native_handle,
                                           const std::string& native_type, ScriptValue* out_instance) {
    return impl_->guard([&]() {
        return impl_->createClassInstanceInternal(class_name, native_handle, native_type, out_instance);
    });
}

int ScriptInterpreter::callClassMethod(const ScriptValue& instance, const std::string& method_name,
                                       const std::vector<ScriptValue>& args, ScriptValue* out_result) {
    return impl_->guard([&]() {
        return impl_->callClassMethodInternal(instance, method_name, args, out_result);
    });
}

bool ScriptInterpreter::hasClassMethod(const std::string& class_name, const std::string& method_name) const {
    return impl_->hasClassMethodInternal(class_name, method_name);
}

bool ScriptInterpreter::getInstanceField(const ScriptValue& instance, const std::string& field_name,
                                         ScriptValue* out_value) const {
    return impl_->getInstanceFieldInternal(instance, field_name, out_value);
}

int ScriptInterpreter::addSearchPath(const std::string& directory) { return impl_->addSearchPath(directory); }

int ScriptInterpreter::loadFile(const std::string& path) { return impl_->loadFile(path); }

int ScriptInterpreter::loadSource(const std::string& source_name, const std::string& source) {
    return impl_->loadSource(source_name, source);
}

int ScriptInterpreter::runFunction(const std::string& name, const std::vector<ScriptValue>& args,
                                   ScriptValue* out_result) {
    return impl_->runFunction(name, args, out_result);
}

bool ScriptInterpreter::hasFunction(const std::string& name) const {
    return impl_->functions.count(name) || impl_->natives.count(name);
}

bool ScriptInterpreter::hasClass(const std::string& name) const { return impl_->classes.count(name) > 0; }

std::vector<ScriptClassDesc> ScriptInterpreter::listClasses() const {
    std::vector<ScriptClassDesc> result;
    for (const auto& entry : impl_->classes) {
        const Impl::ClassInfo& info = entry.second;
        ScriptClassDesc desc;
        desc.name = entry.first;
        desc.package = info.package;
        desc.source_name = info.source_name;
        if (info.decl) {
            desc.base_name = info.decl->base_name;
            desc.base_qualifier = info.decl->base_qualifier;
        }
        result.push_back(std::move(desc));
    }
    return result;
}

bool ScriptInterpreter::hasGlobal(const std::string& name) const { return impl_->globals.count(name) > 0; }

int ScriptInterpreter::getGlobal(const std::string& name, ScriptValue* out_value) const {
    impl_->last_error.clear();
    auto found = impl_->globals.find(name);
    if (found == impl_->globals.end()) return impl_->fail("undefined global '" + name + "'");
    if (out_value) *out_value = found->second;
    return 0;
}

int ScriptInterpreter::setGlobal(const std::string& name, const ScriptValue& value) {
    impl_->last_error.clear();
    if (name.empty()) return impl_->fail("global variable name cannot be empty");
    impl_->globals[name] = value;
    return 0;
}

const std::string& ScriptInterpreter::lastError() const { return impl_->last_error; }

const std::string& ScriptInterpreter::packageName() const { return impl_->root_package; }

void ScriptInterpreter::clearError() { impl_->last_error.clear(); }

}  // namespace core
}  // namespace cec
