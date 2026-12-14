#include "cec/core/SelfTest.h"

#include <cmath>
#include <cstdio>
#include <vector>

#include "cec/core/Log.h"
#include "cec/core/World.h"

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

    // --- objects ------------------------------------------------------------
    {
        size_t count_before = world.objects().size();
        SceneObject& obj = world.addObject(PrimitiveKind::Sphere, Vec3(10.0f, 12.0f, 10.0f));
        int new_id = obj.id;
        check(world.objects().size() == count_before + 1, "object added");
        check(world.findObject(new_id) != nullptr, "object can be looked up");

        Aabb box = world.objectBounds(*world.findObject(new_id));
        check(box.valid(), "object bounds valid");
        check(box.max.y > box.min.y, "object bounds have volume");

        Mesh mesh = world.objectMesh(*world.findObject(new_id));
        check(!mesh.empty(), "object mesh generated");

        world.removeObject(new_id);
        check(world.objects().size() == count_before, "object removed");
    }

    // --- save / load round trip --------------------------------------------
    {
        const std::string path = "selftest_scene.stgmap";
        world.addPointLight(Vec3(5.0f, 20.0f, 5.0f));
        check(world.saveScene(path) == 0, "scene saved");

        World loaded;
        loaded.init(8, 8, 1.0f);
        check(loaded.loadScene(path) == 0, "scene loaded");
        check(loaded.terrain().cellsX() == world.terrain().cellsX(), "terrain size restored");
        check(loaded.objects().size() == world.objects().size(), "object count restored");
        check(loaded.regions().regions().size() == world.regions().regions().size(), "region definitions restored");
        check(loaded.regions().cellCount(1) == world.regions().cellCount(1), "region cells restored");
        check(loaded.pointLights().size() == world.pointLights().size(), "point lights restored");

        float diff = 0.0f;
        for (size_t i = 0; i < loaded.terrain().heights().size() && i < world.terrain().heights().size(); ++i) {
            diff = std::max(diff, std::fabs(loaded.terrain().heights()[i] - world.terrain().heights()[i]));
        }
        check(diff < 0.01f, "heights restored within tolerance");
    }

    std::printf("---- core self test: %d failure(s) ----\n", g_failures);
    LOG_FILE_INFO("core self test finished with {} failure(s)", g_failures);
    return g_failures;
}

}  // namespace core
}  // namespace cec
