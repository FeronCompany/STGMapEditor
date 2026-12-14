// D3D11 光栅化后端：把三角形/线段交给显卡绘制，CPU 软光栅保留作回退。
// 仅供 Rasterizer 内部使用（见 Rasterizer.h 的前置声明）。

#include "cec/core/Rasterizer.h"

#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>

#include <cmath>
#include <cstring>
#include <vector>

#include "cec/core/Log.h"

namespace cec {
namespace core {
namespace detail_rasterizergpu {

struct MeshVertex {
    float pos[3];
    float nrm[3];
    float col[3];
};
struct LineVertex {
    float pos[3];
    float col[4];
};

const char* kShader = R"(
cbuffer Frame : register(b0)
{
    row_major float4x4 g_viewProj;
    float4 g_eye; float4 g_sunDir; float4 g_sunColor;
    float4 g_ambSky; float4 g_ambGround; float4 g_fogColor; float4 g_fogParams;
    float4 g_light0; float4 g_light0Color; float4 g_light1; float4 g_light1Color;
    float4 g_ovOrigin; float4 g_ovDim;
    float4 g_skyZenith; float4 g_skyHorizon; float4 g_skyGround; float4 g_screen;
};
cbuffer Draw : register(b1)
{
    float4 g_albedo;   // rgb,a
    float4 g_draw;     // x=高光 y=光泽 z=unlit w=顶点色
    float4 g_flags;    // x=覆盖层
};
Texture2D g_ovTex : register(t0);
Texture2D<float> g_distTex : register(t1);
SamplerState g_samp : register(s0);

struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float3 col : COLOR; };
struct VSOut { float4 pos : SV_POSITION; float3 wpos : TEXCOORD0; float3 nrm : TEXCOORD1; float3 col : TEXCOORD2; };

VSOut VS_Mesh(VSIn v)
{
    VSOut o;
    o.pos = mul(g_viewProj, float4(v.pos, 1.0));
    o.wpos = v.pos; o.nrm = v.nrm; o.col = v.col;
    return o;
}

float3 toneMap(float3 c)
{
    c = saturate((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14));
    return sqrt(c);
}

float4 PS_Mesh(VSOut i) : SV_Target
{
    float3 albedo = (g_draw.w > 0.5) ? i.col : g_albedo.rgb;
    float3 n = normalize(i.nrm);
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
    }

    float3 rgb = albedo;
    if (g_draw.z < 0.5)
    {
        float3 lighting = lerp(g_ambGround.rgb, g_ambSky.rgb, n.y * 0.5 + 0.5);
        float ndl = saturate(dot(n, -g_sunDir.xyz));
        lighting += g_sunColor.rgb * (g_sunDir.w * ndl);
        float spec = 0.0;
        if (g_draw.x > 0.0 && ndl > 0.0)
        {
            float3 h = normalize(-g_sunDir.xyz + eyeDelta / dist);
            spec += pow(saturate(dot(n, h)), g_draw.y) * g_draw.x * g_sunDir.w;
        }
        for (int li = 0; li < 2; ++li)
        {
            float3 lp = (li == 0) ? g_light0.xyz : g_light1.xyz;
            float4 lc = (li == 0) ? g_light0Color : g_light1Color;
            float radius = (li == 0) ? g_light0.w : g_light1.w;
            float3 delta = lp - i.wpos;
            float d2 = dot(delta, delta);
            if (d2 > radius * radius || d2 < 1e-10) continue;
            float dl = sqrt(d2);
            float falloff = 1.0 - dl / radius;
            falloff *= falloff;
            lighting += lc.rgb * (lc.w * falloff * saturate(dot(n, delta / dl)));
            if (g_draw.x > 0.0)
            {
                float3 h = normalize(delta / dl + eyeDelta / dist);
                spec += pow(saturate(dot(n, h)), g_draw.y) * g_draw.x * lc.w * falloff;
            }
        }
        rgb = albedo * lighting + spec;
        float fogX = dist * g_fogParams.x * 1.13;
        rgb = lerp(rgb, g_fogColor.rgb, min(fogX / (1.0 + fogX), 0.85));
    }
    return float4(toneMap(rgb), g_albedo.a);
}

struct LineIn { float3 pos : POSITION; float4 col : COLOR; };
struct LineOut { float4 pos : SV_POSITION; float4 col : COLOR; };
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
    float t = saturate(i.pos.y / max(1.0, g_screen.x));
    const float horizonT = 0.56;
    float3 c = (t < horizonT)
        ? lerp(g_skyZenith.rgb, g_skyHorizon.rgb, smoothstep(0.0, 1.0, t / horizonT))
        : lerp(g_skyHorizon.rgb, g_skyGround.rgb, smoothstep(0.0, 1.0, (t - horizonT) / (1.0 - horizonT)));
    return float4(toneMap(c), 1.0);
}

