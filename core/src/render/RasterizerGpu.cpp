// D3D11 光栅化后端：把三角形/线段交给显卡绘制，CPU 软光栅保留作回退。
// 仅供 Rasterizer 内部使用（见 Rasterizer.h 的前置声明）。

#include "cec/core/render/Rasterizer.h"

#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "cec/core/diagnostics/Log.h"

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
    float offs[2];
};
struct InstanceVertex {
    float model[16];   // row-major model matrix (4 rows)
    float normal[12];  // row-major normal matrix upper 3x3, padded to 3 rows of 4
    float color[4];    // rgb + alpha
    float draw[4];     // x=specular y=shininess
};
struct GpuLight {
    float pos_radius[4];
    float color_intensity[4];
};
struct TileHeader {
    unsigned int offset;
    unsigned int count;
};
constexpr int kLightTileSize = 64;
constexpr int kMaxGpuLights = 4096;

const char* kShader = R"(
cbuffer Frame : register(b0)
{
    row_major float4x4 g_viewProj;
    float4 g_eye; float4 g_sunDir; float4 g_sunColor;
    float4 g_ambSky; float4 g_ambGround; float4 g_fogColor; float4 g_fogParams;
    float4 g_ovOrigin; float4 g_ovDim;
    float4 g_skyZenith; float4 g_skyHorizon; float4 g_skyGround; float4 g_screen;
    float4 g_hiColor;
    float4 g_tileParams; // x=列数 y=行数 z=瓦片像素尺寸
};
cbuffer Draw : register(b1)
{
    float4 g_albedo;   // rgb,a
    float4 g_draw;     // x=高光 y=光泽 z=unlit w=顶点色
    float4 g_flags;    // x=覆盖层
};
struct GpuLight
{
    float4 posRadius;
    float4 colorIntensity;
};
Texture2D g_ovTex : register(t0);
Texture2D<float> g_distTex : register(t1);
Texture2D<float> g_hiTex : register(t2);
StructuredBuffer<GpuLight> g_lights : register(t3);
StructuredBuffer<uint2> g_tileHeaders : register(t4);
StructuredBuffer<uint> g_tileIndices : register(t5);
SamplerState g_samp : register(s0);

struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float3 col : COLOR; };
struct VSOut { float4 pos : SV_POSITION; float3 wpos : TEXCOORD0; float3 nrm : TEXCOORD1; float3 col : TEXCOORD2; float4 instColor : TEXCOORD3; float4 instDraw : TEXCOORD4; };

VSOut VS_Mesh(VSIn v)
{
    VSOut o;
    o.pos = mul(g_viewProj, float4(v.pos, 1.0));
    o.wpos = v.pos; o.nrm = v.nrm; o.col = v.col;
    o.instColor = float4(0.0, 0.0, 0.0, 0.0);
    o.instDraw = float4(0.0, 0.0, 0.0, 0.0);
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
};

VSOut VS_MeshInstanced(VSInstIn v)
{
    VSOut o;
    row_major float4x4 model = float4x4(v.m0, v.m1, v.m2, v.m3);
    float4 wp = mul(model, float4(v.pos, 1.0));
    o.pos = mul(g_viewProj, wp);
    o.wpos = wp.xyz;
    row_major float3x3 nm = float3x3(v.n0.xyz, v.n1.xyz, v.n2.xyz);
    o.nrm = mul(nm, v.nrm);
    o.col = v.col;
    o.instColor = v.instColor;
    o.instDraw = v.instDraw;
    return o;
}

float3 toneMap(float3 c)
{
    c = saturate((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14));
    return sqrt(c);
}

