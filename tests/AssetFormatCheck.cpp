#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "audio/AudioAsset.h"
#include "project/ProjectModuleApi.h"
#include "render/GlbReader.h"
#include "render/FbxReader.h"
#include "render/Camera.h"
#include "render/Material.h"
#include "render/MaterialLibrary.h"
#include "render/MeshAsset.h"
#include "render/MeshLod.h"
#include "physics/ColliderDecomposition.h"
#include "physics/ColliderShape.h"
#include "render/ProceduralObject.h"
#include "render/SkeletalAnimationAsset.h"
#include "render/SkeletalMeshAsset.h"
#include "render/StaticMeshAsset.h"
#include "render/TextureAsset.h"
#include "scene/Actor.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/ColliderComponent.h"
#include "scene/Project.h"
#include "scene/SoundSourceComponent.h"
#include "scene/StaticMeshComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/World.h"
#include "script/ScriptInterpreter.h"

namespace test_asset_format {

int g_checks = 0;
int g_failures = 0;

void expect(bool condition, const char* message) {
    ++g_checks;
    if (condition) return;
    ++g_failures;
    std::printf("FAIL: %s\n", message);
}

double meshVolumeOf(const cec::core::Mesh& mesh) {
    double volume6 = 0.0;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const unsigned a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
        if (a >= mesh.vertices.size() || b >= mesh.vertices.size() || c >= mesh.vertices.size()) continue;
        volume6 += static_cast<double>(cec::core::dot(mesh.vertices[a].position,
                                                       cec::core::cross(mesh.vertices[b].position,
                                                                        mesh.vertices[c].position)));
    }
    return std::fabs(volume6) / 6.0;
}

double hullVolumeOf(const std::vector<cec::core::Vec3>& points) {
    std::vector<cec::core::Vec3> vertices;
    std::vector<unsigned> triangles;
    if (!cec::core::buildConvexHullMesh(points, &vertices, &triangles) || triangles.empty()) return 0.0;
    double volume6 = 0.0;
    for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
        volume6 += static_cast<double>(cec::core::dot(vertices[triangles[i]],
                                                       cec::core::cross(vertices[triangles[i + 1]],
                                                                        vertices[triangles[i + 2]])));
    }
    return std::fabs(volume6) / 6.0;
}

double colliderVolumeOf(const cec::core::ColliderShape& shape) {
    double volume = 0.0;
    for (const cec::core::ConvexPart& part : shape.parts) {
        if (part.kind == cec::core::ColliderShapeKind::ConvexHull) volume += hullVolumeOf(part.verts);
        else volume += part.volume();
    }
    return volume;
}

bool colliderHullVerticesOnSourceMesh(const cec::core::ColliderShape& shape, const cec::core::Mesh& mesh) {
    const cec::core::Aabb bounds = mesh.bounds();
    const float tolerance = std::max(1e-4f, cec::core::length(bounds.max - bounds.min) * 1e-4f);
    for (const cec::core::ConvexPart& part : shape.parts) {
        if (part.kind != cec::core::ColliderShapeKind::ConvexHull) continue;
        for (const cec::core::Vec3& vertex : part.verts) {
            float nearest = 1e30f;
            for (const cec::core::Vertex& source : mesh.vertices) {
                nearest = std::min(nearest, cec::core::length(vertex - source.position));
            }
            if (nearest > tolerance) return false;
        }
    }
    return true;
}

bool convexPartsIntersect(const cec::core::ConvexPart& a, const cec::core::ConvexPart& b) {
    using namespace cec::core;
    std::vector<Vec3> av;
    std::vector<Vec3> bv;
    std::vector<unsigned> at;
    std::vector<unsigned> bt;
    if (!buildConvexHullMesh(a.verts, &av, &at) || !buildConvexHullMesh(b.verts, &bv, &bt) || at.empty() ||
        bt.empty()) {
        return false;
    }
    std::vector<Vec3> axes;
    auto addAxis = [&](const Vec3& axis) {
        const float length_squared = dot(axis, axis);
        if (length_squared <= 1e-12f) return;
        axes.push_back(axis / std::sqrt(length_squared));
    };
    auto addHullAxes = [&](const std::vector<Vec3>& vertices, const std::vector<unsigned>& triangles,
                           std::vector<Vec3>* edges) {
        for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
            const Vec3& p0 = vertices[triangles[i]];
            const Vec3& p1 = vertices[triangles[i + 1]];
            const Vec3& p2 = vertices[triangles[i + 2]];
            addAxis(cross(p1 - p0, p2 - p0));
            const Vec3 tri_edges[3] = {p1 - p0, p2 - p1, p0 - p2};
            for (const Vec3& edge : tri_edges) {
                if (dot(edge, edge) <= 1e-12f) continue;
                const Vec3 direction = edge / std::sqrt(dot(edge, edge));
                bool duplicate = false;
                for (const Vec3& existing : *edges) {
                    if (std::fabs(dot(existing, direction)) > 0.999f) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) edges->push_back(direction);
            }
        }
    };
    std::vector<Vec3> ae;
    std::vector<Vec3> be;
    addHullAxes(av, at, &ae);
    addHullAxes(bv, bt, &be);
    for (const Vec3& ea : ae) {
        for (const Vec3& eb : be) addAxis(cross(ea, eb));
    }
    auto project = [](const std::vector<Vec3>& vertices, const Vec3& axis, float* out_min, float* out_max) {
        float minimum = dot(vertices[0], axis);
        float maximum = minimum;
        for (size_t i = 1; i < vertices.size(); ++i) {
            const float value = dot(vertices[i], axis);
            minimum = std::min(minimum, value);
            maximum = std::max(maximum, value);
        }
        *out_min = minimum;
        *out_max = maximum;
    };
    for (const Vec3& axis : axes) {
        float amin = 0.0f, amax = 0.0f, bmin = 0.0f, bmax = 0.0f;
        project(av, axis, &amin, &amax);
        project(bv, axis, &bmin, &bmax);
        if (amax < bmin - 1e-4f || bmax < amin - 1e-4f) return false;
    }
    return true;
}

bool convexShapeConnected(const cec::core::ColliderShape& shape) {
    const int count = static_cast<int>(shape.parts.size());
    if (count <= 1) return count == 1;
    std::vector<std::vector<int>> adjacency(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        for (int j = i + 1; j < count; ++j) {
            if (!convexPartsIntersect(shape.parts[static_cast<size_t>(i)], shape.parts[static_cast<size_t>(j)])) continue;
            adjacency[static_cast<size_t>(i)].push_back(j);
            adjacency[static_cast<size_t>(j)].push_back(i);
        }
    }
    std::vector<bool> visited(static_cast<size_t>(count), false);
    std::vector<int> stack{0};
    visited[0] = true;
    while (!stack.empty()) {
        const int current = stack.back();
        stack.pop_back();
        for (int next : adjacency[static_cast<size_t>(current)]) {
            if (visited[static_cast<size_t>(next)]) continue;
            visited[static_cast<size_t>(next)] = true;
            stack.push_back(next);
        }
    }
    for (bool item : visited) {
        if (!item) return false;
    }
    return true;
}

void writeU32(std::vector<unsigned char>* out, std::uint32_t value) {
    out->push_back(static_cast<unsigned char>(value & 0xFFu));
    out->push_back(static_cast<unsigned char>((value >> 8) & 0xFFu));
    out->push_back(static_cast<unsigned char>((value >> 16) & 0xFFu));
    out->push_back(static_cast<unsigned char>((value >> 24) & 0xFFu));
}

void writeU16(std::vector<unsigned char>* out, std::uint16_t value) {
    out->push_back(static_cast<unsigned char>(value & 0xFFu));
    out->push_back(static_cast<unsigned char>((value >> 8) & 0xFFu));
}

void appendBytes(std::vector<unsigned char>* out, const void* data, size_t bytes) {
    const auto* begin = static_cast<const unsigned char*>(data);
    out->insert(out->end(), begin, begin + bytes);
}

void writeWav16(const std::filesystem::path& path, int channels, int sample_rate,
                const std::vector<std::int16_t>& samples) {
    const std::uint32_t data_bytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    std::vector<unsigned char> bytes;
    appendBytes(&bytes, "RIFF", 4);
    writeU32(&bytes, 36 + data_bytes);
    appendBytes(&bytes, "WAVE", 4);
    appendBytes(&bytes, "fmt ", 4);
    writeU32(&bytes, 16);
    writeU16(&bytes, 1);
    writeU16(&bytes, static_cast<std::uint16_t>(channels));
    writeU32(&bytes, static_cast<std::uint32_t>(sample_rate));
    writeU32(&bytes, static_cast<std::uint32_t>(sample_rate * channels * 2));
    writeU16(&bytes, static_cast<std::uint16_t>(channels * 2));
    writeU16(&bytes, 16);
    appendBytes(&bytes, "data", 4);
    writeU32(&bytes, data_bytes);
    appendBytes(&bytes, samples.data(), data_bytes);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void writeMuLawWav(const std::filesystem::path& path) {
    const unsigned char samples[] = {0xFF, 0x7F, 0x80, 0x00, 0xAA, 0x55, 0xC3, 0x3C};
    std::vector<unsigned char> bytes;
    appendBytes(&bytes, "RIFF", 4);
    writeU32(&bytes, 36 + sizeof(samples));
    appendBytes(&bytes, "WAVE", 4);
    appendBytes(&bytes, "fmt ", 4);
    writeU32(&bytes, 16);
    writeU16(&bytes, 7);
    writeU16(&bytes, 1);
    writeU32(&bytes, 8000);
    writeU32(&bytes, 8000);
    writeU16(&bytes, 1);
    writeU16(&bytes, 8);
    appendBytes(&bytes, "data", 4);
    writeU32(&bytes, static_cast<std::uint32_t>(sizeof(samples)));
    appendBytes(&bytes, samples, sizeof(samples));
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void writeTriangleGlb(const std::filesystem::path& path) {
    const float points[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    const std::uint32_t indices[] = {0, 1, 2};
    std::string json =
        R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],)"
        R"("buffers":[{"byteLength":48}],)"
        R"("bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":12}],)"
        R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},)"
        R"({"bufferView":1,"componentType":5125,"count":3,"type":"SCALAR"}],)"
        R"("meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}]})";
    while (json.size() % 4) json.push_back(' ');
    const std::uint32_t json_size = static_cast<std::uint32_t>(json.size());
    const std::uint32_t header[] = {0x46546c67, 2, 28 + json_size + 48, json_size, 0x4e4f534a};
    const std::uint32_t chunk[] = {48, 0x004e4942};
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    out.write(json.data(), static_cast<std::streamsize>(json.size()));
    out.write(reinterpret_cast<const char*>(chunk), sizeof(chunk));
    out.write(reinterpret_cast<const char*>(points), sizeof(points));
    out.write(reinterpret_cast<const char*>(indices), sizeof(indices));
}

