struct VSIn
{
    float2 pos : POSITION;
    float2 uv : TEXCOORD0;
    float4 col : COLOR;
};

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 col : COLOR;
};

VSOut VS_Ui(VSIn v)
{
    VSOut o;
    o.pos = float4(v.pos, 0.0, 1.0);  // CPU 端已换算成 NDC
    o.uv = v.uv;
    o.col = v.col;
    return o;
}

Texture2D g_atlas : register(t0);
SamplerState g_samp : register(s0);

float4 PS_Ui(VSOut i) : SV_Target
{
    // 图集里是「白色 + 覆盖度 alpha」，颜色由顶点色提供
    float4 t = g_atlas.Sample(g_samp, i.uv);
    return float4(i.col.rgb, i.col.a * t.a);
}
