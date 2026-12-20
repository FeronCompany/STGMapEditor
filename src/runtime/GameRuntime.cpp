#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "diagnostics/Log.h"
#include "editor/ProjectModule.h"
#include "math/AxisMode.h"
#include "platform/Window.h"
#include "render/Camera.h"
#include "render/GraphicsSettings.h"
#include "render/Rasterizer.h"
#include "render/SceneRenderer.h"
#include "scene/ActorClasses.h"
#include "scene/Project.h"
#include "scene/World.h"
#include "script/MapScript.h"
#include "ui/Ui.h"
#include "ui/UiRenderer.h"
#include "ui/UiStyle.h"

using namespace cec;

namespace detail_runtime {

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

struct RuntimeConfig {
    std::string name = "Project";
    std::string title;
    std::string data_dir = "data";
    std::string script_dir = "script";
    std::string runtime_module;
    std::string map_path;
    std::string axis_mode = "z_up";
};

bool loadRuntimeConfig(const std::filesystem::path& path, RuntimeConfig* out) {
    if (!out) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    std::string line;
    while (std::getline(in, line)) {
        const std::string trimmed = trimText(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;
        const size_t split = trimmed.find_first_of(" \t");
        if (split == std::string::npos) continue;
        const std::string key = trimmed.substr(0, split);
        std::string value = trimText(trimmed.substr(split));
        if (!value.empty() && value.front() == '"' && value.back() == '"' && value.size() >= 2) {
            std::istringstream row(value);
            std::string parsed;
            if (row >> std::quoted(parsed)) value = parsed;
        }
        if (key == "name") out->name = value;
        else if (key == "title") out->title = value;
        else if (key == "data") out->data_dir = value;
        else if (key == "script") out->script_dir = value;
        else if (key == "runtime_module") out->runtime_module = value;
        else if (key == "map") out->map_path = value;
        else if (key == "axis_mode") out->axis_mode = value;
    }
    return !out->map_path.empty();
}

bool parseCoordinate(const std::string& text, core::Vec3* out) {
    std::string normalized = text;
    for (char& c : normalized) {
        if (c == ',' || c == ';') c = ' ';
    }
    std::istringstream in(normalized);
    float x = 0.0f, y = 0.0f, z = 0.0f;
    if (!(in >> x >> y >> z)) return false;
    std::string extra;
    if (in >> extra) return false;
    *out = core::Vec3(x, y, z);
    return true;
}

int nativeMoveActorSimple(core::World& world, core::AxisMode axis_mode, core::ScriptCallContext& context) {
    const std::vector<core::ScriptValue>& args = context.arguments;
    if (args.size() < 3) return context.fail("MoveActorSimple expects at least 3 arguments");
    const size_t prefix_count = args.size() - 2;
    if (!args[args.size() - 2].isNumber()) return context.fail("MoveActorSimple speed must be a number");
    const float speed = static_cast<float>(args[args.size() - 2].asDouble());
    if (!std::isfinite(speed) || speed < 0.0f) return context.fail("MoveActorSimple speed must be >= 0");
    const bool stop_on_obstacle = args[args.size() - 1].asBool();

    auto findActorBySelector = [&world](const core::ScriptValue& selector) -> core::Actor* {
        if (selector.isString()) {
            for (const std::shared_ptr<core::Actor>& actor : world.actors()) {
                if (actor && actor->name() == selector.asString()) return actor.get();
            }
            return nullptr;
        }
        if (selector.isNumber()) return world.findActor(static_cast<int>(selector.asInt()));
        return nullptr;
    };
    auto defaultActor = [&world]() -> core::Actor* {
        for (const std::shared_ptr<core::Actor>& actor : world.actors()) {
            if (actor) return actor.get();
        }
        return nullptr;
    };

    core::Vec3 target;
    core::Actor* actor = nullptr;
    if (prefix_count == 1) {
        if (!args[0].isString() || !parseCoordinate(args[0].asString(), &target)) {
            return context.fail("MoveActorSimple target coordinate must be a 'x,y,z' string");
        }
        actor = defaultActor();
    } else if (prefix_count == 2) {
        if (!args[0].isString() || !parseCoordinate(args[0].asString(), &target)) {
            return context.fail("MoveActorSimple target coordinate must be a 'x,y,z' string");
        }
        actor = findActorBySelector(args[1]);
    } else if (prefix_count == 3) {
        if (!args[0].isNumber() || !args[1].isNumber() || !args[2].isNumber()) {
            return context.fail("MoveActorSimple coordinate components must be numbers");
        }
        target = core::Vec3(static_cast<float>(args[0].asDouble()), static_cast<float>(args[1].asDouble()),
                            static_cast<float>(args[2].asDouble()));
        actor = defaultActor();
    } else if (prefix_count == 4) {
        actor = findActorBySelector(args[0]);
        if (!actor) return context.fail("MoveActorSimple actor not found");
        if (!args[1].isNumber() || !args[2].isNumber() || !args[3].isNumber()) {
            return context.fail("MoveActorSimple coordinate components must be numbers");
        }
        target = core::Vec3(static_cast<float>(args[1].asDouble()), static_cast<float>(args[2].asDouble()),
                            static_cast<float>(args[3].asDouble()));
    } else {
        return context.fail("MoveActorSimple argument count is invalid");
    }
    if (!actor) return context.fail("MoveActorSimple has no actor to move");
    target = core::axisVectorToInternal(axis_mode, target);
    if (world.moveActorSimple(actor->id(), target, speed, stop_on_obstacle) != 0) {
        return context.fail("MoveActorSimple failed to start movement");
    }
    context.result = core::ScriptValue(true);
    return 0;
}

struct RuntimeLogEntry {
    std::string text;
    core::LogLevel level = core::LogLevel::Info;
    std::chrono::steady_clock::time_point expiry;
};

core::Rgba logColor(core::LogLevel level) {
    static const core::Vec3 kColors[4] = {
        core::Vec3(146.0f / 255.0f, 166.0f / 255.0f, 190.0f / 255.0f),
        core::Vec3(112.0f / 255.0f, 214.0f / 255.0f, 255.0f / 255.0f),
        core::Vec3(255.0f / 255.0f, 204.0f / 255.0f, 102.0f / 255.0f),
        core::Vec3(255.0f / 255.0f, 104.0f / 255.0f, 104.0f / 255.0f),
    };
    const int index = std::clamp(static_cast<int>(level), 0, 3);
    return core::toRgba(kColors[index]);
}

struct BoundScriptActor {
    core::Actor* actor = nullptr;
    core::ScriptValue instance;
};

void pushScreenLog(std::vector<RuntimeLogEntry>& logs, core::LogLevel level, const std::string& text) {
    RuntimeLogEntry entry;
    entry.text = text;
    entry.level = level;
    entry.expiry = std::chrono::steady_clock::now() + std::chrono::milliseconds(3000);
    logs.push_back(std::move(entry));
    if (logs.size() > 8) logs.erase(logs.begin());
}

void bindScriptActors(core::World& world, core::ScriptInterpreter& interpreter,
                      std::vector<BoundScriptActor>& out) {
    out.clear();
    for (const std::shared_ptr<core::Actor>& actor : world.actors()) {
        if (!actor) continue;
        const std::string class_name = actor->scriptClassName();
        if (class_name.empty()) continue;
        if (!interpreter.hasClass(class_name)) {
            LOG_FILE_WARN("runtime: script class '{}' not loaded for actor '{}'", class_name, actor->name());
            continue;
        }
        core::ScriptValue instance;
        if (interpreter.createClassInstance(class_name, actor.get(), "Actor", &instance) != 0) {
            LOG_FILE_ERROR("runtime: script class '{}' bind failed: {}", class_name, interpreter.lastError());
            continue;
        }
        out.push_back(BoundScriptActor{actor.get(), instance});
        if (actor->components().empty() && interpreter.callClassMethod(instance, "init") != 0) {
            LOG_FILE_ERROR("runtime: script class '{}' init failed: {}", class_name, interpreter.lastError());
        }
    }
}

void callActorHook(core::ScriptInterpreter& interpreter, const std::vector<BoundScriptActor>& actors,
                   const char* hook_name) {
    if (!hook_name) return;
    for (const BoundScriptActor& entry : actors) {
        if (!entry.instance.isObject()) continue;
        if (interpreter.callClassMethod(entry.instance, hook_name) != 0) {
            LOG_FILE_ERROR("runtime: script actor hook '{}' failed: {}", hook_name, interpreter.lastError());
        }
    }
}

std::shared_ptr<core::Actor> createActorForType(const std::string& type_key) {
    core::ensureBuiltinActorClasses();
    if (core::findActorClass(type_key)) {
        if (std::shared_ptr<core::Actor> actor = core::createDefaultActorForClass(type_key)) return actor;
    }
    return std::make_shared<core::Actor>();
}

int runGameRuntime() {
    wchar_t module_path[MAX_PATH] = {};
    const DWORD module_length = GetModuleFileNameW(nullptr, module_path, MAX_PATH);
    if (module_length == 0 || module_length >= MAX_PATH) return 1;
    const std::filesystem::path exe_path(module_path);
    const std::filesystem::path exe_dir = exe_path.parent_path();
    core::Logger::instance().setLogFile((exe_dir / L"runtime_log.txt").u8string());

    RuntimeConfig config;
    if (!loadRuntimeConfig(exe_dir / L"runtime_config.txt", &config)) {
        LOG_FILE_ERROR("runtime: runtime_config.txt not found or invalid");
        return 1;
    }
    const std::string window_title =
        config.title.empty() ? (config.name.empty() ? std::string("PD Creator Runtime") : config.name) : config.title;

    core::Project project;
    project.setName(config.name);
    project.setResourceDirectory(config.data_dir);
    project.setScriptDirectory(config.script_dir);
    project.setRuntimeModule(config.runtime_module);
    project.setAxisMode(core::axisModeFromKey(config.axis_mode));

    editor::ProjectModule project_module;
    std::string module_error;
    if (!config.runtime_module.empty() && !project_module.load(exe_dir, project, &module_error)) {
        LOG_FILE_WARN("runtime: project module load failed: {}", module_error);
    }
    std::string script_error;
    if (!editor::loadProjectScriptClasses(exe_dir, project, &script_error) && !script_error.empty()) {
        LOG_FILE_WARN("runtime: script classes load warning: {}", script_error);
    }

    const std::filesystem::path data_root = exe_dir / std::filesystem::u8path(config.data_dir);
    const std::filesystem::path map_file = data_root / std::filesystem::u8path(config.map_path);
    std::string map_text;
    {
        std::ifstream in(map_file, std::ios::binary);
        if (!in.is_open()) {
            LOG_FILE_ERROR("runtime: cannot open map '{}'", map_file.u8string());
            project_module.unload();
            editor::clearProjectScriptClasses();
            return 1;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        map_text = buffer.str();
    }

    core::World world;
    if (world.init(128, 128, 4.0f) != 0) {
        project_module.unload();
        editor::clearProjectScriptClasses();
        return 1;
    }
    world.setActorFactory([](const std::string& type_key) { return createActorForType(type_key); });
    if (world.loadSceneFromString(map_text) != 0) {
        LOG_FILE_ERROR("runtime: failed to load scene '{}'", map_file.u8string());
        project_module.unload();
        editor::clearProjectScriptClasses();
        return 1;
    }

    constexpr int kWidth = 1280;
    constexpr int kHeight = 720;
    core::Win32Window window;
    if (window.init(window_title.c_str(), kWidth, kHeight) != 0) {
        LOG_FILE_ERROR("runtime: failed to create window");
        project_module.unload();
        editor::clearProjectScriptClasses();
        return 1;
    }
    window.setVSync(true);

    core::FrameBuffer frame;
    frame.resize(kWidth, kHeight);
    core::Rasterizer rasterizer;
    core::Ui ui;
    ui.init();
    core::UiStyle style = core::defaultUiStyle();
    core::UiRenderer ui_renderer;
    if (window.backbufferView() && ui_renderer.init(window.d3dDevice(), window.d3dContext())) {
        ui.setGpuRenderer(&ui_renderer);
        window.setUiOverlay(&ui_renderer);
    }

    core::OrbitCamera camera;
    camera.target = core::Vec3(0.0f, 20.0f, 0.0f);
    camera.distance = 305.0f;
    camera.yaw = -2.35f;
    camera.pitch = 0.34f;
    camera.fov_y_deg = 52.0f;
    camera.setViewport(kWidth, kHeight);

    std::vector<RuntimeLogEntry> screen_logs;
    core::MapScript map_script;
    std::vector<BoundScriptActor> bound_actors;
    const std::filesystem::path script_dir = exe_dir / std::filesystem::u8path(config.script_dir);
    map_script.interpreter().setScreenLogCallback(
        [&screen_logs](core::LogLevel level, const std::string& text) { pushScreenLog(screen_logs, level, text); });
    map_script.setScriptDirectory(script_dir.u8string());
    map_script.interpreter().registerNative("moveActorSimple", [&world, &project](core::ScriptCallContext& context) {
        return nativeMoveActorSimple(world, project.axisMode(), context);
    });
    map_script.interpreter().registerNative("applyImpulse", [&world, &project](core::ScriptCallContext& context) {
        return editor::scriptApplyImpulse(world, project.axisMode(), context);
    });
    map_script.interpreter().registerNative("applyImpulseWithDirection",
                                            [&world, &project](core::ScriptCallContext& context) {
                                                return editor::scriptApplyImpulseWithDirection(
                                                    world, project.axisMode(), context);
                                            });
    if (map_script.loadForMap(config.map_path) != 0) {
        LOG_FILE_WARN("runtime: map script load warning: {}", map_script.lastError());
    }
    bindScriptActors(world, map_script.interpreter(), bound_actors);
    if (map_script.initMap() != 0) {
        LOG_FILE_ERROR("runtime: initMap failed: {}", map_script.lastError());
    } else if (map_script.gameStart() != 0) {
        LOG_FILE_ERROR("runtime: gameStart failed: {}", map_script.lastError());
    }
    callActorHook(map_script.interpreter(), bound_actors, "onGameStart");

    core::InputState input;
    core::RenderSettings render_settings;
    render_settings.regions = true;
    render_settings.graphics = core::GraphicsSettings();
    render_settings.graphics.normalize();

    while (window.pump(&input)) {
        const float dt = std::clamp(input.delta_time, 0.0f, 0.1f);
        world.update(dt);
        if (world.probes.baking) world.probes.advance(world, 2);

        const int pw = std::max(1, window.width());
        const int ph = std::max(1, window.height());
        if (frame.width != pw || frame.height != ph) frame.resize(pw, ph);
        camera.setViewport(pw, ph);

        if (ui.usingGpu() && !window.backbufferView()) {
            ui.setGpuRenderer(nullptr);
            window.setUiOverlay(nullptr);
            ui_renderer.shutdown();
        }
        core::RenderOutput output{ui.usingGpu() ? window.backbufferView() : nullptr};
        core::RenderView view{camera, rasterizer, frame, camera.target, output};
        core::SceneRenderResult result = core::SceneRenderer::render(world, view, render_settings);
        if (!result.direct && !rasterizer.copyGpuCanvasTo(window.surface(), pw, ph, 0, 0)) {
            if (result.effective.aa != core::AntiAliasing::Off) frame.applyAntiAlias();
            frame.resolveToBgra(window.surface(), pw, ph, 0, 0);
        }

        const auto now = std::chrono::steady_clock::now();
        screen_logs.erase(std::remove_if(screen_logs.begin(), screen_logs.end(),
                                         [&now](const RuntimeLogEntry& entry) { return entry.expiry <= now; }),
                          screen_logs.end());
        if (ui.usingGpu() || !screen_logs.empty()) {
            ui.setStyle(&style);
            ui.beginFrame(window.surface(), pw, ph, input, window.deviceContext());
            int log_y = 12;
            for (const RuntimeLogEntry& entry : screen_logs) {
                const core::Rgba color = logColor(entry.level);
                const int text_w = ui.textWidth(entry.text.c_str(), 14);
                ui.fill(12, log_y, text_w + 24, 26, style.canvas_badge_bg);
                ui.fill(12, log_y, 3, 26, color);
                ui.text(24, log_y + 4, entry.text.c_str(), color, 14);
                log_y += 28;
            }
            ui.endFrame();
        }
        if (!window.present(result.direct)) break;
    }

    core::ScriptInterpreter& interpreter = map_script.interpreter();
    for (const BoundScriptActor& entry : bound_actors) {
        if (!entry.instance.isObject()) continue;
        if (interpreter.callClassMethod(entry.instance, "destroy") != 0) {
            LOG_FILE_ERROR("runtime: script actor destroy failed: {}", interpreter.lastError());
        }
    }
    bound_actors.clear();
    if (map_script.destroy() != 0) {
        LOG_FILE_ERROR("runtime: map script destroy failed: {}", map_script.lastError());
    }
    ui.setGpuRenderer(nullptr);
    window.setUiOverlay(nullptr);
    ui_renderer.shutdown();
    ui.destroy();
    window.destroy();
    project_module.unload();
    editor::clearProjectScriptClasses();
    return 0;
}

}  // namespace detail_runtime

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    return detail_runtime::runGameRuntime();
}