void testMeshAssetRoundTrip(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    auto patch_legacy_format = [](const std::string& path, std::uint32_t version, std::uint32_t old_collision) {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        if (!file) return false;
        auto write_u32 = [&](std::streamoff offset, std::uint32_t value) {
            file.seekp(offset);
            const char bytes[4] = {static_cast<char>(value & 0xFFu), static_cast<char>((value >> 8) & 0xFFu),
                                   static_cast<char>((value >> 16) & 0xFFu),
                                   static_cast<char>((value >> 24) & 0xFFu)};
            file.write(bytes, 4);
        };
        write_u32(4, version);
        file.seekp(0, std::ios::end);
        write_u32(static_cast<std::streamoff>(file.tellp()) - 4, old_collision);
        file.flush();
        return file.good();
    };
    cec::core::MeshAsset default_asset;
    expect(default_asset.default_collision == cec::core::MeshDefaultCollision::None,
           "new mesh assets default to no collision");
    cec::core::MeshAsset input;
    input.mesh = cec::core::MeshBuilder::cube();
    input.has_uv = true;
    cec::core::MaterialSlot slot;
    slot.material_id = "builtin:mesh_pbr";
    slot.setParam("metallic", cec::core::Vec4(0.5f, 0.0f, 0.0f, 0.0f));
    slot.setTexture("color_map", "glb:image/0");
    input.materials.push_back(slot);
    input.slot_ids.push_back("mat0");
    input.images.push_back({1, 2, 3, 4, 5});
    input.default_collision = cec::core::MeshDefaultCollision::ComplexPolyhedron;
    const auto path = (dir / "roundtrip.pdmesh").u8string();
    std::string error;
    expect(cec::core::saveStaticMeshAsset(path, input, &error), "save pdmesh");
    cec::core::StaticMeshAssetHeader header;
    expect(cec::core::readStaticMeshAssetHeader(path, &header, &error), "read pdmesh header");
    expect(header.has_uv && header.vertex_count == input.mesh.vertices.size() &&
               header.index_count == input.mesh.indices.size() && header.material_count == 1 &&
               header.slot_count == 1 && header.image_count == 1,
           "pdmesh header counts");
    cec::core::MeshAsset loaded;
    expect(cec::core::loadStaticMeshAsset(path, &loaded, &error), "load pdmesh");
    expect(loaded.mesh.vertices.size() == input.mesh.vertices.size() &&
               loaded.mesh.indices.size() == input.mesh.indices.size() && loaded.has_uv,
           "pdmesh geometry round trip");
    expect(loaded.slot_ids.size() == 1 && loaded.slot_ids[0] == "mat0" && loaded.materials.size() == 1 &&
               loaded.materials[0].material_id == slot.material_id && loaded.materials[0].params.size() == 1 &&
               loaded.materials[0].textures.size() == 1 &&
               loaded.materials[0].textures[0].path == "glb:image/0",
           "pdmesh material round trip");
    expect(loaded.images.size() == 1 && loaded.images[0] == input.images[0], "pdmesh embedded image round trip");
    expect(header.file_version >= 2 && loaded.default_collision == cec::core::MeshDefaultCollision::ComplexPolyhedron,
           "pdmesh default collider round trip");
    {
        cec::core::MeshAsset legacy_source = loaded;
        const auto legacy_path = (dir / "legacy_v2.pdmesh").u8string();
        expect(cec::core::saveStaticMeshAsset(legacy_path, legacy_source, &error) &&
                   patch_legacy_format(legacy_path, 2u, 1u),
               "write legacy v2 convex hull fixture");
        cec::core::MeshAsset legacy_loaded;
        expect(cec::core::loadStaticMeshAsset(legacy_path, &legacy_loaded, &error) &&
                   legacy_loaded.default_collision == cec::core::MeshDefaultCollision::ComplexPolyhedron,
               "legacy v2 convex hull default migrates to convex hull");
        legacy_source.default_collision = cec::core::MeshDefaultCollision::Box;
        expect(cec::core::saveStaticMeshAsset(legacy_path, legacy_source, &error) &&
                   patch_legacy_format(legacy_path, 2u, 0u),
               "write legacy v2 default box fixture");
        expect(cec::core::loadStaticMeshAsset(legacy_path, &legacy_loaded, &error) &&
                   legacy_loaded.default_collision == cec::core::MeshDefaultCollision::None,
               "legacy v2 box default migrates to none");
        legacy_source.default_collision = cec::core::MeshDefaultCollision::None;
        expect(cec::core::saveStaticMeshAsset(legacy_path, legacy_source, &error) &&
                   patch_legacy_format(legacy_path, 2u, 2u),
               "write legacy v2 no-collider fixture");
        expect(cec::core::loadStaticMeshAsset(legacy_path, &legacy_loaded, &error) &&
                   legacy_loaded.default_collision == cec::core::MeshDefaultCollision::None,
               "legacy v2 none default stays none");
        legacy_source.default_collision = cec::core::MeshDefaultCollision::None;
        expect(cec::core::saveStaticMeshAsset(legacy_path, legacy_source, &error) &&
                   patch_legacy_format(legacy_path, 3u, 0u),
               "write legacy v3 unset fixture");
        expect(cec::core::loadStaticMeshAsset(legacy_path, &legacy_loaded, &error) &&
                   legacy_loaded.default_collision == cec::core::MeshDefaultCollision::None,
               "legacy v3 unset merges into none");
        legacy_source.default_collision = cec::core::MeshDefaultCollision::Box;
        expect(cec::core::saveStaticMeshAsset(legacy_path, legacy_source, &error) &&
                   patch_legacy_format(legacy_path, 3u, 1u),
               "write legacy v3 box fixture");
        expect(cec::core::loadStaticMeshAsset(legacy_path, &legacy_loaded, &error) &&
                   legacy_loaded.default_collision == cec::core::MeshDefaultCollision::Box,
               "legacy v3 box default stays box");
        legacy_source.default_collision = cec::core::MeshDefaultCollision::ComplexPolyhedron;
        expect(cec::core::saveStaticMeshAsset(legacy_path, legacy_source, &error) &&
                   patch_legacy_format(legacy_path, 3u, 2u),
               "write legacy v3 convex hull fixture");
        expect(cec::core::loadStaticMeshAsset(legacy_path, &legacy_loaded, &error) &&
                   legacy_loaded.default_collision == cec::core::MeshDefaultCollision::ComplexPolyhedron,
               "legacy v3 convex hull default stays convex hull");
    }
    const auto prepared = cec::core::makeMeshAsset(loaded, &error);
    expect(prepared != nullptr && !prepared->parts.empty() && prepared->bounds.valid(),
           "pdmesh data passes mesh validation");

    cec::core::World world;
    expect(world.init(8, 8, 1) == 0, "world init for pdmesh");
    world.asset_root = dir.u8string();
    auto& actor = world.spawnPrimitive(cec::core::PrimitiveKind::Cube, cec::core::Vec3());
    auto* component = actor.getComponent<cec::core::StaticMeshComponent>();
    expect(component != nullptr, "world component for pdmesh");
    if (component) {
        expect(world.setMeshAsset(*component, "roundtrip.pdmesh", &error), "world load pdmesh");
        expect(component->meshAsset() != nullptr && component->meshAssetId() == "roundtrip.pdmesh",
               "world adopts pdmesh asset");
        expect(component->meshAsset() && component->meshAsset()->mesh.vertices.size() == input.mesh.vertices.size(),
               "world pdmesh vertex count");
    }
    auto* collider = actor.getComponent<cec::core::ColliderComponent>();
    expect(collider != nullptr, "spawned actor has automatic collider");
    if (collider) {
        const auto& shape = collider->ensureShape(actor.scale());
        expect((shape.kind == cec::core::ColliderShapeKind::Compound ||
                shape.kind == cec::core::ColliderShapeKind::ConvexHull) &&
                   !shape.empty(),
               "mesh default complex polyhedron drives automatic collider shape");
    }
    loaded.default_collision = cec::core::MeshDefaultCollision::Box;
    loaded.materials[0].material_id = "builtin:default";
    loaded.materials[0].clearOverrides();
    expect(cec::core::saveStaticMeshAsset(path, loaded, &error), "save pdmesh edited defaults");
    expect(world.reloadMeshAsset("roundtrip.pdmesh", &error), "reload pdmesh edited defaults");
    if (component) {
        const cec::core::MaterialSlot* first_slot = component->materialSlot(0);
        expect(first_slot && first_slot->material_id == "builtin:default",
               "mesh default material updates unchanged component slot");
    }
    if (collider) {
        const auto& box = collider->ensureShape(actor.scale());
        expect(box.kind == cec::core::ColliderShapeKind::Box && box.local_bounds.valid(),
               "mesh default box collider updates automatic collider shape");
    }
    loaded.default_collision = cec::core::MeshDefaultCollision::None;
    expect(cec::core::saveStaticMeshAsset(path, loaded, &error), "save pdmesh without default collider");
    expect(world.reloadMeshAsset("roundtrip.pdmesh", &error), "reload pdmesh without default collider");
    if (collider) {
        expect(collider->ensureShape(actor.scale()).empty(), "mesh default none collider disables automatic collider shape");
    }
    auto& referenced_actor = world.addActor(std::make_shared<cec::core::Actor>());
    auto referenced_mesh = std::make_shared<cec::core::StaticMeshComponent>(cec::core::PrimitiveKind::Cube);
    referenced_actor.addComponent(referenced_mesh);
    expect(world.setMeshAsset(*referenced_mesh, "roundtrip.pdmesh", &error),
           "existing map reference selects the mesh without a collider asset default");
    expect(referenced_actor.getComponent<cec::core::ColliderComponent>() == nullptr &&
               !referenced_mesh->hasBuiltinCollider() &&
               referenced_mesh->builtinColliderShape(referenced_actor.scale()).empty(),
           "mesh default none leaves an existing reference without a builtin collider");
    loaded.default_collision = cec::core::MeshDefaultCollision::Box;
    expect(cec::core::saveStaticMeshAsset(path, loaded, &error), "save pdmesh box default for existing references");
    expect(world.reloadMeshAsset("roundtrip.pdmesh", &error), "reload pdmesh box default for existing references");
    expect(referenced_actor.getComponent<cec::core::ColliderComponent>() == nullptr &&
               referenced_mesh->hasBuiltinCollider(),
           "enabling the mesh default collider uses the mesh component builtin collider without adding a component");
    {
        const auto& referenced_box = referenced_mesh->builtinColliderShape(referenced_actor.scale());
        expect(referenced_box.kind == cec::core::ColliderShapeKind::Box && referenced_box.local_bounds.valid(),
               "builtin reference collider builds the mesh default shape");
    }
    loaded.default_collision = cec::core::MeshDefaultCollision::ComplexPolyhedron;
    expect(cec::core::saveStaticMeshAsset(path, loaded, &error),
           "save pdmesh complex default for existing references");
    expect(world.reloadMeshAsset("roundtrip.pdmesh", &error),
           "reload pdmesh complex default for existing references");
    {
        const auto& referenced_complex = referenced_mesh->builtinColliderShape(referenced_actor.scale());
        expect((referenced_complex.kind == cec::core::ColliderShapeKind::Compound ||
                referenced_complex.kind == cec::core::ColliderShapeKind::ConvexHull) &&
                   !referenced_complex.empty(),
               "existing reference builtin collider refreshes to the complex polyhedron shape");
    }
    int referenced_collider_count = 0;
    for (const std::shared_ptr<cec::core::Component>& item : referenced_actor.components()) {
        if (item && dynamic_cast<const cec::core::ColliderComponent*>(item.get()) != nullptr) {
            ++referenced_collider_count;
        }
    }
    expect(referenced_collider_count == 0,
           "refreshing an existing map reference never adds a collider component");
    referenced_actor.physics().enabled = true;
    referenced_actor.physics().motion = cec::core::ActorMotionType::Static;
    world.update(1.0f / 60.0f);
    const cec::core::RigidBody* builtin_body = world.physics().findBody(referenced_actor.id());
    expect(builtin_body != nullptr && !builtin_body->parts.empty(),
           "mesh component builtin collider participates in physics without a collider component");
    cec::core::Actor fresh_actor;
    auto fresh_mesh = std::make_shared<cec::core::StaticMeshComponent>(cec::core::PrimitiveKind::Cube);
    fresh_actor.addComponent(fresh_mesh);
    expect(world.setMeshAsset(*fresh_mesh, "roundtrip.pdmesh", &error),
           "new mesh component on another actor selects the saved pdmesh");
    expect(fresh_mesh->materialSlotCount() == 1 && fresh_mesh->materialSlot(0) &&
               fresh_mesh->materialSlot(0)->material_id == "builtin:default",
           "new mesh component adopts the saved default material group");

    cec::core::NaturalObjectParams hull_params = cec::core::defaultNaturalObjectParams(cec::core::NaturalObjectType::RockRounded);
    hull_params.detail = 10;
    hull_params.seed = 4242;
    cec::core::MeshAsset hull_asset;
    expect(cec::core::buildNaturalObjectMesh(hull_params, &hull_asset, &error), "complex polyhedron test rock builds");
    hull_asset.default_collision = cec::core::MeshDefaultCollision::ComplexPolyhedron;
    const auto hull_path = (dir / "hull_rock.pdmesh").u8string();
    expect(cec::core::saveStaticMeshAsset(hull_path, hull_asset, &error), "complex polyhedron test rock saves");
    auto& hull_actor = world.spawnPrimitive(cec::core::PrimitiveKind::Cube, cec::core::Vec3(2.0f, 0.0f, 0.0f));
    auto* hull_mesh = hull_actor.getComponent<cec::core::StaticMeshComponent>();
    auto* hull_collider = hull_actor.getComponent<cec::core::ColliderComponent>();
    expect(hull_mesh && hull_collider && world.setMeshAsset(*hull_mesh, "hull_rock.pdmesh", &error),
           "mesh default hull can be applied to an actor");
    if (hull_collider) {
        const auto& hull_shape = hull_collider->ensureShape(hull_actor.scale());
        expect(hull_shape.kind == cec::core::ColliderShapeKind::Compound && hull_shape.parts.size() >= 2 &&
                   hull_shape.totalVertexCount() > 24,
               "complex polyhedron collider follows the rounded mesh shape with multiple convex parts");
        const double hull_source_volume = meshVolumeOf(hull_asset.mesh);
        const double hull_collider_volume = colliderVolumeOf(hull_shape);
        expect(hull_source_volume > 0.0 && hull_collider_volume >= hull_source_volume * 0.8 &&
                   hull_collider_volume <= hull_source_volume * 1.3,
               "complex polyhedron collider volume stays close to the source mesh");
        const int hull_point_cap =
            std::max(4, static_cast<int>(std::floor(static_cast<float>(hull_asset.mesh.vertices.size()) * 0.6f)));
        expect(hull_shape.totalVertexCount() <= hull_point_cap,
               "complex polyhedron collider stays within 60 percent of source vertices");
        expect(convexShapeConnected(hull_shape),
               "complex polyhedron collider parts connect into one solid");
        expect(colliderHullVerticesOnSourceMesh(hull_shape, hull_asset.mesh),
               "complex polyhedron collider vertices stay on the source mesh surface");
        std::vector<cec::core::Vec3> full_wire;
        cec::core::buildColliderShapeWireSegments(hull_shape, &full_wire);
        std::vector<cec::core::Vec3> visible_wire;
        const cec::core::Aabb preview_bounds = hull_asset.mesh.bounds();
        const cec::core::Vec3 hull_center = (preview_bounds.min + preview_bounds.max) * 0.5f;
        const cec::core::Vec3 hull_extent = preview_bounds.max - preview_bounds.min;
        const cec::core::Vec3 hull_eye = hull_center + hull_extent;
        cec::core::buildColliderShapeVisibleWireSegments(hull_shape, hull_eye, &visible_wire);
        expect(!visible_wire.empty() && visible_wire.size() < full_wire.size(),
               "complex polyhedron preview hides back faces and internal seams");
        const cec::core::Aabb hull_source_bounds = hull_asset.mesh.bounds();
        expect(hull_shape.local_bounds.min.x >= hull_source_bounds.min.x - 1e-3f &&
                   hull_shape.local_bounds.min.y >= hull_source_bounds.min.y - 1e-3f &&
                   hull_shape.local_bounds.min.z >= hull_source_bounds.min.z - 1e-3f &&
                   hull_shape.local_bounds.max.x <= hull_source_bounds.max.x + 1e-3f &&
                   hull_shape.local_bounds.max.y <= hull_source_bounds.max.y + 1e-3f &&
                   hull_shape.local_bounds.max.z <= hull_source_bounds.max.z + 1e-3f,
               "complex polyhedron collider stays inside the source mesh bounds");
        expect(hull_collider->convexHullWireSegments().size() >= 24,
               "complex polyhedron exposes real wireframe edges for editor display");
    }
    const cec::core::Mesh torus_mesh = cec::core::MeshBuilder::torus();
    cec::core::ColliderBuildSettings complex_settings;
    const cec::core::ColliderShape torus_shape = cec::core::buildComplexPolyhedronColliderShape(
        torus_mesh, complex_settings, cec::core::Vec3(1.0f), cec::core::Vec3(0.0f), cec::core::Vec3(0.0f),
        cec::core::Vec3(1.0f));
    expect(torus_shape.kind == cec::core::ColliderShapeKind::Compound && torus_shape.parts.size() >= 2,
           "complex polyhedron supports a concave torus through multiple convex parts");
    const int torus_point_cap =
        std::max(4, static_cast<int>(std::floor(static_cast<float>(torus_mesh.vertices.size()) * 0.6f)));
    expect(torus_shape.totalVertexCount() <= torus_point_cap,
           "torus complex collider stays within 60 percent of source vertices");
    expect(convexShapeConnected(torus_shape), "torus complex collider parts connect into one solid");
    expect(colliderHullVerticesOnSourceMesh(torus_shape, torus_mesh),
           "torus collider vertices stay on the source mesh surface");
    {
        const cec::core::Mesh low_torus = cec::core::MeshBuilder::torus(8, 4);
        const cec::core::ColliderShape low_shape = cec::core::buildComplexPolyhedronColliderShape(
            low_torus, complex_settings, cec::core::Vec3(1.0f), cec::core::Vec3(0.0f), cec::core::Vec3(0.0f),
            cec::core::Vec3(1.0f));
        const int low_point_cap =
            std::max(4, static_cast<int>(std::floor(static_cast<float>(low_torus.vertices.size()) * 0.6f)));
        expect(low_shape.totalVertexCount() <= low_point_cap,
               "low-poly complex collider reduces parts to stay within 60 percent of source vertices");
        expect(convexShapeConnected(low_shape), "low-poly complex collider parts connect into one solid");
    }
    {
        const double torus_source_volume = meshVolumeOf(torus_mesh);
        const double torus_collider_volume = colliderVolumeOf(torus_shape);
        expect(torus_source_volume > 0.0 && torus_collider_volume >= torus_source_volume * 0.8 &&
                   torus_collider_volume <= torus_source_volume * 1.3,
               "concave torus collider volume stays close to the source mesh");
    }

    std::vector<cec::core::Vec3> dense_cube_points;
    for (int ix = 0; ix <= 4; ++ix) {
        for (int iy = 0; iy <= 4; ++iy) {
            for (int iz = 0; iz <= 4; ++iz) {
                dense_cube_points.emplace_back(-1.0f + static_cast<float>(ix) * 0.5f,
                                               -1.0f + static_cast<float>(iy) * 0.5f,
                                               -1.0f + static_cast<float>(iz) * 0.5f);
            }
        }
    }
    std::vector<cec::core::Vec3> reduced_cube_hull;
    cec::core::extractHullVertices(dense_cube_points, 32, &reduced_cube_hull);
    expect(reduced_cube_hull.size() == 8,
           "convex hull extraction removes dense face and interior points from a cube");
    std::vector<cec::core::Vec3> cube_wire;
    cec::core::buildConvexHullWireSegments(reduced_cube_hull, &cube_wire);
    expect(cube_wire.size() == 24, "convex hull wireframe emits only the twelve cube edges without face diagonals");

    std::vector<cec::core::Vec3> dense_plane_points;
    for (int ix = 0; ix < 10; ++ix) {
        for (int iy = 0; iy < 10; ++iy) {
            dense_plane_points.emplace_back(static_cast<float>(ix) * 0.1f, 0.0f, static_cast<float>(iy) * 0.1f);
        }
    }
    std::vector<cec::core::Vec3> reduced_plane_hull;
    cec::core::extractHullVertices(dense_plane_points, 32, &reduced_plane_hull);
    expect(reduced_plane_hull.size() == 4,
           "flat dense regions reduce to the four outer corners of their planar hull");

    cec::core::Mesh flat_mesh;
    const int flat_segments = 20;
    for (int iz = 0; iz <= flat_segments; ++iz) {
        for (int ix = 0; ix <= flat_segments; ++ix) {
            flat_mesh.vertices.emplace_back(
                cec::core::Vec3(static_cast<float>(ix) * 0.1f, 0.0f, static_cast<float>(iz) * 0.1f),
                cec::core::Vec3(0.0f, 1.0f, 0.0f));
        }
    }
    for (int iz = 0; iz < flat_segments; ++iz) {
        for (int ix = 0; ix < flat_segments; ++ix) {
            const unsigned int i0 = static_cast<unsigned int>(iz * (flat_segments + 1) + ix);
            const unsigned int i1 = i0 + 1;
            const unsigned int i2 = i0 + static_cast<unsigned int>(flat_segments + 1);
            const unsigned int i3 = i2 + 1;
            flat_mesh.indices.push_back(i0);
            flat_mesh.indices.push_back(i2);
            flat_mesh.indices.push_back(i1);
            flat_mesh.indices.push_back(i1);
            flat_mesh.indices.push_back(i2);
            flat_mesh.indices.push_back(i3);
        }
    }
    const cec::core::ColliderShape flat_shape = cec::core::buildComplexPolyhedronColliderShape(
        flat_mesh, complex_settings, cec::core::Vec3(1.0f), cec::core::Vec3(0.0f), cec::core::Vec3(0.0f),
        cec::core::Vec3(1.0f));
    expect(flat_shape.parts.size() <= 48 && flat_shape.totalVertexCount() <= 4 * static_cast<int>(flat_shape.parts.size()),
           "dense flat surfaces keep only their simplified outer hull corners per part");

    {
        cec::core::MeshLodGenerationSettings lod_settings;
        lod_settings.lod_count = 4;
        cec::core::MeshAsset lod_source;
        lod_source.mesh = cec::core::MeshBuilder::sphere(24, 16);
        lod_source.parts.push_back({0, static_cast<unsigned>(lod_source.mesh.indices.size()), 0});
        std::vector<cec::core::MeshLod> generated;
        expect(cec::core::generateMeshLods(lod_source, lod_settings, &generated, &error) && !generated.empty(),
               "automatic LOD generation builds a chain from the sphere");
        expect(static_cast<unsigned long long>(generated.front().mesh.indices.size()) <
                   lod_source.mesh.indices.size(),
               "automatic LOD reduces triangle count");
        for (size_t i = 1; i < generated.size(); ++i) {
            expect(generated[i].mesh.indices.size() <= generated[i - 1].mesh.indices.size() &&
                       generated[i].screen_size < generated[i - 1].screen_size,
                   "automatic LOD keeps decreasing detail and screen size");
        }
        std::vector<cec::core::MeshLod> rock_lods;
        error.clear();
        expect(cec::core::generateMeshLods(hull_asset, lod_settings, &rock_lods, &error) && !rock_lods.empty(),
               "automatic LOD generation succeeds on a concave natural object");
        const auto published_lod_source = cec::core::makeMeshAsset(lod_source, &error);
        expect(published_lod_source != nullptr, "LOD source mesh publishes for selection checks");
        const auto selected_near = published_lod_source ? cec::core::selectMeshLod(*published_lod_source, 1.0f) : -1;
        expect(selected_near == 0, "LOD selector keeps LOD0 at close range");
        cec::core::MeshAsset with_lods;
        with_lods.mesh = lod_source.mesh;
        with_lods.parts = lod_source.parts;
        with_lods.lods = generated;
        with_lods.auto_lod_enabled = true;
        with_lods.default_collision = cec::core::MeshDefaultCollision::Box;
        const auto lods_path = (dir / "lods.pdmesh").u8string();
        expect(cec::core::saveStaticMeshAsset(lods_path, with_lods, &error), "save pdmesh v7 with enabled LODs");
        cec::core::MeshAsset lods_loaded;
        expect(cec::core::loadStaticMeshAsset(lods_path, &lods_loaded, &error) &&
                   lods_loaded.lods.size() == generated.size() &&
                   lods_loaded.lods.front().mesh.indices.size() == generated.front().mesh.indices.size() &&
                   lods_loaded.lods.front().screen_size == generated.front().screen_size &&
                   std::fabs(lods_loaded.lods.front().triangle_ratio - generated.front().triangle_ratio) < 1e-6f &&
                   lods_loaded.auto_lod_enabled,
               "pdmesh v7 LODs, simplification ratios and automatic LOD switch round trip");
        const auto lods_prepared = cec::core::makeMeshAsset(lods_loaded, &error);
        expect(lods_prepared && lods_prepared->lods.size() == generated.size() &&
                   cec::core::selectMeshLod(*lods_prepared, 0.01f) == static_cast<int>(generated.size()),
               "published mesh LODs validate and select the farthest LOD");
        cec::core::MeshAsset disabled_lods = with_lods;
        disabled_lods.auto_lod_enabled = false;
        const auto disabled_path = (dir / "disabled_lods.pdmesh").u8string();
        expect(cec::core::saveStaticMeshAsset(disabled_path, disabled_lods, &error),
               "save pdmesh with disabled automatic LODs");
        cec::core::MeshAsset disabled_loaded;
        expect(cec::core::loadStaticMeshAsset(disabled_path, &disabled_loaded, &error) &&
                   disabled_loaded.lods.size() == generated.size() && !disabled_loaded.auto_lod_enabled,
               "disabled automatic LOD switch keeps configured levels");
        const auto disabled_prepared = cec::core::makeMeshAsset(disabled_loaded, &error);
        expect(disabled_prepared && cec::core::selectMeshLod(*disabled_prepared, 0.01f) == 0,
               "disabled automatic LOD always selects LOD0 at runtime");

        std::vector<cec::core::Vec3> hull_vertices;
        std::vector<unsigned> hull_triangles;
        expect(cec::core::buildConvexHullMesh(
                   {cec::core::Vec3(0, 0, 0), cec::core::Vec3(1, 0, 0), cec::core::Vec3(0, 1, 0),
                    cec::core::Vec3(0, 0, 1), cec::core::Vec3(0.1f, 0.1f, 0.1f)},
                   &hull_vertices, &hull_triangles) && hull_vertices.size() == 4 && hull_triangles.size() == 12,
               "convex hull mesh builder drops interior points and emits a closed tetrahedron");

        cec::core::Mesh concave_mesh = cec::core::MeshBuilder::torus(16, 8);
        cec::core::ColliderDecompositionSettings decomposition;
        decomposition.max_parts = 8;
        cec::core::ColliderDecompositionResult decomposed;
        expect(cec::core::decomposeMeshToConvexHulls(concave_mesh, decomposition, &decomposed, &error) &&
                   decomposed.shell_count == 1 && decomposed.hulls.size() >= 2 &&
                   decomposed.hulls.size() <= 8,
               "voxel convex decomposition separates a concave torus into adaptive convex parts");
        expect(!decomposed.hulls.empty() && decomposed.hulls.front().size() <= 64,
               "adaptive convex decomposition respects the per-part vertex budget");
    }
}

