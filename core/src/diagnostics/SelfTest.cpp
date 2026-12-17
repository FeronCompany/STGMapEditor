#include "diagnostics/SelfTest.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <sstream>
#include <vector>

#include "diagnostics/Log.h"
#include "scene/Project.h"
#include "scene/World.h"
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
            light_params_ok = a.type == b.type && std::fabs(a.cone_angle - b.cone_angle) < 0.01f &&
                              std::fabs(a.attenuation - b.attenuation) < 0.01f &&
                              std::fabs(a.direction.z - b.direction.z) < 0.01f;
        }
        check(light_params_ok, "light types and parameters restored");

        float diff = 0.0f;
        for (size_t i = 0; i < loaded.terrain().heights().size() && i < world.terrain().heights().size(); ++i) {
            diff = std::max(diff, std::fabs(loaded.terrain().heights()[i] - world.terrain().heights()[i]));
        }
        check(diff < 0.01f, "heights restored within tolerance");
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

    std::printf("---- core self test: %d failure(s) ----\n", g_failures);
    LOG_FILE_INFO("core self test finished with {} failure(s)", g_failures);
    return g_failures;
}

}  // namespace core
}  // namespace cec
