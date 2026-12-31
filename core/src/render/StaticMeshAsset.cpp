#include "render/StaticMeshAsset.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "MeshAssetPayload.h"

namespace cec {
namespace core {

namespace detail_mesh_file {

constexpr size_t kHeaderSize = 36;
constexpr unsigned int kMaxVertices = 4000000;
constexpr unsigned int kMaxIndices = 12000000;
constexpr unsigned int kMaxParts = 65536;
constexpr unsigned int kMaxMaterials = 4096;
constexpr unsigned int kMaxImages = 4096;
constexpr size_t kMaxStringBytes = 4096;
constexpr unsigned int kFlagHasUv = 1u << 0;
constexpr size_t kVertexFloats = 15;

void setError(std::string* error, const std::string& message) {
    if (error) *error = message;
}

std::string lowerAscii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool writeBytes(FILE* file, const void* data, size_t bytes) {
    if (bytes == 0) return true;
    return std::fwrite(data, 1, bytes, file) == bytes;
}

bool readBytes(FILE* file, void* data, size_t bytes) {
    if (bytes == 0) return true;
    return std::fread(data, 1, bytes, file) == bytes;
}

bool writeU32(FILE* file, std::uint32_t value) {
    unsigned char bytes[4] = {static_cast<unsigned char>(value & 0xFFu),
                              static_cast<unsigned char>((value >> 8) & 0xFFu),
                              static_cast<unsigned char>((value >> 16) & 0xFFu),
                              static_cast<unsigned char>((value >> 24) & 0xFFu)};
    return writeBytes(file, bytes, sizeof(bytes));
}

bool readU32(FILE* file, std::uint32_t* value) {
    unsigned char bytes[4] = {};
    if (!readBytes(file, bytes, sizeof(bytes))) return false;
    *value = static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8) |
             (static_cast<std::uint32_t>(bytes[2]) << 16) | (static_cast<std::uint32_t>(bytes[3]) << 24);
    return true;
}

bool writeFloat(FILE* file, float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return writeU32(file, bits);
}

bool readFloat(FILE* file, float* value) {
    std::uint32_t bits = 0;
    if (!readU32(file, &bits)) return false;
    std::memcpy(value, &bits, sizeof(bits));
    return true;
}

bool writeString(FILE* file, const std::string& text) {
    if (text.size() > kMaxStringBytes) return false;
    return writeU32(file, static_cast<std::uint32_t>(text.size())) &&
           writeBytes(file, text.data(), text.size());
}

bool readString(FILE* file, std::string* out) {
    if (!out) return false;
    std::uint32_t size = 0;
    if (!readU32(file, &size) || size > kMaxStringBytes) return false;
    out->assign(size, '\0');
    return readBytes(file, out->empty() ? nullptr : &(*out)[0], size);
}

bool validCounts(const StaticMeshAssetHeader& header) {
    return header.vertex_count <= kMaxVertices && header.index_count <= kMaxIndices &&
           header.part_count <= kMaxParts && header.material_count <= kMaxMaterials &&
           header.slot_count <= kMaxMaterials && header.image_count <= kMaxImages;
}

bool writeVertex(FILE* file, const Vertex& vertex) {
    const float values[kVertexFloats] = {vertex.position.x, vertex.position.y, vertex.position.z,
                                         vertex.normal.x,   vertex.normal.y,   vertex.normal.z,
                                         vertex.color.x,    vertex.color.y,    vertex.color.z,
                                         vertex.uv.x,       vertex.uv.y,
                                         vertex.tangent.x,  vertex.tangent.y,  vertex.tangent.z, vertex.tangent.w};
    unsigned char bytes[kVertexFloats * 4] = {};
    for (size_t i = 0; i < kVertexFloats; ++i) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &values[i], sizeof(bits));
        bytes[i * 4 + 0] = static_cast<unsigned char>(bits & 0xFFu);
        bytes[i * 4 + 1] = static_cast<unsigned char>((bits >> 8) & 0xFFu);
        bytes[i * 4 + 2] = static_cast<unsigned char>((bits >> 16) & 0xFFu);
        bytes[i * 4 + 3] = static_cast<unsigned char>((bits >> 24) & 0xFFu);
    }
    return writeBytes(file, bytes, sizeof(bytes));
}

