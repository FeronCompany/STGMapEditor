#include "render/Material.h"
#include "render/MaterialNodeClass.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

#include "diagnostics/Log.h"
#include "scene/TerrainMaterials.h"

namespace cec {
namespace core {

namespace detail_material_compiler {

#include "MaterialPrelude.inc"

// 编辑器材质预览专用轻量前导：只保留节点求值与基础光照所需的最小定义。
// 完整 PS_Mesh 依赖 53KB 的完整渲染前导，首次 D3DCompile 耗时接近 1 秒；预览着色器可避免该成本。
static const char kMaterialPreviewPrelude[] = R"MATPREVIEW(
cbuffer Frame : register(b0)
{
    row_major float4x4 g_viewProj;
    float4 g_eye; float4 g_sunDir; float4 g_sunColor;
    float4 g_ambSky; float4 g_ambGround; float4 g_fogColor; float4 g_fogParams;
    float4 g_ovOrigin; float4 g_ovDim;
    float4 g_skyZenith; float4 g_skyHorizon; float4 g_skyGround; float4 g_screen;
    float4 g_hiColor;
    float4 g_tileParams;
    row_major float4x4 g_shadowVP;
    float4 g_shadowParams;
    row_major float4x4 g_localShadowVP[4];
    float4 g_localShadowParams[4];
    row_major float4x4 g_shadowNearVP;
    float4 g_shadowNearParams;
    row_major float4x4 g_shadowGroundVP;
    float4 g_shadowGroundParams;
    float4 g_camRight;
    float4 g_camUp;
    float4 g_camFwd;
    float4 g_sunDisc;
    float4 g_sunHalo;
    float4 g_sunVisual;
    float4 g_sunRays;
    float4 g_cloudColor;
    float4 g_cloudShape;
    row_major float4x4 g_previousVP;
    float4 g_environment;
    float4 g_probeOrigin;
    float4 g_probeStep;
    float4 g_effects;
    float4 g_splatParams;
    float4 g_blendCtl;
};
cbuffer Draw : register(b1)
{
    float4 g_albedo;
    float4 g_draw;
    float4 g_flags;
};
cbuffer MaterialParams : register(b4)
{
    float4 g_matParams[16];
};
Texture2D<float4> g_matTex0 : register(t16);
Texture2D<float4> g_matTex1 : register(t17);
Texture2D<float4> g_matTex2 : register(t18);
Texture2D<float4> g_matTex3 : register(t19);
Texture2D<float4> g_matTex4 : register(t20);
Texture2D<float4> g_matTex5 : register(t21);
Texture2D<float4> g_matTex6 : register(t22);
Texture2D<float4> g_matTex7 : register(t23);
Texture2D<float4> g_terrainSplat0 : register(t27);
SamplerState g_materialSampler : register(s3);
Texture2D g_ovTex : register(t0);
Texture2D<float> g_distTex : register(t1);
Texture2D<float> g_hiTex : register(t2);
Texture2D<float> g_shadowTex : register(t6);
SamplerState g_samp : register(s0);

// ---- 程序化材质噪声（与 MaterialShading.hlsli 中的完整前导保持同步） ----
float CecHash31(float3 p)
{
    p = frac(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}
float3 CecHash33(float3 p)
{
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return frac((p.xxy + p.yxx) * p.zyx);
}
float3 CecSeedOffset(float seed)
{
    return float3(seed * 17.13 + 3.7, seed * 9.31 + 1.3, seed * 23.71 + 5.9);
}
float CecValueNoise3(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    float3 u = f * f * (3.0 - 2.0 * f);
    float n000 = CecHash31(i + float3(0.0, 0.0, 0.0));
    float n100 = CecHash31(i + float3(1.0, 0.0, 0.0));
    float n010 = CecHash31(i + float3(0.0, 1.0, 0.0));
    float n110 = CecHash31(i + float3(1.0, 1.0, 0.0));
    float n001 = CecHash31(i + float3(0.0, 0.0, 1.0));
    float n101 = CecHash31(i + float3(1.0, 0.0, 1.0));
    float n011 = CecHash31(i + float3(0.0, 1.0, 1.0));
    float n111 = CecHash31(i + float3(1.0, 1.0, 1.0));
    return lerp(lerp(lerp(n000, n100, u.x), lerp(n010, n110, u.x), u.y),
                lerp(lerp(n001, n101, u.x), lerp(n011, n111, u.x), u.y), u.z);
}
float CecFbm3(float3 p, float octaves, float roughness)
{
    int count = clamp((int)octaves, 1, 8);
    float sum = 0.0;
    float amp = 0.5;
    float norm = 0.0;
    float freq = 1.0;
    for (int i = 0; i < 8; ++i)
    {
        if (i >= count) break;
        sum += amp * CecValueNoise3(p * freq);
        norm += amp;
        amp *= clamp(roughness, 0.0, 1.0);
        freq *= 2.0;
    }
    return norm > 1e-5 ? sum / norm : 0.0;
}
float2 CecWorley3(float3 p)
{
    float3 cell = floor(p);
    float3 f = frac(p);
    float f1 = 8.0;
    float f2 = 8.0;
    [unroll] for (int z = -1; z <= 1; ++z)
    [unroll] for (int y = -1; y <= 1; ++y)
    [unroll] for (int x = -1; x <= 1; ++x)
    {
        float3 g = float3(float(x), float(y), float(z));
        float3 o = CecHash33(cell + g);
        float3 r = g + o - f;
        float d = dot(r, r);
        if (d < f1) { f2 = f1; f1 = d; }
        else if (d < f2) { f2 = d; }
    }
    return float2(sqrt(f1), sqrt(f2));
}
float CecSmoothStep(float edge0, float edge1, float x)
{
    float lo = min(edge0, edge1);
    float hi = max(edge0, edge1);
    if (hi - lo < 1e-6) return x >= hi ? 1.0 : 0.0;
    return smoothstep(lo, hi, x);
}

struct VSOut
{
    float4 pos : SV_POSITION;
    float3 wpos : TEXCOORD0;
    float3 nrm : TEXCOORD1;
    float3 col : TEXCOORD2;
    float4 instColor : TEXCOORD3;
    float4 instDraw : TEXCOORD4;
    float4 material : TEXCOORD5;
    float4 previous : TEXCOORD6;
    float2 uv : TEXCOORD7;
    float4 tangent : TEXCOORD8;
    nointerpolation float4 model0 : TEXCOORD9;
    nointerpolation float4 model1 : TEXCOORD10;
    nointerpolation float4 model2 : TEXCOORD11;
};

struct MaterialSurface
{
    float3 albedo;
    float3 emission;
    float3 normal_ts;
    float metallic;
    float roughness;
    float occlusion;
    float opacity_mask;
    float cutoff;
    float cutout;
    float alpha;
    float unlit;
    float pbr;
    float specular;
    float shininess;
};

// ---- 地形图层混合（与 MaterialShading.hlsli 保持一致） ----
float3 mappedNormalTS(float3 n, float4 tangent, float3 ts)
{
    float3 t = tangent.xyz - dot(tangent.xyz, n) * n;
    if (dot(t, t) < 1e-6 || dot(ts, ts) < 1e-8) return n;
    t = normalize(t);
    return normalize(t * ts.x + cross(n, t) * tangent.w * ts.y + n * ts.z);
}

MaterialSurface MaterialSurfaceZero()
{
    MaterialSurface s = (MaterialSurface)0;
    s.albedo = float3(0.8, 0.8, 0.8); s.normal_ts = float3(0.0, 0.0, 1.0);
    s.opacity_mask = 1.0; s.occlusion = 1.0; s.roughness = 0.5; s.alpha = 1.0;
    return s;
}

MaterialSurface BlendTerrainLayer(MaterialSurface layer, MaterialSurface base, float w)
{
    MaterialSurface r = base;
    r.albedo = lerp(base.albedo, layer.albedo, w);
    r.metallic = lerp(base.metallic, layer.metallic, w);
    r.roughness = lerp(base.roughness, layer.roughness, w);
    r.occlusion = lerp(base.occlusion, layer.occlusion, w);
    r.emission = lerp(base.emission, layer.emission, w);
    r.specular = lerp(base.specular, layer.specular, w);
    r.shininess = lerp(base.shininess, layer.shininess, w);
    r.alpha = lerp(base.alpha, layer.alpha, w);
    r.cutout = lerp(base.cutout, layer.cutout, w);
    r.cutoff = lerp(base.cutoff, layer.cutoff, w);
    r.opacity_mask = lerp(base.opacity_mask, layer.opacity_mask, w);
    r.pbr = lerp(base.pbr, layer.pbr, w);
    r.unlit = lerp(base.unlit, layer.unlit, w);
    r.normal_ts = lerp(base.normal_ts, layer.normal_ts, w);
    return r;
}

void TerrainBlendClip(MaterialSurface s)
{
    if (s.cutout > 0.02) clip(s.opacity_mask - s.cutoff);
}
)MATPREVIEW";

std::string floatText(float value) {
    if (!std::isfinite(value)) value = 0.0f;
    std::ostringstream out;
    out.precision(9);
    out << value;
    std::string text = out.str();
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos && text.find('E') == std::string::npos) {
        text += ".0";
    }
    return text;
}

std::string vec4Text(const Vec4& value) {
    return "float4(" + floatText(value.x) + ", " + floatText(value.y) + ", " + floatText(value.z) + ", " +
           floatText(value.w) + ")";
}

bool collectOrder(const MaterialAsset& material, std::vector<const MaterialNode*>* out_order, std::string* error) {
    std::map<int, const MaterialNode*> by_id;
    for (const MaterialNode& node : material.graph.nodes) {
        if (!by_id.emplace(node.id, &node).second) {
            if (error) *error = "duplicate node id " + std::to_string(node.id);
            return false;
        }
    }
    std::map<int, std::vector<int>> deps;
    for (const MaterialLink& link : material.graph.links) {
        if (!by_id.count(link.from_node) || !by_id.count(link.to_node)) {
            if (error) *error = "link references missing node";
            return false;
        }
        if (link.to_node != 0) deps[link.to_node].push_back(link.from_node);
    }
    std::map<int, int> state;
    std::vector<const MaterialNode*> order;
    bool cycle = false;
    auto visit = [&](auto&& self, int id) -> void {
        if (cycle) return;
        int& current = state[id];
        if (current == 1) {
            cycle = true;
            return;
        }
        if (current == 2) return;
        current = 1;
        for (int dep : deps[id]) self(self, dep);
        current = 2;
        order.push_back(by_id[id]);
    };
    for (const MaterialNode& node : material.graph.nodes) visit(visit, node.id);
    if (cycle) {
        if (error) *error = "material graph contains a cycle";
        return false;
    }
    *out_order = std::move(order);
    return true;
}

const char* defaultValueForOutput(int pin) {
    switch (pin) {
        case 0: return "float4(0.8, 0.8, 0.8, 1.0)";
        case 1: return "float4(0.0, 0.0, 0.0, 0.0)";
        case 2: return "float4(0.5, 0.5, 0.5, 0.5)";
        case 3: return "float4(1.0, 1.0, 1.0, 1.0)";
        case 4: return "float4(0.0, 0.0, 0.0, 1.0)";
        case 5: return "float4(0.0, 0.0, 1.0, 0.0)";
        case 6: return "float4(1.0, 1.0, 1.0, 1.0)";
        default: return "float4(0.0, 0.0, 0.0, 0.0)";
    }
}

// 单个材质图生成的材质求值代码；参数/纹理槽下标按 param_base / texture_base 偏移。
struct EvaluatedMaterialCode {
    std::string body;
    std::string albedo;
    std::string metallic;
    std::string roughness;
    std::string occlusion;
    std::string emission;
    std::string normal;
    std::string opacity;
    std::string cutoff;
};

// uv_expr_override 非空时替换该材质所有 UV 采样表达式（地形混合着色器用它注入按槽的纹理打乱）。
bool emitMaterialCode(const MaterialAsset& material, bool shadow, int param_base, int texture_base,
                      EvaluatedMaterialCode* out_code, std::string* error_out,
                      const std::string& uv_expr_override = std::string()) {
    std::string error;
    if (!validateMaterialGraph(material, &error)) {
        if (error_out) *error_out = error;
        return false;
    }
    std::vector<const MaterialNode*> order;
    if (!collectOrder(material, &order, &error)) {
        if (error_out) *error_out = error;
        return false;
    }
    const std::vector<MaterialParamInfo> params = enumerateMaterialParams(material);
    const std::vector<MaterialTextureInfo> textures = enumerateMaterialTextures(material);
    std::map<int, int> param_index_by_node;
    int cutoff_index = -1;
    for (size_t i = 0; i < params.size(); ++i) {
        param_index_by_node[params[i].node_id] = static_cast<int>(i) + param_base;
        if (params[i].name == "cutoff") cutoff_index = static_cast<int>(i) + param_base;
    }
    std::map<int, int> tex_index_by_node;
    for (size_t i = 0; i < textures.size(); ++i) tex_index_by_node[textures[i].node_id] = static_cast<int>(i) + texture_base;

    auto find_link = [&](int to_node, int to_pin) -> const MaterialLink* {
        for (const MaterialLink& link : material.graph.links) {
            if (link.to_node == to_node && link.to_pin == to_pin) return &link;
        }
        return nullptr;
    };
    auto var = [](int node_id) { return "v" + std::to_string(node_id); };
    auto input_expr = [&](int node_id, int pin, const char* fallback) -> std::string {
        const MaterialLink* link = find_link(node_id, pin);
        if (!link) return fallback;
        const MaterialNode* from = findMaterialNode(material, link->from_node);
        std::string ref = var(link->from_node);
        if (from && materialNodeIsTextureSample(from->type) && link->from_pin == 1) {
            return "float4(" + ref + ".www, " + ref + ".w)";
        }
        return ref;
    };
    const std::string uv_expr = !uv_expr_override.empty() ? uv_expr_override : (shadow ? "i.uvCut.xy" : "i.uv");
    MaterialNodeEmitContext emit_ctx;
    emit_ctx.shadow = shadow;
    emit_ctx.uv_expr = uv_expr;
    emit_ctx.input_expr = input_expr;
    emit_ctx.param_index = [&](int node_id) {
        return param_index_by_node.count(node_id) ? param_index_by_node[node_id] : 0;
    };
    emit_ctx.texture_index = [&](int node_id) {
        return tex_index_by_node.count(node_id) ? tex_index_by_node[node_id] : 0;
    };
    std::ostringstream body;
    for (const MaterialNode* node : order) {
        if (!node) continue;
        if (materialNodeIsOutput(node->type)) continue;
        const MaterialNodeClass* node_class = findMaterialNodeClass(node->type);
        if (!node_class) {
            if (error_out) *error_out = "node " + std::to_string(node->id) + ": unknown type " + node->type;
            return false;
        }
        const std::string out = var(node->id);
        std::string node_code;
        std::string node_error;
        if (!node_class->emitHlsl(*node, emit_ctx, out, &node_code, &node_error)) {
            if (error_out) {
                *error_out = "node " + std::to_string(node->id) + " (" + node->type + "): " +
                             (node_error.empty() ? std::string("HLSL generation failed") : node_error);
            }
            return false;
        }
        body << node_code;
    }
    const MaterialNode* output = findMaterialOutput(material);
    if (!output) return false;
    // clip(0) 会保留像素。未暴露阈值的镂空材质也要能裁掉透明区域。
    out_code->body = body.str();
    out_code->albedo = input_expr(output->id, 0, defaultValueForOutput(0));
    out_code->metallic = input_expr(output->id, 1, defaultValueForOutput(1));
    out_code->roughness = input_expr(output->id, 2, defaultValueForOutput(2));
    out_code->occlusion = input_expr(output->id, 3, defaultValueForOutput(3));
    out_code->emission = input_expr(output->id, 4, defaultValueForOutput(4));
    out_code->normal = input_expr(output->id, 5, defaultValueForOutput(5));
    out_code->opacity = input_expr(output->id, 6, "float4(1.0, 1.0, 1.0, 1.0)");
    out_code->cutoff = cutoff_index >= 0 ? ("g_matParams[" + std::to_string(cutoff_index) + "].x")
                                         : (material.blend == MaterialBlend::Cutout ? "0.5" : "0.0");
    return true;
}

// 把求值结果写入目标 MaterialSurface 变量（单材质为 s；地形分层混合时为 layer 等局部变量）。
void writeMaterialAssignments(std::ostringstream& stream, const MaterialAsset& material,
                              const EvaluatedMaterialCode& code, const char* target = "s") {
    const std::string t(target);
    stream << code.body;
    stream << "    " << t << ".albedo = (" << code.albedo << ").xyz;\n";
    stream << "    " << t << ".metallic = (" << code.metallic << ").x;\n";
    stream << "    " << t << ".roughness = (" << code.roughness << ").x;\n";
    stream << "    " << t << ".occlusion = (" << code.occlusion << ").x;\n";
    stream << "    " << t << ".emission = (" << code.emission << ").xyz;\n";
    stream << "    " << t << ".normal_ts = (" << code.normal << ").xyz;\n";
    stream << "    " << t << ".opacity_mask = (" << code.opacity << ").x;\n";
    stream << "    " << t << ".pbr = " << (material.classic ? "0.0" : "1.0") << ";\n";
    stream << "    " << t << ".unlit = " << (material.shading == MaterialShading::Unlit ? "1.0" : "0.0") << ";\n";
    if (material.classic &&
        (material.id == "builtin:terrain" || material.id == "builtin:terrain_default")) {
        // 地形类经典材质不做高光（顶点色旧材质与默认地形材质保持一致的观感）。
        stream << "    " << t << ".specular = 0.0; " << t << ".shininess = 32.0;\n";
    } else if (material.classic) {
        stream << "    " << t << ".specular = 0.35; " << t << ".shininess = 42.0;\n";
    } else {
        stream << "    " << t << ".specular = 0.0; " << t << ".shininess = 32.0;\n";
    }
    stream << "    " << t << ".cutout = " << (material.blend == MaterialBlend::Cutout ? "1.0" : "0.0") << ";\n";
    stream << "    " << t << ".cutoff = " << code.cutoff << ";\n";
}

std::string emitShader(const MaterialAsset& material, bool shadow, std::string* error_out = nullptr,
                       bool preview = false) {
    EvaluatedMaterialCode code;
    if (!emitMaterialCode(material, shadow, 0, 0, &code, error_out)) return std::string();

    std::ostringstream out;
    if (preview) {
        out << kMaterialPreviewPrelude << "\n";
    } else {
        out << kMaterialPrelude << "\n";
    }
    if (shadow) {
        out << "float4 PS_Cutout(DepthOut i) : SV_Target\n{\n";
        out << code.body;
        out << "    clip((" << code.opacity << ").x - (" << code.cutoff << "));\n";
        out << "    return 0;\n}\n";
        return out.str();
    }
    auto write_evaluate = [&](std::ostringstream& stream) {
        stream << "MaterialSurface EvaluateMaterial(VSOut i)\n{\n";
        stream << "    MaterialSurface s = MaterialSurfaceZero();\n";
        writeMaterialAssignments(stream, material, code);
        stream << "    return s;\n}\n";
    };
    write_evaluate(out);
    if (preview) {
        // 预览使用与主场景相同的 PBR/经典光照公式（GGX、能量标定和环境光），仅去掉阴影、雾和探针。
        out << "float3 PreviewFresnel(float3 f0, float cosine)\n{\n";
        out << "    return f0 + (1 - f0) * pow(1 - saturate(cosine), 5);\n}\n";
        out << "float3 PreviewDirectBRDF(float3 base, float metal, float rough, float3 n, float3 v, float3 l)\n{\n";
        out << "    float nl = saturate(dot(n,l)), nv = max(0.001, saturate(dot(n,v)));\n";
        out << "    float3 h = (v + l) * rsqrt(max(1e-7, dot(v+l,v+l)));\n";
        out << "    float nh = saturate(dot(n,h));\n";
        out << "    float a = rough * rough, a2 = a * a;\n";
        out << "    float denom = nh * nh * (a2 - 1) + 1;\n";
        out << "    float D = a2 / max(1e-9, 3.14159265 * denom * denom);\n";
        out << "    float k = (rough + 1) * (rough + 1) * 0.125;\n";
        out << "    float visibility = 0.25 / (lerp(nv,1,k) * lerp(nl,1,k));\n";
        out << "    float3 F = PreviewFresnel(lerp(float3(0.04, 0.04, 0.04), base, metal), dot(v,h));\n";
        out << "    return nl * ((1 - metal) * (1 - F) * base + F * D * visibility * 3.14159265);\n}\n";
        out << "float3 PreviewEnvironment(float3 d, float rough)\n{\n";
        out << "    float3 c = lerp(g_ambGround.rgb, g_ambSky.rgb, 0.5 + d.y * 0.5);\n";
        out << "    return lerp(c, 0.5 * (g_ambSky.rgb + g_ambGround.rgb), rough * rough);\n}\n";
        out << "float4 PS_Preview(VSOut i) : SV_Target0\n{\n";
        out << "    MaterialSurface s = EvaluateMaterial(i);\n";
        out << "    if (s.cutout > 0.5) clip(s.opacity_mask - s.cutoff);\n";
        out << "    float3 face = cross(ddy(i.wpos), ddx(i.wpos));\n";
        out << "    float3 baseN = dot(i.nrm, i.nrm) > 0 ? normalize(i.nrm) : (dot(face,face) > 0 ? normalize(face) : float3(0,1,0));\n";
        out << "    float3 N = baseN;\n";
        out << "    float3 T = i.tangent.xyz - dot(i.tangent.xyz, N) * N;\n";
        out << "    if (dot(T, T) > 1e-6 && dot(s.normal_ts, s.normal_ts) > 1e-8)\n    {\n";
        out << "        T = normalize(T);\n";
        out << "        N = normalize(T * s.normal_ts.x + cross(N, T) * i.tangent.w * s.normal_ts.y + N * s.normal_ts.z);\n";
        out << "    }\n";
        out << "    float3 V = normalize(g_eye.xyz - i.wpos);\n";
        out << "    float3 L = normalize(-g_sunDir.xyz);\n";
        out << "    float3 lighting = lerp(g_ambGround.rgb, g_ambSky.rgb, N.y * 0.5 + 0.5);\n";
        out << "    float3 color = s.albedo + s.emission;\n";
        out << "    if (s.unlit < 0.5)\n    {\n";
        out << "        if (s.pbr > 0.5)\n        {\n";
        out << "            float3 F = PreviewFresnel(lerp(float3(0.04, 0.04, 0.04), s.albedo, s.metallic), dot(N, V));\n";
        out << "            float bakedAO = saturate(s.occlusion);\n";
        out << "            float3 reflected = PreviewEnvironment(reflect(-V, N), s.roughness);\n";
        out << "            float3 ambient = lighting;\n";
        out << "            color = s.albedo * ambient * bakedAO * (1.0 - s.metallic) * (1.0 - F);\n";
        out << "            color += reflected * F * (1.0 - 0.55 * s.roughness) * bakedAO + s.emission;\n";
        out << "            float horizon = smoothstep(0.0, 0.20, dot(baseN, L));\n";
        out << "            float3 incident = g_sunColor.rgb * (g_sunDir.w * horizon);\n";
        out << "            color += incident * PreviewDirectBRDF(s.albedo, s.metallic, s.roughness, N, V, L);\n";
        out << "        }\n        else\n        {\n";
        out << "            float raw_ndl = dot(baseN, L);\n";
        out << "            float horizon = smoothstep(0.0, 0.35, raw_ndl);\n";
        out << "            float3 incident = g_sunColor.rgb * (g_sunDir.w * horizon);\n";
        out << "            float ndl = dot(N, L);\n";
        out << "            float diffuse = saturate((ndl + 0.25) / 1.25);\n";
        out << "            float spec = 0.0;\n";
        out << "            if (s.specular > 0.0 && ndl > 0.0)\n            {\n";
        out << "                float3 H = normalize(L + V);\n";
        out << "                spec = pow(saturate(dot(N, H)), max(s.shininess, 1.0)) * s.specular;\n";
        out << "            }\n";
        out << "            color = s.albedo * lighting + s.emission + incident * (s.albedo * diffuse + spec);\n";
        out << "        }\n    }\n";
        out << "    color *= g_screen.z;\n";
        out << "    color = saturate((color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14));\n";
        out << "    color = sqrt(color);\n";
        out << "    return float4(color, s.alpha);\n}\n";
        return out.str();
    }
    out << "float4 PS_Mesh(VSOut i, uint faceId : SV_PrimitiveID, out float4 motion : SV_Target1, out float4 indirect : SV_Target2,\n";
    out << "               out float4 sunlight : SV_Target3) : SV_Target0\n{\n";
    out << "    SampleTerrainGrid(i);\n";
    out << "    MaterialSurface s = EvaluateMaterial(i);\n";
    out << "    float4 color;\n";
    out << "    ShadeSurface(i, s, faceId, motion, indirect, sunlight, color);\n";
    out << "    return color;\n}\n";
    return out.str();
}

// 动态地形材质：槽 0 为底材，槽 1..slot_count-1 按涂抹权重逐层混合。
// 生成时按完整 PS_Mesh 管线输出；材质参数 / 纹理按槽连续排布，层数超过上限时截断。
std::string emitTerrainBlendShader(const std::vector<const MaterialAsset*>& layers, std::string* error_out) {
    const int layer_count = std::min(static_cast<int>(layers.size()), kMaxTerrainMaterialSlots);
    if (layer_count <= 0 || !layers[0]) return std::string();
    struct EmittedLayer {
        const MaterialAsset* material = nullptr;
        EvaluatedMaterialCode code;
    };
    std::vector<EmittedLayer> emitted;
    int param_cursor = 0;
    int texture_cursor = 0;
    // 每个地形材质槽对应 g_blendCtl 的一个分量，存放该槽的纹理打乱强度（0 = 关闭，与原渲染一致）。
    static const char* const kJitterComponent[4] = {"x", "y", "z", "w"};
    auto layerSeedText = [](int index) -> std::string {
        // 用固定但互不相同的种子，避免各槽的打乱方向一致。
        return floatText(0.37f + static_cast<float>(index) * 1.91f);
    };
    auto layerUvExpr = [&](int index) -> std::string {
        // 整单元的等距对称变换 + 相位错开（不拉伸）：对基础 uv 生效，纹理采样节点与程序化节点（年轮等）都随之打乱。
        if (index >= 4) return std::string("i.uv");
        return "TerrainTileScramble(i.uv, " + layerSeedText(index) + ", g_blendCtl." + kJitterComponent[index] + ")";
    };
    for (int i = 0; i < layer_count; ++i) {
        const MaterialAsset* material = layers[static_cast<size_t>(i)];
        if (!material) material = layers[0];
        EmittedLayer layer;
        layer.material = material;
        if (!emitMaterialCode(*material, false, param_cursor, texture_cursor, &layer.code, error_out, layerUvExpr(i))) {
            return std::string();
        }
        param_cursor += static_cast<int>(enumerateMaterialParams(*material).size());
        texture_cursor += static_cast<int>(enumerateMaterialTextures(*material).size());
        emitted.push_back(std::move(layer));
    }
    std::ostringstream out;
    out << kMaterialPrelude << "\n";
    // 纹理打乱：对整个材质的 uv（世界坐标，整数格 = 1 单位格）做按单元的随机「刚性变换 + 相位错开」。
    //   - 镜像（x / y 各自随机翻转）与 90°×n 旋转均为等距对称变换：单元内不拉伸、边界仍映回边界；
    //     作用在基础 uv 上，因此贴图采样与程序化节点（年轮等）都会被打乱。
    //   - 每单元还按哈希在单元内随机平移一段（相位错开），避免每个单元都从同一处图案开始，
    //     否则即便朝向不同，「一格一个亮点」的规则点阵依然会保留（梯田/鱼鳞感）。
    //   - 平移按 1 个单元取模（frac），单元内连续、边界无空隙。
    //   - 完全不做连续域扭曲，没有位移梯度带来的局部拉伸。
    out << "float2 TerrainTileScramble(float2 uv, float seed, float jitter)\n{\n";
    out << "    float k = saturate(jitter);\n";
    out << "    if (k <= 0.0005) return uv;\n";
    out << "    float2 cell = floor(uv);\n";
    out << "    float2 q = uv - cell - 0.5;\n";
    out << "    float3 h = CecHash33(float3(cell, seed));\n";
    out << "    float3 h2 = CecHash33(float3(cell + 17.0, seed + 3.7));\n";
    out << "    // 随机镜像：x、y 各自独立 50% 翻转。\n";
    out << "    q.x *= (h.x < 0.5) ? -1.0 : 1.0;\n";
    out << "    q.y *= (h.y < 0.5) ? -1.0 : 1.0;\n";
    out << "    // 随机 90° 旋转：参与比例随 jitter 增大（jitter=1 时每个单元都随机转 0/90/180/270°）。\n";
    out << "    float hrot = frac(h.x * 7.13 + h.y * 3.71 + h.z * 5.19);\n";
    out << "    if (hrot < k) {\n";
    out << "        float ra = floor(h.z * 4.0) * 1.5707963;\n";
    out << "        float rc = cos(ra), rs = sin(ra);\n";
    out << "        q = float2(rc * q.x - rs * q.y, rs * q.x + rc * q.y);\n";
    out << "    }\n";
    out << "    // 每单元随机相位平移（0..1 个贴图周期，幅度随 jitter），再按周期回卷。\n";
    out << "    float2 off = (h2.xy - 0.5) * k;\n";
    out << "    q = q + off;\n";
    out << "    q -= floor(q + 0.5);\n";
    out << "    return cell + q + 0.5;\n";
    out << "}\n";
    out << "MaterialSurface EvaluateTerrainLayer0(VSOut i)\n{\n";
    out << "    MaterialSurface s = MaterialSurfaceZero();\n";
    writeMaterialAssignments(out, *emitted[0].material, emitted[0].code);
    out << "    return s;\n}\n";
    for (int i = 1; i < layer_count; ++i) {
        out << "void BlendTerrainLayer" << i << "(VSOut i, float w, inout MaterialSurface s)\n{\n";
        out << "    if (w <= 0.0005) return;\n";
        out << "    MaterialSurface layer = MaterialSurfaceZero();\n";
        {
            std::ostringstream layer_stream;
            // 该层的材质求值结果必须写入局部变量 layer，再由 BlendTerrainLayer 与底材混合。
            writeMaterialAssignments(layer_stream, *emitted[static_cast<size_t>(i)].material,
                                     emitted[static_cast<size_t>(i)].code, "layer");
            out << layer_stream.str();
        }
        out << "    s = BlendTerrainLayer(layer, s, w);\n";
        out << "}\n";
    }
    out << "MaterialSurface EvaluateMaterial(VSOut i)\n{\n";
    out << "    MaterialSurface s = EvaluateTerrainLayer0(i);\n";
    // 涂抹权重纹理坐标：与地形覆盖层共用同一世界范围（xz 归一化到 0..1）；
    // 权重纹理行 y 对应地形格 z=y（与 RegionMap 覆盖层同一约定），因此不做垂直翻转。
    out << "    float2 splat_uv = (i.wpos.xz - g_ovOrigin.xy) / max(g_ovOrigin.zw, float2(1.0, 1.0));\n";
    out << "    float4 splat0 = 0.0;\n";
    if (layer_count > 1) {
        // 权重纹理已由 CPU 端双线性上采样（4x 地形格）。为了让材质边界更柔和且相邻槽无缝衔接：
        // 1) 以 16 点圆盘（泊松盘分布，半径约 1.5 地形格）多次采样求平均，把硬边模糊成宽渐变；
        // 2) 模糊是线性运算：槽内/两槽交界的权重和 S=1 原样保留，只有「槽↔底材」边缘的 S 才从 1 渐降到 0。
        //    因此先按 S 归一化覆盖各槽的比例（两槽交界处 x+y 仍=1，不再漏出底色走廊），
        // 3) 再对覆盖度 S 做 40% 内收（(S-0.4)/0.6），使模糊外缘整体向遮罩内部收缩 40%。
        out << "    {\n";
        out << "        float2 texel = 1.0 / max(g_splatParams.yz, float2(1.0, 1.0));\n";
        out << "        float2 radius = texel * 6.0;\n";
        out << "        // 3x3 主采样 + 外圈采样：与内圈近似等面积，避免中心过重。\n";
        out << "        const float2 kSplatTap[16] = {\n";
        out << "            float2(0.0, 0.0), float2(0.30, 0.0), float2(-0.30, 0.0), float2(0.0, 0.30),\n";
        out << "            float2(0.0, -0.30), float2(0.21, 0.21), float2(-0.21, 0.21), float2(0.21, -0.21),\n";
        out << "            float2(-0.21, -0.21), float2(0.61, 0.0), float2(-0.61, 0.0), float2(0.0, 0.61),\n";
        out << "            float2(0.0, -0.61), float2(0.43, 0.43), float2(-0.43, 0.43), float2(0.43, -0.43)\n";
        out << "        };\n";
        out << "        float4 splat_sum = 0.0;\n";
        out << "        [unroll] for (int ti = 0; ti < 16; ++ti)\n";
        out << "        {\n";
        out << "            splat_sum += g_terrainSplat0.SampleLevel(g_samp, splat_uv + kSplatTap[ti] * radius, 0);\n";
        out << "        }\n";
        out << "        float4 blurred = saturate(splat_sum * (1.0 / 16.0));\n";
        out << "        float cover_total = blurred.x + blurred.y + blurred.z + blurred.w;\n";
        out << "        float cover = saturate((cover_total - 0.4) / 0.6);\n";
        out << "        // 两槽交界处 x、y 各自约 0.5，按覆盖总和归一后直接混合（无缝、不漏底色）；\n";
        out << "        // 越接近「槽↔底材」边缘 cover_total 越小，cover 随之渐隐到底材。\n";
        out << "        splat0 = cover_total > 0.0001 ? (blurred / cover_total) * cover : 0.0;\n";
        out << "    }\n";
    }
    // 权重栅格已归一化：槽 1..N 的权重之和不超过 1，底材占其余部分。
    // 分层混合：第 i 层混合系数 = 通道权重 / 剩余权重，结果等于各层按权重加权平均。
    out << "    float splat_remaining = 1.0;\n";
    for (int i = 1; i < layer_count; ++i) {
        const int channel = (i - 1) % 4;
        const char* component = channel == 0 ? "x" : channel == 1 ? "y" : channel == 2 ? "z" : "w";
        out << "    {\n";
        out << "        float splat_w = saturate(splat0." << component << ");\n";
        out << "        float splat_mix = splat_remaining > 0.0001 ? saturate(splat_w / splat_remaining) : 0.0;\n";
        out << "        BlendTerrainLayer" << i << "(i, splat_mix, s);\n";
        out << "        splat_remaining = max(0.0, splat_remaining - splat_w);\n";
        out << "    }\n";
    }
    out << "    return s;\n}\n";
    out << "float4 PS_Mesh(VSOut i, uint faceId : SV_PrimitiveID, out float4 motion : SV_Target1, out float4 indirect : SV_Target2,\n";
    out << "               out float4 sunlight : SV_Target3) : SV_Target0\n{\n";
    out << "    SampleTerrainGrid(i);\n";
    out << "    MaterialSurface s = EvaluateMaterial(i);\n";
    out << "    TerrainBlendClip(s);\n";
    out << "    float4 color;\n";
    out << "    ShadeSurface(i, s, faceId, motion, indirect, sunlight, color);\n";
    out << "    return color;\n}\n";
    return out.str();
}

}  // namespace detail_material_compiler
using namespace detail_material_compiler;

bool validateMaterialGraph(const MaterialAsset& material, std::string* error) {
    const MaterialNode* output = nullptr;
    std::set<int> ids;
    for (const MaterialNode& node : material.graph.nodes) {
        if (!ids.insert(node.id).second) {
            if (error) *error = "duplicate node id " + std::to_string(node.id);
            return false;
        }
        if (!materialNodeTypeValid(node.type)) {
            if (error) *error = "node " + std::to_string(node.id) + ": unknown type " + node.type;
            return false;
        }
        if (materialNodeIsOutput(node.type)) {
            if (output) {
                if (error) *error = "multiple output nodes";
                return false;
            }
            output = &node;
        }
    }
    if (!output) {
        if (error) *error = "missing material output node";
        return false;
    }
    int param_count = 0;
    for (const MaterialNode& node : material.graph.nodes) {
        if (materialNodeIsParameter(node.type)) ++param_count;
    }
    if (param_count > kMaxMaterialParams) {
        if (error) *error = "too many parameters (max 16)";
        return false;
    }
    bool has_more_textures = false;
    int texture_count = 0;
    for (const MaterialNode& node : material.graph.nodes) {
        if (materialNodeIsTextureSample(node.type) && ++texture_count > kMaxMaterialTextures) has_more_textures = true;
    }
    if (has_more_textures) {
        if (error) *error = "too many texture slots (max 8)";
        return false;
    }
    std::set<std::pair<int, int>> used_inputs;
    for (const MaterialLink& link : material.graph.links) {
        const MaterialNode* from = findMaterialNode(material, link.from_node);
        const MaterialNode* to = findMaterialNode(material, link.to_node);
        if (!from || !to) {
            if (error) *error = "link references missing node";
            return false;
        }
        if (link.from_pin < 0 || link.from_pin >= materialNodeOutputCount(from->type)) {
            if (error) *error = "node " + std::to_string(from->id) + ": output pin out of range";
            return false;
        }
        if (link.to_pin < 0 || link.to_pin >= materialNodeInputCount(to->type)) {
            if (error) *error = "node " + std::to_string(to->id) + ": input pin out of range";
            return false;
        }
        if (!used_inputs.insert({link.to_node, link.to_pin}).second) {
            if (error) *error = "node " + std::to_string(to->id) + ": input pin " + std::to_string(link.to_pin) +
                                 " has multiple links";
            return false;
        }
    }
    std::vector<const MaterialNode*> order;
    std::string order_error;
    if (!collectOrder(material, &order, &order_error)) {
        if (error) *error = order_error;
        return false;
    }
    return true;
}

std::string generateMaterialPixelShader(const MaterialAsset& material, std::string* error) {
    if (error) error->clear();
    if (!validateMaterialGraph(material, error)) return std::string();
    std::string emit_error;
    std::string source = emitShader(material, false, &emit_error);
    if (source.empty() && error) *error = emit_error.empty() ? "failed to generate material shader" : emit_error;
    return source;
}

std::string generateMaterialPreviewPixelShader(const MaterialAsset& material, std::string* error) {
    if (error) error->clear();
    if (!validateMaterialGraph(material, error)) return std::string();
    std::string emit_error;
    std::string source = emitShader(material, false, &emit_error, true);
    if (source.empty() && error) *error = emit_error.empty() ? "failed to generate preview material shader" : emit_error;
    return source;
}

std::string generateMaterialShadowShader(const MaterialAsset& material, const std::string& cutoff_param,
                                         std::string* error) {
    (void)cutoff_param;
    if (error) error->clear();
    if (!validateMaterialGraph(material, error)) return std::string();
    std::string emit_error;
    std::string source = emitShader(material, true, &emit_error);
    if (source.empty() && error) *error = emit_error.empty() ? "failed to generate shadow shader" : emit_error;
    return source;
}

std::string generateTerrainMaterialPixelShader(const std::vector<const MaterialAsset*>& layers, std::string* error) {
    if (error) error->clear();
    if (layers.empty() || !layers[0]) {
        if (error) *error = "terrain material set is empty";
        return std::string();
    }
    std::string emit_error;
    std::string source = emitTerrainBlendShader(layers, &emit_error);
    if (source.empty() && error) *error = emit_error.empty() ? "failed to generate terrain blend shader" : emit_error;
    return source;
}

}  // namespace core
}  // namespace cec
