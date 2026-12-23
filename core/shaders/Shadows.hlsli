struct MeshFace
{
    uint4 vertices;
    int4 neighbors;
    uint foldMasks;
};
StructuredBuffer<MeshFace> g_faces : register(t25);
StructuredBuffer<float3> g_positions : register(t26);

struct ShadowSurface
{
    float3 dx;
    float3 dy;
    float bend;
    bool neighbor;
    float3 edgeA, edgeB, opposite, fourth;
};

// 深度和梯度都在阴影图空间，像素覆盖范围与滤波半径以纹素为单位。
struct ShadowReceiver
{
    float2 p;
    float depth;
    float2 grad;
    float bias;
    float bendBias;
    float2 pixelX;
    float2 pixelY;
    float invSize;
    float compression;
    float2 slope;
    float softness;
    float3 baryU, baryV;
    float3 depthDelta;
    float2 extent;
    bool neighbor;
};

// 以共享边和邻面第三点建立纹素空间坐标；三角形的第四点与第三点重合。
void ProjectNeighbor(inout ShadowReceiver r, float4 a, float4 b, float4 c, float4 d)
{
    if (min(min(a.w, d.w), min(b.w, c.w)) <= 1e-6) return;
    float3 p = a.xyz / a.w, q = b.xyz / b.w, s = c.xyz / c.w, t = d.xyz / d.w;
    if (min(min(p.z, t.z), min(q.z, s.z)) <= 0 || max(max(p.z, t.z), max(q.z, s.z)) >= 1) return;
    float2 scale = float2(0.5, -0.5) / r.invSize;
    float2 e = (q.xy - p.xy) * scale, f = (s.xy - p.xy) * scale;
    float det = e.x * f.y - e.y * f.x;
    if (abs(det) <= 1e-5 * max(1.0, length(e) * length(f))) return;
    float2 offset = r.p - (p.xy * float2(0.5, -0.5) + 0.5) / r.invSize;
    float2 u = float2(f.y, -f.x) / det, v = float2(-e.y, e.x) / det;
    float2 last = (t.xy - p.xy) * scale;
    r.extent = all(c == d) ? float2(0, 1) : float2(dot(u, last), dot(v, last));
    float outside = dot(v, offset);
    float gap = p.z + dot(f, r.grad) - s.z;
    // MSAA 可在像素中心落到本面外时仍覆盖部分样本。只容许半个屏幕像素的外推。
    float halfPixel = 0.5 * (abs(dot(v, r.pixelX)) + abs(dot(v, r.pixelY)));
    if (outside > halfPixel || gap <= 0 || -outside > 15.0 * length(v)) return;
    r.baryU = float3(u, dot(u, offset));
    r.baryV = float3(v, outside);
    r.depthDelta = gap * r.baryV;
    r.neighbor = true;
}

float SunCascadeWeight(float3 ndc, float fadeStart)
{
    if (ndc.z <= 0.0 || ndc.z >= 1.0) return 0.0;
    return 1.0 - smoothstep(fadeStart, 0.98, max(abs(ndc.x), abs(ndc.y)));
}

// axis 的三个分量分别沿纹理 U、V、深度方向，正交和透视投影共用接收平面。
ShadowReceiver MakeReceiver(float3 ndc, float3 axis, float unit, float size, float2 pixelX, float2 pixelY,
                            float angularRadius, bool perspective, float bend)
{
    ShadowReceiver r = (ShadowReceiver)0;
    r.p = (ndc.xy * float2(0.5, -0.5) + 0.5) * size;
    r.depth = ndc.z;
    r.invSize = 1.0 / size;
    float incidence = max(abs(axis.z), 0.001);
    r.grad = -axis.xy * (sign(axis.z) * unit / incidence);
    r.bias = max(perspective ? 3.6e-7 : 1.0e-6, unit * (0.06 + 0.012 / incidence));
    // 接收平面斜率为 tan(θ)，折角引起的斜率误差约为 Δθ / cos²(θ)。
    r.bendBias = unit * saturate(bend / incidence) / max(incidence, 0.08);
    r.compression = 3.0 * (1.0 - smoothstep(0.08, 0.4, incidence));
    r.slope = axis.xy;
    r.pixelX = pixelX;
    r.pixelY = pixelY;
    r.softness = angularRadius / max(unit, 1e-10);
    return r;
}

