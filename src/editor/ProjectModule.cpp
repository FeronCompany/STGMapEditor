#include "editor/ProjectModule.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <memory>
#include <set>
#include <system_error>
#include <utility>

#include "diagnostics/Log.h"
#include "project/ProjectModuleApi.h"
#include "render/MaterialNodeClass.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/Project.h"
#include "scene/World.h"

namespace cec {
namespace editor {

namespace detail_projectmodule {

std::string lowerAscii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

bool sameName(const std::string& a, const std::string& b) {
    return lowerAscii(a) == lowerAscii(b);
}

std::string windowsErrorMessage(DWORD code) {
    char* buffer = nullptr;
    const DWORD size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                          FORMAT_MESSAGE_IGNORE_INSERTS,
                                      nullptr, code, 0, reinterpret_cast<char*>(&buffer), 0, nullptr);
    std::string message;
    if (size > 0 && buffer) {
        message.assign(buffer, size);
        while (!message.empty() && (message.back() == '\r' || message.back() == '\n' || message.back() == ' ')) {
            message.pop_back();
        }
    }
    if (buffer) LocalFree(buffer);
    if (message.empty()) message = "Win32 error " + std::to_string(code);
    return message;
}

std::filesystem::path resolveRuntimeModulePath(const std::filesystem::path& project_dir, const core::Project& project) {
    const std::filesystem::path explicit_rel = std::filesystem::u8path(project.runtimeModule());
    if (!project.runtimeModule().empty()) {
        const std::filesystem::path explicit_path = project_dir / explicit_rel;
        if (std::filesystem::is_regular_file(explicit_path)) return explicit_path;
    }
    const std::string stem = project_dir.filename().u8string();
    const std::string fallback_stem = stem.empty() ? std::string("project") : stem;
    const std::filesystem::path candidates[] = {
        project_dir / "build" / "Release" / (fallback_stem + "_runtime.dll"),
        project_dir / "build" / "Debug" / (fallback_stem + "_runtime.dll"),
        project_dir / "build" / (fallback_stem + "_runtime.dll"),
    };
    for (const std::filesystem::path& candidate : candidates) {
        if (std::filesystem::is_regular_file(candidate)) return candidate;
    }
    if (!project.runtimeModule().empty()) return project_dir / explicit_rel;
    return candidates[0];
}

std::filesystem::path loadedCoreModulePath() {
    HMODULE module = GetModuleHandleW(L"cec_core.dll");
    if (!module) return {};
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return {};
    return std::filesystem::path(std::wstring(path, length));
}

bool projectModuleOlderThanCore(const std::filesystem::path& dll_path) {
    const std::filesystem::path core_path = loadedCoreModulePath();
    if (core_path.empty()) return false;
    std::error_code ec;
    const auto dll_time = std::filesystem::last_write_time(dll_path, ec);
    if (ec) return false;
    const auto core_time = std::filesystem::last_write_time(core_path, ec);
    return !ec && dll_time < core_time;
}

bool rebuildProjectModule(const std::filesystem::path& project_dir, std::string* out_error) {
    const std::filesystem::path bat = project_dir / "InitEnv.bat";
    const std::filesystem::path cmake = project_dir / "CMakeLists.txt";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(bat, ec) || !std::filesystem::is_regular_file(cmake, ec)) {
        if (out_error) *out_error = "InitEnv.bat or CMakeLists.txt is missing";
        return false;
    }
    const std::filesystem::path build_log = project_dir / "build" / "module_rebuild.log";
    std::filesystem::create_directories(build_log.parent_path(), ec);
    const std::wstring command = L"cmd.exe /c \"\"" + bat.wstring() + L"\" build Release > \"" +
                                 build_log.wstring() + L"\" 2>&1\"";
    const int code = _wsystem(command.c_str());
    if (code != 0) {
        if (out_error) *out_error = "project module rebuild failed (exit code " + std::to_string(code) +
                                    "), see " + build_log.u8string();
        return false;
    }
    return true;
}

}  // namespace detail_projectmodule
using namespace detail_projectmodule;

ProjectModule::~ProjectModule() { unload(); }

