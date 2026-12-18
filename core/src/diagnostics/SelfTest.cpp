#include "diagnostics/SelfTest.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <vector>

#include "concurrency/Timer.h"
#include "diagnostics/Log.h"
#include "scene/Project.h"
#include "scene/World.h"
#include "script/MapScript.h"
#include "script/ScriptInterpreter.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {

namespace detail_selftest {

int g_failures = 0;

void check(bool condition, const char* what) {
    if (condition) {
        std::printf("[ ok ] %s\n", what);
    } else {
        std::printf("[FAIL] %s\n", what);
        ++g_failures;
    }
}

float maxHeight(const std::vector<float>& heights) {
    float best = -1e30f;
    for (float h : heights) best = std::max(best, h);
    return best;
}

class TestActor : public Actor {
public:
    const char* typeKey() const override { return "test_actor"; }
    std::shared_ptr<Actor> clone() const override {
        std::shared_ptr<TestActor> copy = std::make_shared<TestActor>();
        copyBaseInto(*copy);
        copy->tag = tag;
        return copy;
    }

    int tag = 0;
};

}  // namespace detail_selftest
using namespace detail_selftest;

int runCoreSelfTest() {
    g_failures = 0;

    World world;
    check(world.init(64, 64, 4.0f) == 0, "world init");
    check(world.buildDemoScene(42) == 0, "demo scene build");

    // --- terrain raycast ---------------------------------------------------
    {
        Ray ray;
        ray.origin = Vec3(0.0f, 400.0f, 0.0f);
        ray.dir = Vec3(0.0f, -1.0f, 0.0f);
        Vec3 hit;
        bool found = world.terrain().raycast(ray, &hit);
        check(found, "raycast hits terrain");
        if (found) {
            float expected = world.terrain().worldHeight(hit.x, hit.z);
            check(std::fabs(hit.y - expected) < 0.5f, "raycast hit height matches height field");
        }
    }

    // --- terrain sculpt -----------------------------------------------------
    {
        float before = world.terrain().worldHeight(20.0f, 20.0f);
        int changed = world.terrain().sculpt(Vec3(20.0f, 0.0f, 20.0f), 24.0f, 25.0f, SculptMode::Raise, 0.0f);
        float after = world.terrain().worldHeight(20.0f, 20.0f);
        check(changed > 0, "sculpt modified vertices");
        check(after > before + 5.0f, "raise brush lifted the terrain");
        check(maxHeight(world.terrain().heights()) >= after - 1e-3f, "heights still consistent");
    }

    // --- region painting ----------------------------------------------------
    {
        int region_id = world.regions().createRegionAuto("Test_Region");
        check(region_id > 0, "region created");
        int painted = world.regions().paintWorld(world.terrain(), Vec3(-40.0f, 0.0f, 40.0f), 30.0f, region_id);
        check(painted > 0, "region paint changed cells");
        check(world.regions().cellCount(region_id) == painted, "painted cell count matches");
        check(world.regions().areaOf(world.terrain(), region_id) > 0.0f, "region area computed");
    }

    // --- actors -------------------------------------------------------------
    {
        size_t count_before = world.actors().size();
        Actor& obj = world.spawnPrimitive(PrimitiveKind::Sphere, Vec3(10.0f, 12.0f, 10.0f));
        int new_id = obj.id();
        check(world.actors().size() == count_before + 1, "actor added");
        check(world.findActor(new_id) != nullptr, "actor can be looked up");
        const StaticMeshComponent* mesh_component = obj.getComponent<StaticMeshComponent>();
        check(mesh_component != nullptr && mesh_component->mesh() == PrimitiveKind::Sphere,
              "static mesh component attached with primitive mesh");

        Aabb box = world.objectBounds(*world.findActor(new_id));
        check(box.valid(), "actor bounds valid");
        check(box.max.y > box.min.y, "actor bounds have volume");

        Mesh mesh = world.objectMesh(*world.findActor(new_id));
        check(!mesh.empty(), "actor mesh generated");

        std::vector<std::shared_ptr<Actor>> snapshot = world.cloneActors();
        check(!snapshot.empty() && snapshot.back().get() != world.actors().back().get(),
              "actor clone produces independent copy");

        TestActor derived;
        derived.tag = 9;
        std::shared_ptr<Actor> derived_copy = derived.clone();
        TestActor* typed_copy = dynamic_cast<TestActor*>(derived_copy.get());
        check(typed_copy != nullptr && typed_copy->tag == 9, "derived actor clone keeps derived data");

        // 组件父子关系与设置参数继承
        Actor& hierarchy_actor = world.spawnPrimitive(PrimitiveKind::Sphere, Vec3(-30.0f, 8.0f, 20.0f));
        Component* parent_component = hierarchy_actor.getComponent<StaticMeshComponent>();
        Component* child_component =
            hierarchy_actor.addChildComponent(parent_component, std::make_shared<StaticMeshComponent>());
        const StaticMeshComponent* child_mesh = dynamic_cast<const StaticMeshComponent*>(child_component);
        check(child_mesh != nullptr && child_mesh->mesh() == PrimitiveKind::Sphere,
              "child component inherits parent settings");
        Component* grandchild_component =
            hierarchy_actor.addChildComponent(child_component, std::make_shared<StaticMeshComponent>());
        const StaticMeshComponent* grandchild_mesh = dynamic_cast<const StaticMeshComponent*>(grandchild_component);
        check(grandchild_mesh != nullptr && grandchild_mesh->mesh() == PrimitiveKind::Sphere,
              "grandchild component inherits child settings");
        StaticMeshComponent* parent_mesh = dynamic_cast<StaticMeshComponent*>(parent_component);
        if (parent_mesh) parent_mesh->setMesh(PrimitiveKind::Cylinder);
        check(child_mesh != nullptr && child_mesh->mesh() == PrimitiveKind::Cylinder && grandchild_mesh != nullptr &&
                  grandchild_mesh->mesh() == PrimitiveKind::Cylinder,
              "parent setting change propagates down component tree");
        check(!hierarchy_actor.attachComponent(parent_component, grandchild_component, true),
              "component cycle attachment rejected");
        check(hierarchy_actor.components().size() == 3, "child components stored on actor");

        std::shared_ptr<Actor> hierarchy_clone = hierarchy_actor.clone();
        const std::vector<std::shared_ptr<Component>>& cloned_components = hierarchy_clone->components();
        check(cloned_components.size() == 3 && cloned_components[0].get() != parent_component &&
                  cloned_components[1]->parent() == cloned_components[0].get() &&
                  cloned_components[2]->parent() == cloned_components[1].get(),
              "actor clone preserves component hierarchy");
        StaticMeshComponent* cloned_parent_mesh = dynamic_cast<StaticMeshComponent*>(cloned_components[0].get());
        if (cloned_parent_mesh) cloned_parent_mesh->setMesh(PrimitiveKind::Cone);
        const StaticMeshComponent* cloned_child_mesh =
            dynamic_cast<const StaticMeshComponent*>(cloned_components[1].get());
        check(child_mesh != nullptr && child_mesh->mesh() == PrimitiveKind::Cylinder && cloned_child_mesh != nullptr &&
                  cloned_child_mesh->mesh() == PrimitiveKind::Cone,
              "cloned component hierarchy is independent of original");

        Actor temp_actor;
        std::shared_ptr<Component> temp_parent_owner = std::make_shared<StaticMeshComponent>(PrimitiveKind::Cube);
        Component* temp_parent = temp_actor.addComponent(temp_parent_owner);
        temp_actor.addChildComponent(temp_parent, std::make_shared<StaticMeshComponent>());
        check(temp_actor.components().size() == 2, "child component attached to temporary actor");
        check(temp_actor.removeComponent(temp_parent) && temp_actor.components().empty(),
              "removing parent component removes subtree");
        check(temp_parent->owner() == nullptr && temp_parent->parent() == nullptr &&
                  temp_parent->children().empty(),
              "removed component ownership and links cleared");

        world.removeActor(new_id);
        check(world.actors().size() == count_before + 1, "actor removed");
    }

    // --- save / load round trip --------------------------------------------
    {
        const std::string path = "selftest_scene.stgmap";
        world.addLight(LightType::Point, Vec3(5.0f, 20.0f, 5.0f));
        Light& spot_light = world.addLight(LightType::Spot, Vec3(1.0f, 22.0f, 3.0f));
        spot_light.direction = Vec3(0.0f, 0.0f, -1.0f);
        spot_light.cone_angle = 42.0f;
        spot_light.attenuation = 1.25f;
        spot_light.cast_shadows = false;
        spot_light.shadow_priority = 3.25f;
        Light& dir_light = world.addLight(LightType::Directional, Vec3(4.0f, 24.0f, 6.0f));
        dir_light.attenuation = 0.75f;
        check(world.saveScene(path) == 0, "scene saved");

        World loaded;
        loaded.init(8, 8, 1.0f);
        check(loaded.loadScene(path) == 0, "scene loaded");
        check(loaded.terrain().cellsX() == world.terrain().cellsX(), "terrain size restored");
        check(loaded.actors().size() == world.actors().size(), "actor count restored");
        check(loaded.regions().regions().size() == world.regions().regions().size(), "region definitions restored");
        check(loaded.regions().cellCount(1) == world.regions().cellCount(1), "region cells restored");
        check(loaded.lights().size() == world.lights().size(), "lights restored");
        check(!loaded.actors().empty() && loaded.actors().front()->name() == world.actors().front()->name(),
              "actor names restored");
        bool mesh_kinds_ok = loaded.actors().size() == world.actors().size();
        for (size_t i = 0; mesh_kinds_ok && i < loaded.actors().size(); ++i) {
            const StaticMeshComponent* a = loaded.actors()[i]->getComponent<StaticMeshComponent>();
            const StaticMeshComponent* b = world.actors()[i]->getComponent<StaticMeshComponent>();
            mesh_kinds_ok = a != nullptr && b != nullptr && a->mesh() == b->mesh();
        }
        check(mesh_kinds_ok, "actor static mesh components restored");
        bool hierarchy_ok = false;
        for (const std::shared_ptr<Actor>& actor : loaded.actors()) {
            if (actor->components().size() != 3) continue;
            const std::vector<std::shared_ptr<Component>>& entries = actor->components();
            const StaticMeshComponent* root_entry = dynamic_cast<const StaticMeshComponent*>(entries[0].get());
            const StaticMeshComponent* child_entry = dynamic_cast<const StaticMeshComponent*>(entries[1].get());
            const StaticMeshComponent* grandchild_entry = dynamic_cast<const StaticMeshComponent*>(entries[2].get());
            hierarchy_ok = root_entry != nullptr && child_entry != nullptr && grandchild_entry != nullptr &&
                           root_entry->mesh() == PrimitiveKind::Cylinder &&
                           child_entry->mesh() == PrimitiveKind::Cylinder &&
                           grandchild_entry->mesh() == PrimitiveKind::Cylinder &&
                           entries[1]->parent() == entries[0].get() &&
                           entries[2]->parent() == entries[1].get() && entries[0]->children().size() == 1 &&
                           entries[1]->children().size() == 1;
        }
        check(hierarchy_ok, "component hierarchy and settings restored");
        check(!loaded.lights().empty() && loaded.lights().front().name == world.lights().front().name,
              "light names restored");
        bool light_params_ok = loaded.lights().size() == world.lights().size();
        for (size_t i = 0; light_params_ok && i < loaded.lights().size(); ++i) {
            const Light& a = loaded.lights()[i];
            const Light& b = world.lights()[i];
            light_params_ok = a.type == b.type && a.cast_shadows == b.cast_shadows &&
                              std::fabs(a.shadow_priority - b.shadow_priority) < 0.01f && a.runtime_id != b.runtime_id &&
                              std::fabs(a.cone_angle - b.cone_angle) < 0.01f &&
                              std::fabs(a.attenuation - b.attenuation) < 0.01f &&
                              std::fabs(a.direction.z - b.direction.z) < 0.01f;
        }
        check(light_params_ok, "light types and parameters restored");

        float diff = 0.0f;
        for (size_t i = 0; i < loaded.terrain().heights().size() && i < world.terrain().heights().size(); ++i) {
            diff = std::max(diff, std::fabs(loaded.terrain().heights()[i] - world.terrain().heights()[i]));
        }
        check(diff < 0.01f, "heights restored within tolerance");

        // v12 灯光记录在带引号的名称后结束，没有投影属性。
        std::string legacy = world.saveSceneToString();
        legacy.replace(0, legacy.find('\n'), "cec_scene 12");
        legacy.resize(legacy.rfind("\nlights ") + 1);
        legacy += "lights 1\nspot 0 9 2 0 -1 0 1 1 1 2 40 30 2 \"Old lamp\"\n";
        const auto generation = loaded.sceneGeneration();
        check(loaded.loadSceneFromString(legacy) == 0 && loaded.lights().size() == 1 &&
              loaded.lights().front().name == "Old lamp" && loaded.lights().front().cast_shadows &&
              loaded.lights().front().shadow_priority == 1.0f && loaded.sceneGeneration() != generation,
              "v12 light defaults and new scene generation");
    }

    // --- legacy v5 scene compatibility --------------------------------------
    {
        World legacy;
        legacy.init(8, 8, 1.0f);
        std::ostringstream text;
        text << "cec_scene 5\n";
        text << "grid 8 8 1\n";
        const size_t height_count = 9 * 9;
        text << "heights " << height_count << "\n";
        for (size_t i = 0; i < height_count; ++i) text << "0 ";
        text << "\nregiondefs 1\n0 1 0 0 0 None\ncells 64\n";
        for (int i = 0; i < 64; ++i) text << "0 ";
        text << "\nobjects 1\n";
        text << "7 cylinder 1 2 3 0 0.5 0 2 2 2 0.5 0.5 0.5 \"Old Actor\"\n";
        text << "sun -0.5 -0.7 -0.4 1 1 1 1\n";
        text << "lights 0\n";
        check(legacy.loadSceneFromString(text.str()) == 0, "legacy v5 scene loaded");
        const StaticMeshComponent* legacy_mesh =
            legacy.actors().size() == 1 ? legacy.actors()[0]->getComponent<StaticMeshComponent>() : nullptr;
        check(legacy.actors().size() == 1 && legacy_mesh != nullptr && legacy_mesh->mesh() == PrimitiveKind::Cylinder,
              "legacy v5 objects become actors with static mesh component");
        check(legacy.sky().enabled, "legacy scene with sun gains sky effect");
    }

    // --- project multi-map save / load -------------------------------------
    {
        Project project;
        project.setName("SelfTest Project");
        const std::string map_a = world.saveSceneToString();
        World blank;
        blank.init(16, 16, 2.0f);
        const std::string map_b = blank.saveSceneToString();
        project.addMap("Map A", map_a);
        project.addMap("Map B", map_b);
        project.setActiveMap(1);
        const std::string path = "selftest_project.stgproj";
        check(project.saveToFile(path) == 0, "project saved");
        check(std::filesystem::exists(std::filesystem::u8path("selftest_project_data/maps/map_a.stgmap")),
              "project map resource file written");
        Project loaded;
        check(loaded.loadFromFile(path) == 0, "project loaded");
        check(loaded.name() == "SelfTest Project", "project name restored");
        check(loaded.maps().size() == 2, "project maps restored");
        check(loaded.maps().size() == 2 && loaded.maps()[0].name == "Map A" && loaded.maps()[1].name == "Map B",
              "project map names restored");
        check(loaded.activeMap() == 1, "project active map restored");
        check(loaded.resourceDirectory() == "selftest_project_data", "project resource directory restored");
        check(loaded.maps().size() == 2 && !loaded.maps()[0].resource_path.empty(), "project map resource path stored");
        World reloaded;
        reloaded.init(8, 8, 1.0f);
        check(loaded.maps().size() == 2 && reloaded.loadSceneFromString(loaded.maps()[1].scene_text) == 0,
              "project map scene loads");
        project.maps()[0].name = "Map A Renamed";
        check(project.saveToFile(path) == 0, "renamed project saved");
        check(std::filesystem::exists(std::filesystem::u8path("selftest_project_data/maps/map_a_renamed.stgmap")),
              "renamed map resource file written");
        check(!std::filesystem::exists(std::filesystem::u8path("selftest_project_data/maps/map_a.stgmap")),
              "stale map resource removed after rename");
        Project renamed;
        check(renamed.loadFromFile(path) == 0 && renamed.maps()[0].name == "Map A Renamed",
              "renamed project loaded");
        project.maps()[0].name = "  Boss  Room (2)!! ";
        check(project.saveToFile(path) == 0, "normalized project saved");
        check(std::filesystem::exists(std::filesystem::u8path("selftest_project_data/maps/boss_room_2.stgmap")),
              "map file name normalized to snake case");
        check(!std::filesystem::exists(std::filesystem::u8path("selftest_project_data/maps/map_a_renamed.stgmap")),
              "old normalized file removed after rename");
        project.removeMap(0);
        check(project.saveToFile(path) == 0, "project saved after map removal");
        check(!std::filesystem::exists(std::filesystem::u8path("selftest_project_data/maps/boss_room_2.stgmap")),
              "removed map resource deleted");
        check(std::filesystem::exists(std::filesystem::u8path("selftest_project_data/maps/map_b.stgmap")),
              "remaining map resource kept");
        Project after_remove;
        check(after_remove.loadFromFile(path) == 0 && after_remove.maps().size() == 1,
              "project loaded after map removal");
        std::remove(path.c_str());
        std::error_code cleanup_ec;
        std::filesystem::remove_all(std::filesystem::u8path("selftest_project_data"), cleanup_ec);
    }

    // --- ui node tree lifecycle --------------------------------------------
    {
        UiPanel panel;
        UiLabel* label = static_cast<UiLabel*>(panel.addChild(std::make_unique<UiLabel>("a")));
        UiPanel* sub = static_cast<UiPanel*>(panel.addChild(std::make_unique<UiPanel>()));
        UiButton* button = static_cast<UiButton*>(sub->addChild(std::make_unique<UiButton>("b")));
        check(panel.children().size() == 2 && label->parent() == &panel, "ui add child links parent");
        check(sub->children().size() == 1 && button->parent() == sub, "ui nested child links parent");

        button->requestRemove();
        InputState input;
        panel.update(input, 0.0f);
        check(sub->children().empty(), "ui deferred remove purges child");
        check(panel.children().size() == 2, "ui parent sibling kept after nested removal");

        std::unique_ptr<UiNode> detached = panel.detachChild(label);
        check(detached != nullptr && detached->parent() == nullptr, "ui detach clears parent");
        check(panel.children().size() == 1, "ui detach shrinks children");
        check(panel.removeChild(sub), "ui remove child returns true");
        check(panel.children().empty(), "ui remove child deletes node");
    }

    // --- sky effect round trip ----------------------------------------------
    {
        world.sky().enabled = true;
        world.sky().clouds.size = 1.35f;
        world.sky().clouds.density = 0.7f;
        world.sky().clouds.thickness = 0.4f;
        world.sky().clouds.clarity = 0.8f;
        world.sky().clouds.color = Vec3(0.9f, 0.85f, 0.8f);
        World sky_loaded;
        sky_loaded.init(8, 8, 1.0f);
        check(sky_loaded.loadSceneFromString(world.saveSceneToString()) == 0, "sky scene loaded");
        check(sky_loaded.sky().enabled && sky_loaded.hasSky(), "sky enabled flag restored");
        check(std::fabs(sky_loaded.sky().clouds.size - 1.35f) < 0.01f &&
                  std::fabs(sky_loaded.sky().clouds.density - 0.7f) < 0.01f &&
                  std::fabs(sky_loaded.sky().clouds.thickness - 0.4f) < 0.01f &&
                  std::fabs(sky_loaded.sky().clouds.clarity - 0.8f) < 0.01f &&
                  std::fabs(sky_loaded.sky().clouds.color.x - 0.9f) < 0.01f,
              "cloud parameters restored");
        world.sky().enabled = false;
        World sky_off;
        sky_off.init(8, 8, 1.0f);
        check(sky_off.loadSceneFromString(world.saveSceneToString()) == 0 && !sky_off.sky().enabled,
              "sky removal restored");
    }

    // --- pd script interpreter ---------------------------------------------
    {
        auto writeScript = [](const std::filesystem::path& path, const std::string& text) -> bool {
            std::ofstream out(path, std::ios::binary);
            if (!out.is_open()) return false;
            out << text;
            return out.good();
        };

        ScriptInterpreter script;
        check(script.hasFunction("LOG_SCREEN_INFO") && script.hasFunction("LOG_FILE_INFO"),
              "script builtin log functions registered");

        int fetch_calls = 0;
        std::string fetch_name;
        const int native_registered = script.registerNative("fetchObject", [&](ScriptCallContext& ctx) -> int {
            ++fetch_calls;
            if (ctx.arguments.size() != 1 || !ctx.arguments[0].isString()) {
                return ctx.fail("fetchObject expects one string argument");
            }
            fetch_name = ctx.arguments[0].asString();
            ctx.result = ScriptValue::makeNative(&fetch_calls, "TestObject");
            return 0;
        });
        check(native_registered == 0, "script native function registered");

        const char* basic_source = R"PDS(
# comment line
package basic_demo;

var add(a, b) {
  return a + b;
}

var join_text(a, b) {
  return a + b;
}

var calc() {
  return (1 + 2) * 3 - 4 / 2 + 10 % 3;
}

var logic() {
  return (true && !false) || false;
}

class Counter {
  void set(value) {
    value_ = value;
  }

  var get() {
    return value_;
  }

  var doubled() {
    return value_ * 2;
  }

  var value_ = 5;
}

var base_value = 40;
var joined = join_text("PD", "Script");
var initialized = add(base_value, 2);

var read_base() {
  return base_value;
}

var make_counter() {
  local counter = new Counter;
  counter.set(21);
  return counter.doubled();
}

var local_counter_test() {
  local count = 0;
  count = count + 1;
  return count;
}

var lambda_call_test() {
  local base = 40;
  local add = lambda(a) { return a + base; };
  return add(2);
}

var lambda_immediate_test() {
  return lambda(x) { return x * 3; }(4);
}

var no_return() {
  local x = 1;
}

var use_native() {
  local handle = fetchObject("handle_name");
  return handle;
}

void do_nothing() {
  LOG_SCREEN_DEBUG("joined {}", joined);
}
)PDS";
        check(script.loadSource("basic.pdscript", basic_source) == 0, "script basic source loaded");
        check(script.packageName() == "basic_demo", "script package name read");
        check(script.hasFunction("add") && script.hasClass("Counter") && script.hasGlobal("initialized"),
              "script declarations registered");

        ScriptValue result;
        check(script.runFunction("add", {ScriptValue(2), ScriptValue(3)}, &result) == 0 && result.isInt() &&
                  result.asInt() == 5,
              "script function returns integer sum");
        check(script.runFunction("join_text", {ScriptValue("A"), ScriptValue("B")}, &result) == 0 &&
                  result.isString() && result.asString() == "AB",
              "script string concatenation");
        check(script.runFunction("calc", {}, &result) == 0 && result.isInt() && result.asInt() == 8,
              "script arithmetic precedence");
        check(script.runFunction("logic", {}, &result) == 0 && result.isBool() && result.asBool(),
              "script logical operators");
        check(script.runFunction("make_counter", {}, &result) == 0 && result.isInt() && result.asInt() == 42,
              "script class new/method/field");
        check(script.runFunction("local_counter_test", {}, &result) == 0 && result.isInt() && result.asInt() == 1 &&
                  script.runFunction("local_counter_test", {}, &result) == 0 && result.isInt() &&
                  result.asInt() == 1 && !script.hasGlobal("count"),
              "script locals are fresh per call and not global");
        check(script.runFunction("lambda_call_test", {}, &result) == 0 && result.isInt() && result.asInt() == 42,
              "script lambda captures local and is callable");
        check(script.runFunction("lambda_immediate_test", {}, &result) == 0 && result.isInt() && result.asInt() == 12,
              "script lambda immediate invocation");
        ScriptValue initialized_value;
        check(script.getGlobal("initialized", &initialized_value) == 0 && initialized_value.asInt() == 42,
              "script global initializer executed");
        ScriptValue joined_value;
        check(script.getGlobal("joined", &joined_value) == 0 && joined_value.asString() == "PDScript",
              "script global string initializer");
        check(script.runFunction("no_return", {}, &result) == 0 && result.isNull(),
              "script var function without return yields null");
        std::vector<std::string> screen_messages;
        std::vector<LogLevel> screen_levels;
        check(script.setScreenLogCallback([&](LogLevel level, const std::string& message) {
                  screen_levels.push_back(level);
                  screen_messages.push_back(message);
              }) == 0,
              "script screen log callback registered");
        check(script.runFunction("do_nothing", {}, &result) == 0 && result.isNull(),
              "script void function executes");
        check(!screen_messages.empty() && screen_messages.back() == "joined PDScript" &&
                  !screen_levels.empty() && screen_levels.back() == LogLevel::Debug,
              "script screen log callback receives level and message");
        check(script.runFunction("use_native", {}, &result) == 0 && result.isNative() &&
                  result.nativePointer() == &fetch_calls && result.nativeTypeName() == "TestObject",
              "script native handle round trip");
        check(fetch_calls == 1 && fetch_name == "handle_name", "script native function arguments passed");

        check(script.setGlobal("base_value", ScriptValue(50)) == 0, "script host set global");
        check(script.runFunction("read_base", {}, &result) == 0 && result.isInt() && result.asInt() == 50,
              "script global variable updated from host");
        check(script.setPaused(true) == 0 && script.isPaused(), "script interpreter paused");
        check(script.runFunction("add", {ScriptValue(2), ScriptValue(3)}, &result) == 0 && result.isNull(),
              "script paused function call skipped");
        check(script.setPaused(false) == 0 && !script.isPaused(), "script interpreter resumed");
        check(script.runFunction("add", {ScriptValue(2), ScriptValue(3)}, &result) == 0 && result.asInt() == 5,
              "script resumed function call executes");

        check(script.runFunction("missing_function", {}, &result) != 0 &&
                  script.lastError().find("undefined function") != std::string::npos,
              "script undefined function error");
        check(script.runFunction("add", {ScriptValue(1)}, &result) != 0 &&
                  script.lastError().find("expects 2") != std::string::npos,
              "script argument count error");
        check(script.loadSource("broken.pdscript", "void broken() {\n  local x = ;\n}\n") != 0 &&
                  script.lastError().find("broken.pdscript:2:") != std::string::npos,
              "script syntax error reports line and column");
        check(script.loadSource("failing_load.pdscript",
                                "var leaky() { return 1; }\nvar bad_global = missing_value;\n") != 0 &&
                  !script.hasFunction("leaky") && !script.hasGlobal("bad_global"),
              "script failed load rolls back registered symbols");
        check(script.unregisterNative("fetchObject") == 0 && !script.hasFunction("fetchObject"),
              "script native function unregistered");

        const std::filesystem::path script_dir = "selftest_scripts";
        std::error_code script_ec;
        std::filesystem::remove_all(script_dir, script_ec);
        std::filesystem::create_directories(script_dir, script_ec);
        const std::string package_source =
            "package test_package;\n"
            "var imported_value = 7;\n"
            "var multiply(a, b) { return a * b; }\n"
            "class Bar {\n"
            "  void call() { LOG_SCREEN_INFO(\"Call call call.\"); }\n"
            "}\n"
            "void run() { LOG_SCREEN_INFO(\"Run run run.\"); }\n";
        const std::string entry_source =
            "import test_package;\n"
            "var use_import() { return multiply(imported_value, 6); }\n";
        const std::string grammar_source =
            "\n\n"
            "# PD Script 语法介绍示例\n"
            "# 号注释\n\n"
            "import test_package; # 引入其它文件\n\n"
            "# 没有主入口，不追求图灵完备，只作为本编辑器的胶水语言\n\n"
            "# 函数定义\n"
            "# 带返回参数\n"
            "var fooBar(test_var_1, test_var_2) {\n"
            "  LOG_SCREEN_INFO(\"{} and {}.\", test_var_1, test_var_2);\n"
            "  LOG_FILE_INFO(\"{} and {}.\", test_var_1, test_var_2);\n"
            "  return test_var_1 + test_var_2;\n"
            "}\n\n"
            "class FooClass {\n"
            "  void testFunc() {\n"
            "    LOG_SCREEN_INFO(\"Hello.\");\n"
            "    local test_var = fooBar(1, 2);\n"
            "    LOG_SCREEN_INFO(\"{}.\", test_var);\n"
            "    test_param_ = test_var;\n"
            "  }\n\n"
            "  var test_param_; # 弱类型\n"
            "}\n\n"
            "var happy_global = 100;\n"
            "void testFunc() {\n"
            "  local object = new FooClass;\n"
            "  object.testFunc();\n"
            "  LOG_FILE_INFO(\"Happy result {}\", fooBar(1, happy_global));\n"
            "  # PD内核函数调用\n"
            "  local object_core = ::fetchObject(\"test_object_name\");\n"
            "}\n\n"
            "void TestPackage() {\n"
            "  test_package::run();\n"
            "  local bar_object = new test_package::Bar;\n"
            "  bar_object.call();\n"
            "}\n";
        check(writeScript(script_dir / "test_pkg.pdscript", package_source), "script package file written");
        check(writeScript(script_dir / "entry.pdscript", entry_source), "script entry file written");
        check(writeScript(script_dir / "test_grammar.pdscript", grammar_source), "script grammar file written");

        ScriptInterpreter import_script;
        check(import_script.loadFile((script_dir / "entry.pdscript").u8string()) == 0,
              "script import resolved by package declaration");
        check(import_script.packageName() == "entry", "script root fallback package name");
        check(import_script.runFunction("use_import", {}, &result) == 0 && result.isInt() &&
                  result.asInt() == 42,
              "script imported function executed");

        Logger::instance().setLogFile("selftest_script.log");
        ScriptInterpreter grammar;
        std::vector<std::string> grammar_screen_logs;
        grammar.setScreenLogCallback([&](LogLevel, const std::string& message) {
            grammar_screen_logs.push_back(message);
        });
        int grammar_fetch_calls = 0;
        std::string grammar_fetch_name;
        grammar.registerNative("fetchObject", [&](ScriptCallContext& ctx) -> int {
            ++grammar_fetch_calls;
            if (!ctx.arguments.empty() && ctx.arguments[0].isString()) {
                grammar_fetch_name = ctx.arguments[0].asString();
            }
            ctx.result = ScriptValue();
            return 0;
        });
        check(grammar.loadFile((script_dir / "test_grammar.pdscript").u8string()) == 0,
              "script grammar sample loaded");
        check(grammar.hasFunction("fooBar") && grammar.hasFunction("testFunc") && grammar.hasClass("FooClass"),
              "script grammar sample declarations registered");
        check(grammar.runFunction("fooBar", {ScriptValue(4), ScriptValue(5)}, &result) == 0 && result.asInt() == 9,
              "script grammar fooBar callable");
        check(grammar.runFunction("testFunc", {}, &result) == 0, "script grammar testFunc executes");
        check(grammar_fetch_calls == 1 && grammar_fetch_name == "test_object_name",
              "script grammar system call ::fetchObject invoked");
        check(grammar.hasFunction("TestPackage") && grammar.runFunction("TestPackage", {}, &result) == 0,
              "script grammar TestPackage executes");
        check(grammar_screen_logs.size() >= 2 && grammar_screen_logs[grammar_screen_logs.size() - 2] == "Run run run." &&
                  grammar_screen_logs.back() == "Call call call.",
              "script package call and qualified new execute");
        check(grammar.runFunction("::fetchObject", {}, &result) != 0,
              "script system call cannot be invoked through host function name");
        Logger::instance().setLogFile("");
        std::ifstream log_in("selftest_script.log", std::ios::binary);
        std::ostringstream log_buffer;
        log_buffer << log_in.rdbuf();
        const std::string grammar_log = log_buffer.str();
        check(grammar_log.find("1 and 2.") != std::string::npos &&
                  grammar_log.find("4 and 5.") != std::string::npos &&
                  grammar_log.find("Happy result 101") != std::string::npos,
              "script grammar log formatting");

        const std::string cycle_a = "package cycle_a;\nimport cycle_b;\nvar a_value = 1;\n";
        const std::string cycle_b = "package cycle_b;\nimport cycle_a;\nvar b_value = 2;\n";
        check(writeScript(script_dir / "cycle_a.pdscript", cycle_a), "script cycle file a written");
        check(writeScript(script_dir / "cycle_b.pdscript", cycle_b), "script cycle file b written");
        ScriptInterpreter cycle_script;
        check(cycle_script.loadFile((script_dir / "cycle_a.pdscript").u8string()) == 0,
              "script cyclic imports tolerated");
        ScriptValue cycle_value;
        check(cycle_script.getGlobal("a_value", &cycle_value) == 0 && cycle_value.asInt() == 1 &&
                  cycle_script.getGlobal("b_value", &cycle_value) == 0 && cycle_value.asInt() == 2,
              "script cyclic import globals initialized");

        std::filesystem::remove_all(script_dir, script_ec);
        std::filesystem::remove("selftest_script.log", script_ec);
    }

    // --- timer --------------------------------------------------------------
    {
        Timer& timer = Timer::instance();
        auto waitUntil = [&timer](double timeout_seconds, const std::function<bool()>& condition) -> bool {
            const double start = Timer::nowSeconds();
            while (Timer::nowSeconds() - start < timeout_seconds) {
                timer.pump();
                if (condition()) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            timer.pump();
            return condition();
        };

        int delayed = 0;
        const TimerId delay_id = timer.delay(0.02, [&]() { ++delayed; });
        check(delay_id != 0, "timer delay task accepted");
        check(waitUntil(0.5, [&]() { return delayed == 1; }), "timer delay task fires");
        waitUntil(0.04, []() { return false; });
        check(delayed == 1, "timer delay task fires once");
        check(!timer.cancel(delay_id), "timer cancel after fire returns false");

        int cancelled_hits = 0;
        const TimerId cancelled_id = timer.delay(0.02, [&]() { ++cancelled_hits; });
        check(cancelled_id != 0 && timer.cancel(cancelled_id), "timer pending task cancelled");
        waitUntil(0.04, []() { return false; });
        check(cancelled_hits == 0, "timer cancelled task does not fire");

        int repeat_hits = 0;
        const TimerId repeat_id = timer.repeat(0.01, [&]() { ++repeat_hits; });
        check(repeat_id != 0 && waitUntil(0.5, [&]() { return repeat_hits >= 3; }), "timer repeat task fires periodically");
        check(timer.cancel(repeat_id), "timer repeat task cancelled");
        timer.pump();
        const int repeat_frozen = repeat_hits;
        waitUntil(0.04, []() { return false; });
        check(repeat_hits == repeat_frozen, "timer repeat stops after cancel");

        std::atomic<int> async_hits{0};
        std::atomic<std::thread::id> async_thread;
        const TimerId async_id = timer.post([&]() {
            async_thread.store(std::this_thread::get_id());
            async_hits.fetch_add(1, std::memory_order_relaxed);
        });
        check(async_id != 0, "timer async task accepted");
        check(waitUntil(1.0, [&]() { return async_hits.load(std::memory_order_acquire) == 1; }),
              "timer async task completes");
        check(async_hits.load(std::memory_order_acquire) == 1 &&
                  async_thread.load() != std::this_thread::get_id(),
              "timer async task runs on worker thread");

        ScriptInterpreter timer_script;
        const char* timer_source = R"PDS(
var ticks = 0;
var later = 0;
var posted = 0;
var periodic_id = 0;
var lambda_ticks = 0;
var lambda_delay = 0;
var lambda_post = 0;
var lambda_captured = 0;
var lambda_periodic_id = 0;
void on_tick() { ticks = ticks + 1; }
void on_later() { later = later + 1; }
void on_post() { posted = posted + 1; }
void start_timers() {
  periodic_id = SetTimer("on_tick", 0.01);
  SetTimeout("on_later", 0.03);
  PostAsync("on_post");
}
void stop_timers() { CancelTimer(periodic_id); }
void start_lambda_timers() {
  lambda_periodic_id = SetTimer(lambda() { lambda_ticks = lambda_ticks + 1; }, 0.01);
  SetTimeout(lambda() { lambda_delay = lambda_delay + 1; }, 0.03);
  PostAsync(lambda() { lambda_post = lambda_post + 1; });
  local offset = 100;
  SetTimeout(lambda() { lambda_captured = lambda_captured + offset; }, 0.01);
}
void stop_lambda_timers() { CancelTimer(lambda_periodic_id); }
)PDS";
        check(timer_script.loadSource("timer_test.pdscript", timer_source) == 0, "script timer source loaded");
        ScriptValue timer_result;
        check(timer_script.runFunction("start_timers", {}, &timer_result) == 0, "script timer APIs executed");
        check(waitUntil(1.0, [&]() {
                  ScriptValue ticks_value;
                  ScriptValue later_value;
                  ScriptValue posted_value;
                  timer_script.getGlobal("ticks", &ticks_value);
                  timer_script.getGlobal("later", &later_value);
                  timer_script.getGlobal("posted", &posted_value);
                  return ticks_value.asInt() >= 3 && later_value.asInt() == 1 && posted_value.asInt() == 1;
              }),
              "script timer callbacks execute on main thread");
        check(timer_script.runFunction("stop_timers", {}, &timer_result) == 0, "script timer cancel executed");
        timer.pump();
        ScriptValue ticks_after_cancel;
        timer_script.getGlobal("ticks", &ticks_after_cancel);
        waitUntil(0.04, []() { return false; });
        ScriptValue ticks_later;
        timer_script.getGlobal("ticks", &ticks_later);
        check(ticks_later.asInt() == ticks_after_cancel.asInt(), "script periodic timer stops after cancel");

        check(timer_script.runFunction("start_lambda_timers", {}, &timer_result) == 0,
              "script lambda timer APIs executed");
        check(waitUntil(1.0, [&]() {
                  ScriptValue lambda_ticks_value;
                  ScriptValue lambda_delay_value;
                  ScriptValue lambda_post_value;
                  ScriptValue lambda_captured_value;
                  timer_script.getGlobal("lambda_ticks", &lambda_ticks_value);
                  timer_script.getGlobal("lambda_delay", &lambda_delay_value);
                  timer_script.getGlobal("lambda_post", &lambda_post_value);
                  timer_script.getGlobal("lambda_captured", &lambda_captured_value);
                  return lambda_ticks_value.asInt() >= 3 && lambda_delay_value.asInt() == 1 &&
                         lambda_post_value.asInt() == 1 && lambda_captured_value.asInt() == 100;
              }),
              "script lambda timer callbacks execute with captured locals");
        check(timer_script.runFunction("stop_lambda_timers", {}, &timer_result) == 0,
              "script lambda timer cancel executed");
        timer.pump();
        ScriptValue lambda_ticks_after_cancel;
        timer_script.getGlobal("lambda_ticks", &lambda_ticks_after_cancel);
        waitUntil(0.04, []() { return false; });
        ScriptValue lambda_ticks_later;
        timer_script.getGlobal("lambda_ticks", &lambda_ticks_later);
        check(lambda_ticks_later.asInt() == lambda_ticks_after_cancel.asInt(),
              "script periodic lambda timer stops after cancel");
    }

    // --- map script lifecycle ----------------------------------------------
    {
        World pause_world;
        check(pause_world.init(4, 4, 1.0f) == 0, "pause world init");
        core::Actor& frozen_actor = pause_world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0.0f));
        pause_world.setPaused(true);
        check(pause_world.isPaused() && frozen_actor.paused(), "world pause marks existing actors");
        core::Actor& late_actor = pause_world.spawnPrimitive(PrimitiveKind::Sphere, Vec3(1.0f));
        check(late_actor.paused(), "world pause applies to newly spawned actors");
        pause_world.setPaused(false);
        check(!pause_world.isPaused() && !frozen_actor.paused() && !late_actor.paused(),
              "world resume clears actor pause flags");
    }
    {
        World move_world;
        check(move_world.init(64, 64, 4.0f) == 0, "move world init");
        core::Actor& mover = move_world.spawnPrimitive(PrimitiveKind::Cube, core::Vec3(0.0f));
        const int mover_id = mover.id();
        check(move_world.moveActorSimple(mover_id, core::Vec3(10.0f, 0.0f, 0.0f), 0.0f, false) == 0 &&
                  std::fabs(mover.position().x - 10.0f) < 1e-4f &&
                  !move_world.isActorMoving(mover_id),
              "moveActorSimple speed 0 teleports");
        core::Actor& blocker = move_world.spawnPrimitive(PrimitiveKind::Cube, core::Vec3(30.0f, 0.0f, 0.0f));
        (void)blocker;
        check(move_world.moveActorSimple(mover_id, core::Vec3(60.0f, 0.0f, 0.0f), 10.0f, true) == 0 &&
                  move_world.isActorMoving(mover_id),
              "moveActorSimple starts movement");
        move_world.update(0.5f);
        check(std::fabs(mover.position().x - 15.0f) < 0.01f, "moveActorSimple moves at meters per second");
        move_world.setPaused(true);
        move_world.update(1.0f);
        check(std::fabs(mover.position().x - 15.0f) < 0.01f, "moveActorSimple freezes while paused");
        move_world.setPaused(false);
        move_world.update(10.0f);
        check(!move_world.isActorMoving(mover_id) && mover.position().x > 20.0f &&
                  mover.position().x < 60.0f,
              "moveActorSimple stops on obstacle");
        check(move_world.moveActorSimple(mover_id, core::Vec3(60.0f, 0.0f, 0.0f), 100.0f, false) == 0,
              "moveActorSimple ignores obstacle command accepted");
        move_world.update(1.0f);
        check(!move_world.isActorMoving(mover_id) && std::fabs(mover.position().x - 60.0f) < 0.01f,
              "moveActorSimple passes obstacle when stopping disabled");
        check(move_world.moveActorSimple(99999, core::Vec3(0.0f), 1.0f, true) != 0,
              "moveActorSimple rejects missing actor");
    }
    {
        auto writeScript = [](const std::filesystem::path& path, const std::string& text) -> bool {
            std::ofstream out(path, std::ios::binary);
            if (!out.is_open()) return false;
            out << text;
            return out.good();
        };

        const std::filesystem::path map_script_dir = "selftest_map_scripts";
        std::error_code map_script_ec;
        std::filesystem::remove_all(map_script_dir, map_script_ec);
        std::filesystem::create_directories(map_script_dir, map_script_ec);
        const std::string level_one_source =
            "package map_level_one;\n"
            "var trace = \"\";\n"
            "void initMap() { trace = trace + \"init;\"; }\n"
            "void gameStart() { trace = trace + \"start;\"; }\n"
            "void destroy() { trace = trace + \"destroy;\"; local h = host_value(); }\n"
            "var read_host() { return host_value(); }\n";
        const std::string only_init_source =
            "package map_only_init;\n"
            "var inited = false;\n"
            "void initMap() { inited = true; }\n";
        const std::string broken_hook_source =
            "package map_broken_hook;\n"
            "void initMap() { local x = missing_thing; }\n";
        check(writeScript(map_script_dir / "map_level_one.pdscript", level_one_source),
              "map script level one file written");
        check(writeScript(map_script_dir / "map_only_init.pdscript", only_init_source),
              "map script only init file written");
        check(writeScript(map_script_dir / "map_broken_hook.pdscript", broken_hook_source),
              "map script broken hook file written");

        MapScript map_script;
        check(map_script.setScriptDirectory(map_script_dir.u8string()) == 0, "map script directory set");
        check(MapScript::scriptFileNameForMap("maps/level_one.stgmap") == "map_level_one.pdscript" &&
                  MapScript::scriptFileNameForMap("level_one") == "map_level_one.pdscript" &&
                  MapScript::scriptFileNameForMap("").empty(),
              "map script file name derived from map file name");

        int host_calls = 0;
        check(map_script.interpreter().registerNative("host_value", [&](ScriptCallContext& ctx) -> int {
            ++host_calls;
            ctx.result = ScriptValue(7);
            return 0;
        }) == 0, "map script host native registered");

        check(map_script.startMap("maps/level_one.stgmap") == 0, "map script startMap succeeds");
        check(map_script.hasScript() && map_script.isInitialized() && map_script.isStarted(),
              "map script lifecycle flags updated");
        check(map_script.scriptPath().find("map_level_one.pdscript") != std::string::npos,
              "map script path resolved");
        ScriptValue map_trace;
        check(map_script.interpreter().getGlobal("trace", &map_trace) == 0 &&
                  map_trace.asString() == "init;start;",
              "map script initMap runs before gameStart");
        check(map_script.hasFunction("read_host") &&
                  map_script.interpreter().runFunction("read_host", {}, &map_trace) == 0 &&
                  map_trace.isInt() && map_trace.asInt() == 7,
              "map script host native works");
        check(host_calls == 1, "map script host native called once");
        check(map_script.setPaused(true) == 0 && map_script.isPaused() && map_script.interpreter().isPaused(),
              "map script pause flags set");
        ScriptValue paused_result(123);
        check(map_script.interpreter().runFunction("read_host", {}, &paused_result) == 0 &&
                  paused_result.isNull(),
              "map script paused function call skipped");
        check(host_calls == 1, "map script paused host native not called");
        check(map_script.destroy() == 0 && !map_script.hasScript() && !map_script.isPaused(),
              "map script destroy while paused unloads script");
        check(host_calls == 2, "map script destroy hook runs while paused");
        check(map_script.destroy() == 0, "map script destroy is idempotent");

        check(map_script.startMap("maps/level_one.stgmap") == 0 &&
                  map_script.interpreter().runFunction("read_host", {}, &map_trace) == 0 &&
                  map_trace.isInt() && map_trace.asInt() == 7,
              "map script host native persists across map reloads");
        check(host_calls == 3, "map script host native persists call count");
        check(map_script.destroy() == 0, "map script destroy after reload");

        check(map_script.loadForMap("maps/no_script.stgmap") == 0 && !map_script.hasScript(),
              "missing map script is allowed");
        check(map_script.initMap() == 0 && map_script.gameStart() == 0 && map_script.destroy() == 0,
              "missing map script hooks are no-ops");

        check(map_script.loadForMap("maps/only_init.stgmap") == 0 && map_script.hasScript(),
              "map script with optional hooks loaded");
        check(map_script.gameStart() != 0 &&
                  map_script.lastError().find("initMap") != std::string::npos,
              "map script gameStart requires initMap first");
        check(map_script.initMap() == 0 && map_script.gameStart() == 0,
              "map script missing gameStart hook is allowed");
        check(map_script.destroy() == 0 && !map_script.hasScript(), "map script optional hooks unloaded");

        check(map_script.startMap("maps/broken_hook.stgmap") != 0 &&
                  map_script.lastError().find("missing_thing") != std::string::npos,
              "map script initMap error reported");
        check(map_script.hasScript() && map_script.destroy() == 0 && !map_script.hasScript(),
              "map script unloads after initMap failure");

        MapScript unconfigured;
        check(unconfigured.loadForMap("maps/any.stgmap") != 0 &&
                  unconfigured.lastError().find("script directory") != std::string::npos,
              "map script requires script directory");

        std::filesystem::remove_all(map_script_dir, map_script_ec);
    }

    std::printf("---- core self test: %d failure(s) ----\n", g_failures);
    LOG_FILE_INFO("core self test finished with {} failure(s)", g_failures);
    return g_failures;
}

}  // namespace core
}  // namespace cec
