// D3D11 光栅化后端：把三角形/线段交给显卡绘制，CPU 软光栅保留作回退。
// 仅供 Rasterizer 内部使用（见 Rasterizer.h 的前置声明）。

#include "render/Rasterizer.h"

#define NOMINMAX
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "diagnostics/Log.h"
#include "render/Material.h"
#include "render/MaterialLibrary.h"
#include "render/MaterialNodeClass.h"
#include "render/MeshTopology.h"
#include "scene/World.h"
#include "scene/TerrainMaterials.h"
#include "GpuProfiler.h"
#include "GpuOutputPass.h"
#include "ShadowManager.h"
#include "GpuMaterials.h"
#include "GpuEffects.h"

namespace cec {
namespace core {
namespace detail_rasterizergpu {

struct MeshVertex {
    float pos[3];
    float nrm[3];
    float col[3];
    Vec2 uv;
    Vec4 tangent;
    void map(const Vertex& v) {
        uv = v.uv;
        tangent = v.tangent;
        if (tangent.w != 0) return;
        const Vec3 n = v.normal, p = v.position;
        const Vec3 axis = std::fabs(n.y) > 0.75f ? Vec3(0,0,1) : Vec3(0,1,0);
        const Vec3 t = normalize(cross(axis, n));
        tangent = Vec4(t, 1);
        uv = Vec2(0.5f + dot(p,t), 0.5f + dot(p,cross(n,t)));
    }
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
    float draw[4];
    Vec4 material;
    Mat4 previous;
};
struct GpuLight {
    float pos_radius[4];
    float color_intensity[4];
    float dir_type[4];
    float params[4];
    Vec4 physical;
};
static_assert(sizeof(InstanceVertex) == 224 && sizeof(MeshVertex) == 60 && sizeof(GpuLight) == 80);
struct TileHeader {
    unsigned int offset;
    unsigned int count;
};
constexpr int kLightTileSize = 64;
constexpr int kMaxGpuLights = ShadowManager::kMaxLights;

template <typename T>
void release(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

constexpr int kShadowMapSize = 2048;  // 远景全局级联（覆盖整张地形），近景级联单独 4096
constexpr int kShadowMapFallbackSize = 1024;
constexpr int kNearShadowSize = 4096;
constexpr int kLocalShadowSize = 1024;
constexpr int kLocalFaceSize = 4096;
constexpr int kLocalShadowLayersPerSlot = ShadowManager::kLayersPerLight;
constexpr int kLocalShadowLayerCount = kLocalShadowSlots * kLocalShadowLayersPerSlot;
constexpr int kLocalFaceLayerCount = kLocalShadowSlots;

struct ShadowCB {
    float vp[16];
};

Mat4 makeD3DOrthoEx(float extent_x, float extent_y, float near_plane, float far_plane) {
    Mat4 proj;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) proj.m[r][c] = 0.0f;
    }
    proj.m[0][0] = 1.0f / extent_x;
    proj.m[1][1] = 1.0f / extent_y;
    proj.m[2][2] = -1.0f / (far_plane - near_plane);
    proj.m[2][3] = -near_plane / (far_plane - near_plane);
    proj.m[3][3] = 1.0f;
    return proj;
}

Mat4 makeD3DOrtho(float extent, float near_plane, float far_plane) {
    return makeD3DOrthoEx(extent, extent, near_plane, far_plane);
}

Mat4 makeD3DPerspective(const Vec4& params) {
    Mat4 proj;
    proj.m[0][0] = proj.m[1][1] = 1.0f / params.y;
    proj.m[2][2] = -params.z;
    proj.m[2][3] = -params.w;
    proj.m[3][2] = -1.0f;
    proj.m[3][3] = 0.0f;
    return proj;
}

void pointLightFaceBasis(int face, Vec3* out_forward, Vec3* out_up) {
    const Vec3 forwards[6] = {Vec3(1.0f, 0.0f, 0.0f),  Vec3(-1.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f),
                              Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f),  Vec3(0.0f, 0.0f, -1.0f)};
    const Vec3 ups[6] = {Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f),
                         Vec3(0.0f, 0.0f, 1.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f)};
    const int index = face < 0 || face >= 6 ? 0 : face;
    if (out_forward) *out_forward = forwards[index];
    if (out_up) *out_up = ups[index];
}

// 透视深度为 A - B / w。面边缘留出 16 纹素，覆盖最大半影核及双线性采样。
Vec4 localPerspectiveParams(const Light& light) {
    const bool point = light.type == LightType::Point;
    const float size = static_cast<float>(point ? kLocalShadowSize : kLocalFaceSize);
    const float half = point ? 45.0f : clampf(light.cone_angle, 1.0f, 89.0f);
    const float tan_half = std::tan(half * kDegToRad) / (1.0f - 32.0f / size);
    const float far_z = std::max(light.radius, 1.0f);
    const float near_z = clampf(far_z * 0.002f, 0.02f, 0.5f);
    const float a = far_z / (far_z - near_z);
    return Vec4(size, tan_half, a, a * near_z);
}

// 以太阳方向与指定中心 / 平面范围 / 沿光方向深度范围构建正交投影。
bool computeSunShadowVPEx(const DirectionalLight& sun, const Vec3& center, float extent_in, float depth_half_in,
                          Mat4* out) {
    const float dir_len = length(sun.direction);
    if (dir_len <= 1e-5f) return false;
    const Vec3 dir = sun.direction * (1.0f / dir_len);
    const float extent = extent_in > 10.0f ? extent_in : 10.0f;
    const float depth_half = depth_half_in > 10.0f ? depth_half_in : extent;
    const Vec3 eye = center - dir * (depth_half * 2.0f);
    const Mat4 view = Mat4::lookAt(eye, center, Vec3(0.0f, 1.0f, 0.0f));
    const Mat4 proj = makeD3DOrthoEx(extent, extent, depth_half, depth_half * 3.0f);
    *out = proj * view;
    return true;
}

// 稳定级联投影（UE CSM 做法）：把阴影中心在光源平面内对齐到整纹素网格，相机平移时阴影边缘不会爬行/闪烁。
bool computeSunShadowVPStable(const DirectionalLight& sun, const Vec3& center, float extent_in, float depth_half_in,
                              int map_size, Mat4* out) {
    const float dir_len = length(sun.direction);
    if (dir_len <= 1e-5f) return false;
    const Vec3 f = sun.direction * (1.0f / dir_len);
    Vec3 up(0.0f, 1.0f, 0.0f);
    const Vec3 up_n = normalize(up);
    if (std::fabs(dot(f, up_n)) > 0.9995f) {
        up = (std::fabs(f.y) > 0.9f) ? Vec3(0.0f, 0.0f, 1.0f) : Vec3(0.0f, 1.0f, 0.0f);
    }
    const Vec3 s = normalize(cross(f, up));
    const Vec3 u = cross(s, f);
    const float extent = extent_in > 10.0f ? extent_in : 10.0f;
    const float depth_half = depth_half_in > 10.0f ? depth_half_in : extent;
    const float texel = (2.0f * extent) / static_cast<float>(map_size > 0 ? map_size : 1024);
    const float cs = std::round(dot(center, s) / texel) * texel;
    const float cu = std::round(dot(center, u) / texel) * texel;
    const float cf = dot(center, f);
    const Vec3 snapped = s * cs + u * cu + f * cf;
    const Vec3 eye = snapped - f * (depth_half * 2.0f);
    const Mat4 view = Mat4::lookAt(eye, snapped, up);
    const Mat4 proj = makeD3DOrthoEx(extent, extent, depth_half, depth_half * 3.0f);
    *out = proj * view;
    return true;
}

// 近景级联沿光方向的深度范围需覆盖整张地形，避免遮挡体被近/远裁剪面裁掉形成三角形缺口；
// 深度范围放宽后按深度跨度归一化偏置，保持与定向光源一致的纹素尺度偏置。
float nearShadowDepthHalf(const ShadeEnv& env) {
    const float near_extent = env.shadow_near_extent > 10.0f ? env.shadow_near_extent : 10.0f;
    const float global_extent = env.shadow_extent > 10.0f ? env.shadow_extent : 10.0f;
    const float global_depth = global_extent * 1.25f;
    return near_extent > global_depth ? near_extent : global_depth;
}

Mat4 computeLocalShadowVP(const Light& light, int face, Vec4& params) {
    Vec3 up(0.0f, 1.0f, 0.0f);
    Vec3 dir = length(light.direction) > 1e-5f ? normalize(light.direction) : Vec3(0.0f, -1.0f, 0.0f);
    if (light.type != LightType::Directional) {
        if (light.type == LightType::Point) pointLightFaceBasis(face, &dir, &up);
        params = localPerspectiveParams(light);
        return makeD3DPerspective(params) * Mat4::lookAt(light.position, light.position + dir, up);
    }
    // 局部定向光只有一张深度图，必须覆盖整个发光胶囊，不能随相机焦点裁去其余区域。
    const float cap = directionalLightCapRadius(light.radius);
    const float half_axis = std::max(0.0f, light.radius - cap) * 0.5f;
    const Vec3 center = light.position + dir * half_axis;
    const float extent = cap * 1.05f;
    const float depth_half = half_axis + cap;
    const Mat4 view = Mat4::lookAt(center - dir * (2.0f * depth_half), center, up);
    params = Vec4(kLocalFaceSize, extent / (kLocalFaceSize * depth_half), 0.0f, 0.0f);
    return makeD3DOrtho(extent, depth_half, 3.0f * depth_half) * view;
}