// layer < 0 为太阳级联。Gather 的四个深度依次来自左下、右下、右上、左上。
float4 GatherDepth(Texture2D<float> map, int layer, bool cube, float2 uv)
{
    float4 depths = 1.0;
    if (layer < 0) depths = map.GatherRed(g_samp, uv);
    else if (cube) depths = g_localShadowTex.GatherRed(g_samp, float3(uv, layer));
    else depths = g_localFaceTex.GatherRed(g_samp, float3(uv, layer));
    return depths;
}

float4 ReceiverDepth(ShadowReceiver r, float2 corner)
{
    float4 dx = corner.x - r.p.x + float4(-0.5, 0.5, 0.5, -0.5);
    float4 dy = corner.y - r.p.y + float4(0.5, 0.5, -0.5, -0.5);
    float4 plane = r.depth + dx * r.grad.x + dy * r.grad.y;
    float4 correction = r.bendBias * min(3.0, abs(dx) + abs(dy));
    [branch] if (r.neighbor)
    {
        float4 u = dx * r.baryU.x + dy * r.baryU.y + r.baryU.z;
        float4 v = dx * r.baryV.x + dy * r.baryV.y + r.baryV.z;
        float4 right = r.extent.y * (1.0 - u) + (r.extent.x - 1.0) * v;
        float4 top = r.extent.x * (1.0 - v) + (r.extent.y - 1.0) * u;
        float4 inside = step(0, min(min(u, v), min(right, top)));
        // 仅在邻面覆盖内修正预测，更靠近光源的独立遮挡仍然有效。
        correction = inside * max(0.0, dx * r.depthDelta.x + dy * r.depthDelta.y + r.depthDelta.z);
    }
    return plane - correction;
}

// 先在每个纹素中心比较，再插值可见度。用同一个深度做硬件双线性比较会在斜面产生条纹。
float FilterTap(Texture2D<float> map, int layer, bool cube, ShadowReceiver r, float2 tap)
{
    float2 corner = floor(tap + 0.5);
    float4 depths = GatherDepth(map, layer, cube, corner * r.invSize);
    float4 lit = step(min(1.0, ReceiverDepth(r, corner) - r.bias), depths);
    float2 f = tap - corner + 0.5;
    return lerp(lerp(lit.w, lit.z, f.x), lerp(lit.x, lit.y, f.x), f.y);
}

// 对称圆盘，避免可见度的重心随半影宽度偏移。
static const float2 kShadowDisk[8] = {
    float2(0.18, 0.12), float2(-0.14, 0.39), float2(0.51, -0.19), float2(0.37, 0.53),
    float2(-0.56, 0.49), float2(0.05, 0.83), float2(0.88, 0.24), float2(0.56, -0.79)
};