LineOut VS_Line(LineIn v)
{
    LineOut o; o.pos = mul(g_viewProj, float4(v.pos, 1.0)); o.col = v.col; return o;
}
float4 PS_Line(LineOut i) : SV_Target { return i.col; }
)";

template <typename T>
void release(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

}  // namespace detail_rasterizergpu
using namespace detail_rasterizergpu;

struct Rasterizer::GpuBackend {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D11Texture2D* color_target = nullptr;
    ID3D11RenderTargetView* color_view = nullptr;
    ID3D11Texture2D* depth_target = nullptr;
    ID3D11DepthStencilView* depth_view = nullptr;
    ID3D11Texture2D* staging = nullptr;
    ID3D11Texture2D* resolve_target = nullptr;  // MSAA 解析目标（非多重采样，可拷贝到 staging）
    UINT sample_count = 1;
    // 静态网格顶点缓冲缓存（地形等）：修订号不变就不重新上传
    ID3D11Buffer* static_vb = nullptr;
    UINT static_vb_capacity = 0;
    const void* cached_mesh_key = nullptr;
    int cached_mesh_revision = -1;
    UINT cached_vertex_count = 0;
    ID3D11VertexShader* mesh_vs = nullptr;
    ID3D11PixelShader* mesh_ps = nullptr;
    ID3D11VertexShader* line_vs = nullptr;
    ID3D11PixelShader* line_ps = nullptr;
    ID3D11VertexShader* sky_vs = nullptr;
    ID3D11PixelShader* sky_ps = nullptr;
    ID3D11InputLayout* mesh_layout = nullptr;
    ID3D11InputLayout* line_layout = nullptr;
    ID3D11Buffer* cb_frame = nullptr;
    ID3D11Buffer* cb_draw = nullptr;
    ID3D11Buffer* vb_mesh = nullptr;
    ID3D11Buffer* vb_line = nullptr;
    ID3D11RasterizerState* rs = nullptr;
    ID3D11DepthStencilState* dss_write = nullptr;
    ID3D11DepthStencilState* dss_test = nullptr;
    ID3D11BlendState* bs = nullptr;
    ID3D11Texture2D* ov_tex = nullptr;
    ID3D11ShaderResourceView* ov_srv = nullptr;
    ID3D11Texture2D* dist_tex = nullptr;
    ID3D11ShaderResourceView* dist_srv = nullptr;
    ID3D11SamplerState* samp = nullptr;

    int width = 0, height = 0, ov_w = 0, ov_h = 0;
    Mat4 last_vp;
    bool init_attempted = false;
    bool ready = false;
    std::vector<LineVertex> line_scratch;

    struct FrameCB {
        float view_proj[16];
        float eye[4], sun_dir[4], sun_color[4];
        float amb_sky[4], amb_ground[4], fog_color[4], fog_params[4];
        float light0[4], light0_color[4], light1[4], light1_color[4];
        float ov_origin[4], ov_dim[4];
        float sky_zenith[4], sky_horizon[4], sky_ground[4], screen[4];
    };
    struct DrawCB {
        float albedo[4], draw[4], flags[4];
    };

