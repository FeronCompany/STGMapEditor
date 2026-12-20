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
    [branch] if (g_effects.y > 0) {
        float sumBlocker = 0, blockers = 0;
        [unroll] for (int j=0; j<12; ++j) {
            float2 delta = kPcfDisk[j]*10;
            float2 center = floor(p + delta) + 0.5;
            float blocker = map.SampleLevel(g_samp,center*params.x,0);
            float gap = ndc.z + dot(center-p,grad) - blocker;
            if (gap > bias*2) { sumBlocker += gap; blockers += 1; }
        }
        float penumbra = g_effects.y * sumBlocker / max(1,blockers) / max(params.y,1e-8);
        if (params.w > 1.5) penumbra /= max(0.02,abs(g_sunDir.y));
        if (penumbra > 1.5) {
            float lit = 0;
            [unroll] for (int k=0; k<16; ++k) {
                float2 delta = kPcfDisk[k]*min(penumbra,14);
                float2 center = floor(p+delta)+0.5;
                lit += step(ndc.z-bias+dot(center-p,grad), map.SampleLevel(g_samp,center*params.x,0));
            }
            return lit/16;
        }
    }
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
            float blend = g_effects.y > 0 ? 0 : smoothstep(1.5, 2.5, span);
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
    float2 cascades = 0.0;
    [branch]
    if (weight < 1.0)
    {
        float base = SunShadow(wpos, normal, cascades);
        ground = lerp(base, ground, weight);
    }
    coverage.xyz = float3(cascades * (1.0 - weight), weight);
    return ground;
}

// 点光源立方体面映射：返回 xy 为阴影图 UV，z 为到光源的轴向距离。
float3 PointFaceUV(float3 rel, int face)
{
    float ax = abs(rel.x), ay = abs(rel.y), az = abs(rel.z);
    float vx, vy, distAxis;
    if (face == 0) { distAxis = ax; vx = rel.z / ax; vy = rel.y / ax; }
    else if (face == 1) { distAxis = ax; vx = -rel.z / ax; vy = rel.y / ax; }
    else if (face == 2) { distAxis = ay; vx = rel.x / ay; vy = rel.z / ay; }
    else if (face == 3) { distAxis = ay; vx = -rel.x / ay; vy = rel.z / ay; }
    else if (face == 4) { distAxis = az; vx = -rel.x / az; vy = rel.y / az; }
    else { distAxis = az; vx = rel.x / az; vy = rel.y / az; }
    return float3(vx * 0.5 + 0.5, 0.5 - vy * 0.5, distAxis);
}

// 点光源立方体面：将世界法线变换到该面的光空间坐标系。
float3 PointFaceViewNormal(float3 n, int face)
{
    if (face == 0) return float3(n.z, n.y, -n.x);
    if (face == 1) return float3(-n.z, n.y, n.x);
    if (face == 2) return float3(n.x, n.z, -n.y);
    if (face == 3) return float3(-n.x, n.z, n.y);
    if (face == 4) return float3(-n.x, n.y, -n.z);
    return n;
}

// 由光空间法线、透视投影参数和当前 NDC 坐标解析接收面深度梯度，结果为每纹素深度变化。
float2 LocalPerspectiveDepthGrad(float3 nv, float2 ndc_xy, float ndc_z, float tan_half, float near_z, float far_z,
                                 float size)
{
    float nx = nv.x * tan_half;
    float ny = nv.y * tan_half;
    float D = nv.z - nx * ndc_xy.x - ny * ndc_xy.y;
    float denom = abs(D) > 1e-4 ? D : (D < 0.0 ? -1e-4 : 1e-4);
    float b_over_w = far_z / max(far_z - near_z, 1e-4) - ndc_z;
    float2 grad = float2(nx, ny) * (b_over_w / denom);
    float glen = length(grad);
    if (glen > 512.0) grad *= 512.0 / glen;
    return grad * (2.0 / size) * float2(1.0, -1.0);
}

// 局部定向光接收面深度梯度：用逆投影矩阵把几何法线变换到裁剪空间后求每纹素深度变化。
float2 LocalDirectionalDepthGrad(float3 normal, int slot, float size)
{
    float3 q = float3(dot(g_localShadowGrad[slot][0].xyz, normal), dot(g_localShadowGrad[slot][1].xyz, normal),
                      dot(g_localShadowGrad[slot][2].xyz, normal));
    float qz = (abs(q.z) > 1e-6) ? q.z : (q.z < 0.0 ? -1e-6 : 1e-6);
    float2 grad = float2(-q.x / qz, -q.y / qz);
    float glen = length(grad);
    if (glen > 512.0) grad *= 512.0 / glen;
    return grad * (2.0 / size) * float2(1.0, -1.0);
}

float4 GatherLocalShadow(float2 uv, float layer, bool face)
{
    if (face) return g_localFaceTex.GatherRed(g_samp, float3(uv, layer));
    return g_localShadowTex.GatherRed(g_samp, float3(uv, layer));
}

// 局部阴影采样：16 点圆盘硬件双线性比较 PCF，逐纹素补偿接收面深度。
// 模糊半径同时保底屏幕像素宽度和阴影纹素宽度：拉远看仍保持柔和边缘，拉近看足以掩盖锯齿。
float SampleLocalShadowPCF(float2 suv, float layer, float depth, float2 texel_grad, float bias, float compression,
                           float2 pixel_x, float2 pixel_y, float size, bool face)
{
    const float inv_size = 1.0 / size;
    float glen = length(texel_grad);
    float2 gdir = glen > 1e-8 ? texel_grad / glen : float2(0.0, 1.0);
    float squash = 1.0 - rsqrt(1.0 + compression);
    float span = max(length(pixel_x), length(pixel_y));
    // 半径按屏幕像素计算：至少 2 像素，同时保证阴影图内不少于约 4 纹素。
    float radius_px = max(2.0, 4.0 / max(span, 1e-4));
    float sum = 0.0;
    [unroll]
    for (int k = 0; k < 16; ++k)
    {
        float2 offset = pixel_x * (kPcfDisk[k].x * radius_px) + pixel_y * (kPcfDisk[k].y * radius_px);
        offset -= gdir * dot(offset, gdir) * squash;
        float2 tap_uv = suv + offset * inv_size;
        float compare = depth - bias + offset.x * texel_grad.x + offset.y * texel_grad.y;
        if (face)
            sum += g_localFaceTex.SampleCmpLevelZero(g_shadowSamp, float3(tap_uv, layer), compare);
        else
            sum += g_localShadowTex.SampleCmpLevelZero(g_shadowSamp, float3(tap_uv, layer), compare);
    }
    return sum / 16.0;
}

// 局部阴影统一入口。
float SampleLocalShadowFiltered(float2 suv, float layer, float depth, float2 texel_grad, float bias,
                                float2 pixel_x, float2 pixel_y, float compression, float size, bool face)
{
    return SampleLocalShadowPCF(suv, layer, depth, texel_grad, bias, compression, pixel_x, pixel_y, size, face);
}