float4 PS_Mesh(VSOut i) : SV_Target
{
    const bool inst = g_flags.y > 0.5;
    float3 albedo = inst ? i.instColor.rgb : ((g_draw.w > 0.5) ? i.col : g_albedo.rgb);
    const float specularStrength = inst ? i.instDraw.x : g_draw.x;
    const float shininess = inst ? i.instDraw.y : g_draw.y;
    const float alpha = inst ? i.instColor.a : g_albedo.a;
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
        float3 lighting = lerp(g_ambGround.rgb, g_ambSky.rgb, n.y * 0.5 + 0.5);
        float ndl = saturate(dot(n, -g_sunDir.xyz));
        lighting += g_sunColor.rgb * (g_sunDir.w * ndl);
        float spec = 0.0;
        if (specularStrength > 0.0 && ndl > 0.0)
        {
            float3 h = normalize(-g_sunDir.xyz + eyeDelta / dist);
            spec += pow(saturate(dot(n, h)), shininess) * specularStrength * g_sunDir.w;
        }
        uint2 tileCoord = uint2(
            min((uint)(i.pos.x / g_tileParams.z), (uint)g_tileParams.x - 1),
            min((uint)(i.pos.y / g_tileParams.z), (uint)g_tileParams.y - 1));
        uint tileIndex = tileCoord.y * (uint)g_tileParams.x + tileCoord.x;
        uint2 tileHeader = g_tileHeaders[tileIndex];
        for (uint k = 0; k < tileHeader.y; ++k)
        {
            uint li = g_tileIndices[tileHeader.x + k];
            GpuLight light = g_lights[li];
            float4 lpInfo = light.posRadius;
            float3 lp = lpInfo.xyz;
            float radius = lpInfo.w;
            float4 lc = light.colorIntensity;
            float3 delta = lp - i.wpos;
            float d2 = dot(delta, delta);
            if (d2 > radius * radius || d2 < 1e-10) continue;
            float dl = sqrt(d2);
            float falloff = 1.0 - dl / radius;
            falloff *= falloff;
            lighting += lc.rgb * (lc.w * falloff * saturate(dot(n, delta / dl)));
            if (specularStrength > 0.0)
            {
                float3 h = normalize(delta / dl + eyeDelta / dist);
                spec += pow(saturate(dot(n, h)), shininess) * specularStrength * lc.w * falloff;
            }
        }
        rgb = albedo * lighting + spec;
        float fogX = dist * g_fogParams.x * 1.13;
        rgb = lerp(rgb, g_fogColor.rgb, min(fogX / (1.0 + fogX), 0.85));
    }
    return float4(toneMap(rgb), alpha);
}