bool ProjectModule::load(const std::filesystem::path& project_dir, const core::Project& project,
                         std::string* out_error, bool* out_registration_failed) {
    unload();
    if (out_registration_failed) *out_registration_failed = false;
    core::removeActorClassesBySource(core::ActorClassSource::ProjectCpp);
    core::removeMaterialNodeClassesBySource(core::MaterialNodeClassSource::ProjectCpp);
    const std::filesystem::path dll_path = resolveRuntimeModulePath(project_dir, project);
    if (!std::filesystem::is_regular_file(dll_path)) {
        if (out_error) {
            *out_error = "Project runtime module not found: " + dll_path.u8string() +
                         " (run InitEnv.bat / build the project first)";
        }
        return false;
    }
    std::string auto_rebuild_error;
    if (projectModuleOlderThanCore(dll_path)) {
        std::error_code build_ec;
        const bool can_rebuild = std::filesystem::is_regular_file(project_dir / "InitEnv.bat", build_ec) &&
                                 std::filesystem::is_regular_file(project_dir / "CMakeLists.txt", build_ec);
        if (!can_rebuild) {
            LOG_FILE_INFO("stale project module has no build scripts; skip auto rebuild: {}", dll_path.u8string());
        } else {
            std::string build_error;
            if (rebuildProjectModule(project_dir, &build_error)) {
                LOG_FILE_INFO("stale project module rebuilt before loading: {}", dll_path.u8string());
            } else {
                // 无法重建时仍继续加载；核心侧的 ABI 校验会拒绝不兼容的旧模块并给出明确错误，避免直接崩溃。
                LOG_FILE_WARN("stale project module could not be rebuilt: {}", build_error);
                auto_rebuild_error = build_error;
            }
        }
    }
    // 先复制到运行缓存，避免编辑器加载后占用 build 输出目录中的 DLL 导致无法重新构建。
    std::error_code ec;
    const std::filesystem::path cache_dir = project_dir / "build" / "module_cache";
    std::filesystem::create_directories(cache_dir, ec);
    if (ec) {
        if (out_error) *out_error = "Cannot create module cache directory: " + cache_dir.u8string();
        return false;
    }
    const std::filesystem::path cache_path = cache_dir / dll_path.filename();
    std::filesystem::copy_file(dll_path, cache_path, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        if (out_error) *out_error = "Cannot copy project runtime module: " + ec.message();
        return false;
    }
    HMODULE handle = LoadLibraryW(cache_path.wstring().c_str());
    if (!handle) {
        if (out_error) {
            *out_error = "LoadLibrary failed: " + windowsErrorMessage(GetLastError()) + " (" + cache_path.u8string() +
                         ")";
        }
        return false;
    }
    using RegisterFn = core::project::RegisterModuleFn;
    FARPROC proc = GetProcAddress(handle, "cec_project_register_module");
    if (!proc) {
        FreeLibrary(handle);
        if (out_error) *out_error = "Project module does not export cec_project_register_module";
        return false;
    }
    const core::project::HostApi& host = core::project::defaultHostApi();
    const int result = reinterpret_cast<RegisterFn>(proc)(&host);
    if (result != 0) {
        if (out_registration_failed) *out_registration_failed = true;
        FreeLibrary(handle);
        core::removeActorClassesBySource(core::ActorClassSource::ProjectCpp);
        core::removeMaterialNodeClassesBySource(core::MaterialNodeClassSource::ProjectCpp);
        if (out_error) {
            *out_error = "Project module registration failed (code " + std::to_string(result) +
                         "). If it was built against an older core SDK, rebuild the project (InitEnv.bat build) "
                         "so its C++ Actor/Component layout matches cec_core.";
            if (!auto_rebuild_error.empty()) *out_error += " Auto rebuild failed: " + auto_rebuild_error;
        }
        LOG_FILE_WARN("project module rejected: {} (registration code {})", dll_path.u8string(), result);
        return false;
    }
    handle_ = handle;
    loaded_path_ = dll_path.u8string();
    module_name_ = dll_path.stem().u8string();
    LOG_FILE_INFO("project module loaded: {} -> {}", loaded_path_, cache_path.u8string());
    return true;
}

void ProjectModule::unload() {
    // 先移除引用模块代码的工厂，再卸载模块本身。
    core::removeActorClassesBySource(core::ActorClassSource::ProjectCpp);
    core::removeMaterialNodeClassesBySource(core::MaterialNodeClassSource::ProjectCpp);
    if (handle_) {
        FreeLibrary(static_cast<HMODULE>(handle_));
        handle_ = nullptr;
        LOG_FILE_INFO("project module unloaded: {}", loaded_path_);
    }
    loaded_path_.clear();
    module_name_.clear();
}

const core::ActorClassInfo* findActorClassByName(const std::string& name) {
    core::ensureBuiltinActorClasses();
    for (const core::ActorClassInfo& info : core::listActorClasses()) {
        if (sameName(info.type_key, name)) return core::findActorClass(info.type_key);
        if (sameName(info.display_name, name)) return core::findActorClass(info.type_key);
    }
    return nullptr;
}

bool isComponentBaseClassName(const std::string& name) {
    static const char* kNames[] = {"component", "actorcomponent", "static_mesh", "staticmeshcomponent",
                                   "collider", "collidercomponent", "sound_source", "sound_source_component",
                                   "soundsourcecomponent"};
    const std::string key = lowerAscii(name);
    for (const char* candidate : kNames) {
        if (key == candidate) return true;
    }
    return false;
}