void testGlbImportConversion(const std::filesystem::path& dir) {
    const auto glb = dir / "triangle.glb";
    writeTriangleGlb(glb);
    cec::core::MeshAsset source;
    std::string error;
    expect(cec::core::readStaticGlb(glb.u8string(), &source, &error), "read source glb");
    const auto pdmesh = (dir / "triangle.pdmesh").u8string();
    expect(cec::core::saveStaticMeshAsset(pdmesh, source, &error), "convert glb to pdmesh");
    cec::core::MeshAsset loaded;
    expect(cec::core::loadStaticMeshAsset(pdmesh, &loaded, &error), "load converted pdmesh");
    const auto prepared = cec::core::makeMeshAsset(loaded, &error);
    expect(prepared != nullptr && prepared->mesh.vertices.size() == 3 && prepared->mesh.indices.size() == 3 &&
               prepared->parts.size() == 1 && prepared->materials.size() == 1,
           "glb to pdmesh conversion keeps geometry and default material");
}

void testAudioFormat(const std::filesystem::path& dir) {
    const std::vector<std::int16_t> samples = {0, 1000, -1000, 32767, 1234, -2345};
    const auto wav = dir / "tone.wav";
    writeWav16(wav, 2, 8000, samples);
    expect(cec::core::isSupportedAudioFile("tone.wav"), "wav accepted extension");
    expect(cec::core::isSupportedAudioFile("tone.mp3") && cec::core::isSupportedAudioFile("tone.ogg") &&
               cec::core::isSupportedAudioFile("tone.flac") && cec::core::isSupportedAudioFile("tone.m4a") &&
               cec::core::isSupportedAudioFile("tone.wma"),
           "multiple audio formats accepted");
    expect(!cec::core::isSupportedAudioFile("tone.txt"), "non audio extension rejected");
    cec::core::AudioAssetData decoded;
    std::string error;
    expect(cec::core::decodeAudioFile(wav.u8string(), &decoded, &error), "decode wav");
    expect(decoded.channels == 2 && decoded.sample_rate == 8000 && decoded.bits_per_sample == 16 &&
               decoded.samples == samples && decoded.frameCount() == 3,
           "wav decodes to unified pcm16");
    const auto pdaudio = (dir / "tone.pdaudio").u8string();
    const auto before = cec::core::audioAssetRevision();
    expect(cec::core::saveAudioAsset(pdaudio, decoded, &error), "save pdaudio");
    expect(cec::core::audioAssetRevision() > before, "saving pdaudio bumps revision");
    cec::core::AudioAssetHeader header;
    expect(cec::core::readAudioAssetHeader(pdaudio, &header, &error), "read pdaudio header");
    expect(header.channels == 2 && header.sample_rate == 8000 && header.bits_per_sample == 16 &&
               header.frame_count == 3 && header.data_bytes == samples.size() * sizeof(std::int16_t),
           "pdaudio header values");
    cec::core::AudioAssetData loaded;
    expect(cec::core::loadAudioAsset(pdaudio, &loaded, &error), "load pdaudio");
    expect(loaded.channels == decoded.channels && loaded.sample_rate == decoded.sample_rate &&
               loaded.bits_per_sample == 16 && loaded.samples == decoded.samples,
           "pdaudio pcm round trip");
    const auto edited_pdaudio = (dir / "tone_edited.pdaudio").u8string();
    cec::core::AudioEditInfo edit;
    edit.has_edit = true;
    edit.start_frame = 1;
    edit.end_frame = 3;
    expect(cec::core::saveAudioAssetWithEdit(edited_pdaudio, decoded, edit, &error), "save edited pdaudio");
    cec::core::AudioAssetHeader edited_header;
    expect(cec::core::readAudioAssetHeader(edited_pdaudio, &edited_header, &error) &&
               edited_header.frame_count == 2 && edited_header.data_bytes == 8 &&
               edited_header.source_frame_count == 3 && edited_header.source_data_bytes == 12 &&
               edited_header.edited,
           "edited pdaudio header reports playback and source sizes");
    cec::core::AudioAssetData edited_loaded;
    expect(cec::core::loadAudioAsset(edited_pdaudio, &edited_loaded, &error) && edited_loaded.frameCount() == 2 &&
               edited_loaded.samples ==
                   std::vector<std::int16_t>(decoded.samples.begin() + 2, decoded.samples.end()),
           "edited pdaudio loads only the playable range");
    cec::core::AudioAssetData edited_source;
    cec::core::AudioEditInfo loaded_edit;
    expect(cec::core::loadAudioAssetSource(edited_pdaudio, &edited_source, &loaded_edit, &error) &&
               edited_source.samples == decoded.samples && loaded_edit.has_edit &&
               loaded_edit.start_frame == 1 && loaded_edit.end_frame == 3,
           "edited pdaudio keeps the full source and edit parameters in one file");

    const auto mulaw = dir / "mulaw.wav";
    writeMuLawWav(mulaw);
    cec::core::AudioAssetData machine_decoded;
    const bool mulaw_ok = cec::core::decodeAudioFile(mulaw.u8string(), &machine_decoded, &error);
    if (!mulaw_ok) std::printf("INFO: system codec decode error: %s\n", error.c_str());
    expect(mulaw_ok, "compressed audio decodes through system codec");
    expect(machine_decoded.channels == 1 && machine_decoded.sample_rate == 8000 && machine_decoded.bits_per_sample == 16 &&
               machine_decoded.frameCount() == 8,
           "system decoded audio is normalized to pcm16");
}

