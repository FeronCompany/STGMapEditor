#pragma once

#include <string>
#include "render/Mesh.h"

namespace cec {
namespace core {

struct TriangleNeighbors {
    int opposite[3] = {-1, -1, -1};
};

// 按原三角形编号索引。共面且凸的相邻三角形共享边界，三角形用末点重复首点表示。
struct ShadowPatch {
    unsigned vertices[4] = {};
    int neighbors[4] = {-1, -1, -1, -1};  // 邻面编号 × 4 + 反向共享边在邻面中的起点。
    unsigned fold_masks = 0;  // 低四位和次四位分别为按两侧观察时的凹边候选。
};

struct MeshTopology {
    std::vector<TriangleNeighbors> triangles;
    std::vector<ShadowPatch> patches;
    unsigned open_edges = 0, ambiguous_edges = 0, hard_edges = 0;
    unsigned repaired_normals = 0, degenerate_uv = 0;
};

// 校验网格并生成与最终三角形顺序一致的平滑边邻接。
CEC_CORE_API bool prepareMesh(Mesh& mesh, MeshTopology* topology, std::string* error, bool has_uv = true);
// 双面三角形射线参考，direction 必须为单位向量，skip_triangle 为 -1 时不跳过任何面。
CEC_CORE_API bool meshOccluded(const Mesh& mesh, const Vec3& origin, const Vec3& direction, float max_distance,
                               int skip_triangle = -1);

}  // namespace core
}  // namespace cec
