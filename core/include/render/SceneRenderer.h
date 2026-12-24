#pragma once

#include <functional>

#include "render/Camera.h"
#include "render/Rasterizer.h"

namespace cec {
namespace core {

class World;
class Actor;
class MaterialLibrary;

struct RenderView {
    const OrbitCamera& camera;
    Rasterizer& rasterizer;
    FrameBuffer& frame;
    Vec3 terrain_focus;
    RenderOutput output = {};
};

struct RenderSettings {
    GraphicsSettings graphics;
    RenderMode mode = RenderMode::Lit;
    int debug_light = -1;
    int effect_view = 0;  // 0 正常，1 遮蔽，2 接触，3 对数线性亮度，4 间接光，5 运动
    bool profile = false;
    bool force_shadow_redraw = false;
    MeshShadowMode mesh_shadows = MeshShadowMode::Compatible;
    bool regions = true;
    int highlight_region = 0;
    const MaterialLibrary* materials = nullptr;
    std::function<void(const Actor&, MeshInstance&)> style_instance;
    std::function<void()> draw_terrain_overlay;
    std::function<void()> draw_overlay;
};

struct SceneRenderResult {
    ShadowStats shadows;
    RenderProfile profile;
    GraphicsSettings effective;
    bool direct = false;
    int render_width = 0, render_height = 0;
    float region_band_width = 0.0f;
    float near_extent = 0.0f;
    float ground_extent = 0.0f;
    bool global_shadow = false;
    bool near_shadow = false;
    bool ground_shadow = false;
    int local_shadow_faces = 0;
    int instances = 0;
};

class CEC_CORE_API SceneRenderer {
public:
    // 绘制一帧场景。世界更新和最终窗口呈现由调用方负责。
    static SceneRenderResult render(World& world, const RenderView& view, const RenderSettings& settings);
};

}  // namespace core
}  // namespace cec
