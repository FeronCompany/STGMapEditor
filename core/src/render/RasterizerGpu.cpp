// D3D11 光栅化后端：把三角形/线段交给显卡绘制，CPU 软光栅保留作回退。
// 仅供 Rasterizer 内部使用（见 Rasterizer.h 的前置声明）。

#include "render/Rasterizer.h"

#define NOMINMAX
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "concurrency/TaskPool.h"
#include "diagnostics/Log.h"
#include "GpuProfiler.h"

namespace cec {
namespace core {
namespace detail_rasterizergpu {

struct MeshVertex {
    float pos[3];
    float nrm[3];
    float col[3];
};
struct LineVertex {
    float pos[3];
    float col[4];
    float offs[2];
};
struct InstanceVertex {
    float model[16];   // row-major model matrix (4 rows)
    float normal[12];  // row-major normal matrix upper 3x3, padded to 3 rows of 4
    float color[4];    // rgb + alpha
    float draw[4];     // x=specular y=shininess
};
struct GpuLight {
    float pos_radius[4];
    float color_intensity[4];
    float dir_type[4];  // xyz = 传播方向，w = 类型（0 点 / 1 圆锥 / 2 定向）
    float params[4];    // x = 圆锥半角（弧度），y = 衰减指数
};
struct TileHeader {
    unsigned int offset;
    unsigned int count;
};
constexpr int kLightTileSize = 64;
constexpr int kMaxGpuLights = 4096;

const char* kShader = R"(
cbuffer Frame : register(b0)
{
    row_major float4x4 g_viewProj;
    float4 g_eye; float4 g_sunDir; float4 g_sunColor;
    float4 g_ambSky; float4 g_ambGround; float4 g_fogColor; float4 g_fogParams;
    float4 g_ovOrigin; float4 g_ovDim;
    float4 g_skyZenith; float4 g_skyHorizon; float4 g_skyGround; float4 g_screen;
    float4 g_hiColor;
    float4 g_tileParams; // x=列数 y=行数 z=瓦片像素尺寸
    row_major float4x4 g_shadowVP;
    float4 g_shadowParams; // x=1/尺寸 y=每纹素的归一化深度 z=尺寸 w=启用
    row_major float4x4 g_localShadowVP[4];
    float4 g_localShadowBias;
    float4 g_localShadowGrad[4][3]; // 局部定向光阴影接收面深度梯度基
    row_major float4x4 g_shadowNearVP;
    float4 g_shadowNearParams;
    row_major float4x4 g_shadowGroundVP;
    float4 g_shadowGroundParams;
    float4 g_camRight;   // xyz=相机右向量, w=tanHalfFovY
    float4 g_camUp;      // xyz=相机上向量, w=aspect
    float4 g_camFwd;     // xyz=相机前向量
    float4 g_sunDisc;    // rgb=太阳圆盘色, a=亮度
    float4 g_sunHalo;    // rgb=光晕色, a=光晕浓度
    float4 g_sunVisual;  // x=圆盘尺寸系数, y=光晕扩散系数, z=光芒强度
    float4 g_sunRays;    // x=光芒长度, y=光芒密度, z,w=保留
    float4 g_cloudColor; // rgb=云朵颜色（线性）, a=云层受光强度
    float4 g_cloudShape; // x=大小 y=密度 z=厚度 w=清晰度
};
cbuffer Shadow : register(b2)
{
    row_major float4x4 g_shadowPassVP;
};
cbuffer Draw : register(b1)
{
    float4 g_albedo;   // rgb,a
    float4 g_draw;     // x=高光 y=光泽 z=unlit w=顶点色
    float4 g_flags;    // x=覆盖层
};
struct GpuLight
{
    float4 posRadius;
    float4 colorIntensity;
    float4 dirKind;
    float4 params;
};
Texture2D g_ovTex : register(t0);
Texture2D<float> g_distTex : register(t1);
Texture2D<float> g_hiTex : register(t2);
StructuredBuffer<GpuLight> g_lights : register(t3);
StructuredBuffer<uint2> g_tileHeaders : register(t4);
StructuredBuffer<uint> g_tileIndices : register(t5);
Texture2D<float> g_shadowTex : register(t6);
Texture2DArray<float> g_localShadowTex : register(t7);
Texture2D<float> g_shadowNearTex : register(t8);
Texture2D<float> g_shadowGroundTex : register(t9);
SamplerState g_samp : register(s0);
SamplerComparisonState g_shadowSamp : register(s1);
SamplerComparisonState g_shadowSampPoint : register(s2);

// 16 点圆盘 PCF 核：各向同性分布，避免方格采样的折纸/块状感。
static const float2 kPcfDisk[16] = {
    float2(-0.94201624, -0.39906216), float2(0.94558609, -0.76890725),
    float2(-0.09418410, -0.92938870), float2(0.34495938, 0.29387760),
    float2(-0.91588581, 0.45771432),  float2(-0.81544232, -0.87912464),
    float2(-0.38277543, 0.27676845),  float2(0.97484398, 0.75648379),
    float2(0.44323325, -0.97511554),  float2(0.53742981, -0.47373420),
    float2(-0.26496911, -0.41893023), float2(0.79197514, 0.19090188),
    float2(-0.24188840, 0.99706507),  float2(-0.81409955, 0.91437590),
    float2(0.19984126, 0.78641367),   float2(0.14383161, -0.14100790)
};

float InterleavedGradientNoise(float2 p)
{
    return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}

float SunCascadeWeight(float3 ndc, float fade_start)
{
    if (ndc.z <= 0.0 || ndc.z >= 1.0) return 0.0;
    return 1.0 - smoothstep(fade_start, 0.98, max(abs(ndc.x), abs(ndc.y)));
}

// 正交投影的三个轴分别是光源右、上、前向；纹理 v 轴与上向相反。
float3 SunReceiverNormal(float3 normal, float4x4 vp)
{
    return float3(dot(normal, normalize(vp[0].xyz)), -dot(normal, normalize(vp[1].xyz)),
                  dot(normal, normalize(vp[2].xyz)));
}

float SampleSunShadowPCF(Texture2D<float> map, float3 ndc, float3 axis, float4 params)
{
    float incidence = max(abs(axis.z), 0.001);
    float2 grad = -axis.xy * (sign(axis.z) * params.y / incidence);
    // 斜射时沿深度变化方向收窄滤波核，限制跨越接触边缘的采样，保留垂直方向的平滑。
    float compression = 3.0 * (1.0 - smoothstep(0.08, 0.4, incidence));
    // 只补偿深度量化与光栅化误差，不平移接收点，避免斜射时投影与物体分离。
    float bias = max(1.0e-6, params.y * (0.06 + 0.012 / incidence));
    float2 p = (ndc.xy * float2(0.5, -0.5) + 0.5) * params.z;
    float2 start = floor(p - 0.5) - 1.0;
    float sum = 0.0;
    float weight_sum = 0.0;
    // 9 次 Gather 覆盖 6x6 纹素；按左下、右下、右上、左上分别计算接收面深度。
    [unroll]
    for (int y = 0; y < 3; ++y)
    {
        [unroll]
        for (int x = 0; x < 3; ++x)
        {
            float2 corner = start + float2(x, y) * 2.0;
            float4 depths = map.GatherRed(g_samp, corner * params.x);
            float4 dx = corner.x - p.x + float4(-0.5, 0.5, 0.5, -0.5);
            float4 dy = corner.y - p.y + float4(0.5, 0.5, -0.5, -0.5);
            float4 compare = ndc.z - bias + dx * grad.x + dy * grad.y;
            float4 along = dx * axis.x + dy * axis.y;
            float4 w = saturate(1.0 - (dx * dx + dy * dy + compression * along * along) / 9.0);
            w = w * w * w;
            sum += dot(w, step(compare, depths));
            weight_sum += dot(w, 1.0);
        }
    }
    return sum / weight_sum;
}

float SunShadow(float3 wpos, float3 normal, out float2 coverage)
{
    float3 near_ndc = mul(g_shadowNearVP, float4(wpos, 1.0)).xyz;
    float near_weight = g_shadowNearParams.w * SunCascadeWeight(near_ndc, 0.85);
    coverage = float2(0.0, near_weight);
    float shadow = 1.0;
    [branch]
    if (g_shadowParams.w > 0.5 && near_weight < 1.0)
    {
        float3 ndc = mul(g_shadowVP, float4(wpos, 1.0)).xyz;
        float weight = SunCascadeWeight(ndc, 0.88);
        coverage.x = weight * (1.0 - near_weight);
        if (weight > 0.0)
        {
            float3 axis = SunReceiverNormal(normal, g_shadowVP);
            float far_shadow = SampleSunShadowPCF(g_shadowTex, ndc, axis, g_shadowParams);
            shadow = lerp(1.0, far_shadow, weight);
        }
    }
    [branch]
    if (near_weight > 0.0)
    {
        float3 axis = SunReceiverNormal(normal, g_shadowNearVP);
        float near_shadow = SampleSunShadowPCF(g_shadowNearTex, near_ndc, axis, g_shadowNearParams);
        shadow = lerp(shadow, near_shadow, near_weight);
    }
    return shadow;
}

// 低视角下，一个屏幕像素可能跨过多行地面纹素。沿屏幕像素的两个投影方向分布采样。
float SampleGroundFootprint(float3 ndc, float3 axis, float2 pixel_x, float2 pixel_y)
{
    float4 params = g_shadowGroundParams;
    float2 p = (ndc.xy * float2(0.5, -0.5) + 0.5) * params.z;
    float2 grad = -axis.xy * (params.y / axis.z);
    float bias = max(1.0e-6, params.y * (0.06 + 0.012 / abs(axis.z)));
    // 旋转 3x3 核，让九个采样点沿水平和垂直方向均匀错开。
    float2 u = (3.0 * pixel_x + pixel_y) * 0.2;
    float2 v = (3.0 * pixel_y - pixel_x) * 0.2;
    float sum = 0.0;
    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            float2 tap = p + x * u + y * v;
            float2 corner = floor(tap + 0.5);
            float4 depths = g_shadowGroundTex.GatherRed(g_samp, corner * params.x);
            float4 dx = corner.x - p.x + float4(-0.5, 0.5, 0.5, -0.5);
            float4 dy = corner.y - p.y + float4(0.5, 0.5, -0.5, -0.5);
            float4 lit = step(ndc.z - bias + dx * grad.x + dy * grad.y, depths);
            float2 f = tap - corner + 0.5;
            sum += lerp(lerp(lit.w, lit.z, f.x), lerp(lit.x, lit.y, f.x), f.y);
        }
    }
    return sum / 9.0;
}

float ReceiverSunShadow(float3 wpos, float3 normal, out float4 coverage)
{
    coverage = 0.0;
    float weight = 0.0;
    float ground = 1.0;
    [branch]
    if (g_flags.z > 0.5 && g_shadowGroundParams.w > 0.5)
    {
        float3 ndc = mul(g_shadowGroundVP, float4(wpos, 1.0)).xyz;
        float2 to_texels = float2(0.5, -0.5) * g_shadowGroundParams.z;
        float2 pixel_x = ddx(ndc.xy) * to_texels;
        float2 pixel_y = ddy(ndc.xy) * to_texels;
        // 斜投影的两个纹理轴为 X、-Z，深度沿 -Y 增长。用逆转置法线补偿斜坡上的深度差。
        float along = dot(normal, g_sunDir.xyz) / g_sunDir.y;
        weight = SunCascadeWeight(ndc, 0.78) * smoothstep(0.05, 0.25, abs(along));
        [branch]
        if (weight > 0.0)
        {
            float3 axis = normalize(float3(normal.x, -normal.z, -along));
            float span = max(length(pixel_x), length(pixel_y));
            float blend = smoothstep(1.5, 2.5, span);
            coverage.w = blend * weight;
            [branch]
            if (blend < 1.0)
                ground = SampleSunShadowPCF(g_shadowGroundTex, ndc, axis, g_shadowGroundParams);
            [branch]
            if (blend > 0.0)
            {
                float scale = min(1.0, 0.008 * g_shadowGroundParams.z / span);
                float filtered = SampleGroundFootprint(ndc, axis, pixel_x * scale, pixel_y * scale);
                ground = lerp(ground, filtered, blend);
            }
        }
    }
    coverage.z = weight;
    [branch]
    if (weight < 1.0)
    {
        float2 cascades;
        float base = SunShadow(wpos, normal, cascades);
        coverage.xy = cascades * (1.0 - weight);
        return lerp(base, ground, weight);
    }
    return ground;
}

float SampleLocalShadowPCF(float2 suv, float layer, float compare, float radius)
{
    float sum = 0.0;
    [unroll]
    for (int k = 0; k < 16; ++k)
    {
        sum += g_localShadowTex.SampleCmpLevelZero(g_shadowSamp, float3(suv + kPcfDisk[k] * radius, layer), compare);
    }
    return sum / 16.0;
}

// 点/聚光等透视局部阴影：确定性 tent 加权采样，滤波支撑严格控制在 1 纹素，
// 避免大核在物体迎光一侧脚下产生多出的接触阴影渗漏。
float SampleLocalPerspectiveShadowPCF(float2 suv, float layer, float compare, float filter_width)
{
    const float texel_size = 1.0 / 1024.0;
    float2 p = suv * 1024.0;
    float2 start = floor(p - filter_width - 0.5);
    float sum = 0.0;
    float weight_sum = 0.0;
    [unroll]
    for (int oy = 0; oy < 4; ++oy)
    {
        [unroll]
        for (int ox = 0; ox < 4; ++ox)
        {
            float2 center = start + float2(ox, oy) + 0.5;
            float2 dd = abs(center - p);
            if (dd.x >= filter_width || dd.y >= filter_width) continue;
            float w = (1.0 - dd.x / filter_width) * (1.0 - dd.y / filter_width);
            float2 texel_uv = center * texel_size;
            sum += g_localShadowTex.SampleCmpLevelZero(g_shadowSampPoint, float3(texel_uv, layer), compare) * w;
            weight_sum += w;
        }
    }
    return sum / max(weight_sum, 1e-4);
}

// 局部定向光源阴影：与太阳阴影一致做逐纹素接收面深度梯度补偿的确定性加权滤波。
float SampleLocalDirectionalShadowPCF(float2 suv, float layer, float depth, float3 normal, int slot,
                                      float filter_width, float base_bias)
{
    float3 q = float3(dot(g_localShadowGrad[slot][0].xyz, normal), dot(g_localShadowGrad[slot][1].xyz, normal),
                      dot(g_localShadowGrad[slot][2].xyz, normal));
    float qz = (abs(q.z) > 1e-6) ? q.z : (q.z < 0.0 ? -1e-6 : 1e-6);
    float2 grad = float2(-q.x / qz, -q.y / qz);
    float glen = length(grad);
    if (glen > 18.0) grad *= 18.0 / glen;
    const float texel_size = 1.0 / 1024.0;
    float2 p = suv * 1024.0;
    float2 start = floor(p - filter_width - 0.5);
    float sum = 0.0;
    float weight_sum = 0.0;
    [unroll]
    for (int oy = 0; oy < 4; ++oy)
    {
        [unroll]
        for (int ox = 0; ox < 4; ++ox)
)"
R"(        {
            float2 center = start + float2(ox, oy) + 0.5;
            float2 dd = abs(center - p);
            if (dd.x >= filter_width || dd.y >= filter_width) continue;
            float w = (1.0 - dd.x / filter_width) * (1.0 - dd.y / filter_width);
            float2 texel_uv = center * texel_size;
            float2 dclip = float2((texel_uv.x - suv.x) * 2.0, -(texel_uv.y - suv.y) * 2.0);
            float compare = depth + dot(grad, dclip) - base_bias;
            sum += g_localShadowTex.SampleCmpLevelZero(g_shadowSampPoint, float3(texel_uv, layer), compare) * w;
            weight_sum += w;
        }
    }
    return sum / max(weight_sum, 1e-4);
}

struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float3 col : COLOR; };
struct VSOut { float4 pos : SV_POSITION; float3 wpos : TEXCOORD0; float3 nrm : TEXCOORD1; float3 col : TEXCOORD2; float4 instColor : TEXCOORD3; float4 instDraw : TEXCOORD4; };

VSOut VS_Mesh(VSIn v)
{
    VSOut o;
    o.pos = mul(g_viewProj, float4(v.pos, 1.0));
    o.wpos = v.pos; o.nrm = v.nrm; o.col = v.col;
    o.instColor = float4(0.0, 0.0, 0.0, 0.0);
    o.instDraw = float4(0.0, 0.0, 0.0, 0.0);
    return o;
}

struct VSInstIn
{
    float3 pos : POSITION;
    float3 nrm : NORMAL;
    float3 col : COLOR;
    float4 m0 : INST_ROW0;
    float4 m1 : INST_ROW1;
    float4 m2 : INST_ROW2;
    float4 m3 : INST_ROW3;
    float4 n0 : INST_NRM0;
    float4 n1 : INST_NRM1;
    float4 n2 : INST_NRM2;
    float4 instColor : INST_COLOR;
    float4 instDraw : INST_DRAW;
};

VSOut VS_MeshInstanced(VSInstIn v)
{
    VSOut o;
    row_major float4x4 model = float4x4(v.m0, v.m1, v.m2, v.m3);
    float4 wp = mul(model, float4(v.pos, 1.0));
    o.pos = mul(g_viewProj, wp);
    o.wpos = wp.xyz;
    row_major float3x3 nm = float3x3(v.n0.xyz, v.n1.xyz, v.n2.xyz);
    o.nrm = mul(nm, v.nrm);
    o.col = v.col;
    o.instColor = v.instColor;
    o.instDraw = v.instDraw;
    return o;
}

float4 VS_Shadow(float3 pos : POSITION) : SV_POSITION
{
    return mul(g_shadowPassVP, float4(pos, 1.0));
}

struct VSShadowInstIn
{
    float3 pos : POSITION;
    float4 m0 : INST_ROW0;
    float4 m1 : INST_ROW1;
    float4 m2 : INST_ROW2;
    float4 m3 : INST_ROW3;
};

float4 VS_ShadowInstanced(VSShadowInstIn v) : SV_POSITION
{
    row_major float4x4 model = float4x4(v.m0, v.m1, v.m2, v.m3);
    float4 wp = mul(model, float4(v.pos, 1.0));
    return mul(g_shadowPassVP, wp);
}

float3 toneMap(float3 c)
{
    c = saturate((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14));
    return sqrt(c);
}

float TexelsPerPixel(float3 pos, float4x4 vp, float size)
{
    float2 p = mul(vp, float4(pos, 1.0)).xy * (size * 0.5);
    return max(length(ddx(p)), length(ddy(p)));
}

float3 ShadowDiagnostic(int mode, float4 coverage, float3 pos, float3 normal)
{
    if (mode == 6) return coverage.xyz;
    float total = dot(coverage.xyz, 1.0);
    if (mode == 7)
    {
        float3 density = float3(TexelsPerPixel(pos, g_shadowVP, g_shadowParams.z),
                                TexelsPerPixel(pos, g_shadowNearVP, g_shadowNearParams.z),
                                TexelsPerPixel(pos, g_shadowGroundVP, g_shadowGroundParams.z));
        float scale = clamp(log2(max(dot(coverage.xyz, density), 0.001)), -1.0, 1.0);
        return float3(saturate(-scale), 1.0 - abs(scale), saturate(scale)) * total;
    }
    if (mode == 8)
    {
        float incidence = max(abs(dot(normal, g_sunDir.xyz)), 0.001);
        float along = incidence / max(abs(g_sunDir.y), 0.001);
        float ground_incidence = along / length(float3(normal.xz, along));
        float3 angle = float3(incidence, incidence, ground_incidence);
        float3 units = float3(g_shadowParams.y, g_shadowNearParams.y, g_shadowGroundParams.y);
        float3 bias = max(1.0e-6 / max(units, 1.0e-9), 0.06 + 0.012 / angle);
        return dot(bias, coverage.xyz).xxx;
    }
    return float3(0.0, 0.8, 1.0) * (total - coverage.w) + float3(1.0, 0.45, 0.0) * coverage.w;
}

