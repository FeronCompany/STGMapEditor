#include "Common.hlsli"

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
float StarHash(float3 p)
{
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}
float3 StarLayer(float3 ray, float scale, float threshold, float radius, float brightness)
{
    float3 q = ray * scale;
    float3 cell = floor(q);
    float3 f = frac(q) - 0.5;
    float h = StarHash(cell);
    if (h < threshold) return float3(0.0, 0.0, 0.0);
    float3 jitter = float3(StarHash(cell + float3(1.7, 9.2, 3.4)),
                           StarHash(cell + float3(8.3, 2.8, 5.1)),
                           StarHash(cell + float3(4.6, 6.9, 7.7))) - 0.5;
    float d = length(f - jitter * 0.65);
    float shape = smoothstep(radius, 0.0, d);
    float mag = 0.55 + 0.45 * StarHash(cell + float3(3.1, 1.3, 6.2));
    return float3(0.82, 0.90, 1.0) * (shape * brightness * mag);
}
float3 StarField(float3 ray)
{
    return StarLayer(ray, 132.0, 0.978, 0.18, 2.2) + StarLayer(ray, 290.0, 0.964, 0.20, 1.5);
}

struct SkyOut { float4 pos : SV_POSITION; };
SkyOut VS_Sky(uint id : SV_VertexID)
{
    SkyOut o;
    float2 p = float2((id == 1) ? 3.0 : -1.0, (id == 2) ? 3.0 : -1.0);
    o.pos = float4(p, 0.0, 1.0);
    return o;
}
float4 PS_Sky(SkyOut i) : SV_Target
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
            int slot = (int)g_fogParams.z;
            float size = g_localShadowParams[slot].x;
            if (g_fogParams.w > 0.5)
            {
                float2 grid = float2(3, 2);
                float2 cell = floor(uv * grid);
                int face = (int)(cell.y * 3 + cell.x);
                depth = g_localShadowTex.Load(int4(frac(uv * grid) * size, slot * 7 + face, 0));
            }
            else
            {
                depth = g_localFaceTex.Load(int4(uv * size, slot, 0));
            }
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

    // 夜晚/低太阳光强：天空转为星空，星星在地平线附近淡出，随后由云层按透明度覆盖。
    float night = saturate(g_skyZenith.w);
    if (night > 0.001 && ray.y > 0.0)
    {
        float starFade = smoothstep(0.0, 0.14, ray.y);
        c += StarField(ray) * (night * starFade);
    }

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

    if (g_environment.z > 0 && g_environment.w > 0)
        c = g_panorama.SampleLevel(g_materialSampler, sphereUV(ray), 0).rgb;
    return float4(g_effects.x > 0 ? max(c,0) : toneMap(c), 1.0);
}