namespace detail_projectscripts {

struct ResolvedScriptClass {
    ScriptClassRecord record;
    bool valid = false;
};

std::vector<ScriptClassRecord> g_script_classes;
std::unique_ptr<core::ScriptInterpreter> g_script_interpreter;

ResolvedScriptClass resolveClass(const std::string& name,
                                 const std::map<std::string, core::ScriptClassDesc>& descs,
                                 const std::map<std::string, ScriptClassRecord>& cache,
                                 std::set<std::string>* visiting) {
    ResolvedScriptClass result;
    auto cached = cache.find(name);
    if (cached != cache.end()) {
        result.record = cached->second;
        result.valid = true;
        return result;
    }
    auto desc_it = descs.find(name);
    if (desc_it == descs.end()) return result;
    const core::ScriptClassDesc& desc = desc_it->second;
    ScriptClassRecord record;
    record.name = desc.name;
    record.package = desc.package;
    record.base_name = desc.base_name;
    record.base_qualifier = desc.base_qualifier;
    record.source_path = desc.source_name;
    if (visiting->count(name)) return result;
    visiting->insert(name);

    if (desc.base_name.empty()) {
        // 仅 script/classes 下的脚本类默认可放置（其余脚本根目录中的类视为纯脚本辅助类）。
        std::string normalized_source = desc.source_name;
        for (char& c : normalized_source) {
            if (c == '\\') c = '/';
        }
        record.placeable = normalized_source.find("/classes/") != std::string::npos;
        record.root_actor_type_key = "";
        record.cpp_derived = false;
        record.read_only = false;
        record.display_parent_key = "";
        result.valid = true;
    } else if (const core::ActorClassInfo* actor_base = findActorClassByName(desc.base_name)) {
        record.placeable = true;
        record.root_actor_type_key = actor_base->type_key;
        record.cpp_derived = true;
        record.read_only = true;
        record.display_parent_key = actor_base->type_key;
        result.valid = true;
    } else if (isComponentBaseClassName(desc.base_name)) {
        record.placeable = false;
        record.cpp_derived = true;
        record.read_only = true;
        record.display_parent_key = desc.base_name;
        result.valid = true;
    } else if (descs.count(desc.base_name)) {
        ResolvedScriptClass base = resolveClass(desc.base_name, descs, cache, visiting);
        if (base.valid) {
            record.placeable = base.record.placeable;
            record.root_actor_type_key = base.record.root_actor_type_key;
            record.cpp_derived = base.record.cpp_derived;
            record.read_only = base.record.read_only;
            record.display_parent_key = desc.base_name;
            result.valid = true;
        }
    }
    visiting->erase(name);
    if (result.valid) result.record = record;
    return result;
}

}  // namespace detail_projectscripts
using namespace detail_projectscripts;

const std::vector<ScriptClassRecord>& projectScriptClasses() { return g_script_classes; }

core::ScriptInterpreter* projectScriptInterpreter() { return g_script_interpreter.get(); }

void clearProjectScriptClasses() {
    core::removeActorClassesBySource(core::ActorClassSource::PdScript);
    core::removeMaterialNodeClassesBySource(core::MaterialNodeClassSource::PdScript);
    g_script_classes.clear();
    g_script_interpreter.reset();
}

bool loadProjectMaterialNodeScripts(const std::filesystem::path& project_dir, const core::Project& project,
                                    std::string* out_error) {
    const std::string script_rel = project.scriptDirectory().empty() ? std::string("script")
                                                                     : project.scriptDirectory();
    const std::filesystem::path script_dir = project_dir / std::filesystem::u8path(script_rel);
    std::string error;
    const bool ok = core::loadMaterialNodeScripts(script_dir.u8string(), &error);
    if (!error.empty()) {
        LOG_FILE_WARN("project material node scripts: {}", error);
    }
    if (out_error) *out_error = error;
    return ok;
}

bool deleteProjectMaterialNodeScript(const std::filesystem::path& project_dir, const core::Project& project,
                                     const std::string& source_path, std::string* out_error) {
    if (out_error) out_error->clear();
    namespace fs = std::filesystem;
    auto fail = [&](const std::string& message) {
        if (out_error) *out_error = message;
        return false;
    };
    if (source_path.empty()) return fail("Invalid material node script path");
    const std::string script_rel = project.scriptDirectory().empty() ? std::string("script") : project.scriptDirectory();
    const fs::path node_dir = project_dir / fs::u8path(script_rel) / "material_nodes";
    std::error_code ec;
    const fs::path canonical_file = fs::weakly_canonical(fs::u8path(source_path), ec);
    if (ec) return fail("Cannot resolve material node script path: " + ec.message());
    const fs::path canonical_dir = fs::weakly_canonical(node_dir, ec);
    if (ec) return fail("Cannot resolve material node script directory: " + ec.message());
    const fs::path relative = fs::relative(canonical_file, canonical_dir, ec);
    if (ec || relative.empty() || relative.is_absolute() || *relative.begin() == fs::path("..")) {
        return fail("Material node script must be inside the project script/material_nodes directory");
    }
    if (!fs::is_regular_file(canonical_file, ec)) return fail("Material node script file not found");
    if (detail_projectmodule::lowerAscii(canonical_file.extension().u8string()) != ".pdscript") {
        return fail("Material node script must be a .pdscript file");
    }
    if (!fs::remove(canonical_file, ec) || ec) {
        return fail("Failed to delete material node script: " +
                    (ec ? ec.message() : std::string("unknown error")));
    }
    LOG_FILE_INFO("material node script deleted: {}", canonical_file.u8string());
    std::string reload_error;
    const bool reload_ok = loadProjectMaterialNodeScripts(project_dir, project, &reload_error);
    if (!reload_ok && out_error) *out_error = reload_error;
    return true;
}