float4 PS_Mesh(VSOut i) : SV_Target
{
    const int mode = (int)g_fogParams.y;
    const bool inst = g_flags.y > 0.5;
    float3 albedo = inst ? i.instColor.rgb : ((g_draw.w > 0.5) ? i.col : g_albedo.rgb);
    const float specularStrength = inst ? i.instDraw.x : g_draw.x;
    const float shininess = inst ? i.instDraw.y : g_draw.y;
    const float alpha = inst ? i.instColor.a : g_albedo.a;
    float3 n_raw = normalize(i.nrm);
    float3 n = n_raw;
    float3 eyeDelta = g_eye.xyz - i.wpos;
    if (dot(n, eyeDelta) < 0.0) n = -n;
    float dist = max(length(eyeDelta), 1e-4);

    if (g_flags.x > 0.5)
    {
        float2 uv = (i.wpos.xz - g_ovOrigin.xy) / g_ovOrigin.zw;
        float4 ov = g_ovTex.Sample(g_samp, uv);
        float d = g_distTex.Sample(g_samp, uv);
        float insideW = saturate(d * 2.0);
        float slope = max(0.30, abs(n.y));
        float t = saturate((max(d, 0.0) / slope) / max(1e-3, g_ovDim.z));
        float bandW = 1.0 - smoothstep(0.0, 1.0, t);
        float edgeCov = ov.a + bandW * (1.0 - ov.a);
        float k = edgeCov * insideW * bandW * g_ovDim.w;
        if (k > 0.002 && ov.a > 0.002)
        {
            float3 tint = ov.rgb / ov.a;
            albedo = lerp(albedo, tint, k);
        }
        float hi = g_hiTex.Sample(g_samp, uv);
        if (hi > 0.002)
        {
            float h = saturate(hi) * 0.55;
            float3 lit = min(albedo * 1.45 + g_hiColor.rgb * 0.12, float3(1.0, 1.0, 1.0));
            albedo = lerp(albedo, lit, h);
        }
    }

    float3 rgb = albedo;
    const float unlitFlag = inst ? i.instDraw.z : g_draw.z;
    if (unlitFlag < 0.5)
    {
        float3 lighting = lerp(g_ambGround.rgb, g_ambSky.rgb, n.y * 0.5 + 0.5);
        float rawNdl = dot(n, -g_sunDir.xyz);
        // 曲面上的直射光在切线前平滑归零，不改变投射阴影的可见度或地形的包裹光照。
        float normal_change = length(fwidth(n_raw));
        float curved = inst ? smoothstep(1e-6, 1e-5, normal_change) : 0.0;
        float terminator = lerp(1.0, smoothstep(0.0, 0.35, rawNdl), curved);
        float ndl = saturate((rawNdl + 0.25) / 1.25) * terminator;
        // 接收面梯度只取决于实际三角面，平滑法线只参与光照。
        float3 shadow_plane = cross(ddy(i.wpos), ddx(i.wpos));
        float shadow_plane_len = length(shadow_plane);
        float3 shadow_n = (shadow_plane_len > 1e-8) ? shadow_plane / shadow_plane_len : n;
        float4 coverage;
        float shadow = ReceiverSunShadow(i.wpos, shadow_n, coverage);
        if (mode == 1) return float4(sqrt(saturate(albedo)), 1.0);
        if (mode == 3) return float4(n_raw * 0.5 + 0.5, 1.0);
        if (mode == 4) return float4(saturate(dot(-eyeDelta, g_camFwd.xyz) / 500.0).xxx, 1.0);
        if (mode == 5) return float4(shadow.xxx, 1.0);
        if (mode >= 6 && mode <= 9) return float4(ShadowDiagnostic(mode, coverage, i.wpos, shadow_n), 1.0);
        lighting += g_sunColor.rgb * (g_sunDir.w * ndl * shadow);
        float spec = 0.0;
        if (specularStrength > 0.0 && rawNdl > 0.0)
        {
            float3 h = normalize(-g_sunDir.xyz + eyeDelta / dist);
            spec += pow(saturate(dot(n, h)), shininess) * specularStrength * g_sunDir.w * terminator * shadow;
        }
        uint2 tileCoord = uint2(
            min((uint)(i.pos.x / g_tileParams.z), (uint)g_tileParams.x - 1),
            min((uint)(i.pos.y / g_tileParams.z), (uint)g_tileParams.y - 1));
        uint tileIndex = tileCoord.y * (uint)g_tileParams.x + tileCoord.x;
        uint2 tileHeader = g_tileHeaders[tileIndex];
        for (uint k = 0; k < tileHeader.y; ++k)
        {
            uint li = g_tileIndices[tileHeader.x + k];
            GpuLight lt = g_lights[li];
            float4 lpInfo = lt.posRadius;
            float3 lp = lpInfo.xyz;
            float radius = lpInfo.w;
            float4 lc = lt.colorIntensity;
            float3 delta = lp - i.wpos;
            float d2 = dot(delta, delta);
            float atten = max(lt.params.y, 0.05);
            float kind = lt.dirKind.w;
            float falloff = 0.0;
            float3 lDir = float3(0.0, 1.0, 0.0);
)"
R"(            float factor = 1.0;
            if (kind > 1.5)
            {
                float3 emitDir = normalize(lt.dirKind.xyz);
                float capR = max(lt.params.z, 0.001);
                float axisLen = max(radius - capR, 0.0);
                float proj = clamp(dot(i.wpos - lp, emitDir), 0.0, axisLen);
                float3 closest = lp + emitDir * proj;
                float capDist = length(i.wpos - closest);
                if (capDist >= capR) continue;
                falloff = pow(saturate(1.0 - capDist / capR), atten);
                lDir = -emitDir;
            }
            else
            {
                if (d2 > radius * radius || d2 < 1e-10) continue;
                float dl = sqrt(d2);
                falloff = pow(saturate(1.0 - dl / radius), atten);
                lDir = delta / dl;
                if (kind > 0.5)
                {
                    float3 emitDir = normalize(lt.dirKind.xyz);
                    float cutoff = cos(lt.params.x);
                    float inner = cos(lt.params.x * 0.75);
                    factor = smoothstep(cutoff, inner, dot(-lDir, emitDir));
                    if (factor <= 0.001) continue;
                }
            }
            float localShadow = 1.0;
            float rawLocalNdl = dot(n, lDir);
            float localNdl = saturate((rawLocalNdl + 0.25) / 1.25);
            float localSlope = 1.0 + 3.0 * (1.0 - saturate(rawLocalNdl));
            float3 shadowWpos = i.wpos + n * 0.02;
            float shadowSlotVal = lt.params.w;
            if (shadowSlotVal > 0.5)
            {
                int sslot = (int)(shadowSlotVal - 0.5);
                if (kind < 0.5)
                {
                    float3 rel = shadowWpos - lp;
                    float ax = abs(rel.x), ay = abs(rel.y), az = abs(rel.z);
                    float vx, vy, distAxis;
                    int face;
                    if (ax >= ay && ax >= az)
                    {
                        distAxis = ax;
                        if (rel.x >= 0.0) { face = 0; vx = rel.z / ax; }
                        else { face = 1; vx = -rel.z / ax; }
                        vy = rel.y / ax;
                    }
                    else if (ay >= az)
                    {
                        distAxis = ay;
                        if (rel.y >= 0.0) { face = 2; vx = rel.x / ay; vy = rel.z / ay; }
                        else { face = 3; vx = -rel.x / ay; vy = rel.z / ay; }
                    }
                    else
                    {
                        distAxis = az;
                        if (rel.z >= 0.0) { face = 4; vx = -rel.x / az; vy = rel.y / az; }
                        else { face = 5; vx = rel.x / az; vy = rel.y / az; }
                    }
                    float farZ = max(radius, 1.0);
                    float nearZ = 0.5;
                    float projZ = (farZ / (farZ - nearZ)) * (1.0 - nearZ / max(distAxis, nearZ));
                    float linD = nearZ / max(1.0 - projZ * (farZ - nearZ) / farZ, 1e-4);
                    float localBias =
                        (farZ / (farZ - nearZ)) * nearZ * 0.02 * localSlope / max(linD * linD, 1e-4);
                    float2 suv = float2(vx * 0.5 + 0.5, 0.5 - vy * 0.5);
                    float layer = (float)(sslot * 7 + face);
                    localShadow = SampleLocalPerspectiveShadowPCF(suv, layer, projZ - localBias, 1.0);
                }
                else
                {
                    float4 lclip = mul(g_localShadowVP[sslot], float4(shadowWpos, 1.0));
                    if (lclip.w > 1e-5)
                    {
                        float3 lndc = lclip.xyz / lclip.w;
                        if (lndc.x > -1.0 && lndc.x < 1.0 && lndc.y > -1.0 && lndc.y < 1.0 &&
                            lndc.z > 0.0 && lndc.z < 1.0)
                        {
                            float2 suv = float2(lndc.x * 0.5 + 0.5, 0.5 - lndc.y * 0.5);
                            float layer = (float)(sslot * 7 + 6);
                            if (kind > 1.5)
                            {
                                float ndl_clamped = saturate(rawLocalNdl);
                                float filter_width = 1.0;
                                float local_bias = (0.35 / 1024.0) + (0.15 / 1024.0) * (1.0 - ndl_clamped);
                                localShadow = SampleLocalDirectionalShadowPCF(suv, layer, lndc.z, shadow_n, sslot,
                                                                              filter_width, local_bias);
                            }
                            else
                            {
                                float farZ = max(radius, 1.0);
                                float nearZ = 0.5;
                                float linD = nearZ / max(1.0 - lndc.z * (farZ - nearZ) / farZ, 1e-4);
                                float localBias = (farZ / (farZ - nearZ)) * nearZ * 0.02 * localSlope /
                                                  max(linD * linD, 1e-4);
                                localShadow =
                                    SampleLocalPerspectiveShadowPCF(suv, layer, lndc.z - localBias, 1.0);
                            }
                        }
                    }
                }
            }
            if (mode == 10 && (int)li == (int)g_fogParams.z && falloff * factor > 0.0 && shadowSlotVal > 0.5)
                return float4(localShadow.xxx, 1.0);
            float weight = lc.w * falloff * factor * localShadow;
            lighting += lc.rgb * (weight * localNdl);
            if (specularStrength > 0.0)
            {
                float3 h = normalize(lDir + eyeDelta / dist);
                spec += pow(saturate(dot(n, h)), shininess) * specularStrength * weight;
            }
        }
        if (mode == 2) return float4(toneMap(lighting * 0.5), 1.0);
        if (mode == 10) return float4(0.12, 0.16, 0.24, 1.0);
        if (mode == 11) return float4(saturate(tileHeader.y / 16.0).xx, 0.0, 1.0);
        rgb = albedo * lighting + spec;
        float fogX = dist * g_fogParams.x * 1.13;
        rgb = lerp(rgb, g_fogColor.rgb, min(fogX / (1.0 + fogX), 0.85));
    }
    float3 col = toneMap(rgb);
    // 轻微抖动消除 8 位输出在光滑曲面渐变上的条带。
    float dither = (frac(52.9829189 * frac(dot(i.pos.xy, float2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    return float4(saturate(col + dither), alpha);
}

float CloudHash(float2 p)
{
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}
float CloudValueNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = CloudHash(i);
    float b = CloudHash(i + float2(1.0, 0.0));
    float c = CloudHash(i + float2(0.0, 1.0));
    float d = CloudHash(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}
float CloudFbm(float2 p, int octaves, float detailFade)
{
    float sum = 0.0;
    float amp = 0.5;
    float norm = 0.0;
    for (int i = 0; i < octaves; ++i)
    {
        float weight = (i < 2) ? 1.0 : detailFade;
        sum += CloudValueNoise(p) * amp * weight;
        norm += amp * weight;
        p = float2(p.x * 1.62 - p.y * 1.21 + 17.3, p.x * 1.21 + p.y * 1.62 + 9.1);
        amp *= 0.5;
    }
    return sum / max(norm, 1e-4);
}
float CloudField(float2 p, float detailFade)
{
    float2 warp = float2(CloudFbm(p * 0.55 + float2(3.1, 7.7), 2, 1.0),
                         CloudFbm(p * 0.55 + float2(11.3, 2.4), 2, 1.0)) - 0.5;
    return CloudFbm(p + warp * 0.9, 5, detailFade);
}

struct LineIn { float3 pos : POSITION; float4 col : COLOR; float2 offs : TEXCOORD0; };
struct LineOut { float4 pos : SV_POSITION; float4 col : COLOR; };
struct SkyOut { float4 pos : SV_POSITION; };
SkyOut VS_Sky(uint id : SV_VertexID)
{
    SkyOut o;
    float2 p = float2((id == 1) ? 3.0 : -1.0, (id == 2) ? 3.0 : -1.0);
    o.pos = float4(p, 0.0, 1.0);
    return o;
}
)"
R"(float4 PS_Sky(SkyOut i) : SV_Target
{
    float2 uv = i.pos.xy / float2(max(1.0, g_screen.y), max(1.0, g_screen.x));
    int mode = (int)g_fogParams.y;
    if (mode != 0)
    {
        float depth = 0.0;
        if (mode == 12 && g_shadowParams.w > 0.5)
            depth = g_shadowTex.Load(int3(uv * g_shadowParams.z, 0));
        if (mode == 13 && g_shadowNearParams.w > 0.5)
            depth = g_shadowNearTex.Load(int3(uv * g_shadowNearParams.z, 0));
        if (mode == 14 && g_shadowGroundParams.w > 0.5)
            depth = g_shadowGroundTex.Load(int3(uv * g_shadowGroundParams.z, 0));
        if (mode == 15 && g_fogParams.z >= 0.0)
        {
            float2 grid = g_fogParams.w > 0.5 ? float2(3, 2) : float2(1, 1);
            float2 cell = floor(uv * grid);
            int face = g_fogParams.w > 0.5 ? (int)(cell.y * 3 + cell.x) : 6;
            int layer = (int)g_fogParams.z * 7 + face;
            depth = g_localShadowTex.Load(int4(frac(uv * grid) * 1024.0, layer, 0));
        }
        return float4(depth.xxx, 1.0);
    }
    // 太阳圆盘与散射光晕：按相机方向与太阳方向的夹角绘制。
    float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float tanHalf = g_camRight.w;
    float3 ray = normalize(g_camFwd.xyz + g_camRight.xyz * (ndc.x * tanHalf * g_camUp.w) +
                           g_camUp.xyz * (ndc.y * tanHalf));

    // 天穹渐变：由视线仰角决定天顶 / 地平线 / 地面色，抬头低头都能感到球面天空与地平线。
    float3 c;
    if (ray.y >= 0.0)
    {
        c = lerp(g_skyHorizon.rgb, g_skyZenith.rgb, smoothstep(0.0, 0.42, ray.y));
    }
    else
    {
        c = lerp(g_skyHorizon.rgb, g_skyGround.rgb, smoothstep(0.0, 0.28, -ray.y));
    }
    c += g_skyHorizon.rgb * (0.08 * (1.0 - smoothstep(0.0, 0.16, abs(ray.y))));

    float3 toSun = -normalize(g_sunDir.xyz);
    float ang = acos(clamp(dot(ray, toSun), -1.0, 1.0));
    float discAng = 0.022 * max(0.05, g_sunVisual.x);
    float haloSigma = max(1e-4, 0.09 * max(0.05, g_sunVisual.y));
    float haloCore = max(1e-4, haloSigma * 0.28);

    // 光芒：绕太阳方向取方位角，用多个谐波叠加出不规则放射光芒；
    // 圆盘保持正圆，光芒靠近太阳处模糊柔和、向外逐渐过渡为清晰的细光芒。
    float rayAmount = clamp(g_sunVisual.z, 0.0, 1.0);
    float rayLen = clamp(g_sunRays.x, 0.0, 1.0);
    float rayDens = clamp(g_sunRays.y, 0.0, 1.0);
    float rayLenFactor = sqrt(rayLen);
    float raySigma = 0.03 + 0.22 * rayLen;
    float rayExp = 1.2 + 3.0 * rayDens;
    float rayFreq = 5.0 + 10.0 * rayDens;
    float blurRange = max(0.02, (discAng * 1.8 + 0.10 * rayLen) * (1.0 + 1.0 * rayAmount));
    float baseBlur = 0.32 + 0.58 * rayAmount;
    float3 refUp = (abs(toSun.y) < 0.99) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 sunU = normalize(cross(refUp, toSun));
    float3 sunV = cross(toSun, sunU);
    float az = atan2(dot(ray, sunV), dot(ray, sunU));
    float spikes = 0.55 * cos(az * rayFreq) + 0.30 * cos(az * (rayFreq * 1.6 + 2.0) + 1.7) +
                   0.15 * cos(az * (rayFreq * 2.4 + 1.0) + 0.4);
    spikes = clamp(spikes, 0.0, 1.0);
    // 正圆太阳：边缘更柔化（宽过渡），并且更亮。
    float disc = 1.0 - smoothstep(discAng * 0.68, discAng * 1.10, ang);
    // 近太阳处模糊：混合（平滑宽轮廓）与（清晰细光芒）；强度越高越偏向柔化轮廓。
    float rayD = max(0.0, ang - discAng);
    float nearBlur = saturate(1.0 - rayD / blurRange);
    float sharp = pow(spikes, rayExp);
    float soft = 0.30 + 0.55 * spikes;
    float blurMix = saturate(max(nearBlur, baseBlur));
    float rayProfile = lerp(sharp, soft, blurMix);
    float rayFalloff = rayProfile * exp(-rayD / max(1e-4, raySigma)) *
                       smoothstep(discAng * 0.72, discAng * 1.12, ang);
    float rayTerm = rayFalloff * rayAmount * rayLenFactor;

    float glow = exp(-ang / haloSigma) * g_sunHalo.a * 0.9;
    float core = exp(-ang / haloCore) * g_sunHalo.a * 1.5;
    float skyMask = smoothstep(-0.03, 0.03, ray.y) * saturate((toSun.y + 0.02) / 0.08);
    float3 sun = g_sunDisc.rgb * (disc * 6.5 + core * 1.2 + rayTerm * 1.6) +
                 g_sunHalo.rgb * (glow + rayTerm * g_sunHalo.a * 2.4);
    c += sun * (skyMask * g_sunDisc.a);

    // 云层：放在天穹的球壳上（等效行星半径 + 云层高度），用视线与球壳求交：
    // 云会沿着穹顶弯曲并在远处汇聚到地平线，形成大天穹与地平线的纵深；再用域扭曲 fbm 噪声生成云形，
    // 按太阳方向估算自遮挡明暗、厚度不透明度，以及地平线附近的雾化过渡。
    float cloudDensity = clamp(g_cloudShape.y, 0.0, 1.0);
    if (cloudDensity > 0.001 && ray.y > -0.002)
    {
        const float planetRadius = 12000.0;
        const float cloudAltitude = 2600.0;
        float3 eye3 = float3(g_eye.x, g_eye.y, g_eye.z);
        float3 sphereO = eye3 + float3(0.0, planetRadius, 0.0);
        float shellRadius = planetRadius + cloudAltitude;
        float b = dot(sphereO, ray);
        float q = dot(sphereO, sphereO) - shellRadius * shellRadius;
        float disc = b * b - q;
        if (disc > 0.0)
        {
            float tHit = -b + sqrt(disc);
            if (tHit > 1.0)
            {
                float cloudSize = clamp(g_cloudShape.x, 0.15, 4.0);
                float cloudThick = clamp(g_cloudShape.z, 0.0, 1.0);
                float cloudClarity = clamp(g_cloudShape.w, 0.0, 1.0);
                float3 hit = eye3 + ray * tHit;
                float2 p = hit.xz / (400.0 * cloudSize);
                float detailFade = saturate(ray.y * 8.0);
                float field = CloudField(p, detailFade);
                float threshold = lerp(0.80, 0.32, cloudDensity);
                float softness = lerp(0.24, 0.035, cloudClarity) * lerp(1.30, 0.85, cloudThick);
                float d = smoothstep(threshold - softness, threshold + softness, field);
                if (d > 0.001)
                {
                    float2 sunXZ = toSun.xz;
                    float sunXZLen = length(sunXZ);
                    sunXZ = sunXZLen > 1e-4 ? sunXZ / sunXZLen : float2(0.0, 0.0);
                    float litField = CloudFbm(p + sunXZ * 0.16, 3, detailFade);
                    float litCover = smoothstep(threshold - softness, threshold + softness, litField);
                    float selfShadow = exp(-litCover * (0.9 + 2.6 * cloudThick));
                    float depthTerm = smoothstep(0.0, 1.0, (field - threshold) / max(softness * 2.0 + 0.35, 1e-4));
                    float ambientFactor = 1.0 - 0.34 * depthTerm * cloudThick;
                    float sunElev = saturate(toSun.y * 1.4 + 0.08);
                    float3 skyAmbient = lerp(g_skyHorizon.rgb, g_skyZenith.rgb, 0.55) * 0.58 + 0.02;
                    float3 direct = g_sunDisc.rgb * (g_cloudColor.a * 0.62 * sunElev * (0.25 + 0.75 * selfShadow));
                    float3 cloudCol = g_cloudColor.rgb * (skyAmbient * ambientFactor + direct);
                    float forwardScatter = pow(saturate(dot(ray, toSun)), 10.0);
                    cloudCol += g_sunDisc.rgb * (forwardScatter * g_sunDisc.a * (0.5 + 0.8 * (1.0 - d)));
                    float alpha = 1.0 - exp(-d * (0.7 + 3.8 * cloudThick));
                    alpha *= smoothstep(0.0, 0.045, ray.y);
                    float haze = 1.0 - smoothstep(0.0, 0.32, ray.y);
                    cloudCol = lerp(cloudCol, g_skyHorizon.rgb, haze * 0.85);
                    c = lerp(c, cloudCol, alpha);
                }
            }
        }
    }

    return float4(toneMap(c), 1.0);
}

LineOut VS_Line(LineIn v)
{
    LineOut o;
    float4 clip = mul(g_viewProj, float4(v.pos, 1.0));
    clip.xy += v.offs * clip.w;
    o.pos = clip;
    o.col = v.col;
    return o;
}
float4 PS_Line(LineOut i) : SV_Target { return i.col; }
)";

template <typename T>
void release(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

constexpr int kShadowMapSize = 2048;  // 远景全局级联（覆盖整张地形），近景级联单独 4096
constexpr int kShadowMapFallbackSize = 1024;
constexpr int kNearShadowSize = 4096;
constexpr int kLocalShadowSize = 1024;
constexpr int kLocalShadowLayersPerSlot = 7;
constexpr int kLocalShadowLayerCount = kLocalShadowSlots * kLocalShadowLayersPerSlot;

struct ShadowCB {
    float vp[16];
};

Mat4 makeD3DOrthoEx(float extent_x, float extent_y, float near_plane, float far_plane) {
    Mat4 proj;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) proj.m[r][c] = 0.0f;
    }
    proj.m[0][0] = 1.0f / extent_x;
    proj.m[1][1] = 1.0f / extent_y;
    proj.m[2][2] = -1.0f / (far_plane - near_plane);
    proj.m[2][3] = -near_plane / (far_plane - near_plane);
    proj.m[3][3] = 1.0f;
    return proj;
}

Mat4 makeD3DOrtho(float extent, float near_plane, float far_plane) {
    return makeD3DOrthoEx(extent, extent, near_plane, far_plane);
}

Mat4 makeD3DPerspective(float fov_y_rad, float aspect, float near_plane, float far_plane) {
    Mat4 proj;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) proj.m[r][c] = 0.0f;
    }
    const float t = 1.0f / std::tan(fov_y_rad * 0.5f);
    proj.m[0][0] = t / aspect;
    proj.m[1][1] = t;
    proj.m[2][2] = -far_plane / (far_plane - near_plane);
    proj.m[2][3] = -far_plane * near_plane / (far_plane - near_plane);
    proj.m[3][2] = -1.0f;
    return proj;
}

void pointLightFaceBasis(int face, Vec3* out_forward, Vec3* out_up) {
    const Vec3 forwards[6] = {Vec3(1.0f, 0.0f, 0.0f),  Vec3(-1.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f),
                              Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f),  Vec3(0.0f, 0.0f, -1.0f)};
    const Vec3 ups[6] = {Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f),
                         Vec3(0.0f, 0.0f, 1.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f)};
    const int index = face < 0 || face >= 6 ? 0 : face;
    if (out_forward) *out_forward = forwards[index];
    if (out_up) *out_up = ups[index];
}

