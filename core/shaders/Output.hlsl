Texture2D<float4> scene : register(t0);
SamplerState linearClamp : register(s0);
struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Vertex VS(uint id : SV_VertexID) {
    Vertex v;
    v.uv = float2((id << 1) & 2, id & 2);
    v.position = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return v;
}
float3 tap(float2 uv) { return scene.SampleLevel(linearClamp, uv, 0).rgb; }
float luminance(float3 rgb) { return dot(rgb, float3(0.299, 0.587, 0.114)); }
float4 Copy(Vertex v) : SV_Target { return float4(tap(v.uv), 1); }
float4 Fxaa(Vertex v) : SV_Target {
    uint w, h;
    scene.GetDimensions(w, h);
    float2 d = 1.0 / float2(w, h);
    float2 uv = v.uv;
    float3 center = tap(uv);
    float m = luminance(center);
    float nw = luminance(tap(uv - d));
    float ne = luminance(tap(uv + float2(d.x, -d.y)));
    float sw = luminance(tap(uv + float2(-d.x, d.y)));
    float se = luminance(tap(uv + d));
    float low = min(m, min(min(nw, ne), min(sw, se)));
    float high = max(m, max(max(nw, ne), max(sw, se)));
    if (high - low < max(0.025, high * 0.07)) return float4(center, 1);
    float2 dir = float2(sw + se - nw - ne, nw + sw - ne - se);
    float reduce = max((nw + ne + sw + se) * 0.03125, 1.0 / 128.0);
    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), -8, 8) * d;
    float3 a = 0.5 * (tap(uv - dir / 6) + tap(uv + dir / 6));
    float3 b = 0.5 * a + 0.25 * (tap(uv - dir / 2) + tap(uv + dir / 2));
    float luma = luminance(b);
    return float4(luma < low || luma > high ? a : b, 1);
}