float FilterShadow(Texture2D<float> map, int layer, bool cube, ShadowReceiver r, out float footprint)
{
    float span = max(length(r.pixelX), length(r.pixelY));
    footprint = smoothstep(1.5, 2.5, span);
    float penumbra = 0.0;
    [branch] if (r.softness > 0.0)
    {
        float sum = 0.0, count = 0.0;
        // 搜索范围覆盖整个半影核，避免大半影外沿因找不到遮挡物而突然变亮。
        [loop] for (uint j = 0; j < 16; ++j)
        {
            float2 offset = kShadowDisk[j / 2u] * ((j & 1u) ? -14.0 : 14.0);
            float2 corner = floor(r.p + offset + 0.5);
            float4 depths = GatherDepth(map, layer, cube, corner * r.invSize);
            float4 gap = min(1.0, ReceiverDepth(r, corner)) - depths;
            float4 blocked = step(2.0 * r.bias, gap);
            // 比较修正只决定是否被遮挡，不改变真实遮挡物与接收点的深度间距。
            float4 separation = r.neighbor ? max(0.0, r.depth - depths) : gap;
            sum += dot(blocked, separation);
            count += dot(blocked, 1.0);
        }
        penumbra = min(14.0, r.softness * sum / max(1.0, count));
    }

    float soft = smoothstep(1.5, 3.0, penumbra);
    float result = 0.0;
    [branch] if (soft < 1.0 && footprint < 1.0)
    {
        float2 start = floor(r.p - 0.5) - 1.0;
        float sum = 0.0, weights = 0.0;
        // 九次 Gather 覆盖 6x6 纹素，掠射时只沿深度变化方向收窄核。
        [loop] for (uint k = 0; k < 9; ++k)
        {
            float2 corner = start + float2(k % 3u, k / 3u) * 2.0;
            float4 depths = GatherDepth(map, layer, cube, corner * r.invSize);
            float4 dx = corner.x - r.p.x + float4(-0.5, 0.5, 0.5, -0.5);
            float4 dy = corner.y - r.p.y + float4(0.5, 0.5, -0.5, -0.5);
            float4 along = dx * r.slope.x + dy * r.slope.y;
            float4 w = saturate(1.0 - (dx * dx + dy * dy + r.compression * along * along) / 9.0);
            w = w * w * w;
            sum += dot(w, step(min(1.0, ReceiverDepth(r, corner) - r.bias), depths));
            weights += dot(w, 1.0);
        }
        result = sum / max(weights, 1e-6);
    }
    [branch] if (soft < 1.0 && footprint > 0.0)
    {
        // 一个屏幕像素跨越多个纹素时，按其投影的两个方向积分，不把斜面模糊成圆斑。
        // 拓扑路径按单像素内的 3×3 子格中心积分，避免越过共享顶点采到第二跳三角形。
        float scale = min(1.0, 16.0 / max(span, 1e-4)) * (r.neighbor ? 1.0 / 9.0 : 0.2);
        float2 u = (3.0 * r.pixelX + r.pixelY) * scale;
        float2 v = (3.0 * r.pixelY - r.pixelX) * scale;
        float sum = 0.0;
        [loop] for (uint k = 0; k < 9; ++k)
        {
            float2 offset = float2(k % 3u, k / 3u) - 1.0;
            sum += FilterTap(map, layer, cube, r, r.p + offset.x * u + offset.y * v);
        }
        result = lerp(result, sum / 9.0, footprint);
    }
    [branch] if (soft > 0.0)
    {
        float sum = 0.0;
        [loop] for (int k = 0; k < 8; ++k)
        {
            float2 delta = kShadowDisk[k] * penumbra;
            sum += FilterTap(map, layer, cube, r, r.p + delta);
            sum += FilterTap(map, layer, cube, r, r.p - delta);
        }
        result = lerp(result, sum / 16.0, soft);
    }
    footprint *= 1.0 - soft;
    return saturate(result);
}

float3 OrthoAxis(float3 normal, float4x4 vp)
{
    return float3(dot(normal, normalize(vp[0].xyz)), -dot(normal, normalize(vp[1].xyz)),
                  dot(normal, normalize(vp[2].xyz)));
}

// 地形背光面同时写入和读取深度。补偿两个纹素内的深度变化，掠射时最多偏移 1/8 格。
float TerrainCascadeBias(float3 axis, float4x4 vp, float unit)
{
    if (g_flags.z < 0.5 || axis.z <= 0.0) return 0.0;
    float slope = length(axis.xy) / max(axis.z, 0.001);
    return min(2.0 * unit * slope, 0.125 * g_flags.w * length(vp[2].xyz));
}

float SampleSunCascade(Texture2D<float> map, float3 ndc, float3 axis, float4x4 vp, float4 params,
                       ShadowSurface surface, float angularRadius, out float footprint)
{
    float2 scale = float2(0.5, -0.5) * params.z;
    float2 pixelX = mul(vp, float4(surface.dx, 0.0)).xy * scale;
    float2 pixelY = mul(vp, float4(surface.dy, 0.0)).xy * scale;
    ShadowReceiver r = MakeReceiver(ndc, axis, params.y, params.z, pixelX, pixelY, angularRadius, false, surface.bend);
    [branch] if (surface.neighbor)
        ProjectNeighbor(r, mul(vp, float4(surface.edgeA, 1)), mul(vp, float4(surface.edgeB, 1)),
                        mul(vp, float4(surface.opposite, 1)), mul(vp, float4(surface.fourth, 1)));
    r.bias += TerrainCascadeBias(axis, vp, params.y);
    return FilterShadow(map, -1, false, r, footprint);
}