// 3x3 矩阵求逆；用于推导接收面平面在阴影裁剪空间中的深度梯度。
bool invert3x3(const float m[3][3], float inv[3][3]) {
    const float c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
    const float c01 = m[1][2] * m[2][0] - m[1][0] * m[2][2];
    const float c02 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
    const float det = m[0][0] * c00 + m[0][1] * c01 + m[0][2] * c02;
    if (std::fabs(det) < 1e-12f) return false;
    const float inv_det = 1.0f / det;
    inv[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * inv_det;
    inv[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * inv_det;
    inv[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * inv_det;
    inv[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * inv_det;
    inv[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * inv_det;
    inv[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * inv_det;
    inv[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * inv_det;
    inv[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * inv_det;
    inv[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * inv_det;
    return true;
}

// 以太阳方向与指定中心 / 平面范围 / 沿光方向深度范围构建正交投影。
bool computeSunShadowVPEx(const DirectionalLight& sun, const Vec3& center, float extent_in, float depth_half_in,
                          Mat4* out) {
    const float dir_len = length(sun.direction);
    if (dir_len <= 1e-5f) return false;
    const Vec3 dir = sun.direction * (1.0f / dir_len);
    const float extent = extent_in > 10.0f ? extent_in : 10.0f;
    const float depth_half = depth_half_in > 10.0f ? depth_half_in : extent;
    const Vec3 eye = center - dir * (depth_half * 2.0f);
    const Mat4 view = Mat4::lookAt(eye, center, Vec3(0.0f, 1.0f, 0.0f));
    const Mat4 proj = makeD3DOrthoEx(extent, extent, depth_half, depth_half * 3.0f);
    *out = proj * view;
    return true;
}

// 稳定级联投影（UE CSM 做法）：把阴影中心在光源平面内对齐到整纹素网格，相机平移时阴影边缘不会爬行/闪烁。
bool computeSunShadowVPStable(const DirectionalLight& sun, const Vec3& center, float extent_in, float depth_half_in,
                              int map_size, Mat4* out) {
    const float dir_len = length(sun.direction);
    if (dir_len <= 1e-5f) return false;
    const Vec3 f = sun.direction * (1.0f / dir_len);
    Vec3 up(0.0f, 1.0f, 0.0f);
    const Vec3 up_n = normalize(up);
    if (std::fabs(dot(f, up_n)) > 0.9995f) {
        up = (std::fabs(f.y) > 0.9f) ? Vec3(0.0f, 0.0f, 1.0f) : Vec3(0.0f, 1.0f, 0.0f);
    }
    const Vec3 s = normalize(cross(f, up));
    const Vec3 u = cross(s, f);
    const float extent = extent_in > 10.0f ? extent_in : 10.0f;
    const float depth_half = depth_half_in > 10.0f ? depth_half_in : extent;
    const float texel = (2.0f * extent) / static_cast<float>(map_size > 0 ? map_size : 1024);
    const float cs = std::round(dot(center, s) / texel) * texel;
    const float cu = std::round(dot(center, u) / texel) * texel;
    const float cf = dot(center, f);
    const Vec3 snapped = s * cs + u * cu + f * cf;
    const Vec3 eye = snapped - f * (depth_half * 2.0f);
    const Mat4 view = Mat4::lookAt(eye, snapped, up);
    const Mat4 proj = makeD3DOrthoEx(extent, extent, depth_half, depth_half * 3.0f);
    *out = proj * view;
    return true;
}

// 近景级联沿光方向的深度范围需覆盖整张地形，避免遮挡体被近/远裁剪面裁掉形成三角形缺口；
// 深度范围放宽后按深度跨度归一化偏置，保持与定向光源一致的纹素尺度偏置。
float nearShadowDepthHalf(const ShadeEnv& env) {
    const float near_extent = env.shadow_near_extent > 10.0f ? env.shadow_near_extent : 10.0f;
    const float global_extent = env.shadow_extent > 10.0f ? env.shadow_extent : 10.0f;
    const float global_depth = global_extent * 1.25f;
    return near_extent > global_depth ? near_extent : global_depth;
}

// 计算局部光源（圆锥/定向）的阴影投影矩阵与正交深度偏移。
bool computeLocalShadowVP(const Light& light, Mat4* out, float* out_bias) {
    const float dir_len = length(light.direction);
    const Vec3 dir =
        dir_len > 1e-5f ? light.direction * (1.0f / dir_len) : Vec3(0.0f, -1.0f, 0.0f);
    if (light.type == LightType::Spot) {
        const float near_plane = 0.5f;
        const float far_plane = light.radius > 1.0f ? light.radius : 1.0f;
        const float half = clampf(light.cone_angle, 1.0f, 60.0f) * kDegToRad;
        const Mat4 proj = makeD3DPerspective(2.0f * half, 1.0f, near_plane, far_plane);
        const Mat4 view = Mat4::lookAt(light.position, light.position + dir, Vec3(0.0f, 1.0f, 0.0f));
        *out = proj * view;
        if (out_bias) *out_bias = 0.0f;
        return true;
    }
    if (light.type == LightType::Directional) {
        const float radius = light.radius > 1.0f ? light.radius : 1.0f;
        const float cap_radius = directionalLightCapRadius(radius);
        const float axis_len = radius > cap_radius ? radius - cap_radius : 0.0f;
        const Vec3 center = light.position + dir * (axis_len * 0.5f);
        // 正交光沿胶囊轴观察：XY 只需覆盖端盖半径，胶囊长度交给深度范围，
        // 避免用巨大 XY 范围浪费分辨率导致物体脚下出现渗漏阴影。
        float xy_extent = cap_radius * 1.05f;
        if (xy_extent < 2.0f) xy_extent = 2.0f;
        float depth_half = axis_len * 0.5f + cap_radius;
        if (depth_half < 2.0f) depth_half = 2.0f;
        const Vec3 eye = center - dir * (depth_half * 2.0f);
        const Mat4 view = Mat4::lookAt(eye, center, Vec3(0.0f, 1.0f, 0.0f));
        const Mat4 proj = makeD3DOrthoEx(xy_extent, xy_extent, depth_half, depth_half * 3.0f);
        *out = proj * view;
        if (out_bias) *out_bias = 0.4f / (2.0f * xy_extent);
        return true;
    }
    *out = Mat4();
    if (out_bias) *out_bias = 0.0f;
    return false;
}

InstanceVertex makeInstanceVertex(const MeshInstance& inst) {
    const Mat4 rot = Mat4::rotationEuler(inst.rotation);
    const Mat4 model = Mat4::translation(inst.position) * rot * Mat4::scaling(inst.scale);
    const Vec3 inv_scale(std::fabs(inst.scale.x) > 1e-6f ? 1.0f / inst.scale.x : 1e6f,
                         std::fabs(inst.scale.y) > 1e-6f ? 1.0f / inst.scale.y : 1e6f,
                         std::fabs(inst.scale.z) > 1e-6f ? 1.0f / inst.scale.z : 1e6f);
    const Mat4 normal_mat = rot * Mat4::scaling(inv_scale);
    InstanceVertex dst = {};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) dst.model[r * 4 + c] = model.m[r][c];
    }
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) dst.normal[r * 4 + c] = normal_mat.m[r][c];
        dst.normal[r * 4 + 3] = 0.0f;
    }
    dst.color[0] = inst.albedo.x;
    dst.color[1] = inst.albedo.y;
    dst.color[2] = inst.albedo.z;
    dst.color[3] = 1.0f;
    dst.draw[0] = inst.specular;
    dst.draw[1] = inst.shininess;
    dst.draw[2] = inst.unlit ? 1.0f : 0.0f;
    dst.draw[3] = 0.0f;
    return dst;
}

}  // namespace detail_rasterizergpu
using namespace detail_rasterizergpu;

struct Rasterizer::GpuBackend {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D11Texture2D* color_target = nullptr;
    ID3D11RenderTargetView* color_view = nullptr;
    ID3D11Texture2D* depth_target = nullptr;
    ID3D11DepthStencilView* depth_view = nullptr;
    ID3D11Texture2D* staging = nullptr;
    ID3D11Texture2D* resolve_target = nullptr;  // MSAA 解析目标（非多重采样，可拷贝到 staging）
    UINT sample_count = 1;
    // 每个静态网格各自的顶点缓冲缓存（地形、行政区边界等），互不覆盖
    struct CachedMeshVB {
        ID3D11Buffer* vb = nullptr;
        UINT capacity = 0;
        int revision = -1;
        UINT vertex_count = 0;
    };
    std::unordered_map<const void*, CachedMeshVB> static_meshes_;
    ID3D11VertexShader* mesh_vs = nullptr;
    ID3D11VertexShader* mesh_inst_vs = nullptr;
    ID3D11PixelShader* mesh_ps = nullptr;
    ID3D11VertexShader* line_vs = nullptr;
    ID3D11PixelShader* line_ps = nullptr;
    ID3D11VertexShader* sky_vs = nullptr;
    ID3D11PixelShader* sky_ps = nullptr;
    ID3D11InputLayout* mesh_layout = nullptr;
    ID3D11InputLayout* instance_layout = nullptr;
    ID3D11InputLayout* line_layout = nullptr;
    ID3D11Buffer* cb_frame = nullptr;
    ID3D11Buffer* cb_draw = nullptr;
    ID3D11Buffer* cb_shadow = nullptr;
    ID3D11Texture2D* shadow_tex = nullptr;
    ID3D11ShaderResourceView* shadow_srv = nullptr;
    ID3D11DepthStencilView* shadow_dsv = nullptr;
    ID3D11Texture2D* near_shadow_tex = nullptr;
    ID3D11ShaderResourceView* near_shadow_srv = nullptr;
    ID3D11DepthStencilView* near_shadow_dsv = nullptr;
    ID3D11ShaderResourceView* ground_shadow_srv = nullptr;
    ID3D11DepthStencilView* ground_shadow_dsv = nullptr;
    Mat4 ground_shadow_vp_;
    bool ground_shadow_init_attempted_ = false;
    bool ground_shadow_rendered_ = false;
    ID3D11Texture2D* local_shadow_tex = nullptr;
    ID3D11ShaderResourceView* local_shadow_srv = nullptr;
    ID3D11DepthStencilView* local_shadow_dsv[kLocalShadowLayerCount] = {};
    ID3D11VertexShader* shadow_mesh_vs = nullptr;
    ID3D11VertexShader* shadow_inst_vs = nullptr;
    ID3D11InputLayout* shadow_mesh_layout = nullptr;
    ID3D11InputLayout* shadow_inst_layout = nullptr;
    Mat4 shadow_vp_;
    int shadow_map_size_ = kShadowMapFallbackSize;
    Mat4 near_shadow_vp_;
    bool shadow_rendered_ = false;
    bool near_shadow_rendered_ = false;
    bool in_shadow_pass_ = false;
    ID3D11Buffer* vb_mesh = nullptr;
    ID3D11Buffer* vb_instance = nullptr;
    UINT vb_instance_capacity = 0;
    ID3D11Buffer* vb_line = nullptr;
    ID3D11RasterizerState* rs = nullptr;
    ID3D11DepthStencilState* dss_write = nullptr;
    ID3D11DepthStencilState* dss_test = nullptr;
    ID3D11DepthStencilState* dss_none = nullptr;
    ID3D11BlendState* bs = nullptr;
    ID3D11Texture2D* ov_tex = nullptr;
    ID3D11ShaderResourceView* ov_srv = nullptr;
    ID3D11Texture2D* dist_tex = nullptr;
    ID3D11ShaderResourceView* dist_srv = nullptr;
    ID3D11Texture2D* hi_tex = nullptr;
    ID3D11ShaderResourceView* hi_srv = nullptr;
    ID3D11Buffer* light_buffer = nullptr;
    ID3D11ShaderResourceView* light_srv = nullptr;
    UINT light_capacity = 0;
    ID3D11Buffer* tile_header_buffer = nullptr;
    ID3D11ShaderResourceView* tile_header_srv = nullptr;
    UINT tile_header_capacity = 0;
    ID3D11Buffer* tile_index_buffer = nullptr;
    ID3D11ShaderResourceView* tile_index_srv = nullptr;
    UINT tile_index_capacity = 0;
    bool light_overflow_warned = false;
    std::vector<unsigned char> fxaa_src_;
    std::vector<float> fxaa_luma_;
    std::vector<GpuLight> gpu_lights_scratch;
    std::vector<TileHeader> tile_headers_scratch;
    std::vector<unsigned int> tile_counts_scratch;
    std::vector<unsigned int> tile_indices_scratch;
    ID3D11SamplerState* samp = nullptr;
    ID3D11SamplerState* samp_cmp = nullptr;
    ID3D11SamplerState* samp_cmp_point = nullptr;

    int width = 0, height = 0, ov_w = 0, ov_h = 0;
    int hi_w = 0, hi_h = 0, cached_hi_revision = -2;
    Mat4 last_vp;
    bool init_attempted = false;
    bool ready = false;
    GpuProfiler profiler;
    std::vector<LineVertex> pending_lines_;
    bool pending_line_depth_ = true;
    bool pending_line_depth_set_ = false;
    void flushLines();

    struct FrameCB {
        float view_proj[16];
        float eye[4], sun_dir[4], sun_color[4];
        float amb_sky[4], amb_ground[4], fog_color[4], fog_params[4];
        float ov_origin[4], ov_dim[4];
        float sky_zenith[4], sky_horizon[4], sky_ground[4], screen[4];
        float hi_color[4];
        float tile_params[4];
        float shadow_vp[16];
        float shadow_params[4];
        float local_shadow_vp[kLocalShadowSlots][16];
        float local_shadow_bias[4];
        float local_shadow_grad[kLocalShadowSlots][3][4];
        float shadow_near_vp[16];
        float shadow_near_params[4];
        float shadow_ground_vp[16];
        float shadow_ground_params[4];
        float cam_right[4], cam_up[4], cam_fwd[4];
        float sun_disc[4], sun_halo[4], sun_visual[4], sun_rays[4];
        float cloud_color[4], cloud_shape[4];
    };
    struct DrawCB {
        float albedo[4], draw[4], flags[4];
    };

    bool init();
    bool ensureSize(int w, int h);
    void uploadOverlay(const ShadeEnv& env);
    bool ensureStructuredBuffer(ID3D11Buffer** buffer, ID3D11ShaderResourceView** srv, UINT* capacity, UINT stride,
                                UINT required);
    void uploadStructuredBuffer(ID3D11Buffer* buffer, const void* data, size_t bytes);
    void updateLightsAndTiles(const ShadeEnv& env, const Mat4& view, const Mat4& projection);
    void begin(const ShadeEnv& env, const Mat4& view, const Mat4& projection);
    bool shadowBegin(const ShadeEnv& env);
    bool beginShadowTarget(const Mat4& vp, ID3D11DepthStencilView* dsv, int map_size, int unbind_slot);
    bool nearShadowBegin(const ShadeEnv& env);
    bool groundShadowBegin(const ShadeEnv& env, const Vec3& center, float extent);
    bool localShadowBegin(const ShadeEnv& env, int light_index, int shadow_slot, int face);
    void shadowDrawMesh(const Mesh& mesh);
    void shadowDrawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances);
    void shadowEnd();
    bool ensureInstanceBuffer(UINT instance_count);
    ID3D11Buffer* cachedMeshBuffer(const Mesh& mesh, UINT vertex_count);
    void drawMesh(const Mesh& mesh, const Material& material);
    void drawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances);
    void drawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha, bool depth_test, float offset_x,
                  float offset_y);
    void end(std::vector<unsigned char>* out, int* out_w, int* out_h);
    void applyFxaaBgra(unsigned char* pixels, int w, int h);
    void shutdown();
};

bool Rasterizer::GpuBackend::init() {
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
                                 &device, &level, &context))) {
        LOG_FILE_INFO("GPU: device creation failed, using CPU rasterizer");
        return false;
    }

    auto compile = [&](const char* entry, const char* target, ID3DBlob** blob) {
        ID3DBlob* error = nullptr;
        const HRESULT hr = D3DCompile(kShader, std::strlen(kShader), nullptr, nullptr, nullptr, entry, target,
                                      D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, blob, &error);
        if (FAILED(hr)) {
            LOG_FILE_ERROR("GPU: {} compile failed: {}", entry,
                           error ? static_cast<const char*>(error->GetBufferPointer()) : "unknown");
            if (error) error->Release();
            return false;
        }
        return true;
    };

    ID3DBlob* vs = nullptr;
    ID3DBlob* ps = nullptr;
    if (!compile("VS_Mesh", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &mesh_vs);
    const D3D11_INPUT_ELEMENT_DESC mesh_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(mesh_desc, 3, vs->GetBufferPointer(), vs->GetBufferSize(), &mesh_layout);
    vs->Release();

    if (!compile("VS_MeshInstanced", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &mesh_inst_vs);
    const D3D11_INPUT_ELEMENT_DESC inst_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"INST_ROW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_NRM", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_NRM", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_NRM", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 96, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 112, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_DRAW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 128, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if (FAILED(device->CreateInputLayout(inst_desc, 12, vs->GetBufferPointer(), vs->GetBufferSize(), &instance_layout))) {
        LOG_FILE_ERROR("GPU: instanced input layout creation failed");
        vs->Release();
        return false;
    }
    vs->Release();

    if (!compile("PS_Mesh", "ps_5_0", &ps)) return false;
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &mesh_ps);
    ps->Release();

    if (!compile("VS_Line", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &line_vs);
    const D3D11_INPUT_ELEMENT_DESC line_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(line_desc, 3, vs->GetBufferPointer(), vs->GetBufferSize(), &line_layout);
    vs->Release();
    if (!compile("VS_Sky", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &sky_vs);
    vs->Release();
    if (!compile("PS_Sky", "ps_5_0", &ps)) return false;
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &sky_ps);
    ps->Release();
    if (!compile("PS_Line", "ps_5_0", &ps)) return false;
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &line_ps);
    ps->Release();

    if (!compile("VS_Shadow", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &shadow_mesh_vs);
    const D3D11_INPUT_ELEMENT_DESC shadow_mesh_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(device->CreateInputLayout(shadow_mesh_desc, 1, vs->GetBufferPointer(), vs->GetBufferSize(),
                                         &shadow_mesh_layout))) {
        LOG_FILE_ERROR("GPU: shadow mesh input layout creation failed");
        vs->Release();
        return false;
    }
    vs->Release();

    if (!compile("VS_ShadowInstanced", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &shadow_inst_vs);
    const D3D11_INPUT_ELEMENT_DESC shadow_inst_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"INST_ROW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if (FAILED(device->CreateInputLayout(shadow_inst_desc, 5, vs->GetBufferPointer(), vs->GetBufferSize(),
                                        &shadow_inst_layout))) {
        LOG_FILE_ERROR("GPU: shadow instanced input layout creation failed");
        vs->Release();
        return false;
    }
    vs->Release();

    D3D11_TEXTURE2D_DESC std = {};
    std.Width = static_cast<UINT>(kShadowMapSize);
    std.Height = static_cast<UINT>(kShadowMapSize);
    std.MipLevels = 1;
    std.ArraySize = 1;
    std.Format = DXGI_FORMAT_R32_TYPELESS;
    std.SampleDesc.Count = 1;
    std.Usage = D3D11_USAGE_DEFAULT;
    std.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    shadow_map_size_ = kShadowMapSize;
    if (FAILED(device->CreateTexture2D(&std, nullptr, &shadow_tex))) {
        std.Width = static_cast<UINT>(kShadowMapFallbackSize);
        std.Height = static_cast<UINT>(kShadowMapFallbackSize);
        shadow_map_size_ = kShadowMapFallbackSize;
        if (FAILED(device->CreateTexture2D(&std, nullptr, &shadow_tex))) return false;
    }
    D3D11_DEPTH_STENCIL_VIEW_DESC sdsv = {};
    sdsv.Format = DXGI_FORMAT_D32_FLOAT;
    sdsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    if (FAILED(device->CreateDepthStencilView(shadow_tex, &sdsv, &shadow_dsv))) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC ssrv = {};
    ssrv.Format = DXGI_FORMAT_R32_FLOAT;
    ssrv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    ssrv.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateShaderResourceView(shadow_tex, &ssrv, &shadow_srv))) return false;

    D3D11_TEXTURE2D_DESC nstd = std;
    nstd.Width = static_cast<UINT>(kNearShadowSize);
    nstd.Height = static_cast<UINT>(kNearShadowSize);
    if (FAILED(device->CreateTexture2D(&nstd, nullptr, &near_shadow_tex))) return false;
    D3D11_DEPTH_STENCIL_VIEW_DESC nsdsv = sdsv;
    if (FAILED(device->CreateDepthStencilView(near_shadow_tex, &nsdsv, &near_shadow_dsv))) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC nssrv = ssrv;
    if (FAILED(device->CreateShaderResourceView(near_shadow_tex, &nssrv, &near_shadow_srv))) return false;

    D3D11_TEXTURE2D_DESC lstd = {};
    lstd.Width = static_cast<UINT>(kLocalShadowSize);
    lstd.Height = static_cast<UINT>(kLocalShadowSize);
    lstd.MipLevels = 1;
    lstd.ArraySize = static_cast<UINT>(kLocalShadowLayerCount);
    lstd.Format = DXGI_FORMAT_R32_TYPELESS;
    lstd.SampleDesc.Count = 1;
    lstd.Usage = D3D11_USAGE_DEFAULT;
    lstd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&lstd, nullptr, &local_shadow_tex))) return false;
    for (int layer = 0; layer < kLocalShadowLayerCount; ++layer) {
        D3D11_DEPTH_STENCIL_VIEW_DESC ldsv = {};
        ldsv.Format = DXGI_FORMAT_D32_FLOAT;
        ldsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
        ldsv.Texture2DArray.MipSlice = 0;
        ldsv.Texture2DArray.FirstArraySlice = static_cast<UINT>(layer);
        ldsv.Texture2DArray.ArraySize = 1;
        if (FAILED(device->CreateDepthStencilView(local_shadow_tex, &ldsv, &local_shadow_dsv[layer]))) return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC lsrv = {};
    lsrv.Format = DXGI_FORMAT_R32_FLOAT;
    lsrv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    lsrv.Texture2DArray.MostDetailedMip = 0;
    lsrv.Texture2DArray.MipLevels = 1;
    lsrv.Texture2DArray.FirstArraySlice = 0;
    lsrv.Texture2DArray.ArraySize = static_cast<UINT>(kLocalShadowLayerCount);
    if (FAILED(device->CreateShaderResourceView(local_shadow_tex, &lsrv, &local_shadow_srv))) return false;

    D3D11_BUFFER_DESC bd = {};
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.ByteWidth = sizeof(FrameCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_frame))) return false;
    bd.ByteWidth = sizeof(DrawCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_draw))) return false;
    bd.ByteWidth = sizeof(ShadowCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_shadow))) return false;
    // 非缓存临时网格（放置虚影等）走 DEFAULT 顶点缓冲，支持局部 UpdateSubresource。
    D3D11_BUFFER_DESC vbd = {};
    vbd.Usage = D3D11_USAGE_DEFAULT;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbd.ByteWidth = sizeof(MeshVertex) * 400000;  // 地形 3.2 万三角形 = 9.8 万顶点，留足余量
    if (FAILED(device->CreateBuffer(&vbd, nullptr, &vb_mesh))) return false;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.ByteWidth = sizeof(LineVertex) * 2 * 65536;
    if (FAILED(device->CreateBuffer(&bd, nullptr, &vb_line))) return false;
    vb_instance_capacity = 64;
    bd.ByteWidth = sizeof(InstanceVertex) * vb_instance_capacity;
    if (FAILED(device->CreateBuffer(&bd, nullptr, &vb_instance))) return false;

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (FAILED(device->CreateRasterizerState(&rd, &rs))) return false;

    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_LESS;
    if (FAILED(device->CreateDepthStencilState(&dd, &dss_write))) return false;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if (FAILED(device->CreateDepthStencilState(&dd, &dss_test))) return false;
    dd.DepthEnable = FALSE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    if (FAILED(device->CreateDepthStencilState(&dd, &dss_none))) return false;

    D3D11_BLEND_DESC bld = {};
    bld.RenderTarget[0].BlendEnable = TRUE;
    bld.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bld.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bld.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bld.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bld.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device->CreateBlendState(&bld, &bs))) return false;

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&sd, &samp))) return false;
    D3D11_SAMPLER_DESC scd = sd;
    scd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    scd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(device->CreateSamplerState(&scd, &samp_cmp))) return false;
    D3D11_SAMPLER_DESC scdp = sd;
    scdp.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
    scdp.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(device->CreateSamplerState(&scdp, &samp_cmp_point))) return false;

    LOG_FILE_INFO("GPU: D3D11 backend ready (feature level {}.{})", (level >> 12) & 0xF, (level >> 8) & 0xF);
    return true;
}

