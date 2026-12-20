#include "Common.hlsli"
#include "Shadows.hlsli"
#include "Surface.hlsli"

struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float3 col : COLOR; };
struct VSOut {
    float4 pos : SV_POSITION; float3 wpos : TEXCOORD0; float3 nrm : TEXCOORD1; float3 col : TEXCOORD2;
    float4 instColor : TEXCOORD3; float4 instDraw : TEXCOORD4; float4 material : TEXCOORD5;
    float4 previous : TEXCOORD6; float2 uv : TEXCOORD7; float4 tangent : TEXCOORD8;
};

VSOut VS_Mesh(VSIn v)
{
    VSOut o;
    o.pos = mul(g_viewProj, float4(v.pos, 1.0));
    o.wpos = v.pos; o.nrm = v.nrm; o.col = v.col;
    o.instColor = float4(0.0, 0.0, 0.0, 0.0);
    o.instDraw = 0;
    o.material = float4(-1, 0.7, 1, 0);
    o.uv = v.pos.xz;
    o.tangent = float4(1,0,0,1);
    o.previous = mul(g_previousVP, float4(v.pos, 1));
    return o;
}

struct VSInstIn
{
    float3 pos : POSITION;
    float3 nrm : NORMAL;
    float3 col : COLOR;
    float4 m0 : INST_ROW0;
    float4 m1 : INST_ROW1;
    float4 m2 : INST_ROW2;
    float4 m3 : INST_ROW3;
    float4 n0 : INST_NRM0;
    float4 n1 : INST_NRM1;
    float4 n2 : INST_NRM2;
    float4 instColor : INST_COLOR;
    float4 instDraw : INST_DRAW;
    float2 uv : TEXCOORD0;
    float4 tangent : TANGENT;
    float4 material : SURFACE;
    float4 p0 : PREV0; float4 p1 : PREV1; float4 p2 : PREV2; float4 p3 : PREV3;
};

VSOut VS_MeshInstanced(VSInstIn v)
{
    VSOut o;
    row_major float4x4 model = float4x4(v.m0, v.m1, v.m2, v.m3);
    float4 wp = mul(model, float4(v.pos, 1.0));
    o.pos = mul(g_viewProj, wp);
    o.previous = mul(g_previousVP, mul(float4x4(v.p0,v.p1,v.p2,v.p3), float4(v.pos,1)));
    o.uv = v.uv;
    o.tangent = float4(mul((float3x3)model,v.tangent.xyz), v.tangent.w * sign(determinant((float3x3)model)));
    o.material = v.material;
    o.wpos = wp.xyz;
    row_major float3x3 nm = float3x3(v.n0.xyz, v.n1.xyz, v.n2.xyz);
    o.nrm = mul(nm, v.nrm);
    o.col = v.col;
    o.instColor = v.instColor;
    o.instDraw = v.instDraw;
    return o;
}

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