void testSoundSource(const std::filesystem::path& dir) {
    const std::string builtin_reference = cec::core::makeBuiltinAudioReference("Alarm01.wav");
    expect(cec::core::isBuiltinAudioReference(builtin_reference) &&
               cec::core::builtinAudioFileName(builtin_reference) == "Alarm01.wav",
           "builtin audio reference helpers");
    expect(!cec::core::isBuiltinAudioReference("data/audio/tone.pdaudio"),
           "project audio path is not a builtin reference");
    cec::core::World world;
    expect(world.init(8, 8, 1) == 0, "world init for sound source");
    world.asset_root = dir.u8string();
    auto actor = std::make_shared<cec::core::AudioSource>(cec::core::Vec3(0.0f));
    actor->setName("sound");
    auto& placed = world.addActor(actor);
    auto* sound = placed.getComponent<cec::core::SoundSourceComponent>();
    expect(sound != nullptr, "audio source actor owns sound component");
    if (!sound) return;
    sound->setAudioAsset("data/audio/tone.pdaudio");
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Range);
    sound->setVolume(0.5f);
    sound->setMinDistance(5.0f);
    sound->setMaxDistance(10.0f);
    sound->setAttenuationExponent(2.0f);
    sound->setPitch(1.5f);
    sound->setStartOffset(0.25f);
    sound->setStartDelay(0.1f);
    sound->setAutoPlay(true);
    sound->setLoop(false);
    expect(std::fabs(sound->effectiveGain(cec::core::Vec3(0.0f)) - 0.5f) < 1e-4f,
           "range sound full volume inside min distance");
    expect(std::fabs(sound->effectiveGain(cec::core::Vec3(7.5f, 0.0f, 0.0f)) - 0.125f) < 1e-4f,
           "range sound attenuates by distance");
    expect(sound->effectiveGain(cec::core::Vec3(20.0f, 0.0f, 0.0f)) == 0.0f,
           "range sound silent beyond max distance");
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Global);
    expect(std::fabs(sound->effectiveGain(cec::core::Vec3(20.0f, 0.0f, 0.0f)) - 0.5f) < 1e-4f,
           "global sound uses uniform volume");
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Range);
    actor->setPosition(cec::core::Vec3(0.0f, 0.0f, 5.0f));
    float left_gain = 0.0f;
    float right_gain = 0.0f;
    const cec::core::Vec3 listener_right(1.0f, 0.0f, 0.0f);
    sound->stereoGains(cec::core::Vec3(0.0f), listener_right, &left_gain, &right_gain);
    expect(std::fabs(left_gain - 1.0f) < 1e-4f && std::fabs(right_gain - 1.0f) < 1e-4f,
           "range sound ahead keeps both ears at original volume");
    actor->setPosition(cec::core::Vec3(5.0f, 0.0f, 0.0f));
    sound->stereoGains(cec::core::Vec3(0.0f), listener_right, &left_gain, &right_gain);
    expect(left_gain < 1e-4f && std::fabs(right_gain - 1.0f) < 1e-4f,
           "range sound on the right fades the left ear");
    actor->setPosition(cec::core::Vec3(-5.0f, 0.0f, 0.0f));
    sound->stereoGains(cec::core::Vec3(0.0f), listener_right, &left_gain, &right_gain);
    expect(std::fabs(left_gain - 1.0f) < 1e-4f && right_gain < 1e-4f,
           "range sound on the left fades the right ear");
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Global);
    actor->setPosition(cec::core::Vec3(5.0f, 0.0f, 0.0f));
    sound->stereoGains(cec::core::Vec3(0.0f), listener_right, &left_gain, &right_gain);
    expect(std::fabs(left_gain - 1.0f) < 1e-4f && std::fabs(right_gain - 1.0f) < 1e-4f,
           "global sound ignores stereo panning");
    actor->setPosition(cec::core::Vec3(0.0f));
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Range);
    std::shared_ptr<cec::core::Actor> sound_copy = actor->clone();
    auto* copied_sound =
        sound_copy ? sound_copy->getComponent<cec::core::SoundSourceComponent>() : nullptr;
    expect(copied_sound && copied_sound->autoPlay() && !copied_sound->loop(),
           "sound clone preserves auto-play and loop");

    const std::string scene = world.saveSceneToString();
    expect(scene.find("sound_source") != std::string::npos, "scene serializes sound component");
    cec::core::World loaded;
    expect(loaded.init(8, 8, 1) == 0, "world init for sound reload");
    loaded.asset_root = dir.u8string();
    loaded.setActorFactory([](const std::string& type_key) {
        cec::core::ensureBuiltinActorClasses();
        return cec::core::createDefaultActorForClass(type_key);
    });
    expect(loaded.loadSceneFromString(scene) == 0 && loaded.actors().size() == 1, "sound scene reload");
    auto* reloaded = loaded.actors().empty() ? nullptr : loaded.actors()[0]->getComponent<cec::core::SoundSourceComponent>();
    expect(reloaded != nullptr && reloaded->audioAsset() == "data/audio/tone.pdaudio" &&
               reloaded->playbackMode() == cec::core::SoundPlaybackMode::Range &&
               std::fabs(reloaded->volume() - 0.5f) < 1e-4f && std::fabs(reloaded->minDistance() - 5.0f) < 1e-4f &&
               std::fabs(reloaded->maxDistance() - 10.0f) < 1e-4f &&
               std::fabs(reloaded->attenuationExponent() - 2.0f) < 1e-4f &&
               std::fabs(reloaded->pitch() - 1.5f) < 1e-4f &&
               std::fabs(reloaded->startOffset() - 0.25f) < 1e-4f &&
               std::fabs(reloaded->startDelay() - 0.1f) < 1e-4f && reloaded->autoPlay() && !reloaded->loop(),
           "sound component parameters round trip");

    cec::core::ScriptInterpreter interpreter;
    expect(interpreter.init() == 0, "script init for sound methods");
    const std::string script =
        "class SoundTester : Actor {\n"
        "  SoundSourceComponent sound_1;\n"
        "  void onGameStart() { sound_1.playOnce(); sound_1.playLoop(); sound_1.stop(); }\n"
        "}\n";
    expect(interpreter.loadSource("sound_test.pdscript", script) == 0, "script declares sound component field");
    cec::core::ScriptValue instance;
    expect(interpreter.createClassInstance("SoundTester", &placed, "Actor", &instance) == 0,
           "script creates instance with sound field");
    expect(interpreter.callClassMethod(instance, "onGameStart") == 0,
           "script calls playOnce playLoop and stop on sound component");
    interpreter.destroy();
}

