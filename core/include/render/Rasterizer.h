#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "render/Mesh.h"
#include "render/GraphicsSettings.h"
#include "scene/MaterialSlot.h"
#include "concurrency/TaskPool.h"

namespace cec {
namespace core {

struct DirectionalLight {
    bool enabled = false;  // 地图是否已布置太阳（新建地图默认未布置，无天空与大气渲染）
    Vec3 direction = Vec3(-0.45f, -0.75f, -0.5f);  // travel direction of the light rays
    Vec3 color = Vec3(1.0f, 0.96f, 0.88f);
    float intensity = 1.35f;
    float scatter = 0.35f;    // 散光度（0~1）：影响太阳展示光晕的扩散与柔化
    float rays = 0.25f;       // 太阳边缘毛刺/散射光芒强度（0~1，默认只保留轻微毛刺）
    float ray_length = 0.3f;  // 光芒长度（0~1，默认较短）
    float ray_density = 0.5f; // 光芒密度（0~1）
    bool physical = false;
    float lux = 10000;
    float kelvin = 6500;
    float angular_diameter = 0.53f;
};

// 云层外观参数（属于天空效果的一部分，全部可在编辑器中调节）。
struct CloudSettings {
    float size = 1.0f;       // 云朵大小（0.2~3，越大云团越大）
    float density = 0.55f;   // 云量（0~1，越大覆盖越密）
    float thickness = 0.55f; // 厚度（0~1，越厚越不透明、明暗层次越深）
    float clarity = 0.55f;   // 清晰度（0~1，越高边缘越锐利）
    Vec3 color = Vec3(1.0f, 0.98f, 0.94f);  // 云朵主色（sRGB 近似）
};

// 天空效果整体：天空渐变、太阳可见外观与云层由一个实体统一控制，可整体添加/删除。
struct SkyEffect {
    bool enabled = false;  // 地图是否已添加天空效果（未添加时天空全黑、无太阳外观与云层）
    CloudSettings clouds;
    bool independent = false;
    float skylight = 1.0f;
    float rotation = 0.0f;
    std::string environment_map;
};

enum class LightType { Point = 0, Spot, Directional };

// 仅供本次运行中区分场景和灯光，不写入地图。
CEC_CORE_API unsigned long long nextRenderId();
class ShadowManager;

struct Light {
    std::string name;
    LightType type = LightType::Point;
    Vec3 position = Vec3(0.0f, 12.0f, 0.0f);
    Vec3 direction = Vec3(0.0f, -1.0f, 0.0f);  // 光的传播方向（Spot / Directional）
    Vec3 color = Vec3(1.0f, 0.72f, 0.42f);
    float intensity = 2.0f;
    float radius = 40.0f;      // 照射范围（Directional 用作照射距离）
    float cone_angle = 30.0f;  // 圆锥半角（度，仅 Spot 使用）
    float attenuation = 2.0f;  // 衰减指数：falloff = (1 - d / radius) ^ attenuation
    bool cast_shadows = true;
    float shadow_priority = 1.0f;
    bool physical = false;
    float candela = 160.0f;
    float kelvin = 6500.0f;
    float source_radius = 0.08f;
    float inner_cone = 20.0f;
    unsigned long long runtime_id = nextRenderId();
};

// 定向光源胶囊范围的端盖半径（与可视化、CPU/GPU 着色共用同一比例）。
inline float directionalLightCapRadius(float radius) {
    const float cap = radius * 0.22f;
    return cap < 2.0f ? 2.0f : cap;
}

// 各类光源允许的最大覆盖范围。
inline float maxLightRange(LightType type) {
    return type == LightType::Directional ? 3000.0f : 1400.0f;
}

// 地面着色层：贴地表颜色的覆盖图与距离场。
struct GroundOverlay {
    const Vec4* texels = nullptr;
    const float* distance = nullptr;  // 到边界的世界距离
    const float* highlight = nullptr;  // 鼠标悬停行政区的高亮蒙版（与覆盖图同尺寸）
    int highlight_revision = 0;
    Vec3 highlight_color = Vec3(1.0f);
    int width = 0;
    int height = 0;
    Vec3 world_origin = Vec3(-256.0f, 0.0f, -256.0f);
    Vec3 world_size = Vec3(512.0f, 0.0f, 512.0f);
    float strength = 0.60f;    // 边界处的最大着色强度（0 = 不显示）
    float band_width = 30.0f;  // 边界带宽度（世界单位），带外不着色
    float far_blend = 0.0f;    // 0 = 只画边界带；1 = 整个区块着色（拉远时）
};

enum class RenderMode {
    Lit, BaseColor, Lighting, WorldNormal, LinearDepth, SunVisibility, Cascades, TexelDensity,
    ShadowBias, ShadowFilter, LocalVisibility, TileLights, GlobalMap, NearMap, GroundMap, LocalMap, Count
};

// 只在 render 调用期间借用目标视图。空目标表示离屏渲染，输出到 CPU 画布。
struct RenderOutput {
    void* d3d11_rtv = nullptr;
    int x = 0;
    int y = 0;
};

struct ProbeVolume;
struct MaterialAsset;
class MaterialLibrary;
class World;
struct ShadeEnv {
    GraphicsSettings graphics;
    int effect_view = 0;
    const ProbeVolume* probes = nullptr;
    std::string asset_root, environment_map;
    float environment_rotation = 0, environment_strength = 0;
    bool sky_visible = false;
    RenderMode mode = RenderMode::Lit;
    int debug_light = -1;
    Vec3 eye;
    DirectionalLight sun;
    std::vector<Light> lights;
    // 底层接口默认按顺序绑定；SceneRenderer 每帧填入实际光源下标，-1 表示空槽。
    int shadow_lights[kLocalShadowSlots] = {0, 1, 2, 3};
    int shadowSlot(int light_index) const {
        if (light_index < 0 || light_index >= static_cast<int>(lights.size())) return -1;
        for (int i = 0; i < kLocalShadowSlots && i < graphics.local_shadow_limit; ++i) {
            if (shadow_lights[i] == light_index) return i;
        }
        return -1;
    }
    Vec3 ambient_sky = Vec3(0.42f, 0.52f, 0.68f);
    Vec3 ambient_ground = Vec3(0.16f, 0.15f, 0.13f);
    Vec3 fog_color = Vec3(0.62f, 0.70f, 0.82f);
    float fog_density = 0.0016f;
    Vec3 sky_zenith = Vec3(0.35f, 0.55f, 0.85f);  // 天空渐变三段（已解码到线性空间）供 GPU 后端使用
    Vec3 sky_ground = Vec3(0.55f, 0.55f, 0.55f);
    Vec3 shadow_center = Vec3(0.0f, 30.0f, 0.0f);  // 太阳阴影正交投影覆盖的场景中心
    float shadow_extent = 420.0f;                  // 太阳阴影正交投影半边长
    Vec3 shadow_near_center = Vec3(0.0f, 30.0f, 0.0f);  // 近景级联太阳阴影视锥中心
    float shadow_near_extent = 0.0f;                    // 近景级联半边长，<=0 表示不启用
    // 天空中的太阳可见外观（圆盘 + 散射光晕）：由太阳高度、色调与散光度决定。
    Vec3 sun_disc_color = Vec3(1.0f, 0.95f, 0.85f);
    Vec3 sun_halo_color = Vec3(1.0f, 0.7f, 0.4f);
    float sun_brightness = 1.0f;
    float sun_disc_scale = 1.0f;
    float sun_halo_scale = 1.0f;
    float sun_halo_alpha = 0.35f;
    float sun_rays = 0.25f;        // 太阳边缘毛刺/散射光芒强度（0~1）
    float sun_ray_length = 0.3f;   // 光芒长度（0~1）
    float sun_ray_density = 0.5f;  // 光芒密度（0~1）
    // 云层参数（由世界天空效果提供；cloud_density <= 0 表示不绘制云层）
    Vec3 cloud_color = Vec3(1.0f, 0.98f, 0.94f);  // 云朵颜色（线性）
    float cloud_size = 1.0f;
    float cloud_density = 0.0f;
    float cloud_thickness = 0.55f;
    float cloud_clarity = 0.55f;
    float cloud_light = 0.0f;  // 云层受光强度（有太阳取太阳强度，仅天空时用默认日光）
    float sky_night = 0.0f;    // 夜空/星空强度 0..1：由太阳高度与光强共同决定
    GroundOverlay overlay;
    const MaterialLibrary* material_library = nullptr;
    // 动态地形材质：世界地形材质层（决定各槽材质与涂抹权重）；为空时仅按 Material::slot 单材质绘制。
    const World* terrain_world = nullptr;
};

struct Material {
    Vec3 albedo = Vec3(0.8f, 0.8f, 0.8f);
    bool use_vertex_color = false;
    bool unlit = false;
    bool wireframe = false;
    bool double_sided = true;
    float alpha = 1.0f;
    float specular = 0.0f;
    float shininess = 32.0f;
    // 地表是否叠加「地面着色层」（行政区划），只有地形网格会打开。
    bool ground_overlay = false;
    // 深度偏移（视空间单位，正值更靠近相机）：贴合地表的覆盖层用它避免被地形微小凸起戳穿。
    float depth_bias = 0.0f;
    // false 时不做深度测试也不写深度，用于始终压在最上层的 gizmo 交互区域。
    bool depth_test = true;
    bool receive_ground_shadow = false;
    int terrain_verts_x = 0;  // 规则高度场每行顶点数，普通网格为 0。
    // 非空时使用材质资产管线绘制（地形的 builtin:terrain、预览等）；为空保持内置 PS_Mesh 路径。
    MaterialSlot slot;
    // 动态地形材质：地形按世界地形材质层（多材质槽 + 涂抹权重）混合绘制。
    bool terrain_blend = false;
};

enum class MeshShadowMode { Compatible, Plane, Adjacent };

// 实例化网格的单个实例：共享一份基础网格，用逐实例变换与材质参数绘制。
struct CEC_CORE_API MeshInstance {
    Vec3 position = Vec3(0.0f);
    Vec3 rotation = Vec3(0.0f);
    Vec3 scale = Vec3(1.0f);
    // 组件层级完整模型矩阵；use_model_matrix 为 true 时优先于 position/rotation/scale。
    Mat4 model_matrix = Mat4();
    bool use_model_matrix = false;
    Vec3 albedo = Vec3(0.8f, 0.8f, 0.8f);
    float specular = 0.35f;
    float shininess = 42.0f;
    bool unlit = false;
    int actor_id = 0;
    Surface surface;
    MaterialSlot material;
    unsigned long long instance_id = 0;
    unsigned long long mesh_version = 0;
    unsigned part_id = 0;
    unsigned first_index = 0;
    unsigned index_count = 0;  // 0 表示整张网格。
    bool cast_shadow = true;
    int front_winding = 0;  // 0 双面，1 逆时针正面，-1 镜像后顺时针正面。
    MeshShadowMode shadow_mode = MeshShadowMode::Compatible;
    const struct MeshTopology* topology = nullptr;  // 由当帧资源快照持有。
    const struct MeshAsset* resource = nullptr;
};

// CPU framebuffer: float RGB + 1/z depth buffer.
struct CEC_CORE_API FrameBuffer {
    int width = 0;
    int height = 0;
    float exposure = 1.15f;
    std::vector<Vec3> color;
    std::vector<float> depth;

