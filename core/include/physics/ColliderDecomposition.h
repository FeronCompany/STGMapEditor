#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "render/Mesh.h"

namespace cec {
namespace core {

// 碰撞分解参数：先按连通壳拆分，再对每个凹壳做自适应分割并拟合低顶点凸包。
struct ColliderDecompositionSettings {
    int max_parts = 16;            // 最多凸部件数
    int hull_vertex_budget = 64;   // 每个凸包的顶点预算（同时约束平面合并）
    int max_depth = 10;            // 单壳最大递归分割深度
    float voxel_resolution = 32.0f;  // 体素采样分辨率（最长轴方向），0 表示直接使用表面点
    float concavity_threshold = 0.05f;  // 允许的归一化凹度误差
    int total_vertex_budget = 0;   // 所有部件顶点总数上限；0 表示不额外限制
};

struct ColliderDecompositionResult {
    std::vector<std::vector<Vec3>> hulls;  // 每个凸部件的顶点（与输入网格同一空间）
    int shell_count = 0;
};

// 从封闭网格的体素化结果做近似凸分解：连通壳分离、凹度自适应切分、局部凸包拟合。
CEC_CORE_API bool decomposeMeshToConvexHulls(const Mesh& mesh, const ColliderDecompositionSettings& settings,
                                             ColliderDecompositionResult* out, std::string* error = nullptr);

}  // namespace core
}  // namespace cec