bool Rasterizer::GpuBackend::ensureSize(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (width == w && height == h && color_target) return true;
    release(color_view);
    release(color_target);
    release(depth_view);
    release(depth_target);
    release(staging);
    release(resolve_target);
    width = height = 0;

    // 4x MSAA：检查设备支持，不支持就退到 1x
    UINT levels = 0;
    sample_count = 1;
    if (SUCCEEDED(device->CheckMultisampleQualityLevels(DXGI_FORMAT_B8G8R8A8_UNORM, 4, &levels)) && levels > 0) {
        sample_count = 4;
    }

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = sample_count;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &color_target))) return false;
    if (FAILED(device->CreateRenderTargetView(color_target, nullptr, &color_view))) return false;

    D3D11_TEXTURE2D_DESC dtd = td;
    dtd.Format = DXGI_FORMAT_D32_FLOAT;
    dtd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(device->CreateTexture2D(&dtd, nullptr, &depth_target))) return false;
    if (FAILED(device->CreateDepthStencilView(depth_target, nullptr, &depth_view))) return false;

    if (sample_count > 1) {
        D3D11_TEXTURE2D_DESC rd = td;
        rd.SampleDesc.Count = 1;
        rd.BindFlags = 0;
        if (FAILED(device->CreateTexture2D(&rd, nullptr, &resolve_target))) return false;
    }

    D3D11_TEXTURE2D_DESC st = td;
    st.SampleDesc.Count = 1;
    st.Usage = D3D11_USAGE_STAGING;
    st.BindFlags = 0;
    st.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&st, nullptr, &staging))) return false;
    width = w;
    height = h;
    return true;
}