InstanceVertex makeInstanceVertex(const MeshInstance& inst) {
    const Mat4 model = inst.use_model_matrix ? inst.model_matrix :
        Mat4::translation(inst.position) * Mat4::rotationEuler(inst.rotation) * Mat4::scaling(inst.scale);
    Mat4 normal_mat;
    Mesh::normalMatrix(model, normal_mat);
    InstanceVertex dst = {};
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
    const auto& surface = inst.surface;
    dst.draw[3] = surface.cutoff;
    dst.material = Vec4(surface.pbr ? surface.metallic : -1, surface.roughness, surface.occlusion, surface.emission);
    dst.previous = model;
    return dst;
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
    GpuOutputPass output_pass;
    ShadowManager shadows;
    RenderOutput output;
    bool direct = false;
    int output_width = 0, output_height = 0;
    AntiAliasing aa = AntiAliasing::Off;
    AntiAliasing requested_aa = AntiAliasing::Off;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> scene_srv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> final_target;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> final_view;
    // 每个静态网格各自的顶点缓冲缓存（地形、行政区边界等），互不覆盖
    struct CachedMeshVB {
        ID3D11Buffer* vb = nullptr;
        UINT capacity = 0;
        int revision = -1;
        UINT vertex_count = 0;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> terrain_grid;
    };
    ID3D11ShaderResourceView* terrainGrid(const Mesh& mesh, int row_size);
    std::unordered_map<const void*, CachedMeshVB> static_meshes_;
    struct IndexedMesh {
        Microsoft::WRL::ComPtr<ID3D11Buffer> vertices, indices;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> adjacency, positions;
        bool topology_checked = false;
        DXGI_FORMAT format = DXGI_FORMAT_R32_UINT;
        unsigned long long version = 0, last_frame = 0;
        size_t vertex_count = 0, index_count = 0;
        int revision = -1;
    };
    std::unordered_map<const Mesh*, IndexedMesh> indexed_meshes_;
    unsigned long long mesh_frame_ = 0;
    IndexedMesh* indexedMesh(const Mesh& mesh, const MeshInstance& item, UINT& count);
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
    ID3D11Buffer* cb_shadow = nullptr;
    ID3D11Texture2D* shadow_tex = nullptr;
    ID3D11ShaderResourceView* shadow_srv = nullptr;
    ID3D11DepthStencilView* shadow_dsv = nullptr;
    ID3D11Texture2D* near_shadow_tex = nullptr;
    ID3D11ShaderResourceView* near_shadow_srv = nullptr;
    ID3D11DepthStencilView* near_shadow_dsv = nullptr;
    ID3D11ShaderResourceView* ground_shadow_srv = nullptr;
    ID3D11DepthStencilView* ground_shadow_dsv = nullptr;
    Mat4 ground_shadow_vp_;
    bool ground_shadow_init_attempted_ = false;
    bool ground_shadow_rendered_ = false;
    ID3D11Texture2D* local_shadow_tex = nullptr;
    ID3D11ShaderResourceView* local_shadow_srv = nullptr;
    ID3D11DepthStencilView* local_shadow_dsv[kLocalShadowLayerCount] = {};
    ID3D11Texture2D* local_face_tex = nullptr;
    ID3D11ShaderResourceView* local_face_srv = nullptr;
    ID3D11DepthStencilView* local_face_dsv[kLocalFaceLayerCount] = {};
    ID3D11VertexShader* shadow_mesh_vs = nullptr;
    ID3D11VertexShader* shadow_inst_vs = nullptr;
    ID3D11InputLayout* shadow_mesh_layout = nullptr;
    ID3D11InputLayout* shadow_inst_layout = nullptr;
    Mat4 shadow_vp_;
    int shadow_map_size_ = kShadowMapFallbackSize;
    Mat4 near_shadow_vp_;
    bool shadow_rendered_ = false;
    bool near_shadow_rendered_ = false;
    bool in_shadow_pass_ = false;
    ID3D11Buffer* vb_mesh = nullptr;
    ID3D11Buffer* vb_instance = nullptr;
    UINT vb_instance_capacity = 0;
    ID3D11Buffer* vb_line = nullptr;
    ID3D11RasterizerState* rs = nullptr;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> terrain_shadow_rs, terrain_ground_rs;
    bool ground_shadow_pass_ = false;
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
    unsigned long long scene_generation = 0;
    void clearSceneCache() {
        for (auto& entry : static_meshes_) release(entry.second.vb);
        static_meshes_.clear();
        indexed_meshes_.clear();
        cached_hi_revision = -2;
        shadows.invalidate();
        effects.reset();
    }
    Mat4 last_vp;
    bool init_attempted = false;
    bool ready = false;
    bool material_preview = false;
    bool material_prefer_full = false;
    GpuProfiler profiler;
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
        float shadow_vp[16];
        float shadow_params[4];
        float local_shadow_vp[kLocalShadowSlots][16];
        Vec4 local_shadow_params[kLocalShadowSlots];
        float shadow_near_vp[16];
        float shadow_near_params[4];
        float shadow_ground_vp[16];
        float shadow_ground_params[4];
        float cam_right[4], cam_up[4], cam_fwd[4];
        float sun_disc[4], sun_halo[4], sun_visual[4], sun_rays[4];
        float cloud_color[4], cloud_shape[4];
        Mat4 previous_vp;
        Vec4 environment, probe_origin, probe_step, effects;
        // 与 Common.hlsli 的 g_splatParams / g_blendCtl 保持一致。
        float splat_params[4], blend_ctl[4];
    };
    GpuMaterials materials;
    GpuEffects effects;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> cutout;
    const MaterialLibrary* material_library = nullptr;
    struct MaterialCB {
        float params[kMaxMaterialParams][4];
    };
    // 动态地形材质多槽参数缓冲：按槽连续存放各材质参数，最多 6 个槽 × 16 个 float4。
    static constexpr int kTerrainMaterialParamSlots = 6;
    struct TerrainMaterialCB {
        float params[kTerrainMaterialParamSlots][kMaxMaterialParams][4];
    };
    struct MaterialPipeline {
        Microsoft::WRL::ComPtr<ID3D11PixelShader> ps;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> shadow_ps;
        bool cutout = false;
        bool shadow_attempted = false;
        std::string key;
        std::string base_key;
    };
    std::unordered_map<std::string, std::shared_ptr<MaterialPipeline>> material_pipelines_;
    std::unordered_set<std::string> pending_full_compile_keys_;
    // 地形混合管线异步编译期间保留最近一次成功的管线，避免同步 D3DCompile 卡顿。
    std::unordered_set<std::string> pending_terrain_compile_keys_;
    std::shared_ptr<MaterialPipeline> terrain_blend_last_;
    ID3D11Buffer* cb_material = nullptr;
    ID3D11Buffer* cb_material_multi = nullptr;
    // 地形涂抹权重纹理（单张 RGBA8，对应槽 1..4），按世界与权重哈希缓存。
    Microsoft::WRL::ComPtr<ID3D11Texture2D> splat_texture_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> splat_srv_;
    const void* splat_world_ = nullptr;
    unsigned long long splat_key_ = 0;
    int splat_texture_layers_ = 0;
    MaterialPipeline* resolveTerrainPipeline(const World& world, const MaterialAsset*& out_base);
    void bindTerrainMaterials(const World& world, const MaterialAsset& base);
    ID3D11ShaderResourceView* ensureSplatTexture(const World& world);
    // 当前帧的动态地形材质绘制是否可用（由 SceneRenderer 通过 ShadeEnv::terrain_world 控制），以及静态绘制时传入的世界指针。
    const World* terrain_blend_world_ = nullptr;
    bool terrain_blend_enabled_ = false;
    const MaterialAsset* resolveMaterialAsset(const MaterialSlot& slot) const;
    MaterialPipeline* resolveMaterialPipeline(const MaterialAsset& material);
    void ensureShadowPipeline(MaterialPipeline* pipeline, const MaterialAsset& material);
    void bindShadowMaterial(const MaterialSlot& slot, const Surface* fallback = nullptr, const MeshAsset* mesh = nullptr);
    void bindMaterial(const MaterialAsset& material, const MaterialSlot& slot, const MeshAsset* mesh = nullptr);
    struct DrawCB {
        float albedo[4], draw[4], flags[4];
    };
    // Common.hlsli 的 float4 寄存器布局，修改任一侧时必须同步更新。
    static_assert(sizeof(FrameCB) == 73 * 16 && sizeof(DrawCB) == 3 * 16 && sizeof(ShadowCB) == 4 * 16 &&
                  sizeof(MaterialCB) == 16 * 16);
    static_assert(offsetof(FrameCB, shadow_vp) == 19 * 16 && offsetof(FrameCB, local_shadow_vp) == 24 * 16);
    static_assert(offsetof(FrameCB, shadow_near_vp) == 44 * 16 && offsetof(FrameCB, shadow_ground_vp) == 49 * 16);
    static_assert(offsetof(FrameCB, cam_right) == 54 * 16 && offsetof(FrameCB, cloud_shape) == 62 * 16);
    static_assert(offsetof(FrameCB, splat_params) == 71 * 16 && offsetof(FrameCB, blend_ctl) == 72 * 16);
    Mat4 local_vp_[kLocalShadowSlots];
    Vec4 local_params_[kLocalShadowSlots];

    bool init();
    bool createShaders(const ShaderManager& shaders);
    bool createResources(D3D_FEATURE_LEVEL level);
    bool ensureSize(int output_w, int output_h, const GraphicsSettings& graphics);
    void uploadOverlay(const ShadeEnv& env);
    bool ensureStructuredBuffer(ID3D11Buffer** buffer, ID3D11ShaderResourceView** srv, UINT* capacity, UINT stride,
                                UINT required);
    void uploadStructuredBuffer(ID3D11Buffer* buffer, const void* data, size_t bytes);
    void updateLightsAndTiles(const ShadeEnv& env, const Mat4& view, const Mat4& projection);
    void begin(const ShadeEnv& env, const Mat4& view, const Mat4& projection);
    bool shadowBegin(const ShadeEnv& env);
    bool beginShadowTarget(const ShadeEnv& env, const Mat4& vp, ID3D11DepthStencilView* dsv, int map_size, int unbind_slot,
                           int local_layer = -1);
    bool nearShadowBegin(const ShadeEnv& env);
    bool groundShadowBegin(const ShadeEnv& env, const Vec3& center, float extent);
    bool localShadowBegin(const ShadeEnv& env, int light_index, int shadow_slot, int face);
    void shadowDrawMesh(const Mesh& mesh, const MaterialSlot& slot = {});
    void shadowDrawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances);
    void shadowEnd();
    bool ensureInstanceBuffer(UINT instance_count);
    ID3D11Buffer* cachedMeshBuffer(const Mesh& mesh, UINT vertex_count);
    void drawMesh(const Mesh& mesh, const Material& material);
    void drawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances);
    void drawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha, bool depth_test, float offset_x,
                  float offset_y);
    void end(std::vector<unsigned char>* out, int* out_w, int* out_h);
    void shutdown();
};

bool Rasterizer::GpuBackend::init() {
    const auto t_init = std::chrono::steady_clock::now();
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (!device && FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
                                           &device, &level, &context))) {
        LOG_FILE_INFO("GPU: device creation failed, using CPU rasterizer");
        return false;
    }
    level = device->GetFeatureLevel();
    auto t_stage = std::chrono::steady_clock::now();
    if (!createShaders(ShaderManager{})) return false;
    LOG_FILE_INFO("GPU init timing: shaders {} ms",
                  static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(
                      std::chrono::steady_clock::now() - t_stage).count()) / 1000.0);
    t_stage = std::chrono::steady_clock::now();
    if (!createResources(level)) return false;
    LOG_FILE_INFO("GPU init timing: resources {} ms",
                  static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(
                      std::chrono::steady_clock::now() - t_stage).count()) / 1000.0);
    LOG_FILE_INFO("GPU init timing: total {} ms",
                  static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(
                      std::chrono::steady_clock::now() - t_init).count()) / 1000.0);
    return true;
}

bool Rasterizer::GpuBackend::createShaders(const ShaderManager& shaders) {
    if (!output_pass.init(device, shaders)) return false;
    auto compile = [&](const char* entry, const char* target, ID3DBlob** blob) {
        return shaders.load(entry, target, blob);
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
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 44, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"SURFACE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 144, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"PREV", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 160, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"PREV", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 176, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"PREV", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 192, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"PREV", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 208, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if (FAILED(device->CreateInputLayout(inst_desc, ARRAYSIZE(inst_desc), vs->GetBufferPointer(), vs->GetBufferSize(), &instance_layout))) {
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

    if (!compile("VS_Shadow", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &shadow_mesh_vs);
    const D3D11_INPUT_ELEMENT_DESC shadow_mesh_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(device->CreateInputLayout(shadow_mesh_desc, ARRAYSIZE(shadow_mesh_desc), vs->GetBufferPointer(), vs->GetBufferSize(),
                                         &shadow_mesh_layout))) {
        LOG_FILE_ERROR("GPU: shadow mesh input layout creation failed");
        vs->Release();
        return false;
    }
    vs->Release();

    if (!compile("VS_ShadowInstanced", "vs_5_0", &vs)) return false;
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &shadow_inst_vs);
    const D3D11_INPUT_ELEMENT_DESC shadow_inst_desc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"INST_COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 112, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROW", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"INST_DRAW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 128, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if (FAILED(device->CreateInputLayout(shadow_inst_desc, ARRAYSIZE(shadow_inst_desc), vs->GetBufferPointer(), vs->GetBufferSize(),
                                        &shadow_inst_layout))) {
        LOG_FILE_ERROR("GPU: shadow instanced input layout creation failed");
        vs->Release();
        return false;
    }
    vs->Release();
    if (!compile("PS_Cutout", "ps_5_0", &ps)) return false;
    const HRESULT mask = device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &cutout);
    ps->Release();
    if (FAILED(mask) || !effects.init(device, shaders)) return false;
    return mesh_vs && mesh_inst_vs && mesh_ps && line_vs && line_ps && sky_vs && sky_ps &&
           shadow_mesh_vs && shadow_inst_vs && mesh_layout && line_layout;
}

bool Rasterizer::GpuBackend::createResources(D3D_FEATURE_LEVEL level) {
    D3D11_TEXTURE2D_DESC std = {};
    std.Width = static_cast<UINT>(kShadowMapSize);
    std.Height = static_cast<UINT>(kShadowMapSize);
    std.MipLevels = 1;
    std.ArraySize = 1;
    std.Format = DXGI_FORMAT_R32_TYPELESS;
    std.SampleDesc.Count = 1;
    std.Usage = D3D11_USAGE_DEFAULT;
    std.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    shadow_map_size_ = kShadowMapSize;
    if (FAILED(device->CreateTexture2D(&std, nullptr, &shadow_tex))) {
        std.Width = static_cast<UINT>(kShadowMapFallbackSize);
        std.Height = static_cast<UINT>(kShadowMapFallbackSize);
        shadow_map_size_ = kShadowMapFallbackSize;
        if (FAILED(device->CreateTexture2D(&std, nullptr, &shadow_tex))) return false;
    }
    D3D11_DEPTH_STENCIL_VIEW_DESC sdsv = {};
    sdsv.Format = DXGI_FORMAT_D32_FLOAT;
    sdsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    if (FAILED(device->CreateDepthStencilView(shadow_tex, &sdsv, &shadow_dsv))) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC ssrv = {};
    ssrv.Format = DXGI_FORMAT_R32_FLOAT;
    ssrv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    ssrv.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateShaderResourceView(shadow_tex, &ssrv, &shadow_srv))) return false;

    D3D11_TEXTURE2D_DESC nstd = std;
    nstd.Width = static_cast<UINT>(kNearShadowSize);
    nstd.Height = static_cast<UINT>(kNearShadowSize);
    if (FAILED(device->CreateTexture2D(&nstd, nullptr, &near_shadow_tex))) return false;
    D3D11_DEPTH_STENCIL_VIEW_DESC nsdsv = sdsv;
    if (FAILED(device->CreateDepthStencilView(near_shadow_tex, &nsdsv, &near_shadow_dsv))) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC nssrv = ssrv;
    if (FAILED(device->CreateShaderResourceView(near_shadow_tex, &nssrv, &near_shadow_srv))) return false;

    D3D11_TEXTURE2D_DESC lstd = {};
    lstd.Width = static_cast<UINT>(kLocalShadowSize);
    lstd.Height = static_cast<UINT>(kLocalShadowSize);
    lstd.MipLevels = 1;
    lstd.ArraySize = static_cast<UINT>(kLocalShadowLayerCount);
    lstd.Format = DXGI_FORMAT_R32_TYPELESS;
    lstd.SampleDesc.Count = 1;
    lstd.Usage = D3D11_USAGE_DEFAULT;
    lstd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&lstd, nullptr, &local_shadow_tex))) return false;
    for (int layer = 0; layer < kLocalShadowLayerCount; ++layer) {
        D3D11_DEPTH_STENCIL_VIEW_DESC ldsv = {};
        ldsv.Format = DXGI_FORMAT_D32_FLOAT;
        ldsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
        ldsv.Texture2DArray.MipSlice = 0;
        ldsv.Texture2DArray.FirstArraySlice = static_cast<UINT>(layer);
        ldsv.Texture2DArray.ArraySize = 1;
        if (FAILED(device->CreateDepthStencilView(local_shadow_tex, &ldsv, &local_shadow_dsv[layer]))) return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC lsrv = {};
    lsrv.Format = DXGI_FORMAT_R32_FLOAT;
    lsrv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    lsrv.Texture2DArray.MostDetailedMip = 0;
    lsrv.Texture2DArray.MipLevels = 1;
    lsrv.Texture2DArray.FirstArraySlice = 0;
    lsrv.Texture2DArray.ArraySize = static_cast<UINT>(kLocalShadowLayerCount);
    if (FAILED(device->CreateShaderResourceView(local_shadow_tex, &lsrv, &local_shadow_srv))) return false;

    D3D11_TEXTURE2D_DESC fstd = {};
    fstd.Width = static_cast<UINT>(kLocalFaceSize);
    fstd.Height = static_cast<UINT>(kLocalFaceSize);
    fstd.MipLevels = 1;
    fstd.ArraySize = static_cast<UINT>(kLocalFaceLayerCount);
    fstd.Format = DXGI_FORMAT_R32_TYPELESS;
    fstd.SampleDesc.Count = 1;
    fstd.Usage = D3D11_USAGE_DEFAULT;
    fstd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&fstd, nullptr, &local_face_tex))) return false;
    for (int layer = 0; layer < kLocalFaceLayerCount; ++layer) {
        D3D11_DEPTH_STENCIL_VIEW_DESC fdsv = {};
        fdsv.Format = DXGI_FORMAT_D32_FLOAT;
        fdsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
        fdsv.Texture2DArray.MipSlice = 0;
        fdsv.Texture2DArray.FirstArraySlice = static_cast<UINT>(layer);
        fdsv.Texture2DArray.ArraySize = 1;
        if (FAILED(device->CreateDepthStencilView(local_face_tex, &fdsv, &local_face_dsv[layer]))) return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC fsrv = {};
    fsrv.Format = DXGI_FORMAT_R32_FLOAT;
    fsrv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    fsrv.Texture2DArray.MostDetailedMip = 0;
    fsrv.Texture2DArray.MipLevels = 1;
    fsrv.Texture2DArray.FirstArraySlice = 0;
    fsrv.Texture2DArray.ArraySize = static_cast<UINT>(kLocalFaceLayerCount);
    if (FAILED(device->CreateShaderResourceView(local_face_tex, &fsrv, &local_face_srv))) return false;

    D3D11_BUFFER_DESC bd = {};
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.ByteWidth = sizeof(FrameCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_frame))) return false;
    bd.ByteWidth = sizeof(DrawCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_draw))) return false;
    bd.ByteWidth = sizeof(ShadowCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_shadow))) return false;
    bd.ByteWidth = sizeof(MaterialCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_material))) return false;
    bd.ByteWidth = sizeof(TerrainMaterialCB);
    if (FAILED(device->CreateBuffer(&bd, nullptr, &cb_material_multi))) return false;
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

    // 高度场只记录光线穿出山体的背光面。地面斜投影直接使用 X/Z，绕序与观察矩阵相反。
    rd.CullMode = D3D11_CULL_FRONT;
    rd.FrontCounterClockwise = TRUE;
    if (FAILED(device->CreateRasterizerState(&rd, &terrain_shadow_rs))) return false;
    rd.FrontCounterClockwise = FALSE;
    if (FAILED(device->CreateRasterizerState(&rd, &terrain_ground_rs))) return false;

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
    for (auto& target : bld.RenderTarget) target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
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

