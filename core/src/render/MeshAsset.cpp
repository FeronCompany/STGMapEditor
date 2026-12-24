#include "render/MeshAsset.h"

#include <algorithm>
#include <filesystem>
#include <utility>

#include "diagnostics/Log.h"
#include "render/GlbReader.h"
#include "scene/World.h"

namespace cec {
namespace core {
namespace detail_mesh_asset {

bool fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

bool resolvePath(const std::string& root, const std::string& path, std::string& id, std::string& absolute,
                 std::string* error) {
    namespace fs = std::filesystem;
    if (root.empty() || path.empty() || path.find_first_of("\r\n:\0", 0, 4) != std::string::npos)
        return fail(error, "Invalid project or mesh path");
    try {
        const auto relative = fs::u8path(path);
        if (relative.has_root_path() || std::find(relative.begin(), relative.end(), fs::path("..")) != relative.end())
            return fail(error, "Use a project-relative GLB path without parent traversal");
        const auto base = fs::canonical(fs::u8path(root));
        const auto file = fs::canonical(base / relative);
        const auto key = file.lexically_relative(base);
        if (key.empty() || *key.begin() == ".." || !fs::is_regular_file(file)) return fail(error, "Mesh outside project");
        auto ext = file.extension().u8string();
        for (char& c : ext) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (ext != ".glb") return fail(error, "Expected a GLB file");
        absolute = file.u8string();
        id = key.generic_u8string();
        return true;
    } catch (const std::exception& e) {
        return fail(error, e.what());
    }
}

std::shared_ptr<const MeshAsset> load(const std::string& path, std::string* error) {
    MeshAsset input;
    if (!readStaticGlb(path, &input, error)) return {};
    auto asset = makeMeshAsset(std::move(input), error);
    if (asset) {
        const auto& topology = asset->topology;
        LOG_FILE_INFO("Mesh {}: {} parts, {} vertices, {} triangles, {} repaired normals, {} degenerate UVs, {} open and {} ambiguous edges",
                      path, asset->parts.size(), asset->mesh.vertices.size(), asset->mesh.indices.size() / 3,
                      topology.repaired_normals, topology.degenerate_uv, topology.open_edges, topology.ambiguous_edges);
    }
    return asset;
}

}  // namespace detail_mesh_asset

std::shared_ptr<const MeshAsset> makeMeshAsset(MeshAsset input, std::string* error) {
    if (error) error->clear();
    auto& mesh = input.mesh;
    if (mesh.indices.empty() || mesh.indices.size() > 12000000 || mesh.vertices.size() > 4000000 ||
        input.materials.size() > 4096 || input.parts.size() > 65536) {
        detail_mesh_asset::fail(error, "Empty mesh or mesh resource budget exceeded");
        return {};
    }
    if (input.materials.empty()) input.materials.emplace_back();
    if (input.slot_ids.empty()) {
        for (size_t i = 0; i < input.materials.size(); ++i) input.slot_ids.push_back("slot:" + std::to_string(i));
    }
    if (input.slot_ids.size() != input.materials.size()) {
        detail_mesh_asset::fail(error, "Material slot identity count mismatch");
        return {};
    }
    if (input.parts.empty()) input.parts.push_back({0, static_cast<unsigned>(mesh.indices.size()), 0});
    size_t offset = 0;
    for (const auto& part : input.parts) {
        if (part.first_index != offset || !part.index_count || part.index_count % 3 ||
            part.index_count > mesh.indices.size() - offset || part.material_slot >= input.materials.size()) {
            detail_mesh_asset::fail(error, "Invalid submesh range or material slot");
            return {};
        }
        offset += part.index_count;
    }
    if (offset != mesh.indices.size()) {
        detail_mesh_asset::fail(error, "Submeshes do not cover the index buffer");
        return {};
    }
    if (!prepareMesh(mesh, &input.topology, error, input.has_uv)) return {};
    if (!input.has_uv) {
        for (Vertex& v : mesh.vertices) v.tangent = Vec4(0, 0, 0, 1);
    }
    const Vec3 first = mesh.vertices[mesh.indices.front()].position;
    input.bounds = {first, first};
    for (auto& part : input.parts) {
        const Vec3 p = mesh.vertices[mesh.indices[part.first_index]].position;
        part.bounds = {p, p};
        for (unsigned k = 0; k < part.index_count; ++k)
            part.bounds.grow(mesh.vertices[mesh.indices[part.first_index + k]].position);
        input.bounds.grow(part.bounds.min);
        input.bounds.grow(part.bounds.max);
    }
    input.version = nextRenderId();
    input.content_id = 1469598103934665603ull;
    auto add = [&](const void* src, size_t bytes) {
        const auto* p = static_cast<const unsigned char*>(src);
        for (size_t i = 0; i < bytes; ++i) input.content_id = (input.content_id ^ p[i]) * 1099511628211ull;
    };
    add(mesh.vertices.data(), mesh.vertices.size() * sizeof(Vertex));
    add(mesh.indices.data(), mesh.indices.size() * sizeof(unsigned));
    add(input.parts.data(), input.parts.size() * sizeof(SubMesh));
    for (const auto& image : input.images) {
        const size_t bytes = image.size();
        add(&bytes, sizeof(bytes));
        add(image.data(), bytes);
    }
    return std::make_shared<const MeshAsset>(std::move(input));
}

const Mesh& World::resolveMesh(const StaticMeshComponent& component) const {
    if (component.meshAsset()) return component.meshAsset()->mesh;
    return primitive(component.meshAssetId().empty() ? component.mesh() : PrimitiveKind::Cube);
}

const MeshTopology* World::resolveTopology(const StaticMeshComponent& component) const {
    if (component.meshAsset()) return &component.meshAsset()->topology;
    if (!component.meshAssetId().empty()) return nullptr;
    return &primitive_topology_[static_cast<int>(component.mesh())];
}

bool World::setMeshAsset(StaticMeshComponent& component, const std::string& relative_path, std::string* error) {
    std::string id, path;
    if (error) error->clear();
    if (!detail_mesh_asset::resolvePath(asset_root, relative_path, id, path, error)) return false;
    auto resource = mesh_cache_[path].lock();
    if (!resource) resource = detail_mesh_asset::load(path, error);
    if (!resource) return false;
    mesh_cache_[path] = resource;
    component.setMeshResource(std::move(resource), id);
    return true;
}

bool World::reloadMeshAsset(const std::string& relative_path, std::string* error) {
    std::string id, path;
    if (!detail_mesh_asset::resolvePath(asset_root, relative_path, id, path, error)) return false;
    auto resource = detail_mesh_asset::load(path, error);
    if (!resource) return false;
    mesh_cache_[path] = resource;
    for (const auto& actor : actors_) if (actor) {
        for (const auto& ptr : actor->components()) {
            auto* item = dynamic_cast<StaticMeshComponent*>(ptr.get());
            if (item && item->meshAssetId() == id) item->setMeshResource(resource, id);
        }
    }
    return true;
}

}  // namespace core
}  // namespace cec
