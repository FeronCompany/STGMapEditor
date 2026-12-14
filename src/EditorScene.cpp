#include "EditorApp.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "cec/core/Log.h"

namespace cec {
namespace editor {

void EditorApp::renderScene() {
    if (canvas_.w <= 0 || canvas_.h <= 0) return;

    world_.terrain().rebuildIfDirty();
    world_.regions().rebuildIfDirty(world_.terrain());

    frame_.fillSkyGradient(world_.skyZenith(), world_.skyHorizon(), world_.skyGround());

    core::ShadeEnv env = world_.makeShadeEnv(camera_.position());

    // 行政区着色：拉近时只在边界带内着色（越靠边界越浓），拉远时过渡为整块实色。
    // 带宽度按相机距离缩放，屏幕上看到的宽度大致恒定。
    if (show_regions_) {
        // 只用一个连续变化的「边界带宽度」控制浓淡：拉近变窄、拉远变宽直到铺满整个区块。
        // 之前是「带状 / 整块」两套结果之间做插值，缩放时会突然从蒙版跳到透明；
        // 现在两端用同一个公式，只是带宽不同，过渡是连续的。
        // 主判据是轨道半径（它决定了屏幕上能装下多少地形），但轨道半径会被别的机制改写：
        // 相机贴近地面时 clampCamera() 会不断抬高焦点，此时半径可能还很大、而视点已经贴地了。
        // 所以再加一条兜底：只要「离地高度」明显小于轨道半径，就按离地高度算，
        // 保证「真的贴近地面了」一定能看到腹地变透明。
        const core::Vec3 eye = camera_.position();
        const float altitude = std::max(1.0f, eye.y - world_.terrain().worldHeight(eye.x, eye.z));
        float dist = camera_.distance;
        const float altitude_close = 200.0f;
        const float altitude_w = core::clampf((altitude_close - altitude) / 10.0f, 0.0f, 1.0f);
        if (altitude_w > 0.0f) dist = core::lerpf(dist, std::min(dist, altitude), altitude_w);

        const float zoom = core::smoothstepf((dist - 170.0f) / 300.0f);  // 170m 以内纯带状，470m 以外近似整块
        const float band_near = core::clampf(dist * 0.20f, 8.0f, 90.0f);
        env.overlay.band_width = core::lerpf(band_near, 340.0f, zoom);
        region_band_width_ = env.overlay.band_width;
        env.overlay.far_blend = 0.0f;  // 不再需要「整块直接置 1」的硬切换
        env.overlay.strength = 0.92f;  // 边界处浓到与 2m 色带一致，接缝无色差
    } else {
        env.overlay.strength = 0.0f;
    }

    rasterizer_.begin(frame_, env, camera_.view(), camera_.projection());

    // 先画地形再画底平面：底平面几乎覆盖全屏，后画时绝大部分像素会被早深测直接刷掉，
    // 省掉一整屏着色（软光栅里这一项能省 10 ms 以上）。
    // 地形不参与高光：省掉每像素一次 pow。
    {
        core::Material mat;
        mat.use_vertex_color = true;
        mat.specular = 0.0f;
        mat.ground_overlay = true;   // 行政区着色层在地形着色阶段完成，没有独立几何
        mat.double_sided = false;    // 地形单面：背面剔除掉一半无效光栅化
        rasterizer_.drawMesh(world_.terrain().renderMesh(), mat);
    }

    // 不再画「底平面」：它的直边在任何尺寸下都会在地平线附近留一条硬边，
    // 而天空渐变下半段本来就是地面色，已经起到接地的观感，还省掉一整屏扫描。

    // Sculpt grid (helps reading the height field while editing).
    if (show_contours_) {
        const core::Terrain& terrain = world_.terrain();
        const float step = terrain.cellSize() * 8.0f;
        const core::Vec3 grid_color(0.0f, 0.0f, 0.0f);
        float ox = -terrain.sizeX() * 0.5f;
        float oz = -terrain.sizeZ() * 0.5f;
        for (float x = 0.0f; x <= terrain.sizeX() + 0.1f; x += step) {
            core::Vec3 prev(0.0f);
            for (float z = 0.0f; z <= terrain.sizeZ() + 0.1f; z += terrain.cellSize() * 4.0f) {
                core::Vec3 p(ox + x, terrain.worldHeight(ox + x, oz + z) + 0.25f, oz + z);
                if (z > 0.0f) rasterizer_.drawLine(prev, p, grid_color, 0.18f);
                prev = p;
            }
        }
        for (float z = 0.0f; z <= terrain.sizeZ() + 0.1f; z += step) {
            core::Vec3 prev(0.0f);
            for (float x = 0.0f; x <= terrain.sizeX() + 0.1f; x += terrain.cellSize() * 4.0f) {
                core::Vec3 p(ox + x, terrain.worldHeight(ox + x, oz + z) + 0.25f, oz + z);
                if (x > 0.0f) rasterizer_.drawLine(prev, p, grid_color, 0.18f);
                prev = p;
            }
        }
    }

    // Placed primitives.
    for (const core::SceneObject& obj : world_.objects()) {

        core::Mesh mesh = world_.objectMesh(obj);
        core::Material mat;
        mat.albedo = core::decodeColor(obj.color);
        mat.specular = 0.35f;
        mat.shininess = 42.0f;
        rasterizer_.drawMesh(mesh, mat);
    }

    // Administrative region overlay.
    // 地面色块由「地形着色阶段逐像素采样覆盖图」完成（见 mat.ground_overlay），
    // 这里只画贴合地表的边界光带。
    if (show_regions_) {
        // 边界：2 m 宽、与区块同色的贴地光带（几何随地形起伏，不是竖直的墙）。
        // 色带走正常光照（带地形法线），和覆盖层蒙版用的是同一套着色，
        // 因此边界处两者的颜色能接上，不会出现「蒙版一圈、边线另一圈」的色差。
        core::Material border_mat;
        border_mat.use_vertex_color = true;
        border_mat.alpha = 0.95f;
        border_mat.specular = 0.0f;
        border_mat.depth_bias = 1.2f;  // 与地表近乎共面，压一点深度避免闪烁/杂点
        rasterizer_.drawMesh(world_.regions().borderMesh(), border_mat);
    }

    drawSelectionGizmo();
    drawTransformGizmo();
    if (show_light_gizmos_) drawLightGizmos();
    drawBrushRing();

    rasterizer_.end();

    // GPU 后端：画布已是显卡光栅好的 BGRA（天然带亚像素精度），直接贴进窗口表面；
    // 只有回退到 CPU 软光栅时才需要 FXAA + 色调映射输出。
    if (!rasterizer_.copyGpuCanvasTo(window_.surface(), window_.width(), window_.height(), canvas_.x, canvas_.y)) {
        if (show_antialias_) frame_.applyAntiAlias();
        frame_.resolveToBgra(window_.surface(), window_.width(), window_.height(), canvas_.x, canvas_.y);
    }
}

void EditorApp::drawBrushRing() {
    if (!hover_valid_) return;
    // 物体工具未选择放置类型时只做选中/拖动，不画放置范围圈。
    if (tool_ == ToolMode::Object && !place_enabled_) return;

    core::Vec3 color(1.0f, 1.0f, 1.0f);
    if (tool_ == ToolMode::Region) {
        const core::RegionInfo* info = world_.regions().find(active_region_id_);
        if (info) color = info->color;
    } else if (tool_ == ToolMode::Object) {
        color = core::Vec3(1.0f, 0.85f, 0.35f);
    } else if (tool_ == ToolMode::Light) {
        color = core::Vec3(1.0f, 0.72f, 0.42f);
    }

    const core::Terrain& terrain = world_.terrain();
    const int segments = 72;
    float radius = (tool_ == ToolMode::Object) ? std::max(1.5f, place_size_ * 0.5f) : brush_radius_;

    for (int ring = 0; ring < 2; ++ring) {
        float r = (ring == 0) ? radius : radius * 0.25f;
        core::Vec3 prev(0.0f);
        for (int i = 0; i <= segments; ++i) {
            float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
            float wx = hover_point_.x + std::cos(angle) * r;
            float wz = hover_point_.z + std::sin(angle) * r;
            core::Vec3 p(wx, terrain.worldHeight(wx, wz) + 0.35f, wz);
            if (i > 0) rasterizer_.drawLine(prev, p, color, ring == 0 ? 0.95f : 0.55f);
            prev = p;
        }
    }
}

void EditorApp::drawSelectionGizmo() {
    if (selected_object_id_ == 0) return;
    core::SceneObject* obj = world_.findObject(selected_object_id_);
    if (!obj) return;

    core::Aabb box = world_.objectBounds(*obj);
    rasterizer_.drawAabbWire(box, core::Vec3(1.0f, 0.78f, 0.22f), 0.95f);

    // Pivot cross.
    core::Vec3 center = (box.min + box.max) * 0.5f;
    float size = 2.0f;
    rasterizer_.drawLine(center - core::Vec3(size, 0.0f, 0.0f), center + core::Vec3(size, 0.0f, 0.0f),
                         core::Vec3(1.0f, 0.9f, 0.4f));
    rasterizer_.drawLine(center - core::Vec3(0.0f, 0.0f, size), center + core::Vec3(0.0f, 0.0f, size),
                         core::Vec3(1.0f, 0.9f, 0.4f));
}

void EditorApp::drawLightGizmos() {
    const auto& lights = world_.pointLights();
    for (size_t i = 0; i < lights.size(); ++i) {
        const core::PointLight& light = lights[i];
        bool selected = (static_cast<int>(i) == selected_light_ && tool_ == ToolMode::Light);
        float ground_y = world_.terrain().worldHeight(light.position.x, light.position.z);

        // Stem down to the terrain plus a ring marking the light height.
        rasterizer_.drawLine(core::Vec3(light.position.x, ground_y, light.position.z), light.position, light.color,
                             selected ? 0.95f : 0.70f);
        rasterizer_.drawCircleXZ(light.position, selected ? 6.5f : 5.0f, light.color, 0.95f, 32);

        // Influence footprint on the ground.
        rasterizer_.drawCircleXZ(core::Vec3(light.position.x, ground_y + 0.5f, light.position.z),
                                 light.radius * 0.5f, light.color, selected ? 0.55f : 0.30f, 64);

        // Billboard-ish cross so the light stays visible at any angle.
        float arm = selected ? 8.0f : 5.0f;
        rasterizer_.drawLine(light.position - core::Vec3(arm, 0.0f, 0.0f),
                             light.position + core::Vec3(arm, 0.0f, 0.0f), light.color, 0.9f);
        rasterizer_.drawLine(light.position - core::Vec3(0.0f, 0.0f, arm),
                             light.position + core::Vec3(0.0f, 0.0f, arm), light.color, 0.9f);
        rasterizer_.drawLine(light.position, light.position + core::Vec3(0.0f, arm * 3.0f, 0.0f),
                             core::Vec3(1.0f, 0.9f, 0.55f), 0.85f);
    }

    // Sun direction arrow above the map centre.
    core::Vec3 to_sun = core::normalize(world_.sun().direction * -1.0f);
    core::Vec3 start = core::Vec3(0.0f, 90.0f, 0.0f) + to_sun * 60.0f;
    core::Vec3 end = start + to_sun * 34.0f;
    rasterizer_.drawLine(start, end, world_.sun().color, 0.95f);
    rasterizer_.drawCircleXZ(end, 6.0f, world_.sun().color, 0.85f, 24);
}

}  // namespace editor
}  // namespace cec
