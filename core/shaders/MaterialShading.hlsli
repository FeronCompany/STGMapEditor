// 材质求值与共享表面着色：Mesh.hlsl（引擎内置管线）与运行时编译的材质 PS 共用。

struct VSOut
{
    float4 pos : SV_POSITION; float3 wpos : TEXCOORD0; float3 nrm : TEXCOORD1; float3 col : TEXCOORD2;
    float4 instColor : TEXCOORD3; float4 instDraw : TEXCOORD4; float4 material : TEXCOORD5;
    float4 previous : TEXCOORD6; float2 uv : TEXCOORD7; float4 tangent : TEXCOORD8;
};

// 四次双线性采样合成 3×3 二次 B 样条，跨格梯度连续，格心仍取原四个顶点的均值。
float3 FilterTerrainGrid(float2 lo, float2 hi, float layer)
{
    float3 a = g_terrainGrid.SampleLevel(g_samp, float3(lo, layer), 0).xyz;
    float3 b = g_terrainGrid.SampleLevel(g_samp, float3(hi.x, lo.y, layer), 0).xyz;
    float3 c = g_terrainGrid.SampleLevel(g_samp, float3(lo.x, hi.y, layer), 0).xyz;
    float3 d = g_terrainGrid.SampleLevel(g_samp, float3(hi, layer), 0).xyz;
    return (a + b + c + d) * 0.25;
}

void SampleTerrainGrid(inout VSOut i)
{
    if (g_flags.z < 0.5 || g_flags.w <= 0.0) return;
    float2 grid = (i.wpos.xz - g_ovOrigin.xy) / g_flags.w + 0.5;
    float2 texel = g_flags.w / (g_ovOrigin.zw + g_flags.w);
    float2 center = floor(grid) + 0.5;
    float2 t = frac(grid), u = 1.0 - t;
    float2 lo = (center - u * u) * texel;
    float2 hi = (center + t * t) * texel;
    // 只平滑着色属性，几何和阴影遮挡仍使用原始三角面的高度。
    i.nrm = FilterTerrainGrid(lo, hi, 0);
    i.col = FilterTerrainGrid(lo, hi, 1);
}

// 节点图或内置兼容路径求值得到的表面参数；normal_ts 为切线空间法线扰动（默认 0,0,1）。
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

float3 mappedNormalTS(float3 n, float4 tangent, float3 ts)
{
    float3 t = tangent.xyz - dot(tangent.xyz, n) * n;
    if (dot(t, t) < 1e-6 || dot(ts, ts) < 1e-8) return n;
    t = normalize(t);
    return normalize(t * ts.x + cross(n, t) * tangent.w * ts.y + n * ts.z);
}

// 平滑法线决定明暗交界，切线空间法线只影响交界内的漫反射与高光。
float3 DirectLight(MaterialSurface s, float3 baseNormal, float3 n, float3 V, float3 L, float3 radiance,
                   float curved, inout float3 lighting)
{
    float nl = dot(n, L);
    float width = lerp(0.04, s.pbr > 0.5 ? 0.20 : 0.35, curved);
    // 平滑法线决定连续明暗交界；背光面必须渐隐到 0，不能留下包裹光或按三角面硬切。
    float horizon = smoothstep(0.0, width, dot(baseNormal, L));
    float3 incident = radiance * horizon;
    float diffuse = saturate((nl + 0.25) / 1.25);
    lighting += incident * diffuse;
    if (s.pbr > 0.5)
        return incident * directBRDF(s.albedo, s.metallic, s.roughness, n, V, L);
    float spec = 0.0;
    if (s.specular > 0.0 && nl > 0.0)
    {
        float3 h = (L + V) * rsqrt(max(1e-7, dot(L + V, L + V)));
        spec = pow(saturate(dot(n, h)), s.shininess) * s.specular;
    }
    return incident * (s.albedo * diffuse + spec);
}

