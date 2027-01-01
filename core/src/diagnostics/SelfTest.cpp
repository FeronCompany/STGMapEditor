#include "diagnostics/SelfTest.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <vector>

#include "concurrency/Timer.h"
#include "diagnostics/Log.h"
#include "physics/ColliderBuilder.h"
#include "physics/PhysicsWorld.h"
#include "project/ProjectModuleApi.h"
#include "render/Material.h"
#include "render/MaterialLibrary.h"
#include "render/MaterialNodeClass.h"
#include "render/MeshAsset.h"
#include "render/StaticMeshAsset.h"
#include "render/TextureAsset.h"
#include "scene/ColliderComponent.h"
#include "scene/MaterialSlot.h"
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

void testMeshGeometry() {
    Mesh quad;
    for (int i = 0; i < 4; ++i) {
        const float x = static_cast<float>(i % 2);
        const float y = static_cast<float>(i / 2);
        quad.vertices.emplace_back(Vec3(x, y, 0), Vec3(0));
        quad.vertices.back().uv = Vec2(x, y);
    }
    quad.indices = {0, 1, 2, 2, 1, 3};
    MeshTopology topology;
    std::string error;
    const bool ready = prepareMesh(quad, &topology, &error);
    check(ready && topology.triangles.size() == 2 && topology.triangles[0].opposite[0] == 3 &&
              topology.triangles[1].opposite[2] == 0 && topology.triangles[0].opposite[1] == -1,
          "smooth neighbors use the opposite vertex; boundary edges stay open");
    if (!ready || quad.vertices.empty()) return;
    check(topology.patches.size() == 2 && topology.patches[0].vertices[0] == 0 &&
              topology.patches[0].vertices[1] == 1 && topology.patches[0].vertices[2] == 3 &&
              topology.patches[0].vertices[3] == 2 && topology.patches[1].vertices[0] == 3,
          "coplanar convex faces retain their boundary winding");
    Mesh strip = quad;
    strip.vertices.emplace_back(Vec3(2, 0, 0.25f), Vec3(0, 0, 1));
    strip.vertices.emplace_back(Vec3(2, 1, 0.25f), Vec3(0, 0, 1));
    strip.indices.insert(strip.indices.end(), {1, 4, 3, 3, 4, 5});
    bool paired = prepareMesh(strip, &topology, &error, false);
    int links = 0;
    for (const auto& patch : topology.patches) for (unsigned k = 0; k < 4; ++k) {
        const int link = patch.neighbors[k];
        if (link < 0) continue;
        ++links;
        if (static_cast<size_t>(link / 4) >= topology.patches.size()) { paired = false; continue; }
        const auto& other = topology.patches[link / 4];
        paired = paired && patch.vertices[k] == other.vertices[(link + 1) % 4] &&
                 patch.vertices[(k + 1) % 4] == other.vertices[link % 4];
    }
    check(paired && links == 4, "shared quad edges point to reversed endpoints across either diagonal");
    Mesh folded = quad;
    folded.vertices[3].position.z = 0.25f;
    check(prepareMesh(folded, &topology, &error) && topology.patches.size() == 2 &&
              topology.patches[0].vertices[0] == topology.patches[0].vertices[3] &&
              topology.patches[0].neighbors[1] == 4 && topology.patches[1].neighbors[0] == 1,
          "non-coplanar faces keep reciprocal directed edge links");
    const Vertex& v = quad.vertices.front();
    check(v.normal.z > 0.999f && v.tangent.x > 0.999f && v.tangent.w == 1.0f,
          "indexed UV quad generates normals and a right-handed tangent basis");
    const Vec3 origin(0.2f, 0.2f, 1.0f), ray(0, 0, -1);
    check(meshOccluded(quad, origin, ray, 2.0f, -1) && !meshOccluded(quad, origin, ray, 0.5f, -1) &&
              !meshOccluded(quad, origin, ray, 2.0f, 0),
          "mesh occlusion honors ray length and skipped triangle");

    Mesh seam = quad;
    for (auto& vertex : seam.vertices) vertex.tangent = Vec4();
    seam.vertices[3].uv = Vec2(0, 0);
    check(prepareMesh(seam, &topology, &error) && seam.vertices.size() == 6 &&
              seam.vertices[seam.indices[1]].tangent.w == 1 && seam.vertices[seam.indices[4]].tangent.w == -1 &&
              topology.triangles[0].opposite[0] == static_cast<int>(seam.indices[5]),
          "mirrored UVs split tangent frames without breaking trusted topology");
    Mesh hard = quad;
    hard.vertices[3].position = Vec3(0.5f, 0.5f, 1);
    check(prepareMesh(hard, &topology, &error, false) && topology.hard_edges == 1 &&
              topology.patches[0].fold_masks == 0 && topology.patches[1].fold_masks == 0,
          "hard interior crease cannot contribute an adjacent shadow correction");
    Mesh invalid = quad;
    invalid.indices.back() = static_cast<unsigned>(invalid.vertices.size());
    check(!prepareMesh(invalid, &topology, &error) && !error.empty(), "out-of-range mesh index rejected");
    invalid = quad;
    invalid.vertices[3].position = Vec3(0.5f, 0.5f, 0);
    check(!prepareMesh(invalid, &topology, &error), "collinear second face rejects the whole mesh");
    invalid = quad;
    invalid.vertices[3].uv.x = NAN;
    check(!prepareMesh(invalid, &topology, &error), "non-finite UV rejects the whole mesh");
    Mesh conflict = quad;
    conflict.indices = {0, 1, 2, 1, 2, 3};
    check(prepareMesh(conflict, &topology, &error, false) && topology.triangles.size() == 2 &&
              topology.triangles[0].opposite[0] == -1 && topology.triangles[1].opposite[2] == -1,
          "same-direction edge does not create a smooth neighbor");
    Mesh crowded = quad;
    crowded.vertices.emplace_back(Vec3(2, 1, 0), Vec3(0, 0, 1));
    crowded.indices.insert(crowded.indices.end(), {2, 1, 4});
    check(prepareMesh(crowded, &topology, &error, false) && topology.triangles.size() == 3 &&
              topology.triangles[0].opposite[0] == -1 && topology.triangles[1].opposite[2] == -1 &&
              topology.triangles[2].opposite[2] == -1,
          "non-manifold edge never joins an arbitrary pair of faces");

    for (Vertex& vertex : quad.vertices) {
        vertex.position.z = -vertex.position.x;
        vertex.normal = normalize(Vec3(1, 0, 1));
        vertex.tangent = Vec4(normalize(Vec3(1, 0, -1)), 1);
    }
    const Mesh mirrored = quad.transformed(Mat4::scaling(Vec3(-2, 3, 1)));
    check(mirrored.vertices.size() == quad.vertices.size(), "affine transform keeps vertex count");
    if (mirrored.vertices.empty()) return;
    const Vertex& result = mirrored.vertices.front();
    const Vec3 tangent(result.tangent.x, result.tangent.y, result.tangent.z);
    check(length(result.normal - normalize(Vec3(-1, 0, 2))) < 1e-5f &&
              length(tangent - normalize(Vec3(-2, 0, -1))) < 1e-5f && result.tangent.w == -1.0f,
          "non-uniform reflection uses inverse transpose normal and flips tangent handedness");
}

bool writeMeshFixture(const std::filesystem::path& file, int width, std::uint16_t last_index = 3) {
    std::string json = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],
        "buffers":[{"byteLength":64}],
        "bufferViews":[{"buffer":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":16}],
        "accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3","min":[0,0,0],"max":[)" +
        std::to_string(width) + R"(,1,0]},
        {"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"},
        {"bufferView":1,"byteOffset":8,"componentType":5123,"count":3,"type":"SCALAR"}],
        "materials":[{"name":"first"},{"name":"second"}],"meshes":[{"primitives":[
        {"attributes":{"POSITION":0},"indices":1,"material":0},
        {"attributes":{"POSITION":0},"indices":2,"material":1}]}]})";
    while (json.size() % 4) json.push_back(' ');
    const auto size = static_cast<std::uint32_t>(json.size());
    const std::uint32_t header[] = {0x46546c67, 2, 28 + size + 64, size, 0x4e4f534a};
    const std::uint32_t bin[] = {64, 0x004e4942};
    const float x = static_cast<float>(width);
    const float positions[] = {0, 0, 0, x, 0, 0, 0, 1, 0, x, 1, 0};
    const std::uint16_t indices[] = {0, 1, 2, 0, 2, 1, last_index, 0};
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    out << json;
    out.write(reinterpret_cast<const char*>(bin), sizeof(bin));
    out.write(reinterpret_cast<const char*>(positions), sizeof(positions));
    out.write(reinterpret_cast<const char*>(indices), sizeof(indices));
    out.close();
    return out.good();
}

void testMeshAssets() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path root = fs::absolute("selftest_mesh_" + std::to_string(GetCurrentProcessId()) + "_" +
                                       std::to_string(stamp));
    std::error_code ec;
    if (!fs::create_directory(root, ec)) {
        check(false, "create unique GLB fixture directory");
        return;
    }
    const std::string id = "quad.glb";
    const fs::path file = root / id;
    struct Cleanup {
        fs::path fixture;
        ~Cleanup() {
            std::error_code error;
            fs::remove(fixture, error);
            check(fs::remove(fixture.parent_path(), error), "remove isolated GLB fixture directory");
        }
    } cleanup{file};

    World world;
    if (world.init(8, 8, 1.0f) != 0 || !writeMeshFixture(file, 1)) {
        check(false, "initialize GLB fixture");
        return;
    }
    world.asset_root = root.u8string();
    Actor& actor = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0));
    auto* component = actor.getComponent<StaticMeshComponent>();
    std::string error;
    if (!component || !world.setMeshAsset(*component, id, &error) || !component->meshAsset()) {
        std::printf("GLB fixture: %s\n", error.c_str());
        check(false, "bind static GLB by relative path");
        return;
    }
    const auto original = component->meshAsset();
    check(component->meshAssetId() == id && &world.resolveMesh(*component) == &original->mesh &&
              !original->has_uv && original->mesh.indices.size() == 6 && original->parts.size() == 2 &&
              original->parts[0].material_slot != original->parts[1].material_slot &&
              original->parts[1].first_index == 3 && original->parts[1].index_count == 3,
          "GLB primitives resolve to indexed submeshes with distinct material slots");
    check(component->materialSlotCount() == 2 && component->materialSlot(1), "GLB imports two material slots");
    if (!component->materialSlot(1)) return;
    component->materialSlot(1)->material_id = "fixture_override";
    component->materialSlot(1)->setParam("roughness", Vec4(0.25f, 0, 0, 0));
    const auto has_override = [](const StaticMeshComponent& mesh) {
        const MaterialSlot* slot = mesh.materialSlot(1);
        const auto* value = slot ? slot->findParam("roughness") : nullptr;
        return slot && slot->material_id == "fixture_override" && value && value->value.x == 0.25f;
    };
    const std::string scene = world.saveSceneToString();
    check(scene.find("cec_scene 18") == 0 && scene.find(id) != std::string::npos &&
              scene.find(root.filename().u8string()) == std::string::npos,
          "v18 serializes the relative GLB path without its host directory");
    check(!world.setMeshAsset(*component, file.u8string(), &error) &&
              !world.setMeshAsset(*component, "../" + root.filename().u8string() + "/" + id, &error) &&
              component->meshAsset() == original && has_override(*component),
          "absolute and parent paths cannot replace the bound asset");
    error.clear();
    check(writeMeshFixture(file, 1, 4) && !world.reloadMeshAsset(id, &error) && !error.empty() &&
              component->meshAsset() == original && has_override(*component),
          "invalid second primitive index aborts reload without publishing a partial mesh");
    check(fs::remove(file, ec) && !world.reloadMeshAsset(id, &error) && component->meshAsset() == original,
          "missing GLB leaves last good live asset intact");
    World loaded;
    loaded.asset_root = world.asset_root;
    const bool ok = loaded.loadSceneFromString(scene) == 0;
    Actor* restored = ok ? loaded.findActor(actor.id()) : nullptr;
    auto* missing = restored ? restored->getComponent<StaticMeshComponent>() : nullptr;
    check(missing && !missing->meshAsset() && missing->meshAssetId() == id && has_override(*missing),
          "missing GLB on scene load retains path and per-instance material overrides");
    check(writeMeshFixture(file, 2) && missing && loaded.reloadMeshAsset(id, &error) && missing->meshAsset() &&
              has_override(*missing) && loaded.resolveMesh(*missing).bounds().max.x == 2.0f,
          "restoring the file resolves a missing GLB without losing the second slot");
    check(world.reloadMeshAsset(id, &error) && component->meshAsset() && component->meshAsset() != original &&
              component->meshAsset()->version != original->version && original->mesh.bounds().max.x == 1.0f &&
              world.resolveMesh(*component).bounds().max.x == 2.0f && has_override(*component),
          "valid reload publishes new geometry and leaves the previous snapshot immutable");
    MeshAsset reordered = *original;
    std::swap(reordered.slot_ids[0], reordered.slot_ids[1]);
    std::swap(reordered.materials[0], reordered.materials[1]);
    for (auto& part : reordered.parts) part.material_slot = 1 - part.material_slot;
    component->setMeshResource(makeMeshAsset(std::move(reordered), &error), id);
    check(component->material.material_id == "fixture_override", "material override follows reordered GLB slot");
    World reordered_scene;
    reordered_scene.asset_root = world.asset_root;
    const bool read = reordered_scene.loadSceneFromString(world.saveSceneToString()) == 0;
    auto* target = read ? reordered_scene.findActor(actor.id()) : nullptr;
    const auto* saved = target ? target->getComponent<StaticMeshComponent>() : nullptr;
    check(saved && has_override(*saved), "saved named slot resolves after a source material reorder");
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

void testTextureAssets() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path dir = fs::absolute("texture_asset_test_" + std::to_string(stamp));
    std::error_code ec;
    fs::create_directories(dir, ec);
    TextureAssetData data;
    data.width = 4;
    data.height = 4;
    data.pixels.resize(4u * 4u * 4u);
    for (int i = 0; i < 16; ++i) {
        data.pixels[static_cast<size_t>(i) * 4u + 0] = static_cast<unsigned char>(i * 13);
        data.pixels[static_cast<size_t>(i) * 4u + 1] = static_cast<unsigned char>(255 - i * 9);
        data.pixels[static_cast<size_t>(i) * 4u + 2] = static_cast<unsigned char>((i * 7) % 256);
        data.pixels[static_cast<size_t>(i) * 4u + 3] = 255;
    }
    const std::string path = (dir / "sample.pdtexture").u8string();
    std::string error;
    check(saveTextureAsset(path, data, &error), "texture asset saved");
    TextureAssetData loaded;
    check(loadTextureAsset(path, &loaded, &error) && loaded.width == 4 && loaded.height == 4 &&
              loaded.pixels == data.pixels && loaded.source_width == 4 && loaded.source_height == 4 &&
              loaded.source_pixels == data.pixels,
          "texture asset round trip keeps original pixels");
    generateNormalMapPixels(data.pixels.data(), data.width, data.height, 1.5f, &data.normal_pixels);
    generateRoughnessMapPixels(data.pixels.data(), data.width, data.height, &data.roughness_pixels);
    check(data.normal_pixels.size() == data.pixels.size() && data.roughness_pixels.size() == data.pixels.size(),
          "texture maps generated with matching size");
    check(saveTextureAsset(path, data, &error), "texture asset layers saved");
    TextureAssetHeader header;
    check(readTextureAssetHeader(path, &header, &error) && header.width == 4 && header.has_normal &&
              header.has_roughness,
          "texture asset header flags");
    std::vector<unsigned char> normal;
    int nw = 0;
    int nh = 0;
    check(loadTextureLayer(path, kTextureLayerNormal, &normal, &nw, &nh, &error) && nw == 4 && nh == 4 &&
              normal == data.normal_pixels,
          "texture normal layer read");
    std::string layer_path;
    int layer = 0;
    splitTextureReference("data/textures/sample.pdtexture#roughness", &layer_path, &layer);
    check(layer_path == "data/textures/sample.pdtexture" && layer == kTextureLayerRoughness,
          "texture layer reference parsed");
    check(isTextureAssetReference("data/textures/sample.pdtexture#normal") &&
              !isTextureAssetReference("data/textures/sample.png"),
          "texture asset reference validation");
    std::string replaced;
    check(replaceTextureReference("data/textures/a.pdtexture#normal", "data/textures/a.pdtexture",
                                  "data/textures/b.pdtexture", &replaced) &&
              replaced == "data/textures/b.pdtexture#normal",
          "texture reference rename keeps layer suffix");
    const std::vector<unsigned char> original_pixels = data.pixels;
    check(resizeTextureAsset(&data, 2, 2) && data.width == 2 && data.height == 2 &&
              data.source_width == 4 && data.source_height == 4,
          "texture resize keeps original source");
    check(resizeTextureAsset(&data, 4, 4) && data.pixels == original_pixels,
          "texture resize down then up restores original detail");
    TextureAssetData wide;
    wide.width = 4;
    wide.height = 2;
    wide.pixels.assign(static_cast<size_t>(4 * 2) * 4u, 200u);
    check(makeTextureSquare(&wide, true) && wide.width == 2 && wide.height == 2 && wide.source_width == 2 &&
              wide.source_height == 2,
          "texture center crop to square");
    TextureAssetData stretched;
    stretched.width = 2;
    stretched.height = 4;
    stretched.pixels.assign(static_cast<size_t>(2 * 4) * 4u, 180u);
    check(makeTextureSquare(&stretched, false) && stretched.width == 4 && stretched.height == 4 &&
              stretched.source_width == 4 && stretched.source_height == 4,
          "texture stretch to square");
    TextureAssetData cropped_region;
    cropped_region.width = 4;
    cropped_region.height = 4;
    cropped_region.pixels.assign(static_cast<size_t>(4 * 4) * 4u, 123u);
    check(cropTextureAsset(&cropped_region, 0.25f, 0.25f, 0.75f, 0.75f) && cropped_region.width == 2 &&
              cropped_region.height == 2 && cropped_region.source_width == 2 && cropped_region.source_height == 2,
          "texture crop selection from source");
    std::vector<unsigned char> edge_pixels(static_cast<size_t>(8 * 4) * 4u, 255u);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 8; ++x) {
            const unsigned char value = x < 4 ? 100u : 140u;
            unsigned char* p = edge_pixels.data() + (static_cast<size_t>(y) * 8u + static_cast<size_t>(x)) * 4u;
            p[0] = value;
            p[1] = value;
            p[2] = value;
            p[3] = 200u;
        }
    }
    const std::vector<unsigned char> edge_before = edge_pixels;
    sharpenTextureRgba(&edge_pixels, 8, 4);
    check(edge_pixels.size() == edge_before.size() && edge_pixels != edge_before &&
              edge_pixels[3u * 4u] < edge_before[3u * 4u] && edge_pixels[4u * 4u] > edge_before[4u * 4u] &&
              edge_pixels[3u * 4u + 3u] == 200u,
          "texture sharpen preserves size and enhances edge without alpha change");
    fs::remove_all(dir, ec);
}

}  // namespace detail_selftest
using namespace detail_selftest;