// 四次双线性采样合成 3×3 二次 B 样条。局部遮挡、法线与底色共享同一连续曲面。
float4 FilterTerrainGrid(float2 grid, float2 texel, float layer)
{
    float2 center = floor(grid + 0.5) + 0.5;
    float2 t = frac(grid + 0.5), u = 1.0 - t;
    float2 lo = (center - u * u) * texel;
    float2 hi = (center + t * t) * texel;
    float4 a = g_terrainGrid.SampleLevel(g_samp, float3(lo, layer), 0);
    float4 b = g_terrainGrid.SampleLevel(g_samp, float3(hi.x, lo.y, layer), 0);
    float4 c = g_terrainGrid.SampleLevel(g_samp, float3(lo.x, hi.y, layer), 0);
    float4 d = g_terrainGrid.SampleLevel(g_samp, float3(hi, layer), 0);
    return (a + b + c + d) * 0.25;
}

float TerrainSunVisibility(float3 pos)
{
    float cell = g_flags.w;
    float3 light = -g_sunDir.xyz;
    float horizontal = length(light.xz);
    if (horizontal < 1e-4) return 1.0;
    float2 cells = g_ovOrigin.zw / cell;
    float2 grid = (pos.xz - g_ovOrigin.xy) / cell;
    float2 texel = 1.0 / (cells + 1.0);
    float origin = FilterTerrainGrid(grid, texel, 0).w;
    float3 ray = light / horizontal;
    float obstruction = 0.0;
    // 跨过背光三角形，坡脚也检测相邻格的遮挡；更远的投影交给级联阴影。
    [unroll] for (int k = 0; k < 3; ++k)
    {
        float distance = 0.5 * (1 << k);
        float2 p = grid + ray.xz * distance;
        if (all(p >= 0.0) && all(p <= cells))
        {
            float rise = (FilterTerrainGrid(p, texel, 0).w - origin) / cell;
            obstruction = max(obstruction, rise - distance * ray.y);
        }
    }
    float depth = dot(pos - g_eye.xyz, g_camFwd.xyz);
    float pixel = 2.0 * depth * g_camRight.w / (g_screen.x * cell);
    return 1.0 - smoothstep(0.0, clamp(2.0 * pixel, 0.02, 0.25), obstruction);
}

float ReceiverSunShadow(float3 wpos, float3 normal, ShadowSurface surface, out float4 coverage)
{
    coverage = 0.0;
    float shadow = 0.0;
    float footprint = 0.0;
    [branch] if (g_flags.z > 0.5 && g_shadowGroundParams.w > 0.5)
    {
        float3 ndc = mul(g_shadowGroundVP, float4(wpos, 1.0)).xyz;
        // 地面切变投影沿 -Y 写深度，按逆转置变换接收面；接近平行时退回正交级联。
        float along = dot(normal, g_sunDir.xyz) / g_sunDir.y;
        coverage.z = SunCascadeWeight(ndc, 0.78) * smoothstep(0.05, 0.25, abs(along));
        [branch] if (coverage.z > 0.0)
        {
            float3 axis = normalize(float3(normal.x, -normal.z, -along));
            float angle = g_effects.y / max(0.02, abs(g_sunDir.y));
            shadow += coverage.z * SampleSunCascade(g_shadowGroundTex, ndc, axis, g_shadowGroundVP,
                                                     g_shadowGroundParams, surface, angle, footprint);
            coverage.w += coverage.z * footprint;
        }
    }
    [branch] if (g_shadowNearParams.w > 0.5 && coverage.z < 1.0)
    {
        float3 ndc = mul(g_shadowNearVP, float4(wpos, 1.0)).xyz;
        coverage.y = (1.0 - coverage.z) * SunCascadeWeight(ndc, 0.85);
        [branch] if (coverage.y > 0.0)
        {
            shadow += coverage.y * SampleSunCascade(g_shadowNearTex, ndc, OrthoAxis(normal, g_shadowNearVP),
                                                     g_shadowNearVP, g_shadowNearParams, surface, g_effects.y, footprint);
            coverage.w += coverage.y * footprint;
        }
    }
    float remaining = saturate(1.0 - coverage.z - coverage.y);
    [branch] if (g_shadowParams.w > 0.5 && remaining > 0.0)
    {
        float3 ndc = mul(g_shadowVP, float4(wpos, 1.0)).xyz;
        coverage.x = remaining * SunCascadeWeight(ndc, 0.88);
        [branch] if (coverage.x > 0.0)
        {
            shadow += coverage.x * SampleSunCascade(g_shadowTex, ndc, OrthoAxis(normal, g_shadowVP),
                                                     g_shadowVP, g_shadowParams, surface, g_effects.y, footprint);
            coverage.w += coverage.x * footprint;
        }
    }
    return saturate(shadow + (remaining - coverage.x));
}