bool readVertex(FILE* file, Vertex* vertex) {
    if (!vertex) return false;
    unsigned char bytes[kVertexFloats * 4] = {};
    if (!readBytes(file, bytes, sizeof(bytes))) return false;
    float values[kVertexFloats] = {};
    for (size_t i = 0; i < kVertexFloats; ++i) {
        const std::uint32_t bits = static_cast<std::uint32_t>(bytes[i * 4 + 0]) |
                                   (static_cast<std::uint32_t>(bytes[i * 4 + 1]) << 8) |
                                   (static_cast<std::uint32_t>(bytes[i * 4 + 2]) << 16) |
                                   (static_cast<std::uint32_t>(bytes[i * 4 + 3]) << 24);
        std::memcpy(&values[i], &bits, sizeof(bits));
    }
    vertex->position = Vec3(values[0], values[1], values[2]);
    vertex->normal = Vec3(values[3], values[4], values[5]);
    vertex->color = Vec3(values[6], values[7], values[8]);
    vertex->uv = Vec2(values[9], values[10]);
    vertex->tangent = Vec4(values[11], values[12], values[13], values[14]);
    return true;
}

bool writeMaterial(FILE* file, const MaterialSlot& slot) {
    if (!writeString(file, slot.material_id)) return false;
    if (!writeU32(file, static_cast<std::uint32_t>(slot.params.size()))) return false;
    for (const MaterialParamOverride& param : slot.params) {
        if (!writeString(file, param.name)) return false;
        if (!writeFloat(file, param.value.x) || !writeFloat(file, param.value.y) ||
            !writeFloat(file, param.value.z) || !writeFloat(file, param.value.w)) {
            return false;
        }
    }
    if (!writeU32(file, static_cast<std::uint32_t>(slot.textures.size()))) return false;
    for (const MaterialTextureOverride& texture : slot.textures) {
        if (!writeString(file, texture.name) || !writeString(file, texture.path)) return false;
    }
    return true;
}

bool readMaterial(FILE* file, MaterialSlot* slot) {
    if (!slot) return false;
    MaterialSlot result;
    std::uint32_t param_count = 0;
    if (!readString(file, &result.material_id) || !readU32(file, &param_count) || param_count > kMaxMaterials) return false;
    result.params.reserve(param_count);
    for (std::uint32_t i = 0; i < param_count; ++i) {
        MaterialParamOverride param;
        if (!readString(file, &param.name) || !readFloat(file, &param.value.x) || !readFloat(file, &param.value.y) ||
            !readFloat(file, &param.value.z) || !readFloat(file, &param.value.w)) {
            return false;
        }
        result.params.push_back(std::move(param));
    }
    std::uint32_t texture_count = 0;
    if (!readU32(file, &texture_count) || texture_count > kMaxMaterials) return false;
    result.textures.reserve(texture_count);
    for (std::uint32_t i = 0; i < texture_count; ++i) {
        MaterialTextureOverride texture;
        if (!readString(file, &texture.name) || !readString(file, &texture.path)) return false;
        result.textures.push_back(std::move(texture));
    }
    *slot = std::move(result);
    return true;
}

bool readHeaderFromFile(FILE* file, const std::string& path, StaticMeshAssetHeader* out, std::string* error) {
    unsigned char magic[4] = {};
    std::uint32_t version = 0, flags = 0, counts[6] = {};
    if (!readBytes(file, magic, sizeof(magic)) || std::memcmp(magic, kMagic, sizeof(kMagic)) != 0) {
        setError(error, "invalid mesh asset magic: " + path);
        return false;
    }
    if (!readU32(file, &version) || version < 1u || version > kVersion) {
        setError(error, "unsupported mesh asset version: " + path);
        return false;
    }
    if (!readU32(file, &flags) || !readU32(file, &counts[0]) || !readU32(file, &counts[1]) ||
        !readU32(file, &counts[2]) || !readU32(file, &counts[3]) || !readU32(file, &counts[4]) ||
        !readU32(file, &counts[5])) {
        setError(error, "truncated mesh asset header: " + path);
        return false;
    }
    if ((flags & ~kFlagHasUv) != 0) {
        setError(error, "unsupported mesh asset flags: " + path);
        return false;
    }
    StaticMeshAssetHeader header;
    header.file_version = version;
    header.has_uv = (flags & kFlagHasUv) != 0;
    header.vertex_count = counts[0];
    header.index_count = counts[1];
    header.part_count = counts[2];
    header.material_count = counts[3];
    header.slot_count = counts[4];
    header.image_count = counts[5];
    if (!validCounts(header) || header.index_count % 3 != 0) {
        setError(error, "invalid mesh asset size: " + path);
        return false;
    }
    if (out) *out = header;
    return true;
}

}  // namespace detail_mesh_file
using namespace detail_mesh_file;

const char* meshAssetExtension() { return ".pdmesh"; }