bool Rasterizer::GpuBackend::ensureSize(int output_w, int output_h, const GraphicsSettings& graphics) {
    if (output_w <= 0 || output_h <= 0) return false;
    const int w = std::max(1, (output_w * graphics.scale_percent + 50) / 100);
    const int h = std::max(1, (output_h * graphics.scale_percent + 50) / 100);
    const bool readback = !output.d3d11_rtv;
    const auto format = GpuEffects::format(graphics);
    if (width == w && height == h && output_width == output_w && output_height == output_h &&
        requested_aa == graphics.aa && readback == (staging != nullptr) && effects.matches(graphics)) return true;
    context->OMSetRenderTargets(0, nullptr, nullptr);
    scene_srv.Reset();
    final_view.Reset();
    final_target.Reset();
    release(color_view);
    release(color_target);
    release(depth_view);
    release(depth_target);
    release(staging);
    release(resolve_target);
    width = height = 0;
    auto supports = [&](UINT samples) {
        UINT levels = 0;
        for (auto fmt : {format, DXGI_FORMAT_D32_FLOAT}) {
            if (FAILED(device->CheckMultisampleQualityLevels(fmt, samples, &levels)) || !levels) return false;
        }
        return true;
    };
    requested_aa = graphics.aa;
    aa = GraphicsSettings::supportedAA(requested_aa, supports(2), supports(4));
    sample_count = aa == AntiAliasing::Msaa4 ? 4 : aa == AntiAliasing::Msaa2 ? 2 : 1;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = td.ArraySize = 1;
    td.Format = format;
    td.SampleDesc.Count = sample_count;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (sample_count == 1) td.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &color_target))) return false;
    if (FAILED(device->CreateRenderTargetView(color_target, nullptr, &color_view))) return false;
    D3D11_TEXTURE2D_DESC depth = td;
    depth.Format = DXGI_FORMAT_D32_FLOAT;
    depth.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(device->CreateTexture2D(&depth, nullptr, &depth_target))) return false;
    if (FAILED(device->CreateDepthStencilView(depth_target, nullptr, &depth_view))) return false;

    if (!effects.resize(device, td, graphics)) return false;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (sample_count > 1 && FAILED(device->CreateTexture2D(&td, nullptr, &resolve_target))) return false;
    auto* source = resolve_target ? resolve_target : color_target;
    if (FAILED(device->CreateShaderResourceView(source, nullptr, &scene_srv))) return false;
    if (readback) {
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.Width = output_w;
        td.Height = output_h;
        if (effects.linear() || w != output_w || h != output_h || aa == AntiAliasing::Fxaa) {
            td.BindFlags = D3D11_BIND_RENDER_TARGET;
            if (FAILED(device->CreateTexture2D(&td, nullptr, &final_target)) ||
                FAILED(device->CreateRenderTargetView(final_target.Get(), nullptr, &final_view))) return false;
        }
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(device->CreateTexture2D(&td, nullptr, &staging))) return false;
    }
    width = w;
    height = h;
    output_width = output_w;
    output_height = output_h;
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
    int light_count = static_cast<int>(env.lights.size());
    if (light_count > kMaxGpuLights) {
        light_count = kMaxGpuLights;
        if (!light_overflow_warned) {
            light_overflow_warned = true;
            LOG_FILE_WARN("GPU: light count {} exceeds limit {}, extra lights ignored",
                          env.lights.size(), kMaxGpuLights);
        }
    }
    if (!ensureStructuredBuffer(&light_buffer, &light_srv, &light_capacity, sizeof(GpuLight),
                                static_cast<UINT>(light_count))) {
        return;
    }
    gpu_lights_scratch.resize(static_cast<size_t>(light_count));
    for (int i = 0; i < light_count; ++i) {
        const Light& light = env.lights[static_cast<size_t>(i)];
        GpuLight& dst = gpu_lights_scratch[static_cast<size_t>(i)];
        dst.pos_radius[0] = light.position.x;
        dst.pos_radius[1] = light.position.y;
        dst.pos_radius[2] = light.position.z;
        dst.pos_radius[3] = light.radius;
        dst.color_intensity[0] = light.color.x;
        dst.color_intensity[1] = light.color.y;
        dst.color_intensity[2] = light.color.z;
        dst.color_intensity[3] = light.intensity;
        const float dir_len = length(light.direction);
        const Vec3 dir = dir_len > 1e-5f ? light.direction * (1.0f / dir_len) : Vec3(0.0f, -1.0f, 0.0f);
        dst.dir_type[0] = dir.x;
        dst.dir_type[1] = dir.y;
        dst.dir_type[2] = dir.z;
        dst.dir_type[3] = static_cast<float>(static_cast<int>(light.type));
        dst.params[0] = clampf(light.cone_angle, 1.0f, 89.0f) * kDegToRad;
        dst.params[1] = light.attenuation;
        dst.params[2] = directionalLightCapRadius(light.radius);
        dst.params[3] = static_cast<float>(env.shadowSlot(i) + 1);
        dst.physical = Vec4(light.physical ? 1.0f : 0.0f, light.source_radius, light.inner_cone * kDegToRad,
                            env.graphics.soft_shadows ? std::max(0.0f, light.source_radius) : 0.0f);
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
        const Light& light = env.lights[static_cast<size_t>(i)];
        TileRange range;
        const Vec4 clip = vp * Vec4(light.position, 1.0f);
        if (clip.w <= 0.01f) {
            if (clip.w > -light.radius) {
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
            const float radius_px = light.radius * focal / clip.w * 1.1f + 2.0f;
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
    material_library = env.material_library;
    pending_lines_.clear();
    pending_line_depth_set_ = false;
    uploadOverlay(env);

    // 每帧开始时由 ShadeEnv 决定是否启用动态地形材质，并记录本帧世界（仅当启用了地形混合）。
    terrain_blend_enabled_ = env.terrain_world != nullptr;
    terrain_blend_world_ = env.terrain_world;
    FrameCB cb = {};
    materials.environment(device,context,env,cb);
    const Mat4 vp = effects.begin(context,env,view,projection,cb);
    last_vp = vp;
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
    cb.fog_params[1] = static_cast<float>(env.mode);
    const int debug_slot = env.shadowSlot(env.debug_light);
    cb.screen[2] = env.mode == RenderMode::Lit ? std::exp2(env.graphics.exposure_quarters * 0.25f) : 1.0f;
    cb.fog_params[2] = static_cast<float>(debug_slot);
    cb.fog_params[3] = debug_slot >= 0 && env.lights[env.debug_light].type == LightType::Point ? 1.0f : 0.0f;
    updateLightsAndTiles(env, view, projection);
    const int tiles_x = (width + kLightTileSize - 1) / kLightTileSize;
    const int tiles_y = (height + kLightTileSize - 1) / kLightTileSize;
    cb.tile_params[0] = static_cast<float>(tiles_x > 0 ? tiles_x : 1);
    cb.tile_params[1] = static_cast<float>(tiles_y > 0 ? tiles_y : 1);
    cb.tile_params[2] = static_cast<float>(kLightTileSize);
    // 斜投影沿地面 X 轴换算纹素宽度，不能把高度引起的切变计入地表尺寸。
    auto setSunCascade = [](const Mat4& matrix, int size, float* out_vp, float* params, bool ground = false) {
        std::memcpy(out_vp, matrix.m, sizeof(matrix.m));
        const float* x = matrix.m[0];
        const float* z = matrix.m[2];
        const float xy_scale = ground ? x[0] : length(Vec3(x[0], x[1], x[2]));
        const float depth_scale = length(Vec3(z[0], z[1], z[2]));
        params[0] = 1.0f / static_cast<float>(size);
        params[1] = 2.0f * params[0] * depth_scale / xy_scale;
        params[2] = static_cast<float>(size);
        params[3] = 1.0f;
    };
    if (shadow_rendered_ && env.sun.intensity > 1e-4f) {
        setSunCascade(shadow_vp_, shadow_map_size_, cb.shadow_vp, cb.shadow_params);
    }
    if (near_shadow_rendered_ && env.sun.intensity > 1e-4f) {
        setSunCascade(near_shadow_vp_, kNearShadowSize, cb.shadow_near_vp, cb.shadow_near_params);
    }
    if (ground_shadow_rendered_ && env.sun.intensity > 1e-4f) {
        setSunCascade(ground_shadow_vp_, shadow_map_size_, cb.shadow_ground_vp, cb.shadow_ground_params, true);
    }
    shadow_rendered_ = false;
    near_shadow_rendered_ = false;
    ground_shadow_rendered_ = false;
    for (int slot = 0; slot < kLocalShadowSlots; ++slot) {
        if (env.shadow_lights[slot] < 0) continue;
        std::memcpy(cb.local_shadow_vp[slot], local_vp_[slot].m, sizeof(local_vp_[slot].m));
        cb.local_shadow_params[slot] = local_params_[slot];
    }
    cb.ov_origin[0] = env.overlay.world_origin.x; cb.ov_origin[1] = env.overlay.world_origin.z;
    cb.ov_origin[2] = env.overlay.world_size.x; cb.ov_origin[3] = env.overlay.world_size.z;
    cb.ov_dim[0] = static_cast<float>(env.overlay.width);
    cb.ov_dim[1] = static_cast<float>(env.overlay.height);
    cb.ov_dim[2] = env.overlay.band_width;
    cb.ov_dim[3] = env.overlay.strength;
    cb.sky_zenith[0] = env.sky_zenith.x; cb.sky_zenith[1] = env.sky_zenith.y; cb.sky_zenith[2] = env.sky_zenith.z;
    cb.sky_zenith[3] = env.sky_night;
    cb.sky_horizon[0] = env.fog_color.x; cb.sky_horizon[1] = env.fog_color.y; cb.sky_horizon[2] = env.fog_color.z;
    cb.sky_ground[0] = env.sky_ground.x; cb.sky_ground[1] = env.sky_ground.y; cb.sky_ground[2] = env.sky_ground.z;
    cb.screen[0] = static_cast<float>(height);
    cb.screen[1] = static_cast<float>(width);
    cb.hi_color[0] = env.overlay.highlight_color.x;
    cb.hi_color[1] = env.overlay.highlight_color.y;
    cb.hi_color[2] = env.overlay.highlight_color.z;
    cb.hi_color[3] = 1.0f;

    // 相机世界空间基向量（由视图矩阵前三行提取：right / up / -forward）。
    const Vec3 cam_right(view.m[0][0], view.m[0][1], view.m[0][2]);
    const Vec3 cam_up(view.m[1][0], view.m[1][1], view.m[1][2]);
    const Vec3 cam_fwd(-view.m[2][0], -view.m[2][1], -view.m[2][2]);
    const float tan_half = (projection.m[1][1] != 0.0f) ? 1.0f / projection.m[1][1] : 1.0f;
    const float aspect = (projection.m[0][0] != 0.0f) ? projection.m[1][1] / projection.m[0][0]
                                                       : (height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1.0f);
    cb.cam_right[0] = cam_right.x; cb.cam_right[1] = cam_right.y; cb.cam_right[2] = cam_right.z;
    cb.cam_right[3] = tan_half;
    cb.cam_up[0] = cam_up.x; cb.cam_up[1] = cam_up.y; cb.cam_up[2] = cam_up.z; cb.cam_up[3] = aspect;
    cb.cam_fwd[0] = cam_fwd.x; cb.cam_fwd[1] = cam_fwd.y; cb.cam_fwd[2] = cam_fwd.z; cb.cam_fwd[3] = 0.0f;
    cb.sun_disc[0] = env.sun_disc_color.x; cb.sun_disc[1] = env.sun_disc_color.y;
    cb.sun_disc[2] = env.sun_disc_color.z; cb.sun_disc[3] = env.sun_brightness;
    cb.sun_halo[0] = env.sun_halo_color.x; cb.sun_halo[1] = env.sun_halo_color.y;
    cb.sun_halo[2] = env.sun_halo_color.z; cb.sun_halo[3] = env.sun_halo_alpha;
    cb.sun_visual[0] = env.sun_disc_scale; cb.sun_visual[1] = env.sun_halo_scale;
    cb.sun_visual[2] = env.sun_rays; cb.sun_visual[3] = 0.0f;
    cb.sun_rays[0] = env.sun_ray_length; cb.sun_rays[1] = env.sun_ray_density;
    cb.sun_rays[2] = 0.0f; cb.sun_rays[3] = 0.0f;
    cb.cloud_color[0] = env.cloud_color.x; cb.cloud_color[1] = env.cloud_color.y;
    cb.cloud_color[2] = env.cloud_color.z; cb.cloud_color[3] = env.cloud_light;
    cb.cloud_shape[0] = env.cloud_size; cb.cloud_shape[1] = env.cloud_density;
    cb.cloud_shape[2] = env.cloud_thickness; cb.cloud_shape[3] = env.cloud_clarity;
    // 动态地形材质全局参数：涂抹权重纹理宽高（为地形格的 kTerrainSplatUpsample 倍）；未启用时 x=0。
    cb.splat_params[0] = env.terrain_world ? 1.0f : 0.0f;
    if (env.terrain_world) {
        const TerrainMaterialSet& set = env.terrain_world->terrainMaterials();
        cb.splat_params[1] = static_cast<float>(std::max(1, set.cellsX()) * kTerrainSplatUpsample);
        cb.splat_params[2] = static_cast<float>(std::max(1, set.cellsZ()) * kTerrainSplatUpsample);
        // g_blendCtl 的 4 个分量分别是地形材质槽 0..3 的纹理打乱强度（0 = 关闭）。
        for (int i = 0; i < kMaxTerrainMaterialSlots; ++i) cb.blend_ctl[i] = set.slotUvJitter(i);
    } else {
        cb.blend_ctl[0] = cb.blend_ctl[1] = cb.blend_ctl[2] = cb.blend_ctl[3] = 0.0f;
    }

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(cb_frame, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_frame, 0);
    }

    const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    context->ClearRenderTargetView(color_view, clear);
    effects.bind(context, color_view, depth_view);
    context->ClearDepthStencilView(depth_view, D3D11_CLEAR_DEPTH, 1.0f, 0);
    D3D11_VIEWPORT vprt = {0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
    context->RSSetViewports(1, &vprt);
    context->RSSetState(rs);
    context->OMSetBlendState(bs, nullptr, 0xFFFFFFFF);
    context->VSSetConstantBuffers(0, 1, &cb_frame);
    context->PSSetConstantBuffers(0, 1, &cb_frame);
    context->PSSetConstantBuffers(1, 1, &cb_draw);

    if (env.mode >= RenderMode::GlobalMap) {
        ID3D11ShaderResourceView* maps[] = {shadow_srv, local_shadow_srv, near_shadow_srv, ground_shadow_srv};
        context->PSSetShaderResources(6, 4, maps);
        context->PSSetShaderResources(15, 1, &local_face_srv);
    }
    // 天空和深度图诊断共用全屏三角形。
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(sky_vs, nullptr, 0);
    context->PSSetShader(sky_ps, nullptr, 0);
    context->OMSetDepthStencilState(dss_test, 0);
    context->Draw(3, 0);
    profiler.draw(3);
}

Rasterizer::GpuBackend::IndexedMesh* Rasterizer::GpuBackend::indexedMesh(const Mesh& mesh,
                                                                      const MeshInstance& item, UINT& count) {
    if (mesh.vertices.empty() || mesh.vertices.size() > 4000000 || mesh.indices.empty() || mesh.indices.size() > 12000000)
        return nullptr;
    count = item.index_count ? item.index_count : static_cast<UINT>(mesh.indices.size());
    if (item.first_index % 3 || count % 3 || item.first_index > mesh.indices.size() ||
        count > mesh.indices.size() - item.first_index) return nullptr;
    auto& cache = indexed_meshes_[&mesh];
    if (!cache.vertices || cache.version != item.mesh_version || cache.revision != mesh.revision ||
        cache.vertex_count != mesh.vertices.size() || cache.index_count != mesh.indices.size()) {
        const unsigned max_index = *std::max_element(mesh.indices.begin(), mesh.indices.end());
        if (max_index >= mesh.vertices.size()) return nullptr;
        IndexedMesh next;
        next.vertex_count = mesh.vertices.size();
        next.index_count = mesh.indices.size();
        next.revision = mesh.revision;
        next.version = item.mesh_version;
        std::vector<MeshVertex> vertices(mesh.vertices.size());
        for (size_t i = 0; i < vertices.size(); ++i) {
            const Vertex& v = mesh.vertices[i];
            MeshVertex& dst = vertices[i];
            std::memcpy(dst.pos, &v.position, sizeof(dst.pos));
            std::memcpy(dst.nrm, &v.normal, sizeof(dst.nrm));
            std::memcpy(dst.col, &v.color, sizeof(dst.col));
            dst.map(v);
        }
        auto upload = [&](const void* data, size_t bytes, UINT flags, ID3D11Buffer** out) {
            D3D11_BUFFER_DESC desc = {};
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = flags;
            desc.ByteWidth = static_cast<UINT>(bytes);
            D3D11_SUBRESOURCE_DATA init = {data, 0, 0};
            if (FAILED(device->CreateBuffer(&desc, &init, out))) return false;
            profiler.meshUpload(bytes);
            return true;
        };
        if (!upload(vertices.data(), vertices.size() * sizeof(MeshVertex), D3D11_BIND_VERTEX_BUFFER,
                    next.vertices.GetAddressOf())) return nullptr;
        if (max_index <= 65535) {
            next.format = DXGI_FORMAT_R16_UINT;
            std::vector<unsigned short> indices(mesh.indices.begin(), mesh.indices.end());
            if (!upload(indices.data(), indices.size() * sizeof(unsigned short), D3D11_BIND_INDEX_BUFFER,
                        next.indices.GetAddressOf())) return nullptr;
        } else if (!upload(mesh.indices.data(), mesh.indices.size() * sizeof(unsigned), D3D11_BIND_INDEX_BUFFER,
                           next.indices.GetAddressOf())) return nullptr;
        cache = std::move(next);
    }
    if (item.shadow_mode == MeshShadowMode::Adjacent && item.topology && !cache.topology_checked &&
        item.topology->patches.size() == mesh.indices.size() / 3) {
        cache.topology_checked = true;
        static_assert(sizeof(ShadowPatch) == 36 && sizeof(Vec3) == 12);
        const auto& faces = item.topology->patches;
        const bool useful = std::any_of(faces.begin(), faces.end(), [](const ShadowPatch& face) {
            return face.fold_masks != 0;
        });
        if (useful) {
            std::vector<Vec3> positions;
            positions.reserve(mesh.vertices.size());
            for (const auto& v : mesh.vertices) positions.push_back(v.position);
            auto structured = [&](const void* src, UINT stride, size_t n, ID3D11ShaderResourceView** view) {
                D3D11_BUFFER_DESC desc = {};
                desc.ByteWidth = static_cast<UINT>(stride * n);
                desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                desc.Usage = D3D11_USAGE_IMMUTABLE;
                desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
                desc.StructureByteStride = stride;
                D3D11_SUBRESOURCE_DATA data = {src, 0, 0};
                Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
                if (FAILED(device->CreateBuffer(&desc, &data, &buffer))) return false;
                profiler.meshUpload(desc.ByteWidth);
                return SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), nullptr, view));
            };
            if (!structured(faces.data(), sizeof(ShadowPatch), faces.size(), cache.adjacency.GetAddressOf()) ||
                !structured(positions.data(), sizeof(Vec3), positions.size(), cache.positions.GetAddressOf())) {
                cache.adjacency.Reset();
                LOG_FILE_WARN("Mesh adjacency upload failed, falling back to plane comparison");
            }
        }
    }
    cache.last_frame = mesh_frame_;
    context->IASetIndexBuffer(cache.indices.Get(), cache.format, 0);
    return &cache;
}

