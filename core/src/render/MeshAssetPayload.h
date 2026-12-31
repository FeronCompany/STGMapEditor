#pragma once

#include <cstdio>
#include <string>

#include "render/StaticMeshAsset.h"

namespace cec {
namespace core {
namespace detail_mesh_file {

inline constexpr unsigned char kMagic[4] = {'P', 'D', 'M', 'S'};
inline constexpr unsigned int kVersion = 7;
inline constexpr size_t kMaxImageBytes = 128ull * 1024ull * 1024ull;

void setError(std::string* error, const std::string& message);
bool writeBytes(FILE* file, const void* data, size_t bytes);
bool readBytes(FILE* file, void* data, size_t bytes);
bool writeU32(FILE* file, std::uint32_t value);
bool readU32(FILE* file, std::uint32_t* value);
bool writeFloat(FILE* file, float value);
bool readFloat(FILE* file, float* value);
bool writeString(FILE* file, const std::string& text);
bool readString(FILE* file, std::string* out);
bool validCounts(const StaticMeshAssetHeader& header);
bool readHeaderFromFile(FILE* file, const std::string& path, StaticMeshAssetHeader* out, std::string* error);

// 按指定格式版本写入/读取 .pdmesh 头部之后的几何体、子网格、材质槽、内嵌图片与默认碰撞体负载。
bool writeMeshAssetPayload(FILE* file, const MeshAsset& data, std::string* error,
                           unsigned int format_version = kVersion);
bool readMeshAssetPayload(FILE* file, const StaticMeshAssetHeader& header, MeshAsset* out, std::string* error);

}  // namespace detail_mesh_file
}  // namespace core
}  // namespace cec
