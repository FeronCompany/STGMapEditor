#pragma once

#include <string>

#include "Export.h"
#include "math/Math.h"
#include "render/MeshAsset.h"

namespace cec {
namespace core {

// 程序化自然物体类型：供万物编辑器选择、调参并生成项目网格资产。
enum class NaturalObjectType {
    RockRounded = 0,
    RockSectioned,
    RockLayered,
    GrassTuft,
    GrassTall,
    TreeBroadleaf,
    TreeConifer,
    TreeShrub,
    Count
};

enum class NaturalObjectCategory { Rock = 0, Grass, Tree };

// 树木的树叶样式：凸面网格体树冠或面片叶簇。
enum class NaturalLeafStyle { ConvexCanopy = 0, Cards, Count };

// 统一的程序化物体参数；字段含义随类别变化：
// 石头：roughness 为表面粗糙度，density 为表面细碎起伏；RockSectioned 额外使用截面参数；
// 小草：roughness 为弯曲度，density 为草叶密度；
// 树木：height 为树高，width 为冠幅，density 为枝叶密度，material_a/material_b 为叶/树皮材质。
// 所有物体通过 material_a（以及树皮 material_b）引用材质或材质实例，不再直接保存颜色。
struct NaturalObjectParams {
    NaturalObjectType type = NaturalObjectType::RockRounded;
    unsigned int seed = 1;
    float size = 1.0f;
    float height = 1.0f;
    float width = 1.0f;
    int detail = 3;
    float roughness = 0.5f;
    float density = 0.6f;
    // 带截面岩块：cut_flatness 为截面平整度，cut_ratio 为平整区域占比，cut_count 为 1（单截面）或 2（双截面）。
    float cut_flatness = 0.9f;
    float cut_ratio = 0.5f;
    int cut_count = 1;
    NaturalLeafStyle leaf_style = NaturalLeafStyle::ConvexCanopy;
    std::string material_a = "builtin:natural_rock";
    std::string material_b;
};

// 内置物体类型数量、类别与稳定键名。
CEC_CORE_API int naturalObjectTypeCount();
CEC_CORE_API NaturalObjectCategory naturalObjectCategory(NaturalObjectType type);
CEC_CORE_API const char* naturalObjectCategoryKey(NaturalObjectCategory category);
CEC_CORE_API const char* naturalObjectTypeKey(NaturalObjectType type);

// 取指定内置物体的推荐默认参数（包含对应类别的内置默认材质）。
CEC_CORE_API NaturalObjectParams defaultNaturalObjectParams(NaturalObjectType type);

// 将当前工作台设置序列化为脚本式文本，以及从该文本恢复参数与资产名称。
CEC_CORE_API std::string serializeNaturalObjectSettings(const NaturalObjectParams& params,
                                                        const std::string& object_name);
CEC_CORE_API bool parseNaturalObjectSettings(const std::string& text, NaturalObjectParams* out_params,
                                             std::string* out_object_name, std::string* error = nullptr);

// 生成带均匀四边面拓扑/UV 与材质槽、可预览可保存为 .pdmesh 的网格资产；失败返回 false 并写 error。
CEC_CORE_API bool buildNaturalObjectMesh(const NaturalObjectParams& params, MeshAsset* out,
                                         std::string* error = nullptr);

}  // namespace core
}  // namespace cec