struct LineIn { float3 pos : POSITION; float4 col : COLOR; float2 offs : TEXCOORD0; };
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
    LineOut o;
    float4 clip = mul(g_viewProj, float4(v.pos, 1.0));
    clip.xy += v.offs * clip.w;
    o.pos = clip;
    o.col = v.col;
    return o;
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
    // 每个静态网格各自的顶点缓冲缓存（地形、行政区边界等），互不覆盖
    struct CachedMeshVB {
        ID3D11Buffer* vb = nullptr;
        UINT capacity = 0;
        int revision = -1;
        UINT vertex_count = 0;
    };
    std::unordered_map<const void*, CachedMeshVB> static_meshes_;
    ID3D11VertexShader* mesh_vs = nullptr;
    ID3D11VertexShader* mesh_inst_vs = nullptr;
    ID3D11PixelShader* mesh_ps = nullptr;
    ID3D11VertexShader* line_vs = nullptr;
    ID3D11PixelShader* line_ps = nullptr;
    ID3D11VertexShader* sky_vs = nullptr;
    ID3D11PixelShader* sky_ps = nullptr;
    ID3D11InputLayout* mesh_layout = nullptr;
    ID3D11InputLayout* instance_layout = nullptr;
    ID3D11InputLayout* line_layout = nullptr;
    ID3D11Buffer* cb_frame = nullptr;
    ID3D11Buffer* cb_draw = nullptr;
    ID3D11Buffer* vb_mesh = nullptr;
    ID3D11Buffer* vb_instance = nullptr;
    UINT vb_instance_capacity = 0;
    ID3D11Buffer* vb_line = nullptr;
    ID3D11RasterizerState* rs = nullptr;
    ID3D11DepthStencilState* dss_write = nullptr;
    ID3D11DepthStencilState* dss_test = nullptr;
    ID3D11DepthStencilState* dss_none = nullptr;
    ID3D11BlendState* bs = nullptr;
    ID3D11Texture2D* ov_tex = nullptr;
    ID3D11ShaderResourceView* ov_srv = nullptr;
    ID3D11Texture2D* dist_tex = nullptr;
    ID3D11ShaderResourceView* dist_srv = nullptr;
    ID3D11Texture2D* hi_tex = nullptr;
    ID3D11ShaderResourceView* hi_srv = nullptr;
    ID3D11Buffer* light_buffer = nullptr;
    ID3D11ShaderResourceView* light_srv = nullptr;
    UINT light_capacity = 0;
    ID3D11Buffer* tile_header_buffer = nullptr;
    ID3D11ShaderResourceView* tile_header_srv = nullptr;
    UINT tile_header_capacity = 0;
    ID3D11Buffer* tile_index_buffer = nullptr;
    ID3D11ShaderResourceView* tile_index_srv = nullptr;
    UINT tile_index_capacity = 0;
    bool light_overflow_warned = false;
    std::vector<GpuLight> gpu_lights_scratch;
    std::vector<TileHeader> tile_headers_scratch;
    std::vector<unsigned int> tile_counts_scratch;
    std::vector<unsigned int> tile_indices_scratch;
    ID3D11SamplerState* samp = nullptr;

    int width = 0, height = 0, ov_w = 0, ov_h = 0;
    int hi_w = 0, hi_h = 0, cached_hi_revision = -2;
    Mat4 last_vp;
    bool init_attempted = false;
    bool ready = false;
    std::vector<LineVertex> pending_lines_;
    bool pending_line_depth_ = true;
    bool pending_line_depth_set_ = false;
    void flushLines();

    struct FrameCB {
        float view_proj[16];
        float eye[4], sun_dir[4], sun_color[4];
        float amb_sky[4], amb_ground[4], fog_color[4], fog_params[4];
        float ov_origin[4], ov_dim[4];
        float sky_zenith[4], sky_horizon[4], sky_ground[4], screen[4];
        float hi_color[4];
        float tile_params[4];
    };
    struct DrawCB {
        float albedo[4], draw[4], flags[4];
    };

    bool init();
    bool ensureSize(int w, int h);
    void uploadOverlay(const ShadeEnv& env);
    bool ensureStructuredBuffer(ID3D11Buffer** buffer, ID3D11ShaderResourceView** srv, UINT* capacity, UINT stride,
                                UINT required);
    void uploadStructuredBuffer(ID3D11Buffer* buffer, const void* data, size_t bytes);
    void updateLightsAndTiles(const ShadeEnv& env, const Mat4& view, const Mat4& projection);
    void begin(const ShadeEnv& env, const Mat4& view, const Mat4& projection);
    ID3D11Buffer* cachedMeshBuffer(const Mesh& mesh, UINT vertex_count);
    void drawMesh(const Mesh& mesh, const Material& material);
    void drawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances);
    void drawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha, bool depth_test, float offset_x,
                  float offset_y);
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

    if (!compile("VS_MeshInstanced", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &mesh_inst_vs);
    const D3D11_INPUT_ELEMENT_DESC inst_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"INST_ROW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_NRM", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_NRM", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_NRM", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 96, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 112, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_DRAW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 128, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if (FAILED(device->CreateInputLayout(inst_desc, 12, vs->GetBufferPointer(), vs->GetBufferSize(), &instance_layout))) {
        LOG_FILE_ERROR("GPU: instanced input layout creation failed");
        vs->Release();
        return false;
    }
    vs->Release();

    if (!compile("PS_Mesh", "ps_5_0", &ps)) return false;
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &mesh_ps);
    ps->Release();

    if (!compile("VS_Line", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &line_vs);
    const D3D11_INPUT_ELEMENT_DESC line_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(line_desc, 3, vs->GetBufferPointer(), vs->GetBufferSize(), &line_layout);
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
    // 非缓存临时网格（放置虚影等）走 DEFAULT 顶点缓冲，支持局部 UpdateSubresource。
    D3D11_BUFFER_DESC vbd = {};
    vbd.Usage = D3D11_USAGE_DEFAULT;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbd.ByteWidth = sizeof(MeshVertex) * 400000;  // 地形 3.2 万三角形 = 9.8 万顶点，留足余量
    if (FAILED(device->CreateBuffer(&vbd, nullptr, &vb_mesh))) return false;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.ByteWidth = sizeof(LineVertex) * 2 * 65536;
    if (FAILED(device->CreateBuffer(&bd, nullptr, &vb_line))) return false;
    vb_instance_capacity = 64;
    bd.ByteWidth = sizeof(InstanceVertex) * vb_instance_capacity;
    if (FAILED(device->CreateBuffer(&bd, nullptr, &vb_instance))) return false;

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
    dd.DepthEnable = FALSE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    if (FAILED(device->CreateDepthStencilState(&dd, &dss_none))) return false;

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
        release(hi_srv); release(hi_tex);
        hi_w = hi_h = 0;
        cached_hi_revision = -2;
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

    const int hi_revision = env.overlay.highlight ? env.overlay.highlight_revision : -1;
    if (hi_revision != cached_hi_revision) {
        if (hi_w != w || hi_h != h || !hi_tex) {
            release(hi_srv); release(hi_tex);
            D3D11_TEXTURE2D_DESC hd = {};
            hd.Width = static_cast<UINT>(w);
            hd.Height = static_cast<UINT>(h);
            hd.MipLevels = 1;
            hd.ArraySize = 1;
            hd.Format = DXGI_FORMAT_R32_FLOAT;
            hd.SampleDesc.Count = 1;
            hd.Usage = D3D11_USAGE_DYNAMIC;
            hd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            hd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(device->CreateTexture2D(&hd, nullptr, &hi_tex)) ||
                FAILED(device->CreateShaderResourceView(hi_tex, nullptr, &hi_srv))) {
                release(hi_srv); release(hi_tex);
                hi_w = hi_h = 0;
                cached_hi_revision = -2;
                return;
            }
            hi_w = w;
            hi_h = h;
        }
        if (SUCCEEDED(context->Map(hi_tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            for (int y = 0; y < h; ++y) {
                float* row = reinterpret_cast<float*>(static_cast<unsigned char*>(mapped.pData) +
                                                      static_cast<size_t>(y) * mapped.RowPitch);
                if (env.overlay.highlight) {
                    std::memcpy(row, env.overlay.highlight + static_cast<size_t>(y) * w,
                                static_cast<size_t>(w) * sizeof(float));
                } else {
                    std::memset(row, 0, static_cast<size_t>(w) * sizeof(float));
                }
            }
            context->Unmap(hi_tex, 0);
        }
        cached_hi_revision = hi_revision;
    }
}
bool Rasterizer::GpuBackend::ensureStructuredBuffer(ID3D11Buffer** buffer, ID3D11ShaderResourceView** srv,
                                                    UINT* capacity, UINT stride, UINT required) {
    if (required < 1) required = 1;
    if (*buffer && *srv && *capacity >= required) return true;
    UINT next = 64;
    while (next < required) next *= 2;
    if (*srv) {
        (*srv)->Release();
        *srv = nullptr;
    }
    if (*buffer) {
        (*buffer)->Release();
        *buffer = nullptr;
    }
    D3D11_BUFFER_DESC bd = {};
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = stride;
    bd.ByteWidth = stride * next;
    if (FAILED(device->CreateBuffer(&bd, nullptr, buffer))) {
        *capacity = 0;
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = DXGI_FORMAT_UNKNOWN;
    sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    sd.Buffer.FirstElement = 0;
    sd.Buffer.NumElements = next;
    if (FAILED(device->CreateShaderResourceView(*buffer, &sd, srv))) {
        (*buffer)->Release();
        *buffer = nullptr;
        *capacity = 0;
        return false;
    }
    *capacity = next;
    return true;
}

void Rasterizer::GpuBackend::uploadStructuredBuffer(ID3D11Buffer* buffer, const void* data, size_t bytes) {
    if (!buffer || !data || bytes == 0) return;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, data, bytes);
    context->Unmap(buffer, 0);
}

void Rasterizer::GpuBackend::updateLightsAndTiles(const ShadeEnv& env, const Mat4& view, const Mat4& projection) {
    int light_count = static_cast<int>(env.points.size());
    if (light_count > kMaxGpuLights) {
        light_count = kMaxGpuLights;
        if (!light_overflow_warned) {
            light_overflow_warned = true;
            LOG_FILE_WARN("GPU: point light count {} exceeds limit {}, extra lights ignored",
                          env.points.size(), kMaxGpuLights);
        }
    }
    if (!ensureStructuredBuffer(&light_buffer, &light_srv, &light_capacity, sizeof(GpuLight),
                                static_cast<UINT>(light_count))) {
        return;
    }
    gpu_lights_scratch.resize(static_cast<size_t>(light_count));
    for (int i = 0; i < light_count; ++i) {
        const PointLight& pl = env.points[static_cast<size_t>(i)];
        GpuLight& dst = gpu_lights_scratch[static_cast<size_t>(i)];
        dst.pos_radius[0] = pl.position.x;
        dst.pos_radius[1] = pl.position.y;
        dst.pos_radius[2] = pl.position.z;
        dst.pos_radius[3] = pl.radius;
        dst.color_intensity[0] = pl.color.x;
        dst.color_intensity[1] = pl.color.y;
        dst.color_intensity[2] = pl.color.z;
        dst.color_intensity[3] = pl.intensity;
    }
    if (light_count > 0) {
        uploadStructuredBuffer(light_buffer, gpu_lights_scratch.data(),
                               gpu_lights_scratch.size() * sizeof(GpuLight));
    }

    const int tiles_x = (width + kLightTileSize - 1) / kLightTileSize;
    const int tiles_y = (height + kLightTileSize - 1) / kLightTileSize;
    const int tile_count = tiles_x * tiles_y;
    if (tile_count <= 0) return;
    tile_counts_scratch.assign(static_cast<size_t>(tile_count), 0u);

    struct TileRange {
        int min_tx = 0;
        int max_tx = -1;
        int min_ty = 0;
        int max_ty = -1;
        bool visible = false;
    };
    std::vector<TileRange> ranges(static_cast<size_t>(light_count));
    const Mat4 vp = projection * view;
    const float focal = std::fabs(projection.m[1][1]) * static_cast<float>(height) * 0.5f;
    for (int i = 0; i < light_count; ++i) {
        const PointLight& pl = env.points[static_cast<size_t>(i)];
        TileRange range;
        const Vec4 clip = vp * Vec4(pl.position, 1.0f);
        if (clip.w <= 0.01f) {
            if (clip.w > -pl.radius) {
                range.min_tx = 0;
                range.max_tx = tiles_x - 1;
                range.min_ty = 0;
                range.max_ty = tiles_y - 1;
                range.visible = true;
            }
        } else {
            const float ndc_x = clip.x / clip.w;
            const float ndc_y = clip.y / clip.w;
            const float sx = (ndc_x * 0.5f + 0.5f) * static_cast<float>(width);
            const float sy = (0.5f - ndc_y * 0.5f) * static_cast<float>(height);
            const float radius_px = pl.radius * focal / clip.w * 1.1f + 2.0f;
            const int min_tx = static_cast<int>(std::floor((sx - radius_px) / static_cast<float>(kLightTileSize)));
            const int max_tx = static_cast<int>(std::floor((sx + radius_px) / static_cast<float>(kLightTileSize)));
            const int min_ty = static_cast<int>(std::floor((sy - radius_px) / static_cast<float>(kLightTileSize)));
            const int max_ty = static_cast<int>(std::floor((sy + radius_px) / static_cast<float>(kLightTileSize)));
            if (max_tx >= 0 && min_tx < tiles_x && max_ty >= 0 && min_ty < tiles_y) {
                range.min_tx = min_tx < 0 ? 0 : min_tx;
                range.max_tx = max_tx > tiles_x - 1 ? tiles_x - 1 : max_tx;
                range.min_ty = min_ty < 0 ? 0 : min_ty;
                range.max_ty = max_ty > tiles_y - 1 ? tiles_y - 1 : max_ty;
                range.visible = true;
            }
        }
        ranges[static_cast<size_t>(i)] = range;
        if (!range.visible) continue;
        for (int ty = range.min_ty; ty <= range.max_ty; ++ty) {
            for (int tx = range.min_tx; tx <= range.max_tx; ++tx) {
                ++tile_counts_scratch[static_cast<size_t>(ty * tiles_x + tx)];
            }
        }
    }

    tile_headers_scratch.resize(static_cast<size_t>(tile_count));
    unsigned int total_indices = 0;
    for (int i = 0; i < tile_count; ++i) {
        tile_headers_scratch[static_cast<size_t>(i)].offset = total_indices;
        tile_headers_scratch[static_cast<size_t>(i)].count = tile_counts_scratch[static_cast<size_t>(i)];
        total_indices += tile_counts_scratch[static_cast<size_t>(i)];
    }
    if (!ensureStructuredBuffer(&tile_header_buffer, &tile_header_srv, &tile_header_capacity, sizeof(TileHeader),
                                static_cast<UINT>(tile_count))) {
        return;
    }
    uploadStructuredBuffer(tile_header_buffer, tile_headers_scratch.data(),
                           tile_headers_scratch.size() * sizeof(TileHeader));
    if (!ensureStructuredBuffer(&tile_index_buffer, &tile_index_srv, &tile_index_capacity, sizeof(unsigned int),
                                total_indices)) {
        return;
    }
    if (total_indices > 0) {
        tile_indices_scratch.resize(static_cast<size_t>(total_indices));
        std::vector<unsigned int> cursor(static_cast<size_t>(tile_count), 0u);
        for (int i = 0; i < tile_count; ++i) {
            cursor[static_cast<size_t>(i)] = tile_headers_scratch[static_cast<size_t>(i)].offset;
        }
        for (int i = 0; i < light_count; ++i) {
            const TileRange& range = ranges[static_cast<size_t>(i)];
            if (!range.visible) continue;
            for (int ty = range.min_ty; ty <= range.max_ty; ++ty) {
                for (int tx = range.min_tx; tx <= range.max_tx; ++tx) {
                    const size_t tile = static_cast<size_t>(ty * tiles_x + tx);
                    tile_indices_scratch[cursor[tile]++] = static_cast<unsigned int>(i);
                }
            }
        }
        uploadStructuredBuffer(tile_index_buffer, tile_indices_scratch.data(),
                               tile_indices_scratch.size() * sizeof(unsigned int));
    }
}

void Rasterizer::GpuBackend::begin(const ShadeEnv& env, const Mat4& view, const Mat4& projection) {
    pending_lines_.clear();
    pending_line_depth_set_ = false;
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
    updateLightsAndTiles(env, view, projection);
    const int tiles_x = (width + kLightTileSize - 1) / kLightTileSize;
    const int tiles_y = (height + kLightTileSize - 1) / kLightTileSize;
    cb.tile_params[0] = static_cast<float>(tiles_x > 0 ? tiles_x : 1);
    cb.tile_params[1] = static_cast<float>(tiles_y > 0 ? tiles_y : 1);
    cb.tile_params[2] = static_cast<float>(kLightTileSize);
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
    cb.hi_color[0] = env.overlay.highlight_color.x;
    cb.hi_color[1] = env.overlay.highlight_color.y;
    cb.hi_color[2] = env.overlay.highlight_color.z;
    cb.hi_color[3] = 1.0f;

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
ID3D11Buffer* Rasterizer::GpuBackend::cachedMeshBuffer(const Mesh& mesh, UINT vertex_count) {
    CachedMeshVB& cache = static_meshes_[&mesh];
    const bool cache_hit = cache.vb && cache.revision == mesh.revision && cache.vertex_count == vertex_count;
    if (cache_hit) return cache.vb;

    std::vector<MeshVertex> verts(vertex_count);
    for (size_t i = 0; i < vertex_count; ++i) {
        const Vertex& v = mesh.vertices[mesh.indices[i]];
        MeshVertex& mv = verts[i];
        mv.pos[0] = v.position.x; mv.pos[1] = v.position.y; mv.pos[2] = v.position.z;
        mv.nrm[0] = v.normal.x; mv.nrm[1] = v.normal.y; mv.nrm[2] = v.normal.z;
        mv.col[0] = v.color.x; mv.col[1] = v.color.y; mv.col[2] = v.color.z;
    }
    if (cache.capacity < vertex_count) {
        if (cache.vb) {
            cache.vb->Release();
            cache.vb = nullptr;
        }
        D3D11_BUFFER_DESC vbd = {};
        vbd.Usage = D3D11_USAGE_DEFAULT;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.ByteWidth = sizeof(MeshVertex) * vertex_count;
        if (FAILED(device->CreateBuffer(&vbd, nullptr, &cache.vb))) return nullptr;
        cache.capacity = vertex_count;
    }
    D3D11_BOX box = {0, 0, 0, static_cast<UINT>(sizeof(MeshVertex) * vertex_count), 1, 1};
    context->UpdateSubresource(cache.vb, 0, &box, verts.data(), 0, 0);
    cache.revision = mesh.revision;
    cache.vertex_count = vertex_count;
    return cache.vb;
}

void Rasterizer::GpuBackend::drawMesh(const Mesh& mesh, const Material& material) {
    flushLines();
    const size_t tri_count = mesh.indices.size() / 3;
    if (tri_count == 0) return;
    // 顶点缓冲按需动态扩容；不能再按固定小上限直接丢弃网格，
    // 否则行政区边界合并/挖洞后边界网格略变大就会整批消失。
    const size_t vertex_count_sz = tri_count * 3;
    if (vertex_count_sz > 4000000) {
        LOG_FILE_WARN("GPU mesh too large: {} triangles", tri_count);
        return;
    }
    const UINT vertex_count = static_cast<UINT>(vertex_count_sz);

    ID3D11Buffer* bound_vb = nullptr;
    // 静态网格缓存：地形/行政区边界等「原地复用、revision 递增」的网格按 Mesh 对象地址各自缓存，
    // 修订号不变就不展开、不上传；否则每帧上传十几 MB 边界网格会严重拖慢帧率。
    // 物体等临时网格 revision 为 0，地址可能复用，不能按地址缓存，走每帧临时缓冲。
    const bool cacheable = mesh.revision > 0;
    if (cacheable) {
        bound_vb = cachedMeshBuffer(mesh, vertex_count);
        if (!bound_vb) return;
    } else {
        if (vertex_count > 400000) {
            LOG_FILE_WARN("GPU dynamic mesh too large: {} triangles", tri_count);
            return;
        }
        std::vector<MeshVertex> verts(vertex_count);
        for (size_t i = 0; i < vertex_count; ++i) {
            const Vertex& v = mesh.vertices[mesh.indices[i]];
            MeshVertex& mv = verts[i];
            mv.pos[0] = v.position.x; mv.pos[1] = v.position.y; mv.pos[2] = v.position.z;
            mv.nrm[0] = v.normal.x; mv.nrm[1] = v.normal.y; mv.nrm[2] = v.normal.z;
            mv.col[0] = v.color.x; mv.col[1] = v.color.y; mv.col[2] = v.color.z;
        }
        D3D11_BOX box = {0, 0, 0, static_cast<UINT>(sizeof(MeshVertex) * vertex_count), 1, 1};
        context->UpdateSubresource(vb_mesh, 0, &box, verts.data(), 0, 0);
        bound_vb = vb_mesh;
    }
    if (!bound_vb) return;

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
    context->IASetVertexBuffers(0, 1, &bound_vb, &stride, &offset);
    context->IASetInputLayout(mesh_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(mesh_vs, nullptr, 0);
    context->PSSetShader(mesh_ps, nullptr, 0);
    ID3D11ShaderResourceView* srvs[6] = {ov_srv, dist_srv, hi_srv, light_srv, tile_header_srv, tile_index_srv};
    context->PSSetShaderResources(0, 6, srvs);
    context->PSSetSamplers(0, 1, &samp);
    if (!material.depth_test) {
        context->OMSetDepthStencilState(dss_none, 0);
    } else {
        context->OMSetDepthStencilState(material.alpha >= 0.999f ? dss_write : dss_test, 0);
    }
    context->Draw(vertex_count, 0);
}

void Rasterizer::GpuBackend::drawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    flushLines();
    if (instances.empty()) return;
    if (!instance_layout || !mesh_inst_vs) {
        LOG_FILE_ERROR("GPU: instanced pipeline not initialized");
        return;
    }
    const size_t tri_count = base_mesh.indices.size() / 3;
    if (tri_count == 0) return;
    const size_t vertex_count_sz = tri_count * 3;
    if (vertex_count_sz > 4000000) {
        LOG_FILE_WARN("GPU instanced mesh too large: {} triangles", tri_count);
        return;
    }
    const UINT vertex_count = static_cast<UINT>(vertex_count_sz);
    ID3D11Buffer* base_vb = cachedMeshBuffer(base_mesh, vertex_count);
    if (!base_vb) return;

    const UINT instance_count = static_cast<UINT>(instances.size());
    if (instance_count > vb_instance_capacity) {
        UINT next_capacity = std::max<UINT>(64, vb_instance_capacity);
        while (next_capacity < instance_count) next_capacity *= 2;
        if (vb_instance) {
            vb_instance->Release();
            vb_instance = nullptr;
        }
        D3D11_BUFFER_DESC ibd = {};
        ibd.Usage = D3D11_USAGE_DYNAMIC;
        ibd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        ibd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ibd.ByteWidth = sizeof(InstanceVertex) * next_capacity;
        if (FAILED(device->CreateBuffer(&ibd, nullptr, &vb_instance))) {
            vb_instance_capacity = 0;
            return;
        }
        vb_instance_capacity = next_capacity;
    }

    std::vector<InstanceVertex> data(instance_count);
    for (UINT i = 0; i < instance_count; ++i) {
        const MeshInstance& inst = instances[i];
        const Mat4 rot = Mat4::rotationEuler(inst.rotation);
        const Mat4 model = Mat4::translation(inst.position) * rot * Mat4::scaling(inst.scale);
        const Vec3 inv_scale(std::fabs(inst.scale.x) > 1e-6f ? 1.0f / inst.scale.x : 1e6f,
                             std::fabs(inst.scale.y) > 1e-6f ? 1.0f / inst.scale.y : 1e6f,
                             std::fabs(inst.scale.z) > 1e-6f ? 1.0f / inst.scale.z : 1e6f);
        const Mat4 normal_mat = rot * Mat4::scaling(inv_scale);
        InstanceVertex& dst = data[i];
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) dst.model[r * 4 + c] = model.m[r][c];
        }
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) dst.normal[r * 4 + c] = normal_mat.m[r][c];
            dst.normal[r * 4 + 3] = 0.0f;
        }
        dst.color[0] = inst.albedo.x;
        dst.color[1] = inst.albedo.y;
        dst.color[2] = inst.albedo.z;
        dst.color[3] = 1.0f;
        dst.draw[0] = inst.specular;
        dst.draw[1] = inst.shininess;
        dst.draw[2] = inst.unlit ? 1.0f : 0.0f;
        dst.draw[3] = 0.0f;
    }

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(vb_instance, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, data.data(), static_cast<size_t>(instance_count) * sizeof(InstanceVertex));
    context->Unmap(vb_instance, 0);

    DrawCB cb = {};
    cb.albedo[0] = 1.0f; cb.albedo[1] = 1.0f; cb.albedo[2] = 1.0f; cb.albedo[3] = 1.0f;
    cb.flags[1] = 1.0f;  // 实例化材质从逐实例数据读取
    if (SUCCEEDED(context->Map(cb_draw, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_draw, 0);
    }

    ID3D11Buffer* buffers[2] = {base_vb, vb_instance};
    const UINT strides[2] = {sizeof(MeshVertex), sizeof(InstanceVertex)};
    const UINT offsets[2] = {0, 0};
    context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
    context->IASetInputLayout(instance_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(mesh_inst_vs, nullptr, 0);
    context->PSSetShader(mesh_ps, nullptr, 0);
    ID3D11ShaderResourceView* srvs[6] = {ov_srv, dist_srv, hi_srv, light_srv, tile_header_srv, tile_index_srv};
    context->PSSetShaderResources(0, 6, srvs);
    context->PSSetSamplers(0, 1, &samp);
    context->OMSetDepthStencilState(dss_write, 0);
    context->DrawInstanced(vertex_count, instance_count, 0, 0);
}

void Rasterizer::GpuBackend::drawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha,
                                      bool depth_test, float offset_x, float offset_y) {
    constexpr size_t kMaxLineVerts = 2 * 65536;
    if (pending_lines_.size() + 2 > kMaxLineVerts ||
        (pending_line_depth_set_ && pending_line_depth_ != depth_test)) {
        flushLines();
    }
    if (pending_lines_.empty()) {
        pending_line_depth_ = depth_test;
        pending_line_depth_set_ = true;
    }
    pending_lines_.push_back(LineVertex{a.x, a.y, a.z, color.x, color.y, color.z, alpha, offset_x, offset_y});
    pending_lines_.push_back(LineVertex{b.x, b.y, b.z, color.x, color.y, color.z, alpha, offset_x, offset_y});
}

