#pragma once

#include <string>

#include "Export.h"
#include "render/MeshAsset.h"

namespace cec {
namespace core {

// .pdmesh 文件头信息：用于浏览器列表与快速校验，不读取顶点数据。
struct StaticMeshAssetHeader {
    unsigned int file_version = 1;
    bool has_uv = false;
    unsigned int vertex_count = 0;
    unsigned int index_count = 0;
    unsigned int part_count = 0;
    unsigned int material_count = 0;
    unsigned int slot_count = 0;
    unsigned int image_count = 0;
};

// 导入静态网格体后统一使用的内部格式后缀。
CEC_CORE_API const char* meshAssetExtension();

// 引用是否指向统一内部格式的静态网格资产。
CEC_CORE_API bool isMeshAssetReference(const std::string& reference);
// 引用路径替换：old_path 匹配时替换路径；未匹配返回 false。
CEC_CORE_API bool replaceMeshAssetReference(const std::string& reference, const std::string& old_path,
                                            const std::string& new_path, std::string* out_reference);

// 写入/读取固定 .pdmesh 静态网格资产：固定小端二进制，完整保存顶点、索引、子网格、材质槽与内嵌图片。
// loadStaticMeshAsset 返回与 readStaticGlb 相同的原始数据结构，需由 makeMeshAsset 校验并发布。
CEC_CORE_API bool saveStaticMeshAsset(const std::string& path, const MeshAsset& data, std::string* error);
CEC_CORE_API bool loadStaticMeshAsset(const std::string& path, MeshAsset* out, std::string* error);
CEC_CORE_API bool readStaticMeshAssetHeader(const std::string& path, StaticMeshAssetHeader* out, std::string* error);

// 与纹理资产 API 命名对齐的便捷别名。
inline bool saveMeshAsset(const std::string& path, const MeshAsset& data, std::string* error) {
    return saveStaticMeshAsset(path, data, error);
}
inline bool loadMeshAsset(const std::string& path, MeshAsset* out, std::string* error) {
    return loadStaticMeshAsset(path, out, error);
}
inline bool readMeshAssetHeader(const std::string& path, StaticMeshAssetHeader* out, std::string* error) {
    return readStaticMeshAssetHeader(path, out, error);
}

}  // namespace core
}  // namespace cec