    bool init();
    bool ensureSize(int w, int h);
    void uploadOverlay(const ShadeEnv& env);
    void begin(const ShadeEnv& env, const Mat4& view, const Mat4& projection);
    void drawMesh(const Mesh& mesh, const Material& material);
    void drawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha, bool depth_test);
    void end(std::vector<unsigned char>* out, int* out_w, int* out_h);
    void shutdown();
};

bool Rasterizer::GpuBackend::init() {
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
                                 &device, &level, &context))) {
        LOG_FILE_INFO("GPU: device creation failed, using CPU rasterizer");
        return false;
    }

    auto compile = [&](const char* entry, const char* target, ID3DBlob** blob) {
        ID3DBlob* error = nullptr;
        const HRESULT hr = D3DCompile(kShader, std::strlen(kShader), nullptr, nullptr, nullptr, entry, target,
                                      D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, blob, &error);
        if (FAILED(hr)) {
            LOG_FILE_ERROR("GPU: {} compile failed: {}", entry,
                           error ? static_cast<const char*>(error->GetBufferPointer()) : "unknown");
            if (error) error->Release();
            return false;
        }
        return true;
    };

    ID3DBlob* vs = nullptr;
    ID3DBlob* ps = nullptr;
    if (!compile("VS_Mesh", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &mesh_vs);
    const D3D11_INPUT_ELEMENT_DESC mesh_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(mesh_desc, 3, vs->GetBufferPointer(), vs->GetBufferSize(), &mesh_layout);
    vs->Release();
    if (!compile("PS_Mesh", "ps_5_0", &ps)) return false;
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &mesh_ps);
    ps->Release();

    if (!compile("VS_Line", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &line_vs);
    const D3D11_INPUT_ELEMENT_DESC line_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(line_desc, 2, vs->GetBufferPointer(), vs->GetBufferSize(), &line_layout);
    vs->Release();
    if (!compile("VS_Sky", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &sky_vs);
    vs->Release();
    if (!compile("PS_Sky", "ps_5_0", &ps)) return false;
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &sky_ps);
    ps->Release();
    if (!compile("PS_Line", "ps_5_0", &ps)) return false;
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &line_ps);
    ps->Release();

    D3D11_BUFFER_DESC bd = {};
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.ByteWidth = sizeof(FrameCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_frame))) return false;
    bd.ByteWidth = sizeof(DrawCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_draw))) return false;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.ByteWidth = sizeof(MeshVertex) * 400000;  // 地形 3.2 万三角形 = 9.8 万顶点，留足余量
    if (FAILED(device->CreateBuffer(&bd, nullptr, &vb_mesh))) return false;
    bd.ByteWidth = sizeof(LineVertex) * 2 * 65536;
    if (FAILED(device->CreateBuffer(&bd, nullptr, &vb_line))) return false;

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (FAILED(device->CreateRasterizerState(&rd, &rs))) return false;

    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_LESS;
    if (FAILED(device->CreateDepthStencilState(&dd, &dss_write))) return false;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if (FAILED(device->CreateDepthStencilState(&dd, &dss_test))) return false;

    D3D11_BLEND_DESC bld = {};
    bld.RenderTarget[0].BlendEnable = TRUE;
    bld.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bld.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bld.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bld.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bld.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device->CreateBlendState(&bld, &bs))) return false;

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&sd, &samp))) return false;

    LOG_FILE_INFO("GPU: D3D11 backend ready (feature level {}.{})", (level >> 12) & 0xF, (level >> 8) & 0xF);
    return true;
}