bool isMeshAssetReference(const std::string& reference) {
    const std::string ext = lowerAscii(std::filesystem::u8path(reference).extension().u8string());
    return ext == meshAssetExtension();
}

bool replaceMeshAssetReference(const std::string& reference, const std::string& old_path,
                               const std::string& new_path, std::string* out_reference) {
    if (reference.empty() || old_path.empty() || old_path == new_path) return false;
    std::string normalized = reference;
    for (char& c : normalized) {
        if (c == '\\') c = '/';
    }
    std::string old_normalized = old_path;
    for (char& c : old_normalized) {
        if (c == '\\') c = '/';
    }
    if (normalized.size() < old_normalized.size() || normalized.compare(0, old_normalized.size(), old_normalized) != 0) {
        return false;
    }
    std::string replaced = new_path;
    for (char& c : replaced) {
        if (c == '\\') c = '/';
    }
    replaced += normalized.substr(old_normalized.size());
    if (out_reference) *out_reference = replaced;
    return true;
}

namespace detail_mesh_file {

bool writeMeshAssetPayload(FILE* file, const MeshAsset& data, std::string* error, unsigned int format_version) {
    if (!file) {
        setError(error, "invalid mesh asset stream");
        return false;
    }
    bool ok = true;
    for (size_t i = 0; ok && i < data.mesh.vertices.size(); ++i) ok = writeVertex(file, data.mesh.vertices[i]);
    for (size_t i = 0; ok && i < data.mesh.indices.size(); ++i) ok = writeU32(file, data.mesh.indices[i]);
    for (size_t i = 0; ok && i < data.parts.size(); ++i) {
        const SubMesh& part = data.parts[i];
        ok = writeU32(file, part.first_index) && writeU32(file, part.index_count) && writeU32(file, part.material_slot);
    }
    ok = ok && writeU32(file, static_cast<std::uint32_t>(data.slot_ids.size()));
    for (size_t i = 0; ok && i < data.slot_ids.size(); ++i) ok = writeString(file, data.slot_ids[i]);
    for (size_t i = 0; ok && i < data.materials.size(); ++i) ok = writeMaterial(file, data.materials[i]);
    for (size_t i = 0; ok && i < data.images.size(); ++i) {
        ok = writeU32(file, static_cast<std::uint32_t>(data.images[i].size())) &&
             writeBytes(file, data.images[i].empty() ? nullptr : data.images[i].data(), data.images[i].size());
    }
    if (ok && format_version >= 2) {
        ok = writeU32(file, static_cast<std::uint32_t>(data.default_collision));
    }
    if (ok && format_version >= 5) {
        ok = writeU32(file, static_cast<std::uint32_t>(data.lods.size()));
        for (size_t i = 0; ok && i < data.lods.size(); ++i) {
            const MeshLod& lod = data.lods[i];
            if (format_version >= 7) {
                ok = writeFloat(file, lod.screen_size) && writeFloat(file, lod.triangle_ratio);
            } else {
                ok = writeFloat(file, lod.screen_size);
            }
            ok = ok && writeU32(file, static_cast<std::uint32_t>(lod.mesh.vertices.size())) &&
                 writeU32(file, static_cast<std::uint32_t>(lod.mesh.indices.size())) &&
                 writeU32(file, static_cast<std::uint32_t>(lod.parts.size()));
            for (size_t v = 0; ok && v < lod.mesh.vertices.size(); ++v) ok = writeVertex(file, lod.mesh.vertices[v]);
            for (size_t k = 0; ok && k < lod.mesh.indices.size(); ++k) ok = writeU32(file, lod.mesh.indices[k]);
            for (size_t p = 0; ok && p < lod.parts.size(); ++p) {
                ok = writeU32(file, lod.parts[p].first_index) && writeU32(file, lod.parts[p].index_count) &&
                     writeU32(file, lod.parts[p].material_slot);
            }
        }
    }
    if (ok && format_version >= 6) {
        ok = writeU32(file, data.auto_lod_enabled ? 1u : 0u);
    }
    if (!ok) {
        setError(error, "failed to write mesh asset payload");
        return false;
    }
    return true;
}

bool readMeshAssetPayload(FILE* file, const StaticMeshAssetHeader& header, MeshAsset* out, std::string* error) {
    if (!file || !out) {
        setError(error, "invalid mesh asset stream");
        return false;
    }
    MeshAsset result;
    result.has_uv = header.has_uv;
    result.mesh.vertices.resize(header.vertex_count);
    result.mesh.indices.resize(header.index_count);
    result.parts.resize(header.part_count);
    result.slot_ids.resize(header.slot_count);
    result.materials.resize(header.material_count);
    bool ok = true;
    for (size_t i = 0; ok && i < result.mesh.vertices.size(); ++i) ok = readVertex(file, &result.mesh.vertices[i]);
    for (size_t i = 0; ok && i < result.mesh.indices.size(); ++i) {
        std::uint32_t index = 0;
        ok = readU32(file, &index);
        result.mesh.indices[i] = index;
    }
    for (size_t i = 0; ok && i < result.parts.size(); ++i) {
        std::uint32_t first = 0, count = 0, slot = 0;
        ok = readU32(file, &first) && readU32(file, &count) && readU32(file, &slot);
        result.parts[i].first_index = first;
        result.parts[i].index_count = count;
        result.parts[i].material_slot = slot;
    }
    std::uint32_t stored_slots = 0;
    ok = ok && readU32(file, &stored_slots) && stored_slots == header.slot_count;
    for (size_t i = 0; ok && i < result.slot_ids.size(); ++i) ok = readString(file, &result.slot_ids[i]);
    for (size_t i = 0; ok && i < result.materials.size(); ++i) ok = readMaterial(file, &result.materials[i]);
    size_t image_bytes = 0;
    for (size_t i = 0; ok && i < header.image_count; ++i) {
        std::uint32_t size = 0;
        ok = readU32(file, &size);
        if (!ok) break;
        image_bytes += size;
        if (image_bytes > kMaxImageBytes) {
            ok = false;
            break;
        }
        std::vector<unsigned char> image(size);
        ok = readBytes(file, image.empty() ? nullptr : image.data(), size);
        if (ok) result.images.push_back(std::move(image));
    }
    if (ok && header.file_version >= 2) {
        std::uint32_t collision = 0;
        ok = readU32(file, &collision);
        if (ok && header.file_version == 2) {
            // 旧 v2 的 0/1/2 分别表示 Box/ConvexHull/None；0 也是旧版未配置时的默认值，
            // 无法与显式盒体区分，统一迁移为合并后的 None。
            if (collision == 0u) result.default_collision = MeshDefaultCollision::None;
            else if (collision == 1u) result.default_collision = MeshDefaultCollision::ComplexPolyhedron;
            else if (collision == 2u) result.default_collision = MeshDefaultCollision::None;
            else ok = false;
        } else if (ok && header.file_version == 3) {
            // v3 中 0/1/2/3 分别表示 Unset/Box/ConvexHull/None；Unset 与 None 合并为 None。
            if (collision == 0u || collision == 3u) result.default_collision = MeshDefaultCollision::None;
            else if (collision == 1u) result.default_collision = MeshDefaultCollision::Box;
            else if (collision == 2u) result.default_collision = MeshDefaultCollision::ComplexPolyhedron;
            else ok = false;
        } else if (ok) {
            ok = collision < static_cast<std::uint32_t>(MeshDefaultCollision::Count);
            if (ok) result.default_collision = static_cast<MeshDefaultCollision>(collision);
        }
    }
    if (ok && header.file_version >= 5) {
        std::uint32_t lod_count = 0;
        ok = readU32(file, &lod_count) && lod_count <= 5;
        if (ok) result.lods.resize(lod_count);
        for (size_t i = 0; ok && i < result.lods.size(); ++i) {
            MeshLod& lod = result.lods[i];
            std::uint32_t vertex_count = 0, index_count = 0, part_count = 0;
            ok = readFloat(file, &lod.screen_size);
            if (ok && header.file_version >= 7) ok = readFloat(file, &lod.triangle_ratio);
            ok = ok && readU32(file, &vertex_count) && readU32(file, &index_count) && readU32(file, &part_count);
            if (!ok || vertex_count > kMaxVertices || index_count > kMaxIndices || part_count > kMaxParts ||
                index_count % 3 != 0) {
                ok = false;
                break;
            }
            lod.mesh.vertices.resize(vertex_count);
            lod.mesh.indices.resize(index_count);
            lod.parts.resize(part_count);
            for (size_t v = 0; ok && v < lod.mesh.vertices.size(); ++v) ok = readVertex(file, &lod.mesh.vertices[v]);
            for (size_t k = 0; ok && k < lod.mesh.indices.size(); ++k) {
                std::uint32_t index = 0;
                ok = readU32(file, &index);
                lod.mesh.indices[k] = index;
            }
            for (size_t p = 0; ok && p < lod.parts.size(); ++p) {
                ok = readU32(file, &lod.parts[p].first_index) && readU32(file, &lod.parts[p].index_count) &&
                     readU32(file, &lod.parts[p].material_slot);
            }
        }
        if (ok && !result.lods.empty()) {
            for (MeshLod& lod : result.lods) {
                if (!(lod.triangle_ratio > 0.0f)) {
                    lod.triangle_ratio = !result.mesh.indices.empty()
                                             ? static_cast<float>(lod.mesh.indices.size()) /
                                                   static_cast<float>(result.mesh.indices.size())
                                             : 0.0f;
                }
            }
        }
        if (ok && header.file_version == 5 && !result.lods.empty()) result.auto_lod_enabled = true;
    }
    if (ok && header.file_version >= 6) {
        std::uint32_t auto_lod = 0;
        ok = readU32(file, &auto_lod) && auto_lod <= 1u;
        if (ok) result.auto_lod_enabled = auto_lod != 0u;
    }
    if (!ok) {
        setError(error, "truncated or corrupt mesh asset payload");
        return false;
    }
    *out = std::move(result);
    return true;
}

}  // namespace detail_mesh_file
using namespace detail_mesh_file;