void Rasterizer::GpuBackend::uploadOverlay(const ShadeEnv& env) {
    if (!env.overlay.texels || !env.overlay.distance || env.overlay.width <= 0 || env.overlay.height <= 0) return;
    const int w = env.overlay.width;
    const int h = env.overlay.height;

    if (ov_w != w || ov_h != h || !ov_tex) {
        release(ov_srv); release(ov_tex); release(dist_srv); release(dist_tex);
        release(hi_srv); release(hi_tex);
        hi_w = hi_h = 0;
        cached_hi_revision = -2;
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(w);
        td.Height = static_cast<UINT>(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DYNAMIC;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device->CreateTexture2D(&td, nullptr, &ov_tex)) ||
            FAILED(device->CreateShaderResourceView(ov_tex, nullptr, &ov_srv))) {
            ov_w = ov_h = 0;
            return;
        }
        D3D11_TEXTURE2D_DESC dd = td;
        dd.Format = DXGI_FORMAT_R32_FLOAT;
        if (FAILED(device->CreateTexture2D(&dd, nullptr, &dist_tex)) ||
            FAILED(device->CreateShaderResourceView(dist_tex, nullptr, &dist_srv))) {
            ov_w = ov_h = 0;
            return;
        }
        ov_w = w;
        ov_h = h;
    }

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(ov_tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        for (int y = 0; y < h; ++y) {
            std::memcpy(static_cast<unsigned char*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                        env.overlay.texels + static_cast<size_t>(y) * w, static_cast<size_t>(w) * sizeof(Vec4));
        }
        context->Unmap(ov_tex, 0);
    }
    if (SUCCEEDED(context->Map(dist_tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        for (int y = 0; y < h; ++y) {
            std::memcpy(static_cast<unsigned char*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                        env.overlay.distance + static_cast<size_t>(y) * w, static_cast<size_t>(w) * sizeof(float));
        }
        context->Unmap(dist_tex, 0);
    }

    const int hi_revision = env.overlay.highlight ? env.overlay.highlight_revision : -1;
    if (hi_revision != cached_hi_revision) {
        if (hi_w != w || hi_h != h || !hi_tex) {
            release(hi_srv); release(hi_tex);
            D3D11_TEXTURE2D_DESC hd = {};
            hd.Width = static_cast<UINT>(w);
            hd.Height = static_cast<UINT>(h);
            hd.MipLevels = 1;
            hd.ArraySize = 1;
            hd.Format = DXGI_FORMAT_R32_FLOAT;
            hd.SampleDesc.Count = 1;
            hd.Usage = D3D11_USAGE_DYNAMIC;
            hd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            hd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(device->CreateTexture2D(&hd, nullptr, &hi_tex)) ||
                FAILED(device->CreateShaderResourceView(hi_tex, nullptr, &hi_srv))) {
                release(hi_srv); release(hi_tex);
                hi_w = hi_h = 0;
                cached_hi_revision = -2;
                return;
            }
            hi_w = w;
            hi_h = h;
        }
        if (SUCCEEDED(context->Map(hi_tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            for (int y = 0; y < h; ++y) {
                float* row = reinterpret_cast<float*>(static_cast<unsigned char*>(mapped.pData) +
                                                      static_cast<size_t>(y) * mapped.RowPitch);
                if (env.overlay.highlight) {
                    std::memcpy(row, env.overlay.highlight + static_cast<size_t>(y) * w,
                                static_cast<size_t>(w) * sizeof(float));
                } else {
                    std::memset(row, 0, static_cast<size_t>(w) * sizeof(float));
                }
            }
            context->Unmap(hi_tex, 0);
        }
        cached_hi_revision = hi_revision;
    }
}
bool Rasterizer::GpuBackend::ensureStructuredBuffer(ID3D11Buffer** buffer, ID3D11ShaderResourceView** srv,
                                                    UINT* capacity, UINT stride, UINT required) {
    if (required < 1) required = 1;
    if (*buffer && *srv && *capacity >= required) return true;
    UINT next = 64;
    while (next < required) next *= 2;
    if (*srv) {
        (*srv)->Release();
        *srv = nullptr;
    }
    if (*buffer) {
        (*buffer)->Release();
        *buffer = nullptr;
    }
    D3D11_BUFFER_DESC bd = {};
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = stride;
    bd.ByteWidth = stride * next;
    if (FAILED(device->CreateBuffer(&bd, nullptr, buffer))) {
        *capacity = 0;
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = DXGI_FORMAT_UNKNOWN;
    sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    sd.Buffer.FirstElement = 0;
    sd.Buffer.NumElements = next;
    if (FAILED(device->CreateShaderResourceView(*buffer, &sd, srv))) {
        (*buffer)->Release();
        *buffer = nullptr;
        *capacity = 0;
        return false;
    }
    *capacity = next;
    return true;
}

void Rasterizer::GpuBackend::uploadStructuredBuffer(ID3D11Buffer* buffer, const void* data, size_t bytes) {
    if (!buffer || !data || bytes == 0) return;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, data, bytes);
    context->Unmap(buffer, 0);
}

void Rasterizer::GpuBackend::updateLightsAndTiles(const ShadeEnv& env, const Mat4& view, const Mat4& projection) {
    int light_count = static_cast<int>(env.lights.size());
    if (light_count > kMaxGpuLights) {
        light_count = kMaxGpuLights;
        if (!light_overflow_warned) {
            light_overflow_warned = true;
            LOG_FILE_WARN("GPU: light count {} exceeds limit {}, extra lights ignored",
                          env.lights.size(), kMaxGpuLights);
        }
    }
    if (!ensureStructuredBuffer(&light_buffer, &light_srv, &light_capacity, sizeof(GpuLight),
                                static_cast<UINT>(light_count))) {
        return;
    }
    gpu_lights_scratch.resize(static_cast<size_t>(light_count));
    for (int i = 0; i < light_count; ++i) {
        const Light& light = env.lights[static_cast<size_t>(i)];
        GpuLight& dst = gpu_lights_scratch[static_cast<size_t>(i)];
        dst.pos_radius[0] = light.position.x;
        dst.pos_radius[1] = light.position.y;
        dst.pos_radius[2] = light.position.z;
        dst.pos_radius[3] = light.radius;
        dst.color_intensity[0] = light.color.x;
        dst.color_intensity[1] = light.color.y;
        dst.color_intensity[2] = light.color.z;
        dst.color_intensity[3] = light.intensity;
        const float dir_len = length(light.direction);
        const Vec3 dir = dir_len > 1e-5f ? light.direction * (1.0f / dir_len) : Vec3(0.0f, -1.0f, 0.0f);
        dst.dir_type[0] = dir.x;
        dst.dir_type[1] = dir.y;
        dst.dir_type[2] = dir.z;
        dst.dir_type[3] = static_cast<float>(static_cast<int>(light.type));
        dst.params[0] = light.cone_angle * kDegToRad;
        dst.params[1] = light.attenuation;
        dst.params[2] = directionalLightCapRadius(light.radius);
        dst.params[3] = i < kLocalShadowSlots ? static_cast<float>(i + 1) : 0.0f;
    }
    if (light_count > 0) {
        uploadStructuredBuffer(light_buffer, gpu_lights_scratch.data(),
                               gpu_lights_scratch.size() * sizeof(GpuLight));
    }

    const int tiles_x = (width + kLightTileSize - 1) / kLightTileSize;
    const int tiles_y = (height + kLightTileSize - 1) / kLightTileSize;
    const int tile_count = tiles_x * tiles_y;
    if (tile_count <= 0) return;
    tile_counts_scratch.assign(static_cast<size_t>(tile_count), 0u);

    struct TileRange {
        int min_tx = 0;
        int max_tx = -1;
        int min_ty = 0;
        int max_ty = -1;
        bool visible = false;
    };
    std::vector<TileRange> ranges(static_cast<size_t>(light_count));
    const Mat4 vp = projection * view;
    const float focal = std::fabs(projection.m[1][1]) * static_cast<float>(height) * 0.5f;
    for (int i = 0; i < light_count; ++i) {
        const Light& light = env.lights[static_cast<size_t>(i)];
        TileRange range;
        const Vec4 clip = vp * Vec4(light.position, 1.0f);
        if (clip.w <= 0.01f) {
            if (clip.w > -light.radius) {
                range.min_tx = 0;
                range.max_tx = tiles_x - 1;
                range.min_ty = 0;
                range.max_ty = tiles_y - 1;
                range.visible = true;
            }
        } else {
            const float ndc_x = clip.x / clip.w;
            const float ndc_y = clip.y / clip.w;
            const float sx = (ndc_x * 0.5f + 0.5f) * static_cast<float>(width);
            const float sy = (0.5f - ndc_y * 0.5f) * static_cast<float>(height);
            const float radius_px = light.radius * focal / clip.w * 1.1f + 2.0f;
            const int min_tx = static_cast<int>(std::floor((sx - radius_px) / static_cast<float>(kLightTileSize)));
            const int max_tx = static_cast<int>(std::floor((sx + radius_px) / static_cast<float>(kLightTileSize)));
            const int min_ty = static_cast<int>(std::floor((sy - radius_px) / static_cast<float>(kLightTileSize)));
            const int max_ty = static_cast<int>(std::floor((sy + radius_px) / static_cast<float>(kLightTileSize)));
            if (max_tx >= 0 && min_tx < tiles_x && max_ty >= 0 && min_ty < tiles_y) {
                range.min_tx = min_tx < 0 ? 0 : min_tx;
                range.max_tx = max_tx > tiles_x - 1 ? tiles_x - 1 : max_tx;
                range.min_ty = min_ty < 0 ? 0 : min_ty;
                range.max_ty = max_ty > tiles_y - 1 ? tiles_y - 1 : max_ty;
                range.visible = true;
            }
        }
        ranges[static_cast<size_t>(i)] = range;
        if (!range.visible) continue;
        for (int ty = range.min_ty; ty <= range.max_ty; ++ty) {
            for (int tx = range.min_tx; tx <= range.max_tx; ++tx) {
                ++tile_counts_scratch[static_cast<size_t>(ty * tiles_x + tx)];
            }
        }
    }

    tile_headers_scratch.resize(static_cast<size_t>(tile_count));
    unsigned int total_indices = 0;
    for (int i = 0; i < tile_count; ++i) {
        tile_headers_scratch[static_cast<size_t>(i)].offset = total_indices;
        tile_headers_scratch[static_cast<size_t>(i)].count = tile_counts_scratch[static_cast<size_t>(i)];
        total_indices += tile_counts_scratch[static_cast<size_t>(i)];
    }
    if (!ensureStructuredBuffer(&tile_header_buffer, &tile_header_srv, &tile_header_capacity, sizeof(TileHeader),
                                static_cast<UINT>(tile_count))) {
        return;
    }
    uploadStructuredBuffer(tile_header_buffer, tile_headers_scratch.data(),
                           tile_headers_scratch.size() * sizeof(TileHeader));
    if (!ensureStructuredBuffer(&tile_index_buffer, &tile_index_srv, &tile_index_capacity, sizeof(unsigned int),
                                total_indices)) {
        return;
    }
    if (total_indices > 0) {
        tile_indices_scratch.resize(static_cast<size_t>(total_indices));
        std::vector<unsigned int> cursor(static_cast<size_t>(tile_count), 0u);
        for (int i = 0; i < tile_count; ++i) {
            cursor[static_cast<size_t>(i)] = tile_headers_scratch[static_cast<size_t>(i)].offset;
        }
        for (int i = 0; i < light_count; ++i) {
            const TileRange& range = ranges[static_cast<size_t>(i)];
            if (!range.visible) continue;
            for (int ty = range.min_ty; ty <= range.max_ty; ++ty) {
                for (int tx = range.min_tx; tx <= range.max_tx; ++tx) {
                    const size_t tile = static_cast<size_t>(ty * tiles_x + tx);
                    tile_indices_scratch[cursor[tile]++] = static_cast<unsigned int>(i);
                }
            }
        }
        uploadStructuredBuffer(tile_index_buffer, tile_indices_scratch.data(),
                               tile_indices_scratch.size() * sizeof(unsigned int));
    }
}

void Rasterizer::GpuBackend::begin(const ShadeEnv& env, const Mat4& view, const Mat4& projection) {
    pending_lines_.clear();
    pending_line_depth_set_ = false;
    uploadOverlay(env);

    const Mat4 vp = projection * view;
    last_vp = vp;
    FrameCB cb = {};
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) cb.view_proj[r * 4 + c] = vp.m[r][c];
    cb.eye[0] = env.eye.x; cb.eye[1] = env.eye.y; cb.eye[2] = env.eye.z; cb.eye[3] = 1.0f;
    cb.sun_dir[0] = env.sun.direction.x; cb.sun_dir[1] = env.sun.direction.y; cb.sun_dir[2] = env.sun.direction.z;
    cb.sun_dir[3] = env.sun.intensity;
    cb.sun_color[0] = env.sun.color.x; cb.sun_color[1] = env.sun.color.y; cb.sun_color[2] = env.sun.color.z;
    cb.amb_sky[0] = env.ambient_sky.x; cb.amb_sky[1] = env.ambient_sky.y; cb.amb_sky[2] = env.ambient_sky.z;
    cb.amb_ground[0] = env.ambient_ground.x; cb.amb_ground[1] = env.ambient_ground.y;
    cb.amb_ground[2] = env.ambient_ground.z;
    cb.fog_color[0] = env.fog_color.x; cb.fog_color[1] = env.fog_color.y; cb.fog_color[2] = env.fog_color.z;
    cb.fog_params[0] = env.fog_density;
    cb.fog_params[1] = static_cast<float>(env.mode);
    const int slot = env.debug_light;
    const bool has_slot = slot >= 0 && slot < kLocalShadowSlots && slot < static_cast<int>(env.lights.size());
    cb.fog_params[2] = has_slot ? static_cast<float>(slot) : -1.0f;
    cb.fog_params[3] = has_slot && env.lights[slot].type == LightType::Point ? 1.0f : 0.0f;
    updateLightsAndTiles(env, view, projection);
    const int tiles_x = (width + kLightTileSize - 1) / kLightTileSize;
    const int tiles_y = (height + kLightTileSize - 1) / kLightTileSize;
    cb.tile_params[0] = static_cast<float>(tiles_x > 0 ? tiles_x : 1);
    cb.tile_params[1] = static_cast<float>(tiles_y > 0 ? tiles_y : 1);
    cb.tile_params[2] = static_cast<float>(kLightTileSize);
    // 斜投影沿地面 X 轴换算纹素宽度，不能把高度引起的切变计入地表尺寸。
    auto setSunCascade = [](const Mat4& matrix, int size, float* out_vp, float* params, bool ground = false) {
        std::memcpy(out_vp, matrix.m, sizeof(matrix.m));
        const float* x = matrix.m[0];
        const float* z = matrix.m[2];
        const float xy_scale = ground ? x[0] : length(Vec3(x[0], x[1], x[2]));
        const float depth_scale = length(Vec3(z[0], z[1], z[2]));
        params[0] = 1.0f / static_cast<float>(size);
        params[1] = 2.0f * params[0] * depth_scale / xy_scale;
        params[2] = static_cast<float>(size);
        params[3] = 1.0f;
    };
    if (shadow_rendered_ && env.sun.intensity > 1e-4f) {
        setSunCascade(shadow_vp_, shadow_map_size_, cb.shadow_vp, cb.shadow_params);
    }
    if (near_shadow_rendered_ && env.sun.intensity > 1e-4f) {
        setSunCascade(near_shadow_vp_, kNearShadowSize, cb.shadow_near_vp, cb.shadow_near_params);
    }
    if (ground_shadow_rendered_ && env.sun.intensity > 1e-4f) {
        setSunCascade(ground_shadow_vp_, shadow_map_size_, cb.shadow_ground_vp, cb.shadow_ground_params, true);
    }
    shadow_rendered_ = false;
    near_shadow_rendered_ = false;
    ground_shadow_rendered_ = false;
    for (int slot = 0; slot < kLocalShadowSlots; ++slot) {
        Mat4 local_vp;
        float local_bias = 0.0f;
        if (slot < static_cast<int>(env.lights.size())) {
            computeLocalShadowVP(env.lights[static_cast<size_t>(slot)], &local_vp, &local_bias);
        }
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) cb.local_shadow_vp[slot][r * 4 + c] = local_vp.m[r][c];
        }
        cb.local_shadow_bias[slot] = local_bias;
        if (slot < static_cast<int>(env.lights.size()) &&
            env.lights[static_cast<size_t>(slot)].type == LightType::Directional) {
            float local_linear[3][3];
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) local_linear[r][c] = local_vp.m[r][c];
            }
            float local_inv[3][3];
            if (invert3x3(local_linear, local_inv)) {
                for (int r = 0; r < 3; ++r) {
                    for (int c = 0; c < 3; ++c) cb.local_shadow_grad[slot][r][c] = local_inv[c][r];
                }
            }
        }
    }
    cb.ov_origin[0] = env.overlay.world_origin.x; cb.ov_origin[1] = env.overlay.world_origin.z;
    cb.ov_origin[2] = env.overlay.world_size.x; cb.ov_origin[3] = env.overlay.world_size.z;
    cb.ov_dim[0] = static_cast<float>(env.overlay.width);
    cb.ov_dim[1] = static_cast<float>(env.overlay.height);
    cb.ov_dim[2] = env.overlay.band_width;
    cb.ov_dim[3] = env.overlay.strength;
    cb.sky_zenith[0] = env.sky_zenith.x; cb.sky_zenith[1] = env.sky_zenith.y; cb.sky_zenith[2] = env.sky_zenith.z;
    cb.sky_horizon[0] = env.fog_color.x; cb.sky_horizon[1] = env.fog_color.y; cb.sky_horizon[2] = env.fog_color.z;
    cb.sky_ground[0] = env.sky_ground.x; cb.sky_ground[1] = env.sky_ground.y; cb.sky_ground[2] = env.sky_ground.z;
    cb.screen[0] = static_cast<float>(height);
    cb.screen[1] = static_cast<float>(width);
    cb.hi_color[0] = env.overlay.highlight_color.x;
    cb.hi_color[1] = env.overlay.highlight_color.y;
    cb.hi_color[2] = env.overlay.highlight_color.z;
    cb.hi_color[3] = 1.0f;

    // 相机世界空间基向量（由视图矩阵前三行提取：right / up / -forward）。
    const Vec3 cam_right(view.m[0][0], view.m[0][1], view.m[0][2]);
    const Vec3 cam_up(view.m[1][0], view.m[1][1], view.m[1][2]);
    const Vec3 cam_fwd(-view.m[2][0], -view.m[2][1], -view.m[2][2]);
    const float tan_half = (projection.m[1][1] != 0.0f) ? 1.0f / projection.m[1][1] : 1.0f;
    const float aspect = (projection.m[0][0] != 0.0f) ? projection.m[1][1] / projection.m[0][0]
                                                       : (height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1.0f);
    cb.cam_right[0] = cam_right.x; cb.cam_right[1] = cam_right.y; cb.cam_right[2] = cam_right.z;
    cb.cam_right[3] = tan_half;
    cb.cam_up[0] = cam_up.x; cb.cam_up[1] = cam_up.y; cb.cam_up[2] = cam_up.z; cb.cam_up[3] = aspect;
    cb.cam_fwd[0] = cam_fwd.x; cb.cam_fwd[1] = cam_fwd.y; cb.cam_fwd[2] = cam_fwd.z; cb.cam_fwd[3] = 0.0f;
    cb.sun_disc[0] = env.sun_disc_color.x; cb.sun_disc[1] = env.sun_disc_color.y;
    cb.sun_disc[2] = env.sun_disc_color.z; cb.sun_disc[3] = env.sun_brightness;
    cb.sun_halo[0] = env.sun_halo_color.x; cb.sun_halo[1] = env.sun_halo_color.y;
    cb.sun_halo[2] = env.sun_halo_color.z; cb.sun_halo[3] = env.sun_halo_alpha;
    cb.sun_visual[0] = env.sun_disc_scale; cb.sun_visual[1] = env.sun_halo_scale;
    cb.sun_visual[2] = env.sun_rays; cb.sun_visual[3] = 0.0f;
    cb.sun_rays[0] = env.sun_ray_length; cb.sun_rays[1] = env.sun_ray_density;
    cb.sun_rays[2] = 0.0f; cb.sun_rays[3] = 0.0f;
    cb.cloud_color[0] = env.cloud_color.x; cb.cloud_color[1] = env.cloud_color.y;
    cb.cloud_color[2] = env.cloud_color.z; cb.cloud_color[3] = env.cloud_light;
    cb.cloud_shape[0] = env.cloud_size; cb.cloud_shape[1] = env.cloud_density;
    cb.cloud_shape[2] = env.cloud_thickness; cb.cloud_shape[3] = env.cloud_clarity;

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(cb_frame, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_frame, 0);
    }

    ID3D11RenderTargetView* rtvs[1] = {color_view};
    context->OMSetRenderTargets(1, rtvs, depth_view);
    const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    context->ClearRenderTargetView(color_view, clear);
    context->ClearDepthStencilView(depth_view, D3D11_CLEAR_DEPTH, 1.0f, 0);
    D3D11_VIEWPORT vprt = {0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
    context->RSSetViewports(1, &vprt);
    context->RSSetState(rs);
    context->OMSetBlendState(bs, nullptr, 0xFFFFFFFF);
    context->VSSetConstantBuffers(0, 1, &cb_frame);
    context->PSSetConstantBuffers(0, 1, &cb_frame);
    context->PSSetConstantBuffers(1, 1, &cb_draw);

    if (env.mode >= RenderMode::GlobalMap) {
        ID3D11ShaderResourceView* maps[] = {shadow_srv, local_shadow_srv, near_shadow_srv, ground_shadow_srv};
        context->PSSetShaderResources(6, 4, maps);
    }
    // 天空和深度图诊断共用全屏三角形。
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(sky_vs, nullptr, 0);
    context->PSSetShader(sky_ps, nullptr, 0);
    context->OMSetDepthStencilState(dss_test, 0);
    context->Draw(3, 0);
    profiler.draw(3);
}
ID3D11Buffer* Rasterizer::GpuBackend::cachedMeshBuffer(const Mesh& mesh, UINT vertex_count) {
    CachedMeshVB& cache = static_meshes_[&mesh];
    const bool cache_hit = cache.vb && cache.revision == mesh.revision && cache.vertex_count == vertex_count;
    if (cache_hit) return cache.vb;

    std::vector<MeshVertex> verts(vertex_count);
    for (size_t i = 0; i < vertex_count; ++i) {
        const Vertex& v = mesh.vertices[mesh.indices[i]];
        MeshVertex& mv = verts[i];
        mv.pos[0] = v.position.x; mv.pos[1] = v.position.y; mv.pos[2] = v.position.z;
        mv.nrm[0] = v.normal.x; mv.nrm[1] = v.normal.y; mv.nrm[2] = v.normal.z;
        mv.col[0] = v.color.x; mv.col[1] = v.color.y; mv.col[2] = v.color.z;
    }
    if (cache.capacity < vertex_count) {
        if (cache.vb) {
            cache.vb->Release();
            cache.vb = nullptr;
        }
        D3D11_BUFFER_DESC vbd = {};
        vbd.Usage = D3D11_USAGE_DEFAULT;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.ByteWidth = sizeof(MeshVertex) * vertex_count;
        if (FAILED(device->CreateBuffer(&vbd, nullptr, &cache.vb))) return nullptr;
        cache.capacity = vertex_count;
    }
    D3D11_BOX box = {0, 0, 0, static_cast<UINT>(sizeof(MeshVertex) * vertex_count), 1, 1};
    context->UpdateSubresource(cache.vb, 0, &box, verts.data(), 0, 0);
    cache.revision = mesh.revision;
    cache.vertex_count = vertex_count;
    return cache.vb;
}

