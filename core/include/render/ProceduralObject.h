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
    RockJagged,
    RockLayered,
    GrassTuft,
    GrassTall,
    TreeBroadleaf,
    TreeConifer,
    TreeShrub,
    Count
};

enum class NaturalObjectCategory { Rock = 0, Grass, Tree };

// 统一的程序化物体参数；字段含义随类别变化：
// 石头：density 为苔藓覆盖，color_a/color_b 为主石色/苔藓色；
// 小草：roughness 为弯曲度，density 为草叶密度，color_a/b/c 为根部/叶尖/花穗色；
// 树木：height 为树高，width 为冠幅，density 为枝叶密度，color_a/b/c 为主叶/副叶/树皮色。
struct NaturalObjectParams {
    NaturalObjectType type = NaturalObjectType::RockRounded;
    unsigned int seed = 1;
    float size = 1.0f;
    float height = 1.0f;
    float width = 1.0f;
    int detail = 3;
    float roughness = 0.5f;
    float density = 0.6f;
    Vec3 color_a = Vec3(0.5f, 0.5f, 0.48f);
    Vec3 color_b = Vec3(0.3f, 0.4f, 0.22f);
    Vec3 color_c = Vec3(0.35f, 0.24f, 0.15f);
};

// 内置物体类型数量、类别与稳定键名。
CEC_CORE_API int naturalObjectTypeCount();
CEC_CORE_API NaturalObjectCategory naturalObjectCategory(NaturalObjectType type);
CEC_CORE_API const char* naturalObjectCategoryKey(NaturalObjectCategory category);
CEC_CORE_API const char* naturalObjectTypeKey(NaturalObjectType type);

// 取指定内置物体的推荐默认参数（颜色为 sRGB 0..1）。
CEC_CORE_API NaturalObjectParams defaultNaturalObjectParams(NaturalObjectType type);

// 生成可预览、可保存为 .pdmesh 的项目网格资产；失败返回 false 并写 error。
CEC_CORE_API bool buildNaturalObjectMesh(const NaturalObjectParams& params, MeshAsset* out,
                                         std::string* error = nullptr);

}  // namespace core
}  // namespace cec