bool saveStaticMeshAsset(const std::string& path, const MeshAsset& data, std::string* error) {
    if (error) error->clear();
    if (path.empty()) {
        setError(error, "mesh asset path is empty");
        return false;
    }
    StaticMeshAssetHeader header;
    header.has_uv = data.has_uv;
    header.vertex_count = static_cast<unsigned int>(data.mesh.vertices.size());
    header.index_count = static_cast<unsigned int>(data.mesh.indices.size());
    header.part_count = static_cast<unsigned int>(data.parts.size());
    header.material_count = static_cast<unsigned int>(data.materials.size());
    header.slot_count = static_cast<unsigned int>(data.slot_ids.size());
    header.image_count = static_cast<unsigned int>(data.images.size());
    if (!validCounts(header) || header.index_count % 3 != 0 ||
        (header.slot_count != 0 && header.slot_count != header.material_count)) {
        setError(error, "Invalid mesh asset data or resource budget exceeded");
        return false;
    }
    size_t image_bytes = 0;
    for (const std::vector<unsigned char>& image : data.images) {
        if (image.size() > kMaxImageBytes) {
            setError(error, "Invalid mesh embedded image data");
            return false;
        }
        image_bytes += image.size();
        if (image_bytes > kMaxImageBytes) {
            setError(error, "Mesh embedded image budget exceeded");
            return false;
        }
    }
    FILE* file = nullptr;
    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide_path.c_str(), L"wb") != 0 || !file) {
        setError(error, "cannot create mesh asset: " + path);
        return false;
    }
    const unsigned int format_version = (data.auto_lod_enabled || !data.lods.empty()) ? kVersion : 4u;
    bool ok = writeBytes(file, kMagic, sizeof(kMagic)) && writeU32(file, format_version) &&
              writeU32(file, header.has_uv ? kFlagHasUv : 0u) && writeU32(file, header.vertex_count) &&
              writeU32(file, header.index_count) && writeU32(file, header.part_count) &&
              writeU32(file, header.material_count) && writeU32(file, header.slot_count) &&
              writeU32(file, header.image_count) &&
              writeMeshAssetPayload(file, data, error, format_version);
    if (file) std::fclose(file);
    if (!ok) {
        if (error && error->empty()) setError(error, "failed to write mesh asset: " + path);
        return false;
    }
    return true;
}

bool loadStaticMeshAsset(const std::string& path, MeshAsset* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid mesh asset output");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide_path.c_str(), L"rb") != 0 || !file) {
        setError(error, "cannot open mesh asset: " + path);
        return false;
    }
    StaticMeshAssetHeader header;
    if (!readHeaderFromFile(file, path, &header, error)) {
        std::fclose(file);
        return false;
    }
    MeshAsset result;
    const bool ok = readMeshAssetPayload(file, header, &result, error) && std::fgetc(file) == EOF;
    std::fclose(file);
    if (!ok) {
        setError(error, "truncated or corrupt mesh asset: " + path);
        return false;
    }
    *out = std::move(result);
    return true;
}

bool readStaticMeshAssetHeader(const std::string& path, StaticMeshAssetHeader* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid mesh asset header output");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide_path.c_str(), L"rb") != 0 || !file) {
        setError(error, "cannot open mesh asset: " + path);
        return false;
    }
    const bool ok = readHeaderFromFile(file, path, out, error);
    std::fclose(file);
    return ok;
}

}  // namespace core
}  // namespace cec
