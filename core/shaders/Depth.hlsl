#include "Common.hlsli"

DepthOut VS_Shadow(float3 pos : POSITION, float3 col : COLOR)
{
    DepthOut o;
    o.pos = mul(g_shadowPassVP, float4(pos, 1.0));
    o.uvCut = float3(pos.xz, 0.0);
    o.col = col;
    o.instColor = 1.0;
    return o;
}

struct VSShadowInstIn
{
    float3 pos : POSITION;
    float3 col : COLOR;
    float4 m0 : INST_ROW0;
    float4 m1 : INST_ROW1;
    float4 m2 : INST_ROW2;
    float4 m3 : INST_ROW3;
    float2 uv : TEXCOORD0;
    float4 draw : INST_DRAW;
    float4 instColor : INST_COLOR;
};
DepthOut VS_ShadowInstanced(VSShadowInstIn v)
{
    row_major float4x4 model = float4x4(v.m0, v.m1, v.m2, v.m3);
    DepthOut o;
    o.pos = mul(g_shadowPassVP, mul(model, float4(v.pos, 1.0)));
    o.uvCut = float3(v.uv, v.draw.w);
    o.col = v.col;
    o.instColor = v.instColor.rgb;
    return o;
}
void PS_Cutout(DepthOut i) { clip(g_base.Sample(g_materialSampler, i.uvCut.xy).a - i.uvCut.z); }
