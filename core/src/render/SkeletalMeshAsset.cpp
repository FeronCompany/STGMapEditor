#include "render/SkeletalMeshAsset.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "MeshAssetPayload.h"
#include "render/Rasterizer.h"
#include "render/StaticMeshAsset.h"

namespace cec {
namespace core {

namespace detail_skeletal_file {

constexpr unsigned char kMagic[4] = {'P', 'D', 'S', 'K'};
constexpr unsigned int kVersion = 1;
constexpr size_t kHeaderSize = 44;
constexpr unsigned int kMaxVertices = 4000000;
constexpr unsigned int kMaxIndices = 12000000;
constexpr unsigned int kMaxParts = 65536;
constexpr unsigned int kMaxMaterials = 4096;
constexpr unsigned int kMaxImages = 4096;
constexpr unsigned int kMaxJoints = 4096;
constexpr size_t kMaxStringBytes = 4096;
constexpr size_t kMaxImageBytes = 128ull * 1024ull * 1024ull;
constexpr unsigned int kFlagHasUv = 1u << 0;

using namespace detail_mesh_file;

bool readHeaderFromFile(FILE* file, const std::string& path, SkeletalMeshAssetHeader* out, std::string* error) {
    unsigned char magic[4] = {};
    std::uint32_t version = 0, flags = 0, counts[8] = {};
    if (!readBytes(file, magic, sizeof(magic)) || std::memcmp(magic, kMagic, sizeof(kMagic)) != 0) {
        setError(error, "invalid skeletal mesh asset magic: " + path);
        return false;
    }
    if (!readU32(file, &version) || version != kVersion) {
        setError(error, "unsupported skeletal mesh asset version: " + path);
        return false;
    }
    if (!readU32(file, &flags) || (flags & ~kFlagHasUv) != 0) {
        setError(error, "unsupported skeletal mesh asset flags: " + path);
        return false;
    }
    for (std::uint32_t& count : counts) {
        if (!readU32(file, &count)) {
            setError(error, "truncated skeletal mesh asset header: " + path);
            return false;
        }
    }
    SkeletalMeshAssetHeader header;
    header.has_uv = (flags & kFlagHasUv) != 0;
    header.vertex_count = counts[0];
    header.index_count = counts[1];
    header.joint_count = counts[6];
    header.weight_count = counts[7];
    if (header.vertex_count > kMaxVertices || header.index_count > kMaxIndices || counts[2] > kMaxParts ||
        counts[3] > kMaxMaterials || counts[4] > kMaxMaterials || counts[5] > kMaxImages ||
        header.joint_count == 0 || header.joint_count > kMaxJoints || header.weight_count != header.vertex_count ||
        header.index_count % 3 != 0) {
        setError(error, "invalid skeletal mesh asset size: " + path);
        return false;
    }
    if (out) *out = header;
    return true;
}

bool finiteVec3(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool finiteQuat(const Quat& q) {
    return std::isfinite(q.w) && std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z);
}

bool finiteMatrix(const Mat4& m) {
    for (const auto& row : m.m) {
        for (float value : row) {
            if (!std::isfinite(value)) return false;
        }
    }
    return true;
}

bool writeHeader(FILE* file, const SkeletalMeshAsset& data, const std::string& path, std::string* error) {
    const MeshAsset& geometry = *data.geometry;
    if (geometry.mesh.vertices.size() > kMaxVertices || geometry.mesh.indices.size() > kMaxIndices ||
        geometry.parts.size() > kMaxParts || geometry.materials.size() > kMaxMaterials ||
        geometry.images.size() > kMaxImages || data.joints.empty() || data.joints.size() > kMaxJoints ||
        data.skin_weights.size() != geometry.mesh.vertices.size() ||
        (geometry.slot_ids.size() != 0 && geometry.slot_ids.size() != geometry.materials.size())) {
        setError(error, "invalid skeletal mesh asset data: " + path);
        return false;
    }
    const std::uint32_t counts[8] = {
        static_cast<std::uint32_t>(geometry.mesh.vertices.size()),
        static_cast<std::uint32_t>(geometry.mesh.indices.size()),
        static_cast<std::uint32_t>(geometry.parts.size()),
        static_cast<std::uint32_t>(geometry.materials.size()),
        static_cast<std::uint32_t>(geometry.slot_ids.size()),
        static_cast<std::uint32_t>(geometry.images.size()),
        static_cast<std::uint32_t>(data.joints.size()),
        static_cast<std::uint32_t>(data.skin_weights.size()),
    };
    bool ok = writeBytes(file, kMagic, sizeof(kMagic)) && writeU32(file, kVersion) &&
              writeU32(file, geometry.has_uv ? kFlagHasUv : 0u);
    for (std::uint32_t count : counts) ok = ok && writeU32(file, count);
    if (!ok) setError(error, "failed to write skeletal mesh asset header: " + path);
    return ok;
}

}  // namespace detail_skeletal_file
using namespace detail_skeletal_file;

const char* skeletalMeshAssetExtension() { return ".pdskel"; }

std::shared_ptr<const SkeletalMeshAsset> makeSkeletalMeshAsset(SkeletalMeshData input, std::string* error) {
    if (error) error->clear();
    auto geometry = makeMeshAsset(std::move(input.geometry), error);
    if (!geometry) return {};
    if (input.joints.empty() || input.joints.size() > kMaxJoints) {
        setError(error, "Skeletal mesh has no joints or joint budget exceeded");
        return {};
    }
    for (size_t i = 0; i < input.joints.size(); ++i) {
        SkeletonJoint& joint = input.joints[i];
        if (joint.name.size() > kMaxStringBytes || joint.parent < -1 ||
            (joint.parent >= 0 && static_cast<size_t>(joint.parent) >= i) || !finiteVec3(joint.rest_translation) ||
            !finiteQuat(joint.rest_rotation) || !finiteVec3(joint.rest_scale) ||
            !finiteMatrix(joint.inverse_bind) ||
            (!joint.name.empty() && joint.name.find_first_of("\r\n\0", 0, 3) != std::string::npos)) {
            setError(error, "Invalid skeleton joint hierarchy or transform");
            return {};
        }
    }
    if (input.skin_weights.empty()) input.skin_weights.resize(geometry->mesh.vertices.size());
    if (input.skin_weights.size() != geometry->mesh.vertices.size()) {
        setError(error, "Skeletal skin weight count does not match vertex count");
        return {};
    }
    for (SkinWeight& weight : input.skin_weights) {
        float sum = 0.0f;
        for (int i = 0; i < 4; ++i) {
            if (!std::isfinite(weight.weights[i]) || weight.weights[i] < 0.0f ||
                weight.joints[i] >= input.joints.size()) {
                weight.weights[i] = 0.0f;
                weight.joints[i] = 0;
                continue;
            }
            sum += weight.weights[i];
        }
        if (sum > 1e-8f) {
            for (float& value : weight.weights) value /= sum;
        } else {
            weight.weights[0] = weight.weights[1] = weight.weights[2] = weight.weights[3] = 0.0f;
        }
    }
    SkeletalMeshAsset asset;
    asset.geometry = geometry;
    asset.joints = std::move(input.joints);
    asset.skin_weights = std::move(input.skin_weights);
    asset.bounds = geometry->bounds;
    asset.version = nextRenderId();
    asset.content_id = geometry->content_id;
    auto add = [&](const void* src, size_t bytes) {
        const auto* bytes_ptr = static_cast<const unsigned char*>(src);
        for (size_t i = 0; i < bytes; ++i) asset.content_id = (asset.content_id ^ bytes_ptr[i]) * 1099511628211ull;
    };
    for (const SkeletonJoint& joint : asset.joints) {
        add(joint.name.data(), joint.name.size());
        add(&joint.parent, sizeof(joint.parent));
        const float rest[10] = {joint.rest_translation.x, joint.rest_translation.y, joint.rest_translation.z,
                                joint.rest_rotation.w,    joint.rest_rotation.x,    joint.rest_rotation.y,
                                joint.rest_rotation.z,    joint.rest_scale.x,       joint.rest_scale.y,
                                joint.rest_scale.z};
        add(rest, sizeof(rest));
        add(joint.inverse_bind.m, sizeof(joint.inverse_bind.m));
    }
    add(asset.skin_weights.data(), asset.skin_weights.size() * sizeof(SkinWeight));
    return std::make_shared<const SkeletalMeshAsset>(std::move(asset));
}

bool saveSkeletalMeshAsset(const std::string& path, const SkeletalMeshAsset& data, std::string* error) {
    if (error) error->clear();
    if (path.empty() || !data.geometry) {
        setError(error, "Invalid skeletal mesh asset or path");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide.c_str(), L"wb") != 0 || !file) {
        setError(error, "cannot create skeletal mesh asset: " + path);
        return false;
    }
    bool ok = writeHeader(file, data, path, error);
    if (ok) {
        const MeshAsset& geometry = *data.geometry;
        ok = writeMeshAssetPayload(file, geometry, error, 1);
    }
    for (size_t i = 0; ok && i < data.joints.size(); ++i) {
        const SkeletonJoint& joint = data.joints[i];
        ok = writeString(file, joint.name) && writeU32(file, static_cast<std::uint32_t>(joint.parent)) &&
             writeFloat(file, joint.rest_translation.x) && writeFloat(file, joint.rest_translation.y) &&
             writeFloat(file, joint.rest_translation.z) && writeFloat(file, joint.rest_rotation.w) &&
             writeFloat(file, joint.rest_rotation.x) && writeFloat(file, joint.rest_rotation.y) &&
             writeFloat(file, joint.rest_rotation.z) && writeFloat(file, joint.rest_scale.x) &&
             writeFloat(file, joint.rest_scale.y) && writeFloat(file, joint.rest_scale.z);
        for (const auto& row : joint.inverse_bind.m) {
            for (float value : row) ok = ok && writeFloat(file, value);
        }
    }
    for (size_t i = 0; ok && i < data.skin_weights.size(); ++i) {
        const SkinWeight& weight = data.skin_weights[i];
        for (int k = 0; k < 4; ++k) ok = writeU32(file, weight.joints[k]);
        for (int k = 0; k < 4; ++k) ok = writeFloat(file, weight.weights[k]);
    }
    if (file) std::fclose(file);
    if (!ok) {
        if (error && error->empty()) setError(error, "failed to write skeletal mesh asset: " + path);
        return false;
    }
    return true;
}

bool loadSkeletalMeshAsset(const std::string& path, SkeletalMeshData* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid skeletal mesh asset output");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide.c_str(), L"rb") != 0 || !file) {
        setError(error, "cannot open skeletal mesh asset: " + path);
        return false;
    }
    SkeletalMeshAssetHeader header;
    if (!readHeaderFromFile(file, path, &header, error)) {
        std::fclose(file);
        return false;
    }
    StaticMeshAssetHeader geometry_header;
    geometry_header.file_version = 1;
    geometry_header.has_uv = header.has_uv;
    geometry_header.vertex_count = header.vertex_count;
    geometry_header.index_count = header.index_count;
    geometry_header.part_count = 0;
    geometry_header.material_count = 0;
    geometry_header.slot_count = 0;
    geometry_header.image_count = 0;
    // 几何体负载自行按头部计数读取；这里重新读取文件头的完整计数以校验子网格与材质数量。
    std::fseek(file, 12, SEEK_SET);
    std::uint32_t counts[8] = {};
    bool ok = true;
    for (std::uint32_t& count : counts) ok = ok && readU32(file, &count);
    geometry_header.part_count = counts[2];
    geometry_header.material_count = counts[3];
    geometry_header.slot_count = counts[4];
    geometry_header.image_count = counts[5];
    std::fseek(file, static_cast<long>(kHeaderSize), SEEK_SET);
    SkeletalMeshData result;
    ok = ok && readMeshAssetPayload(file, geometry_header, &result.geometry, error);
    result.joints.resize(header.joint_count);
    for (size_t i = 0; ok && i < result.joints.size(); ++i) {
        SkeletonJoint& joint = result.joints[i];
        std::uint32_t parent = 0;
        ok = readString(file, &joint.name) && readU32(file, &parent) &&
             readFloat(file, &joint.rest_translation.x) && readFloat(file, &joint.rest_translation.y) &&
             readFloat(file, &joint.rest_translation.z) && readFloat(file, &joint.rest_rotation.w) &&
             readFloat(file, &joint.rest_rotation.x) && readFloat(file, &joint.rest_rotation.y) &&
             readFloat(file, &joint.rest_rotation.z) && readFloat(file, &joint.rest_scale.x) &&
             readFloat(file, &joint.rest_scale.y) && readFloat(file, &joint.rest_scale.z);
        joint.parent = static_cast<int>(static_cast<std::int32_t>(parent));
        for (auto& row : joint.inverse_bind.m) {
            for (float& value : row) ok = ok && readFloat(file, &value);
        }
    }
    result.skin_weights.resize(header.weight_count);
    for (size_t i = 0; ok && i < result.skin_weights.size(); ++i) {
        SkinWeight& weight = result.skin_weights[i];
        for (unsigned int& joint : weight.joints) ok = ok && readU32(file, &joint);
        for (float& value : weight.weights) ok = ok && readFloat(file, &value);
    }
    if (ok && std::fgetc(file) != EOF) ok = false;
    if (file) std::fclose(file);
    if (!ok) {
        setError(error, "truncated or corrupt skeletal mesh asset: " + path);
        return false;
    }
    *out = std::move(result);
    return true;
}

bool readSkeletalMeshAssetHeader(const std::string& path, SkeletalMeshAssetHeader* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid skeletal mesh asset header output");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide.c_str(), L"rb") != 0 || !file) {
        setError(error, "cannot open skeletal mesh asset: " + path);
        return false;
    }
    const bool ok = readHeaderFromFile(file, path, out, error);
    if (file) std::fclose(file);
    return ok;
}

}  // namespace core
}  // namespace cec
