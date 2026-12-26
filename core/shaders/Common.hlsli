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
    float4 g_localShadowParams[4]; // 尺寸、tan(半角) 或正交深度步长、透视深度 A、B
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
    row_major float4x4 g_previousVP;
    float4 g_environment; // rotation, strength, panorama, visible
    float4 g_probeOrigin; // w=diffuse enabled
    float4 g_probeStep;   // w=reflection enabled
    float4 g_effects;     // linear target, soft shadow angle, jitter xy
    float4 g_splatParams; // x=启用动态地形材质 y=涂抹权重纹理宽度 z=涂抹权重纹理高度 w=保留
    float4 g_blendCtl;    // x=混合增益 y=保留 z=混合平滑起点 w=保留
};
cbuffer Shadow : register(b2)
{
    row_major float4x4 g_shadowPassVP;
};
struct DepthOut
{
    float4 pos : SV_POSITION;
    float3 uvCut : TEXCOORD0;
    float3 col : TEXCOORD1;
    float3 instColor : TEXCOORD2;
};
cbuffer Draw : register(b1)
{
    float4 g_albedo;   // rgb,a
    float4 g_draw;     // x=高光 y=光泽 z=unlit w=顶点色
    float4 g_flags;    // x=覆盖层 y=实例 z=地表阴影 w=实例贴图掩码或地形格宽
};
Texture2DArray<float4> g_terrainGrid : register(t24); // 0=法线与高度，1=线性顶点色
struct GpuLight
{
    float4 posRadius;
    float4 colorIntensity;
    float4 dirKind;
    float4 params;
    float4 physical;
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
Texture2D<float4> g_base : register(t10);
Texture2D<float4> g_normal : register(t11);
Texture2D<float4> g_orm : register(t12);
Texture2D<float4> g_panorama : register(t13);
struct Probe { float4 diffuse; float4 faces[6]; };
StructuredBuffer<Probe> g_probes : register(t14);
SamplerState g_materialSampler : register(s3);
float2 sphereUV(float3 d) {
    return float2(0.5 + (atan2(d.z,d.x) + g_environment.x) / 6.2831853, acos(clamp(d.y,-1,1)) / 3.14159265);
}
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
Texture2DArray<float> g_localFaceTex : register(t15);
Texture2D<float4> g_terrainSplat0 : register(t27); // 地形涂抹权重（RGBA 依次为槽 1..4 的权重）
SamplerState g_samp : register(s0);

float3 toneMap(float3 c)
{
    c *= g_screen.z;
    c = saturate((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14));
    return sqrt(c);
}