    void resize(int w, int h);
    void clear(const Vec3& c);
    // 填充天空渐变并重置深度缓冲，作为每帧的 begin 使用。
    void fillSkyGradient(const Vec3& zenith, const Vec3& horizon, const Vec3& ground);
    // 天穹渐变：按相机视线仰角着色（抬头为天顶色、地平线处为地平线色、低头为地面色），
    // 同时清空深度缓冲，供天空与云层在同一穹顶上绘制。
    void fillSkyDome(const Vec3& zenith_srgb, const Vec3& horizon_srgb, const Vec3& ground_srgb,
                     const Vec3& forward, const Vec3& right, const Vec3& up, float tan_half_fov_y, float aspect,
                     float night = 0.0f);
    // 在已填充的天空上叠加太阳圆盘与散射光晕（CPU 渲染路径）。
    // forward/right/up 为相机世界空间基向量；tan_half_fov_y 与 aspect 对应投影；
    // to_sun 为指向太阳的单位方向。
    void drawSkySun(const Vec3& forward, const Vec3& right, const Vec3& up, float tan_half_fov_y, float aspect,
                    const Vec3& to_sun, const Vec3& disc_color, const Vec3& halo_color, float brightness,
                    float disc_scale, float halo_scale, float halo_alpha, float rays, float ray_length,
                    float ray_density);
    // 在已填充的天空上叠加云层（CPU 渲染路径，与 GPU 天空着色器使用同一套参数与近似公式）。
    // forward/right/up 为相机世界空间基向量；tan_half_fov_y 与 aspect 对应投影；
    // env 提供相机位置、太阳参数、天空颜色与云层设置。
    void drawSkyClouds(const ShadeEnv& env, const Vec3& forward, const Vec3& right, const Vec3& up,
                       float tan_half_fov_y, float aspect);
    // 轻量 FXAA：只对高对比像素按边缘方向做加权平均，消掉几何边缘与材质色带的锯齿。
    void applyAntiAlias(float threshold = 0.055f);