ID3D11Buffer* Rasterizer::GpuBackend::cachedMeshBuffer(const Mesh& mesh, UINT vertex_count) {
    CachedMeshVB& cache = static_meshes_[&mesh];
    const bool cache_hit = cache.vb && cache.revision == mesh.revision && cache.vertex_count == vertex_count;
    if (cache_hit) return cache.vb;

    std::vector<MeshVertex> verts(vertex_count);
    for (size_t i = 0; i < vertex_count; ++i) {
        const Vertex& v = mesh.vertices[mesh.indices[i]];
        MeshVertex& mv = verts[i];
        mv.map(v);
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
    cache.terrain_grid.Reset();
    return cache.vb;
}

ID3D11ShaderResourceView* Rasterizer::GpuBackend::terrainGrid(const Mesh& mesh, int row_size) {
    if (row_size < 2 || mesh.vertices.size() % row_size != 0 || mesh.vertices.size() / row_size < 2) return nullptr;
    auto& grid = static_meshes_.at(&mesh).terrain_grid;
    if (grid) return grid.Get();

    const size_t count = mesh.vertices.size();
    std::vector<Vec4> pixels(count * 2);
    for (size_t i = 0; i < count; ++i) {
        const Vertex& v = mesh.vertices[i];
        pixels[i] = Vec4(v.normal, v.position.y);
        pixels[count + i] = Vec4(v.color, 1.0f);
    }
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = static_cast<UINT>(row_size);
    desc.Height = static_cast<UINT>(count / row_size);
    desc.MipLevels = 1;
    desc.ArraySize = 2;
    desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const UINT pitch = desc.Width * sizeof(Vec4);
    const D3D11_SUBRESOURCE_DATA data[] = {{pixels.data(), pitch, 0}, {pixels.data() + count, pitch, 0}};
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device->CreateTexture2D(&desc, data, &texture)) ||
        FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &grid))) {
        LOG_FILE_WARN("GPU: terrain grid unavailable, using triangle interpolation");
        return nullptr;
    }
    return grid.Get();
}

bool Rasterizer::GpuBackend::ensureInstanceBuffer(UINT instance_count) {
    if (instance_count <= vb_instance_capacity) return true;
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
        return false;
    }
    vb_instance_capacity = next_capacity;
    return true;
}