void testPlayerCamera() {
    using namespace cec::core;
    ensureBuiltinActorClasses();
    const ActorClassInfo* info = findActorClass("player_actor");
    expect(info != nullptr && info->display_name == "PlayerActor", "player actor class registered");
    std::shared_ptr<Actor> player = createDefaultActorForClass("player_actor");
    expect(player != nullptr && dynamic_cast<PlayerActor*>(player.get()) != nullptr, "player actor factory creates PlayerActor");
    if (!player) return;
    auto* camera = player->getComponent<CameraComponent>();
    auto* body = player->getComponent<StaticMeshComponent>();
    expect(camera != nullptr, "player actor owns camera component");
    expect(body != nullptr && body->mesh() == PrimitiveKind::Cube, "player actor uses cube body");
    if (!camera || !body) return;
    expect(std::fabs(camera->fovDegrees() - 70.0f) < 1e-3f, "camera default fov");
    camera->setFovDegrees(75.0f);
    camera->setNearPlane(0.2f);
    camera->setFarPlane(500.0f);
    player->setPosition(Vec3(1.0f, 2.0f, 3.0f));
    player->setRotation(Vec3(0.0f, 0.5f, 0.0f));
    camera->setLocalOffset(Vec3(0.0f, 0.7f, 0.0f));
    camera->setLocalRotation(Vec3(0.1f, 0.0f, 0.0f));
    const Vec3 expected_position = player->position() + Vec3(0.0f, 0.7f, 0.0f);
    expect(length(camera->worldPosition(*player) - expected_position) < 1e-4f,
           "camera world position follows actor");
    const float cp = std::cos(0.1f);
    const Vec3 expected_forward(std::sin(0.5f) * cp, -std::sin(0.1f), std::cos(0.5f) * cp);
    expect(length(camera->worldForward(*player) - expected_forward) < 1e-4f,
           "camera world forward uses actor yaw and local pitch");

    World world;
    world.init(8, 8, 1);
    world.setActorFactory([](const std::string& key) {
        ensureBuiltinActorClasses();
        return createDefaultActorForClass(key);
    });
    world.addActor(player);
    const std::string scene = world.saveSceneToString();
    expect(scene.find("player_actor") != std::string::npos && scene.find("camera") != std::string::npos,
           "scene serializes player actor and camera component");
    World loaded;
    loaded.init(8, 8, 1);
    loaded.setActorFactory([](const std::string& key) {
        ensureBuiltinActorClasses();
        return createDefaultActorForClass(key);
    });
    expect(loaded.loadSceneFromString(scene) == 0 && loaded.actors().size() == 1, "player scene reload");
    std::shared_ptr<Actor> loaded_player = loaded.actors().empty() ? nullptr : loaded.actors()[0];
    expect(loaded_player && dynamic_cast<PlayerActor*>(loaded_player.get()) != nullptr,
           "reloaded player actor keeps PlayerActor type");
    auto* loaded_camera = loaded_player ? loaded_player->getComponent<CameraComponent>() : nullptr;
    expect(loaded_camera != nullptr && std::fabs(loaded_camera->fovDegrees() - 75.0f) < 1e-3f &&
               loaded_camera->nearPlane() == 0.2f && loaded_camera->farPlane() == 500.0f,
           "camera component parameters round trip");
    if (!loaded_camera || !loaded_player) return;
    OrbitCamera orbit;
    orbit.setViewport(1280, 720);
    loaded_camera->applyTo(orbit, *loaded_player);
    expect(length(orbit.position() - loaded_camera->worldPosition(*loaded_player)) < 1e-3f,
           "camera component applies its position to the play camera");
    const Ray center_ray = orbit.rayFromScreen(640, 360);
    expect(dot(center_ray.dir, loaded_camera->worldForward(*loaded_player)) > 0.999f,
           "camera component applies its look direction to the play camera");
}

void testCameraActor() {
    using namespace cec::core;
    ensureBuiltinActorClasses();
    const ActorClassInfo* info = findActorClass("camera_actor");
    expect(info != nullptr && info->display_name == "CameraActor", "camera actor class registered");
    std::shared_ptr<Actor> actor = createDefaultActorForClass("camera_actor");
    expect(actor != nullptr && dynamic_cast<CameraActor*>(actor.get()) != nullptr,
           "camera actor factory creates CameraActor");
    if (!actor) return;
    auto* camera = actor->getComponent<CameraComponent>();
    expect(actor->components().size() == 1 && camera != nullptr &&
               dynamic_cast<CameraComponent*>(actor->rootComponent()) != nullptr &&
               actor->getComponent<StaticMeshComponent>() == nullptr,
           "camera actor owns only its camera component");
    expect(!actor->physics().enabled, "camera actor has physics disabled");
    if (!camera) return;
    actor->setPosition(Vec3(4.0f, 6.0f, 8.0f));
    actor->setRotation(Vec3(0.0f, 0.75f, 0.0f));
    camera->setFovDegrees(58.0f);
    camera->setNearPlane(0.15f);
    camera->setFarPlane(750.0f);

    World world;
    expect(world.init(8, 8, 1) == 0, "world init for camera actor");
    world.setActorFactory([](const std::string& key) {
        ensureBuiltinActorClasses();
        return createDefaultActorForClass(key);
    });
    world.addActor(actor);
    const std::string scene = world.saveSceneToString();
    expect(scene.find("camera_actor") != std::string::npos, "scene serializes camera actor type");
    World loaded;
    expect(loaded.init(8, 8, 1) == 0, "loaded world init for camera actor");
    loaded.setActorFactory([](const std::string& key) {
        ensureBuiltinActorClasses();
        return createDefaultActorForClass(key);
    });
    expect(loaded.loadSceneFromString(scene) == 0 && loaded.actors().size() == 1, "camera actor scene reload");
    std::shared_ptr<Actor> loaded_actor = loaded.actors().empty() ? nullptr : loaded.actors()[0];
    auto* loaded_camera = loaded_actor ? loaded_actor->getComponent<CameraComponent>() : nullptr;
    expect(loaded_actor && dynamic_cast<CameraActor*>(loaded_actor.get()) != nullptr &&
               loaded_actor->components().size() == 1 && loaded_camera != nullptr,
           "reloaded camera actor keeps its type and single camera component");
    expect(loaded_camera != nullptr && std::fabs(loaded_camera->fovDegrees() - 58.0f) < 1e-3f &&
               loaded_camera->nearPlane() == 0.15f && loaded_camera->farPlane() == 750.0f &&
               length(loaded_actor->position() - Vec3(4.0f, 6.0f, 8.0f)) < 1e-4f,
           "camera actor transform and camera parameters round trip");
}

void testProjectPlayerBindings(const std::filesystem::path& dir) {
    using namespace cec::core;
    const std::filesystem::path project_dir = dir / "project_bindings";
    std::error_code ec;
    std::filesystem::create_directories(project_dir / "data" / "maps", ec);
    Project project;
    project.setName("bindings");
    project.setResourceDirectory("data");
    project.addMap("bindings map", "cec_scene 17\n");
    project.playerBindings().set(PlayerAction::Forward, KeyChord{0x26, false, false, false});
    project.playerBindings().set(PlayerAction::Sprint, KeyChord{' ', false, false, false});
    project.openedTabs() = {"main", "material:builtin:default", "everything:workspace"};
    project.setFocusedTab("everything:workspace");
    const std::filesystem::path project_path = project_dir / "bindings.stgproj";
    expect(project.saveToFile(project_path.u8string()) == 0, "project with player bindings saves");
    Project loaded;
    expect(loaded.loadFromFile(project_path.u8string()) == 0, "project with player bindings loads");
    expect(loaded.playerBindings().get(PlayerAction::Forward).key == 0x26 &&
               loaded.playerBindings().get(PlayerAction::Sprint).key == ' ' &&
               loaded.playerBindings().get(PlayerAction::Backward).key == 'S',
           "project player key bindings round trip");
    expect(loaded.openedTabs().size() == 3 && loaded.openedTabs()[0] == "main" &&
               loaded.openedTabs()[1] == "material:builtin:default" &&
               loaded.openedTabs()[2] == "everything:workspace" &&
               loaded.focusedTab() == "everything:workspace",
           "project opened tab order and focused tab round trip");
}

void writeSkinnedFbx(const std::filesystem::path& path) {
    const char* fbx =
        "; FBX 7.4.0 project file\n"
        "FBXHeaderExtension:  {\n"
        "  FBXHeaderVersion: 1003\n"
        "  FBXVersion: 7400\n"
        "}\n"
        "Objects:  {\n"
        "  Model: 100, \"Model::Root\", \"LimbNode\" {\n"
        "    Properties70:  {\n"
        "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",0,0,0\n"
        "      P: \"Lcl Rotation\", \"Lcl Rotation\", \"\", \"A\",0,0,0\n"
        "      P: \"Lcl Scaling\", \"Lcl Scaling\", \"\", \"A\",1,1,1\n"
        "      P: \"RotationOrder\", \"enum\", \"\", \"\",0\n"
        "    }\n"
        "  }\n"
        "  Model: 102, \"Model::Armature\", \"Null\" {\n"
        "    Properties70:  {\n"
        "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",0,0,0\n"
        "      P: \"Lcl Rotation\", \"Lcl Rotation\", \"\", \"A\",0,0,0\n"
        "      P: \"Lcl Scaling\", \"Lcl Scaling\", \"\", \"A\",1,1,1\n"
        "    }\n"
        "  }\n"
        "  Model: 101, \"Model::Body\", \"Mesh\" {\n"
        "    Properties70:  {\n"
        "    }\n"
        "  }\n"
        "  Model: 110, \"Model::StaticTriangle\", \"Mesh\" {\n"
        "    Properties70:  {\n"
        "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",5,0,0\n"
        "    }\n"
        "  }\n"
        "  Geometry: 200, \"Geometry::BodyMesh\", \"Mesh\" {\n"
        "    Vertices: *12 { a: 0,0,0, 0,1,0, 1,1,0, 1,0,0 }\n"
        "    PolygonVertexIndex: *4 { a: 0,1,2,-4 }\n"
        "    LayerElementNormal: 0 {\n"
        "      Version: 101\n"
        "      MappingInformationType: \"ByPolygonVertex\"\n"
        "      ReferenceInformationType: \"Direct\"\n"
        "      Normals: *12 { a: 0,0,1, 0,0,1, 0,0,1, 0,0,1 }\n"
        "    }\n"
        "    LayerElementUV: 0 {\n"
        "      Version: 101\n"
        "      MappingInformationType: \"ByPolygonVertex\"\n"
        "      ReferenceInformationType: \"IndexToDirect\"\n"
        "      UV: *8 { a: 0,0, 0,1, 1,1, 1,0 }\n"
        "      UVIndex: *4 { a: 0,1,2,3 }\n"
        "    }\n"
        "    LayerElementMaterial: 0 {\n"
        "      Version: 101\n"
        "      MappingInformationType: \"AllSame\"\n"
        "      ReferenceInformationType: \"IndexToDirect\"\n"
        "      Materials: *1 { a: 0 }\n"
        "    }\n"
        "  }\n"
        "  Geometry: 210, \"Geometry::StaticMesh\", \"Mesh\" {\n"
        "    Vertices: *9 { a: 0,0,0, 1,0,0, 0,1,0 }\n"
        "    PolygonVertexIndex: *3 { a: 0,1,-3 }\n"
        "    LayerElementMaterial: 0 {\n"
        "      MappingInformationType: \"AllSame\"\n"
        "      ReferenceInformationType: \"IndexToDirect\"\n"
        "      Materials: *1 { a: 0 }\n"
        "    }\n"
        "  }\n"
        "  Material: 400, \"Material::BodyMat\", \"\" {\n"
        "    Properties70:  {\n"
        "      P: \"DiffuseColor\", \"Color\", \"\", \"A\",0.2,0.4,0.8\n"
        "      P: \"TwoSided\", \"bool\", \"\", \"\",1\n"
        "    }\n"
        "  }\n"
        "  Material: 401, \"Material::StaticMat\", \"\" {\n"
        "    Properties70:  {\n"
        "      P: \"DiffuseColor\", \"Color\", \"\", \"A\",0.8,0.2,0.1\n"
        "    }\n"
        "  }\n"
        "  Deformer: 300, \"Deformer::Skin Body\", \"Skin\" {\n"
        "    Version: 101\n"
        "  }\n"
        "  Deformer: 301, \"SubDeformer::Cluster Root\", \"Cluster\" {\n"
        "    Version: 100\n"
        "    Indexes: *4 { a: 0,1,2,3 }\n"
        "    Weights: *4 { a: 1,1,1,1 }\n"
        "    Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
        "    TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
        "  }\n"
        "  AnimationStack: 500, \"AnimStack::Take001\", \"\" {\n"
        "    Properties70:  {\n"
        "      P: \"LocalStart\", \"KTime\", \"Time\", \"\",0\n"
        "      P: \"LocalStop\", \"KTime\", \"Time\", \"\",46186158000\n"
        "    }\n"
        "  }\n"
        "  AnimationLayer: 501, \"AnimLayer::BaseLayer\", \"\" {\n"
        "  }\n"
        "  AnimationCurveNode: 502, \"AnimCurveNode::R\", \"\" {\n"
        "    Properties70:  {\n"
        "      P: \"d|X\", \"Number\", \"\", \"A\",0\n"
        "      P: \"d|Y\", \"Number\", \"\", \"A\",0\n"
        "      P: \"d|Z\", \"Number\", \"\", \"A\",0\n"
        "    }\n"
        "  }\n"
        "  AnimationCurve: 503, \"AnimCurve::\", \"\" {\n"
        "    Default: 0\n"
        "    KeyVer: 4008\n"
        "    KeyTime: *2 { a: 0, 46186158000 }\n"
        "    KeyValueFloat: *2 { a: 0, 90 }\n"
        "  }\n"
        "}\n"
        "Connections:  {\n"
        "  C: \"OO\",100,102\n"
        "  C: \"OO\",101,102\n"
        "  C: \"OO\",200,101\n"
        "  C: \"OO\",400,101\n"
        "  C: \"OO\",210,110\n"
        "  C: \"OO\",401,110\n"
        "  C: \"OO\",300,200\n"
        "  C: \"OO\",301,300\n"
        "  C: \"OO\",301,100\n"
        "  C: \"OO\",500,501\n"
        "  C: \"OO\",502,501\n"
        "  C: \"OP\",502,100,\"Lcl Rotation\"\n"
        "  C: \"OP\",503,502,\"d|Z\"\n"
        "}\n";
    std::ofstream out(path, std::ios::binary);
    out << fbx;
}

