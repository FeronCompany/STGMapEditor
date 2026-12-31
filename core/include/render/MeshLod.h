#pragma once

#include <array>
#include <string>
#include <vector>

#include "Export.h"
#include "render/MeshAsset.h"

namespace cec {
namespace core {

// 自动 LOD 生成参数：LOD0 为源网格，其后各级按三角形比例和屏幕占比逐级简化。
struct MeshLodGenerationSettings {
    int lod_count = 4;  // 含 LOD0 在内的总级数，范围 1..6
    int min_triangles = 32;  // 单个子网格简化后的最少三角形数
    std::array<float, 6> screen_sizes = {0.5f, 0.25f, 0.12f, 0.06f, 0.03f, 0.015f};
    std::array<float, 6> triangle_ratios = {0.5f, 0.25f, 0.12f, 0.06f, 0.03f, 0.015f};
};

// 以源网格（LOD0）为输入，用二次误差度量边折叠生成高级别 LOD 链；不修改源网格。
CEC_CORE_API bool generateMeshLods(const MeshAsset& source, const MeshLodGenerationSettings& settings,
                                   std::vector<MeshLod>* out_lods, std::string* error = nullptr);

}  // namespace core
}  // namespace cec
