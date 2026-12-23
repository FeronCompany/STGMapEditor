struct VSIn
{
    float2 pos : POSITION;
    float2 uv : TEXCOORD0;
    float4 col : COLOR;
    float mode : TEXCOORD1;
    float4 clip : TEXCOORD2;
};

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 col : COLOR;
    float mode : TEXCOORD1;
    float4 clip : TEXCOORD2;
};

VSOut VS_Ui(VSIn v)
{
    VSOut o;
    o.pos = float4(v.pos, 0.0, 1.0);  // CPU 端已换算成 NDC
    o.uv = v.uv;
    o.col = v.col;
    o.mode = v.mode;
    o.clip = v.clip;
    return o;
}

Texture2D g_atlas : register(t0);
Texture2D g_images : register(t1);
SamplerState g_samp : register(s0);

float4 PS_Ui(VSOut i) : SV_Target
{
    if (i.pos.x < i.clip.x || i.pos.y < i.clip.y || i.pos.x >= i.clip.z || i.pos.y >= i.clip.w) discard;
    if (i.mode > 0.5)
    {
        // 图像模式：图集里是完整 BGRA 颜色 + alpha 遮罩
        float4 img = g_images.Sample(g_samp, i.uv);
        return float4(img.rgb, i.col.a * img.a);
    }
    // 图集里是「白色 + 覆盖度 alpha」，颜色由顶点色提供
    float4 t = g_atlas.Sample(g_samp, i.uv);
    return float4(i.col.rgb, i.col.a * t.a);
}
