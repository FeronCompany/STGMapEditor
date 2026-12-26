#include "script/MapScript.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

#include "diagnostics/Log.h"
#include "scene/Project.h"

namespace cec {
namespace core {

MapScript::MapScript() = default;

MapScript::~MapScript() {
    if (active_) destroy();
}

std::string MapScript::scriptFileNameForMap(const std::string& map_file_name) {
    if (map_file_name.empty()) return std::string();
    const std::filesystem::path path = std::filesystem::u8path(map_file_name);
    const std::string stem = path.stem().u8string();
    if (stem.empty()) return std::string();
    return "map_" + stem + ".pdscript";
}

int MapScript::setScriptDirectory(const std::string& directory) {
    last_error_.clear();
    if (directory.empty()) return fail("script directory cannot be empty");
    script_directory_ = directory;
    return 0;
}

int MapScript::loadForMap(const std::string& map_file_name) {
    last_error_.clear();
    if (active_) {
        const int destroy_result = destroy();
        if (destroy_result != 0) return destroy_result;
    }
    interpreter_.reset();
    resetLoadedState();
    if (map_file_name.empty()) return fail("map file name cannot be empty");
    if (script_directory_.empty()) return fail("script directory is not set");
    const std::string file_name = scriptFileNameForMap(map_file_name);
    if (file_name.empty()) return fail("invalid map file name '" + map_file_name + "'");

    const std::filesystem::path script_path =
        std::filesystem::u8path(script_directory_) / std::filesystem::u8path(file_name);
    if (interpreter_.addSearchPath(script_directory_) != 0) {
        last_error_ = interpreter_.lastError();
        interpreter_.reset();
        return -1;
    }
    // script/classes 下的自定义脚本类也可被地图脚本 import。
    interpreter_.addSearchPath((std::filesystem::u8path(script_directory_) / "classes").u8string());
    // 预加载项目脚本类文件：即使地图没有专属脚本，也需要脚本类可用于 Actor 生命周期与地图脚本。
    const std::filesystem::path classes_dir = std::filesystem::u8path(script_directory_) / "classes";
    std::error_code classes_ec;
    if (std::filesystem::is_directory(classes_dir, classes_ec)) {
        std::vector<std::filesystem::path> class_files;
        for (std::filesystem::directory_iterator it(
                 classes_dir, std::filesystem::directory_options::skip_permission_denied, classes_ec),
             end;
             !classes_ec && it != end; it.increment(classes_ec)) {
            std::error_code file_ec;
            if (it->is_regular_file(file_ec) && it->path().extension().u8string() == ".pdscript") {
                class_files.push_back(it->path());
            }
        }
        std::sort(class_files.begin(), class_files.end());
        for (const std::filesystem::path& class_file : class_files) {
            if (interpreter_.loadFile(class_file.u8string()) != 0) {
                const std::string message = interpreter_.lastError();
                if (message.find("already loaded") == std::string::npos) {
                    LOG_FILE_WARN("script class preload '{}': {}", class_file.u8string(), message);
                }
            }
        }
    }
    std::error_code ec;
    const bool exists = std::filesystem::exists(script_path, ec);
    if (!exists) {
        map_file_name_ = map_file_name;
        return 0;
    }
    if (ec || !std::filesystem::is_regular_file(script_path, ec)) {
        return fail("cannot access map script '" + script_path.u8string() + "'");
    }
    const std::string expected_package =
        normalizeScriptPackageName(std::filesystem::u8path(map_file_name).stem().u8string());
    if (interpreter_.loadFile(script_path.u8string()) != 0) {
        last_error_ = interpreter_.lastError();
        interpreter_.reset();
        return -1;
    }
    if (interpreter_.packageName() != expected_package) {
        last_error_ = "map script package must be '" + expected_package + "' (got '" +
                      interpreter_.packageName() + "')";
        interpreter_.reset();
        resetLoadedState();
        return -1;
    }
    map_file_name_ = map_file_name;
    script_path_ = script_path.u8string();
    active_ = true;
    initialized_ = false;
    started_ = false;
    return 0;
}

int MapScript::initMap() {
    last_error_.clear();
    if (!active_ || paused_) return 0;
    if (initialized_) return 0;
    if (runHook("initMap") != 0) {
        last_error_ = interpreter_.lastError();
        return -1;
    }
    initialized_ = true;
    return 0;
}

int MapScript::gameStart() {
    last_error_.clear();
    if (!active_ || paused_) return 0;
    if (!initialized_) return fail("gameStart requires initMap to complete first");
    if (started_) return 0;
    if (runHook("gameStart") != 0) {
        last_error_ = interpreter_.lastError();
        return -1;
    }
    started_ = true;
    return 0;
}

int MapScript::destroy() {
    last_error_.clear();
    if (!active_) {
        interpreter_.reset();
        resetLoadedState();
        return 0;
    }
    const bool was_paused = paused_;
    if (was_paused) interpreter_.setPaused(false);
    int result = 0;
    if (interpreter_.hasFunction("destroy")) {
        if (interpreter_.runFunction("destroy", {}, nullptr) != 0) {
            last_error_ = interpreter_.lastError();
            result = -1;
        }
    }
    interpreter_.reset();
    resetLoadedState();
    return result;
}

int MapScript::setPaused(bool paused) {
    paused_ = paused;
    interpreter_.setPaused(paused);
    return 0;
}

int MapScript::startMap(const std::string& map_file_name) {
    last_error_.clear();
    int result = loadForMap(map_file_name);
    if (result != 0) return result;
    result = initMap();
    if (result != 0) return result;
    return gameStart();
}

bool MapScript::hasFunction(const std::string& name) const { return interpreter_.hasFunction(name); }

int MapScript::runHook(const char* hook_name) {
    if (paused_) return 0;
    if (!interpreter_.hasFunction(hook_name)) return 0;
    return interpreter_.runFunction(hook_name, {}, nullptr);
}

int MapScript::fail(const std::string& message) {
    last_error_ = message;
    return -1;
}

void MapScript::resetLoadedState() {
    map_file_name_.clear();
    script_path_.clear();
    active_ = false;
    initialized_ = false;
    started_ = false;
    paused_ = false;
}

std::filesystem::path mapScriptPathFor(const std::filesystem::path& project_dir, const Project& project,
                                       const ProjectMap& map) {
    if (project_dir.empty()) return std::filesystem::path();
    std::string script_resource = map.resource_path;
    if (script_resource.empty()) {
        script_resource = "maps/" + mapFileStemForName(map.name) + ".stgmap";
    }
    const std::string script_dir = project.scriptDirectory().empty() ? std::string("script")
                                                                     : project.scriptDirectory();
    return project_dir / std::filesystem::u8path(script_dir) /
           std::filesystem::u8path(MapScript::scriptFileNameForMap(script_resource));
}

namespace {

std::string scriptStemForResource(const std::string& resource_path) {
    return std::filesystem::u8path(resource_path).stem().u8string();
}

// 判断脚本内容是否为 ensureMapScriptFile 生成的默认模板（用户未编辑过）。
bool isDefaultMapScriptText(const std::string& text) {
    auto has = [&](const char* needle) { return text.find(needle) != std::string::npos; };
    return has("# Generated by PD Creator") && has("void initMap() {") && has("void gameStart() {") &&
           has("void destroy() {");
}

// 重写地图脚本内的 package 声明与 "# Map script for" 注释，使脚本内容跟随新地图名。
// package 由地图资源文件名派生，与 MapScript::loadForMap 的校验一致。
bool rewriteMapScriptHeader(const std::filesystem::path& script_path, const std::string& map_name,
                            const std::string& map_stem) {
    std::ifstream in(script_path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::string text = buffer.str();
    const std::string new_package = normalizeScriptPackageName(map_stem);
    const std::string comment_prefix = "# Map script for \"";
    bool package_rewritten = false;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t line_end = text.find('\n', pos);
        const bool has_newline = line_end != std::string::npos;
        if (!has_newline) line_end = text.size();
        std::string line = text.substr(pos, line_end - pos);
        const size_t first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos) {
            pos = line_end + 1;
            continue;
        }
        if (line[first] == '#') {
            if (line.compare(first, comment_prefix.size(), comment_prefix) == 0) {
                const std::string replacement =
                    "# Map script for \"" + map_name + "\"" + (has_newline ? "\n" : "");
                text.replace(pos, line_end - pos + (has_newline ? 1 : 0), replacement);
                line_end = pos + replacement.size() - (has_newline ? 1 : 0);
            }
            pos = line_end + 1;
            continue;
        }
        if (line.compare(first, 8, "package ") == 0) {
            const std::string replacement = line.substr(0, first) + "package " + new_package + ";" +
                                            (has_newline ? "\n" : "");
            text.replace(pos, line_end - pos + (has_newline ? 1 : 0), replacement);
            line_end = pos + replacement.size() - (has_newline ? 1 : 0);
            package_rewritten = true;
        }
        break;
    }
    if (!package_rewritten) return false;
    std::ofstream out(script_path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out << text;
    return out.good();
}

std::string mapStemOf(const ProjectMap& map) {
    std::string resource = map.resource_path;
    if (resource.empty()) resource = "maps/" + mapFileStemForName(map.name) + ".stgmap";
    return scriptStemForResource(resource);
}

}  // namespace

bool ensureMapScriptFile(const std::filesystem::path& project_dir, const Project& project, const ProjectMap& map,
                         std::string* error) {
    const std::filesystem::path script_path = mapScriptPathFor(project_dir, project, map);
    if (script_path.empty()) return true;
    std::error_code ec;
    if (std::filesystem::is_regular_file(script_path, ec)) return true;
    std::filesystem::create_directories(script_path.parent_path(), ec);
    if (ec) {
        if (error) *error = "cannot create script directory: " + ec.message();
        return false;
    }
    std::ofstream out(script_path, std::ios::binary);
    if (!out.is_open()) {
        if (error) *error = "cannot write map script: " + script_path.u8string();
        return false;
    }
    // package 必须与地图资源文件名派生的包名一致（MapScript::loadForMap 的校验规则）。
    const std::string stem = mapStemOf(map);
    out << "# Generated by PD Creator\n";
    out << "# Map script for \"" << map.name << "\"\n\n";
    out << "package " << normalizeScriptPackageName(stem) << ";\n\n";
    out << "void initMap() {\n}\n\n";
    out << "void gameStart() {\n}\n\n";
    out << "void destroy() {\n}\n";
    if (!out.good()) {
        if (error) *error = "failed to write map script: " + script_path.u8string();
        return false;
    }
    return true;
}

void removeMapScriptFile(const std::filesystem::path& project_dir, const Project& project, const ProjectMap& map) {
    const std::filesystem::path script_path = mapScriptPathFor(project_dir, project, map);
    if (script_path.empty()) return;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(script_path, ec)) return;
    if (!std::filesystem::remove(script_path, ec) || ec) {
        LOG_FILE_WARN("failed to remove map script '{}': {}", script_path.u8string(), ec.message());
        return;
    }
    LOG_FILE_INFO("removed map script: {}", script_path.u8string());
}

bool renameMapScriptFile(const std::filesystem::path& project_dir, const Project& project, const ProjectMap& old_map,
                         const ProjectMap& new_map) {
    const std::filesystem::path old_path = mapScriptPathFor(project_dir, project, old_map);
    const std::filesystem::path new_path = mapScriptPathFor(project_dir, project, new_map);
    if (old_path.empty() || new_path.empty()) return true;
    const std::string new_stem = mapStemOf(new_map);
    if (old_path.lexically_normal() == new_path.lexically_normal()) {
        return rewriteMapScriptHeader(new_path, new_map.name, new_stem);
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(old_path, ec)) {
        // 旧脚本不存在（用户已删除或从未生成）：保存时由 ensureMapScriptFile 补齐新脚本。
        return true;
    }
    std::filesystem::create_directories(new_path.parent_path(), ec);
    if (ec) {
        LOG_FILE_WARN("failed to create script directory for map script '{}': {}", new_path.u8string(), ec.message());
        return false;
    }
    // 目标位置已有同名脚本：如果是旧版本"另建"出的默认模板（用户未编辑），用绑定脚本（旧脚本）替换；
    // 如果新脚本已被用户编辑过则保留新脚本，只清理残留的旧脚本。
    if (std::filesystem::is_regular_file(new_path, ec)) {
        std::string new_text;
        {
            std::ifstream in(new_path, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            new_text = buffer.str();
        }
        if (!isDefaultMapScriptText(new_text)) {
            std::filesystem::remove(old_path, ec);
            if (ec) {
                LOG_FILE_WARN("failed to remove stale map script '{}': {}", old_path.u8string(), ec.message());
            }
            LOG_FILE_INFO("kept edited map script '{}', removed stale '{}'", new_path.u8string(), old_path.u8string());
            return true;
        }
        std::filesystem::remove(new_path, ec);
        if (ec) {
            LOG_FILE_WARN("failed to replace existing map script '{}': {}", new_path.u8string(), ec.message());
            return false;
        }
    }
    std::filesystem::rename(old_path, new_path, ec);
    if (ec) {
        LOG_FILE_WARN("failed to rename map script '{}' -> '{}': {}", old_path.u8string(), new_path.u8string(),
                      ec.message());
        return false;
    }
    if (!rewriteMapScriptHeader(new_path, new_map.name, new_stem)) {
        LOG_FILE_WARN("map script '{}' renamed but package header could not be updated", new_path.u8string());
    }
    LOG_FILE_INFO("renamed map script: {} -> {}", old_path.u8string(), new_path.u8string());
    return true;
}

}  // namespace core
}  // namespace cec
