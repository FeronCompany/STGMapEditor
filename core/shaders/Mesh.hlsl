#include "Common.hlsli"
#include "Shadows.hlsli"
#include "Surface.hlsli"
#include "MaterialShading.hlsli"

struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float3 col : COLOR; };

VSOut VS_Mesh(VSIn v)
{
    VSOut o = (VSOut)0;
    o.pos = mul(g_viewProj, float4(v.pos, 1.0));
    o.wpos = v.pos; o.nrm = v.nrm; o.col = v.col;
    o.instColor = float4(0.0, 0.0, 0.0, 0.0);
    o.instDraw = 0;
    o.material = float4(-1, 0.7, 1, 0);
    o.uv = v.pos.xz;
    o.tangent = float4(1,0,0,1);
    o.previous = mul(g_previousVP, float4(v.pos, 1));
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
    float2 uv : TEXCOORD0;
    float4 tangent : TANGENT;
    float4 material : SURFACE;
    float4 p0 : PREV0; float4 p1 : PREV1; float4 p2 : PREV2; float4 p3 : PREV3;
};

VSOut VS_MeshInstanced(VSInstIn v)
{
    VSOut o = (VSOut)0;
    row_major float4x4 model = float4x4(v.m0, v.m1, v.m2, v.m3);
    float4 wp = mul(model, float4(v.pos, 1.0));
    o.pos = mul(g_viewProj, wp);
    o.previous = mul(g_previousVP, mul(float4x4(v.p0,v.p1,v.p2,v.p3), float4(v.pos,1)));
    o.model0 = v.m0; o.model1 = v.m1; o.model2 = v.m2;
    o.uv = v.uv;
    o.material = v.material;
    o.wpos = wp.xyz;
    row_major float3x3 nm = float3x3(v.n0.xyz, v.n1.xyz, v.n2.xyz);
    float3 n = mul(nm, v.nrm);
    float n2 = dot(n, n);
    o.nrm = n2 > 0 ? n * rsqrt(n2) : float3(0, 0, 0);
    float3 t = mul((float3x3)model, v.tangent.xyz);
    float3 projected = t - o.nrm * dot(t, o.nrm);
    float t2 = dot(projected, projected);
    float handedness = v.tangent.w * sign(determinant((float3x3)model));
    o.tangent = n2 > 0 && t2 > 1e-12 * dot(t, t) && handedness != 0
        ? float4(projected * rsqrt(t2), handedness) : float4(0, 0, 0, 0);
    o.col = v.col;
    o.instColor = v.instColor;
    o.instDraw = v.instDraw;
    return o;
}

// 引擎内置兼容路径：把旧的 Surface/顶点流参数翻译成 MaterialSurface 后交给共享着色函数。
float4 PS_Mesh(VSOut i, uint faceId : SV_PrimitiveID, out float4 motion : SV_Target1, out float4 indirect : SV_Target2,
               out float4 sunlight : SV_Target3) : SV_Target0
{
    const bool inst = g_flags.y > 0.5;
    SampleTerrainGrid(i);
    MaterialSurface s = (MaterialSurface)0;
    s.albedo = inst ? i.instColor.rgb : ((g_draw.w > 0.5) ? i.col : g_albedo.rgb);
    const bool pbr = inst && i.material.x >= 0;
    const int maps = inst ? (int)g_flags.w : 0;
    if ((maps & 1) != 0) {
        float4 texel = g_base.Sample(g_materialSampler, i.uv);
        clip(texel.a - i.instDraw.w);
        s.albedo *= texel.rgb;
    }
    float3 orm = (maps & 4) ? g_orm.Sample(g_materialSampler, i.uv).rgb : 1;
    s.metallic = saturate(i.material.x * orm.b);
    s.roughness = clamp(i.material.y * orm.g, 0.045, 1);
    s.occlusion = i.material.z * orm.r;
    s.emission = s.albedo * i.material.w;
    s.normal_ts = (maps & 2) ? normalize(g_normal.Sample(g_materialSampler, i.uv).xyz * 2 - 1) : float3(0, 0, 1);
    s.opacity_mask = 1;
    s.cutoff = 0;
    s.cutout = 0;
    s.alpha = inst ? i.instColor.a : g_albedo.a;
    s.specular = inst ? i.instDraw.x : g_draw.x;
    s.shininess = inst ? i.instDraw.y : g_draw.y;
    s.unlit = inst ? i.instDraw.z : g_draw.z;
    s.pbr = pbr ? 1.0 : 0.0;
    float4 color;
    ShadeSurface(i, s, faceId, motion, indirect, sunlight, color);
    return color;
}