bool Rasterizer::GpuBackend::ensureSize(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (width == w && height == h && color_target) return true;
    release(color_view);
    release(color_target);
    release(depth_view);
    release(depth_target);
    release(staging);
    release(resolve_target);
    if (static_vb) { static_vb->Release(); static_vb = nullptr; }
    static_vb_capacity = 0;
    cached_mesh_key = nullptr;
    cached_mesh_revision = -1;
    width = height = 0;

    // 4x MSAA：检查设备支持，不支持就退到 1x
    UINT levels = 0;
    sample_count = 1;
    if (SUCCEEDED(device->CheckMultisampleQualityLevels(DXGI_FORMAT_B8G8R8A8_UNORM, 4, &levels)) && levels > 0) {
        sample_count = 4;
    }

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = sample_count;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &color_target))) return false;
    if (FAILED(device->CreateRenderTargetView(color_target, nullptr, &color_view))) return false;

    D3D11_TEXTURE2D_DESC dtd = td;
    dtd.Format = DXGI_FORMAT_D32_FLOAT;
    dtd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(device->CreateTexture2D(&dtd, nullptr, &depth_target))) return false;
    if (FAILED(device->CreateDepthStencilView(depth_target, nullptr, &depth_view))) return false;

    if (sample_count > 1) {
        D3D11_TEXTURE2D_DESC rd = td;
        rd.SampleDesc.Count = 1;
        rd.BindFlags = 0;
        if (FAILED(device->CreateTexture2D(&rd, nullptr, &resolve_target))) return false;
    }

    D3D11_TEXTURE2D_DESC st = td;
    st.SampleDesc.Count = 1;
    st.Usage = D3D11_USAGE_STAGING;
    st.BindFlags = 0;
    st.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&st, nullptr, &staging))) return false;
    width = w;
    height = h;
    return true;
}