namespace detail_shadercache {

#include "MaterialPreludeKey.inc"

unsigned long long fnv1a64(const std::string& text) {
    unsigned long long hash = 1469598103934665603ull;
    for (unsigned char c : text) {
        hash ^= c;
        hash *= 1099511628211ull;
    }
    return hash;
}

std::filesystem::path executableDirectory() {
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return {};
    return std::filesystem::path(buffer).parent_path();
}

bool ensureWritableCacheDir(const std::filesystem::path& dir) {
    if (dir.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return false;
    const std::filesystem::path probe = dir / ("probe_" + std::to_string(GetCurrentProcessId()) + ".tmp");
    {
        std::ofstream out(probe, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out.put('\0');
        if (!out) {
            out.close();
            std::filesystem::remove(probe, ec);
            return false;
        }
    }
    std::filesystem::remove(probe, ec);
    return true;
}

const std::filesystem::path& materialShaderCacheDir() {
    static const std::filesystem::path dir = []() {
        std::vector<std::filesystem::path> candidates;
        wchar_t local_app_data[32768] = {};
        const DWORD local_len = GetEnvironmentVariableW(L"LOCALAPPDATA", local_app_data, 32768);
        if (local_len > 0 && local_len < 32768) {
            candidates.push_back(std::filesystem::path(local_app_data) / "PDCreator" / "ShaderCache");
        }
        const std::filesystem::path exe_dir = executableDirectory();
        if (!exe_dir.empty()) candidates.push_back(exe_dir / "ShaderCache");
        std::error_code ec;
        const std::filesystem::path temp = std::filesystem::temp_directory_path(ec);
        if (!ec && !temp.empty()) candidates.push_back(temp / "PDCreatorShaderCache");
        for (const std::filesystem::path& candidate : candidates) {
            if (ensureWritableCacheDir(candidate)) {
                LOG_FILE_INFO("material shader cache directory: {}", candidate.u8string());
                return candidate;
            }
        }
        LOG_FILE_WARN("material shader cache: no writable directory, shaders will be recompiled every launch");
        return std::filesystem::path();
    }();
    return dir;
}

std::filesystem::path materialShaderCacheFile(const std::string& key, const char* entry) {
    const std::filesystem::path& dir = materialShaderCacheDir();
    if (dir.empty()) return {};
    const char* version = std::strcmp(entry, "PS_Preview") == 0 ? "preview-v3" : kMaterialPreludeKey;
    const std::string cache_key = key + "|" + entry + "|ps_5_0|" + version;
    return dir / (std::to_string(fnv1a64(cache_key)) + "_" + entry + ".cso");
}

bool loadCachedShaderBlob(const std::filesystem::path& path, ID3DBlob** out) {
    if (path.empty() || !out) return false;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) return false;
    const std::streamoff size = in.tellg();
    if (size <= 0 || size > 64LL * 1024 * 1024) return false;
    in.seekg(0, std::ios::beg);
    ID3DBlob* blob = nullptr;
    if (FAILED(D3DCreateBlob(static_cast<SIZE_T>(size), &blob)) || !blob) return false;
    in.read(static_cast<char*>(blob->GetBufferPointer()), static_cast<std::streamsize>(size));
    if (!in) {
        blob->Release();
        return false;
    }
    *out = blob;
    return true;
}

bool storeCachedShaderBlob(const std::filesystem::path& path, ID3DBlob* blob) {
    if (path.empty() || !blob) return false;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        LOG_FILE_WARN("shader cache: cannot create {} ({})", path.parent_path().u8string(), ec.message());
        return false;
    }
    std::filesystem::path temp_path = path;
    temp_path += ".tmp";
    {
        std::ofstream out(temp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            LOG_FILE_WARN("shader cache: cannot write {}", temp_path.u8string());
            return false;
        }
        out.write(static_cast<const char*>(blob->GetBufferPointer()),
                  static_cast<std::streamsize>(blob->GetBufferSize()));
        if (!out) {
            out.close();
            std::filesystem::remove(temp_path, ec);
            LOG_FILE_WARN("shader cache: write failed {}", temp_path.u8string());
            return false;
        }
    }
    std::filesystem::rename(temp_path, path, ec);
    if (ec) {
        std::error_code remove_ec;
        std::filesystem::remove(temp_path, remove_ec);
        std::error_code check_ec;
        const bool already_stored = std::filesystem::is_regular_file(path, check_ec) &&
                                    std::filesystem::file_size(path, check_ec) > 0;
        if (!already_stored) {
            LOG_FILE_WARN("shader cache: cannot publish {} ({})", path.u8string(), ec.message());
        }
        return already_stored;
    }
    return true;
}

bool fullShaderCacheReady(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return false;
    const std::uintmax_t size = std::filesystem::file_size(path, ec);
    return !ec && size > 0 && size < 64ull * 1024ull * 1024ull;
}

bool compileMaterialFullShaderToDiskImpl(const MaterialAsset& material, std::string* error) {
    if (error) error->clear();
    const std::string key = material.id + ":" + materialGraphKey(material) + ":mesh";
    const std::filesystem::path cache_path = materialShaderCacheFile(key, "PS_Mesh");
    if (fullShaderCacheReady(cache_path)) return true;
    std::string gen_error;
    const std::string source = generateMaterialPixelShader(material, &gen_error);
    if (source.empty()) {
        if (error) *error = gen_error.empty() ? "failed to generate material shader" : gen_error;
        return false;
    }
    Microsoft::WRL::ComPtr<ID3DBlob> blob;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(source.data(), source.size(), material.id.c_str(), nullptr, nullptr, "PS_Mesh",
                                  "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
    if (FAILED(hr) || !blob) {
        if (error) {
            *error = errors ? static_cast<const char*>(errors->GetBufferPointer()) : "unknown shader compile error";
        }
        return false;
    }
    if (!storeCachedShaderBlob(cache_path, blob.Get())) {
        if (error) *error = "material shader compiled but cache write failed: " + cache_path.u8string();
        return false;
    }
    return true;
}

struct FullShaderJob {
    std::string material_id;
    MaterialAsset material;
};

struct FullShaderQueue {
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<FullShaderJob> jobs;
    std::thread worker;
    bool started = false;
    bool stopping = false;

    ~FullShaderQueue() {
        std::thread join_thread;
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            jobs.clear();
            join_thread = std::move(worker);
        }
        cv.notify_all();
        if (join_thread.joinable()) join_thread.join();
    }
};

FullShaderQueue& fullShaderQueue() {
    static FullShaderQueue queue;
    return queue;
}

void fullShaderWorkerLoop(FullShaderQueue* queue) {
    for (;;) {
        FullShaderJob job;
        {
            std::unique_lock<std::mutex> lock(queue->mutex);
            queue->cv.wait(lock, [queue] { return queue->stopping || !queue->jobs.empty(); });
            if (queue->jobs.empty()) {
                if (queue->stopping) return;
                continue;
            }
            job = std::move(queue->jobs.front());
            queue->jobs.pop_front();
        }
        std::string error;
        if (!compileMaterialFullShaderToDiskImpl(job.material, &error)) {
            LOG_FILE_WARN("material full shader background compile failed: {} ({})", job.material_id, error);
        }
    }
}

void queueMaterialFullShaderCompileImpl(const MaterialAsset& material) {
    if (material.id.empty()) return;
    ensureBuiltinMaterialNodeClasses();
    const std::string full_key = material.id + ":" + materialGraphKey(material) + ":mesh";
    const std::filesystem::path cache_path = materialShaderCacheFile(full_key, "PS_Mesh");
    if (fullShaderCacheReady(cache_path)) return;
    FullShaderQueue& queue = fullShaderQueue();
    {
        std::lock_guard<std::mutex> lock(queue.mutex);
        for (FullShaderJob& queued : queue.jobs) {
            if (queued.material_id == material.id) {
                queued.material = material;
                return;
            }
        }
        if (!queue.started) {
            queue.stopping = false;
            queue.started = true;
            queue.worker = std::thread(fullShaderWorkerLoop, &queue);
        }
        queue.jobs.push_back(FullShaderJob{material.id, material});
    }
    queue.cv.notify_one();
}

void shutdownMaterialShaderCompileWorkerImpl() {
    FullShaderQueue& queue = fullShaderQueue();
    std::thread join_thread;
    {
        std::lock_guard<std::mutex> lock(queue.mutex);
        queue.stopping = true;
        queue.jobs.clear();
        join_thread = std::move(queue.worker);
    }
    queue.cv.notify_all();
    if (join_thread.joinable()) join_thread.join();
    std::lock_guard<std::mutex> lock(queue.mutex);
    queue.started = false;
    queue.stopping = false;
}

// 地形多材质混合着色器的后台编译：槽位/材质变化会生成新的混合着色器（约 5 万行前导，同步 D3DCompile 需 1~2 秒）。
// 这里改为后台线程编译并写入磁盘缓存，主线程当帧先沿用旧管线渲染，缓存就绪后再切换，避免点「添加材质槽」卡顿。
struct TerrainBlendJob {
    std::string key;
    std::string source;
    std::filesystem::path cache_path;
};

struct TerrainBlendQueue {
    std::mutex mutex;
    std::condition_variable cv;
    std::condition_variable idle_cv;
    std::deque<TerrainBlendJob> jobs;
    std::thread worker;
    int active = 0;  // 正在后台编译的任务数（已出队但尚未完成）。
    bool started = false;
    bool stopping = false;

    ~TerrainBlendQueue() {
        std::thread join_thread;
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            jobs.clear();
            join_thread = std::move(worker);
        }
        cv.notify_all();
        if (join_thread.joinable()) join_thread.join();
    }
};

TerrainBlendQueue& terrainBlendQueue() {
    static TerrainBlendQueue queue;
    return queue;
}

void terrainBlendWorkerLoop(TerrainBlendQueue* queue) {
    for (;;) {
        TerrainBlendJob job;
        {
            std::unique_lock<std::mutex> lock(queue->mutex);
            queue->cv.wait(lock, [queue] { return queue->stopping || !queue->jobs.empty(); });
            if (queue->jobs.empty()) {
                if (queue->stopping) return;
                continue;
            }
            job = std::move(queue->jobs.front());
            queue->jobs.pop_front();
            ++queue->active;
        }
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const HRESULT hr = D3DCompile(job.source.data(), job.source.size(), job.key.c_str(), nullptr, nullptr, "PS_Mesh",
                                      "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, blob.ReleaseAndGetAddressOf(),
                                      errors.ReleaseAndGetAddressOf());
        if (FAILED(hr) || !blob) {
            LOG_FILE_ERROR("Terrain blend shader background compile failed: {}",
                           errors ? static_cast<const char*>(errors->GetBufferPointer()) : "unknown error");
        } else {
            if (!storeCachedShaderBlob(job.cache_path, blob.Get())) {
                LOG_FILE_WARN("Terrain blend shader background compile could not write cache: {}", job.key);
            }
        }
        {
            std::lock_guard<std::mutex> lock(queue->mutex);
            --queue->active;
        }
        queue->idle_cv.notify_all();
    }
}

void queueTerrainBlendCompileImpl(const std::string& key, const std::string& source,
                                  const std::filesystem::path& cache_path) {
    TerrainBlendQueue& queue = terrainBlendQueue();
    {
        std::lock_guard<std::mutex> lock(queue.mutex);
        for (const TerrainBlendJob& queued : queue.jobs) {
            if (queued.key == key) return;
        }
        if (!queue.started) {
            queue.stopping = false;
            queue.started = true;
            queue.worker = std::thread(terrainBlendWorkerLoop, &queue);
        }
        queue.jobs.push_back(TerrainBlendJob{key, source, cache_path});
    }
    queue.cv.notify_one();
}

bool terrainBlendCacheReadyImpl(const std::filesystem::path& cache_path) {
    return fullShaderCacheReady(cache_path);
}

// 与 resolveTerrainPipeline 使用同一套缓存键/源指纹，保证预编译产物能被运行时直接命中。
std::filesystem::path terrainBlendCachePathImpl(const std::vector<const MaterialAsset*>& layers, std::string* out_key) {
    std::string key = "terrain_blend";
    for (const MaterialAsset* asset : layers) {
        if (!asset) continue;
        key += "|" + asset->id + ":" + materialGraphKey(*asset);
    }
    if (out_key) *out_key = key;
    std::string error;
    const std::string source = generateTerrainMaterialPixelShader(layers, &error);
    if (source.empty()) return {};
    const std::string source_key = key + "|src:" + std::to_string(fnv1a64(source));
    return materialShaderCacheFile(source_key, "PS_TerrainBlend");
}

bool precompileTerrainBlendShaderToDiskImpl(const std::vector<const MaterialAsset*>& layers, std::string* error) {
    if (error) error->clear();
    if (layers.empty() || !layers[0]) return false;
    std::string key;
    const std::filesystem::path cache_path = terrainBlendCachePathImpl(layers, &key);
    if (cache_path.empty()) {
        if (error) *error = "terrain blend shader generation failed";
        return false;
    }
    if (fullShaderCacheReady(cache_path)) return true;
    std::string gen_error;
    const std::string source = generateTerrainMaterialPixelShader(layers, &gen_error);
    if (source.empty()) {
        if (error) *error = gen_error.empty() ? "terrain blend shader generation failed" : gen_error;
        return false;
    }
    Microsoft::WRL::ComPtr<ID3DBlob> blob;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(source.data(), source.size(), key.c_str(), nullptr, nullptr, "PS_Mesh", "ps_5_0",
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, blob.ReleaseAndGetAddressOf(),
                                  errors.ReleaseAndGetAddressOf());
    if (FAILED(hr) || !blob) {
        if (error) {
            *error = errors ? static_cast<const char*>(errors->GetBufferPointer()) : "terrain blend shader compile error";
        }
        return false;
    }
    if (!storeCachedShaderBlob(cache_path, blob.Get())) {
        if (error) *error = "terrain blend shader compiled but cache write failed: " + cache_path.u8string();
        return false;
    }
    return true;
}

// 等待所有已排队的地形混合着色器后台编译完成（供测试、截图等需要确定性结果的同步路径使用）。
void flushTerrainBlendCompilesImpl() {
    TerrainBlendQueue& queue = terrainBlendQueue();
    std::unique_lock<std::mutex> lock(queue.mutex);
    queue.idle_cv.wait(lock, [&queue] { return queue.jobs.empty() && queue.active == 0; });
}

}  // namespace detail_shadercache
using namespace detail_shadercache;

bool precompileMaterialFullShaderToDisk(const MaterialAsset& material, std::string* error) {
    return detail_shadercache::compileMaterialFullShaderToDiskImpl(material, error);
}

void queueMaterialFullShaderCompile(const MaterialAsset& material) {
    detail_shadercache::queueMaterialFullShaderCompileImpl(material);
}

void shutdownMaterialShaderCompileWorker() { detail_shadercache::shutdownMaterialShaderCompileWorkerImpl(); }

void flushTerrainBlendShaderCompiles() { detail_shadercache::flushTerrainBlendCompilesImpl(); }

bool precompileTerrainBlendShaderToDisk(const std::vector<const MaterialAsset*>& layers, std::string* error) {
    return detail_shadercache::precompileTerrainBlendShaderToDiskImpl(layers, error);
}

const MaterialAsset* Rasterizer::GpuBackend::resolveMaterialAsset(const MaterialSlot& slot) const {
    const MaterialLibrary& lib = material_library ? *material_library : builtinMaterialLibrary();
    const std::string id = slot.material_id.empty() ? std::string("builtin:default") : slot.material_id;
    const MaterialAsset* material = lib.find(id);
    if (!material) material = lib.find("builtin:default");
    return material;
}