bool loadProjectScriptClasses(const std::filesystem::path& project_dir, const core::Project& project,
                              std::string* out_error) {
    clearProjectScriptClasses();
    const std::string script_rel = project.scriptDirectory().empty() ? std::string("script")
                                                                     : project.scriptDirectory();
    const std::filesystem::path script_dir = project_dir / std::filesystem::u8path(script_rel);
    std::error_code ec;
    if (!std::filesystem::is_directory(script_dir, ec)) return true;

    std::vector<std::filesystem::path> files;
    for (std::filesystem::recursive_directory_iterator it(
             script_dir, std::filesystem::directory_options::skip_permission_denied, ec),
         end;
         !ec && it != end; it.increment(ec)) {
        std::error_code file_ec;
        if (!it->is_regular_file(file_ec)) continue;
        const std::string ext = it->path().extension().u8string();
        std::string lower_ext = ext;
        for (char& c : lower_ext) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        if (lower_ext == ".pdscript") {
            // 地图专属脚本（script/map_*.pdscript）由 MapScript 按地图加载，不计入脚本类定义。
            const std::string stem = it->path().stem().u8string();
            if (stem.rfind("map_", 0) == 0) continue;
            std::string normalized = it->path().u8string();
            for (char& c : normalized) {
                if (c == '\\') c = '/';
            }
            // 材质节点类脚本由 loadProjectMaterialNodeScripts 单独解析，不作为 Actor 脚本类加载。
            if (normalized.find("/material_nodes/") != std::string::npos) continue;
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());

    g_script_interpreter = std::make_unique<core::ScriptInterpreter>();
    core::ScriptInterpreter& interpreter = *g_script_interpreter;
    interpreter.init();
    interpreter.addSearchPath(script_dir.u8string());
    interpreter.addSearchPath((script_dir / "classes").u8string());

    std::vector<core::ScriptClassDesc> collected;
    std::string first_error;
    for (const std::filesystem::path& file : files) {
        // 仅包含类声明的文件才参与；解析错误记录但不致整个项目失败。
        if (interpreter.loadFile(file.u8string()) != 0) {
            const std::string message = interpreter.lastError();
            // 已由其它脚本 import 预先加载的包不算错误。
            if (message.find("already loaded") != std::string::npos) continue;
            if (!message.empty()) LOG_FILE_WARN("script class file '{}': {}", file.u8string(), message);
            if (first_error.empty()) first_error = file.u8string() + ": " + message;
            continue;
        }
    }
    for (const core::ScriptClassDesc& desc : interpreter.listClasses()) collected.push_back(desc);
    // 类脚本文件必须声明与类名一致的下划线包名（script/classes/<ClassName>.pdscript -> package snake_case）。
    for (const core::ScriptClassDesc& desc : collected) {
        std::string normalized_source = desc.source_name;
        for (char& c : normalized_source) {
            if (c == '\\') c = '/';
        }
        if (normalized_source.find("/classes/") == std::string::npos) continue;
        const std::string expected_package = core::normalizeScriptPackageName(desc.name);
        if (desc.package != expected_package) {
            const std::string message = "script class '" + desc.name + "' package must be '" + expected_package +
                                        "' (got '" + desc.package + "')";
            LOG_FILE_WARN("{}", message);
            if (first_error.empty()) first_error = message;
        }
    }

    std::map<std::string, core::ScriptClassDesc> desc_map;
    for (const core::ScriptClassDesc& desc : collected) desc_map[desc.name] = desc;

    std::map<std::string, ScriptClassRecord> cache;
    for (const auto& entry : desc_map) {
        std::set<std::string> visiting;
        ResolvedScriptClass resolved = resolveClass(entry.first, desc_map, cache, &visiting);
        if (!resolved.valid) {
            const std::string message = "script class '" + entry.first + "' has invalid base '" +
                                        entry.second.base_name + "'";
            LOG_FILE_WARN("{}", message);
            if (first_error.empty()) first_error = message;
            continue;
        }
        cache[entry.first] = resolved.record;
    }
    // 记录脚本类的“引用”依赖：脚本源码中实际使用到其它类（类名作为标识符出现）即形成依赖边。
    std::set<std::string> known_class_names;
    for (const auto& entry : desc_map) known_class_names.insert(entry.first);
    for (const core::ActorClassInfo& info : core::listActorClasses()) {
        if (info.source != core::ActorClassSource::PdScript) known_class_names.insert(info.display_name);
    }
    for (auto& entry : cache) {
        ScriptClassRecord& record = entry.second;
        std::ifstream source_in(std::filesystem::u8path(record.source_path), std::ios::binary);
        if (!source_in.is_open()) continue;
        std::ostringstream source_buffer;
        source_buffer << source_in.rdbuf();
        const std::string source_text = source_buffer.str();
        std::set<std::string> tokens;
        std::string token;
        for (char c : source_text) {
            const unsigned char ch = static_cast<unsigned char>(c);
            const bool word = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                              ch == '_';
            if (word) {
                token.push_back(c);
            } else if (!token.empty()) {
                tokens.insert(token);
                token.clear();
            }
        }
        if (!token.empty()) tokens.insert(token);
        for (const std::string& candidate : known_class_names) {
            if (candidate == record.name || candidate == record.base_name) continue;
            if (tokens.count(candidate)) record.references.push_back(candidate);
        }
        std::sort(record.references.begin(), record.references.end());
        record.references.erase(std::unique(record.references.begin(), record.references.end()),
                                record.references.end());
    }

    for (const auto& entry : cache) {
        const ScriptClassRecord& record = entry.second;
        g_script_classes.push_back(record);
        if (!record.placeable) continue;
        const std::string root_key = record.root_actor_type_key;
        const std::string class_name = record.name;
        core::ActorClassFactory factory = [root_key, class_name]() {
            std::shared_ptr<core::Actor> actor;
            if (!root_key.empty()) actor = core::createDefaultActorForClass(root_key);
            if (!actor) actor = std::make_shared<core::Actor>();
            actor->setRuntimeTypeKey(class_name);
            actor->setScriptClassName(class_name);
            return actor;
        };
        const std::string base_key = record.display_parent_key;
        core::registerScriptActorClass(record.name, record.name, base_key, record.source_path, std::move(factory),
                                       record.read_only);
        LOG_FILE_INFO("script actor class registered: {} (base: {}, source: {}, read_only: {})", record.name, base_key,
                      record.source_path, record.read_only ? 1 : 0);
    }
    if (out_error) *out_error = first_error;
    return first_error.empty();
}

namespace detail_scriptimpulse {

std::string lowerText(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

core::Actor* findActorBySelector(core::World& world, const core::ScriptValue& selector) {
    if (selector.isNumber()) return world.findActor(static_cast<int>(selector.asInt()));
    if (!selector.isString()) return nullptr;
    const std::string& wanted = selector.asString();
    for (const std::shared_ptr<core::Actor>& actor : world.actors()) {
        if (actor && actor->name() == wanted) return actor.get();
    }
    const std::string wanted_lower = lowerText(wanted);
    for (const std::shared_ptr<core::Actor>& actor : world.actors()) {
        if (actor && lowerText(actor->name()) == wanted_lower) return actor.get();
    }
    return nullptr;
}

bool parseMoveCoordinate(const std::string& text, core::Vec3* out) {
    if (!out) return false;
    std::string normalized = text;
    for (char& c : normalized) {
        if (c == ',' || c == ';') c = ' ';
    }
    std::istringstream in(normalized);
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    if (!(in >> x >> y >> z)) return false;
    std::string extra;
    if (in >> extra) return false;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
    *out = core::Vec3(x, y, z);
    return true;
}

}  // namespace detail_scriptimpulse
using namespace detail_scriptimpulse;

bool scriptValueVec3(const core::ScriptValue& value, core::Vec3* out) {
    if (!out || !value.isArray()) return false;
    const std::vector<core::ScriptValue>& items = value.asArray();
    if (items.size() < 3 || !items[0].isNumber() || !items[1].isNumber() || !items[2].isNumber()) return false;
    const double x = items[0].asDouble();
    const double y = items[1].asDouble();
    const double z = items[2].asDouble();
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
    *out = core::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
    return true;
}

int applyImpulseResult(core::ScriptCallContext& context, int result, const char* name) {
    if (result == 0) {
        context.result = core::ScriptValue(true);
        return 0;
    }
    switch (result) {
        case -1: return context.fail(std::string(name) + " actor not found");
        case -2: return context.fail(std::string(name) + " actor has no physics body");
        case -3: return context.fail(std::string(name) + " requires a dynamic physics body with valid mass");
        case -4: return context.fail(std::string(name) + " direction/strength is invalid");
        default: return context.fail(std::string(name) + " failed");
    }
}

int scriptApplyImpulse(core::World& world, core::AxisMode axis_mode, core::ScriptCallContext& context) {
    const std::vector<core::ScriptValue>& args = context.arguments;
    if (args.empty()) {
        return context.fail("applyImpulse expects (actor, x, y, z[, strength]) or (actor, target, strength)");
    }
    core::Actor* actor = findActorBySelector(world, args[0]);
    if (!actor) return context.fail("applyImpulse actor not found");

    core::Vec3 impulse(0.0f);
    if (args.size() == 3 && args[1].isString() && args[2].isNumber()) {
        // 朝向目标 Actor：applyImpulse(actor, target_actor, strength)
        core::Actor* target = findActorBySelector(world, args[1]);
        if (!target) return context.fail("applyImpulse target actor not found");
        const double strength = args[2].asDouble();
        if (!std::isfinite(strength) || strength < 0.0) {
            return context.fail("applyImpulse strength must be a finite number >= 0");
        }
        const core::Vec3 to_target = target->position() - actor->position();
        const float distance = core::length(to_target);
        if (distance <= 1e-5f) return context.fail("applyImpulse target overlaps actor");
        impulse = to_target * (static_cast<float>(strength) / distance);
    } else if (args.size() == 4 || args.size() == 5) {
        if (!args[1].isNumber() || !args[2].isNumber() || !args[3].isNumber()) {
            return context.fail("applyImpulse direction components must be numbers");
        }
        const core::Vec3 direction_user(static_cast<float>(args[1].asDouble()),
                                        static_cast<float>(args[2].asDouble()),
                                        static_cast<float>(args[3].asDouble()));
        if (!std::isfinite(direction_user.x) || !std::isfinite(direction_user.y) ||
            !std::isfinite(direction_user.z)) {
            return context.fail("applyImpulse direction must be finite numbers");
        }
        const core::Vec3 direction_internal = core::axisVectorToInternal(axis_mode, direction_user);
        if (args.size() == 5) {
            if (!args[4].isNumber()) return context.fail("applyImpulse strength must be a number");
            const double strength = args[4].asDouble();
            if (!std::isfinite(strength) || strength < 0.0) {
                return context.fail("applyImpulse strength must be a finite number >= 0");
            }
            const float dir_len = core::length(direction_internal);
            if (dir_len <= 1e-6f) return context.fail("applyImpulse direction cannot be zero");
            impulse = direction_internal * (static_cast<float>(strength) / dir_len);
        } else {
            impulse = direction_internal;
        }
    } else {
        return context.fail("applyImpulse expects (actor, x, y, z[, strength]) or (actor, target, strength)");
    }

    return applyImpulseResult(context, world.applyImpulseToActor(actor->id(), impulse), "applyImpulse");
}

int scriptApplyImpulseWithDirection(core::World& world, core::AxisMode axis_mode,
                                    core::ScriptCallContext& context) {
    const std::vector<core::ScriptValue>& args = context.arguments;
    if (args.size() != 2 && args.size() != 3) {
        return context.fail("applyImpulseWithDirection expects (actor, { x, y, z }[, strength])");
    }
    core::Actor* actor = findActorBySelector(world, args[0]);
    if (!actor) return context.fail("applyImpulseWithDirection actor not found");
    core::Vec3 direction_user(0.0f);
    if (!scriptValueVec3(args[1], &direction_user)) {
        return context.fail("applyImpulseWithDirection direction must be a 3D vector { x, y, z } of finite numbers");
    }
    const core::Vec3 direction_internal = core::axisVectorToInternal(axis_mode, direction_user);
    core::Vec3 impulse(0.0f);
    if (args.size() == 3) {
        if (!args[2].isNumber()) return context.fail("applyImpulseWithDirection strength must be a number");
        const double strength = args[2].asDouble();
        if (!std::isfinite(strength) || strength < 0.0) {
            return context.fail("applyImpulseWithDirection strength must be a finite number >= 0");
        }
        const float dir_len = core::length(direction_internal);
        if (dir_len <= 1e-6f) return context.fail("applyImpulseWithDirection direction cannot be zero");
        impulse = direction_internal * (static_cast<float>(strength) / dir_len);
    } else {
        impulse = direction_internal;
    }
    return applyImpulseResult(context, world.applyImpulseToActor(actor->id(), impulse),
                              "applyImpulseWithDirection");
}

int scriptMoveActorSimple(core::World& world, core::AxisMode axis_mode, core::ScriptCallContext& context) {
    const std::vector<core::ScriptValue>& args = context.arguments;
    if (args.size() != 4 && args.size() != 6) {
        return context.fail(
            "moveActorSimple expects (actor, \"x,y,z\", speed, stopOnObstacle) or (actor, x, y, z, speed, "
            "stopOnObstacle)");
    }
    core::Actor* actor = findActorBySelector(world, args[0]);
    if (!actor) return context.fail("moveActorSimple actor not found");
    core::Vec3 target(0.0f);
    float speed = 0.0f;
    bool stop_on_obstacle = false;
    if (args.size() == 4) {
        if (!args[1].isString() || !parseMoveCoordinate(args[1].asString(), &target)) {
            return context.fail("moveActorSimple target coordinate must be a 'x,y,z' string");
        }
        if (!args[2].isNumber()) return context.fail("moveActorSimple speed must be a number");
        const double raw_speed = args[2].asDouble();
        if (!std::isfinite(raw_speed) || raw_speed < 0.0) {
            return context.fail("moveActorSimple speed must be a finite number >= 0");
        }
        speed = static_cast<float>(raw_speed);
        stop_on_obstacle = args[3].asBool();
    } else {
        if (!args[1].isNumber() || !args[2].isNumber() || !args[3].isNumber()) {
            return context.fail("moveActorSimple coordinate components must be numbers");
        }
        const double x = args[1].asDouble();
        const double y = args[2].asDouble();
        const double z = args[3].asDouble();
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
            return context.fail("moveActorSimple coordinate components must be finite numbers");
        }
        target = core::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
        if (!args[4].isNumber()) return context.fail("moveActorSimple speed must be a number");
        const double raw_speed = args[4].asDouble();
        if (!std::isfinite(raw_speed) || raw_speed < 0.0) {
            return context.fail("moveActorSimple speed must be a finite number >= 0");
        }
        speed = static_cast<float>(raw_speed);
        stop_on_obstacle = args[5].asBool();
    }
    // 脚本坐标采用项目当前坐标轴约定，进入引擎前转换为内部规范坐标。
    target = core::axisVectorToInternal(axis_mode, target);
    if (world.moveActorSimple(actor->id(), target, speed, stop_on_obstacle) != 0) {
        return context.fail("moveActorSimple failed to start movement");
    }
    context.result = core::ScriptValue(true);
    return 0;
}

int scriptSetMainViewportCamera(core::World& world, core::ScriptCallContext& context,
                                int* active_camera_actor_id) {
    if (!active_camera_actor_id) return context.fail("setMainViewportCamera has no active camera state");
    if (context.arguments.size() != 1) {
        return context.fail("setMainViewportCamera expects (actor) or (0) to restore the default camera");
    }
    const core::ScriptValue& selector = context.arguments[0];
    const bool clear = (selector.isNumber() && selector.asInt() == 0) ||
                       (selector.isString() && selector.asString().empty());
    if (clear) {
        *active_camera_actor_id = 0;
        context.result = core::ScriptValue(true);
        return 0;
    }
    if (!selector.isNumber() && !selector.isString()) {
        return context.fail("setMainViewportCamera expects an actor name or id");
    }
    core::Actor* actor = findActorBySelector(world, selector);
    if (!actor) return context.fail("setMainViewportCamera actor not found");
    if (!actor->getComponent<core::CameraComponent>()) {
        return context.fail("setMainViewportCamera actor has no camera component");
    }
    *active_camera_actor_id = actor->id();
    context.result = core::ScriptValue(true);
    return 0;
}

namespace detail_scriptmap {

core::RegionInfo* findRegionBySelector(core::World& world, const core::ScriptValue& selector) {
    if (selector.isNumber()) {
        const int id = static_cast<int>(selector.asInt());
        for (core::RegionInfo& info : world.regions().regions()) {
            if (info.id == id) return &info;
        }
        return nullptr;
    }
    if (!selector.isString()) return nullptr;
    const std::string wanted = selector.asString();
    for (core::RegionInfo& info : world.regions().regions()) {
        if (info.id > 0 && info.name == wanted) return &info;
    }
    const std::string wanted_lower = lowerText(wanted);
    for (core::RegionInfo& info : world.regions().regions()) {
        if (info.id > 0 && lowerText(info.name) == wanted_lower) return &info;
    }
    return nullptr;
}

bool parseIntegerText(const std::string& text, int* out) {
    if (!out || text.empty()) return false;
    std::istringstream in(text);
    int value = 0;
    if (!(in >> value)) return false;
    std::string extra;
    if (in >> extra) return false;
    *out = value;
    return true;
}

// 解析组选择器：返回 false 表示目标组不存在；0 或空字符串解析为清除分组。
bool resolveGroupSelector(core::World& world, const core::ScriptValue& selector, int* out_group_id) {
    if (!out_group_id) return false;
    if (selector.isNumber()) {
        const int id = static_cast<int>(selector.asInt());
        if (id == 0) {
            *out_group_id = 0;
            return true;
        }
        if (!world.findGroup(id)) return false;
        *out_group_id = id;
        return true;
    }
    if (!selector.isString()) return false;
    const std::string text = selector.asString();
    if (text.empty()) {
        *out_group_id = 0;
        return true;
    }
    int numeric_id = 0;
    if (parseIntegerText(text, &numeric_id)) {
        if (numeric_id == 0) {
            *out_group_id = 0;
            return true;
        }
        if (!world.findGroup(numeric_id)) return false;
        *out_group_id = numeric_id;
        return true;
    }
    const std::string wanted_lower = lowerText(text);
    for (const core::GroupInfo& info : world.groups()) {
        if (lowerText(info.name) == wanted_lower) {
            *out_group_id = info.id;
            return true;
        }
    }
    return false;
}

bool groupSelectorById(core::World& world, const core::ScriptValue& selector, core::GroupInfo** out_info) {
    if (!out_info) return false;
    int group_id = 0;
    if (!resolveGroupSelector(world, selector, &group_id) || group_id <= 0) return false;
    *out_info = world.findGroup(group_id);
    return *out_info != nullptr;
}

int requireNoArguments(core::ScriptCallContext& context, const char* name) {
    if (!context.arguments.empty()) return context.fail(std::string(name) + " expects no arguments");
    return 0;
}

}  // namespace detail_scriptmap
using namespace detail_scriptmap;

int scriptCreateGroup(core::World& world, core::ScriptCallContext& context) {
    if (context.arguments.size() != 1 || !context.arguments[0].isString()) {
        return context.fail("createGroup expects (name)");
    }
    const std::string name = context.arguments[0].asString();
    if (name.empty()) return context.fail("createGroup name must not be empty");
    const std::string wanted_lower = lowerText(name);
    for (const core::GroupInfo& info : world.groups()) {
        if (lowerText(info.name) == wanted_lower) {
            context.result = core::ScriptValue(info.id);
            return 0;
        }
    }
    context.result = core::ScriptValue(world.addGroup(name));
    return 0;
}

int scriptGetGroupName(core::World& world, core::ScriptCallContext& context) {
    if (context.arguments.size() != 1) return context.fail("getGroupName expects (group)");
    core::GroupInfo* info = nullptr;
    if (!groupSelectorById(world, context.arguments[0], &info)) return context.fail("getGroupName group not found");
    context.result = core::ScriptValue(info->name);
    return 0;
}

int scriptGetGroupColor(core::World& world, core::ScriptCallContext& context) {
    if (context.arguments.size() != 1) return context.fail("getGroupColor expects (group)");
    core::GroupInfo* info = nullptr;
    if (!groupSelectorById(world, context.arguments[0], &info)) return context.fail("getGroupColor group not found");
    context.result = core::ScriptValue(std::vector<core::ScriptValue>{
        core::ScriptValue(static_cast<double>(info->color.x)), core::ScriptValue(static_cast<double>(info->color.y)),
        core::ScriptValue(static_cast<double>(info->color.z))});
    return 0;
}

int scriptSetActorGroup(core::World& world, core::ScriptCallContext& context) {
    if (context.arguments.size() != 2) return context.fail("setActorGroup expects (actor, group)");
    core::Actor* actor = findActorBySelector(world, context.arguments[0]);
    if (!actor) return context.fail("setActorGroup actor not found");
    int group_id = 0;
    if (!resolveGroupSelector(world, context.arguments[1], &group_id)) {
        return context.fail("setActorGroup group not found");
    }
    if (!world.setActorGroup(actor->id(), group_id)) return context.fail("setActorGroup failed");
    context.result = core::ScriptValue(true);
    return 0;
}

int scriptGetActorGroup(core::World& world, core::ScriptCallContext& context) {
    if (context.arguments.size() != 1) return context.fail("getActorGroup expects (actor)");
    core::Actor* actor = findActorBySelector(world, context.arguments[0]);
    if (!actor) return context.fail("getActorGroup actor not found");
    context.result = core::ScriptValue(actor->groupId());
    return 0;
}

int scriptSetRegionGroup(core::World& world, core::ScriptCallContext& context) {
    if (context.arguments.size() != 2) return context.fail("setRegionGroup expects (region, group)");
    core::RegionInfo* region = findRegionBySelector(world, context.arguments[0]);
    if (!region) return context.fail("setRegionGroup region not found");
    int group_id = 0;
    if (!resolveGroupSelector(world, context.arguments[1], &group_id)) {
        return context.fail("setRegionGroup group not found");
    }
    if (!world.setRegionGroup(region->id, group_id)) return context.fail("setRegionGroup failed");
    context.result = core::ScriptValue(true);
    return 0;
}

int scriptGetRegionGroup(core::World& world, core::ScriptCallContext& context) {
    if (context.arguments.size() != 1) return context.fail("getRegionGroup expects (region)");
    core::RegionInfo* region = findRegionBySelector(world, context.arguments[0]);
    if (!region) return context.fail("getRegionGroup region not found");
    context.result = core::ScriptValue(region->group_id);
    return 0;
}

int scriptExpandMap(core::World& world, core::ScriptCallContext& context) {
    if (context.arguments.empty() || context.arguments.size() > 2 || !context.arguments[0].isString()) {
        return context.fail("expandMap expects (direction[, tiles])");
    }
    int tiles = 1;
    if (context.arguments.size() == 2) {
        if (!context.arguments[1].isNumber()) return context.fail("expandMap tiles must be an integer >= 1");
        const double raw = context.arguments[1].asDouble();
        if (!std::isfinite(raw) || raw < 1.0 || raw > 1024.0 || std::floor(raw) != raw) {
            return context.fail("expandMap tiles must be an integer between 1 and 1024");
        }
        tiles = static_cast<int>(raw);
    }
    const std::string direction = lowerText(context.arguments[0].asString());
    int left = 0, right = 0, top = 0, bottom = 0;
    if (direction == "left" || direction == "west") {
        left = tiles;
    } else if (direction == "right" || direction == "east") {
        right = tiles;
    } else if (direction == "top" || direction == "north") {
        top = tiles;
    } else if (direction == "bottom" || direction == "south") {
        bottom = tiles;
    } else {
        return context.fail("expandMap direction must be left/right/top/bottom");
    }
    if (!world.expandMap(left, right, top, bottom)) {
        return context.fail("expandMap failed: map size limit reached or terrain unavailable");
    }
    context.result = core::ScriptValue(true);
    return 0;
}

int scriptRemoveMapTile(core::World& world, core::ScriptCallContext& context) {
    if (context.arguments.empty() || context.arguments.size() > 2 || !context.arguments[0].isString()) {
        return context.fail("removeMapTile expects (direction[, tiles])");
    }
    int tiles = 1;
    if (context.arguments.size() == 2) {
        if (!context.arguments[1].isNumber()) return context.fail("removeMapTile tiles must be an integer >= 1");
        const double raw = context.arguments[1].asDouble();
        if (!std::isfinite(raw) || raw < 1.0 || raw > 1024.0 || std::floor(raw) != raw) {
            return context.fail("removeMapTile tiles must be an integer between 1 and 1024");
        }
        tiles = static_cast<int>(raw);
    }
    const std::string direction = lowerText(context.arguments[0].asString());
    int left = 0, right = 0, top = 0, bottom = 0;
    if (direction == "left" || direction == "west") {
        left = tiles;
    } else if (direction == "right" || direction == "east") {
        right = tiles;
    } else if (direction == "top" || direction == "north") {
        top = tiles;
    } else if (direction == "bottom" || direction == "south") {
        bottom = tiles;
    } else {
        return context.fail("removeMapTile direction must be left/right/top/bottom");
    }
    if (!world.removeMapTiles(left, right, top, bottom)) {
        return context.fail("removeMapTile failed: map must keep at least one tile per axis");
    }
    context.result = core::ScriptValue(true);
    return 0;
}

int scriptGetMapSize(core::World& world, core::ScriptCallContext& context) {
    if (const int result = requireNoArguments(context, "getMapSize")) return result;
    context.result = core::ScriptValue(std::vector<core::ScriptValue>{
        core::ScriptValue(world.terrain().cellsX()), core::ScriptValue(world.terrain().cellsZ())});
    return 0;
}

int scriptGetMapBounds(core::World& world, core::ScriptCallContext& context) {
    if (const int result = requireNoArguments(context, "getMapBounds")) return result;
    const core::Terrain& terrain = world.terrain();
    context.result = core::ScriptValue(std::vector<core::ScriptValue>{
        core::ScriptValue(static_cast<double>(terrain.originX())),
        core::ScriptValue(static_cast<double>(terrain.originZ())),
        core::ScriptValue(static_cast<double>(terrain.sizeX())),
        core::ScriptValue(static_cast<double>(terrain.sizeZ()))});
    return 0;
}

int scriptGetMapTiles(core::World& world, core::ScriptCallContext& context) {
    if (const int result = requireNoArguments(context, "getMapTiles")) return result;
    context.result = core::ScriptValue(
        std::vector<core::ScriptValue>{core::ScriptValue(world.tilesX()), core::ScriptValue(world.tilesZ())});
    return 0;
}

int scriptGetMapTileSize(core::World& world, core::ScriptCallContext& context) {
    if (const int result = requireNoArguments(context, "getMapTileSize")) return result;
    context.result = core::ScriptValue(std::vector<core::ScriptValue>{core::ScriptValue(world.tileCellsX()),
                                                                       core::ScriptValue(world.tileCellsZ())});
    return 0;
}

void reloadProjectClassOverrides(const std::filesystem::path& project_dir, const core::Project& project) {
    // pdclass 数据直接内嵌在 script/classes/*.pdscript 的 class 内，不再有独立的 .pdclass 文件；
    // 解析与应用在创建/同步实例时按脚本类 source_path 读取。
    (void)project_dir;
    (void)project;
}

}  // namespace editor
}  // namespace cec