bool Rasterizer::GpuBackend::ensureInstanceBuffer(UINT instance_count) {
    if (instance_count <= vb_instance_capacity) return true;
    UINT next_capacity = std::max<UINT>(64, vb_instance_capacity);
    while (next_capacity < instance_count) next_capacity *= 2;
    if (vb_instance) {
        vb_instance->Release();
        vb_instance = nullptr;
    }
    D3D11_BUFFER_DESC ibd = {};
    ibd.Usage = D3D11_USAGE_DYNAMIC;
    ibd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    ibd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ibd.ByteWidth = sizeof(InstanceVertex) * next_capacity;
    if (FAILED(device->CreateBuffer(&ibd, nullptr, &vb_instance))) {
        vb_instance_capacity = 0;
        return false;
    }
    vb_instance_capacity = next_capacity;
    return true;
}

bool Rasterizer::GpuBackend::beginShadowTarget(const Mat4& vp, ID3D11DepthStencilView* dsv, int map_size,
                                               int unbind_slot) {
    if (!dsv || !cb_shadow || !shadow_mesh_vs || !shadow_inst_vs) return false;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(cb_shadow, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    std::memcpy(mapped.pData, vp.m, sizeof(vp.m));
    context->Unmap(cb_shadow, 0);
    ID3D11ShaderResourceView* null_srv = nullptr;
    context->PSSetShaderResources(unbind_slot, 1, &null_srv);
    context->OMSetRenderTargets(0, nullptr, dsv);
    D3D11_VIEWPORT svp = {0.0f, 0.0f, static_cast<float>(map_size), static_cast<float>(map_size), 0.0f, 1.0f};
    context->RSSetViewports(1, &svp);
    context->RSSetState(rs);
    context->OMSetDepthStencilState(dss_write, 0);
    context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    context->VSSetConstantBuffers(2, 1, &cb_shadow);
    context->PSSetShader(nullptr, nullptr, 0);
    context->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    in_shadow_pass_ = true;
    return true;
}

bool Rasterizer::GpuBackend::shadowBegin(const ShadeEnv& env) {
    shadow_rendered_ = computeSunShadowVPEx(env.sun, env.shadow_center, env.shadow_extent, env.shadow_extent,
                                             &shadow_vp_) &&
                       beginShadowTarget(shadow_vp_, shadow_dsv, shadow_map_size_, 6);
    return shadow_rendered_;
}

bool Rasterizer::GpuBackend::nearShadowBegin(const ShadeEnv& env) {
    near_shadow_rendered_ = env.shadow_near_extent > 10.0f &&
        computeSunShadowVPStable(env.sun, env.shadow_near_center, env.shadow_near_extent, nearShadowDepthHalf(env),
                                 kNearShadowSize, &near_shadow_vp_) &&
        beginShadowTarget(near_shadow_vp_, near_shadow_dsv, kNearShadowSize, 8);
    return near_shadow_rendered_;
}

bool Rasterizer::GpuBackend::groundShadowBegin(const ShadeEnv& env, const Vec3& center, float extent) {
    ground_shadow_rendered_ = false;
    const Vec3 dir = env.sun.direction;
    if (env.sun.intensity <= 1e-4f || extent <= 0.0f || dir.y >= -0.02f) return false;
    if (!ground_shadow_init_attempted_) {
        ground_shadow_init_attempted_ = true;
        D3D11_TEXTURE2D_DESC desc = {};
        D3D11_DEPTH_STENCIL_VIEW_DESC depth_desc = {};
        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {};
        shadow_tex->GetDesc(&desc);
        shadow_dsv->GetDesc(&depth_desc);
        shadow_srv->GetDesc(&srv_desc);
        ID3D11Texture2D* tex = nullptr;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &tex)) ||
            FAILED(device->CreateDepthStencilView(tex, &depth_desc, &ground_shadow_dsv)) ||
            FAILED(device->CreateShaderResourceView(tex, &srv_desc, &ground_shadow_srv))) {
            release(ground_shadow_dsv);
            release(ground_shadow_srv);
            LOG_FILE_WARN("GPU: ground shadow unavailable, using sun cascades");
        }
        release(tex);
    }
    if (!ground_shadow_srv) return false;

    // 同一条光线上的点共用 (x - y * dx/dy, z - y * dz/dy)，地面纹素不随太阳高度拉伸。
    const float texel = 2.0f * extent / static_cast<float>(shadow_map_size_);
    const float sx = dir.x / dir.y;
    const float sz = dir.z / dir.y;
    const float cx = std::round((center.x - sx * center.y) / texel) * texel;
    const float cz = std::round((center.z - sz * center.y) / texel) * texel;
    const float depth_scale = 0.5f / nearShadowDepthHalf(env);
    Mat4 vp;
    vp.m[0][0] = 1.0f / extent;
    vp.m[0][1] = -sx / extent;
    vp.m[0][3] = -cx / extent;
    vp.m[1][1] = -sz / extent;
    vp.m[1][2] = 1.0f / extent;
    vp.m[1][3] = -cz / extent;
    vp.m[2][1] = -depth_scale;
    vp.m[2][2] = 0.0f;
    vp.m[2][3] = 0.5f + center.y * depth_scale;
    ground_shadow_vp_ = vp;
    ground_shadow_rendered_ = beginShadowTarget(vp, ground_shadow_dsv, shadow_map_size_, 9);
    return ground_shadow_rendered_;
}

bool Rasterizer::GpuBackend::localShadowBegin(const ShadeEnv& env, int light_index, int shadow_slot, int face) {
    if (!local_shadow_srv || light_index < 0 || light_index >= static_cast<int>(env.lights.size())) return false;
    if (shadow_slot < 0 || shadow_slot >= kLocalShadowSlots) return false;
    const Light& light = env.lights[static_cast<size_t>(light_index)];
    Mat4 vp;
    int layer = shadow_slot * kLocalShadowLayersPerSlot + 6;
    if (light.type == LightType::Point) {
        if (face < 0 || face >= 6 || !local_shadow_dsv[shadow_slot * kLocalShadowLayersPerSlot + face]) return false;
        Vec3 forward(1.0f, 0.0f, 0.0f), up(0.0f, 1.0f, 0.0f);
        pointLightFaceBasis(face, &forward, &up);
        const float near_plane = 0.5f;
        const float far_plane = light.radius > 1.0f ? light.radius : 1.0f;
        const Mat4 proj = makeD3DPerspective(90.0f * kDegToRad, 1.0f, near_plane, far_plane);
        const Mat4 view = Mat4::lookAt(light.position, light.position + forward, up);
        vp = proj * view;
        layer = shadow_slot * kLocalShadowLayersPerSlot + face;
    } else {
        float bias = 0.0f;
        if (!computeLocalShadowVP(light, &vp, &bias)) return false;
    }
    if (layer < 0 || layer >= kLocalShadowLayerCount || !local_shadow_dsv[layer]) return false;
    ShadowCB cb = {};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) cb.vp[r * 4 + c] = vp.m[r][c];
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(cb_shadow, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_shadow, 0);
    }
    ID3D11ShaderResourceView* null_srv = nullptr;
    context->PSSetShaderResources(7, 1, &null_srv);
    context->OMSetRenderTargets(0, nullptr, local_shadow_dsv[layer]);
    D3D11_VIEWPORT svp = {0.0f, 0.0f, static_cast<float>(kLocalShadowSize), static_cast<float>(kLocalShadowSize), 0.0f,
                          1.0f};
    context->RSSetViewports(1, &svp);
    context->RSSetState(rs);
    context->OMSetDepthStencilState(dss_write, 0);
    context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    context->VSSetConstantBuffers(2, 1, &cb_shadow);
    context->PSSetShader(nullptr, nullptr, 0);
    context->ClearDepthStencilView(local_shadow_dsv[layer], D3D11_CLEAR_DEPTH, 1.0f, 0);
    in_shadow_pass_ = true;
    return true;
}

void Rasterizer::GpuBackend::shadowDrawMesh(const Mesh& mesh) {
    if (!in_shadow_pass_) return;
    const size_t tri_count = mesh.indices.size() / 3;
    if (tri_count == 0) return;
    const size_t vertex_count_sz = tri_count * 3;
    if (vertex_count_sz > 4000000) return;
    const UINT vertex_count = static_cast<UINT>(vertex_count_sz);
    ID3D11Buffer* bound_vb = nullptr;
    if (mesh.revision > 0) {
        bound_vb = cachedMeshBuffer(mesh, vertex_count);
        if (!bound_vb) return;
    } else {
        if (vertex_count > 400000) return;
        std::vector<MeshVertex> verts(vertex_count);
        for (size_t i = 0; i < vertex_count; ++i) {
            const Vertex& v = mesh.vertices[mesh.indices[i]];
            MeshVertex& mv = verts[i];
            mv.pos[0] = v.position.x; mv.pos[1] = v.position.y; mv.pos[2] = v.position.z;
            mv.nrm[0] = v.normal.x; mv.nrm[1] = v.normal.y; mv.nrm[2] = v.normal.z;
            mv.col[0] = v.color.x; mv.col[1] = v.color.y; mv.col[2] = v.color.z;
        }
        D3D11_BOX box = {0, 0, 0, static_cast<UINT>(sizeof(MeshVertex) * vertex_count), 1, 1};
        context->UpdateSubresource(vb_mesh, 0, &box, verts.data(), 0, 0);
        bound_vb = vb_mesh;
    }
    const UINT stride = sizeof(MeshVertex);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, &bound_vb, &stride, &offset);
    context->IASetInputLayout(shadow_mesh_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadow_mesh_vs, nullptr, 0);
    context->PSSetShader(nullptr, nullptr, 0);
    context->Draw(vertex_count, 0);
    profiler.draw(vertex_count);
}

void Rasterizer::GpuBackend::shadowDrawInstancedMesh(const Mesh& base_mesh,
                                                     const std::vector<MeshInstance>& instances) {
    if (!in_shadow_pass_ || instances.empty()) return;
    const size_t tri_count = base_mesh.indices.size() / 3;
    if (tri_count == 0) return;
    const size_t vertex_count_sz = tri_count * 3;
    if (vertex_count_sz > 4000000) return;
    const UINT vertex_count = static_cast<UINT>(vertex_count_sz);
    ID3D11Buffer* base_vb = cachedMeshBuffer(base_mesh, vertex_count);
    if (!base_vb) return;
    std::vector<InstanceVertex> data;
    data.reserve(instances.size());
    for (const MeshInstance& inst : instances) {
        if (inst.unlit) continue;
        data.push_back(makeInstanceVertex(inst));
    }
    const UINT shadow_count = static_cast<UINT>(data.size());
    if (shadow_count == 0) return;
    if (!ensureInstanceBuffer(shadow_count)) return;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(vb_instance, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, data.data(), data.size() * sizeof(InstanceVertex));
    context->Unmap(vb_instance, 0);
    ID3D11Buffer* buffers[2] = {base_vb, vb_instance};
    const UINT strides[2] = {sizeof(MeshVertex), sizeof(InstanceVertex)};
    const UINT offsets[2] = {0, 0};
    context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
    context->IASetInputLayout(shadow_inst_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadow_inst_vs, nullptr, 0);
    context->PSSetShader(nullptr, nullptr, 0);
    context->DrawInstanced(vertex_count, shadow_count, 0, 0);
    profiler.draw(vertex_count, shadow_count);
}

void Rasterizer::GpuBackend::shadowEnd() {
    in_shadow_pass_ = false;
}