    // FXAA 用的临时缓冲（复用，避免每帧分配）
    std::vector<Vec3> scratch;
    std::vector<float> luma;
    // Converts to 8-bit BGRA with a simple ACES-ish tone map, ready for GDI presentation.
    // The target surface may be larger than the framebuffer; offset_y/offset_x positions the blit.
    void resolveToBgra(unsigned char* out_bgra, int dst_width, int dst_height, int offset_x = 0,
                       int offset_y = 0) const;
};

enum class RenderPass { Global, Near, Ground, Local, Scene, Ambient, Contact, Temporal, Bloom, Display, Resolve, Count };

enum class ShadowSelection { Assigned, Disabled, Invisible, Budget, Unavailable };

struct ShadowStats {
    int reused = 0, redrawn = 0;
    int cold = 0, projection = 0, geometry = 0, terrain = 0, reassigned = 0, forced = 0;
    int lights[kLocalShadowSlots] = {-1, -1, -1, -1};
    int debug_slot = -1;
    ShadowSelection debug_selection = ShadowSelection::Unavailable;
    float debug_score = 0;
    int slotFor(int index) const {
        if (index >= 0) {
            for (int i = 0; i < kLocalShadowSlots; ++i) if (lights[i] == index) return i;
        }
        return -1;
    }
};

struct RenderProfile {
    ShadowStats shadows;
    unsigned long long frame = 0;
    unsigned int draws = 0;
    unsigned long long triangles = 0;
    unsigned long long readback_bytes = 0;
    unsigned long long mesh_upload_bytes = 0;  // 实例网格的顶点、索引和邻接缓冲，不含逐帧变换。
    int width = 0, height = 0;
    int instances = 0, lights = 0, sun_maps = 0, local_faces = 0;
    RenderMode mode = RenderMode::Lit;
    double cpu_ms = 0.0;
    double gpu_ms = -1.0;
    double pass_ms[static_cast<int>(RenderPass::Count)] = {};
};

class CEC_CORE_API Rasterizer {
public:
    Rasterizer();
    ~Rasterizer();
    Rasterizer(const Rasterizer&) = delete;
    Rasterizer& operator=(const Rasterizer&) = delete;
    // 复用外部 D3D11 设备/上下文（应在首次渲染前调用）；为空时回退到内部自建设备。
    void setSharedDevice(void* device, void* context);
    // 编辑器预览模式：使用轻量预览材质着色器（单目标、无阴影/地形前导），避免首次编译阻塞。
    void setMaterialPreviewMode(bool preview);
    // 预览自动画质：完整 PS_Mesh 管线可用时优先使用完整效果；缺失时先用轻量预览并后台编译，
    // 完成后下一帧自动升级为完整画质。
    void setMaterialAutoQuality(bool enabled);
    // 在共享设备上预先创建材质完整管线（从磁盘/内存缓存加载已编译字节码），不执行绘制。
    void prewarmMaterial(const MaterialAsset& material);
    void begin(FrameBuffer& fb, const ShadeEnv& env, const Mat4& view, const Mat4& projection);
    void end();

