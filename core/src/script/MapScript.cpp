#include "script/MapScript.h"

#include <filesystem>
#include <system_error>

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
    std::error_code ec;
    const bool exists = std::filesystem::exists(script_path, ec);
    if (!exists) {
        map_file_name_ = map_file_name;
        return 0;
    }
    if (ec || !std::filesystem::is_regular_file(script_path, ec)) {
        return fail("cannot access map script '" + script_path.u8string() + "'");
    }
    if (interpreter_.addSearchPath(script_directory_) != 0) {
        last_error_ = interpreter_.lastError();
        interpreter_.reset();
        return -1;
    }
    if (interpreter_.loadFile(script_path.u8string()) != 0) {
        last_error_ = interpreter_.lastError();
        interpreter_.reset();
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

}  // namespace core
}  // namespace cec