Rasterizer::GpuBackend::MaterialPipeline* Rasterizer::GpuBackend::resolveMaterialPipeline(const MaterialAsset& material) {
    if (!device) return nullptr;
    static ID3D11Device* cached_device = nullptr;
    static std::unordered_map<std::string, std::shared_ptr<MaterialPipeline>> global_pipelines;
    if (cached_device != device) {
        global_pipelines.clear();
        cached_device = device;
    }
    const std::string base_key = material.id + ":" + materialGraphKey(material);
    const bool auto_full = material_prefer_full && !material_preview;

    auto make_pipeline = [&](const std::string& pipeline_key, ID3DBlob* blob) -> std::shared_ptr<MaterialPipeline> {
        auto pipeline = std::make_shared<MaterialPipeline>();
        pipeline->key = pipeline_key;
        pipeline->base_key = base_key;
        pipeline->cutout = material.blend == MaterialBlend::Cutout;
        if (FAILED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &pipeline->ps))) {
            LOG_FILE_ERROR("Material {} pixel shader creation failed", material.id);
            return nullptr;
        }
        return pipeline;
    };
    auto try_cached_or_disk = [&](const std::string& pipeline_key, const char* entry) -> MaterialPipeline* {
        auto cached = material_pipelines_.find(pipeline_key);
        if (cached != material_pipelines_.end()) return cached->second.get();
        auto global_found = global_pipelines.find(pipeline_key);
        if (global_found != global_pipelines.end()) {
            material_pipelines_[pipeline_key] = global_found->second;
            return global_found->second.get();
        }
        const std::filesystem::path cache_path = materialShaderCacheFile(pipeline_key, entry);
        Microsoft::WRL::ComPtr<ID3DBlob> cached_blob;
        if (!loadCachedShaderBlob(cache_path, cached_blob.GetAddressOf())) return nullptr;
        std::shared_ptr<MaterialPipeline> pipeline = make_pipeline(pipeline_key, cached_blob.Get());
        if (!pipeline) {
            std::error_code remove_ec;
            std::filesystem::remove(cache_path, remove_ec);
            return nullptr;
        }
        global_pipelines[pipeline_key] = pipeline;
        material_pipelines_[pipeline_key] = pipeline;
        return pipeline.get();
    };

    if (auto_full) {
        const std::string full_key = base_key + ":mesh";
        if (MaterialPipeline* full = try_cached_or_disk(full_key, "PS_Mesh")) {
            pending_full_compile_keys_.erase(full_key);
            return full;
        }
        if (pending_full_compile_keys_.insert(full_key).second) {
            queueMaterialFullShaderCompile(material);
        }
        // 完整管线尚未就绪：先返回轻量预览管线，后台编译完成后下一帧自动切换为完整画质。
    }

    const bool preview = material_preview || auto_full;
    const char* entry = preview ? "PS_Preview" : "PS_Mesh";
    const std::string key = base_key + (preview ? ":preview" : ":mesh");
    if (MaterialPipeline* cached = try_cached_or_disk(key, entry)) return cached;

    const auto t_compile = std::chrono::steady_clock::now();
    std::string error;
    const std::string source = preview ? generateMaterialPreviewPixelShader(material, &error)
                                       : generateMaterialPixelShader(material, &error);
    if (source.empty()) {
        LOG_FILE_ERROR("Material {} shader generation failed: {}", material.id, error);
        return nullptr;
    }
    Microsoft::WRL::ComPtr<ID3DBlob> blob;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const UINT compile_flags = preview ? D3DCOMPILE_SKIP_OPTIMIZATION : D3DCOMPILE_OPTIMIZATION_LEVEL3;
    const HRESULT hr = D3DCompile(source.data(), source.size(), material.id.c_str(), nullptr, nullptr, entry,
                                  "ps_5_0", compile_flags, 0, &blob, &errors);
    if (FAILED(hr) || !blob) {
        LOG_FILE_ERROR("Material {} pixel shader compile failed: {}", material.id,
                       errors ? static_cast<const char*>(errors->GetBufferPointer()) : "unknown error");
        return nullptr;
    }
    const std::filesystem::path cache_path = materialShaderCacheFile(key, entry);
    storeCachedShaderBlob(cache_path, blob.Get());
    LOG_FILE_INFO("Material shader compile timing: {} {} {} ms", material.id, entry,
                  static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(
                      std::chrono::steady_clock::now() - t_compile).count()) / 1000.0);
    std::shared_ptr<MaterialPipeline> pipeline = make_pipeline(key, blob.Get());
    if (!pipeline) return nullptr;
    global_pipelines[key] = pipeline;
    material_pipelines_[key] = pipeline;
    return pipeline.get();
}

void Rasterizer::GpuBackend::ensureShadowPipeline(MaterialPipeline* pipeline, const MaterialAsset& material) {
    if (!pipeline || !pipeline->cutout || pipeline->shadow_attempted || !device) return;
    pipeline->shadow_attempted = true;
    if (pipeline->shadow_ps) return;
    const std::string shadow_key = pipeline->base_key + ":shadow";
    const std::filesystem::path cache_path = materialShaderCacheFile(shadow_key, "PS_Cutout");
    Microsoft::WRL::ComPtr<ID3DBlob> shadow_blob;
    if (!loadCachedShaderBlob(cache_path, shadow_blob.GetAddressOf())) {
        std::string error;
        const std::string shadow_source = generateMaterialShadowShader(material, "cutoff", &error);
        if (!shadow_source.empty()) {
            Microsoft::WRL::ComPtr<ID3DBlob> shadow_errors;
            if (SUCCEEDED(D3DCompile(shadow_source.data(), shadow_source.size(), material.id.c_str(), nullptr,
                                     nullptr, "PS_Cutout", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shadow_blob,
                                     &shadow_errors))) {
                storeCachedShaderBlob(cache_path, shadow_blob.Get());
            } else {
                LOG_FILE_WARN("Material {} shadow shader compile failed: {}", material.id,
                              shadow_errors ? static_cast<const char*>(shadow_errors->GetBufferPointer()) : "unknown");
            }
        }
    }
    if (shadow_blob) {
        device->CreatePixelShader(shadow_blob->GetBufferPointer(), shadow_blob->GetBufferSize(), nullptr,
                                  &pipeline->shadow_ps);
    }
}

void Rasterizer::GpuBackend::bindMaterial(const MaterialAsset& material, const MaterialSlot& slot, const MeshAsset* mesh) {
    MaterialCB cb = {};
    const std::vector<MaterialParamInfo> params = enumerateMaterialParams(material);
    for (int i = 0; i < kMaxMaterialParams && i < static_cast<int>(params.size()); ++i) {
        Vec4 value = params[static_cast<size_t>(i)].default_value;
        if (const MaterialParamOverride* override_value = slot.findParam(params[static_cast<size_t>(i)].name)) {
            value = override_value->value;
        }
        if (!params[static_cast<size_t>(i)].is_color) {
            const float scalar = value.x;
            value = Vec4(scalar, scalar, scalar, scalar);
        }
        cb.params[i][0] = value.x;
        cb.params[i][1] = value.y;
        cb.params[i][2] = value.z;
        cb.params[i][3] = value.w;
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(cb_material, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_material, 0);
    }
    context->PSSetConstantBuffers(4, 1, &cb_material);
    std::vector<MaterialTextureBinding> bindings;
    for (const MaterialTextureInfo& info : enumerateMaterialTextures(material)) {
        MaterialTextureBinding binding;
        binding.path = info.path;
        binding.srgb = info.srgb;
        binding.normal_map = info.normal_map;
        if (const MaterialTextureOverride* override_value = slot.findTexture(info.name)) {
            binding.path = override_value->path;
        }
        bindings.push_back(std::move(binding));
    }
    materials.bindMaterialTextures(device, context, bindings, mesh);
}

ID3D11ShaderResourceView* Rasterizer::GpuBackend::ensureSplatTexture(const World& world) {
    const TerrainMaterialSet& set = world.terrainMaterials();
    const int slot_count = std::min(set.slotCount(), terrainBlendMaxSlots());
    if (slot_count <= 1) return nullptr;
    const int width = std::max(1, set.cellsX()) * kTerrainSplatUpsample;
    const int height = std::max(1, set.cellsZ()) * kTerrainSplatUpsample;
    // 权重纹理：单张 RGBA8，R/G/B/A 依次为槽 1..4 的涂抹权重，上采样为地形格分辨率的 4 倍再做平滑滤波。
    unsigned long long key = 1469598103934665603ull;
    auto mix = [&key](unsigned long long value) {
        key ^= value;
        key *= 1099511628211ull;
    };
    for (int layer = 1; layer < slot_count; ++layer) {
        const float* weights = set.layerWeights(layer);
        if (!weights) continue;
        for (int cell = 0; cell < set.cellCount(); ++cell) {
            mix(static_cast<unsigned>(std::lround(clampf(weights[cell], 0.0f, 1.0f) * 255.0f)));
        }
    }
    if (splat_srv_ && splat_world_ == &world && splat_key_ == key && splat_texture_layers_ == slot_count) {
        return splat_srv_.Get();
    }
    std::vector<unsigned char> pixels;
    set.packSplatTexture(width, height, &pixels);
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = pixels.data();
    data.SysMemPitch = static_cast<UINT>(width) * 4u;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    if (FAILED(device->CreateTexture2D(&desc, &data, &texture)) ||
        FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &view))) {
        LOG_FILE_WARN("GPU: terrain splat texture unavailable, using single material");
        return nullptr;
    }
    splat_texture_ = texture;
    splat_srv_ = view;
    splat_world_ = &world;
    splat_key_ = key;
    splat_texture_layers_ = slot_count;
    return splat_srv_.Get();
}

Rasterizer::GpuBackend::MaterialPipeline* Rasterizer::GpuBackend::resolveTerrainPipeline(const World& world,
                                                                                          const MaterialAsset*& out_base) {
    out_base = nullptr;
    if (!device) return nullptr;
    const MaterialLibrary& library = material_library ? *material_library : builtinMaterialLibrary();
    const TerrainMaterialSet& set = world.terrainMaterials();
    const int slot_count = std::min(set.slotCount(), terrainBlendMaxSlots());
    std::vector<const MaterialAsset*> layers;
    layers.reserve(static_cast<size_t>(slot_count));
    for (int i = 0; i < slot_count; ++i) {
        std::string id = set.slots()[static_cast<size_t>(i)].material_id;
        if (id.empty()) id = "builtin:terrain_default";
        const MaterialAsset* asset = library.find(id);
        if (!asset) asset = library.find("builtin:terrain_default");
        if (!asset) asset = library.find("builtin:default");
        if (!asset) break;
        layers.push_back(asset);
    }
    if (layers.empty()) return nullptr;
    out_base = layers[0];
    std::string key = "terrain_blend";
    for (const MaterialAsset* asset : layers) key += "|" + asset->id + ":" + materialGraphKey(*asset);
    auto cached = material_pipelines_.find(key);
    if (cached != material_pipelines_.end()) {
        terrain_blend_last_ = cached->second;
        return cached->second.get();
    }
    std::string error;
    const std::string source = generateTerrainMaterialPixelShader(layers, &error);
    if (source.empty()) {
        LOG_FILE_ERROR("Terrain blend shader generation failed: {}", error);
        return terrain_blend_last_.get();
    }
    // 生成源码的指纹参与缓存键：着色器模板（如权重纹理坐标/采样方式）改动后不会误命中旧缓存。
    const std::string source_key = key + "|src:" + std::to_string(detail_shadercache::fnv1a64(source));
    const std::filesystem::path cache_path = materialShaderCacheFile(source_key, "PS_TerrainBlend");
    Microsoft::WRL::ComPtr<ID3DBlob> blob;
    if (!loadCachedShaderBlob(cache_path, blob.ReleaseAndGetAddressOf())) {
        // 磁盘缓存未命中：不再同步 D3DCompile（会卡 1~2 秒），改由后台线程编译 + 写缓存。
        // 当帧沿用上一次成功的管线（旧层数），缓存就绪后下一帧自动切换；避免点「添加材质槽」时界面卡顿。
        if (pending_terrain_compile_keys_.insert(key).second) {
            detail_shadercache::queueTerrainBlendCompileImpl(key, source, cache_path);
        }
        return terrain_blend_last_.get();
    }
    pending_terrain_compile_keys_.erase(key);
    LOG_FILE_INFO("Terrain blend pipeline ready: {} layer(s)", slot_count);
    auto pipeline = std::make_shared<MaterialPipeline>();
    pipeline->key = key;
    pipeline->base_key = key;
    if (FAILED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
                                         pipeline->ps.ReleaseAndGetAddressOf()))) {
        LOG_FILE_ERROR("Terrain blend pixel shader creation failed");
        return terrain_blend_last_.get();
    }
    material_pipelines_[key] = pipeline;
    terrain_blend_last_ = pipeline;
    return pipeline.get();
}

