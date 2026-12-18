#include "Common.hlsli"

struct LineIn { float3 pos : POSITION; float4 col : COLOR; float2 offs : TEXCOORD0; };
struct LineOut { float4 pos : SV_POSITION; float4 col : COLOR; };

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
