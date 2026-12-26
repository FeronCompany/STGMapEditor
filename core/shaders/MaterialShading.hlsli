// 材质求值与共享表面着色：Mesh.hlsl（引擎内置管线）与运行时编译的材质 PS 共用。

// ---- 程序化材质噪声（与 MaterialCompiler.cpp 中的预览前导保持同步） ----
float CecHash31(float3 p)
{
    p = frac(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

float3 CecHash33(float3 p)
{
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return frac((p.xxy + p.yxx) * p.zyx);
}

float3 CecSeedOffset(float seed)
{
    return float3(seed * 17.13 + 3.7, seed * 9.31 + 1.3, seed * 23.71 + 5.9);
}

float CecValueNoise3(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    float3 u = f * f * (3.0 - 2.0 * f);
    float n000 = CecHash31(i + float3(0.0, 0.0, 0.0));
    float n100 = CecHash31(i + float3(1.0, 0.0, 0.0));
    float n010 = CecHash31(i + float3(0.0, 1.0, 0.0));
    float n110 = CecHash31(i + float3(1.0, 1.0, 0.0));
    float n001 = CecHash31(i + float3(0.0, 0.0, 1.0));
    float n101 = CecHash31(i + float3(1.0, 0.0, 1.0));
    float n011 = CecHash31(i + float3(0.0, 1.0, 1.0));
    float n111 = CecHash31(i + float3(1.0, 1.0, 1.0));
    return lerp(lerp(lerp(n000, n100, u.x), lerp(n010, n110, u.x), u.y),
                lerp(lerp(n001, n101, u.x), lerp(n011, n111, u.x), u.y), u.z);
}

float CecFbm3(float3 p, float octaves, float roughness)
{
    int count = clamp((int)octaves, 1, 8);
    float sum = 0.0;
    float amp = 0.5;
    float norm = 0.0;
    float freq = 1.0;
    for (int i = 0; i < 8; ++i)
    {
        if (i >= count) break;
        sum += amp * CecValueNoise3(p * freq);
        norm += amp;
        amp *= clamp(roughness, 0.0, 1.0);
        freq *= 2.0;
    }
    return norm > 1e-5 ? sum / norm : 0.0;
}

float2 CecWorley3(float3 p)
{
    float3 cell = floor(p);
    float3 f = frac(p);
    float f1 = 8.0;
    float f2 = 8.0;
    [unroll] for (int z = -1; z <= 1; ++z)
    [unroll] for (int y = -1; y <= 1; ++y)
    [unroll] for (int x = -1; x <= 1; ++x)
    {
        float3 g = float3(float(x), float(y), float(z));
        float3 o = CecHash33(cell + g);
        float3 r = g + o - f;
        float d = dot(r, r);
        if (d < f1) { f2 = f1; f1 = d; }
        else if (d < f2) { f2 = d; }
    }
    return float2(sqrt(f1), sqrt(f2));
}

float CecSmoothStep(float edge0, float edge1, float x)
{
    float lo = min(edge0, edge1);
    float hi = max(edge0, edge1);
    if (hi - lo < 1e-6) return x >= hi ? 1.0 : 0.0;
    return smoothstep(lo, hi, x);
}

struct VSOut
{
    float4 pos : SV_POSITION; float3 wpos : TEXCOORD0; float3 nrm : TEXCOORD1; float3 col : TEXCOORD2;
    float4 instColor : TEXCOORD3; float4 instDraw : TEXCOORD4; float4 material : TEXCOORD5;
    float4 previous : TEXCOORD6; float2 uv : TEXCOORD7; float4 tangent : TEXCOORD8;
    nointerpolation float4 model0 : TEXCOORD9;
    nointerpolation float4 model1 : TEXCOORD10;
    nointerpolation float4 model2 : TEXCOORD11;
};

void SampleTerrainGrid(inout VSOut i)
{
    if (g_flags.z < 0.5 || g_flags.w <= 0.0) return;
    float2 grid = (i.wpos.xz - g_ovOrigin.xy) / g_flags.w;
    float2 texel = 1.0 / (g_ovOrigin.zw / g_flags.w + 1.0);
    i.nrm = FilterTerrainGrid(grid, texel, 0).xyz;
    i.col = FilterTerrainGrid(grid, texel, 1).xyz;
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
        if (coverage.x > 0.0) bias.x += TerrainCascadeBias(OrthoAxis(normal, g_shadowVP), g_shadowVP, units.x) / units.x;
        if (coverage.y > 0.0) bias.y += TerrainCascadeBias(OrthoAxis(normal, g_shadowNearVP), g_shadowNearVP, units.y) / units.y;
        if (coverage.z > 0.0)
        {
            float3 axis = normalize(float3(normal.x, -normal.z, -dot(normal, g_sunDir.xyz) / g_sunDir.y));
            bias.z += TerrainCascadeBias(axis, g_shadowGroundVP, units.z) / units.z;
        }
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

MaterialSurface MaterialSurfaceZero()
{
    MaterialSurface s = (MaterialSurface)0;
    s.albedo = float3(0.8, 0.8, 0.8); s.normal_ts = float3(0.0, 0.0, 1.0);
    s.opacity_mask = 1.0; s.occlusion = 1.0; s.roughness = 0.5; s.alpha = 1.0;
    return s;
}

// 地形图层混合：按权重（已除以底材权重）把图层材质叠加到底材表面，正常光照与诊断模式保持一致。
MaterialSurface BlendTerrainLayer(MaterialSurface layer, MaterialSurface base, float w)
{
    MaterialSurface r = base;
    r.albedo = lerp(base.albedo, layer.albedo, w);
    r.metallic = lerp(base.metallic, layer.metallic, w);
    r.roughness = lerp(base.roughness, layer.roughness, w);
    r.occlusion = lerp(base.occlusion, layer.occlusion, w);
    r.emission = lerp(base.emission, layer.emission, w);
    r.specular = lerp(base.specular, layer.specular, w);
    r.shininess = lerp(base.shininess, layer.shininess, w);
    r.alpha = lerp(base.alpha, layer.alpha, w);
    r.cutout = lerp(base.cutout, layer.cutout, w);
    r.cutoff = lerp(base.cutoff, layer.cutoff, w);
    r.opacity_mask = lerp(base.opacity_mask, layer.opacity_mask, w);
    r.pbr = lerp(base.pbr, layer.pbr, w);
    r.unlit = lerp(base.unlit, layer.unlit, w);
    r.normal_ts = lerp(base.normal_ts, layer.normal_ts, w);
    return r;
}

// 混合后若不透明度掩码低于阈值，说明整体被镂空，直接裁掉该片元。
void TerrainBlendClip(MaterialSurface s)
{
    if (s.cutout > 0.02) clip(s.opacity_mask - s.cutoff);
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

void ShadeSurface(VSOut i, MaterialSurface s, uint faceId, out float4 motion, out float4 indirect, out float4 sunlight,
                  out float4 color)
{
    const int mode = (int)g_fogParams.y;
    const bool inst = g_flags.y > 0.5;
    const bool terrain = !inst && g_flags.z > 0.5;
    float3 albedo = s.albedo;
    float3 dx = ddx(i.wpos), dy = ddy(i.wpos);
    float3 face = cross(dy, dx);
    float3 fallback = dot(face, face) > 0.0 ? normalize(face) : float3(0, 1, 0);
    float3 rawNormal = dot(i.nrm, i.nrm) > 0.0 ? normalize(i.nrm) : fallback;
    float3 nx = ddx(rawNormal), ny = ddy(rawNormal);
    // 高度场是连续表面，不能让相邻三角形因法线导数是否恰好为零而切换明暗过渡宽度。
    float curved = terrain ? 1.0 : smoothstep(1e-6, 1e-5, length(abs(nx) + abs(ny)));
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
    float3 shadowNormal = dot(face, face) > 1e-16 ? fallback : rawNormal;
    if (dot(shadowNormal, V) < 0.0) shadowNormal = -shadowNormal;
    float side = !terrain && dot(rawNormal, shadowNormal) < 0.0 ? -1.0 : 1.0;
    float3 baseNormal = rawNormal * side;
    ShadowSurface receiver = (ShadowSurface)0;
    receiver.dx = dx;
    receiver.dy = dy;
    if (inst && g_draw.x < 0.5)
    {
        // 旧算法仅供兼容与 A/B 对照，不与邻面修正叠加。
        float orientation = dot(cross(ny, nx), face);
        float tolerance = 1e-5 * (dot(nx, nx) + dot(ny, ny)) * length(face);
        bool concave = orientation < -tolerance || side * (dot(dx, nx) + dot(dy, ny)) < 0.0;
        receiver.bend = concave ? curved * clamp(2.0 * length(baseNormal - shadowNormal), 0.1, 0.35) : 0.0;
    }
    [branch] if (inst && g_draw.x > 1.5)
    {
        MeshFace f = g_faces[faceId + (uint)g_draw.y];
        float3x4 model = float3x4(i.model0, i.model1, i.model2);
        float3 points[4];
        [unroll] for (uint j = 0; j < 4; ++j)
            points[j] = mul(model, float4(g_positions[f.vertices[j]], 1));
        float3 geometric = cross(points[1] - points[0], points[2] - points[0]);
        float facing = dot(geometric, shadowNormal) < 0 ? -1.0 : 1.0;
        if (dot(geometric, geometric) > 1e-20) shadowNormal = normalize(geometric) * facing;
        // 只用仿射变换保持的侧别筛选，实际距离与深度仍在世界和投影空间计算。
        float det = determinant((float3x3)model);
        uint mask = (f.foldMasks >> (facing * det < 0 ? 4u : 0u)) & 15u;
        [branch] if (mask != 0 && det != 0)
        {
            float best = 1e30;
            uint link = 0;
            [unroll] for (uint k = 0; k < 4; ++k)
            {
                float3 a = points[k], b = points[(k + 1) % 4];
                float3 ab = b - a, delta = i.wpos - a;
                float3 nearest = delta - ab * saturate(dot(delta, ab) / max(dot(ab, ab), 1e-20));
                float d2 = dot(nearest, nearest);
                if ((mask & (1u << k)) && d2 < best)
                {
                    best = d2;
                    link = (uint)f.neighbors[k];
                    receiver.edgeA = a;
                    receiver.edgeB = b;
                }
            }
            uint4 other = g_faces[link >> 2].vertices;
            uint edge = link & 3u;
            bool tri = other.w == other.x;
            uint third = tri ? other[(edge + 2) % 3] : other[(edge + 2) % 4];
            uint fourth = tri ? third : other[(edge + 3) % 4];
            receiver.opposite = mul(model, float4(g_positions[third], 1));
            receiver.fourth = mul(model, float4(g_positions[fourth], 1));
            float3 rise = receiver.opposite - receiver.edgeA;
            receiver.neighbor = dot(rise, shadowNormal) > 1e-5 * length(rise);
        }
    }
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

    float3 rgb = albedo + s.emission;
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
            shadow = ReceiverSunShadow(i.wpos, shadowNormal, receiver, coverage);
            if (terrain && g_flags.w > 0.0 && s.cutout < 0.5 && g_shadowParams.w > 0.5)
                shadow = min(shadow, TerrainSunVisibility(i.wpos));
        }
        if (mode == 5) { color = float4(shadow.xxx, 1.0); return; }
        if (mode >= 6 && mode <= 9) { color = float4(ShadowDiagnostic(mode, coverage, i.wpos, shadowNormal), 1.0); return; }
        float3 lighting = lerp(g_ambGround.rgb, g_ambSky.rgb, n.y * 0.5 + 0.5);
        indirect = float4(albedo * lighting, 1);
        rgb = indirect.rgb + s.emission;
        if (s.pbr > 0.5)
        {
            float3 reflected = environment(reflect(-V, n), s.roughness);
            float3 ambient = environmentDiffuse(n);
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
                visibility = ReceiverLocalShadow(lt, slot, i.wpos, shadowNormal, receiver);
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