struct BinaryFbxNode {
    std::string name;
    std::uint32_t property_count = 0;
    std::vector<unsigned char> properties;
    std::vector<BinaryFbxNode> children;
};

void appendI64(std::vector<unsigned char>* out, std::int64_t value) {
    for (int i = 0; i < 8; ++i) out->push_back(static_cast<unsigned char>((static_cast<std::uint64_t>(value) >> (i * 8)) & 0xFFu));
}

void appendI32(std::vector<unsigned char>* out, std::int32_t value) {
    writeU32(out, static_cast<std::uint32_t>(value));
}

void appendDouble(std::vector<unsigned char>* out, double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    for (int i = 0; i < 8; ++i) out->push_back(static_cast<unsigned char>((bits >> (i * 8)) & 0xFFu));
}

void appendFbxString(std::vector<unsigned char>* out, const std::string& text) {
    out->push_back('S');
    writeU32(out, static_cast<std::uint32_t>(text.size()));
    appendBytes(out, text.data(), text.size());
}

void appendFbxLong(std::vector<unsigned char>* out, std::int64_t value) {
    out->push_back('L');
    appendI64(out, value);
}

void appendFbxDouble(std::vector<unsigned char>* out, double value) {
    out->push_back('D');
    appendDouble(out, value);
}

std::vector<unsigned char> zlibStoredBlock(const std::vector<unsigned char>& raw) {
    std::vector<unsigned char> out;
    out.push_back(0x78);
    out.push_back(0x01);
    out.push_back(0x01);
    const std::uint16_t length = static_cast<std::uint16_t>(raw.size());
    writeU16(&out, length);
    writeU16(&out, static_cast<std::uint16_t>(~length));
    appendBytes(&out, raw.data(), raw.size());
    writeU32(&out, 0);
    return out;
}

void appendFbxArray(std::vector<unsigned char>* out, char type, const std::vector<unsigned char>& raw,
                    std::uint32_t count) {
    out->push_back(static_cast<unsigned char>(type));
    writeU32(out, count);
    writeU32(out, 1);
    const std::vector<unsigned char> compressed = zlibStoredBlock(raw);
    writeU32(out, static_cast<std::uint32_t>(compressed.size()));
    appendBytes(out, compressed.data(), compressed.size());
}

BinaryFbxNode makePropertyNode(const std::string& name, const std::vector<double>& values) {
    BinaryFbxNode prop;
    prop.name = "P";
    prop.property_count = static_cast<std::uint32_t>(4 + values.size());
    appendFbxString(&prop.properties, name);
    appendFbxString(&prop.properties, name);
    appendFbxString(&prop.properties, "");
    appendFbxString(&prop.properties, "A");
    for (double value : values) appendFbxDouble(&prop.properties, value);
    return prop;
}

BinaryFbxNode makeModelNode(std::int64_t id, const std::string& name, const std::string& type,
                            const std::vector<BinaryFbxNode>& properties) {
    BinaryFbxNode node;
    node.name = "Model";
    node.property_count = 3;
    appendFbxLong(&node.properties, id);
    std::string packed_name = name;
    packed_name.push_back('\0');
    packed_name.push_back('\x01');
    packed_name += "Model";
    appendFbxString(&node.properties, packed_name);
    appendFbxString(&node.properties, type);
    BinaryFbxNode props;
    props.name = "Properties70";
    props.children = properties;
    node.children.push_back(std::move(props));
    return node;
}

BinaryFbxNode makeConnectionNode(const std::string& type, std::int64_t src, std::int64_t dst,
                                 const std::string& prop) {
    BinaryFbxNode node;
    node.name = "C";
    node.property_count = prop.empty() ? 3u : 4u;
    appendFbxString(&node.properties, type);
    appendFbxLong(&node.properties, src);
    appendFbxLong(&node.properties, dst);
    if (!prop.empty()) appendFbxString(&node.properties, prop);
    return node;
}

void appendBinaryNode(std::vector<unsigned char>* out, const BinaryFbxNode& node) {
    const size_t start = out->size();
    writeU32(out, 0);
    writeU32(out, node.property_count);
    writeU32(out, static_cast<std::uint32_t>(node.properties.size()));
    out->push_back(static_cast<unsigned char>(node.name.size()));
    appendBytes(out, node.name.data(), node.name.size());
    appendBytes(out, node.properties.data(), node.properties.size());
    for (const BinaryFbxNode& child : node.children) appendBinaryNode(out, child);
    if (!node.children.empty()) {
        for (int i = 0; i < 13; ++i) out->push_back(0);
    }
    const std::uint32_t end = static_cast<std::uint32_t>(out->size());
    for (int i = 0; i < 4; ++i) (*out)[start + i] = static_cast<unsigned char>((end >> (i * 8)) & 0xFFu);
}

void writeBinaryTriangleFbx(const std::filesystem::path& path) {
    std::vector<unsigned char> file;
    static const char kMagic[] = "Kaydara FBX Binary  \x00\x1a\x00";
    appendBytes(&file, kMagic, 23);
    writeU32(&file, 7400);
    BinaryFbxNode objects;
    objects.name = "Objects";
    objects.children.push_back(makeModelNode(100, "Cube", "Mesh",
                                             {makePropertyNode("Lcl Translation", {5.0, 0.0, 0.0})}));
    BinaryFbxNode geometry;
    geometry.name = "Geometry";
    geometry.property_count = 3;
    appendFbxLong(&geometry.properties, 200);
    std::string packed_geometry = "CubeMesh";
    packed_geometry.push_back('\0');
    packed_geometry.push_back('\x01');
    packed_geometry += "Geometry";
    appendFbxString(&geometry.properties, packed_geometry);
    appendFbxString(&geometry.properties, "Mesh");
    BinaryFbxNode vertices_node;
    vertices_node.name = "Vertices";
    vertices_node.property_count = 1;
    std::vector<unsigned char> raw;
    for (double value : {0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0}) appendDouble(&raw, value);
    appendFbxArray(&vertices_node.properties, 'd', raw, 9);
    geometry.children.push_back(std::move(vertices_node));
    BinaryFbxNode pvi_node;
    pvi_node.name = "PolygonVertexIndex";
    pvi_node.property_count = 1;
    raw.clear();
    appendI32(&raw, 0);
    appendI32(&raw, 1);
    appendI32(&raw, -3);
    appendFbxArray(&pvi_node.properties, 'i', raw, 3);
    geometry.children.push_back(std::move(pvi_node));
    BinaryFbxNode material_layer;
    material_layer.name = "LayerElementMaterial";
    material_layer.property_count = 1;
    appendFbxDouble(&material_layer.properties, 0.0);
    BinaryFbxNode mapping;
    mapping.name = "MappingInformationType";
    mapping.property_count = 1;
    appendFbxString(&mapping.properties, "AllSame");
    material_layer.children.push_back(std::move(mapping));
    BinaryFbxNode ref;
    ref.name = "ReferenceInformationType";
    ref.property_count = 1;
    appendFbxString(&ref.properties, "IndexToDirect");
    material_layer.children.push_back(std::move(ref));
    BinaryFbxNode materials;
    materials.name = "Materials";
    materials.property_count = 1;
    raw.clear();
    appendI64(&raw, 0);
    appendFbxArray(&materials.properties, 'l', raw, 1);
    material_layer.children.push_back(std::move(materials));
    geometry.children.push_back(std::move(material_layer));
    objects.children.push_back(std::move(geometry));
    BinaryFbxNode material;
    material.name = "Material";
    material.property_count = 3;
    appendFbxLong(&material.properties, 300);
    std::string packed_material = "Mat";
    packed_material.push_back('\0');
    packed_material.push_back('\x01');
    packed_material += "Material";
    appendFbxString(&material.properties, packed_material);
    appendFbxString(&material.properties, "");
    objects.children.push_back(std::move(material));
    appendBinaryNode(&file, objects);
    BinaryFbxNode connections;
    connections.name = "Connections";
    connections.children.push_back(makeConnectionNode("OO", 200, 100, ""));
    connections.children.push_back(makeConnectionNode("OO", 300, 100, ""));
    appendBinaryNode(&file, connections);
    for (int i = 0; i < 13; ++i) file.push_back(0);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
}

void testFbxBinaryImport(const std::filesystem::path& dir) {
    using namespace cec::core;
    const std::filesystem::path source = dir / "triangle_binary.fbx";
    writeBinaryTriangleFbx(source);
    FbxImportResult result;
    std::string error;
    expect(readFbx(source.u8string(), &result, &error), "read binary FBX with zlib arrays");
    expect(result.static_meshes.size() == 1 && result.skeletal_meshes.empty() && result.animations.empty(),
           "binary FBX extracts a static mesh only");
    if (result.static_meshes.size() != 1) {
        std::printf("INFO: binary FBX error: %s\n", error.c_str());
        return;
    }
    expect(!result.static_meshes[0].name.empty() &&
               result.static_meshes[0].name.find('\0') == std::string::npos &&
               result.static_meshes[0].name.find("Cube") != std::string::npos,
           "binary FBX object name uses the packed name/class encoding");
    const auto asset = makeMeshAsset(std::move(result.static_meshes[0].mesh), &error);
    expect(asset && asset->mesh.vertices.size() == 3 && asset->mesh.indices.size() == 3 &&
               asset->materials.size() == 1,
           "binary FBX geometry decodes and validates");
    if (!asset) return;
    float max_x = -1e30f;
    for (const Vertex& vertex : asset->mesh.vertices) max_x = std::max(max_x, vertex.position.x);
    expect(std::fabs(max_x - 6.0f) < 1e-4f, "binary FBX model transform is baked");
}

