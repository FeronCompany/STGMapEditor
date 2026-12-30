#pragma once

#include <algorithm>
#include <array>
#include <string>

#include "i18n/I18n.h"
#include "render/MaterialNodeClass.h"

namespace cec {
namespace editor {
namespace detail_material_editor {

inline std::string materialNodeTypeLabelLocalized(const std::string& type, bool chinese) {
    const core::MaterialNodeClassInfo* class_info = core::findMaterialNodeClassInfo(type);
    if (class_info && class_info->source != core::MaterialNodeClassSource::EngineCpp &&
        class_info->source != core::MaterialNodeClassSource::EditorCpp) {
        return class_info->display_name.empty() ? type : class_info->display_name;
    }
    auto choose = [chinese](const char* zh, const char* en) { return std::string(chinese ? zh : en); };
    if (type == "const_color") return choose("常量颜色", "Const Color");
    if (type == "const_float") return choose("常量数值", "Const Float");
    if (type == "param_color") return choose("颜色参数", "Color Param");
    if (type == "param_float") return choose("数值参数", "Float Param");
    if (type == "texcoord") return choose("纹理坐标", "TexCoord");
    if (type == "vertex_color") return choose("顶点色", "Vertex Color");
    if (type == "actor_color") return choose("对象颜色", "Actor Color");
    if (type == "texture_sample") return choose("纹理采样", "Texture Sample");
    if (type == "add") return choose("加法", "Add");
    if (type == "subtract") return choose("减法", "Subtract");
    if (type == "multiply") return choose("乘法", "Multiply");
    if (type == "divide") return choose("除法", "Divide");
    if (type == "lerp") return choose("插值", "Lerp");
    if (type == "clamp") return choose("钳制", "Clamp");
    if (type == "channel") return choose("通道", "Channel");
    if (type == "world_position") return choose("世界位置", "World Position");
    if (type == "normal_ws") return choose("世界法线", "World Normal");
    if (type == "value_noise") return choose("值噪声", "Noise");
    if (type == "fbm_noise") return choose("分形噪声", "FBM Noise");
    if (type == "worley_noise") return choose("细胞噪声", "Worley Noise");
    if (type == "smoothstep") return choose("平滑阶梯", "Smoothstep");
    if (type == "bump_normal") return choose("凹凸法线", "Bump Normal");
    if (type == "uv_transform") return choose("UV 变换", "UV Transform");
    if (type == "wood_rings") return choose("木纹年轮", "Wood Rings");
    if (type == "output") return choose("材质输出", "Material Output");
    return type;
}

inline std::string materialNodeTypeLabel(const std::string& type) {
    return materialNodeTypeLabelLocalized(type, languageIsChinese());
}

inline std::array<std::string, 4> vector4ParameterLabels(const std::string& type) {
    if (type == "fbm_noise") {
        return {pick("缩放", "Scale"), pick("倍频", "Octaves"), pick("粗糙度", "Roughness"), pick("种子", "Seed")};
    }
    return {"X", "Y", "Z", "W"};
}

inline void vector4ParameterRange(const std::string& type, int index, float* out_min, float* out_max) {
    if (type == "fbm_noise") {
        static constexpr float mins[4] = {0.001f, 1.0f, 0.0f, -1000.0f};
        static constexpr float maxs[4] = {50.0f, 8.0f, 1.0f, 1000.0f};
        const int i = std::clamp(index, 0, 3);
        *out_min = mins[i];
        *out_max = maxs[i];
        return;
    }
    *out_min = -100.0f;
    *out_max = 100.0f;
}

}  // namespace detail_material_editor
}  // namespace editor
}  // namespace cec