// 立方体面坐标为右、上、前，与 pointLightFaceBasis 的观察矩阵一致。
float3 PointBasis(float3 v, int face)
{
    if (face == 0) return v.zyx;
    if (face == 1) return float3(-v.z, v.y, -v.x);
    if (face == 2) return v.xzy;
    if (face == 3) return float3(-v.x, v.z, -v.y);
    if (face == 4) return float3(-v.x, v.y, v.z);
    return float3(v.x, v.y, -v.z);
}

float4 LocalClip(float3 world, GpuLight light, int slot, int layer, bool cube, float4 params)
{
    float4 clipPos = mul(g_localShadowVP[slot], float4(world, 1));
    if (cube)
    {
        float3 p = PointBasis(world - light.posRadius.xyz, layer - slot * 7);
        clipPos = float4(p.xy / params.y, params.z * p.z - params.w, p.z);
    }
    return clipPos;
}

float ReceiverLocalShadow(GpuLight light, int slot, float3 wpos, float3 normal, ShadowSurface surface)
{
    float4 params = g_localShadowParams[slot];
    float size = params.x;
    if (size <= 0.0) return 1.0;
    bool cube = light.dirKind.w < 0.5;
    bool perspective = light.dirKind.w < 1.5;
    int layer = slot;
    float3 ndc = 0.0, axis = 0.0;
    float2 pixelX = 0.0, pixelY = 0.0;
    float2 scale = size * float2(0.5, -0.5);
    float w = 1.0;
    [branch] if (cube)
    {
        float3 rel = wpos - light.posRadius.xyz;
        float3 a = abs(rel);
        int face = a.x >= max(a.y, a.z) ? (rel.x >= 0 ? 0 : 1) :
                   a.y >= a.z ? (rel.y >= 0 ? 2 : 3) : (rel.z >= 0 ? 4 : 5);
        layer = slot * 7 + face;
        float3 p = PointBasis(rel, face);
        w = max(p.z, 1e-6);
        ndc = float3(p.xy / (w * params.y), params.z - params.w / w);
        axis = PointBasis(normal, face) * float3(1, -1, 1);
        float3 x = PointBasis(surface.dx, face), y = PointBasis(surface.dy, face);
        pixelX = (x.xy / params.y - ndc.xy * x.z) * scale / w;
        pixelY = (y.xy / params.y - ndc.xy * y.z) * scale / w;
    }
    else
    {
        float4x4 vp = g_localShadowVP[slot];
        float4 p = mul(vp, float4(wpos, 1));
        if (p.w <= 1e-6) return 1.0;
        w = p.w;
        ndc = p.xyz / w;
        float4 x = mul(vp, float4(surface.dx, 0)), y = mul(vp, float4(surface.dy, 0));
        pixelX = (x.xy - ndc.xy * x.w) * scale / w;
        pixelY = (y.xy - ndc.xy * y.w) * scale / w;
        axis = OrthoAxis(normal, vp);
    }
    if (any(abs(ndc.xy) >= 1.0) || ndc.z <= 0.0 || ndc.z >= 1.0) return 1.0;
    float unit = params.y;
    float angle = light.physical.w / max(light.posRadius.w, 1.0);
    if (perspective)
    {
        // z = A - B/w。平面投到透视深度图后仍为线性深度，需计入离轴光线的倾斜。
        axis.z += params.y * dot(axis.xy, ndc.xy * float2(1, -1));
        unit = 2.0 * params.y * params.w / (size * w);
        angle = light.physical.w / w;
    }
    ShadowReceiver r = MakeReceiver(ndc, axis, unit, size, pixelX, pixelY, angle, perspective, surface.bend);
    [branch] if (surface.neighbor)
        ProjectNeighbor(r, LocalClip(surface.edgeA, light, slot, layer, cube, params),
                        LocalClip(surface.edgeB, light, slot, layer, cube, params),
                        LocalClip(surface.opposite, light, slot, layer, cube, params),
                        LocalClip(surface.fourth, light, slot, layer, cube, params));
    float footprint;
    return FilterShadow(g_shadowTex, layer, cube, r, footprint);
}