int runCoreSelfTest() {
    g_failures = 0;
    testMeshGeometry();
    testMeshAssets();
    testTextureAssets();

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

    // --- steepen sculpt -----------------------------------------------------
    {
        Terrain slope;
        check(slope.init(16, 16, 1.0f) == 0, "steepen test terrain init");
        std::vector<float> heights(17u * 17u, 0.0f);
        for (int z = 0; z < 17; ++z) {
            for (int x = 0; x < 17; ++x) heights[static_cast<size_t>(z) * 17u + static_cast<size_t>(x)] = x - 8;
        }
        slope.setHeights(heights);
        const float before = slope.heightAt(9, 8) - slope.heightAt(7, 8);
        const int changed = slope.sculpt(Vec3(0.0f, 0.0f, 0.0f), 5.0f, 0.4f, SculptMode::Steepen);
        const float after = slope.heightAt(9, 8) - slope.heightAt(7, 8);
        check(changed > 0 && after > before + 0.01f, "steepen brush increases terrain slope");
        check(std::string(sculptModeName(SculptMode::Steepen)) == "Steepen", "steepen mode has a stable name");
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

    // --- groups and region edge modes --------------------------------------
    {
        World group_world;
        check(group_world.init(16, 16, 4.0f) == 0, "group test world init");
        const int left = group_world.regions().createRegionAuto("West");
        const int right = group_world.regions().createRegionAuto("East");
        group_world.regions().paintWorld(group_world.terrain(), Vec3(-10.0f, 0.0f, 0.0f), 14.0f, left);
        group_world.regions().paintWorld(group_world.terrain(), Vec3(8.0f, 0.0f, 0.0f), 14.0f, right);
        const int group_id = group_world.addGroup("Country");
        check(group_id > 0 && group_world.findGroup(group_id) != nullptr, "group can be added");
        check(group_world.setRegionGroup(left, group_id) && group_world.setRegionGroup(right, group_id),
              "regions can be assigned to a group");
        Actor& grouped_actor = group_world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0.0f, 1.0f, 0.0f));
        check(group_world.setActorGroup(grouped_actor.id(), group_id) &&
                  group_world.findActor(grouped_actor.id())->groupId() == group_id,
              "actors can be assigned to a group");
        group_world.regions().rebuildIfDirty(group_world.terrain(), &group_world.groups());
        const size_t region_loops = group_world.regions().regionBorderLoops().size();
        check(region_loops >= 2 && group_world.regions().borderLoops().size() == region_loops,
              "region edge mode shows one edge loop per region");
        group_world.regions().setEdgeMode(RegionEdgeMode::Group);
        group_world.regions().rebuildIfDirty(group_world.terrain(), &group_world.groups());
        bool grouped_edges = !group_world.regions().borderLoops().empty();
        for (const RegionMap::BorderLoop& loop : group_world.regions().borderLoops()) {
            if (loop.group_id != group_id) grouped_edges = false;
        }
        check(grouped_edges && group_world.regions().borderLoops().size() < region_loops,
              "group edge mode merges same-group regions into one boundary");
        const Vec3 group_color(0.20f, 0.55f, 0.85f);
        check(group_world.setGroupColor(group_id, group_color) &&
                  length(group_world.findGroup(group_id)->color - group_color) < 1e-5f,
              "group color can be changed");
        group_world.regions().rebuildIfDirty(group_world.terrain(), &group_world.groups());
        check(length(group_world.regions().regionDisplayColor(left) - group_color) < 1e-4f &&
                  length(group_world.regions().regionDisplayColor(right) - group_color) < 1e-4f,
              "group edge mode uses the group color for region display");
        check(!group_world.regions().groupInternalBorderMesh().empty(),
              "group edge mode builds narrow dashed borders inside a group");
        {
            const auto& cells = group_world.regions().cells();
            const int cells_x = group_world.regions().cellsX();
            const int cells_z = group_world.regions().cellsZ();
            const float cell = group_world.terrain().cellSize();
            const float ox = -group_world.terrain().sizeX() * 0.5f;
            const float oz = -group_world.terrain().sizeZ() * 0.5f;
            const int ow = group_world.regions().overlayWidth();
            const int oh = group_world.regions().overlayHeight();
            const float* distances = group_world.regions().overlayDistance();
            bool found_internal = false;
            float boundary_distance = -1.0f;
            for (int z = 0; z < cells_z && !found_internal; ++z) {
                for (int x = 0; x + 1 < cells_x; ++x) {
                    const int a = cells[static_cast<size_t>(z) * cells_x + x];
                    const int b = cells[static_cast<size_t>(z) * cells_x + x + 1];
                    if (a == 0 || b == 0 || a == b) continue;
                    const RegionInfo* ra = group_world.regions().find(a);
                    const RegionInfo* rb = group_world.regions().find(b);
                    if (!ra || !rb || ra->group_id != group_id || rb->group_id != group_id) continue;
                    const float wx = ox + static_cast<float>(x + 1) * cell;
                    const float wz = oz + (static_cast<float>(z) + 0.5f) * cell;
                    const int ix = std::clamp(static_cast<int>((wx - ox) / (cell * 0.5f)), 0, ow - 1);
                    const int iz = std::clamp(static_cast<int>((wz - oz) / (cell * 0.5f)), 0, oh - 1);
                    boundary_distance = distances[iz * ow + ix];
                    found_internal = true;
                    break;
                }
            }
            check(found_internal && boundary_distance > 0.25f,
                  "group overlay distance has no gap at internal region boundaries");
        }
        const std::string saved = group_world.saveSceneToString();
        World reloaded;
        check(reloaded.init(16, 16, 4.0f) == 0 && reloaded.loadSceneFromString(saved) == 0,
              "group scene reloads");
        const Actor* loaded_actor = reloaded.actors().empty() ? nullptr : reloaded.actors().front().get();
        check(reloaded.groups().size() == 1 && reloaded.groups().front().name == "Country" &&
                  length(reloaded.groups().front().color - group_color) < 1e-4f &&
                  loaded_actor && loaded_actor->groupId() == group_id,
              "groups, group colors and actor membership round trip");
        bool loaded_regions = true;
        for (const RegionInfo& info : reloaded.regions().regions()) {
            if (info.id == left || info.id == right) loaded_regions = loaded_regions && info.group_id == group_id;
        }
        check(loaded_regions, "region group membership round trips");
        check(reloaded.removeGroup(group_id) && reloaded.findGroup(group_id) == nullptr &&
                  reloaded.regions().find(left)->group_id == 0 &&
                  reloaded.findActor(loaded_actor ? loaded_actor->id() : 0)->groupId() == 0,
              "removing a group clears actor and region membership");
    }

    // --- dynamic map tiles ------------------------------------------------
    {
        World map_world;
        check(map_world.init(16, 16, 4.0f) == 0, "map expansion test world init");
        map_world.terrain().setHeightAt(0, 3, 21.5f);
        map_world.terrain().setHeightAt(16, 5, -4.25f);
        map_world.terrain().setHeightAt(7, 0, 9.75f);
        check(map_world.terrainMaterials().addSlot("builtin:stone") == 1, "map expansion material slot added");
        check(map_world.terrainMaterials().paint(Vec3(-30.0f, 0.0f, -16.0f), 10.0f, 4.0f, 1, 1.0f, false) > 0,
              "map expansion paints material near the old left edge");
        const int region_id = map_world.regions().createRegionAuto("Border");
        map_world.regions().paintWorld(map_world.terrain(), Vec3(-30.0f, 0.0f, -16.0f), 6.0f, region_id);
        const float old_left_edge_height = map_world.terrain().worldHeight(-32.0f, -20.0f);
        const float centered_edge_material = map_world.terrainMaterials().weightAt(1, 4 * 16 + 0);
        const int centered_edge_region = map_world.regions().regionAt(0, 4);
        check(std::fabs(old_left_edge_height - 21.5f) < 1e-5f && centered_edge_material > 0.99f &&
                  centered_edge_region == region_id,
              "map expansion test data sits on the old left edge");

        check(map_world.expandMap(1, 0, 0, 0), "map expands one tile to the left");
        check(map_world.terrain().cellsX() == 32 && map_world.terrain().cellsZ() == 16 &&
                  map_world.tilesX() == 2 && map_world.tilesZ() == 1 && map_world.tileCellsX() == 16 &&
                  map_world.tileCellsZ() == 16,
              "map expansion updates grid and tile counts");
        check(std::fabs(map_world.terrain().originX() + 96.0f) < 1e-4f &&
                  std::fabs(map_world.terrain().originZ() + 32.0f) < 1e-4f,
              "left tile expansion shifts the terrain origin");
        check(std::fabs(map_world.terrain().heightAt(16, 3) - 21.5f) < 1e-5f &&
                  std::fabs(map_world.terrain().heightAt(32, 5) + 4.25f) < 1e-5f &&
                  std::fabs(map_world.terrain().heightAt(7 + 16, 0) - 9.75f) < 1e-5f,
              "map expansion preserves existing heights in world space");
        check(std::fabs(map_world.terrain().heightAt(0, 3) - 21.5f) < 1e-5f &&
                  std::fabs(map_world.terrain().heightAt(15, 3) - 21.5f) < 1e-5f &&
                  std::fabs(map_world.terrain().worldHeight(-32.0f, -20.0f) - old_left_edge_height) < 1e-5f,
              "new terrain tile continues the boundary height without a seam");
        check(std::fabs(map_world.terrainMaterials().weightAt(1, 4 * 32 + 0) - centered_edge_material) < 1e-5f &&
                  std::fabs(map_world.terrainMaterials().weightAt(1, 4 * 32 + 16) - centered_edge_material) < 1e-5f,
              "new terrain tile continues material weights across the seam");
        check(map_world.regions().regionAt(0, 4) == centered_edge_region &&
                  map_world.regions().regionAt(16, 4) == centered_edge_region,
              "new terrain tile continues region membership across the seam");
        map_world.terrainMaterials().paint(Vec3(-88.0f, 0.0f, -20.0f), 6.0f, 4.0f, 1, 1.0f, false);
        check(map_world.terrainMaterials().weightAt(1, 2 * 32 + 1) > 0.0f,
              "material painting uses the shifted terrain origin");

        check(map_world.expandMap(0, 1, 1, 1), "map expands right, top and bottom");
        check(map_world.terrain().cellsX() == 48 && map_world.terrain().cellsZ() == 48 &&
                  map_world.tilesX() == 3 && map_world.tilesZ() == 3,
              "four-direction expansion tracks tiles on both axes");
        check(std::fabs(map_world.terrain().originX() + 96.0f) < 1e-4f &&
                  std::fabs(map_world.terrain().originZ() + 96.0f) < 1e-4f &&
                  std::fabs(map_world.terrain().worldHeight(-32.0f, -20.0f) - old_left_edge_height) < 1e-5f,
              "later expansions keep world placement of existing terrain");
        check(std::fabs(map_world.terrain().worldHeight(32.0f, -12.0f) + 4.25f) < 1e-5f,
              "right and top expansion preserves the old opposite corner");
        const float material_offset_x = map_world.terrainMaterials().gridOffsetX();
        check(std::fabs(material_offset_x - (map_world.terrain().originX() + map_world.terrain().sizeX() * 0.5f)) <
                  1e-4f,
              "material grid offset tracks the expanded terrain origin");
        check(map_world.terrain().sculpt(Vec3(-32.0f, 0.0f, -20.0f), 8.0f, 2.0f, SculptMode::Raise) > 0,
              "terrain can be edited across an expanded tile seam");
        map_world.terrain().rebuildIfDirty();
        const Mesh& expanded_mesh = map_world.terrain().renderMesh();
        check(expanded_mesh.vertices.size() == static_cast<size_t>(49) * 49 &&
                  expanded_mesh.indices.size() == static_cast<size_t>(48) * 48 * 6,
              "expanded terrain is one continuous mesh without seam vertices");
        int matching_neighbors = 0;
        for (int x = 1; x < 48; ++x) {
            if (std::fabs(expanded_mesh.vertices[static_cast<size_t>(21) * 49 + x].position.x -
                          (map_world.terrain().originX() + static_cast<float>(x) * 4.0f)) < 1e-4f) {
                ++matching_neighbors;
            }
        }
        check(matching_neighbors == 47, "expanded terrain render mesh uses the shifted origin");

        const std::string expanded_scene = map_world.saveSceneToString();
        World expanded_loaded;
        check(expanded_loaded.init(8, 8, 4.0f) == 0 && expanded_loaded.loadSceneFromString(expanded_scene) == 0,
              "expanded map scene reloads");
        check(expanded_loaded.terrain().cellsX() == 48 && expanded_loaded.terrain().cellsZ() == 48 &&
                  expanded_loaded.tilesX() == 3 && expanded_loaded.tilesZ() == 3 &&
                  std::fabs(expanded_loaded.terrain().originX() + 96.0f) < 1e-4f &&
                  std::fabs(expanded_loaded.terrain().originZ() + 96.0f) < 1e-4f,
              "expanded map layout round trips through the scene");
        check(std::fabs(expanded_loaded.terrain().worldHeight(-32.0f, -20.0f) -
                        map_world.terrain().worldHeight(-32.0f, -20.0f)) < 1e-4f &&
                  expanded_loaded.terrainMaterials().weightAt(1, 18 * 48 + 1) > 0.0f &&
                  expanded_loaded.terrainMaterials().weightAt(1, 18 * 48 + 1) ==
                      map_world.terrainMaterials().weightAt(1, 18 * 48 + 1),
              "expanded map heights and material weights round trip");
        check(expanded_loaded.expandMap(0, 0, 1, 0) && expanded_loaded.terrain().cellsZ() == 64 &&
                  expanded_loaded.tilesZ() == 4,
              "a reloaded expanded map can keep loading terrain tiles");
    }

    // --- tile removal and ownership index --------------------------------
    {
        World tile_world;
        check(tile_world.init(16, 16, 4.0f) == 0, "tile removal test world init");
        check(tile_world.expandMap(1, 1, 0, 0), "tile removal test expands left and right");
        check(tile_world.terrain().cellsX() == 48 && tile_world.tileOriginX() == -1 &&
                  std::fabs(tile_world.terrain().originX() + 96.0f) < 1e-4f,
              "stable tile coordinates start from the expanded left edge");
        tile_world.terrain().setHeightAt(24, 8, 33.5f);
        tile_world.terrain().setHeightAt(40, 5, -7.25f);
        check(tile_world.terrainMaterials().addSlot("builtin:stone") == 1, "tile removal material slot added");
        check(tile_world.terrainMaterials().paint(Vec3(10.0f, 0.0f, 0.0f), 14.0f, 4.0f, 1, 1.0f, false) > 0,
              "tile removal paints kept material");
        tile_world.terrainMaterials().paint(Vec3(-70.0f, 0.0f, 0.0f), 10.0f, 4.0f, 1, 1.0f, false);
        const int left_only = tile_world.regions().createRegionAuto("LeftOnly");
        const int straddle = tile_world.regions().createRegionAuto("Straddle");
        const int middle_only = tile_world.regions().createRegionAuto("MiddleOnly");
        const int right_only = tile_world.regions().createRegionAuto("RightOnly");
        tile_world.regions().paintWorld(tile_world.terrain(), Vec3(-70.0f, 0.0f, 0.0f), 12.0f, left_only);
        tile_world.regions().paintWorld(tile_world.terrain(), Vec3(-32.0f, 0.0f, 0.0f), 14.0f, straddle);
        tile_world.regions().paintWorld(tile_world.terrain(), Vec3(10.0f, 0.0f, 0.0f), 10.0f, middle_only);
        tile_world.regions().paintWorld(tile_world.terrain(), Vec3(70.0f, 0.0f, 0.0f), 10.0f, right_only);
        const int straddle_cells_before = tile_world.regions().cellCount(straddle);
        const float kept_material_before = tile_world.terrainMaterials().weightAt(1, 8 * 48 + 24);
        check(straddle_cells_before > 0 && tile_world.regions().cellCount(left_only) > 0 &&
                  tile_world.regions().cellCount(middle_only) > 0 && tile_world.regions().cellCount(right_only) > 0,
              "tile removal test regions cover their intended tiles");
        check(kept_material_before > 0.0f, "tile removal kept material overlaps the removed boundary");

        tile_world.refreshTileOwnership();
        check(tile_world.tileOwnership().tilesOf(kTileResourceRegion, left_only).size() == 1 &&
                  tile_world.tileOwnership().tilesOf(kTileResourceRegion, left_only).front() == TileCoord{-1, 0} &&
                  tile_world.tileOwnership().tilesOf(kTileResourceRegion, straddle).size() == 2 &&
                  tile_world.tileOwnership().tilesOf(kTileResourceRegion, right_only).front() == TileCoord{1, 0},
              "tile ownership index records regions on every tile they occupy");
        check(tile_world.tileOwnership().add(TileCoord{-1, 0}, "landmark", 42) &&
                  tile_world.tileOwnership().add(TileCoord{0, 0}, "landmark", 42) &&
                  tile_world.tileOwnership().add(TileCoord{-1, 0}, "vegetation", 7) &&
                  tile_world.tileOwnership().add(TileCoord{0, 0}, "actor", 99),
              "tile ownership index accepts future resource kinds");
        std::vector<TileResourceImpact> impacts;
        tile_world.setTileResourceImpactHandler([&](const TileResourceRef& resource, bool fully_removed) {
            impacts.push_back(TileResourceImpact{resource, fully_removed});
        });
        check(tile_world.removeMapTiles(1, 0, 0, 0), "left tile removal succeeds");
        check(tile_world.terrain().cellsX() == 32 && tile_world.terrain().cellsZ() == 16 &&
                  tile_world.tilesX() == 2 && tile_world.tilesZ() == 1 && tile_world.tileOriginX() == 0 &&
                  std::fabs(tile_world.terrain().originX() + 32.0f) < 1e-4f,
              "left tile removal shrinks the grid and keeps the remaining world origin");
        check(std::fabs(tile_world.terrain().worldHeight(0.0f, 0.0f) - 33.5f) < 1e-4f &&
                  tile_world.terrain().worldHeight(64.0f, -12.0f) < -7.0f,
              "tile removal preserves kept terrain heights in world space");
        check(tile_world.terrainMaterials().weightAt(1, 8 * 32 + 8) == kept_material_before,
              "tile removal preserves kept material weights in world space");
        check(tile_world.terrainMaterials().gridOffsetX() == 32.0f,
              "material painting origin follows tile removal");
        tile_world.terrainMaterials().paint(Vec3(-20.0f, 0.0f, 0.0f), 6.0f, 4.0f, 1, 1.0f, false);
        check(tile_world.terrainMaterials().weightAt(1, 8 * 32 + 3) > 0.0f,
              "material painting after tile removal uses the new world origin");
        tile_world.terrain().rebuildIfDirty();
        check(tile_world.terrain().renderMesh().vertices.size() == static_cast<size_t>(33) * 17 &&
                  tile_world.terrain().renderMesh().indices.size() == static_cast<size_t>(32) * 16 * 6,
              "tile removal leaves one continuous terrain mesh");
        check(tile_world.regions().find(left_only) == nullptr &&
                  tile_world.regions().find(straddle) != nullptr && tile_world.regions().find(middle_only) != nullptr &&
                  tile_world.regions().find(right_only) != nullptr,
              "regions entirely inside the removed tile are deleted, straddling regions remain");
        check(tile_world.regions().cellCount(straddle) > 0 &&
                  tile_world.regions().cellCount(straddle) < straddle_cells_before,
              "a region straddling the removed tile is truncated to the remaining cells");
        bool cells_in_bounds = true;
        for (int id : tile_world.regions().cells()) {
            if (id == left_only) cells_in_bounds = false;
        }
        check(cells_in_bounds, "removed regions leave no dangling cells in the administrative grid");
        check(tile_world.tileOwnership().tilesOf(kTileResourceRegion, left_only).empty() &&
                  tile_world.tileOwnership().tilesOf(kTileResourceRegion, straddle).size() == 1 &&
                  tile_world.tileOwnership().tilesOf(kTileResourceRegion, straddle).front() == TileCoord{0, 0} &&
                  tile_world.tileOwnership().tilesOf(kTileResourceRegion, middle_only).front() == TileCoord{0, 0} &&
                  tile_world.tileOwnership().tilesOf(kTileResourceRegion, right_only).front() == TileCoord{1, 0},
              "tile ownership index drops removed region tiles and keeps surviving region tiles");
        check(tile_world.tileOwnership().tilesOf("landmark", 42).size() == 1 &&
                  tile_world.tileOwnership().tilesOf("landmark", 42).front() == TileCoord{0, 0} &&
                  tile_world.tileOwnership().tilesOf("vegetation", 7).empty() &&
                  tile_world.tileOwnership().tilesOf("actor", 99).front() == TileCoord{0, 0},
              "tile ownership index removes deleted tile registrations and keeps shared resources");
        bool vegetation_fully_removed = false;
        bool landmark_partially_removed = false;
        for (const TileResourceImpact& impact : impacts) {
            if (impact.resource.kind == "vegetation" && impact.resource.id == 7) {
                vegetation_fully_removed = impact.fully_removed;
            }
            if (impact.resource.kind == "landmark" && impact.resource.id == 42) {
                landmark_partially_removed = !impact.fully_removed;
            }
        }
        check(vegetation_fully_removed && landmark_partially_removed,
              "tile removal reports fully and partially removed future resources");
        TileCoord removed_coord;
        TileCoord kept_coord;
        check(tile_world.tileCoordAtWorld(Vec3(-50.0f, 0.0f, 0.0f), &removed_coord) == false &&
                  removed_coord == TileCoord{-1, 0} &&
                  tile_world.tileCoordAtWorld(Vec3(0.0f, 0.0f, 0.0f), &kept_coord) == true &&
                  kept_coord == TileCoord{0, 0},
              "world positions map to stable tile coordinates after removal");

        const std::string trimmed_scene = tile_world.saveSceneToString();
        World trimmed_loaded;
        check(trimmed_loaded.init(8, 8, 4.0f) == 0 && trimmed_loaded.loadSceneFromString(trimmed_scene) == 0,
              "tile-removed scene reloads");
        check(trimmed_loaded.terrain().cellsX() == 32 && trimmed_loaded.tilesX() == 2 &&
                  trimmed_loaded.tileOriginX() == 0 && trimmed_loaded.tilesZ() == 1 &&
                  std::fabs(trimmed_loaded.terrain().originX() + 32.0f) < 1e-4f,
              "tile removal layout and stable tile origin round trip");
        check(trimmed_loaded.regions().find(left_only) == nullptr &&
                  trimmed_loaded.tileOwnership().tilesOf(kTileResourceRegion, straddle).size() == 1,
              "region truncation and ownership index are rebuilt after loading");
        check(trimmed_loaded.removeMapTiles(1, 0, 0, 0) &&
                  trimmed_loaded.tilesX() == 1 && trimmed_loaded.terrain().cellsX() == 16 &&
                  trimmed_loaded.tileOriginX() == 1,
              "a reloaded trimmed map keeps its stable tile coordinates when removing again");
        check(!trimmed_loaded.removeMapTiles(1, 0, 0, 0) && trimmed_loaded.terrain().cellsX() == 16,
              "the last tile on an axis cannot be removed");
    }

    // --- tile removal on every direction ---------------------------------
    {
        World directional_world;
        check(directional_world.init(8, 8, 2.0f) == 0 && directional_world.expandMap(0, 2, 1, 1) &&
                  directional_world.tilesX() == 3 && directional_world.tilesZ() == 3 &&
                  std::fabs(directional_world.terrain().originZ() + 24.0f) < 1e-4f,
              "directional tile removal test map is expanded");
        directional_world.terrain().setHeightAt(4, 12, 12.25f);
        check(directional_world.terrainMaterials().addSlot("builtin:stone") == 1 &&
                  directional_world.terrainMaterials().paint(Vec3(0.0f, 0.0f, 0.0f), 5.0f, 2.0f, 1, 1.0f, false) > 0,
              "directional tile removal paints material around the kept center");
        const float kept_weight = directional_world.terrainMaterials().weightAt(1, 12 * 24 + 4);
        check(kept_weight > 0.0f && directional_world.removeMapTiles(0, 1, 1, 1),
              "right, top and bottom tiles can be removed together");
        check(directional_world.terrain().cellsX() == 16 && directional_world.terrain().cellsZ() == 8 &&
                  directional_world.tilesX() == 2 && directional_world.tilesZ() == 1 &&
                  directional_world.tileOriginX() == 0 && directional_world.tileOriginZ() == 0 &&
                  std::fabs(directional_world.terrain().originX() + 8.0f) < 1e-4f &&
                  std::fabs(directional_world.terrain().originZ() + 8.0f) < 1e-4f,
              "right/top/bottom removal updates origins and stable tile coordinates");
        check(std::fabs(directional_world.terrain().worldHeight(0.0f, 0.0f) - 12.25f) < 1e-4f &&
                  directional_world.terrainMaterials().weightAt(1, 4 * 16 + 4) == kept_weight,
              "right/top/bottom removal preserves kept heights and material weights");
    }

    // --- single tile deletion with holes ---------------------------------
    {
        World hole_world;
        check(hole_world.init(16, 16, 4.0f) == 0 && hole_world.expandMap(0, 1, 0, 1) &&
                  hole_world.tilesX() == 2 && hole_world.tilesZ() == 2 && hole_world.activeTileCount() == 4,
              "single tile deletion test map has four tiles");
        hole_world.terrain().setHeightAt(8, 8, 17.5f);
        hole_world.terrain().setHeightAt(24, 8, 42.0f);
        check(hole_world.terrainMaterials().addSlot("builtin:stone") == 1 &&
                  hole_world.terrainMaterials().paint(Vec3(0.0f, 0.0f, 0.0f), 10.0f, 4.0f, 1, 1.0f, false) > 0 &&
                  hole_world.terrainMaterials().paint(Vec3(64.0f, 0.0f, 0.0f), 10.0f, 4.0f, 1, 1.0f, false) > 0,
              "single tile deletion paints material in kept and deleted tiles");
        const float kept_material = hole_world.terrainMaterials().weightAt(1, 8 * 32 + 8);
        check(kept_material > 0.0f && hole_world.terrainMaterials().weightAt(1, 8 * 32 + 24) > 0.0f,
              "single tile deletion material sits in both tiles");
        const int cross = hole_world.regions().createRegionAuto("Cross");
        const int only_deleted = hole_world.regions().createRegionAuto("OnlyDeleted");
        const int other = hole_world.regions().createRegionAuto("Other");
        hole_world.regions().paintWorld(hole_world.terrain(), Vec3(32.0f, 0.0f, 0.0f), 12.0f, cross);
        hole_world.regions().paintWorld(hole_world.terrain(), Vec3(64.0f, 0.0f, 0.0f), 10.0f, only_deleted);
        hole_world.regions().paintWorld(hole_world.terrain(), Vec3(0.0f, 0.0f, 64.0f), 10.0f, other);
        const int cross_cells_before = hole_world.regions().cellCount(cross);
        hole_world.refreshTileOwnership();
        check(cross_cells_before > 0 && hole_world.regions().cellCount(only_deleted) > 0 &&
                  hole_world.tileOwnership().tilesOf(kTileResourceRegion, cross).size() == 2,
              "single tile deletion test region crosses a tile boundary");
        check(hole_world.tileOwnership().add(TileCoord{1, 0}, "landmark", 77) &&
                  hole_world.tileOwnership().add(TileCoord{0, 0}, "landmark", 77),
              "single tile deletion test registers future resource");
        check(hole_world.deleteMapTile(TileCoord{1, 0}) && !hole_world.tileIsActive(TileCoord{1, 0}) &&
                  hole_world.tileIsActive(TileCoord{0, 0}) && hole_world.activeTileCount() == 3 &&
                  hole_world.tilesX() == 2 && hole_world.tilesZ() == 2,
              "arbitrary tile deletion removes only the selected tile");
        check(!hole_world.tileIsActive(TileCoord{2, 0}) && !hole_world.deleteMapTile(TileCoord{1, 0}),
              "tile deletion rejects missing or already deleted tiles");
        check(!hole_world.terrain().cellActiveAt(24, 8) && !hole_world.terrain().isWorldCellActive(64.0f, 0.0f) &&
                  hole_world.terrain().cellActiveAt(8, 8),
              "single tile deletion deactivates only its terrain cells");
        hole_world.terrain().rebuildIfDirty();
        check(hole_world.terrain().renderMesh().vertices.size() == static_cast<size_t>(33) * 33 &&
                  hole_world.terrain().renderMesh().indices.size() == static_cast<size_t>(768) * 6,
              "single tile deletion leaves a hole in the terrain mesh");
        Ray hole_ray;
        hole_ray.origin = Vec3(64.0f, 100.0f, 0.0f);
        hole_ray.dir = Vec3(0.0f, -1.0f, 0.0f);
        Vec3 hole_hit;
        check(!hole_world.terrain().raycast(hole_ray, &hole_hit), "terrain raycast ignores a deleted tile hole");
        check(std::fabs(hole_world.terrain().worldHeight(0.0f, 0.0f) - 17.5f) < 1e-4f &&
                  hole_world.terrainMaterials().weightAt(1, 8 * 32 + 8) == kept_material &&
                  hole_world.terrainMaterials().weightAt(1, 8 * 32 + 24) == 0.0f,
              "single tile deletion preserves kept heights/material and clears deleted material");
        check(hole_world.regions().find(cross) != nullptr && hole_world.regions().find(only_deleted) == nullptr &&
                  hole_world.regions().find(other) != nullptr &&
                  hole_world.regions().cellCount(cross) > 0 &&
                  hole_world.regions().cellCount(cross) < cross_cells_before,
              "single tile deletion truncates crossing regions and removes contained regions");
        check(hole_world.regions().cellCount(other) > 0 &&
                  hole_world.regions().regionAt(24, 8) == 0 && hole_world.regions().regionAt(14, 8) != 0,
              "single tile deletion clears region cells only in the removed tile");
        check(hole_world.tileOwnership().tilesOf(kTileResourceRegion, only_deleted).empty() &&
                  hole_world.tileOwnership().tilesOf(kTileResourceRegion, cross).size() == 1 &&
                  hole_world.tileOwnership().tilesOf(kTileResourceRegion, cross).front() == TileCoord{0, 0} &&
                  hole_world.tileOwnership().tilesOf("landmark", 77).size() == 1,
              "single tile deletion updates resource ownership and region tile index");

        const std::string hole_scene = hole_world.saveSceneToString();
        World hole_loaded;
        check(hole_loaded.init(8, 8, 4.0f) == 0 && hole_loaded.loadSceneFromString(hole_scene) == 0,
              "single tile deletion scene reloads");
        check(hole_loaded.tilesX() == 2 && hole_loaded.tilesZ() == 2 && hole_loaded.activeTileCount() == 3 &&
                  !hole_loaded.tileIsActive(TileCoord{1, 0}) && hole_loaded.tileIsActive(TileCoord{0, 0}) &&
                  !hole_loaded.terrain().cellActiveAt(24, 8),
              "deleted tile state round trips through the scene");
        hole_loaded.terrain().rebuildIfDirty();
        check(hole_loaded.terrain().renderMesh().indices.size() == static_cast<size_t>(768) * 6 &&
                  hole_loaded.regions().find(only_deleted) == nullptr &&
                  hole_loaded.regions().find(cross) != nullptr &&
                  hole_loaded.regions().cellCount(cross) > 0,
              "reloaded deleted tile stays excluded from terrain and regions");
        check(hole_loaded.expandMap(0, 1, 0, 0), "a map with a deleted tile can still expand");
        check(hole_loaded.tileIsActive(TileCoord{2, 0}), "expansion activates the new outer tile");
        check(!hole_loaded.tileIsActive(TileCoord{1, 0}), "expansion preserves existing deleted tile holes");
        check(hole_loaded.activeTileCount() == 5, "expansion adds to the active tile count");
        World last_tile_world;
        check(last_tile_world.init(8, 8, 4.0f) == 0 &&
                  !last_tile_world.deleteMapTile(TileCoord{0, 0}) && last_tile_world.activeTileCount() == 1,
              "the last remaining tile cannot be deleted");
    }

    // --- vegetation ---------------------------------------------------------
    {
        World vegetation_world;
        check(vegetation_world.init(16, 16, 4.0f) == 0, "vegetation test world init");
        VegetationSystem& vegetation = vegetation_world.vegetation();
        check(vegetation.types().size() == 1 && vegetation.types().front().meshes.size() == 2,
              "new world provides a default vegetation type with multiple mesh variants");
        const int type_id = vegetation.types().front().id;
        VegetationType* type = vegetation.findType(type_id);
        check(type != nullptr, "default vegetation type can be selected by stable id");
        if (type) {
            type->density = 0.5f;
            type->min_scale = 0.5f;
            type->max_scale = 2.0f;
            type->display_distance = 90.0f;
            const int painted =
                vegetation.paintWorld(vegetation_world.terrain(), Vec3(0.0f, 0.0f, 0.0f), 8.0f, type_id, false);
            check(painted > 0 && vegetation.paintedCellCount(type_id) == painted,
                  "vegetation brush records painted terrain cells");
            check(vegetation.paintWorld(vegetation_world.terrain(), Vec3(0.0f, 0.0f, 0.0f), 8.0f, type_id, false) == 0,
                  "repainting the same vegetation cells is idempotent");
            vegetation.rebuildInstancesIfNeeded(vegetation_world.terrain());
            check(!vegetation.instances().empty(), "painted vegetation generates instances");
            bool meshes_valid = true;
            bool scales_valid = true;
            bool ground_valid = true;
            bool both_variants = false;
            for (const VegetationInstance& instance : vegetation.instances()) {
                if (instance.mesh_index < 0 || instance.mesh_index >= static_cast<int>(type->meshes.size())) {
                    meshes_valid = false;
                }
                if (instance.mesh_index == 1) both_variants = true;
                if (instance.scale < type->min_scale - 1e-4f || instance.scale > type->max_scale + 1e-4f) {
                    scales_valid = false;
                }
                const float ground = vegetation_world.terrain().worldHeight(instance.position.x, instance.position.z);
                if (std::fabs(instance.position.y - ground) > 1e-3f) ground_valid = false;
            }
            check(meshes_valid && scales_valid && ground_valid,
                  "vegetation instances keep mesh variants, scale range and terrain height");
            check(both_variants, "weighted mesh variants produce more than one mesh shape");
            const size_t low_count = vegetation.instances().size();
            type->density = 1.5f;
            vegetation.markDirty();
            vegetation.rebuildInstancesIfNeeded(vegetation_world.terrain());
            check(vegetation.instances().size() > low_count, "vegetation density increases generated instances");
            type->density = 0.5f;
            type->min_scale = 2.0f;
            type->max_scale = 2.0f;
            vegetation.markDirty();
            vegetation.rebuildInstancesIfNeeded(vegetation_world.terrain());
            bool fixed_scale = true;
            for (const VegetationInstance& instance : vegetation.instances()) {
                if (std::fabs(instance.scale - 2.0f) > 1e-4f) fixed_scale = false;
            }
            check(fixed_scale, "vegetation minimum and maximum scale clamp instance scale");
            const std::string packed = vegetationPackCoverage(type->coverage);
            std::vector<unsigned char> unpacked;
            check(vegetationUnpackCoverage(packed, type->coverage.size(), &unpacked) &&
                      unpacked == type->coverage,
                  "vegetation coverage bitmap packs and unpacks losslessly");
            type->animation_enabled = true;
            type->animation_asset_id = "data/animations/grass_wind.pdanim";
            type->animation_trigger = VegetationAnimationTrigger::Proximity;
            type->animation_trigger_distance = 30.0f;
            type->use_mesh_collision = true;
            type->display_distance = 77.5f;
            type->sparse_distance = 62.5f;
            const int painted_before = vegetation.paintedCellCount(type_id);
            const std::string saved_scene = vegetation_world.saveSceneToString();
            World vegetation_loaded;
            check(vegetation_loaded.init(8, 8, 4.0f) == 0 &&
                      vegetation_loaded.loadSceneFromString(saved_scene) == 0,
                  "vegetation scene loads");
            std::string crlf_scene;
            crlf_scene.reserve(saved_scene.size() + saved_scene.size() / 16);
            for (char c : saved_scene) {
                if (c == '\n') crlf_scene += "\r\n";
                else crlf_scene.push_back(c);
            }
            World vegetation_crlf;
            check(vegetation_crlf.init(8, 8, 4.0f) == 0 &&
                      vegetation_crlf.loadSceneFromString(crlf_scene) == 0 &&
                      vegetation_crlf.vegetation().types().size() == 1,
                  "vegetation scene loads from CRLF map files");
            std::string legacy_vegetation_scene = saved_scene;
            const size_t legacy_header = legacy_vegetation_scene.find("\n1 \"草地\" ");
            if (legacy_header != std::string::npos) {
                const size_t legacy_line_end = legacy_vegetation_scene.find('\n', legacy_header + 1);
                const size_t legacy_last_space =
                    legacy_vegetation_scene.rfind(' ', legacy_line_end == std::string::npos
                                                           ? std::string::npos
                                                           : legacy_line_end);
                if (legacy_last_space != std::string::npos && legacy_line_end != std::string::npos &&
                    legacy_last_space > legacy_header) {
                    legacy_vegetation_scene.erase(legacy_last_space, legacy_line_end - legacy_last_space);
                }
            }
            World legacy_vegetation_loaded;
            const VegetationType* legacy_vegetation_type = nullptr;
            if (legacy_vegetation_loaded.init(8, 8, 4.0f) == 0 &&
                legacy_vegetation_loaded.loadSceneFromString(legacy_vegetation_scene) == 0) {
                legacy_vegetation_type = legacy_vegetation_loaded.vegetation().findType(type_id);
            }
            check(legacy_vegetation_type != nullptr &&
                      std::fabs(legacy_vegetation_type->sparse_distance - 80.0f) < 1e-4f,
                  "older vegetation scenes without a transition distance default to sparse fallback");
            const VegetationSystem& loaded = vegetation_loaded.vegetation();
            const VegetationType* loaded_type = loaded.findType(type_id);
            check(loaded.types().size() == 1 && loaded_type != nullptr, "vegetation type definition restored");
            if (loaded_type) {
                check(loaded_type->meshes.size() == 2 &&
                          loaded_type->meshes[0].mesh_asset_id == "builtin:veg_grass_tuft" &&
                          loaded_type->meshes[1].mesh_asset_id == "builtin:veg_grass_tall",
                      "vegetation mesh variants restored");
                check(loaded.paintedCellCount(type_id) == painted_before,
                      "vegetation brush coverage restored from scene");
                check(loaded_type->use_mesh_collision && loaded_type->animation_enabled &&
                          loaded_type->animation_asset_id == "data/animations/grass_wind.pdanim" &&
                          loaded_type->animation_trigger == VegetationAnimationTrigger::Proximity &&
                          std::fabs(loaded_type->display_distance - 77.5f) < 1e-4f &&
                          std::fabs(loaded_type->sparse_distance - 62.5f) < 1e-4f &&
                          std::fabs(loaded_type->min_scale - 2.0f) < 1e-4f,
                      "vegetation parameters and animation condition restored");
            }
            check(vegetation.paintWorld(vegetation_world.terrain(), Vec3(0.0f, 0.0f, 0.0f), 8.0f, type_id, true) > 0 &&
                      vegetation.paintedCellCount(type_id) == 0,
                  "vegetation erase brush removes painted cells in bulk");
            check(vegetation_world.expandMap(0, 1, 0, 0) &&
                      static_cast<int>(type->coverage.size()) ==
                          32 * 16,
                  "vegetation coverage expands with terrain tiles");
            VegetationInstance animation_instance;
            animation_instance.position = Vec3(0.0f);
            type->animation_enabled = false;
            check(!vegetationAnimationActive(*type, animation_instance, Vec3(0.0f), 0.0f),
                  "disabled vegetation animation stays inactive");
            type->animation_enabled = true;
            type->animation_trigger = VegetationAnimationTrigger::Always;
            check(vegetationAnimationActive(*type, animation_instance, Vec3(100.0f), 0.0f),
                  "always-triggered vegetation animation plays");
            type->animation_trigger = VegetationAnimationTrigger::Proximity;
            check(vegetationAnimationActive(*type, animation_instance, Vec3(10.0f), 0.0f) &&
                      !vegetationAnimationActive(*type, animation_instance, Vec3(100.0f), 0.0f),
                  "proximity-triggered vegetation animation respects trigger distance");
            type->display_distance = 100.0f;
            type->sparse_distance = 100.0f;
            VegetationInstance lod_instance;
            lod_instance.position = Vec3(0.0f);
            lod_instance.visibility_roll = 0.25f;
            check(vegetationInstanceVisible(*type, lod_instance, Vec3(100.0f, 0.0f, 0.0f)) &&
                      vegetationInstanceVisible(*type, lod_instance, Vec3(140.0f, 0.0f, 0.0f)) &&
                      !vegetationInstanceVisible(*type, lod_instance, Vec3(200.0f, 0.0f, 0.0f)),
                  "distance LOD keeps full density near and thins instances beyond display distance");
            lod_instance.visibility_roll = 0.75f;
            check(!vegetationInstanceVisible(*type, lod_instance, Vec3(150.0f, 0.0f, 0.0f)),
                  "distance LOD thins far instances using stable per-instance selection");
            type->sparse_distance = 0.0f;
            lod_instance.visibility_roll = 0.0f;
            check(!vegetationInstanceVisible(*type, lod_instance, Vec3(101.0f, 0.0f, 0.0f)),
                  "zero sparse transition hides instances beyond the full-distance range");
            MeshAsset collider_mesh;
            collider_mesh.mesh = MeshBuilder::cube();
            MaterialSlot collider_slot;
            collider_slot.material_id = "builtin:natural_grass";
            collider_mesh.materials.push_back(collider_slot);
            collider_mesh.parts.push_back({0u, static_cast<unsigned int>(collider_mesh.mesh.indices.size()), 0u});
            collider_mesh.default_collision = MeshDefaultCollision::Box;
            const auto published_collider = makeMeshAsset(std::move(collider_mesh), nullptr);
            const std::filesystem::path collider_root =
                std::filesystem::absolute("selftest_vegetation_" + std::to_string(GetCurrentProcessId()));
            const std::filesystem::path collider_path = collider_root / "data" / "meshes" / "veg_box.pdmesh";
            std::error_code collider_ec;
            std::filesystem::create_directories(collider_path.parent_path(), collider_ec);
            std::string collider_error;
            check(published_collider &&
                      saveMeshAsset(collider_path.u8string(), *published_collider, &collider_error),
                  "vegetation collision mesh fixture saved");
            vegetation_world.asset_root = collider_root.u8string();
            const int collider_type =
                vegetation.addType("Collider Grass", "data/meshes/veg_box.pdmesh", false);
            VegetationType* collider_definition = vegetation.findType(collider_type);
            check(collider_definition != nullptr, "vegetation type can reference a project static mesh");
            if (collider_definition) {
                collider_definition->density = 0.25f;
                collider_definition->use_mesh_collision = true;
                collider_definition->animation_enabled = false;
                check(vegetation.paintWorld(vegetation_world.terrain(), Vec3(0.0f, 0.0f, 0.0f), 8.0f,
                                            collider_type, false) > 0,
                      "project-mesh vegetation can be painted");
                vegetation.rebuildInstancesIfNeeded(vegetation_world.terrain());
                const int collider_instances = vegetation.instanceCountForType(collider_type);
                const int physics_bodies = vegetation_world.rebuildPhysicsFromScene();
                check(collider_instances > 0 && physics_bodies >= collider_instances,
                      "vegetation collision toggle creates static mesh collider bodies");
            }
            const int isolated_id = vegetation.addType("Isolated", "builtin:veg_grass_tall", false);
            VegetationType* isolated_definition = vegetation.findType(isolated_id);
            int isolated_index = -1;
            for (int i = 0; i < static_cast<int>(vegetation.types().size()); ++i) {
                if (vegetation.types()[static_cast<size_t>(i)].id == isolated_id) isolated_index = i;
            }
            if (isolated_definition && isolated_index >= 0) {
                isolated_definition->density = 0.5f;
                check(vegetation.paintWorld(vegetation_world.terrain(), Vec3(-20.0f, 0.0f, 0.0f), 4.0f,
                                            isolated_id, false) > 0,
                      "a second vegetation type paints its own coverage");
                vegetation.rebuildInstancesIfNeeded(vegetation_world.terrain());
                int isolated_instances = 0;
                bool isolated_positions = true;
                for (const VegetationInstance& instance : vegetation.instances()) {
                    if (instance.type_index != isolated_index) continue;
                    ++isolated_instances;
                    if (instance.position.x > -10.0f) isolated_positions = false;
                }
                check(isolated_instances > 0 && isolated_positions,
                      "vegetation type coverage and generated instances stay independent");
            }
            std::filesystem::remove_all(collider_root, collider_ec);
        }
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

        // 组件父子关系与设置参数继承（手工 Actor，不带自动碰撞体组件，保持组件数量断言简单）
        std::shared_ptr<Actor> hierarchy_ptr = std::make_shared<Actor>();
        hierarchy_ptr->setPosition(Vec3(-30.0f, 8.0f, 20.0f));
        hierarchy_ptr->addComponent(std::make_shared<StaticMeshComponent>(PrimitiveKind::Sphere));
        Actor& hierarchy_actor = world.addActor(hierarchy_ptr);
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

        // v12 灯光记录在带引号的名称后结束，没有投影属性；v12 场景用旧版同行组件格式，这里构造无物体场景。
        std::ostringstream legacy;
        legacy << "cec_scene 12\n";
        legacy << "grid " << world.terrain().cellsX() << ' ' << world.terrain().cellsZ() << ' '
               << world.terrain().cellSize() << "\n";
        const std::vector<float>& heights = world.terrain().heights();
        legacy << "heights " << heights.size() << "\n";
        for (float h : heights) legacy << h << ' ';
        legacy << "\nregiondefs 1\n0 1 0 0 0 None\ncells " << world.regions().cells().size() << "\n";
        for (int cell : world.regions().cells()) legacy << cell << ' ';
        legacy << "\nactors 0\n";
        legacy << "sun 1 -0.55 -0.72 -0.42 1 0.94 0.82 1.45 0.35 0.25 0.3 0.5\n";
        legacy << "lights 1\nspot 0 9 2 0 -1 0 1 1 1 2 40 30 2 \"Old lamp\"\n";
        const auto generation = loaded.sceneGeneration();
        check(loaded.loadSceneFromString(legacy.str()) == 0 && loaded.lights().size() == 1 &&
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
        project.maps()[0].camera_x = 12.5f;
        project.maps()[0].camera_y = 34.0f;
        project.maps()[0].camera_z = -8.25f;
        project.maps()[0].camera_distance = 88.0f;
        project.maps()[0].camera_yaw = 1.25f;
        project.maps()[0].camera_pitch = -0.2f;
        project.viewState().show_regions = false;
        project.viewState().show_light_gizmos = false;
        const std::string path = "selftest_project.stgproj";
        check(project.saveToFile(path) == 0, "project saved");
        check(std::filesystem::exists(std::filesystem::u8path("data/maps/map_a.stgmap")),
              "project map resource file written");
        Project loaded;
        check(loaded.loadFromFile(path) == 0, "project loaded");
        check(loaded.name() == "SelfTest Project", "project name restored");
        check(loaded.maps().size() == 2, "project maps restored");
        check(loaded.maps().size() == 2 && loaded.maps()[0].name == "Map A" && loaded.maps()[1].name == "Map B",
              "project map names restored");
        check(loaded.activeMap() == 1, "project active map restored");
        check(loaded.resourceDirectory() == "data", "project resource directory restored");
        check(loaded.maps().size() == 2 && !loaded.maps()[0].resource_path.empty(), "project map resource path stored");
        check(loaded.maps().size() == 2 && std::fabs(loaded.maps()[0].camera_x - 12.5f) < 1e-4f &&
                  std::fabs(loaded.maps()[0].camera_y - 34.0f) < 1e-4f &&
                  std::fabs(loaded.maps()[0].camera_z + 8.25f) < 1e-4f &&
                  std::fabs(loaded.maps()[0].camera_distance - 88.0f) < 1e-4f &&
                  std::fabs(loaded.maps()[0].camera_yaw - 1.25f) < 1e-4f &&
                  std::fabs(loaded.maps()[0].camera_pitch + 0.2f) < 1e-4f,
              "per-map editor camera restored");
        check(!loaded.viewState().show_regions && !loaded.viewState().show_light_gizmos,
              "project view visibility flags restored");
        World reloaded;
        reloaded.init(8, 8, 1.0f);
        check(loaded.maps().size() == 2 && reloaded.loadSceneFromString(loaded.maps()[1].scene_text) == 0,
              "project map scene loads");
        project.maps()[0].name = "Map A Renamed";
        check(project.saveToFile(path) == 0, "renamed project saved");
        check(std::filesystem::exists(std::filesystem::u8path("data/maps/map_a_renamed.stgmap")),
              "renamed map resource file written");
        check(!std::filesystem::exists(std::filesystem::u8path("data/maps/map_a.stgmap")),
              "stale map resource removed after rename");
        Project renamed;
        check(renamed.loadFromFile(path) == 0 && renamed.maps()[0].name == "Map A Renamed",
              "renamed project loaded");
        project.maps()[0].name = "  Boss  Room (2)!! ";
        check(project.saveToFile(path) == 0, "normalized project saved");
        check(std::filesystem::exists(std::filesystem::u8path("data/maps/boss_room_2.stgmap")),
              "map file name normalized to snake case");
        check(!std::filesystem::exists(std::filesystem::u8path("data/maps/map_a_renamed.stgmap")),
              "old normalized file removed after rename");
        project.removeMap(0);
        check(project.saveToFile(path) == 0, "project saved after map removal");
        check(!std::filesystem::exists(std::filesystem::u8path("data/maps/boss_room_2.stgmap")),
              "removed map resource deleted");
        check(std::filesystem::exists(std::filesystem::u8path("data/maps/map_b.stgmap")),
              "remaining map resource kept");
        Project after_remove;
        check(after_remove.loadFromFile(path) == 0 && after_remove.maps().size() == 1,
              "project loaded after map removal");
        std::remove(path.c_str());
        std::error_code cleanup_ec;
        std::filesystem::remove_all(std::filesystem::u8path("data"), cleanup_ec);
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
        check(script.hasFunction("logScreenInfo") && script.hasFunction("logFileInfo"),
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
  local handle = ::fetchObject("handle_name");
  return handle;
}

void do_nothing() {
  ::logScreenDebug("joined {}", joined);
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
            "  void call() { ::logScreenInfo(\"Call call call.\"); }\n"
            "}\n"
            "void run() { ::logScreenInfo(\"Run run run.\"); }\n";
        const std::string entry_source =
            "package entry;\n"
            "import test_package;\n"
            "var use_import() { return multiply(imported_value, 6); }\n";
        const std::string grammar_source =
            "\n\n"
            "# PD Script 语法介绍示例\n"
            "# 号注释\n\n"
            "package test_grammar;\n\n"
            "import test_package; # 引入其它文件\n\n"
            "# 没有主入口，不追求图灵完备，只作为本编辑器的胶水语言\n\n"
            "# 函数定义\n"
            "# 带返回参数\n"
            "var fooBar(test_var_1, test_var_2) {\n"
            "  ::logScreenInfo(\"{} and {}.\", test_var_1, test_var_2);\n"
            "  ::logFileInfo(\"{} and {}.\", test_var_1, test_var_2);\n"
            "  return test_var_1 + test_var_2;\n"
            "}\n\n"
            "class FooClass {\n"
            "  void testFunc() {\n"
            "    ::logScreenInfo(\"Hello.\");\n"
            "    local test_var = fooBar(1, 2);\n"
            "    ::logScreenInfo(\"{}\", test_var);\n"
            "    test_param_ = test_var;\n"
            "  }\n\n"
            "  var test_param_; # 弱类型\n"
            "}\n\n"
            "var happy_global = 100;\n"
            "void testFunc() {\n"
            "  local object = new FooClass;\n"
            "  object.testFunc();\n"
            "  ::logFileInfo(\"Happy result {}\", fooBar(1, happy_global));\n"
            "  # PD内核函数调用\n"
            "  local object_core = ::fetchObject(\"test_object_name\");\n"
            "}\n\n"
            "void testPackage() {\n"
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
        check(grammar.hasFunction("testPackage") && grammar.runFunction("testPackage", {}, &result) == 0,
              "script grammar testPackage executes");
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
  periodic_id = ::setTimer("on_tick", 0.01);
  ::setTimeout("on_later", 0.03);
  ::postAsync("on_post");
}
void stop_timers() { ::cancelTimer(periodic_id); }
void start_lambda_timers() {
  lambda_periodic_id = ::setTimer(lambda() { lambda_ticks = lambda_ticks + 1; }, 0.01);
  ::setTimeout(lambda() { lambda_delay = lambda_delay + 1; }, 0.03);
  ::postAsync(lambda() { lambda_post = lambda_post + 1; });
  local offset = 100;
  ::setTimeout(lambda() { lambda_captured = lambda_captured + offset; }, 0.01);
}
void stop_lambda_timers() { ::cancelTimer(lambda_periodic_id); }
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
        World terrain_move_world;
        check(terrain_move_world.init(32, 32, 4.0f) == 0, "terrain move world init");
        terrain_move_world.terrain().reset(0.0f);
        core::Actor& grounded = terrain_move_world.spawnPrimitive(PrimitiveKind::Cube, core::Vec3(0.0f, 2.5f, 0.0f));
        const int grounded_id = grounded.id();
        check(terrain_move_world.moveActorSimple(grounded_id, core::Vec3(0.0f, -5.0f, 0.0f), 2.0f, true) == 0 &&
                  terrain_move_world.isActorMoving(grounded_id),
              "moveActorSimple terrain stop starts movement");
        for (int i = 0; i < 20; ++i) terrain_move_world.update(0.25f);
        check(!terrain_move_world.isActorMoving(grounded_id) &&
                  grounded.position().y >= 0.4f && grounded.position().y <= 0.7f,
              "moveActorSimple stops on terrain surface instead of sinking underground");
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
            "package level_one;\n"
            "var trace = \"\";\n"
            "void initMap() { trace = trace + \"init;\"; }\n"
            "void gameStart() { trace = trace + \"start;\"; }\n"
            "void destroy() { trace = trace + \"destroy;\"; local h = ::host_value(); }\n"
            "var read_host() { return ::host_value(); }\n";
        const std::string only_init_source =
            "package only_init;\n"
            "var inited = false;\n"
            "void initMap() { inited = true; }\n";
        const std::string broken_hook_source =
            "package broken_hook;\n"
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

        // 地图脚本文件管理：创建/改名/删除，并验证 package 与地图资源名一致。
        {
            const std::filesystem::path project_dir = map_script_dir / "proj";
            Project project;
            project.setScriptDirectory("script");
            ProjectMap old_map;
            old_map.name = "Level One";
            old_map.resource_path = "maps/level_one.stgmap";
            const std::filesystem::path old_script = mapScriptPathFor(project_dir, project, old_map);
            check(old_script.filename().u8string() == "map_level_one.pdscript",
                  "map script path derived from map resource name");
            std::string error;
            check(ensureMapScriptFile(project_dir, project, old_map, &error) && std::filesystem::is_regular_file(old_script),
                  "ensureMapScriptFile creates default map script");
            MapScript renamed_script;
            check(renamed_script.setScriptDirectory(old_script.parent_path().u8string()) == 0 &&
                      renamed_script.loadForMap(old_map.resource_path) == 0 && renamed_script.hasScript(),
                  "generated default map script loads and passes package check");
            check(renamed_script.destroy() == 0, "generated default map script unloads");
            // 写入用户内容（自定义钩子），改名为新地图名后内容保留且 package 更新。
            {
                std::ofstream out(old_script, std::ios::binary | std::ios::trunc);
                out << "package level_one;\n\nvoid initMap() {\n  local marker = 1;\n}\n";
            }
            ProjectMap new_map;
            new_map.name = "Level Two";
            new_map.resource_path = "maps/level_two.stgmap";
            const std::filesystem::path new_script = mapScriptPathFor(project_dir, project, new_map);
            check(renameMapScriptFile(project_dir, project, old_map, new_map),
                  "renameMapScriptFile migrates map script");
            check(!std::filesystem::exists(old_script) && std::filesystem::is_regular_file(new_script),
                  "old map script removed and new script created by rename");
            std::string text;
            {
                std::ifstream in(new_script, std::ios::binary);
                std::stringstream buffer;
                buffer << in.rdbuf();
                text = buffer.str();
            }
            check(text.find("package level_two;") != std::string::npos && text.find("package level_one;") == std::string::npos &&
                      text.find("marker") != std::string::npos,
                  "renamed map script keeps content and updates package");
            MapScript updated_script;
            const int set_dir = updated_script.setScriptDirectory(new_script.parent_path().u8string());
            const int load = set_dir == 0 ? updated_script.loadForMap(new_map.resource_path) : -99;
            if (load != 0) std::fprintf(stderr, "renamed map script load error: %s\n", updated_script.lastError().c_str());
            check(set_dir == 0 && load == 0, "renamed map script loads with new resource name");
            check(updated_script.destroy() == 0, "renamed map script unloads");
            removeMapScriptFile(project_dir, project, new_map);
            check(!std::filesystem::exists(new_script), "removeMapScriptFile deletes map script");

            // 旧版本遗留场景：改名后旧脚本（用户内容）与新建的默认模板脚本同时存在，
            // 再次改名时应以旧脚本内容为准替换模板，旧脚本被移除。
            ProjectMap legacy_old;
            legacy_old.name = "Legacy Map";
            legacy_old.resource_path = "maps/legacy_map.stgmap";
            ProjectMap legacy_new;
            legacy_new.name = "Legacy Map Renamed";
            legacy_new.resource_path = "maps/legacy_map_renamed.stgmap";
            const std::filesystem::path legacy_old_script = mapScriptPathFor(project_dir, project, legacy_old);
            const std::filesystem::path legacy_new_script = mapScriptPathFor(project_dir, project, legacy_new);
            std::filesystem::create_directories(legacy_old_script.parent_path(), map_script_ec);
            {
                std::ofstream out(legacy_old_script, std::ios::binary);
                out << "package legacy_map;\n\nvoid initMap() {\n  local user_value = 42;\n}\n";
            }
            check(ensureMapScriptFile(project_dir, project, legacy_new, &error) &&
                      std::filesystem::is_regular_file(legacy_new_script),
                  "legacy leftover default script created");
            check(renameMapScriptFile(project_dir, project, legacy_old, legacy_new),
                  "renameMapScriptFile replaces leftover default script with bound script");
            check(!std::filesystem::exists(legacy_old_script), "legacy old script removed after replacement");
            {
                std::ifstream in(legacy_new_script, std::ios::binary);
                std::stringstream buffer;
                buffer << in.rdbuf();
                const std::string text = buffer.str();
                check(text.find("user_value") != std::string::npos && text.find("package legacy_map_renamed;") != std::string::npos,
                      "bound script content preserved over leftover template");
            }
            removeMapScriptFile(project_dir, project, legacy_new);
        }

        std::filesystem::remove_all(map_script_dir, map_script_ec);
    }

    // --- script class inheritance -------------------------------------------------
    {
        ScriptInterpreter inherit_script;
        inherit_script.init();
        const std::string inherit_source =
            "class BaseClass {\n"
            "  var value = 3;\n"
            "  var getValue() { return value; }\n"
            "}\n"
            "class ChildClass : BaseClass {\n"
            "  var getValue() { return super.getValue() + 4; }\n"
            "}\n"
            "var checkInheritance() { local item = new ChildClass; return item.getValue(); }\n";
        check(inherit_script.loadSource("inherit_test.pdscript", inherit_source) == 0,
              "script class inheritance loads");
        ScriptValue inherit_result;
        check(inherit_script.runFunction("checkInheritance", {}, &inherit_result) == 0 && inherit_result.isInt() &&
                  inherit_result.asInt() == 7,
              "script class super method call works");
        bool found_child = false;
        for (const ScriptClassDesc& desc : inherit_script.listClasses()) {
            if (desc.name == "ChildClass" && desc.base_name == "BaseClass") found_child = true;
        }
        check(found_child, "script class base metadata recorded");
        check(inherit_script.loadSource("bad_inherit.pdscript", "class BadClass : BaseClass, OtherClass {}") != 0,
              "multiple script class inheritance rejected");
    }

    // --- pdclass new syntax: typed component fields, $:: parent/native calls, lifecycle builtins ---
    {
        ScriptInterpreter pd_script;
        pd_script.init();
        const std::string pd_source =
            "package selftest_pdclasses;\n"
            "class BasePd : Actor {\n"
            "  StaticMeshComponent m1;\n"
            "  StaticMeshComponent m2;\n"
            "  void init() {\n"
            "    $::addComponent(m1);\n"
            "    $::addChildComponent(m1, m2);\n"
            "  }\n"
            "  void onGameStart() { ::logScreenInfo(\"base start\"); }\n"
            "}\n"
            "class ChildPd : BasePd {\n"
            "  void init() { $::init(); }\n"
            "  void onGameStart() { $::onGameStart(); }\n"
            "}\n"
            "class PlainPd : Actor {\n"
            "}\n";
        check(pd_script.loadSource("pdclass_new_syntax.pdscript", pd_source) == 0,
              "pdclass new syntax with typed fields and $:: calls loads");
        check(pd_script.hasClassMethod("PlainPd", "init") && pd_script.hasClassMethod("PlainPd", "destroy") &&
                  pd_script.hasClassMethod("PlainPd", "onGameStart"),
              "lifecycle builtins available on every pdclass");
        {
            Actor actor;
            ScriptValue instance;
            check(pd_script.createClassInstance("BasePd", &actor, "Actor", &instance) == 0,
                  "pdclass instance binds native Actor");
            check(pd_script.callClassMethod(instance, "init") == 0 && actor.components().size() == 2,
                  "pdclass init calls native addComponent/addChildComponent");
            Component* first = actor.components().size() > 0 ? actor.components()[0].get() : nullptr;
            Component* second = actor.components().size() > 1 ? actor.components()[1].get() : nullptr;
            check(first && second && dynamic_cast<StaticMeshComponent*>(first) != nullptr &&
                      second->parent() == first,
                  "pdclass native addChildComponent builds component hierarchy");
            check(pd_script.callClassMethod(instance, "onGameStart") == 0 &&
                      pd_script.callClassMethod(instance, "destroy") == 0,
                  "pdclass lifecycle methods dispatch");
            ScriptValue plain_instance;
            Actor plain_actor;
            check(pd_script.createClassInstance("PlainPd", &plain_actor, "Actor", &plain_instance) == 0 &&
                      pd_script.callClassMethod(plain_instance, "init") == 0 &&
                      pd_script.callClassMethod(plain_instance, "destroy") == 0,
                  "default pdclass lifecycle builtins are no-ops");
        }
        {
            Actor actor;
            ScriptValue instance;
            check(pd_script.createClassInstance("ChildPd", &actor, "Actor", &instance) == 0 &&
                      pd_script.callClassMethod(instance, "init") == 0 && actor.components().size() == 2,
                  "derived pdclass $::init calls base pdclass override");
            check(pd_script.callClassMethod(instance, "onGameStart") == 0,
                  "derived pdclass $::onGameStart calls base pdclass override");
        }
        {
            check(pd_script.loadSource("pdclass_member_init.pdscript",
                                       "class ListInitPd : Actor {\n"
                                       "  values = { 1, 2, 3, 4 };\n"
                                       "  default_scale = { 2, 2, 2 };\n"
                                       "  StaticMeshComponent m;\n"
                                       "}\n") == 0,
                  "class member list initializer syntax loads");
            Actor list_actor;
            ScriptValue list_instance;
            check(pd_script.createClassInstance("ListInitPd", &list_actor, "Actor", &list_instance) == 0,
                  "class member list initializer instance creates");
            ScriptValue values;
            check(pd_script.getInstanceField(list_instance, "values", &values) && values.isArray() &&
                      values.asArray().size() == 4 && values.asArray()[0].asInt() == 1 &&
                      values.asArray()[3].asInt() == 4,
                  "class member list initializer initializes array field");
            ScriptValue scale_value;
            check(pd_script.getInstanceField(list_instance, "default_scale", &scale_value) &&
                      scale_value.isArray() && scale_value.asArray().size() == 3 &&
                      scale_value.asArray()[0].asInt() == 2,
                  "class member vector initializer stores parameters");
        }
    }

    // --- physics: collider components and automatic generation -------------------
    {
        World pw;
        std::string error;
        check(pw.init(8, 8, 4.0f) == 0, "physics world init");
        Actor& cube = pw.spawnPrimitive(PrimitiveKind::Cube, Vec3(0.0f, 5.0f, 0.0f));
        const StaticMeshComponent* cube_mesh = cube.getComponent<StaticMeshComponent>();
        ColliderComponent* cube_col = cube.getComponent<ColliderComponent>();
        check(cube_col != nullptr && cube_col->parent() == cube_mesh && cube.physics().enabled &&
                  cube.physics().motion == ActorMotionType::Static,
              "spawn primitive creates collider child component with static physics enabled");
        const ColliderShape& cube_shape = cube_col->ensureShape(cube.scale());
        check(cube_shape.kind == ColliderShapeKind::Box && cube_shape.parts.size() == 1 &&
                  std::fabs(cube_shape.parts[0].half.x - 0.5f) < 1e-4f,
              "cube collider is analytic box");

        Actor& sphere = pw.spawnPrimitive(PrimitiveKind::Sphere, Vec3(-20.0f, 5.0f, 0.0f));
        ColliderComponent* sphere_col = sphere.getComponent<ColliderComponent>();
        sphere_col->ensureShape(sphere.scale());
        check(sphere_col->shape().kind == ColliderShapeKind::Sphere &&
                  std::fabs(sphere_col->shape().parts[0].radius - 0.5f) < 1e-4f,
              "sphere collider is analytic sphere");
        sphere.setScale(Vec3(2.0f));
        sphere_col->ensureShape(sphere.scale());
        check(std::fabs(sphere_col->shape().parts[0].radius - 1.0f) < 1e-4f,
              "collider shape rebuilds for actor scale change");

        Actor& cylinder = pw.spawnPrimitive(PrimitiveKind::Cylinder, Vec3(20.0f, 5.0f, 0.0f));
        cylinder.getComponent<ColliderComponent>()->ensureShape(cylinder.scale());
        check(cylinder.getComponent<ColliderComponent>()->shape().kind == ColliderShapeKind::Cylinder,
              "cylinder collider is analytic cylinder");

        Actor& cone = pw.spawnPrimitive(PrimitiveKind::Cone, Vec3(0.0f, 5.0f, 20.0f));
        ColliderComponent* cone_col = cone.getComponent<ColliderComponent>();
        cone_col->ensureShape(cone.scale());
        check(cone_col->shape().kind == ColliderShapeKind::ConvexHull && cone_col->shape().parts.size() == 1 &&
                  cone_col->shape().parts[0].verts.size() >= 4 && cone_col->shape().parts[0].verts.size() <= 16,
              "cone collider abstracted to low-vertex convex hull");

        Actor& pyramid = pw.spawnPrimitive(PrimitiveKind::Pyramid, Vec3(0.0f, 5.0f, -20.0f));
        ColliderComponent* pyramid_col = pyramid.getComponent<ColliderComponent>();
        pyramid_col->ensureShape(pyramid.scale());
        check(pyramid_col->shape().kind == ColliderShapeKind::ConvexHull &&
                  pyramid_col->shape().parts[0].verts.size() == 5,
              "pyramid collider is 5-vertex convex hull");

        Actor& torus = pw.spawnPrimitive(PrimitiveKind::Torus, Vec3(20.0f, 5.0f, 20.0f));
        ColliderComponent* torus_col = torus.getComponent<ColliderComponent>();
        torus_col->ensureShape(torus.scale());
        check(torus_col->shape().kind == ColliderShapeKind::Compound && torus_col->shape().parts.size() >= 8,
              "torus collider is a compound ring (non-convex topology)");

        Actor& stretched = pw.spawnPrimitive(PrimitiveKind::Cube, Vec3(-40.0f, 5.0f, 0.0f));
        stretched.setScale(Vec3(10.0f, 1.0f, 1.0f));
        ColliderComponent* stretched_col = stretched.getComponent<ColliderComponent>();
        stretched_col->ensureShape(stretched.scale());
        check(std::fabs(stretched_col->shape().parts[0].half.x - 5.0f) < 1e-3f &&
                  std::fabs(stretched_col->shape().parts[0].half.y - 0.5f) < 1e-3f,
              "non-uniform scale is baked into collider shape");

        // 独立挂载（无父组件、无网格体 Actor）的碰撞体
        Actor independent;
        auto independent_owner = std::make_shared<ColliderComponent>();
        independent_owner->setSourcePrimitive(PrimitiveKind::Sphere);
        ColliderComponent* independent_col =
            dynamic_cast<ColliderComponent*>(independent.addComponent(independent_owner));
        check(independent_col != nullptr && independent_col->parent() == nullptr &&
                  independent_col->owner() == &independent,
              "collider can be attached independently without a mesh parent");
        independent_col->ensureShape(independent.scale());
        check(independent_col->shape().kind == ColliderShapeKind::Sphere,
              "standalone collider resolves explicit source primitive");

        Actor preset_actor;
        auto preset_owner = std::make_shared<ColliderComponent>();
        preset_owner->setShapePreset(ColliderShapePreset::Box);
        ColliderComponent* preset_col =
            dynamic_cast<ColliderComponent*>(preset_actor.addComponent(preset_owner));
        preset_col->ensureShape(preset_actor.scale());
        check(preset_col->shape().kind == ColliderShapeKind::Box && preset_col->shape().parts.size() == 1 &&
                  !preset_col->wireSegments().empty(),
              "explicit box preset builds a collider without a mesh source");
        preset_col->setLocalScale(Vec3(1.0f, 2.0f, 1.0f));
        preset_col->setShapePreset(ColliderShapePreset::Capsule);
        preset_col->ensureShape(preset_actor.scale());
        check(preset_col->shape().kind == ColliderShapeKind::Capsule && preset_col->shape().parts.size() == 1 &&
                  preset_col->shape().parts[0].radius > 0.49f && preset_col->shape().parts[0].half_height > 0.99f &&
                  preset_col->wireSegments().size() >= 48,
              "explicit capsule preset builds a capsule with curved wireframe");
        preset_col->setLocalScale(Vec3(1.0f));
        preset_col->setShapePreset(ColliderShapePreset::Sphere);
        preset_col->ensureShape(preset_actor.scale());
        check(preset_col->shape().kind == ColliderShapeKind::Sphere &&
                  preset_col->shape().parts[0].radius > 0.49f && preset_col->wireSegments().size() >= 24,
              "explicit sphere preset builds a sphere with curved wireframe");
        preset_col->setLocalScale(Vec3(1.0f, 2.0f, 1.0f));
        preset_col->setShapePreset(ColliderShapePreset::Cylinder);
        preset_col->ensureShape(preset_actor.scale());
        check(preset_col->shape().kind == ColliderShapeKind::Cylinder &&
                  preset_col->shape().parts[0].radius > 0.49f &&
                  preset_col->shape().parts[0].half_height > 0.99f && preset_col->wireSegments().size() >= 48,
              "explicit cylinder preset builds a cylinder with curved wireframe");
        check(std::string(colliderShapePresetKey(ColliderShapePreset::Cylinder)) == "cylinder" &&
                  colliderShapePresetFromKey("cylinder") == ColliderShapePreset::Cylinder,
              "cylinder collider preset key round trips");
        World capsule_world;
        capsule_world.init(8, 8, 4.0f);
        Actor& capsule_actor = capsule_world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0.0f, 5.0f, 0.0f));
        ColliderComponent* capsule_collider = capsule_actor.getComponent<ColliderComponent>();
        capsule_collider->setShapePreset(ColliderShapePreset::Capsule);
        capsule_collider->setLocalScale(Vec3(1.0f, 2.0f, 1.0f));
        capsule_world.update(1.0f / 60.0f);
        const RigidBody* capsule_body = capsule_world.physics().findBody(capsule_actor.id());
        bool capsule_proxy = capsule_body != nullptr && capsule_body->parts.size() >= 2;
        if (capsule_proxy) {
            for (const ConvexPart& part : capsule_body->parts) {
                if (part.kind != ColliderShapeKind::Sphere) capsule_proxy = false;
            }
        }
        check(capsule_proxy, "capsule collider builds a multi-sphere physics proxy");
        Actor none_mesh_actor;
        auto none_mesh = std::make_shared<StaticMeshComponent>(PrimitiveKind::Cube);
        none_mesh_actor.addComponent(none_mesh);
        MeshAsset none_asset;
        none_asset.mesh = MeshBuilder::cube();
        none_asset.parts.push_back({0, static_cast<unsigned>(none_asset.mesh.indices.size()), 0});
        const auto none_resource = makeMeshAsset(std::move(none_asset), &error);
        none_mesh->setMeshResource(none_resource, "none_default.pdmesh");
        auto none_collider = std::make_shared<ColliderComponent>();
        none_collider->setShapePreset(ColliderShapePreset::Box);
        none_mesh_actor.addChildComponent(none_mesh.get(), none_collider);
        check(none_resource && none_resource->default_collision == MeshDefaultCollision::None &&
                  none_collider->ensureShape(none_mesh_actor.scale()).kind == ColliderShapeKind::Box,
              "explicit collider preset ignores mesh default-collision none");

        // 参数修改与克隆独立性
        const int rev_before = cube_col->revision();
        cube_col->setFrictionDynamic(0.25f);
        cube_col->setTrigger(true);
        check(cube_col->revision() > rev_before && std::fabs(cube_col->frictionDynamic() - 0.25f) < 1e-6f &&
                  cube_col->trigger(),
              "collider parameter changes bump revision");
        std::vector<std::shared_ptr<Actor>> snapshot = pw.cloneActors();
        ColliderComponent* cloned_col = nullptr;
        for (const std::shared_ptr<Actor>& actor : snapshot) {
            if (actor && actor->id() == cube.id()) cloned_col = actor->getComponent<ColliderComponent>();
        }
        check(cloned_col != nullptr && cloned_col != cube_col && cloned_col->trigger() &&
                  std::fabs(cloned_col->frictionDynamic() - 0.25f) < 1e-6f,
              "actor clone copies collider component parameters");
        cloned_col->setFrictionDynamic(0.9f);
        check(std::fabs(cube_col->frictionDynamic() - 0.25f) < 1e-6f,
              "cloned collider is independent of original");

        // 存档往返（v16）
        cube.physics().motion = ActorMotionType::Dynamic;
        cube.physics().manual_mass = true;
        cube.physics().mass = 123.0f;
        cube.physics().linear_damping = 0.1f;
        cube.physics().lock_rotation = true;
        if (StaticMeshComponent* cube_mesh = cube.getComponent<StaticMeshComponent>()) {
            cube_mesh->setLocalOffset(Vec3(1.0f, 2.0f, 3.0f));
            cube_mesh->setLocalRotation(Vec3(0.1f, 0.2f, 0.3f));
            cube_mesh->setLocalScale(Vec3(2.0f, 3.0f, 4.0f));
        }
        cube_col->setShapePreset(ColliderShapePreset::Box);
        const std::string saved = pw.saveSceneToString();
        check(saved.rfind("cec_scene 17", 0) == 0, "scene saved in v17 format");
        World reloaded;
        reloaded.init(8, 8, 4.0f);
        check(reloaded.loadSceneFromString(saved) == 0, "v16 scene with colliders loaded");
        Actor* reloaded_cube = reloaded.findActor(cube.id());
        ColliderComponent* reloaded_col =
            reloaded_cube ? reloaded_cube->getComponent<ColliderComponent>() : nullptr;
        StaticMeshComponent* reloaded_mesh =
            reloaded_cube ? reloaded_cube->getComponent<StaticMeshComponent>() : nullptr;
        check(reloaded_cube != nullptr && reloaded_col != nullptr &&
                  reloaded_cube->physics().enabled && reloaded_cube->physics().motion == ActorMotionType::Dynamic &&
                  reloaded_cube->physics().manual_mass && std::fabs(reloaded_cube->physics().mass - 123.0f) < 1e-3f &&
                  reloaded_cube->physics().lock_rotation && std::fabs(reloaded_cube->physics().linear_damping - 0.1f) < 1e-3f,
              "actor physics parameters restored from v16 scene");
        check(reloaded_col != nullptr && reloaded_col->trigger() &&
                  std::fabs(reloaded_col->frictionDynamic() - 0.25f) < 1e-6f &&
                  reloaded_col->parent() != nullptr &&
                  reloaded_col->parent()->typeKey() == std::string("static_mesh"),
              "collider component and its mesh parent restored from v16 scene");
        check(reloaded_col != nullptr && reloaded_col->shapePreset() == ColliderShapePreset::Box,
              "collider preset restored from saved scene");
        check(reloaded_mesh != nullptr && std::fabs(reloaded_mesh->localOffset().x - 1.0f) < 1e-5f &&
                  std::fabs(reloaded_mesh->localOffset().y - 2.0f) < 1e-5f &&
                  std::fabs(reloaded_mesh->localRotation().z - 0.3f) < 1e-5f &&
                  std::fabs(reloaded_mesh->localScale().y - 3.0f) < 1e-5f,
              "static mesh component local transform restored from v16 scene");

        // 旧版场景（v12）加载时为网格体 Actor 补建碰撞体并启用静态物理
        World legacy_physics;
        legacy_physics.init(8, 8, 4.0f);
        std::ostringstream old_scene;
        old_scene << "cec_scene 12\n";
        old_scene << "grid 8 8 4\n";
        old_scene << "heights 81\n";
        for (int i = 0; i < 81; ++i) old_scene << "0 ";
        old_scene << "\nregiondefs 1\n0 1 0 0 0 None\ncells 64\n";
        for (int i = 0; i < 64; ++i) old_scene << "0 ";
        old_scene << "\nactors 1\n";
        old_scene << "1 10 2 20 0 0 0 1 1 1 0.5 0.5 0.5 \"OldCube\" actor 1 static_mesh -1 cube\n";
        old_scene << "sun 1 -0.55 -0.72 -0.42 1 0.94 0.82 1.45 0.35 0.25 0.3 0.5\n";
        old_scene << "lights 0\n";
        check(legacy_physics.loadSceneFromString(old_scene.str()) == 0, "legacy v12 scene loaded");
        const Actor* old_actor = legacy_physics.findActor(1);
        const ColliderComponent* old_col =
            old_actor ? old_actor->getComponent<ColliderComponent>() : nullptr;
        check(old_actor != nullptr && old_col != nullptr && old_actor->physics().enabled &&
                  old_actor->physics().motion == ActorMotionType::Static,
              "legacy scene backfills collider component and enables static physics");

        // 碰撞体积（空气墙）：无可见网格体、独立碰撞体、静态阻挡动态物体、可序列化
        World cv;
        check(cv.init(16, 16, 4.0f) == 0, "collision volume world init");
        cv.physics().setGravity(Vec3(0.0f));
        std::shared_ptr<Actor> wall_actor = std::make_shared<Actor>();
        wall_actor->setPosition(Vec3(5.0f, 10.0f, 0.0f));
        wall_actor->setColor(Vec3(0.25f, 0.80f, 0.90f));
        wall_actor->physics().enabled = true;
        wall_actor->physics().motion = ActorMotionType::Static;
        auto wall_collider = std::make_shared<ColliderComponent>();
        wall_collider->setSourcePrimitive(PrimitiveKind::Cube);
        wall_actor->addComponent(wall_collider);
        Actor& wall = cv.addActor(wall_actor);
        wall.setScale(Vec3(1.0f, 6.0f, 10.0f));
        check(wall.getComponent<StaticMeshComponent>() == nullptr &&
                  wall.getComponent<ColliderComponent>() != nullptr && wall.physics().enabled &&
                  wall.physics().motion == ActorMotionType::Static,
              "collision volume has collider without visible mesh");
        check(wall.rootComponent() == wall.getComponent<ColliderComponent>() &&
                  wall.rootComponent() != nullptr && wall.rootComponent()->parent() == nullptr,
              "collision volume actor root component is its collider");
        const ColliderShape& wall_shape = wall.getComponent<ColliderComponent>()->ensureShape(wall.scale());
        check(wall_shape.kind == ColliderShapeKind::Box &&
                  std::fabs(wall_shape.local_bounds.min.x + 0.5f) < 1e-3f &&
                  std::fabs(wall_shape.local_bounds.max.x - 0.5f) < 1e-3f,
              "collision volume uses box collider scaled by actor scale");
        Actor& puck = cv.spawnPrimitive(PrimitiveKind::Sphere, Vec3(0.0f, 10.0f, 0.0f));
        puck.physics().motion = ActorMotionType::Dynamic;
        puck.physics().angular_damping = 0.0f;
        puck.getComponent<ColliderComponent>()->setRestitution(0.0f);
        puck.getComponent<ColliderComponent>()->setFrictionStatic(0.0f);
        puck.getComponent<ColliderComponent>()->setFrictionDynamic(0.0f);
        const int puck_id = puck.id();
        cv.update(1e-5f);
        if (RigidBody* body = cv.physics().findBody(puck_id)) body->velocity = Vec3(8.0f, 0.0f, 0.0f);
        const float cv_frame = 1.0f / 60.0f + 1e-5f;
        for (int i = 0; i < 120; ++i) cv.update(cv_frame);
        const Actor* puck_final = cv.findActor(puck_id);
        check(puck_final != nullptr && puck_final->position().x <= 4.02f && puck_final->position().x > 2.0f,
              "air wall blocks dynamic sphere");
        const std::string cv_saved = cv.saveSceneToString();
        World cv_loaded;
        cv_loaded.init(16, 16, 4.0f);
        check(cv_loaded.loadSceneFromString(cv_saved) == 0, "scene with collision volume loads");
        const Actor* loaded_wall = cv_loaded.findActor(wall.id());
        check(loaded_wall != nullptr && loaded_wall->getComponent<StaticMeshComponent>() == nullptr &&
                  loaded_wall->getComponent<ColliderComponent>() != nullptr && loaded_wall->physics().enabled,
              "collision volume round-trips through scene serialization");
    }

    // --- physics: free fall, resting, momentum conservation, friction, stacking -----
    {
        World dyn;
        check(dyn.init(32, 32, 4.0f) == 0, "dynamics world init");
        Actor& ball = dyn.spawnPrimitive(PrimitiveKind::Sphere, Vec3(0.0f, 100.0f, 0.0f));
        ball.physics().motion = ActorMotionType::Dynamic;
        ball.physics().angular_damping = 0.0f;
        const int ball_id = ball.id();
        const float frame = 1.0f / 60.0f + 1e-5f;
        for (int i = 0; i < 60; ++i) dyn.update(frame);
        const float expected_y = 100.0f - 0.5f * 9.81f;
        check(std::fabs(ball.position().y - expected_y) < 0.01f, "dynamic body free fall matches 0.5 g t^2");
        const RigidBody* ball_body = dyn.physics().findBody(ball_id);
        check(ball_body != nullptr && std::fabs(ball_body->velocity.y + 9.81f) < 0.05f,
              "dynamic body velocity equals g t");

        // 落地静止：球落到平地上不穿地、不弹飞
        Actor& drop = dyn.spawnPrimitive(PrimitiveKind::Sphere, Vec3(4.0f, 10.0f, 0.0f));
        drop.physics().motion = ActorMotionType::Dynamic;
        drop.physics().angular_damping = 0.0f;
        for (int i = 0; i < 240; ++i) dyn.update(frame);
        const float ground_height = dyn.terrain().worldHeight(4.0f, 0.0f);
        check(std::fabs(drop.position().y - (ground_height + 0.5f)) < 0.03f,
              "dynamic sphere rests on terrain without sinking");

        // 暂停冻结
        const float frozen_y = ball.position().y;
        dyn.setPaused(true);
        for (int i = 0; i < 30; ++i) dyn.update(frame);
        check(std::fabs(ball.position().y - frozen_y) < 1e-5f, "physics freezes while world is paused");
        dyn.setPaused(false);
    }
    {
        // 动量守恒：等质量对心弹性碰撞（e = 1）交换速度
        World elastic;
        elastic.init(8, 8, 4.0f);
        elastic.physics().setGravity(Vec3(0.0f));
        Actor& a1 = elastic.spawnPrimitive(PrimitiveKind::Sphere, Vec3(-5.0f, 50.0f, 0.0f));
        Actor& a2 = elastic.spawnPrimitive(PrimitiveKind::Sphere, Vec3(5.0f, 50.0f, 0.0f));
        a1.physics().motion = ActorMotionType::Dynamic;
        a2.physics().motion = ActorMotionType::Dynamic;
        a1.physics().angular_damping = 0.0f;
        a2.physics().angular_damping = 0.0f;
        a1.getComponent<ColliderComponent>()->setRestitution(1.0f);
        a2.getComponent<ColliderComponent>()->setRestitution(1.0f);
        a1.getComponent<ColliderComponent>()->setFrictionStatic(0.0f);
        a1.getComponent<ColliderComponent>()->setFrictionDynamic(0.0f);
        a2.getComponent<ColliderComponent>()->setFrictionStatic(0.0f);
        a2.getComponent<ColliderComponent>()->setFrictionDynamic(0.0f);
        const int id1 = a1.id();
        const int id2 = a2.id();
        const float frame = 1.0f / 60.0f + 1e-5f;
        elastic.update(1e-5f);
        RigidBody* b1 = elastic.physics().findBody(id1);
        RigidBody* b2 = elastic.physics().findBody(id2);
        check(b1 != nullptr && b2 != nullptr && std::fabs(b1->mass - b2->mass) < 1e-2f && b1->mass > 1.0f,
              "rigid bodies built with density-derived equal masses");
        if (b1 && b2) {
            b1->velocity = Vec3(4.0f, 0.0f, 0.0f);
            b2->velocity = Vec3(-4.0f, 0.0f, 0.0f);
            const float momentum_before = b1->mass * b1->velocity.x + b2->mass * b2->velocity.x;
            const float energy_before =
                0.5f * b1->mass * dot(b1->velocity, b1->velocity) + 0.5f * b2->mass * dot(b2->velocity, b2->velocity);
            for (int i = 0; i < 200; ++i) elastic.update(frame);
            b1 = elastic.physics().findBody(id1);
            b2 = elastic.physics().findBody(id2);
            const float momentum_after = b1->mass * b1->velocity.x + b2->mass * b2->velocity.x;
            const float energy_after =
                0.5f * b1->mass * dot(b1->velocity, b1->velocity) + 0.5f * b2->mass * dot(b2->velocity, b2->velocity);
            check(std::fabs(b1->velocity.x + 4.0f) < 0.2f && std::fabs(b2->velocity.x - 4.0f) < 0.2f,
                  "elastic equal-mass collision swaps velocities");
            check(std::fabs(momentum_after - momentum_before) < 1e-2f * std::max(1.0f, std::fabs(momentum_before)) &&
                      std::fabs(energy_after - energy_before) < 0.05f * energy_before,
                  "elastic collision conserves linear momentum and kinetic energy");
        }

        // 非弹性碰撞（e = 0）：等质量共速、动量守恒
        World inelastic;
        inelastic.init(8, 8, 4.0f);
        inelastic.physics().setGravity(Vec3(0.0f));
        Actor& c1 = inelastic.spawnPrimitive(PrimitiveKind::Sphere, Vec3(-5.0f, 50.0f, 0.0f));
        Actor& c2 = inelastic.spawnPrimitive(PrimitiveKind::Sphere, Vec3(5.0f, 50.0f, 0.0f));
        c1.physics().motion = ActorMotionType::Dynamic;
        c2.physics().motion = ActorMotionType::Dynamic;
        c1.physics().angular_damping = 0.0f;
        c2.physics().angular_damping = 0.0f;
        c1.getComponent<ColliderComponent>()->setRestitution(0.0f);
        c2.getComponent<ColliderComponent>()->setRestitution(0.0f);
        c1.getComponent<ColliderComponent>()->setFrictionStatic(0.0f);
        c1.getComponent<ColliderComponent>()->setFrictionDynamic(0.0f);
        c2.getComponent<ColliderComponent>()->setFrictionStatic(0.0f);
        c2.getComponent<ColliderComponent>()->setFrictionDynamic(0.0f);
        const int cid1 = c1.id();
        const int cid2 = c2.id();
        inelastic.update(1e-5f);
        RigidBody* ib1 = inelastic.physics().findBody(cid1);
        RigidBody* ib2 = inelastic.physics().findBody(cid2);
        if (ib1 && ib2) {
            ib1->velocity = Vec3(4.0f, 0.0f, 0.0f);
            ib2->velocity = Vec3(-4.0f, 0.0f, 0.0f);
            for (int i = 0; i < 200; ++i) inelastic.update(frame);
            ib1 = inelastic.physics().findBody(cid1);
            ib2 = inelastic.physics().findBody(cid2);
            check(std::fabs(ib1->velocity.x) < 0.1f && std::fabs(ib2->velocity.x) < 0.1f,
                  "inelastic equal-mass collision merges to common velocity");
            const float momentum_after = ib1->mass * ib1->velocity.x + ib2->mass * ib2->velocity.x;
            check(std::fabs(momentum_after) < 0.05f, "inelastic collision conserves linear momentum");
        }
    }
    {
        // 摩擦：斜面静止判据 tan(theta) <= mu_s
        auto runSlope = [](float angle_deg, float* out_travel, float* out_speed) {
            World world;
            world.init(8, 8, 4.0f);
            const float angle = angle_deg * kDegToRad;
            Actor& ramp = world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0.0f, 20.0f, 0.0f));
            ramp.setScale(Vec3(20.0f, 1.0f, 20.0f));
            ramp.setRotation(Vec3(0.0f, 0.0f, angle));
            ramp.getComponent<ColliderComponent>()->setFrictionStatic(0.6f);
            ramp.getComponent<ColliderComponent>()->setFrictionDynamic(0.5f);
            const Vec3 normal = Mat4::rotationZ(angle).transformVector(Vec3(0.0f, 1.0f, 0.0f));
            const Vec3 start = Vec3(0.0f, 20.0f, 0.0f) + normal * 1.0f;
            Actor& box = world.spawnPrimitive(PrimitiveKind::Cube, start);
            box.setRotation(Vec3(0.0f, 0.0f, angle));
            box.physics().motion = ActorMotionType::Dynamic;
            box.physics().angular_damping = 0.0f;
            box.getComponent<ColliderComponent>()->setFrictionStatic(0.6f);
            box.getComponent<ColliderComponent>()->setFrictionDynamic(0.5f);
            const int box_id = box.id();
            const float frame = 1.0f / 60.0f + 1e-5f;
            for (int i = 0; i < 150; ++i) world.update(frame);
            const Actor* final_actor = world.findActor(box_id);
            const Vec3 delta = final_actor ? (final_actor->position() - start) : Vec3(0.0f);
            *out_travel = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
            const RigidBody* body = world.physics().findBody(box_id);
            *out_speed = body ? length(body->velocity) : 0.0f;
        };
        float low_travel = 0.0f, low_speed = 0.0f;
        float high_travel = 0.0f, high_speed = 0.0f;
        runSlope(20.0f, &low_travel, &low_speed);
        runSlope(50.0f, &high_travel, &high_speed);
        check(low_travel < 0.05f, "box stays at rest on slope below static friction angle");
        check(high_travel > 1.0f && high_speed > 0.5f, "box slides on slope above static friction angle");
    }
    {
        // 堆叠稳定与休眠
        World stack;
        stack.init(16, 16, 4.0f);
        const int layers = 4;
        std::vector<int> ids;
        for (int i = 0; i < layers; ++i) {
            Actor& box = stack.spawnPrimitive(PrimitiveKind::Cube, Vec3(0.0f, 1.0f + 2.0f * static_cast<float>(i), 0.0f));
            box.setScale(Vec3(2.0f, 2.0f, 2.0f));
            box.physics().motion = ActorMotionType::Dynamic;
            ids.push_back(box.id());
        }
        const float frame = 1.0f / 60.0f + 1e-5f;
        for (int i = 0; i < 360; ++i) stack.update(frame);
        bool stable = true;
        bool all_asleep = true;
        for (int i = 0; i < layers; ++i) {
            const Actor* actor = stack.findActor(ids[static_cast<size_t>(i)]);
            if (!actor) {
                stable = false;
                break;
            }
            const float expected_y = 1.0f + 2.0f * static_cast<float>(i);
            if (std::fabs(actor->position().y - expected_y) > 0.1f ||
                std::fabs(actor->position().x) > 0.1f || std::fabs(actor->position().z) > 0.1f) {
                stable = false;
            }
            const RigidBody* body = stack.physics().findBody(ids[static_cast<size_t>(i)]);
            if (!body || body->awake) all_asleep = false;
        }
        check(stable, "stacked boxes stay stable");
        check(all_asleep, "stacked boxes fall asleep after settling");
    }

    // --- material system ----------------------------------------------------
    {
        MaterialLibrary library;
        const MaterialAsset* default_material = library.findBuiltin("default");
        check(default_material != nullptr && library.findBuiltin("pbr") != nullptr &&
                  library.findBuiltin("classic") != nullptr && library.findBuiltin("terrain") != nullptr,
              "builtin materials registered");
        const MaterialAsset* terrain_builtin = library.find("builtin:terrain_default");
        check(materialClassInheritsFrom("terrain_material", "material") &&
                  !materialClassInheritsFrom("material", "terrain_material") &&
                  terrain_builtin && materialSupportsTerrainParameters(*terrain_builtin) &&
                  default_material && !materialSupportsTerrainParameters(*default_material),
              "terrain material class inherits from material class and gates terrain parameters");
        check(library.isReadOnly("builtin:pbr") && !library.isReadOnly("project:test"),
              "builtin materials are read-only");
        std::string error;
        const std::string generated = generateMaterialPixelShader(createDefaultMaterial("project:test", "test"), &error);
        check(!generated.empty() && generated.find("EvaluateMaterial") != std::string::npos &&
                  generated.find("PS_Mesh") != std::string::npos,
              "default material generates HLSL pixel shader");

        bool builtin_sources_ok = true;
        for (const MaterialAsset* material : library.builtinMaterials()) {
            if (!material) continue;
            std::string err;
            if (generateMaterialPixelShader(*material, &err).empty()) {
                builtin_sources_ok = false;
                std::printf("[FAIL] builtin material %s shader: %s\n", material->id.c_str(), err.c_str());
            }
            if (material->blend == MaterialBlend::Cutout &&
                generateMaterialShadowShader(*material, "cutoff", &err).empty()) {
                builtin_sources_ok = false;
            }
        }
        check(builtin_sources_ok, "all builtin materials generate pixel and shadow shaders");
        {
            Microsoft::WRL::ComPtr<ID3DBlob> blob;
            Microsoft::WRL::ComPtr<ID3DBlob> compile_errors;
            const HRESULT hr = D3DCompile(generated.data(), generated.size(), "selftest_material", nullptr, nullptr,
                                          "PS_Mesh", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob,
                                          &compile_errors);
            check(SUCCEEDED(hr) && blob != nullptr, "generated material HLSL compiles to ps_5_0");
            if (FAILED(hr) && compile_errors) {
                std::printf("[FAIL] material shader compile: %s\n",
                            static_cast<const char*>(compile_errors->GetBufferPointer()));
            }
            const MaterialAsset pbr_builtin = createBuiltinMaterial("pbr");
            const std::string pbr_source = generateMaterialPixelShader(pbr_builtin, &error);
            Microsoft::WRL::ComPtr<ID3DBlob> pbr_blob;
            Microsoft::WRL::ComPtr<ID3DBlob> pbr_errors;
            const HRESULT pbr_hr = D3DCompile(pbr_source.data(), pbr_source.size(), "selftest_pbr", nullptr, nullptr,
                                              "PS_Mesh", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &pbr_blob,
                                              &pbr_errors);
            const std::string pbr_shadow = generateMaterialShadowShader(pbr_builtin, "cutoff", &error);
            Microsoft::WRL::ComPtr<ID3DBlob> shadow_blob;
            Microsoft::WRL::ComPtr<ID3DBlob> shadow_errors;
            const HRESULT shadow_hr = D3DCompile(pbr_shadow.data(), pbr_shadow.size(), "selftest_pbr_shadow", nullptr,
                                                 nullptr, "PS_Cutout", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                                 &shadow_blob, &shadow_errors);
            check(SUCCEEDED(pbr_hr) && pbr_blob != nullptr && SUCCEEDED(shadow_hr) && shadow_blob != nullptr,
                  "builtin pbr pixel and cutout shadow shaders compile");
        }

        MaterialAsset bad_type = createDefaultMaterial("project:bad_type", "bad_type");
        bad_type.graph.nodes[0].type = "unknown_node";
        error.clear();
        check(!validateMaterialGraph(bad_type, &error), "unknown material node type rejected");

        MaterialAsset cyclic = createDefaultMaterial("project:cycle", "cycle");
        MaterialNode a = MaterialNode();
        a.id = 200;
        a.type = "multiply";
        MaterialNode b = MaterialNode();
        b.id = 201;
        b.type = "multiply";
        cyclic.graph.nodes.push_back(a);
        cyclic.graph.nodes.push_back(b);
        cyclic.graph.links.push_back(MaterialLink{200, 0, 201, 0});
        cyclic.graph.links.push_back(MaterialLink{201, 0, 200, 0});
        error.clear();
        check(!validateMaterialGraph(cyclic, &error), "cyclic material graph rejected");

        MaterialAsset duplicate_input = createDefaultMaterial("project:dup", "dup");
        const MaterialNode* output = findMaterialOutput(duplicate_input);
        duplicate_input.graph.links.push_back(MaterialLink{3, 0, output ? output->id : 100, 0});
        error.clear();
        check(!validateMaterialGraph(duplicate_input, &error), "duplicate input link rejected");

        MaterialAsset custom = createDefaultMaterial("project:Custom", "Custom");
        MaterialNode param;
        param.id = 300;
        param.type = "param_color";
        param.name = "tint";
        param.value = Vec4(0.2f, 0.4f, 0.6f, 1.0f);
        custom.graph.nodes.push_back(param);
        MaterialNode tex;
        tex.id = 301;
        tex.type = "texture_sample";
        tex.name = "base_map";
        tex.texture = "textures/a.png";
        custom.graph.nodes.push_back(tex);
        custom.blend = MaterialBlend::Cutout;
        if (!custom.graph.links.empty()) {
            custom.graph.links[0].points.push_back(Vec2{12.5f, -8.0f});
            custom.graph.links[0].points.push_back(Vec2{48.0f, 12.0f});
        }
        const std::string text = serializeMaterial(custom);
        MaterialAsset parsed;
        error.clear();
        check(parseMaterial(text, &parsed, &error) && parsed.name == "Custom" &&
                  parsed.graph.nodes.size() == custom.graph.nodes.size() &&
                  parsed.graph.links.size() == custom.graph.links.size() &&
                  !parsed.graph.links.empty() && parsed.graph.links[0].points.size() == 2 &&
                  std::fabs(parsed.graph.links[0].points[0].x - 12.5f) < 1e-4f &&
                  materialGraphKey(parsed) == materialGraphKey(custom) && parsed.blend == MaterialBlend::Cutout,
              "material serialization round trip");
        {
            MaterialAsset terrain_copy = createBuiltinMaterial("terrain_default");
            terrain_copy.id = "project:TerrainCopy";
            terrain_copy.name = "TerrainCopy";
            MaterialAsset parsed_terrain;
            std::string terrain_error;
            check(parseMaterial(serializeMaterial(terrain_copy), &parsed_terrain, &terrain_error) &&
                      parsed_terrain.material_class == "terrain_material" &&
                      materialSupportsTerrainParameters(parsed_terrain),
                  "terrain material class survives serialization");
        }

        MaterialAsset instance = custom;
        instance.name = "Inst";
        instance.id = "instance:Inst";
        instance.is_instance = true;
        instance.base_material_id = "project:Custom";
        instance.instance_texture_overrides.push_back(
            MaterialTextureOverride{"base_map", "data/textures/b.pdtexture#normal"});
        const std::string instance_text = serializeMaterial(instance);
        MaterialAsset parsed_instance;
        error.clear();
        check(parseMaterial(instance_text, &parsed_instance, &error) && parsed_instance.is_instance &&
                  parsed_instance.instance_texture_overrides.size() == 1 &&
                  parsed_instance.instance_texture_overrides[0].name == "base_map" &&
                  parsed_instance.instance_texture_overrides[0].path == "data/textures/b.pdtexture#normal",
              "material instance texture override round trip");
        MaterialAsset resolved = custom;
        resolved.is_instance = true;
        resolved.instance_texture_overrides = parsed_instance.instance_texture_overrides;
        applyMaterialInstanceOverrides(&resolved);
        const MaterialNode* resolved_tex = findMaterialNode(resolved, 301);
        const MaterialNode* base_tex = findMaterialNode(custom, 301);
        check(resolved_tex && resolved_tex->texture == "data/textures/b.pdtexture#normal" && base_tex &&
                  base_tex->texture == "textures/a.png",
              "material instance texture override applies without changing base");

        Surface pbr_surface;
        pbr_surface.pbr = true;
        pbr_surface.metallic = 0.7f;
        pbr_surface.roughness = 0.25f;
        pbr_surface.emission = 1.5f;
        pbr_surface.cutoff = 0.4f;
        pbr_surface.color_map = "tex/c.png";
        MaterialSlot legacy = convertLegacySurface(pbr_surface);
        check(legacy.material_id == "builtin:pbr" && legacy.findParam("metallic") &&
                  std::fabs(legacy.findParam("metallic")->value.x - 0.7f) < 1e-5f &&
                  legacy.findParam("cutoff") && std::fabs(legacy.findParam("cutoff")->value.x - 0.4f) < 1e-5f &&
                  legacy.findTexture("color_map") && legacy.findTexture("color_map")->path == "tex/c.png",
              "legacy pbr surface migrates to builtin material with overrides");
        Surface classic_surface;
        check(convertLegacySurface(classic_surface).material_id == "builtin:classic",
              "legacy classic surface migrates to builtin classic material");
        check(effectiveMaterialSlot(MaterialSlot(), pbr_surface).material_id == "builtin:pbr",
              "empty material slot falls back to legacy surface");

        World material_world;
        material_world.init(8, 8, 4.0f);
        Actor& material_actor = material_world.spawnPrimitive(PrimitiveKind::Cube, Vec3(0.0f, 1.0f, 0.0f));
        StaticMeshComponent* mesh = material_actor.getComponent<StaticMeshComponent>();
        check(mesh != nullptr, "material test actor has mesh component");
        if (mesh) {
            mesh->surface.pbr = true;
            mesh->surface.roughness = 0.33f;
            mesh->surface.color_map = "tex/c.png";
            mesh->material = convertLegacySurface(mesh->surface);
            mesh->material.setParam("metallic", Vec4(0.25f, 0.25f, 0.25f, 1.0f));
        }
        material_world.terrainMaterial().material_id = "project:Custom";
        const std::string saved_v17 = material_world.saveSceneToString();
        World loaded_v17;
        loaded_v17.init(8, 8, 4.0f);
        check(loaded_v17.loadSceneFromString(saved_v17) == 0, "v17 scene with material slots loads");
        const Actor* loaded_actor = loaded_v17.actors().empty() ? nullptr : loaded_v17.actors().front().get();
        const StaticMeshComponent* loaded_mesh =
            loaded_actor ? loaded_actor->getComponent<StaticMeshComponent>() : nullptr;
        check(loaded_mesh != nullptr && loaded_mesh->material.material_id == "builtin:pbr" &&
                  loaded_mesh->material.findParam("metallic") &&
                  std::fabs(loaded_mesh->material.findParam("metallic")->value.x - 0.25f) < 1e-5f &&
                  loaded_mesh->material.findTexture("color_map") &&
                  loaded_mesh->material.findTexture("color_map")->path == "tex/c.png" &&
                  loaded_v17.terrainMaterial().material_id == "project:Custom",
              "v17 material slots round trip");

        // 旧档（v16）迁移：去掉材质段并把版本改回 16，加载时应由旧 Surface 推导材质槽。
        std::string legacy_scene;
        std::istringstream source(saved_v17);
        std::string line;
        while (std::getline(source, line)) {
            if (line.rfind("cec_scene 17", 0) == 0) {
                legacy_scene += "cec_scene 16\n";
                continue;
            }
            if (line.rfind("terrain_material ", 0) == 0 || line.rfind("surface_material ", 0) == 0 ||
                line.rfind("terrain_materials ", 0) == 0) continue;
            legacy_scene += line + "\n";
        }
        World loaded_v16;
        loaded_v16.init(8, 8, 4.0f);
        check(loaded_v16.loadSceneFromString(legacy_scene) == 0, "legacy v16 scene without material section loads");
        const Actor* legacy_actor = loaded_v16.actors().empty() ? nullptr : loaded_v16.actors().front().get();
        const StaticMeshComponent* legacy_mesh =
            legacy_actor ? legacy_actor->getComponent<StaticMeshComponent>() : nullptr;
        check(legacy_mesh != nullptr && legacy_mesh->material.material_id == "builtin:pbr" &&
                  legacy_mesh->material.findParam("roughness") &&
                  std::fabs(legacy_mesh->material.findParam("roughness")->value.x - 0.33f) < 1e-5f &&
                  legacy_mesh->material.findTexture("color_map") &&
                  legacy_mesh->material.findTexture("color_map")->path == "tex/c.png" &&
                  loaded_v16.terrainMaterial().material_id == "builtin:terrain_default",
              "v16 scene migrates legacy surface to builtin material slots");

        // 地形多材质层：材质槽 + 涂抹权重栅格（绘制、擦除、移除槽、序列化往返与混合着色器生成）。
        {
            World layer_world;
            layer_world.init(8, 8, 4.0f);
            TerrainMaterialSet& layers = layer_world.terrainMaterials();
            check(layers.slotCount() == 1 && layers.weightAt(0, 0) == 1.0f && !layers.hasOverlay(),
                  "terrain material set defaults to single base layer");
            check(layers.slots()[0].material_id == "builtin:terrain_default",
                  "new terrain base slot uses the extracted default terrain material");
            check(!layers.removeSlot(0) && layers.slotCount() == 1, "base terrain material slot cannot be removed");
            {
                MaterialLibrary default_lib;
                default_lib.ensureBuiltins();
                const MaterialAsset* default_terrain = default_lib.find("builtin:terrain_default");
                std::string default_error;
                const std::string default_source =
                    default_terrain ? generateMaterialPixelShader(*default_terrain, &default_error) : std::string();
                check(default_terrain && default_terrain->classic && validateMaterialGraph(*default_terrain, &default_error),
                      "default terrain material graph is valid");
                check(!default_source.empty() && default_source.find("CecSmoothStep") != std::string::npos,
                      "default terrain material compiles to a procedural height/slope shader");
                check(default_lib.find("builtin:terrain") == default_terrain,
                      "legacy terrain material id resolves to the merged terrain material");
                bool has_snow_line = false;
                bool has_cliff_threshold = false;
                if (default_terrain) {
                    for (const MaterialParamInfo& info : enumerateMaterialParams(*default_terrain)) {
                        if (info.name == "snow_line") has_snow_line = true;
                        if (info.name == "cliff_threshold") has_cliff_threshold = true;
                    }
                }
                check(has_snow_line && has_cliff_threshold &&
                          default_source.find("CecSmoothStep") != std::string::npos,
                      "terrain material exposes snow line and cliff threshold parameters");
            }
            check(layers.addSlot("builtin:stone") == 1 && layers.addSlot("builtin:stone") == 1,
                  "terrain material slot appended once for same material");
            check(layers.addSlot("builtin:wood") == 2, "second terrain material slot appended");
            for (int i = 0; i < 8; ++i) layers.addSlot("missing:" + std::to_string(i));
            check(layers.slotCount() == kMaxTerrainMaterialSlots, "terrain material slots capped");
            layers.reset(8, 8);
            layers.addSlot("builtin:stone");
            const int painted = layers.paint(Vec3(0.0f, 0.0f, 0.0f), 12.0f, 4.0f, 1, 1.0f, false);
            check(painted > 0 && layers.hasOverlay(), "terrain material brush paints overlay weights");
            const int center = 4 * 8 + 4;
            // 行政区式硬覆盖：笔刷命中格子整格归属该槽（权重 1），底材为 0；未命中的格子保持底材。
            check(layers.weightAt(1, center) == 1.0f && layers.weightAt(0, center) == 0.0f,
                  "painted cell fully covered by layer material");
            check(layers.weightAt(0, 0) == 1.0f && layers.weightAt(1, 0) == 0.0f, "unpainted corner keeps base");
            float total = 0.0f;
            for (int layer = 0; layer < layers.slotCount(); ++layer) total += layers.weightAt(layer, center);
            check(std::fabs(total - 1.0f) < 1e-4f, "terrain weights are normalized");
            const int erased = layers.paint(Vec3(0.0f, 0.0f, 0.0f), 12.0f, 4.0f, 0, 1.0f, false);
            check(erased > 0 && layers.weightAt(1, center) == 0.0f && layers.weightAt(0, center) == 1.0f,
                  "base layer brush erases overlay");
            layers.paint(Vec3(0.0f, 0.0f, 0.0f), 12.0f, 4.0f, 1, 1.0f, false);
            layers.paint(Vec3(14.0f, 0.0f, 14.0f), 12.0f, 4.0f, 1, 1.0f, false);
            check(layers.weightAt(1, 6 * 8 + 6) > 0.9f, "second region painted");
            layers.paint(Vec3(14.0f, 0.0f, 14.0f), 12.0f, 4.0f, 1, 1.0f, true);
            check(layers.weightAt(1, 6 * 8 + 6) == 0.0f, "reverse brush erases overlay");
            layers.paint(Vec3(0.0f, 0.0f, 0.0f), 120.0f, 4.0f, 1, 1.0f, false);
            layers.addSlot("builtin:wood");
            layers.paint(Vec3(4.0f, 0.0f, 4.0f), 14.0f, 4.0f, 2, 1.0f, false);
            std::vector<unsigned char> packed;
            layers.packSplatTexture(8, 8, &packed);
            // 硬覆盖：同一格只属于一个槽，splat 纹理对应通道为满值、另一槽通道为 0。
            check(packed.size() == 8u * 8u * 4u && packed[(0 * 8 + 0) * 4 + 0] > 200 && packed[(4 * 8 + 3) * 4 + 1] > 200,
                  "splat texture packs slot weights into matching channels");
            check(packed[(4 * 8 + 4) * 4 + 1] > 200 && packed[(4 * 8 + 4) * 4 + 0] == 0,
                  "splat texture channels hold per-slot weights without blending");
            layers.paint(Vec3(4.0f, 0.0f, 4.0f), 14.0f, 4.0f, 2, 1.0f, true);
            check(layers.weightAt(2, center) == 0.0f, "reverse brush erases painted slot weight");
            layers.paint(Vec3(4.0f, 0.0f, 4.0f), 14.0f, 4.0f, 2, 1.0f, false);
            // 槽重命名：首尾空白裁剪、空名称保留、删除槽时随槽一起移动。
            layers.setSlotName(0, "  草地  ");
            layers.setSlotName(2, "Wood");
            check(layers.slotName(0) == "草地" && layers.slotName(2) == "Wood" && layers.slotName(1).empty(),
                  "terrain material slot names trimmed and stored");
            layers.setSlotName(1, "Temporary");
            check(layers.removeSlot(1) && layers.slotCount() == 2 && layers.slots()[1].material_id == "builtin:wood",
                  "removing terrain slot compacts slots");
            check(layers.slotName(0) == "草地" && layers.slotName(1) == "Wood",
                  "slot names follow slot removal");
            float sum = 0.0f;
            for (int layer = 0; layer < layers.slotCount(); ++layer) sum += layers.weightAt(layer, center);
            check(std::fabs(sum - 1.0f) < 1e-4f, "weights remain normalized after slot removal");
            check(layers.weightAt(1, center) > 0.99f, "remaining slot keeps weights after removal");

            const std::string saved = layer_world.saveSceneToString();
            World loaded_layer_world;
            loaded_layer_world.init(8, 8, 4.0f);
            check(loaded_layer_world.loadSceneFromString(saved) == 0, "terrain material layers round trip");
            check(loaded_layer_world.terrainMaterials().slotCount() == 2 &&
                      loaded_layer_world.terrainMaterials().slots()[1].material_id == "builtin:wood" &&
                      loaded_layer_world.terrainMaterials().slotName(0) == "草地" &&
                      loaded_layer_world.terrainMaterials().slotName(1) == "Wood" &&
                      std::fabs(loaded_layer_world.terrainMaterials().weightAt(1, center) - 1.0f) < 0.01f,
                  "terrain material layers restored from scene");

            // 行政区式涂抹：一次落笔整格归属，重复涂抹不叠加、不冲淡；擦除直接归还底色槽。
            {
                TerrainMaterialSet board;
                board.reset(16, 16);
                board.addSlot("builtin:stone");
                const int c = 8 * 16 + 8;
                board.paint(Vec3(0.0f, 0.0f, 0.0f), 9.0f, 4.0f, 1, 1.0f, false);
                check(board.weightAt(1, c) == 1.0f && board.weightAt(0, c) == 0.0f,
                      "one stroke assigns the whole cell to the slot");
                // 重复涂抹（即使低强度）结果不变，继续是 1。
                board.paint(Vec3(0.0f, 0.0f, 0.0f), 9.0f, 4.0f, 1, 1.0f, false);
                check(board.weightAt(1, c) == 1.0f, "repeated paint keeps the full cell assignment");
                // 半径内整格命中、半径外整格保持底材，没有柔边累积。
                check(board.weightAt(1, 8 * 16 + 11) == 0.0f && board.weightAt(0, 8 * 16 + 11) == 1.0f,
                      "cells outside the brush stay on base material");
                // 第二槽涂同一格：直接覆盖归属，不与前一槽混合。
                board.addSlot("builtin:wood");
                board.paint(Vec3(0.0f, 0.0f, 0.0f), 9.0f, 4.0f, 2, 1.0f, false);
                check(board.weightAt(2, c) == 1.0f && board.weightAt(1, c) == 0.0f && board.weightAt(0, c) == 0.0f,
                      "painting another slot overwrites the cell instead of blending");
                // 擦除：命中格子直接归还底色槽。
                board.paint(Vec3(0.0f, 0.0f, 0.0f), 9.0f, 4.0f, 0, 1.0f, false);
                check(board.weightAt(1, c) == 0.0f && board.weightAt(2, c) == 0.0f && board.weightAt(0, c) == 1.0f,
                      "erase returns painted cells to the base slot");
                // 覆盖范围严格由笔刷半径决定：强度不缩放半径（低强度也不能让遮罩缩水/刷不出来），
                // 调大半径则命中更多格子。
                TerrainMaterialSet strength_set;
                strength_set.reset(16, 16);
                strength_set.addSlot("builtin:stone");
                strength_set.paint(Vec3(0.0f, 0.0f, 0.0f), 12.0f, 4.0f, 1, 0.25f, false);
                check(strength_set.weightAt(1, c) == 1.0f && strength_set.weightAt(1, 8 * 16 + 10) == 1.0f,
                      "low brush strength still covers the whole brush radius");
                strength_set.clearWeights();
                strength_set.paint(Vec3(0.0f, 0.0f, 0.0f), 4.5f, 4.0f, 1, 1.0f, false);
                check(strength_set.weightAt(1, c) == 1.0f && strength_set.weightAt(1, 8 * 16 + 10) == 0.0f,
                      "smaller brush radius covers fewer cells");
                strength_set.clearWeights();
                strength_set.paint(Vec3(0.0f, 0.0f, 0.0f), 12.0f, 4.0f, 1, 1.0f, false);
                check(strength_set.weightAt(1, 8 * 16 + 10) == 1.0f,
                      "larger brush radius covers more cells");
            }
            // 序列化：硬覆盖权重 0/1 往返；旧版 8 位 splat 格式仍可读。
            {
                TerrainMaterialSet precise;
                precise.reset(8, 8);
                precise.addSlot("builtin:stone");
                const int c = 4 * 8 + 4;
                precise.paint(Vec3(0.0f, 0.0f, 0.0f), 12.0f, 4.0f, 1, 1.0f, false);
                const float assigned = precise.weightAt(1, c);
                check(assigned == 1.0f, "stroke assigns hard weight");
                TerrainMaterialSet reloaded;
                check(reloaded.deserialize(8, 8, precise.serialize()), "16-bit splat serialization parses");
                check(std::fabs(reloaded.weightAt(1, c) - assigned) < 0.0003f, "16-bit splat serialization keeps weights");
                // 旧版 8 位 splat 格式仍可读取（软权重读入后仍按权重混合）。
                TerrainMaterialSet legacy_set;
                check(legacy_set.deserialize(8, 8, "terrain_materials 4 2 \"builtin:terrain_default\" 0 0 \"builtin:stone\" 0 0 "
                                                   "\"\" 0 0 \"\" 0 0 splat 1 100:128"),
                      "legacy 8-bit splat format still parses");
                check(std::fabs(legacy_set.weightAt(1, c) - 128.0f / 255.0f) < 0.01f, "legacy 8-bit splat weight restored");
            }
            // 纹理打乱参数：槽级参数默认 0、可设置并随场景往返。
            {
                TerrainMaterialSet jitter_set;
                jitter_set.reset(8, 8);
                jitter_set.addSlot("builtin:stone");
                check(jitter_set.slotUvJitter(0) == 0.0f && jitter_set.slotUvJitter(1) == 0.0f,
                      "terrain slot texture scramble defaults to off");
                jitter_set.setSlotUvJitter(1, 0.75f);
                check(std::fabs(jitter_set.slotUvJitter(1) - 0.75f) < 1e-5f && jitter_set.slots()[1].findParam(kTerrainUvJitterParam) != nullptr,
                      "terrain slot texture scramble stored as slot param");
                jitter_set.setSlotUvJitter(1, 3.0f);
                check(jitter_set.slotUvJitter(1) == 1.0f, "terrain slot texture scramble clamps to 1");
                TerrainMaterialSet jitter_reloaded;
                check(jitter_reloaded.deserialize(8, 8, jitter_set.serialize()) &&
                          std::fabs(jitter_reloaded.slotUvJitter(1) - 1.0f) < 1e-5f,
                      "terrain slot texture scramble round trips");
                jitter_set.setSlotUvJitter(1, 0.0f);
                check(jitter_set.slots()[1].findParam(kTerrainUvJitterParam) == nullptr,
                      "clearing texture scramble removes the slot param");
            }

            // 动态地形材质着色器：内置材质组合能生成并编译为 ps_5_0。
            MaterialLibrary lib;
            lib.ensureBuiltins();
            const std::vector<const MaterialAsset*> blend_layers = {
                lib.find("builtin:terrain"), lib.find("builtin:stone"), lib.find("builtin:wood")};
            std::string blend_error;
            const std::string blend_source = generateTerrainMaterialPixelShader(blend_layers, &blend_error);
            check(!blend_source.empty() && blend_source.find("EvaluateTerrainLayer0") != std::string::npos &&
                      blend_source.find("BlendTerrainLayer2") != std::string::npos,
                  "terrain blend shader generates multi-layer evaluation");
            check(blend_source.find("g_terrainSplat") != std::string::npos,
                  "terrain blend shader samples splat weights");
        }

        namespace fs = std::filesystem;
        const fs::path temp_dir =
            fs::absolute("selftest_material_" + std::to_string(GetCurrentProcessId()));
        std::error_code ec;
        fs::remove_all(temp_dir, ec);
        MaterialLibrary project_library;
        MaterialAsset project_material = custom;
        project_material.name = "SelMat";
        project_material.id = "project:SelMat";
        check(project_library.saveProjectMaterial(project_material, temp_dir.u8string()) == 0,
              "project material saved to disk");
        MaterialLibrary reloaded_library;
        reloaded_library.loadProject(temp_dir.u8string());
        const MaterialAsset* found_material = reloaded_library.findProject("SelMat");
        check(found_material != nullptr && found_material->graph.nodes.size() == project_material.graph.nodes.size() &&
                  found_material->blend == MaterialBlend::Cutout,
              "project material loaded from disk");
        check(reloaded_library.renameProjectMaterial("SelMat", "SelMat2", temp_dir.u8string()) == 0 &&
                  reloaded_library.findProject("SelMat2") != nullptr && reloaded_library.findProject("SelMat") == nullptr,
              "project material renamed");
        check(reloaded_library.deleteProjectMaterial("SelMat2", temp_dir.u8string()) == 0 &&
                  reloaded_library.findProject("SelMat2") == nullptr,
              "project material deleted");
        fs::remove_all(temp_dir, ec);
    }

    // --- material node class abstraction ------------------------------------
    {
        ensureBuiltinMaterialNodeClasses();
        check(materialNodeTypeValid("multiply") && materialNodeTypeValid("param_color") &&
                  materialNodeClassInheritsFrom("param_color", "const_color") &&
                  materialNodeClassInheritsFrom("param_float", "const_float") &&
                  materialNodeIsParameter("param_color") && materialNodeIsTextureSample("texture_sample") &&
                  materialNodeIsOutput("output") && materialNodeInputCount("lerp") == 3,
              "builtin material node classes and inheritance registered");

        auto compilePs = [](const std::string& source, std::string* out_error) -> bool {
            Microsoft::WRL::ComPtr<ID3DBlob> blob;
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            const HRESULT hr = D3DCompile(source.data(), source.size(), "selftest_custom_node", nullptr, nullptr,
                                          "PS_Mesh", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
            if (FAILED(hr) && errors) {
                if (out_error) *out_error = static_cast<const char*>(errors->GetBufferPointer());
            }
            return SUCCEEDED(hr) && blob != nullptr;
        };

        project::MaterialNodeClassDesc desc;
        desc.type_key = "project_test_mul";
        desc.display_name = "Project Test Multiply";
        desc.base_type_key = "multiply";
        desc.property_kind = 1;  // Float 属性编辑
        desc.has_default_value = 1;
        desc.default_value[0] = 0.25f;
        desc.default_value[1] = 0.5f;
        desc.default_value[2] = 0.75f;
        desc.default_value[3] = 1.0f;
        desc.hlsl = "{in0} * {in1} + float4({value.x}, {value.y}, {value.z}, 1.0)";
        const project::HostApi& host = project::defaultHostApi();
        check(host.register_material_node_class != nullptr && host.register_material_node_class(&desc) == 0,
              "project C++ material node class registered via host api");
        const MaterialNodeClass* custom_cls = findMaterialNodeClass("project_test_mul");
        check(custom_cls != nullptr && custom_cls->inputCount() == 2 && custom_cls->outputCount() == 1 &&
                  custom_cls->propertyKind() == MaterialNodePropertyKind::Float && !custom_cls->isParameter() &&
                  materialNodeClassInheritsFrom("project_test_mul", "multiply"),
              "project material node class inherits base ports and metadata");
        project::MaterialNodeClassDesc invalid;
        invalid.type_key = "project_bad_base";
        invalid.base_type_key = "missing_material_node_class";
        check(host.register_material_node_class(&invalid) == -2, "custom material node class rejects missing base");

        MaterialAsset custom_node_material;
        custom_node_material.id = "project:CustomNodeMaterial";
        custom_node_material.name = "CustomNodeMaterial";
        MaterialNode output_node;
        check(instantiateMaterialNodeClass("output", &output_node), "builtin output node instantiated via class");
        output_node.id = 100;
        output_node.x = 220.0f;
        output_node.y = 10.0f;
        custom_node_material.graph.nodes.push_back(output_node);
        MaterialNode custom_node;
        check(instantiateMaterialNodeClass("project_test_mul", &custom_node) && custom_node.id == 0 &&
                  custom_node.type == "project_test_mul" &&
                  std::fabs(custom_node.value.x - 0.25f) < 1e-5f,
              "custom material node class applies inherited defaults and keeps instance fields");
        custom_node.id = 50;
        custom_node.x = 20.0f;
        custom_node.y = 30.0f;
        custom_node_material.graph.nodes.push_back(custom_node);
        MaterialLink custom_link;
        custom_link.from_node = 50;
        custom_link.from_pin = 0;
        custom_link.to_node = 100;
        custom_link.to_pin = 0;
        custom_node_material.graph.links.push_back(custom_link);
        std::string custom_error;
        const std::string custom_source = generateMaterialPixelShader(custom_node_material, &custom_error);
        check(!custom_source.empty() && custom_source.find("float4 v50") != std::string::npos,
              "custom material node class generates HLSL");
        std::string compile_error;
        check(custom_source.empty() || compilePs(custom_source, &compile_error),
              "custom material node class HLSL compiles to ps_5_0");
        if (!compile_error.empty()) std::printf("[FAIL] custom node shader: %s\n", compile_error.c_str());
        removeMaterialNodeClassesBySource(MaterialNodeClassSource::ProjectCpp);
        check(findMaterialNodeClass("project_test_mul") == nullptr, "project material node classes removed by source");

        namespace fs = std::filesystem;
        const fs::path root =
            fs::absolute("selftest_material_nodes_" + std::to_string(GetCurrentProcessId()));
        std::error_code ec;
        fs::remove_all(root, ec);
        const fs::path node_dir = root / "script" / "material_nodes";
        fs::create_directories(node_dir, ec);
        {
            std::ofstream out(node_dir / "MyTint.pdscript", std::ios::binary);
            out << "package my_tint;\n"
                   "class MyTint : param_color {\n"
                   "    pdmatnode {\n"
                   "        display_name = \"My Tint\"\n"
                   "        default_name = \"my_tint\"\n"
                   "        default_value = 0.2 0.4 0.6 1.0\n"
                   "    }\n"
                   "}\n";
        }
        {
            std::ofstream out(node_dir / "DeepTint.pdscript", std::ios::binary);
            out << "package deep_tint;\n"
                   "class DeepTint : MyTint {\n"
                   "    pdmatnode {\n"
                   "        display_name = \"Deep Tint\"\n"
                   "        default_value = 0.9 0.1 0.1 1.0\n"
                   "    }\n"
                   "}\n";
        }
        {
            std::ofstream out(node_dir / "MyMultiply.pdscript", std::ios::binary);
            out << "package my_multiply;\n"
                   "class MyMultiply : multiply {\n"
                   "    pdmatnode {\n"
                   "        display_name = \"My Multiply\"\n"
                   "        hlsl = \"{in0} * {in1} + float4({value.x}, 0.0, 0.0, 0.0)\"\n"
                   "    }\n"
                   "}\n";
        }
        std::string script_error;
        check(loadMaterialNodeScripts((root / "script").u8string(), &script_error),
              "script material node classes loaded");
        if (!script_error.empty()) std::printf("[FAIL] script material nodes: %s\n", script_error.c_str());
        const MaterialNodeClass* script_tint = findMaterialNodeClass("script:MyTint");
        const MaterialNodeClass* script_deep = findMaterialNodeClass("script:DeepTint");
        const MaterialNodeClass* script_mul = findMaterialNodeClass("script:MyMultiply");
        check(script_tint && script_deep && script_mul && script_tint->isParameter() &&
                  script_tint->propertyKind() == MaterialNodePropertyKind::Color &&
                  materialNodeClassInheritsFrom("script:DeepTint", "script:MyTint") &&
                  materialNodeClassInheritsFrom("script:DeepTint", "param_color") &&
                  materialNodeClassInheritsFrom("script:DeepTint", "const_color"),
              "script material node classes support custom inheritance chains");
        MaterialNode script_node;
        check(instantiateMaterialNodeClass("script:DeepTint", &script_node) &&
                  script_node.type == "script:DeepTint" && script_node.name == "my_tint" &&
                  std::fabs(script_node.value.x - 0.9f) < 1e-5f,
              "script material node class inherits param defaults and overrides value");
        MaterialAsset script_material;
        script_material.id = "project:ScriptNodeMaterial";
        script_material.name = "ScriptNodeMaterial";
        MaterialNode script_out;
        instantiateMaterialNodeClass("output", &script_out);
        script_out.id = 200;
        script_material.graph.nodes.push_back(script_out);
        script_node.id = 150;
        script_node.x = 10.0f;
        script_node.y = 10.0f;
        script_material.graph.nodes.push_back(script_node);
        MaterialLink script_link;
        script_link.from_node = 150;
        script_link.from_pin = 0;
        script_link.to_node = 200;
        script_link.to_pin = 0;
        script_material.graph.links.push_back(script_link);
        std::string script_shader_error;
        const std::string script_source = generateMaterialPixelShader(script_material, &script_shader_error);
        check(!script_source.empty() && script_source.find("g_matParams[0]") != std::string::npos &&
                  compilePs(script_source, &script_shader_error),
              "script derived param node emits inherited parameter shader");
        MaterialAsset custom_mul_material = script_material;
        custom_mul_material.id = "project:ScriptMulMaterial";
        custom_mul_material.name = "ScriptMulMaterial";
        custom_mul_material.graph.nodes.clear();
        custom_mul_material.graph.links.clear();
        MaterialNode mul_out;
        instantiateMaterialNodeClass("output", &mul_out);
        mul_out.id = 300;
        custom_mul_material.graph.nodes.push_back(mul_out);
        MaterialNode mul_node;
        instantiateMaterialNodeClass("script:MyMultiply", &mul_node);
        mul_node.id = 250;
        custom_mul_material.graph.nodes.push_back(mul_node);
        MaterialLink mul_link;
        mul_link.from_node = 250;
        mul_link.from_pin = 0;
        mul_link.to_node = 300;
        mul_link.to_pin = 0;
        custom_mul_material.graph.links.push_back(mul_link);
        std::string mul_shader_error;
        const std::string mul_source = generateMaterialPixelShader(custom_mul_material, &mul_shader_error);
        check(!mul_source.empty() && compilePs(mul_source, &mul_shader_error),
              "script custom HLSL material node compiles");
        removeMaterialNodeClassesBySource(MaterialNodeClassSource::PdScript);
        check(findMaterialNodeClass("script:MyTint") == nullptr, "script material node classes removed by source");
        fs::remove_all(root, ec);
    }

    std::printf("---- core self test: %d failure(s) ----\n", g_failures);
    LOG_FILE_INFO("core self test finished with {} failure(s)", g_failures);
    return g_failures;
}

}  // namespace core
}  // namespace cec