void testFbxImport(const std::filesystem::path& dir) {
    using namespace cec::core;
    const std::filesystem::path source = dir / "skinned_ascii.fbx";
    writeSkinnedFbx(source);
    FbxImportResult result;
    std::string error;
    expect(readFbx(source.u8string(), &result, &error), "read ascii FBX");
    expect(result.static_meshes.size() == 1 && result.skeletal_meshes.size() == 1 &&
               result.animations.size() == 1,
           "FBX extracts static mesh skeletal mesh and animation");
    if (result.static_meshes.size() != 1 || result.skeletal_meshes.size() != 1 || result.animations.size() != 1) {
        std::printf("INFO: FBX extraction error: %s\n", error.c_str());
        return;
    }
    const auto static_asset = makeMeshAsset(result.static_meshes[0].mesh, &error);
    expect(static_asset != nullptr && static_asset->mesh.vertices.size() == 3 &&
               static_asset->mesh.indices.size() == 3 && static_asset->materials.size() == 1,
           "FBX static mesh validates and keeps material");
    float max_x = -1e30f;
    for (const Vertex& vertex : static_asset->mesh.vertices) max_x = std::max(max_x, vertex.position.x);
    expect(std::fabs(max_x - 6.0f) < 1e-4f, "FBX static mesh bakes model translation");
    const auto skeletal_asset = makeSkeletalMeshAsset(std::move(result.skeletal_meshes[0].mesh), &error);
    expect(skeletal_asset != nullptr && skeletal_asset->joints.size() == 2 &&
               skeletal_asset->skin_weights.size() == skeletal_asset->geometry->mesh.vertices.size() &&
               skeletal_asset->geometry->mesh.indices.size() == 6,
           "FBX skeletal mesh validates joints and weights");
    if (!skeletal_asset) return;
    bool weight_ok = true;
    for (const SkinWeight& weight : skeletal_asset->skin_weights)
        weight_ok = weight_ok && std::fabs(weight.weights[0] - 1.0f) < 1e-4f && weight.joints[0] == 1;
    expect(weight_ok, "FBX skin weights bind vertices to the Root joint");
    std::shared_ptr<const SkeletalAnimationAsset> animation;
    expect(makeSkeletalAnimationAsset(std::move(result.animations[0].animation), &animation, &error),
           "FBX animation validates");
    expect(animation && animation->joint_names.size() == 2 && animation->clips.size() == 1 &&
               std::fabs(animation->clips[0].duration - 1.0f) < 1e-4f,
           "FBX animation clip duration and joint count");

    const std::filesystem::path extra = dir / "fbx_asset_dir";
    std::filesystem::create_directories(extra / "data" / "skeletal_meshes");
    std::filesystem::create_directories(extra / "data" / "animations");
    const std::string skeletal_path = (extra / "data" / "skeletal_meshes" / "body.pdskel").u8string();
    const std::string animation_path = (extra / "data" / "animations" / "body.pdanim").u8string();
    expect(saveSkeletalMeshAsset(skeletal_path, *skeletal_asset, &error), "save pdskel");
    expect(saveSkeletalAnimationAsset(animation_path, *animation, &error), "save pdanim");
    SkeletalMeshData loaded_mesh;
    SkeletalAnimationAsset loaded_anim;
    expect(loadSkeletalMeshAsset(skeletal_path, &loaded_mesh, &error) &&
               loaded_mesh.skin_weights.size() == skeletal_asset->skin_weights.size(),
           "pdskel round trip");
    expect(loadSkeletalAnimationAsset(animation_path, &loaded_anim, &error) && loaded_anim.clips.size() == 1 &&
               loaded_anim.clips[0].poses.size() == loaded_anim.clips[0].times.size() * 2,
           "pdanim round trip");

    World world;
    expect(world.init(8, 8, 1) == 0, "world init for FBX skeletal");
    world.asset_root = extra.u8string();
    auto actor = std::make_shared<Actor>();
    actor->setName("FBX Character");
    auto* skeletal =
        dynamic_cast<SkeletalMeshComponent*>(actor->addComponent(std::make_shared<SkeletalMeshComponent>()));
    expect(skeletal != nullptr, "actor accepts skeletal mesh component");
    if (!skeletal) return;
    expect(world.setSkeletalMeshAsset(*skeletal, "data/skeletal_meshes/body.pdskel", &error) &&
               world.setAnimationAsset(*skeletal, "data/animations/body.pdanim", &error),
           "world loads skeletal mesh and animation");
    auto& placed = world.addActor(actor);
    Mesh rest_mesh;
    expect(skeletal->buildDeformedMesh(&rest_mesh) && rest_mesh.vertices.size() == 6, "skeletal rest pose builds mesh");
    skeletal->setAnimationTime(1.0f);
    Mesh posed_mesh;
    expect(skeletal->buildDeformedMesh(&posed_mesh), "skeletal animated pose builds mesh");
    bool rotated = false;
    for (size_t i = 0; i < rest_mesh.vertices.size() && i < posed_mesh.vertices.size(); ++i) {
        const Vec3 rest = rest_mesh.vertices[i].position;
        const Vec3 posed = posed_mesh.vertices[i].position;
        if (length(rest - Vec3(1.0f, 0.0f, 0.0f)) < 1e-4f && length(posed - Vec3(0.0f, 1.0f, 0.0f)) < 1e-4f)
            rotated = true;
    }
    expect(rotated, "skeletal animation rotates vertices around the animated joint");
    skeletal->setAnimationTime(0.5f);
    skeletal->advanceAnimation(0.25f);
    expect(std::fabs(skeletal->animationTime() - 0.75f) < 1e-4f, "skeletal animation advances playback time");
    std::shared_ptr<Actor> cloned = placed.clone();
    auto* cloned_skeletal = cloned ? cloned->getComponent<SkeletalMeshComponent>() : nullptr;
    expect(cloned_skeletal && cloned_skeletal->meshAssetId() == placed.getComponent<SkeletalMeshComponent>()->meshAssetId() &&
               cloned_skeletal->animationAssetId() == "data/animations/body.pdanim" &&
               std::fabs(cloned_skeletal->animationTime() - 0.75f) < 1e-4f,
           "skeletal component clone preserves mesh animation and playback time");
    const std::string scene = world.saveSceneToString();
    expect(scene.find("cec_scene 19") == 0 && scene.find("skeletal_mesh") != std::string::npos,
           "scene serializes skeletal mesh component as v19");
    World loaded;
    expect(loaded.init(8, 8, 1) == 0, "world init for skeletal scene reload");
    loaded.asset_root = extra.u8string();
    expect(loaded.loadSceneFromString(scene) == 0 && loaded.actors().size() == 1, "skeletal scene reload");
    auto* reloaded = loaded.actors().empty() ? nullptr : loaded.actors()[0]->getComponent<SkeletalMeshComponent>();
    expect(reloaded && reloaded->skeletalAsset() && reloaded->animationAsset() &&
               reloaded->meshAssetId() == "data/skeletal_meshes/body.pdskel" &&
               reloaded->animationAssetId() == "data/animations/body.pdanim" &&
               std::fabs(reloaded->animationTime() - 0.75f) < 1e-4f,
           "skeletal scene parameters round trip");
}

void testProjectModuleAbiGuard() {
    using namespace cec::core;
    const project::HostApi& host = project::defaultHostApi();
    removeActorClassesBySource(ActorClassSource::ProjectCpp);
    project::ProjectActorFactory factory = []() -> std::shared_ptr<Actor> { return std::make_shared<Actor>(); };
    expect(host.register_actor_class_checked != nullptr, "host exposes checked project actor registration");
    expect(host.register_actor_class("legacy_test_actor", "Legacy", "actor", factory) != 0 &&
               findActorClass("legacy_test_actor") == nullptr,
           "legacy project module actor registration is rejected without affecting class registry");
    expect(host.register_actor_class_checked(project::projectModuleAbiSignature() ^ 1u, "abi_bad_actor", "Bad ABI",
                                             "actor", factory) != 0 &&
               findActorClass("abi_bad_actor") == nullptr,
           "project module with mismatched core ABI is rejected");
    expect(host.register_actor_class_checked(project::projectModuleAbiSignature(), "abi_ok_actor", "Good ABI",
                                             "actor", factory) == 0 &&
               findActorClass("abi_ok_actor") != nullptr,
           "project module with current core ABI registers its actor class");
    std::shared_ptr<Actor> actor = createDefaultActorForClass("abi_ok_actor");
    expect(actor != nullptr, "checked project actor class can be instantiated");
    removeActorClassesBySource(ActorClassSource::ProjectCpp);
}

void testMaterialTextureCleanup(const std::filesystem::path& root) {
    using namespace cec::core;
    namespace fs = std::filesystem;
    const fs::path project = root / "material_texture_cleanup";
    const fs::path resource = project / "data";
    std::error_code ec;
    fs::create_directories(resource / "materials" / "instances", ec);
    MaterialLibrary library;
    library.ensureBuiltins();
    const std::string texture = "data/textures/cleanup.pdtexture";
    MaterialAsset material = createDefaultMaterial("project:CleanupMat", "CleanupMat");
    MaterialNode texture_node;
    texture_node.id = 9000;
    texture_node.type = "texture_sample";
    texture_node.name = "cleanup_texture";
    texture_node.texture = texture;
    material.graph.nodes.push_back(texture_node);
    expect(library.saveProjectMaterial(material, resource.u8string()) == 0,
           "material with texture reference is saved");
    MaterialAsset instance = createDefaultMaterial("instance:CleanupInst", "CleanupInst");
    instance.is_instance = true;
    instance.base_material_id = "project:CleanupMat";
    instance.graph.nodes.push_back(texture_node);
    MaterialTextureOverride override_item;
    override_item.name = texture_node.name;
    override_item.path = texture + "#normal";
    instance.instance_texture_overrides.push_back(override_item);
    expect(library.saveProjectMaterial(instance, resource.u8string()) == 0,
           "material instance with texture override is saved");
    expect(library.clearTextureReferences(texture, resource.u8string()) > 0,
           "texture cleanup reports cleaned material references");
    const MaterialAsset* cleaned = library.findProject("CleanupMat");
    const MaterialNode* cleaned_node = cleaned ? findMaterialNode(*cleaned, 9000) : nullptr;
    expect(cleaned_node && cleaned_node->texture.empty(), "base material texture node is cleared");
    const MaterialAsset* cleaned_instance = library.findInstance("CleanupInst");
    expect(cleaned_instance && cleaned_instance->instance_texture_overrides.empty(),
           "material instance texture override is removed");
    MaterialLibrary reloaded;
    reloaded.ensureBuiltins();
    reloaded.loadProject(resource.u8string());
    const MaterialAsset* reloaded_material = reloaded.findProject("CleanupMat");
    const MaterialAsset* reloaded_instance = reloaded.findInstance("CleanupInst");
    bool references_remain = false;
    if (reloaded_material) {
        for (const MaterialNode& node : reloaded_material->graph.nodes) {
            std::string unused;
            if (replaceTextureReference(node.texture, texture, "", &unused)) references_remain = true;
        }
    }
    if (reloaded_instance) {
        for (const MaterialNode& node : reloaded_instance->graph.nodes) {
            std::string unused;
            if (replaceTextureReference(node.texture, texture, "", &unused)) references_remain = true;
        }
        for (const MaterialTextureOverride& item : reloaded_instance->instance_texture_overrides) {
            std::string unused;
            if (replaceTextureReference(item.path, texture, "", &unused)) references_remain = true;
        }
    }
    expect(!references_remain, "texture cleanup persists after material library reload");
}