void ShadeSurface(VSOut i, MaterialSurface s, out float4 motion, out float4 indirect, out float4 sunlight,
                  out float4 color)
{
    const int mode = (int)g_fogParams.y;
    const bool inst = g_flags.y > 0.5;
    const bool terrain = !inst && g_flags.z > 0.5;
    float3 albedo = s.albedo;
    float3 dx = ddx(i.wpos), dy = ddy(i.wpos);
    float3 rawNormal = normalize(i.nrm);
    // 高度场是连续表面，不能让相邻三角形因法线导数是否恰好为零而切换明暗过渡宽度。
    float curved = terrain ? 1.0 : smoothstep(1e-6, 1e-5, length(fwidth(rawNormal)));
    if (s.cutout > 0.5) clip(s.opacity_mask - s.cutoff);
    float2 oldUV = i.previous.xy / max(i.previous.w, 0.0001) * float2(0.5, -0.5) + 0.5;
    motion = float4(oldUV - i.pos.xy / g_screen.yx, i.previous.w, i.pos.w);
    indirect = 0;
    sunlight = 0;
    color = 0;
    float3 eyeDelta = g_eye.xyz - i.wpos;
    float dist = max(length(eyeDelta), 1e-4);
    float3 V = eyeDelta / dist;
    // 阴影深度梯度仍取真实三角面。高度场始终朝上，只有双面网格才随观察方向翻转法线。
    float3 face = cross(dy, dx);
    float3 shadowNormal = dot(face, face) > 1e-16 ? normalize(face) : rawNormal;
    if (dot(shadowNormal, V) < 0.0) shadowNormal = -shadowNormal;
    float side = !terrain && dot(rawNormal, shadowNormal) < 0.0 ? -1.0 : 1.0;
    float3 baseNormal = rawNormal * side;
    float3 n = mappedNormalTS(rawNormal, i.tangent, s.normal_ts) * side;
    s.metallic = saturate(s.metallic);
    s.roughness = clamp(s.roughness, 0.045, 1);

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
    if (s.unlit < 0.5)
    {
        s.albedo = albedo;
        if (mode == 1) { color = float4(sqrt(saturate(albedo)), 1.0); return; }
        if (mode == 3) { color = float4(rawNormal * 0.5 + 0.5, 1.0); return; }
        if (mode == 4) { color = float4(saturate(dot(-eyeDelta, g_camFwd.xyz) / 500.0).xxx, 1.0); return; }
        float4 coverage = 0.0;
        float shadow = 1.0;
        if (!terrain || dot(baseNormal, -g_sunDir.xyz) > 0.0)
        {
            shadow = ReceiverSunShadow(i.wpos, shadowNormal, dx, dy, coverage);
            if (terrain && g_flags.w > 0.0 && s.cutout < 0.5 && g_shadowParams.w > 0.5)
                shadow = min(shadow, TerrainSunVisibility(i.wpos));
        }
        if (mode == 5) { color = float4(shadow.xxx, 1.0); return; }
        if (mode >= 6 && mode <= 9) { color = float4(ShadowDiagnostic(mode, coverage, i.wpos, shadowNormal), 1.0); return; }
        float3 lighting = lerp(g_ambGround.rgb, g_ambSky.rgb, n.y * 0.5 + 0.5);
        indirect = float4(albedo * lighting, 1);
        rgb = indirect.rgb;
        if (s.pbr > 0.5)
        {
            float3 reflected = environment(reflect(-V, n), s.roughness);
            float3 ambient = environment(n, 1);
            sampleProbes(i.wpos, reflect(-V, n), ambient, reflected);
            float3 F = fresnel(lerp(float3(0.04,0.04,0.04), albedo, s.metallic), dot(n,V));
            float bakedAO = saturate(s.occlusion);
            indirect = float4(albedo * ambient * bakedAO * (1-s.metallic) * (1-F), 1);
            rgb = indirect.rgb + reflected * F * (1-0.55*s.roughness) * bakedAO + s.emission;
        }
        float3 sun = g_sunColor.rgb * (g_sunDir.w * shadow);
        sunlight = float4(DirectLight(s, baseNormal, n, V, -g_sunDir.xyz, sun, curved, lighting), 1);
        rgb += sunlight.rgb;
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
            float factor = 1.0;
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
                falloff = lt.physical.x > 0 ? (1 - smoothstep(0.8,1.0,dl/radius)) / max(d2, max(0.0001,lt.physical.y*lt.physical.y)) : pow(saturate(1.0 - dl / radius), atten);
                lDir = delta / dl;
                if (kind > 0.5)
                {
                    float3 emitDir = normalize(lt.dirKind.xyz);
                    float cutoff = cos(lt.params.x);
                    float inner = cos(lt.physical.x > 0 ? min(lt.params.x-0.001,lt.physical.z) : lt.params.x * 0.75);
                    factor = smoothstep(cutoff, inner, dot(-lDir, emitDir));
                    if (factor <= 0.001) continue;
                }
            }
            int slot = (int)lt.params.w - 1;
            if (mode == 10 && (slot < 0 || slot != (int)g_fogParams.z || falloff * factor <= 0.0)) continue;
            float visibility = 1.0;
            [branch] if (slot >= 0 && (!terrain || dot(baseNormal, lDir) > 0.0))
                visibility = ReceiverLocalShadow(lt, slot, i.wpos, shadowNormal, dx, dy);
            if (mode == 10) { color = float4(visibility.xxx, 1.0); return; }
            float3 radiance = lc.rgb * (lc.w * falloff * factor * visibility);
            rgb += DirectLight(s, baseNormal, n, V, lDir, radiance, curved, lighting);
        }
        if (mode == 2) { color = float4(toneMap(lighting * 0.5), 1.0); return; }
        if (mode == 10) { color = float4(0.12, 0.16, 0.24, 1.0); return; }
        if (mode == 11) { color = float4(saturate(tileHeader.y / 16.0).xx, 0.0, 1.0); return; }
        float fogX = dist * g_fogParams.x * 1.13;
        float fog = min(fogX / (1.0 + fogX), 0.85);
        rgb = lerp(rgb, g_fogColor.rgb, fog);
        indirect.rgb *= 1-fog;
        sunlight.rgb *= 1-fog;
    }
    if (g_effects.x > 0) { color = float4(clamp(rgb,0,65000), s.alpha); return; }
    float3 col = toneMap(rgb);
    // 轻微抖动消除 8 位输出在光滑曲面渐变上的条带。
    float dither = (frac(52.9829189 * frac(dot(i.pos.xy, float2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    color = float4(saturate(col + dither), s.alpha);
}