void Rasterizer::GpuBackend::uploadOverlay(const ShadeEnv& env) {
    if (!env.overlay.texels || !env.overlay.distance || env.overlay.width <= 0 || env.overlay.height <= 0) return;
    const int w = env.overlay.width;
    const int h = env.overlay.height;

    if (ov_w != w || ov_h != h || !ov_tex) {
        release(ov_srv); release(ov_tex); release(dist_srv); release(dist_tex);
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(w);
        td.Height = static_cast<UINT>(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DYNAMIC;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device->CreateTexture2D(&td, nullptr, &ov_tex)) ||
            FAILED(device->CreateShaderResourceView(ov_tex, nullptr, &ov_srv))) {
            ov_w = ov_h = 0;
            return;
        }
        D3D11_TEXTURE2D_DESC dd = td;
        dd.Format = DXGI_FORMAT_R32_FLOAT;
        if (FAILED(device->CreateTexture2D(&dd, nullptr, &dist_tex)) ||
            FAILED(device->CreateShaderResourceView(dist_tex, nullptr, &dist_srv))) {
            ov_w = ov_h = 0;
            return;
        }
        ov_w = w;
        ov_h = h;
    }

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(ov_tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        for (int y = 0; y < h; ++y) {
            std::memcpy(static_cast<unsigned char*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                        env.overlay.texels + static_cast<size_t>(y) * w, static_cast<size_t>(w) * sizeof(Vec4));
        }
        context->Unmap(ov_tex, 0);
    }
    if (SUCCEEDED(context->Map(dist_tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        for (int y = 0; y < h; ++y) {
            std::memcpy(static_cast<unsigned char*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                        env.overlay.distance + static_cast<size_t>(y) * w, static_cast<size_t>(w) * sizeof(float));
        }
        context->Unmap(dist_tex, 0);
    }
}
void Rasterizer::GpuBackend::begin(const ShadeEnv& env, const Mat4& view, const Mat4& projection) {
    uploadOverlay(env);

    const Mat4 vp = projection * view;
    last_vp = vp;
    FrameCB cb = {};
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) cb.view_proj[r * 4 + c] = vp.m[r][c];
    cb.eye[0] = env.eye.x; cb.eye[1] = env.eye.y; cb.eye[2] = env.eye.z; cb.eye[3] = 1.0f;
    cb.sun_dir[0] = env.sun.direction.x; cb.sun_dir[1] = env.sun.direction.y; cb.sun_dir[2] = env.sun.direction.z;
    cb.sun_dir[3] = env.sun.intensity;
    cb.sun_color[0] = env.sun.color.x; cb.sun_color[1] = env.sun.color.y; cb.sun_color[2] = env.sun.color.z;
    cb.amb_sky[0] = env.ambient_sky.x; cb.amb_sky[1] = env.ambient_sky.y; cb.amb_sky[2] = env.ambient_sky.z;
    cb.amb_ground[0] = env.ambient_ground.x; cb.amb_ground[1] = env.ambient_ground.y;
    cb.amb_ground[2] = env.ambient_ground.z;
    cb.fog_color[0] = env.fog_color.x; cb.fog_color[1] = env.fog_color.y; cb.fog_color[2] = env.fog_color.z;
    cb.fog_params[0] = env.fog_density;
    if (!env.points.empty()) {
        cb.light0[0] = env.points[0].position.x; cb.light0[1] = env.points[0].position.y;
        cb.light0[2] = env.points[0].position.z; cb.light0[3] = env.points[0].radius;
        cb.light0_color[0] = env.points[0].color.x; cb.light0_color[1] = env.points[0].color.y;
        cb.light0_color[2] = env.points[0].color.z; cb.light0_color[3] = env.points[0].intensity;
    }
    if (env.points.size() > 1) {
        cb.light1[0] = env.points[1].position.x; cb.light1[1] = env.points[1].position.y;
        cb.light1[2] = env.points[1].position.z; cb.light1[3] = env.points[1].radius;
        cb.light1_color[0] = env.points[1].color.x; cb.light1_color[1] = env.points[1].color.y;
        cb.light1_color[2] = env.points[1].color.z; cb.light1_color[3] = env.points[1].intensity;
    }
    cb.ov_origin[0] = env.overlay.world_origin.x; cb.ov_origin[1] = env.overlay.world_origin.z;
    cb.ov_origin[2] = env.overlay.world_size.x; cb.ov_origin[3] = env.overlay.world_size.z;
    cb.ov_dim[0] = static_cast<float>(env.overlay.width);
    cb.ov_dim[1] = static_cast<float>(env.overlay.height);
    cb.ov_dim[2] = env.overlay.band_width;
    cb.ov_dim[3] = env.overlay.strength;
    cb.sky_zenith[0] = env.sky_zenith.x; cb.sky_zenith[1] = env.sky_zenith.y; cb.sky_zenith[2] = env.sky_zenith.z;
    cb.sky_horizon[0] = env.fog_color.x; cb.sky_horizon[1] = env.fog_color.y; cb.sky_horizon[2] = env.fog_color.z;
    cb.sky_ground[0] = env.sky_ground.x; cb.sky_ground[1] = env.sky_ground.y; cb.sky_ground[2] = env.sky_ground.z;
    cb.screen[0] = static_cast<float>(height);

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(cb_frame, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_frame, 0);
    }

    ID3D11RenderTargetView* rtvs[1] = {color_view};
    context->OMSetRenderTargets(1, rtvs, depth_view);
    const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    context->ClearRenderTargetView(color_view, clear);
    context->ClearDepthStencilView(depth_view, D3D11_CLEAR_DEPTH, 1.0f, 0);
    D3D11_VIEWPORT vprt = {0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
    context->RSSetViewports(1, &vprt);
    context->RSSetState(rs);
    context->OMSetBlendState(bs, nullptr, 0xFFFFFFFF);
    context->VSSetConstantBuffers(0, 1, &cb_frame);
    context->PSSetConstantBuffers(0, 1, &cb_frame);
    context->PSSetConstantBuffers(1, 1, &cb_draw);

    // 天空渐变：一个全屏三角形，直接按屏幕 y 做 zenith→horizon→ground 插值
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(sky_vs, nullptr, 0);
    context->PSSetShader(sky_ps, nullptr, 0);
    context->OMSetDepthStencilState(dss_test, 0);
    context->Draw(3, 0);
}
void Rasterizer::GpuBackend::drawMesh(const Mesh& mesh, const Material& material) {
    const size_t tri_count = mesh.indices.size() / 3;
    if (tri_count == 0 || tri_count * 3 > 400000) return;
    const UINT vertex_count = static_cast<UINT>(tri_count * 3);

    // 静态网格缓存：地形只在雕刻/重建时变化，用 (数据指针, 修订号, 顶点数) 判定，
    // 命中时连 CPU 端的顶点展开都省掉，直接复用显存里的缓冲。
    // 只缓存「原地复用、修订号有效」的网格（地形这类）。物体等每帧新建的临时 Mesh 地址会被
    // 分配器复用、revision 恒为 0，按指针缓存会误命中，导致顶点缓冲不更新（表现为物体闪烁）。
    const bool cacheable = mesh.revision > 0;
    const bool cache_hit = cacheable && static_vb &&
                           cached_mesh_key == static_cast<const void*>(mesh.vertices.data()) &&
                           cached_mesh_revision == mesh.revision && cached_vertex_count == vertex_count;
    if (!cache_hit) {
        std::vector<MeshVertex> verts(vertex_count);
        for (size_t i = 0; i < vertex_count; ++i) {
            const Vertex& v = mesh.vertices[mesh.indices[i]];
            MeshVertex& mv = verts[i];
            mv.pos[0] = v.position.x; mv.pos[1] = v.position.y; mv.pos[2] = v.position.z;
            mv.nrm[0] = v.normal.x; mv.nrm[1] = v.normal.y; mv.nrm[2] = v.normal.z;
            mv.col[0] = v.color.x; mv.col[1] = v.color.y; mv.col[2] = v.color.z;
        }

        if (static_vb_capacity < vertex_count) {
            if (static_vb) {
                static_vb->Release();
                static_vb = nullptr;
            }
            D3D11_BUFFER_DESC vbd = {};
            vbd.Usage = D3D11_USAGE_DEFAULT;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.ByteWidth = sizeof(MeshVertex) * vertex_count;
            if (FAILED(device->CreateBuffer(&vbd, nullptr, &static_vb))) return;
            static_vb_capacity = vertex_count;
        }
        // 必须给精确的 box：传 nullptr 会按整个缓冲大小读取源数据，小网格会越界访问。
        D3D11_BOX box = {0, 0, 0, static_cast<UINT>(sizeof(MeshVertex) * vertex_count), 1, 1};
        context->UpdateSubresource(static_vb, 0, &box, verts.data(), 0, 0);
        cached_mesh_key = mesh.vertices.data();
        cached_mesh_revision = mesh.revision;
        cached_vertex_count = vertex_count;
    }

    D3D11_MAPPED_SUBRESOURCE mapped = {};

    DrawCB cb = {};
    cb.albedo[0] = material.albedo.x; cb.albedo[1] = material.albedo.y; cb.albedo[2] = material.albedo.z;
    cb.albedo[3] = material.alpha;
    cb.draw[0] = material.specular;
    cb.draw[1] = material.shininess;
    cb.draw[2] = material.unlit ? 1.0f : 0.0f;
    cb.draw[3] = material.use_vertex_color ? 1.0f : 0.0f;
    cb.flags[0] = material.ground_overlay ? 1.0f : 0.0f;
    if (SUCCEEDED(context->Map(cb_draw, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_draw, 0);
    }

    const UINT stride = sizeof(MeshVertex);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, &static_vb, &stride, &offset);
    context->IASetInputLayout(mesh_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(mesh_vs, nullptr, 0);
    context->PSSetShader(mesh_ps, nullptr, 0);
    ID3D11ShaderResourceView* srvs[2] = {ov_srv, dist_srv};
    context->PSSetShaderResources(0, 2, srvs);
    context->PSSetSamplers(0, 1, &samp);
    context->OMSetDepthStencilState(material.alpha >= 0.999f ? dss_write : dss_test, 0);
    context->Draw(vertex_count, 0);
}

void Rasterizer::GpuBackend::drawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha,
                                      bool depth_test) {
    LineVertex verts[2] = {{a.x, a.y, a.z, color.x, color.y, color.z, alpha},
                           {b.x, b.y, b.z, color.x, color.y, color.z, alpha}};
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(vb_line, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, verts, sizeof(verts));
    context->Unmap(vb_line, 0);

    const UINT stride = sizeof(LineVertex);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, &vb_line, &stride, &offset);
    context->IASetInputLayout(line_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    context->VSSetShader(line_vs, nullptr, 0);
    context->PSSetShader(line_ps, nullptr, 0);
    context->OMSetDepthStencilState(depth_test ? dss_test : dss_test, 0);
    context->Draw(2, 0);
}