void Rasterizer::GpuBackend::flushLines() {
    if (pending_lines_.empty()) return;
    if (!context || !vb_line) {
        pending_lines_.clear();
        pending_line_depth_set_ = false;
        return;
    }
    const UINT count = static_cast<UINT>(pending_lines_.size());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(vb_line, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        pending_lines_.clear();
        pending_line_depth_set_ = false;
        return;
    }
    std::memcpy(mapped.pData, pending_lines_.data(), pending_lines_.size() * sizeof(LineVertex));
    context->Unmap(vb_line, 0);

    const UINT stride = sizeof(LineVertex);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, &vb_line, &stride, &offset);
    context->IASetInputLayout(line_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    context->VSSetShader(line_vs, nullptr, 0);
    context->PSSetShader(line_ps, nullptr, 0);
    context->OMSetDepthStencilState(pending_line_depth_ ? dss_test : dss_none, 0);
    context->Draw(count, 0);
    pending_lines_.clear();
    pending_line_depth_set_ = false;
}

void Rasterizer::GpuBackend::end(std::vector<unsigned char>* out, int* out_w, int* out_h) {
    flushLines();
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
    release(ov_srv); release(ov_tex); release(dist_srv); release(dist_tex);
    release(hi_srv); release(hi_tex);
    release(light_srv); release(light_buffer);
    release(tile_header_srv); release(tile_header_buffer);
    release(tile_index_srv); release(tile_index_buffer);
    release(samp);
    release(bs); release(dss_write); release(dss_test); release(dss_none); release(rs);
    release(vb_mesh); release(vb_instance); release(vb_line); release(cb_frame); release(cb_draw);
    release(mesh_layout); release(instance_layout); release(line_layout);
    release(mesh_ps); release(mesh_vs); release(mesh_inst_vs); release(line_ps); release(line_vs);
    release(staging); release(resolve_target); release(depth_view); release(depth_target); release(color_view); release(color_target);
    for (auto& entry : static_meshes_) {
        if (entry.second.vb) entry.second.vb->Release();
    }
    static_meshes_.clear();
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

void Rasterizer::gpuDrawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    if (gpu_ && gpu_->ready) gpu_->drawInstancedMesh(base_mesh, instances);
}

void Rasterizer::gpuDrawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha, bool depth_test,
                             float offset_x, float offset_y) {
    if (gpu_ && gpu_->ready) gpu_->drawLine(a, b, color, alpha, depth_test, offset_x, offset_y);
}

void Rasterizer::gpuEnd() {
    if (gpu_ && gpu_->ready) gpu_->end(&gpu_canvas_, &gpu_w_, &gpu_h_);
}
}  // namespace core
}  // namespace cec