void testNaturalObjectGeneration(const std::filesystem::path& root) {
    using namespace cec::core;
    expect(naturalObjectTypeCount() == 8, "eight built-in natural object types are registered");
    MaterialLibrary library;
    expect(library.find("builtin:natural_rock") != nullptr && library.find("builtin:natural_grass") != nullptr &&
               library.find("builtin:natural_leaves") != nullptr && library.find("builtin:natural_bark") != nullptr,
           "built-in natural materials exist");
    int category_counts[3] = {0, 0, 0};
    for (int i = 0; i < naturalObjectTypeCount(); ++i) {
        const auto type = static_cast<NaturalObjectType>(i);
        const NaturalObjectCategory category = naturalObjectCategory(type);
        const bool tree = category == NaturalObjectCategory::Tree;
        ++category_counts[static_cast<int>(category)];
        expect(naturalObjectTypeKey(type) != nullptr && naturalObjectTypeKey(type)[0] != '\0',
               "natural object type has a stable key");
        NaturalObjectParams params = defaultNaturalObjectParams(type);
        expect(library.find(params.material_a) != nullptr, "natural object default primary material is built in");
        if (tree) expect(library.find(params.material_b) != nullptr, "tree default bark material is built in");
        MeshAsset first;
        std::string error;
        const bool built = buildNaturalObjectMesh(params, &first, &error);
        expect(built, "default natural object mesh builds");
        if (!built) continue;
        expect(!first.mesh.vertices.empty() && first.mesh.indices.size() >= 3 && first.mesh.indices.size() % 3 == 0,
               "natural object mesh contains triangles");
        expect(first.has_uv, "natural object mesh contains UVs");
        expect(first.materials.size() == (tree ? 2u : 1u), "natural object material slots match its category");
        if (tree) {
            expect(first.materials[0].material_id == params.material_b &&
                       first.materials[1].material_id == params.material_a && first.parts.size() == 2,
                   "tree uses separate bark and foliage material parts");
        } else {
            expect(first.materials[0].material_id == params.material_a && first.parts.size() == 1,
                   "rock and grass use the selected primary material");
        }
        bool indices_valid = true;
        for (unsigned int index : first.mesh.indices) {
            if (index >= first.mesh.vertices.size()) indices_valid = false;
        }
        expect(indices_valid, "natural object indices stay inside the vertex buffer");
        bool vertex_data_valid = true;
        bool has_uv = false;
        for (const Vertex& vertex : first.mesh.vertices) {
            const bool finite = std::isfinite(vertex.position.x) && std::isfinite(vertex.position.y) &&
                                std::isfinite(vertex.position.z) && std::isfinite(vertex.normal.x) &&
                                std::isfinite(vertex.normal.y) && std::isfinite(vertex.normal.z) &&
                                std::isfinite(vertex.uv.x) && std::isfinite(vertex.uv.y);
            const bool normal_ok = length(vertex.normal) > 0.5f;
            const bool uv_ok = vertex.uv.x >= -1e-4f && vertex.uv.y >= -1e-4f;
            if (vertex.uv.x > 1e-5f || vertex.uv.y > 1e-5f) has_uv = true;
            if (!finite || !normal_ok || !uv_ok) vertex_data_valid = false;
        }
        expect(vertex_data_valid && has_uv, "natural object vertices have finite normals and non-trivial UVs");
        const Aabb bounds = first.mesh.bounds();
        if (!(std::fabs(bounds.min.y) < 0.002f && bounds.max.y - bounds.min.y > 0.05f)) {
            std::printf("  %s bounds y: min=%.5f max=%.5f\n", naturalObjectTypeKey(type), bounds.min.y, bounds.max.y);
        }
        expect(std::fabs(bounds.min.y) < 0.002f && bounds.max.y - bounds.min.y > 0.05f,
               "natural object sits on the ground plane and has visible height");
        MeshAsset same;
        expect(buildNaturalObjectMesh(params, &same, &error) && same.mesh.vertices.size() == first.mesh.vertices.size() &&
                   same.mesh.indices == first.mesh.indices,
               "same natural object parameters reproduce the same mesh");
        bool deterministic = true;
        for (size_t i = 0; same.mesh.vertices.size() == first.mesh.vertices.size() && i < first.mesh.vertices.size();
             ++i) {
            const Vec3 delta = same.mesh.vertices[i].position - first.mesh.vertices[i].position;
            if (length(delta) > 1e-6f) deterministic = false;
        }
        expect(deterministic, "same natural object seed reproduces identical vertex positions");
        NaturalObjectParams other_params = params;
        other_params.seed = params.seed + 1u;
        MeshAsset other;
        expect(buildNaturalObjectMesh(other_params, &other, &error), "different natural object seed builds");
        bool differs = other.mesh.vertices.size() != first.mesh.vertices.size();
        if (!differs) {
            for (size_t i = 0; i < first.mesh.vertices.size(); ++i) {
                const Vec3 delta = other.mesh.vertices[i].position - first.mesh.vertices[i].position;
                if (length(delta) > 1e-4f) {
                    differs = true;
                    break;
                }
            }
        }
        expect(differs, "different natural object seed changes geometry");
    }
    expect(category_counts[0] == 3 && category_counts[1] == 2 && category_counts[2] == 3,
           "natural object category counts cover rocks, grass and trees");

    NaturalObjectParams detail_low = defaultNaturalObjectParams(NaturalObjectType::RockRounded);
    detail_low.detail = 1;
    NaturalObjectParams detail_high = detail_low;
    detail_high.detail = 20;
    MeshAsset low_mesh;
    MeshAsset high_mesh;
    std::string error;
    expect(buildNaturalObjectMesh(detail_low, &low_mesh, &error) &&
               buildNaturalObjectMesh(detail_high, &high_mesh, &error),
           "rock detail variations build");
    expect(high_mesh.mesh.indices.size() > low_mesh.mesh.indices.size(),
           "rounded rock detail supports values up to 20");
    expect(high_mesh.mesh.indices.size() / 3 <= 9000, "rounded rock detail 20 remains within a sane triangle budget");

    NaturalObjectParams section_single = defaultNaturalObjectParams(NaturalObjectType::RockSectioned);
    NaturalObjectParams section_double = section_single;
    section_double.cut_count = 2;
    MeshAsset single_mesh;
    MeshAsset double_mesh;
    expect(buildNaturalObjectMesh(section_single, &single_mesh, &error) &&
               buildNaturalObjectMesh(section_double, &double_mesh, &error),
           "sectioned rock single and double cut modes build");
    expect(single_mesh.mesh.indices.size() == double_mesh.mesh.indices.size(),
           "single and double cut modes keep the same quad-grid topology");
    expect(double_mesh.mesh.bounds().min.x > single_mesh.mesh.bounds().min.x + 0.02f,
           "double cut mode adds a second planar cut on the opposite side");
    NaturalObjectParams section_shallow = section_single;
    section_shallow.cut_ratio = 0.20f;
    NaturalObjectParams section_deep = section_single;
    section_deep.cut_ratio = 0.90f;
    MeshAsset shallow_mesh;
    MeshAsset deep_mesh;
    expect(buildNaturalObjectMesh(section_shallow, &shallow_mesh, &error) &&
               buildNaturalObjectMesh(section_deep, &deep_mesh, &error),
           "sectioned rock cut ratio variations build");
    expect(deep_mesh.mesh.bounds().max.x < shallow_mesh.mesh.bounds().max.x - 0.02f,
           "larger flat area ratio cuts deeper into the rock");
    NaturalObjectParams section_rough = section_single;
    section_rough.cut_flatness = 0.0f;
    NaturalObjectParams section_flat = section_single;
    section_flat.cut_flatness = 1.0f;
    MeshAsset rough_cut_mesh;
    MeshAsset flat_cut_mesh;
    expect(buildNaturalObjectMesh(section_rough, &rough_cut_mesh, &error) &&
               buildNaturalObjectMesh(section_flat, &flat_cut_mesh, &error),
           "sectioned rock flatness variations build");
    bool cut_surface_differs = false;
    for (size_t i = 0; i < rough_cut_mesh.mesh.vertices.size() && i < flat_cut_mesh.mesh.vertices.size(); ++i) {
        if (length(rough_cut_mesh.mesh.vertices[i].position - flat_cut_mesh.mesh.vertices[i].position) > 1e-4f) {
            cut_surface_differs = true;
            break;
        }
    }
    expect(cut_surface_differs, "section flatness parameter deforms the cut surface");

    NaturalObjectParams sparse = defaultNaturalObjectParams(NaturalObjectType::GrassTuft);
    sparse.density = 0.15f;
    NaturalObjectParams dense = sparse;
    dense.density = 1.0f;
    MeshAsset sparse_mesh;
    MeshAsset dense_mesh;
    expect(buildNaturalObjectMesh(sparse, &sparse_mesh, &error) && buildNaturalObjectMesh(dense, &dense_mesh, &error),
           "grass density variations build");
    expect(dense_mesh.mesh.indices.size() > sparse_mesh.mesh.indices.size(),
           "higher grass density increases triangle count");

    NaturalObjectParams small = defaultNaturalObjectParams(NaturalObjectType::RockSectioned);
    NaturalObjectParams large = small;
    large.size = 2.0f;
    MeshAsset small_mesh;
    MeshAsset large_mesh;
    expect(buildNaturalObjectMesh(small, &small_mesh, &error) && buildNaturalObjectMesh(large, &large_mesh, &error),
           "rock size variations build");
    const Aabb small_bounds = small_mesh.mesh.bounds();
    const Aabb large_bounds = large_mesh.mesh.bounds();
    const float small_width = small_bounds.max.x - small_bounds.min.x;
    const float large_width = large_bounds.max.x - large_bounds.min.x;
    expect(small_width > 0.0f && std::fabs(large_width / small_width - 2.0f) < 0.02f,
           "rock size parameter scales generated bounds");

    NaturalObjectParams tree_params = defaultNaturalObjectParams(NaturalObjectType::TreeBroadleaf);
    tree_params.material_a = "builtin:natural_grass";
    tree_params.material_b = "builtin:stone";
    MeshAsset tree;
    expect(buildNaturalObjectMesh(tree_params, &tree, &error), "tree mesh builds for round-trip");
    expect(tree.materials.size() == 2 && tree.materials[1].material_id == tree_params.material_a &&
               tree.materials[0].material_id == tree_params.material_b,
           "generated tree stores the selected material or material instance ids");
    const std::filesystem::path path = root / "natural_broadleaf.pdmesh";
    expect(saveStaticMeshAsset(path.u8string(), tree, &error), "natural object mesh saves as pdmesh");
    MeshAsset loaded;
    expect(loadStaticMeshAsset(path.u8string(), &loaded, &error), "natural object mesh loads from pdmesh");
    auto published = makeMeshAsset(std::move(loaded), &error);
    expect(published && published->mesh.vertices.size() == tree.mesh.vertices.size() &&
               published->mesh.indices.size() == tree.mesh.indices.size() && published->has_uv &&
               published->parts.size() == 2 && published->materials.size() == 2 &&
               published->materials[1].material_id == tree_params.material_a,
           "natural object mesh, UVs and material slots survive pdmesh round-trip");

    NaturalObjectParams card_params = defaultNaturalObjectParams(NaturalObjectType::TreeBroadleaf);
    card_params.leaf_style = NaturalLeafStyle::Cards;
    MeshAsset card_tree;
    expect(buildNaturalObjectMesh(card_params, &card_tree, &error), "card foliage broadleaf builds");
    expect(card_tree.parts.size() == 2 && card_tree.parts[1].index_count > 0 && card_tree.materials.size() == 2,
           "card foliage builds as a separate foliage part with its material");
    expect(card_tree.mesh.indices.size() != tree.mesh.indices.size(),
           "card foliage differs from the convex canopy mesh");
    const std::string card_text = serializeNaturalObjectSettings(card_params, "card_tree");
    expect(card_text.find("var leaf_style = \"cards\";") != std::string::npos,
           "working settings serialize the card foliage style");
    NaturalObjectParams parsed_card;
    std::string parsed_card_name;
    expect(parseNaturalObjectSettings(card_text, &parsed_card, &parsed_card_name, &error) &&
               parsed_card.leaf_style == NaturalLeafStyle::Cards,
           "working settings restore the card foliage style");
    NaturalObjectParams rejected_card;
    expect(!parseNaturalObjectSettings("package everything_editor;\nvar type = \"tree_broadleaf\";\nvar leaf_style = \"billboard\";\n",
                                       &rejected_card, nullptr, &error),
           "working settings reject unknown foliage styles");
    for (const NaturalObjectType type : {NaturalObjectType::TreeConifer, NaturalObjectType::TreeShrub}) {
        NaturalObjectParams card_variant = defaultNaturalObjectParams(type);
        card_variant.leaf_style = NaturalLeafStyle::Cards;
        MeshAsset generated;
        expect(buildNaturalObjectMesh(card_variant, &generated, &error) && generated.parts.size() == 2 &&
                   generated.parts[1].index_count > 0,
               "card foliage conifer and shrub variants build");
    }

    NaturalObjectParams settings = defaultNaturalObjectParams(NaturalObjectType::RockSectioned);
    settings.seed = 4242;
    settings.size = 1.35f;
    settings.detail = 17;
    settings.cut_count = 2;
    settings.cut_flatness = 0.72f;
    settings.cut_ratio = 0.63f;
    settings.material_a = "builtin:natural_grass";
    const std::string settings_name = "测试\"截面\"岩";
    const std::string settings_text = serializeNaturalObjectSettings(settings, settings_name);
    expect(settings_text.find("package everything_editor;") != std::string::npos &&
               settings_text.find("var type = \"rock_sectioned\";") != std::string::npos,
           "working settings serialize as an everything_editor pdscript");
    NaturalObjectParams parsed_settings;
    std::string parsed_name;
    expect(parseNaturalObjectSettings(settings_text, &parsed_settings, &parsed_name, &error),
           "working settings parse back from everything_editor pdscript");
    expect(parsed_name == settings_name && parsed_settings.type == settings.type &&
               parsed_settings.seed == settings.seed && std::fabs(parsed_settings.size - settings.size) < 1e-4f &&
               parsed_settings.detail == settings.detail && parsed_settings.cut_count == settings.cut_count &&
               std::fabs(parsed_settings.cut_flatness - settings.cut_flatness) < 1e-4f &&
               std::fabs(parsed_settings.cut_ratio - settings.cut_ratio) < 1e-4f &&
               parsed_settings.material_a == settings.material_a,
           "working settings round-trip parameters, materials and escaped name");
    NaturalObjectParams rejected;
    expect(!parseNaturalObjectSettings("package everything_editor;\nvar type = \"removed_type\";\n", &rejected,
                                       nullptr, &error),
           "working settings reject unknown object types");
}

}  // namespace test_asset_format

using namespace test_asset_format;

int main() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path root = fs::absolute("asset_format_check_" + std::to_string(stamp));
    std::error_code ec;
    fs::create_directories(root, ec);
    try {
        testMeshAssetRoundTrip(root);
        testGlbImportConversion(root);
        testAudioFormat(root);
        testSoundSource(root);
        testPlayerCamera();
        testCameraActor();
        testProjectPlayerBindings(root);
        testFbxImport(root);
        testFbxBinaryImport(root);
        testMaterialTextureCleanup(root);
        testNaturalObjectGeneration(root);
        testProjectModuleAbiGuard();
    } catch (const std::exception& error) {
        ++g_failures;
        std::printf("FAIL: unexpected exception: %s\n", error.what());
    }
    fs::remove_all(root, ec);
    if (g_failures > 0) {
        std::printf("asset_format_check: %d failure(s) / %d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("asset_format_check: %d checks passed\n", g_checks);
    return 0;
}