void Rasterizer::GpuBackend::end(std::vector<unsigned char>* out, int* out_w, int* out_h) {
    if (!out || !out_w || !out_h || !staging) return;
    if (sample_count > 1 && resolve_target) {
        context->ResolveSubresource(resolve_target, 0, color_target, 0, DXGI_FORMAT_B8G8R8A8_UNORM);
        context->CopyResource(staging, resolve_target);
    } else {
        context->CopyResource(staging, color_target);
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) return;
    const size_t row = static_cast<size_t>(width) * 4;
    out->resize(row * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        std::memcpy(out->data() + static_cast<size_t>(y) * row,
                    static_cast<const unsigned char*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, row);
    }
    context->Unmap(staging, 0);
    *out_w = width;
    *out_h = height;
}

void Rasterizer::GpuBackend::shutdown() {
    release(ov_srv); release(ov_tex); release(dist_srv); release(dist_tex); release(samp);
    release(bs); release(dss_write); release(dss_test); release(rs);
    release(vb_mesh); release(vb_line); release(cb_frame); release(cb_draw);
    release(mesh_layout); release(line_layout);
    release(mesh_ps); release(mesh_vs); release(line_ps); release(line_vs);
    release(staging); release(resolve_target); release(depth_view); release(depth_target); release(color_view); release(color_target);
    if (static_vb) { static_vb->Release(); static_vb = nullptr; }
    release(context); release(device);
}