void Rasterizer::GpuBackend::drawMesh(const Mesh& mesh, const Material& material) {
    flushLines();
    const size_t tri_count = mesh.indices.size() / 3;
    if (tri_count == 0) return;
    // 顶点缓冲按需动态扩容；不能再按固定小上限直接丢弃网格，
    // 否则行政区边界合并/挖洞后边界网格略变大就会整批消失。
    const size_t vertex_count_sz = tri_count * 3;
    if (vertex_count_sz > 4000000) {
        LOG_FILE_WARN("GPU mesh too large: {} triangles", tri_count);
        return;
    }
    const UINT vertex_count = static_cast<UINT>(vertex_count_sz);

    ID3D11Buffer* bound_vb = nullptr;
    // 静态网格缓存：地形/行政区边界等「原地复用、revision 递增」的网格按 Mesh 对象地址各自缓存，
    // 修订号不变就不展开、不上传；否则每帧上传十几 MB 边界网格会严重拖慢帧率。
    // 物体等临时网格 revision 为 0，地址可能复用，不能按地址缓存，走每帧临时缓冲。
    const bool cacheable = mesh.revision > 0;
    if (cacheable) {
        bound_vb = cachedMeshBuffer(mesh, vertex_count);
        if (!bound_vb) return;
    } else {
        if (vertex_count > 400000) {
            LOG_FILE_WARN("GPU dynamic mesh too large: {} triangles", tri_count);
            return;
        }
        std::vector<MeshVertex> verts(vertex_count);
        for (size_t i = 0; i < vertex_count; ++i) {
            const Vertex& v = mesh.vertices[mesh.indices[i]];
            MeshVertex& mv = verts[i];
            mv.pos[0] = v.position.x; mv.pos[1] = v.position.y; mv.pos[2] = v.position.z;
            mv.nrm[0] = v.normal.x; mv.nrm[1] = v.normal.y; mv.nrm[2] = v.normal.z;
            mv.col[0] = v.color.x; mv.col[1] = v.color.y; mv.col[2] = v.color.z;
        }
        D3D11_BOX box = {0, 0, 0, static_cast<UINT>(sizeof(MeshVertex) * vertex_count), 1, 1};
        context->UpdateSubresource(vb_mesh, 0, &box, verts.data(), 0, 0);
        bound_vb = vb_mesh;
    }
    if (!bound_vb) return;

    D3D11_MAPPED_SUBRESOURCE mapped = {};

    DrawCB cb = {};
    cb.albedo[0] = material.albedo.x; cb.albedo[1] = material.albedo.y; cb.albedo[2] = material.albedo.z;
    cb.albedo[3] = material.alpha;
    cb.draw[0] = material.specular;
    cb.draw[1] = material.shininess;
    cb.draw[2] = material.unlit ? 1.0f : 0.0f;
    cb.draw[3] = material.use_vertex_color ? 1.0f : 0.0f;
    cb.flags[0] = material.ground_overlay ? 1.0f : 0.0f;
    cb.flags[2] = material.receive_ground_shadow ? 1.0f : 0.0f;
    if (SUCCEEDED(context->Map(cb_draw, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_draw, 0);
    }

    const UINT stride = sizeof(MeshVertex);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, &bound_vb, &stride, &offset);
    context->IASetInputLayout(mesh_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(mesh_vs, nullptr, 0);
    context->PSSetShader(mesh_ps, nullptr, 0);
    ID3D11ShaderResourceView* srvs[10] = {ov_srv, dist_srv, hi_srv, light_srv, tile_header_srv, tile_index_srv,
                                          shadow_srv, local_shadow_srv, near_shadow_srv, ground_shadow_srv};
    context->PSSetShaderResources(0, 10, srvs);
    context->PSSetSamplers(0, 1, &samp);
    context->PSSetSamplers(1, 1, &samp_cmp);
    context->PSSetSamplers(2, 1, &samp_cmp_point);
    if (!material.depth_test) {
        context->OMSetDepthStencilState(dss_none, 0);
    } else {
        context->OMSetDepthStencilState(material.alpha >= 0.999f ? dss_write : dss_test, 0);
    }
    context->Draw(vertex_count, 0);
    profiler.draw(vertex_count);
}

void Rasterizer::GpuBackend::drawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    flushLines();
    if (instances.empty()) return;
    if (!instance_layout || !mesh_inst_vs) {
        LOG_FILE_ERROR("GPU: instanced pipeline not initialized");
        return;
    }
    const size_t tri_count = base_mesh.indices.size() / 3;
    if (tri_count == 0) return;
    const size_t vertex_count_sz = tri_count * 3;
    if (vertex_count_sz > 4000000) {
        LOG_FILE_WARN("GPU instanced mesh too large: {} triangles", tri_count);
        return;
    }
    const UINT vertex_count = static_cast<UINT>(vertex_count_sz);
    ID3D11Buffer* base_vb = cachedMeshBuffer(base_mesh, vertex_count);
    if (!base_vb) return;

    const UINT instance_count = static_cast<UINT>(instances.size());
    if (!ensureInstanceBuffer(instance_count)) return;

    std::vector<InstanceVertex> data(instance_count);
    for (UINT i = 0; i < instance_count; ++i) {
        data[i] = makeInstanceVertex(instances[i]);
    }

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(vb_instance, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, data.data(), static_cast<size_t>(instance_count) * sizeof(InstanceVertex));
    context->Unmap(vb_instance, 0);

    DrawCB cb = {};
    cb.albedo[0] = 1.0f; cb.albedo[1] = 1.0f; cb.albedo[2] = 1.0f; cb.albedo[3] = 1.0f;
    cb.flags[1] = 1.0f;  // 实例化材质从逐实例数据读取
    if (SUCCEEDED(context->Map(cb_draw, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_draw, 0);
    }

    ID3D11Buffer* buffers[2] = {base_vb, vb_instance};
    const UINT strides[2] = {sizeof(MeshVertex), sizeof(InstanceVertex)};
    const UINT offsets[2] = {0, 0};
    context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
    context->IASetInputLayout(instance_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(mesh_inst_vs, nullptr, 0);
    context->PSSetShader(mesh_ps, nullptr, 0);
    ID3D11ShaderResourceView* srvs[9] = {ov_srv,          dist_srv,           hi_srv,
                                         light_srv,       tile_header_srv,    tile_index_srv,
                                         shadow_srv,      local_shadow_srv,   near_shadow_srv};
    context->PSSetShaderResources(0, 9, srvs);
    context->PSSetSamplers(0, 1, &samp);
    context->PSSetSamplers(1, 1, &samp_cmp);
    context->PSSetSamplers(2, 1, &samp_cmp_point);
    context->OMSetDepthStencilState(dss_write, 0);
    context->DrawInstanced(vertex_count, instance_count, 0, 0);
    profiler.draw(vertex_count, instance_count);
}

void Rasterizer::GpuBackend::drawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha,
                                      bool depth_test, float offset_x, float offset_y) {
    constexpr size_t kMaxLineVerts = 2 * 65536;
    if (pending_lines_.size() + 2 > kMaxLineVerts ||
        (pending_line_depth_set_ && pending_line_depth_ != depth_test)) {
        flushLines();
    }
    if (pending_lines_.empty()) {
        pending_line_depth_ = depth_test;
        pending_line_depth_set_ = true;
    }
    pending_lines_.push_back(LineVertex{a.x, a.y, a.z, color.x, color.y, color.z, alpha, offset_x, offset_y});
    pending_lines_.push_back(LineVertex{b.x, b.y, b.z, color.x, color.y, color.z, alpha, offset_x, offset_y});
}

void Rasterizer::GpuBackend::flushLines() {
    if (pending_lines_.empty()) return;
    if (!context || !vb_line) {
        pending_lines_.clear();
        pending_line_depth_set_ = false;
        return;
    }
    const UINT count = static_cast<UINT>(pending_lines_.size());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(vb_line, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        pending_lines_.clear();
        pending_line_depth_set_ = false;
        return;
    }
    std::memcpy(mapped.pData, pending_lines_.data(), pending_lines_.size() * sizeof(LineVertex));
    context->Unmap(vb_line, 0);

    const UINT stride = sizeof(LineVertex);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, &vb_line, &stride, &offset);
    context->IASetInputLayout(line_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    context->VSSetShader(line_vs, nullptr, 0);
    context->PSSetShader(line_ps, nullptr, 0);
    context->OMSetDepthStencilState(pending_line_depth_ ? dss_test : dss_none, 0);
    context->Draw(count, 0);
    profiler.draw(0);
    pending_lines_.clear();
    pending_line_depth_set_ = false;
}

void Rasterizer::GpuBackend::end(std::vector<unsigned char>* out, int* out_w, int* out_h) {
    flushLines();
    profiler.mark(context, RenderPass::Scene);
    if (!out || !out_w || !out_h || !staging) return;
    if (sample_count > 1 && resolve_target) {
        context->ResolveSubresource(resolve_target, 0, color_target, 0, DXGI_FORMAT_B8G8R8A8_UNORM);
        context->CopyResource(staging, resolve_target);
    } else {
        context->CopyResource(staging, color_target);
    }
    profiler.mark(context, RenderPass::Resolve);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) return;
    const size_t row = static_cast<size_t>(width) * 4;
    profiler.readback(row * height);
    out->resize(row * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        std::memcpy(out->data() + static_cast<size_t>(y) * row,
                    static_cast<const unsigned char*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, row);
    }
    context->Unmap(staging, 0);
    *out_w = width;
    *out_h = height;
    applyFxaaBgra(out->data(), width, height);
    applyFxaaBgra(out->data(), width, height);
}

// GPU 画布回读后的轻量 FXAA：只平滑高对比边缘（阴影边界、几何轮廓），不改变物体与阴影在世界空间的形状。
void Rasterizer::GpuBackend::applyFxaaBgra(unsigned char* pixels, int w, int h) {
    if (!pixels || w < 3 || h < 3) return;
    const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
    if (fxaa_src_.size() != count * 4) fxaa_src_.resize(count * 4);
    if (fxaa_luma_.size() != count) fxaa_luma_.resize(count);
    std::memcpy(fxaa_src_.data(), pixels, count * 4);
    auto lumaOfBytes = [](const unsigned char* p) {
        const float r = static_cast<float>(p[2]) / 255.0f;
        const float g = static_cast<float>(p[1]) / 255.0f;
        const float b = static_cast<float>(p[0]) / 255.0f;
        return std::sqrt(std::max(0.0f, 0.299f * r + 0.587f * g + 0.114f * b));
    };
    const int blocks = std::max(1, std::min(h, TaskPool::instance().threadCount() * 4));
    TaskPool::instance().parallelFor(blocks, [&](int block) {
        const int y0 = h * block / blocks;
        const int y1 = h * (block + 1) / blocks;
        for (int y = y0; y < y1; ++y) {
            for (int x = 0; x < w; ++x) {
                const size_t i = static_cast<size_t>(y) * w + x;
                fxaa_luma_[i] = lumaOfBytes(fxaa_src_.data() + i * 4);
            }
        }
    });
    auto lumaAt = [&](int x, int y) { return fxaa_luma_[static_cast<size_t>(y) * w + x]; };
    auto sampleAt = [&](int x, int y) { return fxaa_src_.data() + (static_cast<size_t>(y) * w + x) * 4; };
    TaskPool::instance().parallelFor(blocks, [&](int block) {
        const int y0 = std::max(1, h * block / blocks);
        const int y1 = std::max(y0, std::min(h - 1, h * (block + 1) / blocks));
        for (int y = y0; y < y1; ++y) {
            for (int x = 1; x + 1 < w; ++x) {
                const size_t i = static_cast<size_t>(y) * w + x;
                const float lm = fxaa_luma_[i];
                const float ln = fxaa_luma_[i - w];
                const float ls = fxaa_luma_[i + w];
                const float le = fxaa_luma_[i + 1];
                const float lw = fxaa_luma_[i - 1];
                const float lmin = std::min(std::min(ln, ls), std::min(std::min(le, lw), lm));
                const float lmax = std::max(std::max(ln, ls), std::max(std::max(le, lw), lm));
                const float contrast = lmax - lmin;
                if (contrast < std::max(0.025f, lmax * 0.07f)) continue;
                const float lnw = lumaAt(x - 1, y - 1);
                const float lne = lumaAt(x + 1, y - 1);
                const float lsw = lumaAt(x - 1, y + 1);
                const float lse = lumaAt(x + 1, y + 1);
                float dir_x = -((lnw + lne) - (lsw + lse));
                float dir_y = (lnw + lsw) - (lne + lse);
                const float reduce = std::max((lnw + lne + lsw + lse) * 0.03125f, 1.0f / 128.0f);
                const float rcp_min = 1.0f / (std::min(std::fabs(dir_x), std::fabs(dir_y)) + reduce);
                dir_x = std::clamp(dir_x * rcp_min, -8.0f, 8.0f);
                dir_y = std::clamp(dir_y * rcp_min, -8.0f, 8.0f);
                auto tap = [&](float k) -> const unsigned char* {
                    int sx = static_cast<int>(std::lround(static_cast<float>(x) + dir_x * k));
                    int sy = static_cast<int>(std::lround(static_cast<float>(y) + dir_y * k));
                    sx = std::clamp(sx, 0, w - 1);
                    sy = std::clamp(sy, 0, h - 1);
                    return sampleAt(sx, sy);
                };
                const unsigned char* a0 = tap(-1.0f / 6.0f);
                const unsigned char* a1 = tap(1.0f / 6.0f);
                const unsigned char* b0 = tap(-0.5f);
                const unsigned char* b1 = tap(0.5f);
                unsigned char rgb_a[4];
                unsigned char rgb_b[4];
                for (int c = 0; c < 3; ++c) {
                    rgb_a[c] = static_cast<unsigned char>((static_cast<int>(a0[c]) + static_cast<int>(a1[c])) / 2);
                    rgb_b[c] = static_cast<unsigned char>(
                        (static_cast<int>(rgb_a[c]) * 2 + static_cast<int>(b0[c]) + static_cast<int>(b1[c])) / 4);
                }
                rgb_a[3] = rgb_b[3] = 255;
                const float luma_b = lumaOfBytes(rgb_b);
                const unsigned char* pick = (luma_b < lmin || luma_b > lmax) ? rgb_a : rgb_b;
                unsigned char* dst = pixels + i * 4;
                dst[0] = pick[0];
                dst[1] = pick[1];
                dst[2] = pick[2];
                dst[3] = pick[3];
            }
        }
    });
}

void Rasterizer::GpuBackend::shutdown() {
    release(ov_srv); release(ov_tex); release(dist_srv); release(dist_tex);
    release(hi_srv); release(hi_tex);
    release(light_srv); release(light_buffer);
    release(tile_header_srv); release(tile_header_buffer);
    release(tile_index_srv); release(tile_index_buffer);
    release(samp);
    release(samp_cmp);
    release(samp_cmp_point);
    release(bs); release(dss_write); release(dss_test); release(dss_none); release(rs);
    release(vb_mesh); release(vb_instance); release(vb_line); release(cb_frame); release(cb_draw);
    release(cb_shadow); release(shadow_srv); release(shadow_dsv); release(shadow_tex);
    release(near_shadow_srv); release(near_shadow_dsv); release(near_shadow_tex);
    release(ground_shadow_srv); release(ground_shadow_dsv);
    release(local_shadow_srv);
    for (int layer = 0; layer < kLocalShadowLayerCount; ++layer) release(local_shadow_dsv[layer]);
    release(local_shadow_tex);
    release(shadow_mesh_layout); release(shadow_inst_layout);
    release(shadow_mesh_vs); release(shadow_inst_vs);
    release(mesh_layout); release(instance_layout); release(line_layout);
    release(mesh_ps); release(mesh_vs); release(mesh_inst_vs); release(line_ps); release(line_vs);
    release(staging); release(resolve_target); release(depth_view); release(depth_target); release(color_view); release(color_target);
    for (auto& entry : static_meshes_) {
        if (entry.second.vb) entry.second.vb->Release();
    }
    static_meshes_.clear();
    release(context); release(device);
}

Rasterizer::Rasterizer() : gpu_(new GpuBackend()) {}
Rasterizer::~Rasterizer() {
    if (gpu_) {
        gpu_->shutdown();
        gpu_.reset();
    }
}

bool Rasterizer::copyGpuCanvasTo(unsigned char* surface, int surface_w, int surface_h, int offset_x,
                                 int offset_y) const {
    if (!gpu_ready_ || gpu_canvas_.empty() || !surface) return false;
    for (int y = 0; y < gpu_h_; ++y) {
        const int dy = offset_y + y;
        if (dy < 0 || dy >= surface_h) continue;
        const unsigned char* src = gpu_canvas_.data() + static_cast<size_t>(y) * gpu_w_ * 4;
        unsigned char* dst = surface + (static_cast<size_t>(dy) * surface_w + offset_x) * 4;
        std::memcpy(dst, src, static_cast<size_t>(gpu_w_) * 4);
    }
    return true;
}

void Rasterizer::beginProfile(bool enabled) {
    if (!gpu_) return;
    if (enabled && !gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    gpu_->profiler.begin(gpu_->ready ? gpu_->device : nullptr, gpu_->context, enabled);
}

void Rasterizer::markPass(RenderPass pass) {
    if (gpu_) gpu_->profiler.mark(gpu_->context, pass);
}

RenderProfile Rasterizer::finishProfile(const RenderProfile& info) {
    return gpu_ ? gpu_->profiler.finish(gpu_->context, info) : info;
}

bool Rasterizer::gpuBegin(int width, int height, const ShadeEnv& env, const Mat4& view, const Mat4& projection) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return false;
    if (!gpu_->ensureSize(width, height)) return false;
    gpu_->begin(env, view, projection);
    return true;
}

void Rasterizer::gpuDrawMesh(const Mesh& mesh, const Material& material) {
    if (gpu_ && gpu_->ready) gpu_->drawMesh(mesh, material);
}

void Rasterizer::gpuDrawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    if (gpu_ && gpu_->ready) gpu_->drawInstancedMesh(base_mesh, instances);
}

void Rasterizer::gpuDrawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha, bool depth_test,
                             float offset_x, float offset_y) {
    if (gpu_ && gpu_->ready) gpu_->drawLine(a, b, color, alpha, depth_test, offset_x, offset_y);
}

void Rasterizer::gpuEnd() {
    if (gpu_ && gpu_->ready) gpu_->end(&gpu_canvas_, &gpu_w_, &gpu_h_);
}

bool Rasterizer::beginShadow(const ShadeEnv& env) { return gpuBeginShadow(env); }

bool Rasterizer::beginNearShadow(const ShadeEnv& env) { return gpuBeginNearShadow(env); }

bool Rasterizer::beginGroundShadow(const ShadeEnv& env, const Vec3& center, float extent) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    return gpu_->ready && gpu_->groundShadowBegin(env, center, extent);
}

void Rasterizer::drawShadowMesh(const Mesh& mesh) { gpuDrawShadowMesh(mesh); }

void Rasterizer::drawShadowInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    gpuDrawShadowInstancedMesh(base_mesh, instances);
}

void Rasterizer::endShadow() { gpuEndShadow(); }

bool Rasterizer::gpuBeginShadow(const ShadeEnv& env) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return false;
    return gpu_->shadowBegin(env);
}

bool Rasterizer::gpuBeginNearShadow(const ShadeEnv& env) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return false;
    return gpu_->nearShadowBegin(env);
}

bool Rasterizer::beginLocalShadow(const ShadeEnv& env, int light_index, int shadow_slot, int face) {
    return gpuBeginLocalShadow(env, light_index, shadow_slot, face);
}

bool Rasterizer::gpuBeginLocalShadow(const ShadeEnv& env, int light_index, int shadow_slot, int face) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return false;
    return gpu_->localShadowBegin(env, light_index, shadow_slot, face);
}

void Rasterizer::gpuDrawShadowMesh(const Mesh& mesh) {
    if (gpu_ && gpu_->ready) gpu_->shadowDrawMesh(mesh);
}

void Rasterizer::gpuDrawShadowInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    if (gpu_ && gpu_->ready) gpu_->shadowDrawInstancedMesh(base_mesh, instances);
}

void Rasterizer::gpuEndShadow() {
    if (gpu_ && gpu_->ready) gpu_->shadowEnd();
}
}  // namespace core
}  // namespace cec