void Rasterizer::GpuBackend::bindTerrainMaterials(const World& world, const MaterialAsset& base) {
    const TerrainMaterialSet& set = world.terrainMaterials();
    const int slot_count = std::min(set.slotCount(), terrainBlendMaxSlots());
    const MaterialLibrary& library = material_library ? *material_library : builtinMaterialLibrary();
    TerrainMaterialCB cb = {};
    std::vector<MaterialTextureBinding> bindings;
    int param_base = 0;
    for (int i = 0; i < slot_count; ++i) {
        std::string id = set.slots()[static_cast<size_t>(i)].material_id;
        if (id.empty()) id = "builtin:terrain_default";
        const MaterialAsset* asset = library.find(id);
        if (!asset) asset = &base;
        const MaterialSlot& slot = set.slots()[static_cast<size_t>(i)];
        const std::vector<MaterialParamInfo> params = enumerateMaterialParams(*asset);
        for (int p = 0; p < static_cast<int>(params.size()); ++p) {
            const int index = param_base + p;
            if (index >= kTerrainMaterialParamSlots * kMaxMaterialParams) break;
            const MaterialParamInfo& info = params[static_cast<size_t>(p)];
            Vec4 value = info.default_value;
            if (const MaterialParamOverride* override_value = slot.findParam(info.name)) value = override_value->value;
            if (!info.is_color) {
                const float scalar = value.x;
                value = Vec4(scalar, scalar, scalar, scalar);
            }
            float* dst = cb.params[index / kMaxMaterialParams][index % kMaxMaterialParams];
            dst[0] = value.x; dst[1] = value.y; dst[2] = value.z; dst[3] = value.w;
        }
        param_base += static_cast<int>(params.size());
        for (const MaterialTextureInfo& info : enumerateMaterialTextures(*asset)) {
            if (bindings.size() >= static_cast<size_t>(kMaxMaterialTextures)) break;
            MaterialTextureBinding binding;
            binding.path = info.path;
            binding.srgb = info.srgb;
            binding.normal_map = info.normal_map;
            if (const MaterialTextureOverride* override_value = slot.findTexture(info.name)) {
                binding.path = override_value->path;
            }
            bindings.push_back(std::move(binding));
        }
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(cb_material_multi, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        context->Unmap(cb_material_multi, 0);
    }
    context->PSSetConstantBuffers(4, 1, &cb_material_multi);
    materials.bindMaterialTextures(device, context, bindings, nullptr);
}

bool Rasterizer::GpuBackend::beginShadowTarget(const ShadeEnv& env, const Mat4& vp, ID3D11DepthStencilView* dsv, int map_size,
                                               int unbind_slot, int local_layer) {
    if (!dsv || !cb_shadow || !shadow_mesh_vs || !shadow_inst_vs) return false;
    const int layer = local_layer >= 0 ? ShadowManager::kSunMaps + local_layer :
                      dsv == shadow_dsv ? 0 : dsv == near_shadow_dsv ? 1 : 2;
    ground_shadow_pass_ = dsv == ground_shadow_dsv;
    if (shadows.reuse(layer, vp, map_size)) return true;
    material_library = env.material_library;
    materials.prepare(device, context, env.asset_root);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(cb_shadow, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    std::memcpy(mapped.pData, vp.m, sizeof(vp.m));
    context->Unmap(cb_shadow, 0);
    ID3D11ShaderResourceView* null_srv = nullptr;
    context->PSSetShaderResources(unbind_slot, 1, &null_srv);
    context->OMSetRenderTargets(0, nullptr, dsv);
    D3D11_VIEWPORT svp = {0.0f, 0.0f, static_cast<float>(map_size), static_cast<float>(map_size), 0.0f, 1.0f};
    context->RSSetViewports(1, &svp);
    context->RSSetState(rs);
    context->OMSetDepthStencilState(dss_write, 0);
    context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    context->VSSetConstantBuffers(2, 1, &cb_shadow);
    context->PSSetShader(nullptr, nullptr, 0);
    context->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    in_shadow_pass_ = true;
    return true;
}

bool Rasterizer::GpuBackend::shadowBegin(const ShadeEnv& env) {
    shadow_rendered_ = computeSunShadowVPEx(env.sun, env.shadow_center, env.shadow_extent, env.shadow_extent,
                                             &shadow_vp_) &&
                       beginShadowTarget(env, shadow_vp_, shadow_dsv, shadow_map_size_, 6);
    return shadow_rendered_;
}

bool Rasterizer::GpuBackend::nearShadowBegin(const ShadeEnv& env) {
    near_shadow_rendered_ = env.shadow_near_extent > 10.0f &&
        computeSunShadowVPStable(env.sun, env.shadow_near_center, env.shadow_near_extent, nearShadowDepthHalf(env),
                                 kNearShadowSize, &near_shadow_vp_) &&
        beginShadowTarget(env, near_shadow_vp_, near_shadow_dsv, kNearShadowSize, 8);
    return near_shadow_rendered_;
}

bool Rasterizer::GpuBackend::groundShadowBegin(const ShadeEnv& env, const Vec3& center, float extent) {
    ground_shadow_rendered_ = false;
    const Vec3 dir = env.sun.direction;
    if (env.sun.intensity <= 1e-4f || extent <= 0.0f || dir.y >= -0.02f) return false;
    if (!ground_shadow_init_attempted_) {
        ground_shadow_init_attempted_ = true;
        D3D11_TEXTURE2D_DESC desc = {};
        D3D11_DEPTH_STENCIL_VIEW_DESC depth_desc = {};
        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {};
        shadow_tex->GetDesc(&desc);
        shadow_dsv->GetDesc(&depth_desc);
        shadow_srv->GetDesc(&srv_desc);
        ID3D11Texture2D* tex = nullptr;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &tex)) ||
            FAILED(device->CreateDepthStencilView(tex, &depth_desc, &ground_shadow_dsv)) ||
            FAILED(device->CreateShaderResourceView(tex, &srv_desc, &ground_shadow_srv))) {
            release(ground_shadow_dsv);
            release(ground_shadow_srv);
            LOG_FILE_WARN("GPU: ground shadow unavailable, using sun cascades");
        }
        release(tex);
    }
    if (!ground_shadow_srv) return false;

    // 同一条光线上的点共用 (x - y * dx/dy, z - y * dz/dy)，地面纹素不随太阳高度拉伸。
    const float texel = 2.0f * extent / static_cast<float>(shadow_map_size_);
    const float sx = dir.x / dir.y;
    const float sz = dir.z / dir.y;
    const float cx = std::round((center.x - sx * center.y) / texel) * texel;
    const float cz = std::round((center.z - sz * center.y) / texel) * texel;
    const float depth_scale = 0.5f / nearShadowDepthHalf(env);
    Mat4 vp;
    vp.m[0][0] = 1.0f / extent;
    vp.m[0][1] = -sx / extent;
    vp.m[0][3] = -cx / extent;
    vp.m[1][1] = -sz / extent;
    vp.m[1][2] = 1.0f / extent;
    vp.m[1][3] = -cz / extent;
    vp.m[2][1] = -depth_scale;
    vp.m[2][2] = 0.0f;
    vp.m[2][3] = 0.5f + center.y * depth_scale;
    ground_shadow_vp_ = vp;
    ground_shadow_rendered_ = beginShadowTarget(env, vp, ground_shadow_dsv, shadow_map_size_, 9);
    return ground_shadow_rendered_;
}

bool Rasterizer::GpuBackend::localShadowBegin(const ShadeEnv& env, int light_index, int shadow_slot, int face) {
    if (!local_shadow_srv || !local_face_srv || light_index < 0 ||
        light_index >= static_cast<int>(env.lights.size())) return false;
    if (shadow_slot < 0 || shadow_slot >= kLocalShadowSlots) return false;
    const Light& light = env.lights[static_cast<size_t>(light_index)];
    const bool point = light.type == LightType::Point;
    if (point && (face < 0 || face >= 6)) return false;
    const int layer = shadow_slot * kLocalShadowLayersPerSlot + (point ? face : 6);
    Mat4& vp = local_vp_[shadow_slot];
    vp = computeLocalShadowVP(light, face, local_params_[shadow_slot]);
    if (point) return beginShadowTarget(env, vp, local_shadow_dsv[layer], kLocalShadowSize, 7, layer);
    return beginShadowTarget(env, vp, local_face_dsv[shadow_slot], kLocalFaceSize, 15, layer);
}

void Rasterizer::GpuBackend::bindShadowMaterial(const MaterialSlot& slot, const Surface* fallback, const MeshAsset* mesh) {
    context->PSSetShader(nullptr, nullptr, 0);
    if (slot.material_id.empty()) return;
    const MaterialAsset* asset = resolveMaterialAsset(slot);
    if (!ShadowManager::usesCutout(asset, slot)) return;
    MaterialPipeline* pipeline = resolveMaterialPipeline(*asset);
    if (pipeline) ensureShadowPipeline(pipeline, *asset);
    if (pipeline && pipeline->shadow_ps) {
        bindMaterial(*asset, slot, mesh);
        context->PSSetShader(pipeline->shadow_ps.Get(), nullptr, 0);
    } else if (fallback && fallback->cutoff > 0 && (materials.bind(device, context, *fallback, true) & 1)) {
        context->PSSetShader(cutout.Get(), nullptr, 0);
    }
}

void Rasterizer::GpuBackend::shadowDrawMesh(const Mesh& mesh, const MaterialSlot& slot) {
    if (!in_shadow_pass_) return;
    const size_t tri_count = mesh.indices.size() / 3;
    if (tri_count == 0) return;
    const size_t vertex_count_sz = tri_count * 3;
    if (vertex_count_sz > 4000000) return shadows.commit(false);
    const UINT vertex_count = static_cast<UINT>(vertex_count_sz);
    ID3D11Buffer* bound_vb = nullptr;
    if (mesh.revision > 0) {
        bound_vb = cachedMeshBuffer(mesh, vertex_count);
        if (!bound_vb) return shadows.commit(false);
    } else {
        if (vertex_count > 400000) return shadows.commit(false);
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
    const UINT stride = sizeof(MeshVertex);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, &bound_vb, &stride, &offset);
    context->IASetInputLayout(shadow_mesh_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadow_mesh_vs, nullptr, 0);
    bindShadowMaterial(slot);
    const bool solid_terrain = shadows.isSolidTerrain(mesh);
    if (solid_terrain) context->RSSetState(ground_shadow_pass_ ? terrain_ground_rs.Get() : terrain_shadow_rs.Get());
    context->Draw(vertex_count, 0);
    if (solid_terrain) context->RSSetState(rs);
    profiler.draw(vertex_count);
}