Rasterizer::Rasterizer() : gpu_(new GpuBackend()) {}
Rasterizer::~Rasterizer() {
    if (gpu_) {
        gpu_->shutdown();
        gpu_.reset();
    }
}

bool Rasterizer::copyGpuCanvasTo(unsigned char* surface, int surface_w, int surface_h, int offset_x,
                                 int offset_y) const {
    if (!gpu_ready_ || gpu_canvas_.empty() || !surface) return false;
    for (int y = 0; y < gpu_h_; ++y) {
        const int dy = offset_y + y;
        if (dy < 0 || dy >= surface_h) continue;
        const unsigned char* src = gpu_canvas_.data() + static_cast<size_t>(y) * gpu_w_ * 4;
        unsigned char* dst = surface + (static_cast<size_t>(dy) * surface_w + offset_x) * 4;
        std::memcpy(dst, src, static_cast<size_t>(gpu_w_) * 4);
    }
    return true;
}
bool Rasterizer::gpuBegin(int width, int height, const ShadeEnv& env, const Mat4& view, const Mat4& projection) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return false;
    if (!gpu_->ensureSize(width, height)) return false;
    gpu_->begin(env, view, projection);
    return true;
}

void Rasterizer::gpuDrawMesh(const Mesh& mesh, const Material& material) {
    if (gpu_ && gpu_->ready) gpu_->drawMesh(mesh, material);
}

void Rasterizer::gpuDrawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha, bool depth_test) {
    if (gpu_ && gpu_->ready) gpu_->drawLine(a, b, color, alpha, depth_test);
}

void Rasterizer::gpuEnd() {
    if (gpu_ && gpu_->ready) gpu_->end(&gpu_canvas_, &gpu_w_, &gpu_h_);
}
}  // namespace core
}  // namespace cec