    // 在帧间重载场景与输出着色器；空路径恢复内置版本，失败保留原管线。
    bool reloadSceneShaders(const std::string& directory);

    // 太阳阴影预通道：先渲染投影物深度，随后 begin() 的主通道会采样该阴影图。
    bool beginShadow(const ShadeEnv& env);
    // 近景太阳阴影级联预通道（跟随相机焦点，高分辨率覆盖观察区域，与远景级联平滑融合）。
    bool beginNearShadow(const ShadeEnv& env);
    // 地面太阳阴影预通道：以地表焦点为中心，extent 为地面覆盖范围的半边长。
    bool beginGroundShadow(const ShadeEnv& env, const Vec3& center, float extent);
    // 局部光源阴影预通道：light_index 为 env.lights 下标，shadow_slot 为阴影槽位，face 为点光源立方体面（其他类型传 0）。
    bool beginLocalShadow(const ShadeEnv& env, int light_index, int shadow_slot, int face);
    void drawShadowMesh(const Mesh& mesh);
    void drawShadowMesh(const Mesh& mesh, const MaterialSlot& slot);
    void drawShadowInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances);
    void endShadow();

    // GPU 后端是否可用。
    bool usingGpu() const { return gpu_ready_; }
    bool copyGpuCanvasTo(unsigned char* surface, int surface_w, int surface_h, int offset_x, int offset_y) const;