void Rasterizer::GpuBackend::shadowDrawInstancedMesh(const Mesh& base_mesh,
                                                     const std::vector<MeshInstance>& instances) {
    if (!in_shadow_pass_ || instances.empty()) return;
    UINT index_count = 0;
    auto* geometry = indexedMesh(base_mesh, instances.front(), index_count);
    if (!geometry) return shadows.commit(false);
    ID3D11Buffer* base_vb = geometry->vertices.Get();
    std::vector<InstanceVertex> data;
    data.reserve(instances.size());
    for (const MeshInstance& inst : instances) {
        if (inst.unlit || !inst.cast_shadow) continue;
        data.push_back(makeInstanceVertex(inst));
    }
    const UINT shadow_count = static_cast<UINT>(data.size());
    if (shadow_count == 0) return;
    if (!ensureInstanceBuffer(shadow_count)) return shadows.commit(false);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(vb_instance, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return shadows.commit(false);
    std::memcpy(mapped.pData, data.data(), data.size() * sizeof(InstanceVertex));
    context->Unmap(vb_instance, 0);
    ID3D11Buffer* buffers[2] = {base_vb, vb_instance};
    const UINT strides[2] = {sizeof(MeshVertex), sizeof(InstanceVertex)};
    const UINT offsets[2] = {0, 0};
    context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
    const MaterialSlot effective = effectiveMaterialSlot(instances.front().material, instances.front().surface);
    context->IASetInputLayout(shadow_inst_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadow_inst_vs, nullptr, 0);
    bindShadowMaterial(effective, &instances.front().surface, instances.front().resource);
    const int winding = instances.front().front_winding;
    if (winding) context->RSSetState((winding > 0) != ground_shadow_pass_ ? terrain_ground_rs.Get() : terrain_shadow_rs.Get());
    context->DrawIndexedInstanced(index_count, shadow_count, instances.front().first_index, 0, 0);
    if (winding) context->RSSetState(rs);
    profiler.draw(index_count, shadow_count);
}

void Rasterizer::GpuBackend::shadowEnd() {
    if (in_shadow_pass_) {
        context->OMSetRenderTargets(0, nullptr, nullptr);
        shadows.commit(true);
    }
    in_shadow_pass_ = false;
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
    cb.flags[2] = material.receive_ground_shadow ? 1.0f : 0.0f;
    if (cacheable && material.terrain_verts_x > 1) {
        ID3D11ShaderResourceView* grid = terrainGrid(mesh, material.terrain_verts_x);
        context->PSSetShaderResources(24, 1, &grid);
        if (grid) cb.flags[3] = mesh.vertices[1].position.x - mesh.vertices[0].position.x;
    }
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
    const MaterialAsset* mesh_material = nullptr;
    const MaterialPipeline* mesh_pipeline = nullptr;
    bool terrain_blend_used = false;
    // 动态地形材质：按世界地形材质层生成的多槽混合管线绘制；无法生成时回退单材质路径。
    if (material.terrain_blend && terrain_blend_world_ && terrain_blend_enabled_) {
        const World& world = *terrain_blend_world_;
        const MaterialAsset* base_asset = nullptr;
        MaterialPipeline* blend_pipeline = resolveTerrainPipeline(world, base_asset);
        const int slot_count = std::min(world.terrainMaterials().slotCount(), terrainBlendMaxSlots());
        if (blend_pipeline && base_asset && slot_count >= 1) {
            bool ready = true;
            if (slot_count > 1 && !ensureSplatTexture(world)) ready = false;
            if (ready) {
                bindTerrainMaterials(world, *base_asset);
                context->PSSetShader(blend_pipeline->ps.Get(), nullptr, 0);
                terrain_blend_used = true;
            }
        }
    }
    if (!terrain_blend_used) {
        if (!material.slot.material_id.empty()) {
            mesh_material = resolveMaterialAsset(material.slot);
            if (mesh_material) mesh_pipeline = resolveMaterialPipeline(*mesh_material);
        }
        if (mesh_pipeline) {
            bindMaterial(*mesh_material, material.slot);
            context->PSSetShader(mesh_pipeline->ps.Get(), nullptr, 0);
        } else {
            context->PSSetShader(mesh_ps, nullptr, 0);
        }
    }
    ID3D11ShaderResourceView* srvs[10] = {ov_srv, dist_srv, hi_srv, light_srv, tile_header_srv, tile_index_srv,
                                          shadow_srv, local_shadow_srv, near_shadow_srv, ground_shadow_srv};
    context->PSSetShaderResources(0, 10, srvs);
    context->PSSetShaderResources(15, 1, &local_face_srv);
    ID3D11ShaderResourceView* splat = terrain_blend_used ? splat_srv_.Get() : nullptr;
    context->PSSetShaderResources(27, 1, &splat);
    context->PSSetSamplers(0, 1, &samp);
    if (!material.depth_test) {
        context->OMSetDepthStencilState(dss_none, 0);
    } else {
        context->OMSetDepthStencilState(material.alpha >= 0.999f ? dss_write : dss_test, 0);
    }
    context->Draw(vertex_count, 0);
    profiler.draw(vertex_count);
}

void Rasterizer::GpuBackend::drawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    flushLines();
    if (instances.empty()) return;
    if (!instance_layout || !mesh_inst_vs) {
        LOG_FILE_ERROR("GPU: instanced pipeline not initialized");
        return;
    }
    const auto& item = instances.front();
    UINT index_count = 0;
    auto* geometry = indexedMesh(base_mesh, item, index_count);
    if (!geometry) {
        LOG_FILE_ERROR("Invalid indexed mesh range or GPU upload failed");
        return;
    }
    ID3D11Buffer* base_vb = geometry->vertices.Get();
    const UINT instance_count = static_cast<UINT>(instances.size());
    if (!ensureInstanceBuffer(instance_count)) return;

    std::vector<InstanceVertex> data(instance_count);
    for (UINT i = 0; i < instance_count; ++i) {
        data[i] = makeInstanceVertex(instances[i]);
        const auto id = instances[i].instance_id ? instances[i].instance_id : instances[i].actor_id;
        data[i].previous = effects.previousModel(id, data[i].previous, base_mesh, instances[i].mesh_version);
    }

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(vb_instance, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, data.data(), static_cast<size_t>(instance_count) * sizeof(InstanceVertex));
    context->Unmap(vb_instance, 0);

    const MaterialSlot effective = effectiveMaterialSlot(instances.front().material, instances.front().surface);
    const MaterialAsset* material_asset = resolveMaterialAsset(effective);
    const MaterialPipeline* pipeline = material_asset ? resolveMaterialPipeline(*material_asset) : nullptr;

    DrawCB cb = {};
    cb.flags[3] = static_cast<float>(materials.bind(device, context, instances.front().surface, false));
    cb.albedo[0] = 1.0f; cb.albedo[1] = 1.0f; cb.albedo[2] = 1.0f; cb.albedo[3] = 1.0f;
    cb.flags[1] = 1.0f;  // 实例化材质从逐实例数据读取
    const bool adjacent = item.shadow_mode == MeshShadowMode::Adjacent && item.topology && geometry->adjacency;
    cb.draw[0] = adjacent ? 2.0f : item.shadow_mode == MeshShadowMode::Compatible ? 0.0f : 1.0f;
    cb.draw[1] = static_cast<float>(item.first_index / 3);
    ID3D11ShaderResourceView* topology[] = {adjacent ? geometry->adjacency.Get() : nullptr,
                                           adjacent ? geometry->positions.Get() : nullptr};
    if (FAILED(context->Map(cb_draw, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, &cb, sizeof(cb));
    context->Unmap(cb_draw, 0);
    context->PSSetShaderResources(25, 2, topology);

    ID3D11Buffer* buffers[2] = {base_vb, vb_instance};
    const UINT strides[2] = {sizeof(MeshVertex), sizeof(InstanceVertex)};
    const UINT offsets[2] = {0, 0};
    context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
    context->IASetInputLayout(instance_layout);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(mesh_inst_vs, nullptr, 0);
    if (pipeline) {
        bindMaterial(*material_asset, effective, item.resource);
        context->PSSetShader(pipeline->ps.Get(), nullptr, 0);
    } else {
        context->PSSetShader(mesh_ps, nullptr, 0);
    }
    ID3D11ShaderResourceView* srvs[9] = {ov_srv,          dist_srv,           hi_srv,
                                         light_srv,       tile_header_srv,    tile_index_srv,
                                         shadow_srv,      local_shadow_srv,   near_shadow_srv};
    context->PSSetShaderResources(0, 9, srvs);
    context->PSSetShaderResources(15, 1, &local_face_srv);
    context->PSSetSamplers(0, 1, &samp);
    context->OMSetDepthStencilState(dss_write, 0);
    if (item.front_winding) context->RSSetState(item.front_winding > 0 ? terrain_ground_rs.Get() : terrain_shadow_rs.Get());
    context->DrawIndexedInstanced(index_count, instance_count, item.first_index, 0, 0);
    if (item.front_winding) context->RSSetState(rs);
    if (adjacent) {
        ID3D11ShaderResourceView* empty[2] = {};
        context->PSSetShaderResources(25, 2, empty);
    }
    profiler.draw(index_count, instance_count);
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
    profiler.draw(0);
    pending_lines_.clear();
    pending_line_depth_set_ = false;
}

void Rasterizer::GpuBackend::end(std::vector<unsigned char>* out, int* out_w, int* out_h) {
    flushLines();
    profiler.mark(context, RenderPass::Scene);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    if (resolve_target) context->ResolveSubresource(resolve_target, 0, color_target, 0,
        effects.linear() ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM);
    auto* display = effects.run(context,output_pass,profiler,scene_srv.Get());
    auto* target = static_cast<ID3D11RenderTargetView*>(output.d3d11_rtv);
    direct = target != nullptr;
    if (direct) {
        const float clear[4] = {0, 0, 0, 1};
        context->ClearRenderTargetView(target, clear);
    } else {
        target = final_view.Get();
    }
    if (target) {
        output_pass.draw(context, display, target, direct ? output.x : 0, direct ? output.y : 0,
                         output_width, output_height, aa == AntiAliasing::Fxaa);
        profiler.draw(3);
    }
    output = {};
    out->clear();
    if (!direct) context->CopyResource(staging, final_target ? final_target.Get() : resolve_target ? resolve_target : color_target);
    profiler.mark(context, RenderPass::Resolve);
    if (direct) return;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) return;
    const size_t row = static_cast<size_t>(output_width) * 4;
    profiler.readback(row * output_height);
    out->resize(row * output_height);
    for (int y = 0; y < output_height; ++y) {
        std::memcpy(out->data() + static_cast<size_t>(y) * row,
                    static_cast<const unsigned char*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, row);
    }
    context->Unmap(staging, 0);
    *out_w = output_width;
    *out_h = output_height;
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
    release(cb_shadow); release(cb_material); release(cb_material_multi); release(shadow_srv); release(shadow_dsv); release(shadow_tex);
    splat_srv_.Reset();
    splat_texture_.Reset();
    splat_world_ = nullptr;
    splat_key_ = 0;
    splat_texture_layers_ = 0;
    material_pipelines_.clear();
    pending_terrain_compile_keys_.clear();
    terrain_blend_last_.reset();
    release(near_shadow_srv); release(near_shadow_dsv); release(near_shadow_tex);
    release(ground_shadow_srv); release(ground_shadow_dsv);
    release(local_shadow_srv);
    for (int layer = 0; layer < kLocalShadowLayerCount; ++layer) release(local_shadow_dsv[layer]);
    release(local_shadow_tex);
    release(local_face_srv);
    for (int layer = 0; layer < kLocalFaceLayerCount; ++layer) release(local_face_dsv[layer]);
    release(local_face_tex);
    release(shadow_mesh_layout); release(shadow_inst_layout);
    release(shadow_mesh_vs); release(shadow_inst_vs);
    release(mesh_layout); release(instance_layout); release(line_layout);
    release(mesh_ps); release(mesh_vs); release(mesh_inst_vs); release(line_ps); release(line_vs);
    release(sky_vs); release(sky_ps);
    release(staging); release(resolve_target); release(depth_view); release(depth_target); release(color_view); release(color_target);
    clearSceneCache();
    release(context); release(device);
}

Rasterizer::Rasterizer() : gpu_(new GpuBackend()) {}
Rasterizer::~Rasterizer() {
    if (gpu_) {
        gpu_->shutdown();
        gpu_.reset();
    }
}

void Rasterizer::setSharedDevice(void* device, void* context) {
    if (!gpu_ || !device || gpu_->init_attempted) return;
    auto* new_device = static_cast<ID3D11Device*>(device);
    if (gpu_->device == new_device) return;
    if (gpu_->context) {
        gpu_->context->Release();
        gpu_->context = nullptr;
    }
    if (gpu_->device) {
        gpu_->device->Release();
        gpu_->device = nullptr;
    }
    gpu_->device = new_device;
    gpu_->device->AddRef();
    if (context) {
        gpu_->context = static_cast<ID3D11DeviceContext*>(context);
        gpu_->context->AddRef();
    } else {
        gpu_->device->GetImmediateContext(&gpu_->context);
    }
}

void Rasterizer::setMaterialPreviewMode(bool preview) {
    if (gpu_) gpu_->material_preview = preview;
}

void Rasterizer::setMaterialAutoQuality(bool enabled) {
    if (!gpu_) return;
    gpu_->material_prefer_full = enabled;
    if (enabled) gpu_->material_preview = false;
}

void Rasterizer::prewarmMaterial(const MaterialAsset& material) {
    if (!gpu_) return;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return;
    const bool saved_preview = gpu_->material_preview;
    const bool saved_auto = gpu_->material_prefer_full;
    gpu_->material_preview = false;
    gpu_->material_prefer_full = false;
    gpu_->resolveMaterialPipeline(material);
    gpu_->material_preview = saved_preview;
    gpu_->material_prefer_full = saved_auto;
}

ShadowManager& Rasterizer::shadowManager() { return gpu_->shadows; }

bool Rasterizer::reloadSceneShaders(const std::string& directory) {
    if (fb_ || !gpu_ || !gpu_->ready || gpu_->in_shadow_pass_) return false;
    GpuBackend next;
    next.device = gpu_->device;
    next.device->AddRef();
    const bool valid = next.createShaders(ShaderManager(directory));
    if (valid) {
        gpu_->shadows.invalidate();
        std::swap(gpu_->output_pass, next.output_pass);
        std::swap(gpu_->mesh_vs, next.mesh_vs);
        std::swap(gpu_->mesh_inst_vs, next.mesh_inst_vs);
        std::swap(gpu_->mesh_ps, next.mesh_ps);
        std::swap(gpu_->mesh_layout, next.mesh_layout);
        std::swap(gpu_->instance_layout, next.instance_layout);
        std::swap(gpu_->sky_vs, next.sky_vs);
        std::swap(gpu_->sky_ps, next.sky_ps);
        std::swap(gpu_->line_vs, next.line_vs);
        std::swap(gpu_->line_ps, next.line_ps);
        std::swap(gpu_->line_layout, next.line_layout);
        std::swap(gpu_->shadow_mesh_vs, next.shadow_mesh_vs);
        std::swap(gpu_->shadow_inst_vs, next.shadow_inst_vs);
        std::swap(gpu_->shadow_mesh_layout, next.shadow_mesh_layout);
        std::swap(gpu_->shadow_inst_layout, next.shadow_inst_layout);
        std::swap(gpu_->cutout, next.cutout);
        std::swap(gpu_->effects, next.effects);
        gpu_->effects.reset();
    }
    next.shutdown();
    return valid;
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

void Rasterizer::prepareOutput(const RenderOutput& output, unsigned long long scene_generation) {
    auto* target = static_cast<ID3D11RenderTargetView*>(output.d3d11_rtv);
    Microsoft::WRL::ComPtr<ID3D11Device> owner;
    if (target) target->GetDevice(&owner);
    if (gpu_->device && ((owner && owner.Get() != gpu_->device) || FAILED(gpu_->device->GetDeviceRemovedReason()))) {
        gpu_->shutdown();
        gpu_ = std::make_unique<GpuBackend>();
        gpu_ready_ = false;
    }
    if (gpu_->scene_generation != scene_generation) {
        gpu_->clearSceneCache();
        gpu_->scene_generation = scene_generation;
    }
    if (!gpu_->device && owner) {
        gpu_->device = owner.Detach();
        gpu_->device->GetImmediateContext(&gpu_->context);
    }
    ++gpu_->mesh_frame_;
    gpu_->materials.beginFrame(gpu_->mesh_frame_);
    for (auto it = gpu_->indexed_meshes_.begin(); it != gpu_->indexed_meshes_.end();) {
        if (gpu_->mesh_frame_ - it->second.last_frame > 2) it = gpu_->indexed_meshes_.erase(it);
        else ++it;
    }
    gpu_->output = output;
    gpu_->direct = false;
}

void Rasterizer::outputInfo(GraphicsSettings& effective, bool& direct, int& width, int& height) const {
    direct = gpu_ready_ && gpu_->direct;
    if (gpu_ready_) {
        effective.aa = gpu_->aa;
        width = gpu_->width;
        height = gpu_->height;
    } else {
        if (effective.aa != AntiAliasing::Off) effective.aa = AntiAliasing::Fxaa;
        effective.sun = SunShadows::Off;
        effective.local_shadow_limit = 0;
        effective.scale_percent = 100;
    }
}

void Rasterizer::beginProfile(bool enabled) {
    if (!gpu_) return;
    if (enabled && !gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    gpu_->profiler.begin(gpu_->ready ? gpu_->device : nullptr, gpu_->context, enabled);
}

void Rasterizer::markPass(RenderPass pass) {
    if (gpu_) gpu_->profiler.mark(gpu_->context, pass);
}

RenderProfile Rasterizer::finishProfile(const RenderProfile& info) {
    return gpu_ ? gpu_->profiler.finish(gpu_->context, info) : info;
}

bool Rasterizer::gpuBegin(int width, int height, const ShadeEnv& env, const Mat4& view, const Mat4& projection) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return false;
    if (!gpu_->ensureSize(width, height, env.graphics)) return false;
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

bool Rasterizer::beginShadow(const ShadeEnv& env) { return gpuBeginShadow(env); }

bool Rasterizer::beginNearShadow(const ShadeEnv& env) { return gpuBeginNearShadow(env); }

bool Rasterizer::beginGroundShadow(const ShadeEnv& env, const Vec3& center, float extent) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    return gpu_->ready && gpu_->groundShadowBegin(env, center, extent);
}

void Rasterizer::drawShadowMesh(const Mesh& mesh) { gpuDrawShadowMesh(mesh); }

void Rasterizer::drawShadowMesh(const Mesh& mesh, const MaterialSlot& slot) {
    if (gpu_ && gpu_->ready) gpu_->shadowDrawMesh(mesh, slot);
}

void Rasterizer::drawShadowInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    gpuDrawShadowInstancedMesh(base_mesh, instances);
}

void Rasterizer::endShadow() { gpuEndShadow(); }

bool Rasterizer::gpuBeginShadow(const ShadeEnv& env) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return false;
    return gpu_->shadowBegin(env);
}

bool Rasterizer::gpuBeginNearShadow(const ShadeEnv& env) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return false;
    return gpu_->nearShadowBegin(env);
}

bool Rasterizer::beginLocalShadow(const ShadeEnv& env, int light_index, int shadow_slot, int face) {
    return gpuBeginLocalShadow(env, light_index, shadow_slot, face);
}

bool Rasterizer::gpuBeginLocalShadow(const ShadeEnv& env, int light_index, int shadow_slot, int face) {
    if (!gpu_) return false;
    if (!gpu_->init_attempted) {
        gpu_->init_attempted = true;
        gpu_->ready = gpu_->init();
    }
    if (!gpu_->ready) return false;
    return gpu_->localShadowBegin(env, light_index, shadow_slot, face);
}

void Rasterizer::gpuDrawShadowMesh(const Mesh& mesh) {
    if (gpu_ && gpu_->ready) gpu_->shadowDrawMesh(mesh);
}

void Rasterizer::gpuDrawShadowInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances) {
    if (gpu_ && gpu_->ready) gpu_->shadowDrawInstancedMesh(base_mesh, instances);
}

void Rasterizer::gpuEndShadow() {
    if (gpu_ && gpu_->ready) gpu_->shadowEnd();
}
}  // namespace core
}  // namespace cec
