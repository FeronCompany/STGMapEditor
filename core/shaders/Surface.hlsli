float3 fresnel(float3 f0, float cosine) {
    return f0 + (1 - f0) * pow(1 - saturate(cosine), 5);
}

float3 directBRDF(float3 base, float metal, float rough, float3 n, float3 v, float3 l) {
    float nl = saturate(dot(n,l)), nv = max(0.001, saturate(dot(n,v)));
    float3 h = (v + l) * rsqrt(max(1e-7, dot(v+l,v+l)));
    float nh = saturate(dot(n,h));
    float a = rough * rough, a2 = a * a;
    float denom = nh * nh * (a2 - 1) + 1;
    float D = a2 / max(1e-9, 3.14159265 * denom * denom);
    float k = (rough + 1) * (rough + 1) * 0.125;
    float visibility = 0.25 / (lerp(nv,1,k) * lerp(nl,1,k));
    float3 F = fresnel(lerp(0.04.xxx, base, metal), dot(v,h));
    // 灯光强度采用美术标定：强度 1 的垂直直射光下，白色漫反射约为 1.0（对直射 BRDF 乘 PI）。
    return nl * ((1 - metal) * (1 - F) * base + F * D * visibility * 3.14159265);
}

float3 environment(float3 d, float rough) {
    if (g_environment.z > 0) return g_panorama.SampleLevel(g_materialSampler, sphereUV(d), rough * 8).rgb * g_environment.y;
    float3 c = lerp(g_ambGround.rgb, g_ambSky.rgb, 0.5 + d.y * 0.5);
    return lerp(c, 0.5*(g_ambSky.rgb+g_ambGround.rgb), rough*rough);
}

// 漫反射环境光：不应受粗糙度影响；无环境贴图时使用法线朝向的半球环境光。
float3 environmentDiffuse(float3 d) {
    if (g_environment.z > 0) return g_panorama.SampleLevel(g_materialSampler, sphereUV(d), 3).rgb * g_environment.y;
    return lerp(g_ambGround.rgb, g_ambSky.rgb, 0.5 + d.y * 0.5);
}

void sampleProbes(float3 pos, float3 reflection, inout float3 diffuse, inout float3 spec) {
    if (g_probeOrigin.w + g_probeStep.w == 0) return;
    float3 p = (pos - g_probeOrigin.xyz) / g_probeStep.xyz;
    float3 dim = float3(8,3,8);
    float3 edge = saturate(min(p + 1, dim + 1 - p));
    float amount = min(edge.x,min(edge.y,edge.z));
    if (amount == 0) return;
    p = clamp(p, 0, dim);
    int3 root = min(int3(p),int3(7,2,7));
    float3 f = p - root;
    float4 bounce = 0, local = 0;
    [unroll] for (int i=0; i<8; ++i) {
        int3 offset = int3(i&1, (i>>1)&1, i>>2);
        int3 q = root + offset;
        float3 w = lerp(1-f, f, offset);
        float weight = w.x*w.y*w.z;
        int idx = q.x + q.z*9 + q.y*81;
        bounce += g_probes[idx].diffuse * weight;
        float3 b = reflection*reflection;
        local += weight * (b.x*g_probes[idx].faces[reflection.x < 0 ? 1 : 0] +
                           b.y*g_probes[idx].faces[reflection.y < 0 ? 3 : 2] +
                           b.z*g_probes[idx].faces[reflection.z < 0 ? 5 : 4]);
    }
    diffuse = lerp(diffuse, diffuse * bounce.a + bounce.rgb, amount * g_probeOrigin.w);
    spec = lerp(spec, spec * (1 - local.a) + local.rgb, amount * g_probeStep.w);
}

float3 mappedNormal(float3 n, float4 tangent, float2 uv) {
    float3 t = tangent.xyz - dot(tangent.xyz,n)*n;
    if (dot(t,t) < 1e-6) return n;
    t = normalize(t);
    float3 v = g_normal.Sample(g_materialSampler,uv).xyz * 2 - 1;
    return normalize(t*v.x + cross(n,t)*tangent.w*v.y + n*v.z);
}