float4 PS_Mesh(VSOut i, out float4 motion : SV_Target1, out float4 indirect : SV_Target2,
               out float4 sunlight : SV_Target3) : SV_Target0
{
    const int mode = (int)g_fogParams.y;
    const bool inst = g_flags.y > 0.5;
    float3 albedo = inst ? i.instColor.rgb : ((g_draw.w > 0.5) ? i.col : g_albedo.rgb);
    const bool pbr = inst && i.material.x >= 0;
    const int maps = inst ? (int)g_flags.w : 0;
    if ((maps & 1) != 0) {
        float4 texel = g_base.Sample(g_materialSampler,i.uv);
        clip(texel.a - i.instDraw.w);
        albedo *= texel.rgb;
    }
    float3 orm = (maps & 4) ? g_orm.Sample(g_materialSampler,i.uv).rgb : 1;
    float metal = saturate(i.material.x * orm.b), rough = clamp(i.material.y * orm.g,0.045,1);
    float2 oldUV = i.previous.xy / max(i.previous.w,0.0001) * float2(0.5,-0.5) + 0.5;
    motion = float4(oldUV - i.pos.xy / g_screen.yx, i.previous.w, i.pos.w);
    indirect = 0;
    sunlight = 0;
    const float specularStrength = inst ? i.instDraw.x : g_draw.x;
    const float shininess = inst ? i.instDraw.y : g_draw.y;
    const float alpha = inst ? i.instColor.a : g_albedo.a;
    float3 n_raw = normalize(i.nrm);
    float3 n = (maps & 2) ? mappedNormal(n_raw,i.tangent,i.uv) : n_raw;
    float3 eyeDelta = g_eye.xyz - i.wpos;
    if (dot(n, eyeDelta) < 0.0) n = -n;
    float dist = max(length(eyeDelta), 1e-4);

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
    const float unlitFlag = inst ? i.instDraw.z : g_draw.z;
    if (unlitFlag < 0.5)
    {
        float3 ambientBase = lerp(g_ambGround.rgb, g_ambSky.rgb, n.y * 0.5 + 0.5);
        float3 lighting = ambientBase;
        float3 pbrLit = 0;
        float rawNdl = dot(n, -g_sunDir.xyz);
        // 曲面上的直射光在切线前平滑归零，不改变投射阴影的可见度或地形的包裹光照。
        float normal_change = length(fwidth(n_raw));
        float curved = inst ? smoothstep(1e-6, 1e-5, normal_change) : 0.0;
        float terminator = lerp(1.0, smoothstep(0.0, 0.35, rawNdl), curved);
        float ndl = saturate((rawNdl + 0.25) / 1.25) * terminator;
        // 接收面梯度只取决于实际三角面，平滑法线只参与光照。
        float3 wpos_dx = ddx(i.wpos);
        float3 wpos_dy = ddy(i.wpos);
        float3 shadow_plane = cross(wpos_dy, wpos_dx);
        float shadow_plane_len = length(shadow_plane);
        float3 shadow_n = (shadow_plane_len > 1e-8) ? shadow_plane / shadow_plane_len : n;
        float4 coverage;
        float shadow = ReceiverSunShadow(i.wpos, shadow_n, coverage);
        if (mode == 1) return float4(sqrt(saturate(albedo)), 1.0);
        if (mode == 3) return float4(n_raw * 0.5 + 0.5, 1.0);
        if (mode == 4) return float4(saturate(dot(-eyeDelta, g_camFwd.xyz) / 500.0).xxx, 1.0);
        if (mode == 5) return float4(shadow.xxx, 1.0);
        if (mode >= 6 && mode <= 9) return float4(ShadowDiagnostic(mode, coverage, i.wpos, shadow_n), 1.0);
        lighting += g_sunColor.rgb * (g_sunDir.w * ndl * shadow);
        float3 V = eyeDelta / dist;
        float spec = 0.0;
        if (specularStrength > 0.0 && rawNdl > 0.0)
        {
            float3 h = normalize(-g_sunDir.xyz + V);
            spec += pow(saturate(dot(n, h)), shininess) * specularStrength * g_sunDir.w * terminator * shadow;
        }
        float3 sun = g_sunColor.rgb * (g_sunDir.w * shadow);
        if (pbr) {
            float3 reflected = environment(reflect(-V, n), rough);
            float3 ambient = environment(n, 1);
            sampleProbes(i.wpos, reflect(-V, n), ambient, reflected);
            float3 F = fresnel(lerp(float3(0.04,0.04,0.04), albedo, metal), dot(n,V));
            float bakedAO = saturate(i.material.z * orm.r);
            indirect = float4(albedo * ambient * bakedAO * (1-metal) * (1-F), 1);
            sunlight = float4(sun * directBRDF(albedo,metal,rough,n,V,-g_sunDir.xyz), 1);
            pbrLit = indirect.rgb + reflected * F * (1-0.55*rough) * bakedAO + sunlight.rgb +
                     albedo * i.material.w;
        } else {
            indirect = float4(albedo * ambientBase, 1);
            sunlight = float4(sun * albedo * ndl, 1);
        }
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
            float localShadow = 1.0;
            float rawLocalNdl = dot(n, lDir);
            // 曲面直射在切线前平滑归零，避免圆柱等物体侧面出现生硬明暗分界。
            float localTerminator = lerp(1.0, smoothstep(0.0, 0.35, rawLocalNdl), curved);
            float localNdl = saturate((rawLocalNdl + 0.25) / 1.25) * localTerminator;
            float localSlope = 1.0 + 3.0 * (1.0 - saturate(rawLocalNdl));
            float3 shadowWpos = i.wpos + n * 0.02;
            float shadowSlotVal = lt.params.w;
            if (shadowSlotVal > 0.5)
            {
                int sslot = (int)(shadowSlotVal - 0.5);
                float incidence = max(abs(dot(shadow_n, lDir)), 0.001);
                float compression = 3.0 * (1.0 - smoothstep(0.08, 0.4, incidence));
                if (kind < 0.5)
                {
                    float3 rel = shadowWpos - lp;
                    float ax = abs(rel.x), ay = abs(rel.y), az = abs(rel.z);
                    int face;
                    if (ax >= ay && ax >= az) face = rel.x >= 0.0 ? 0 : 1;
                    else if (ay >= az) face = rel.y >= 0.0 ? 2 : 3;
                    else face = rel.z >= 0.0 ? 4 : 5;
                    float3 uvAxis = PointFaceUV(rel, face);
                    float2 suv = uvAxis.xy;
                    float distAxis = uvAxis.z;
                    float2 pixel_x = (PointFaceUV(rel + wpos_dx, face).xy - suv) * 1024.0;
                    float2 pixel_y = (PointFaceUV(rel + wpos_dy, face).xy - suv) * 1024.0;
                    float farZ = max(radius, 1.0);
                    float nearZ = 0.5;
                    float projZ = (farZ / (farZ - nearZ)) * (1.0 - nearZ / max(distAxis, nearZ));
                    float linD = nearZ / max(1.0 - projZ * (farZ - nearZ) / farZ, 1e-4);
                    float localBias =
                        (farZ / (farZ - nearZ)) * nearZ * 0.02 * localSlope / max(linD * linD, 1e-4);
                    float layer = (float)(sslot * 7 + face);
                    float2 ndc_xy = float2(suv.x * 2.0 - 1.0, 1.0 - suv.y * 2.0);
                    float2 grad = LocalPerspectiveDepthGrad(PointFaceViewNormal(shadow_n, face), ndc_xy,
                                                            projZ, 1.0, nearZ, farZ, 1024.0);
                    localShadow = SampleLocalShadowFiltered(suv, layer, projZ, grad, localBias, pixel_x, pixel_y,
                                                            compression, 1024.0, false);
                }
                else
                {
                    float4 lclip = mul(g_localShadowVP[sslot], float4(shadowWpos, 1.0));
                    if (lclip.w > 1e-5)
                    {
                        float3 lndc = lclip.xyz / lclip.w;
                        if (lndc.x > -1.0 && lndc.x < 1.0 && lndc.y > -1.0 && lndc.y < 1.0 &&
                            lndc.z > 0.0 && lndc.z < 1.0)
                        {
                            float2 suv = float2(lndc.x * 0.5 + 0.5, 0.5 - lndc.y * 0.5);
                            float layer = (float)sslot;
                            float4 dclip_dx = mul(g_localShadowVP[sslot], float4(wpos_dx, 0.0));
                            float4 dclip_dy = mul(g_localShadowVP[sslot], float4(wpos_dy, 0.0));
                            if (kind > 1.5)
                            {
                                float ndl_clamped = saturate(rawLocalNdl);
                                float local_bias = (0.35 / 1024.0) + (0.15 / 1024.0) * (1.0 - ndl_clamped);
                                float2 grad = LocalDirectionalDepthGrad(shadow_n, sslot, 4096.0);
                                float2 pixel_x = float2(dclip_dx.x, -dclip_dx.y) * (0.5 * 4096.0);
                                float2 pixel_y = float2(dclip_dy.x, -dclip_dy.y) * (0.5 * 4096.0);
                                localShadow = SampleLocalShadowFiltered(suv, layer, lndc.z, grad, local_bias,
                                                                        pixel_x, pixel_y, compression, 4096.0, true);
                            }
                            else
                            {
                                float farZ = max(radius, 1.0);
                                float nearZ = 0.5;
                                float linD = nearZ / max(1.0 - lndc.z * (farZ - nearZ) / farZ, 1e-4);
                                float localBias = (farZ / (farZ - nearZ)) * nearZ * 0.02 * localSlope /
                                                  max(linD * linD, 1e-4);
                                float tan_half = tan(clamp(lt.params.x, 0.0174532925, 1.047197551));
                                float4 nclip = mul(g_localShadowVP[sslot], float4(shadow_n, 0.0));
                                float3 nv = float3(nclip.x * tan_half, nclip.y * tan_half, -nclip.w);
                                float2 grad = LocalPerspectiveDepthGrad(nv, lndc.xy, lndc.z, tan_half, nearZ, farZ,
                                                                        4096.0);
                                float2 dndc_x = (dclip_dx.xy - lndc.xy * dclip_dx.w) / lclip.w;
                                float2 dndc_y = (dclip_dy.xy - lndc.xy * dclip_dy.w) / lclip.w;
                                float2 pixel_x = float2(dndc_x.x, -dndc_x.y) * (0.5 * 4096.0);
                                float2 pixel_y = float2(dndc_y.x, -dndc_y.y) * (0.5 * 4096.0);
                                localShadow = SampleLocalShadowFiltered(suv, layer, lndc.z, grad, localBias,
                                                                        pixel_x, pixel_y, compression, 4096.0, true);
                            }
                        }
                    }
                }
            }
            // 地面局部阴影边缘减淡：只提亮半影过渡区，全遮挡阴影核心保持原有的深度。
            if (!inst && g_flags.z > 0.5 && shadowSlotVal > 0.5)
            {
                localShadow = pow(saturate(localShadow), 0.6);
            }
            if (mode == 10 && shadowSlotVal > 0.5 && (int)shadowSlotVal - 1 == (int)g_fogParams.z && falloff * factor > 0.0)
                return float4(localShadow.xxx, 1.0);
            float weight = lc.w * falloff * factor * localShadow;
            lighting += lc.rgb * (weight * localNdl);
            if (pbr) pbrLit += lc.rgb * weight * directBRDF(albedo,metal,rough,n,V,lDir);
            else if (specularStrength > 0.0)
            {
                float3 h = normalize(lDir + eyeDelta / dist);
                spec += pow(saturate(dot(n, h)), shininess) * specularStrength * weight * localTerminator;
            }
        }
        if (mode == 2) return float4(toneMap(lighting * 0.5), 1.0);
        if (mode == 10) return float4(0.12, 0.16, 0.24, 1.0);
        if (mode == 11) return float4(saturate(tileHeader.y / 16.0).xx, 0.0, 1.0);
        rgb = pbr ? pbrLit + albedo * i.material.w : albedo * lighting + spec;
        float fogX = dist * g_fogParams.x * 1.13;
        float fog = min(fogX / (1.0 + fogX), 0.85);
        rgb = lerp(rgb, g_fogColor.rgb, fog);
        indirect.rgb *= 1-fog;
        sunlight.rgb *= 1-fog;
    }
    if (g_effects.x > 0) return float4(clamp(rgb,0,65000), alpha);
    float3 col = toneMap(rgb);
    // 轻微抖动消除 8 位输出在光滑曲面渐变上的条带。
    float dither = (frac(52.9829189 * frac(dot(i.pos.xy, float2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    return float4(saturate(col + dither), alpha);
}