    void drawMesh(const Mesh& world_mesh, const Material& material);
    // 实例化绘制：基础网格只常驻一份 GPU 顶点缓冲，每个实例只上传变换/颜色参数，
    // 相同图元的多个物体一次 DrawInstanced 提交，避免逐物体 CPU 变换顶点与重复上传。
    void drawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances);
    // depth_bias: 视空间深度偏移（正值更靠前），用于贴地线/覆盖层避免被地表细节切碎。
    void drawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha = 1.0f, bool depth_test = true,
                  float offset_x = 0.0f, float offset_y = 0.0f, float depth_bias = 0.0f, int width_px = 1);
    // 屏幕空间等宽折线：宽度按像素恒定，适合画贴合地表的轮廓/边界。
    void drawPolyline(const std::vector<Vec3>& points, bool closed, const Vec3& color, float alpha, int width_px,
                      float depth_bias = 0.0f);
    void drawCircleXZ(const Vec3& center, float radius, const Vec3& color, float alpha = 1.0f, int segments = 48,
                      int width_px = 1);
    void drawAabbWire(const Aabb& box, const Vec3& color, float alpha = 1.0f, int width_px = 1);

    // view_distance 为像素的视空间深度（用于雾），<=0 时退化为按欧氏距离计算。
    Vec3 shade(const Vec3& world_pos, const Vec3& normal, const Vec3& albedo, const Material& material,
               float view_distance = 0.0f) const;

private:
    friend class SceneRenderer;
    ShadowManager& shadowManager();
    void prepareOutput(const RenderOutput& output, unsigned long long scene_generation);
    void outputInfo(GraphicsSettings& effective, bool& direct, int& width, int& height) const;
    void beginProfile(bool enabled);
    void markPass(RenderPass pass);
    RenderProfile finishProfile(const RenderProfile& info);

    struct ClipVertex {
        Vec4 clip;
        Vec3 world_pos;
        Vec3 world_normal;
        Vec3 color;
    };

    // 裁剪完成的三角形：光栅阶段按屏幕水平条带并行，互不重叠地写自己的像素行。
    struct QueuedTriangle {
        ClipVertex v[3];
        int y_min = 0;
        int y_max = 0;
    };

    ClipVertex makeClipVertex(const Vec3& p, const Vec3& n, const Vec3& c) const;
    bool projectToScreen(const Vec3& world, float* out_x, float* out_y) const;
    // 裁剪并登记三角形；out 可以是共享队列，也可以是某个线程的私有队列（并行裁剪用）。
    void clipTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                      std::vector<QueuedTriangle>& out);
    void queueTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                       std::vector<QueuedTriangle>& out);
    void rasterizeTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c, const Material& material,
                           int band_y0 = -1, int band_y1 = -1);
    void writePixel(int x, int y, float depth, const Vec3& color, const Material& material);

    FrameBuffer* fb_ = nullptr;
    ShadeEnv env_;
    Vec3 sun_to_light_ = Vec3(0.0f, 1.0f, 0.0f);
    Mat4 view_;
    Mat4 projection_;
    Mat4 view_projection_;
    std::vector<QueuedTriangle> queue_;
    std::vector<std::vector<QueuedTriangle>> thread_queues_;  // 并行裁剪时各线程的私有队列

    // GPU 后端（D3D11）：定义放在 .cpp 里，这里只前置声明，避免头文件互相包含
    // GPU 后端的实现放在 RasterizerGpu.cpp（那里才看得到完整类型），这里只留转发声明
    struct GpuBackend;
    bool gpuBegin(int width, int height, const ShadeEnv& env, const Mat4& view, const Mat4& projection);
    void gpuDrawMesh(const Mesh& mesh, const Material& material);
    void gpuDrawInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances);
    void gpuDrawLine(const Vec3& a, const Vec3& b, const Vec3& color, float alpha, bool depth_test, float offset_x,
                     float offset_y);
    void gpuEnd();
    bool gpuBeginShadow(const ShadeEnv& env);
    bool gpuBeginNearShadow(const ShadeEnv& env);
    bool gpuBeginLocalShadow(const ShadeEnv& env, int light_index, int shadow_slot, int face);
    void gpuDrawShadowMesh(const Mesh& mesh);
    void gpuDrawShadowInstancedMesh(const Mesh& base_mesh, const std::vector<MeshInstance>& instances);
    void gpuEndShadow();
    std::unique_ptr<GpuBackend> gpu_;
    bool gpu_ready_ = false;
    std::vector<unsigned char> gpu_canvas_;  // GPU 画完回读出来的画布（BGRA）
    int gpu_w_ = 0;
    int gpu_h_ = 0;
};

}  // namespace core
}  // namespace cec
