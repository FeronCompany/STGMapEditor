#include "app/EditorApp.h"
#include "scene/ActorClasses.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "diagnostics/Log.h"
#include "render/SceneRenderer.h"
#include "scene/ColliderComponent.h"

namespace cec {
namespace editor {

namespace detail_editorscene {

// 为方向向量构造一组正交基（camera-independent，用于绘制圆锥/定向箭头）。
void lightBasis(const core::Vec3& dir, core::Vec3* out_right, core::Vec3* out_up) {
    const core::Vec3 up_hint =
        std::fabs(dir.y) > 0.95f ? core::Vec3(1.0f, 0.0f, 0.0f) : core::Vec3(0.0f, 1.0f, 0.0f);
    const core::Vec3 right = core::normalize(core::cross(dir, up_hint));
    if (out_right) *out_right = right;
    if (out_up) *out_up = core::normalize(core::cross(right, dir));
}

// 以光源位置为球心的范围球线框（三组相互垂直的大圆），用于点光源与定向光源的范围标识。
void drawRangeSphereWire(core::Rasterizer& rasterizer, const core::Vec3& origin, float radius,
                         const core::Vec3& color, float alpha, int width_px) {
    const int segments = 48;
    for (int plane = 0; plane < 3; ++plane) {
        std::vector<core::Vec3> points;
        points.reserve(static_cast<size_t>(segments));
        for (int k = 0; k < segments; ++k) {
            const float angle = 6.2831853f * static_cast<float>(k) / static_cast<float>(segments);
            const float c = std::cos(angle) * radius;
            const float s = std::sin(angle) * radius;
            if (plane == 0) points.push_back(origin + core::Vec3(c, 0.0f, s));
            else if (plane == 1) points.push_back(origin + core::Vec3(c, s, 0.0f));
            else points.push_back(origin + core::Vec3(0.0f, c, s));
        }
        rasterizer.drawPolyline(points, true, color, alpha, width_px, 0.0f);
    }
}

// 定向光源范围标识：沿照射方向拉伸的胶囊体线框（圆柱 + 两端半球盖）。
void drawCapsuleWire(core::Rasterizer& rasterizer, const core::Vec3& origin, const core::Vec3& dir,
                     const core::Vec3& right, const core::Vec3& up, float length, float cap_radius,
                     const core::Vec3& color, float alpha, int width_px) {
    const core::Vec3 a = origin;
    const core::Vec3 b = origin + dir * length;
    const int ring_segments = 32;
    for (int cap = 0; cap < 2; ++cap) {
        const core::Vec3 c = cap == 0 ? a : b;
        std::vector<core::Vec3> ring;
        ring.reserve(static_cast<size_t>(ring_segments));
        for (int k = 0; k < ring_segments; ++k) {
            const float angle = 6.2831853f * static_cast<float>(k) / static_cast<float>(ring_segments);
            ring.push_back(c + (right * std::cos(angle) + up * std::sin(angle)) * cap_radius);
        }
        rasterizer.drawPolyline(ring, true, color, alpha, width_px, 0.0f);
    }
    for (int k = 0; k < 4; ++k) {
        const float angle = 1.5707963f * static_cast<float>(k);
        const core::Vec3 radial = right * std::cos(angle) + up * std::sin(angle);
        rasterizer.drawLine(a + radial * cap_radius, b + radial * cap_radius, color, alpha, true, 0.0f, 0.0f, 0.0f,
                            width_px);
    }
    const int arc_segments = 12;
    for (int cap = 0; cap < 2; ++cap) {
        const core::Vec3 c = cap == 0 ? a : b;
        const core::Vec3 axis = cap == 0 ? dir * -1.0f : dir;
        for (int plane = 0; plane < 2; ++plane) {
            const core::Vec3 radial_axis = plane == 0 ? right : up;
            std::vector<core::Vec3> arc;
            arc.reserve(static_cast<size_t>(arc_segments + 1));
            for (int k = 0; k <= arc_segments; ++k) {
                const float t = 1.5707963f * static_cast<float>(k) / static_cast<float>(arc_segments);
                arc.push_back(c + axis * (cap_radius * std::sin(t)) + radial_axis * (cap_radius * std::cos(t)));
            }
            rasterizer.drawPolyline(arc, false, color, alpha, width_px, 0.0f);
        }
    }
}

// 按光源类型绘制范围可视化：点光源为三组大圆，圆锥光源为锥体线框，定向光源为胶囊体加平行箭头。
void drawLightScopeWire(core::Rasterizer& rasterizer, const core::Light& light, const core::Vec3& color, float alpha,
                        int width_px) {
    const core::Vec3 origin = light.position;
    const float radius = std::max(1.0f, light.radius);
    if (light.type == core::LightType::Point) {
        drawRangeSphereWire(rasterizer, origin, radius, color, alpha, width_px);
        return;
    }

    core::Vec3 dir = light.direction;
    const float dir_len = core::length(dir);
    dir = dir_len > 1e-5f ? dir * (1.0f / dir_len) : core::Vec3(0.0f, -1.0f, 0.0f);
    core::Vec3 right(1.0f, 0.0f, 0.0f), up(0.0f, 1.0f, 0.0f);
    lightBasis(dir, &right, &up);

    if (light.type == core::LightType::Spot) {
        const float half = core::clampf(light.cone_angle, 1.0f, 89.0f) * core::kDegToRad;
        const int segments = 32;
        std::vector<core::Vec3> boundary;
        boundary.reserve(static_cast<size_t>(segments));
        for (int k = 0; k < segments; ++k) {
            const float angle = 6.2831853f * static_cast<float>(k) / static_cast<float>(segments);
            const core::Vec3 radial = right * std::cos(angle) + up * std::sin(angle);
            const core::Vec3 ray_dir = dir * std::cos(half) + radial * std::sin(half);
            boundary.push_back(origin + ray_dir * radius);
        }
        rasterizer.drawPolyline(boundary, true, color, alpha, width_px, 0.0f);
        for (int k = 0; k < 8; ++k) {
            rasterizer.drawLine(origin, boundary[static_cast<size_t>(k * segments / 8)], color, alpha, true, 0.0f,
                                0.0f, 0.0f, width_px);
        }
        rasterizer.drawLine(origin, origin + dir * radius, color, alpha * 0.8f, true, 0.0f, 0.0f, 0.0f, width_px);
        return;
    }

    const float cap_radius = core::directionalLightCapRadius(radius);
    const float axis_len = std::max(0.0f, radius - cap_radius);
    drawCapsuleWire(rasterizer, origin, dir, right, up, axis_len, cap_radius, color, alpha * 0.8f, width_px);
    const float arrow_len = std::max(8.0f, std::min(radius, 120.0f) * 0.55f);
    const float spread = std::max(2.0f, radius * 0.12f);
    const core::Vec3 offsets[3] = {core::Vec3(0.0f), right * spread, up * spread};
    for (int i = 0; i < 3; ++i) {
        const core::Vec3 start = origin + offsets[i] - dir * (arrow_len * 0.2f);
        const core::Vec3 tip = start + dir * arrow_len;
        rasterizer.drawLine(start, tip, color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
        const core::Vec3 back = tip - dir * (arrow_len * 0.25f);
        rasterizer.drawLine(tip, back + right * (arrow_len * 0.14f), color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
        rasterizer.drawLine(tip, back - right * (arrow_len * 0.14f), color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
    }
}

// 绘制随物体一起旋转的定向包围盒（局部 AABB 经旋转/缩放/平移后的 12 条棱边）。
void drawObjectWireBox(core::Rasterizer& rasterizer, const core::World& world, const core::Actor& obj,
                       const core::Vec3& color, float alpha, int width_px) {
    const core::Component* root = obj.rootComponent();
    const core::StaticMeshComponent* mesh_component = dynamic_cast<const core::StaticMeshComponent*>(root);
    if (!mesh_component) mesh_component = obj.getComponent<core::StaticMeshComponent>();
    core::Aabb local;
    core::Vec3 corner_scale = obj.scale();
    if (mesh_component) {
        local = world.primitive(mesh_component->mesh()).bounds();
    } else {
        const core::ColliderComponent* collider = dynamic_cast<const core::ColliderComponent*>(root);
        if (!collider) collider = obj.getComponent<core::ColliderComponent>();
        if (!collider) return;
        const core::ColliderShape& shape = const_cast<core::ColliderComponent*>(collider)->ensureShape(obj.scale());
        local = shape.local_bounds;
        corner_scale = core::Vec3(1.0f);
    }
    const core::Vec3 position = obj.position();
    const core::Vec3 rotation = obj.rotation();
    const core::Mat4 rot = core::Mat4::rotationEuler(rotation);
    core::Vec3 c[8];
    for (int i = 0; i < 8; ++i) {
        const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                           ((i & 4) ? local.max.z : local.min.z));
        const core::Vec3 scaled(p.x * corner_scale.x, p.y * corner_scale.y, p.z * corner_scale.z);
        c[i] = rot.transformVector(scaled) + position;
    }
    // 顶点按 (x,y,z) 位序排列：只连接仅有一位不同的顶点，组成完整长方体。
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7},
                                     {0, 2}, {1, 3}, {4, 6}, {5, 7},
                                     {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (int i = 0; i < 12; ++i) {
        rasterizer.drawLine(c[edges[i][0]], c[edges[i][1]], color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
    }
}

// 绘制 Actor 上所有碰撞体组件的局部包围盒线框（世界坐标）。
void drawColliderWireBox(core::Rasterizer& rasterizer, const core::Actor& obj, const core::Vec3& color,
                         float alpha, int width_px) {
    const core::Mat4 rot = core::Mat4::rotationEuler(obj.rotation());
    const core::Vec3 position = obj.position();
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7},
                                     {0, 2}, {1, 3}, {4, 6}, {5, 7},
                                     {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const std::shared_ptr<core::Component>& component : obj.components()) {
        const core::ColliderComponent* collider =
            component ? dynamic_cast<const core::ColliderComponent*>(component.get()) : nullptr;
        if (!collider) continue;
        const core::ColliderShape& shape = const_cast<core::ColliderComponent*>(collider)->ensureShape(obj.scale());
        const core::Aabb& local = shape.local_bounds;
        core::Vec3 c[8];
        for (int i = 0; i < 8; ++i) {
            const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                               ((i & 4) ? local.max.z : local.min.z));
            c[i] = rot.transformVector(p) + position;
        }
        for (int i = 0; i < 12; ++i) {
            rasterizer.drawLine(c[edges[i][0]], c[edges[i][1]], color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
        }
    }
}

}  // namespace detail_editorscene
using namespace detail_editorscene;

void EditorApp::renderScene() {
    if (canvas_.w <= 0 || canvas_.h <= 0) return;

    core::RenderSettings settings;
    settings.mode = static_cast<core::RenderMode>(render_mode_);
    settings.profile = show_render_stats_;
    settings.debug_light = selected_light_ >= 0 ? selected_light_ : 0;
    settings.effect_view = effect_view_;
    const bool lit = settings.mode == core::RenderMode::Lit;
    settings.regions = lit && show_regions_;
    settings.highlight_region = lit ? hover_region_id_ : 0;
    if (lit && hover_object_id_ != 0) {
        settings.style_instance = [this](const core::Actor& actor, core::MeshInstance& inst) {
            if (actor.id() != hover_object_id_) return;
            const core::Vec3 base = inst.albedo;
            inst.albedo = core::Vec3(std::min(1.0f, base.x * 1.55f + 0.18f),
                                     std::min(1.0f, base.y * 1.55f + 0.14f),
                                     std::min(1.0f, base.z * 1.55f + 0.05f));
            inst.specular = 0.85f;
            inst.shininess = 64.0f;
        };
    }
    if (lit) {
        settings.draw_terrain_overlay = [this]() { drawTerrainGrid(); };
        settings.draw_overlay = [this]() { drawSceneOverlay(); };
    }
    const core::Vec3 focus = world_.hasSun() ? camera_.terrainFocus(world_.terrain()) : camera_.target;
    settings.graphics = effectiveGraphics();
    settings.effect_view = effect_view_;
    settings.materials = &materials_;
    const core::RenderOutput output{ui_.usingGpu() ? window_.backbufferView() : nullptr, canvas_.x, canvas_.y};
    const core::RenderView view{camera_, rasterizer_, frame_, focus, output};
    render_result_ = core::SceneRenderer::render(world_, view, settings);
    region_band_width_ = render_result_.region_band_width;
    if (render_result_.direct) return;
    if (!rasterizer_.copyGpuCanvasTo(window_.surface(), window_.width(), window_.height(), canvas_.x, canvas_.y)) {
        if (render_result_.effective.aa != core::AntiAliasing::Off) frame_.applyAntiAlias();
        frame_.resolveToBgra(window_.surface(), window_.width(), window_.height(), canvas_.x, canvas_.y);
    }
}

void EditorApp::drawTerrainGrid() {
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

}

void EditorApp::drawSceneOverlay() {
    if (hover_object_id_ != 0 && hover_object_id_ != selected_object_id_) {
        const core::Actor* hovered = world_.findActor(hover_object_id_);
        if (hovered && hovered->getComponent<core::StaticMeshComponent>()) {
            drawObjectWireBox(rasterizer_, world_, *hovered, core::Vec3(1.0f, 0.86f, 0.40f), 0.80f, 2);
        }
    }

    // 悬停高亮：高亮行政区轮廓加一圈更亮更粗的光边，配合地表提亮形成明确反馈。
    if (show_regions_ && hover_region_id_ > 0) {
        const core::RegionInfo* info = world_.regions().find(hover_region_id_);
        if (info && info->visible) {
            const core::Terrain& terrain = world_.terrain();
            const core::Vec3 glow(std::min(1.0f, info->color.x * 1.10f + 0.30f),
                                  std::min(1.0f, info->color.y * 1.10f + 0.30f),
                                  std::min(1.0f, info->color.z * 1.10f + 0.30f));
            for (const core::RegionMap::BorderLoop& loop : world_.regions().borderLoops()) {
                if (loop.region_id != hover_region_id_ || loop.points.size() < 2) continue;
                std::vector<core::Vec3> lifted;
                lifted.reserve(loop.points.size());
                for (const core::Vec3& p : loop.points) {
                    lifted.push_back(core::Vec3(p.x, terrain.worldHeight(p.x, p.z) + 0.85f, p.z));
                }
                rasterizer_.drawPolyline(lifted, loop.closed, glow, 0.32f, 8, 2.4f);
                rasterizer_.drawPolyline(lifted, loop.closed, glow, 0.95f, 3, 2.4f);
            }
        }
    }

    // 碰撞体积（空气墙）编辑态始终以青色线框显示（不论是否选中）；"碰撞体"选项开启时
    // 额外显示其它 Actor 的碰撞体线框（绿色）。
    for (const std::shared_ptr<core::Actor>& actor : world_.actors()) {
        if (!actor) continue;
        const core::Component* root = actor->rootComponent();
        const bool root_is_collider = dynamic_cast<const core::ColliderComponent*>(root) != nullptr &&
                                      dynamic_cast<const core::StaticMeshComponent*>(root) == nullptr;
        if (root_is_collider) {
            drawObjectWireBox(rasterizer_, world_, *actor, core::Vec3(0.25f, 0.85f, 0.95f), 0.72f, 2);
        } else if (show_colliders_ && actor->getComponent<core::ColliderComponent>() != nullptr) {
            drawColliderWireBox(rasterizer_, *actor, core::Vec3(0.35f, 0.95f, 0.55f), 0.65f, 2);
        }
    }
    // 物体轮廓线：显示所有网格体 Actor 的包围框。
    if (show_object_outlines_) {
        for (const std::shared_ptr<core::Actor>& actor : world_.actors()) {
            if (!actor || actor->getComponent<core::StaticMeshComponent>() == nullptr) continue;
            drawObjectWireBox(rasterizer_, world_, *actor, core::Vec3(0.78f, 0.88f, 1.0f), 0.50f, 1);
        }
    }

    drawPlacementGhost();
    drawSelectionGizmo();
    if (show_light_gizmos_) drawLightGizmos();
    if (world_.sky().enabled) drawSkyIcon();
    drawBrushRing();
    drawTransformGizmo();  // 变换 gizmo 最后绘制并关闭深度测试，始终压在最上层
}

void EditorApp::renderPlayScene() {
    const int pw = play_window_.width();
    const int ph = play_window_.height();
    if (pw <= 0 || ph <= 0) return;

    core::RenderSettings settings;
    settings.regions = show_regions_;
    settings.profile = show_render_stats_;
    settings.materials = &materials_;
    const core::Vec3 focus = world_.hasSun() ? play_camera_.terrainFocus(world_.terrain()) : play_camera_.target;
    settings.graphics = effectiveGraphics();
    settings.effect_view = effect_view_;
    const core::RenderOutput output{play_ui_.usingGpu() ? play_window_.backbufferView() : nullptr};
    const core::RenderView view{play_camera_, play_rasterizer_, play_frame_, focus, output};
    play_render_result_ = core::SceneRenderer::render(world_, view, settings);

    if (!play_render_result_.direct && !play_rasterizer_.copyGpuCanvasTo(play_window_.surface(), pw, ph, 0, 0)) {
        if (play_render_result_.effective.aa != core::AntiAliasing::Off) play_frame_.applyAntiAlias();
        play_frame_.resolveToBgra(play_window_.surface(), pw, ph, 0, 0);
    }
    if (play_ui_.usingGpu() || !screen_logs_.empty()) {
        play_ui_.setStyle(&theme::palette());
        play_ui_.beginFrame(play_window_.surface(), pw, ph, play_input_, play_window_.deviceContext());
        int log_y = 12;
        for (const ScreenLogEntry& entry : screen_logs_) {
            const Rgba color = screenLogColor(entry.level);
            const int text_w = play_ui_.textWidth(entry.text.c_str(), 14);
            play_ui_.fill(12, log_y, text_w + 24, 26, theme::palette().canvas_badge_bg);
            play_ui_.fill(12, log_y, 3, 26, color);
            play_ui_.text(24, log_y + 4, entry.text.c_str(), color, 14);
            log_y += 28;
        }
        play_ui_.endFrame();
    }
}

void EditorApp::drawBrushRing() {
    if (!hover_valid_) return;
    // 物体工具未选择放置类型时只做选中/拖动，不画放置范围圈。
    if (tool_ == ToolMode::Object && !place_enabled_) return;
    if (tool_ == ToolMode::Object && object_category_ == ObjectCategory::Light) return;

    core::Vec3 color(1.0f, 1.0f, 1.0f);
    if (tool_ == ToolMode::Region) {
        const core::RegionInfo* info = world_.regions().find(active_region_id_);
        if (info) color = info->color;
    } else if (tool_ == ToolMode::Object) {
        color = core::Vec3(1.0f, 0.85f, 0.35f);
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
            if (i > 0) {
                rasterizer_.drawLine(prev, p, color, ring == 0 ? 0.95f : 0.55f, true, 0.0f, 0.0f, 0.0f,
                                     ring == 0 ? 3 : 2);
            }
            prev = p;
        }
    }
}

core::Vec3 EditorApp::lightPlacementPosition() const {
    return hover_point_ + core::Vec3(0.0f, 12.0f, 0.0f);
}

void EditorApp::drawPlacementGhost() {
    if (tool_ != ToolMode::Object || !place_enabled_ || !hover_valid_) return;
    if (!canvas_.contains(input_.mouse.x, input_.mouse.y)) return;
    if (dragging_object_ || dragging_light_ || gizmo_drag_axis_ >= 0) return;

    if (!place_custom_class_key_.empty()) {
        std::shared_ptr<core::Actor> ghost_actor = createActorForClass(place_custom_class_key_);
        if (!ghost_actor) ghost_actor = std::make_shared<core::Actor>();
        ghost_actor->setRotation(core::Vec3(0.0f, place_rotation_y_, 0.0f));
        const core::Aabb local = world_.objectBounds(*ghost_actor);
        ghost_actor->setPosition(hover_point_ + core::Vec3(0.0f, -local.min.y * ghost_actor->scale().y, 0.0f));
        core::Mesh ghost_mesh = world_.objectMesh(*ghost_actor);
        core::Material mat;
        mat.albedo = core::Vec3(0.45f, 0.82f, 1.0f);
        mat.alpha = 0.42f;
        mat.unlit = true;
        mat.specular = 0.0f;
        mat.double_sided = true;
        if (!ghost_mesh.empty()) {
            rasterizer_.drawMesh(ghost_mesh, mat);
        } else {
            const core::Vec3 extent(std::max(0.5f, local.max.x - local.min.x),
                                    std::max(0.5f, local.max.y - local.min.y),
                                    std::max(0.5f, local.max.z - local.min.z));
            const core::Mesh box = world_.primitive(core::PrimitiveKind::Cube)
                                       .transformed(ghost_actor->position(), ghost_actor->rotation(), extent);
            rasterizer_.drawMesh(box, mat);
        }
        const core::Vec3 forward = core::Mat4::rotationEuler(core::Vec3(0.0f, place_rotation_y_, 0.0f))
                                       .transformVector(core::Vec3(0.0f, 0.0f, 1.0f));
        const core::Terrain& terrain = world_.terrain();
        const float arrow_len = std::max(2.0f, local.max.z - local.min.z);
        const core::Vec3 base(hover_point_.x, terrain.worldHeight(hover_point_.x, hover_point_.z) + 0.45f,
                              hover_point_.z);
        const core::Vec3 tip_flat = base + forward * arrow_len;
        const core::Vec3 tip(tip_flat.x, terrain.worldHeight(tip_flat.x, tip_flat.z) + 0.45f, tip_flat.z);
        const core::Vec3 side = core::Vec3(-forward.z, 0.0f, forward.x);
        const core::Vec3 arrow_color(0.55f, 0.88f, 1.0f);
        rasterizer_.drawLine(base, tip, arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 3);
        const core::Vec3 head_a = tip - forward * (arrow_len * 0.25f) + side * (arrow_len * 0.15f);
        const core::Vec3 head_b = tip - forward * (arrow_len * 0.25f) - side * (arrow_len * 0.15f);
        rasterizer_.drawLine(tip,
                             core::Vec3(head_a.x, terrain.worldHeight(head_a.x, head_a.z) + 0.45f, head_a.z),
                             arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
        rasterizer_.drawLine(tip,
                             core::Vec3(head_b.x, terrain.worldHeight(head_b.x, head_b.z) + 0.45f, head_b.z),
                             arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
        return;
    }

    if (object_category_ == ObjectCategory::Light) {
        const core::Vec3 pos = lightPlacementPosition();
        const float dist = core::length(camera_.position() - pos);
        const float bulb = core::clampf(dist * 0.018f, 2.0f, 30.0f);
        core::Material mat;
        mat.albedo = core::Vec3(1.25f, 1.25f, 1.25f);
        mat.alpha = 0.55f;
        mat.unlit = true;
        mat.specular = 0.0f;
        mat.double_sided = true;
        const core::Mesh globe = world_.primitive(core::PrimitiveKind::Sphere)
                                     .transformed(pos, core::Vec3(0.0f), core::Vec3(bulb));
        rasterizer_.drawMesh(globe, mat);
        const core::Mesh base = world_.primitive(core::PrimitiveKind::Cylinder)
                                    .transformed(pos - core::Vec3(0.0f, bulb * 0.77f, 0.0f), core::Vec3(0.0f),
                                                 core::Vec3(bulb * 0.58f, bulb * 0.68f, bulb * 0.58f));
        rasterizer_.drawMesh(base, mat);

        core::Light preview = core::defaultLight(place_light_type_);
        preview.position = pos;
        const core::Vec3 white(1.0f, 1.0f, 1.0f);
        drawLightScopeWire(rasterizer_, preview, white, 0.20f, 1);
        const core::Terrain& terrain = world_.terrain();
        const core::Vec3 ground(hover_point_.x, terrain.worldHeight(hover_point_.x, hover_point_.z) + 0.35f,
                                hover_point_.z);
        rasterizer_.drawCircleXZ(ground, 2.5f, white, 0.85f, 24, 2);
        return;
    }

    const core::Vec3 ghost_pos = hover_point_ + core::Vec3(0.0f, place_size_ * 0.5f, 0.0f);
    const core::Vec3 ghost_rot(0.0f, place_rotation_y_, 0.0f);
    core::Mesh mesh;
    core::Vec3 ghost_color(0.45f, 0.82f, 1.0f);
    if (place_collision_volume_) {
        // 碰撞体积虚影：半透明青色盒，提示不可见碰撞区域。
        mesh = world_.primitive(core::PrimitiveKind::Cube).transformed(ghost_pos, ghost_rot, core::Vec3(place_size_));
        ghost_color = core::Vec3(0.25f, 0.85f, 0.95f);
    } else {
        core::Actor ghost;
        ghost.setPosition(ghost_pos);
        ghost.setRotation(ghost_rot);
        ghost.setScale(core::Vec3(place_size_));
        ghost.addComponent(std::make_shared<core::StaticMeshComponent>(place_kind_));
        mesh = world_.objectMesh(ghost);
    }
    core::Material mat;
    mat.albedo = ghost_color;
    mat.alpha = 0.42f;
    mat.unlit = true;
    mat.specular = 0.0f;
    mat.double_sided = true;
    rasterizer_.drawMesh(mesh, mat);

    // 朝向指示：从落点沿物体局部 +Z 方向画一根箭头，水平旋转时一目了然。
    const core::Terrain& terrain = world_.terrain();
    const core::Vec3 forward = core::Mat4::rotationEuler(core::Vec3(0.0f, place_rotation_y_, 0.0f))
                                   .transformVector(core::Vec3(0.0f, 0.0f, 1.0f));
    const float arrow_len = std::max(2.0f, place_size_ * 0.65f);
    const core::Vec3 base(hover_point_.x, terrain.worldHeight(hover_point_.x, hover_point_.z) + 0.45f,
                          hover_point_.z);
    const core::Vec3 tip_flat = base + forward * arrow_len;
    const core::Vec3 tip(tip_flat.x, terrain.worldHeight(tip_flat.x, tip_flat.z) + 0.45f, tip_flat.z);
    const core::Vec3 side = core::Vec3(-forward.z, 0.0f, forward.x);
    const core::Vec3 arrow_color(0.55f, 0.88f, 1.0f);
    rasterizer_.drawLine(base, tip, arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 3);
    const core::Vec3 head_a = tip - forward * (arrow_len * 0.25f) + side * (arrow_len * 0.15f);
    const core::Vec3 head_b = tip - forward * (arrow_len * 0.25f) - side * (arrow_len * 0.15f);
    rasterizer_.drawLine(tip, core::Vec3(head_a.x, terrain.worldHeight(head_a.x, head_a.z) + 0.45f, head_a.z),
                         arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
    rasterizer_.drawLine(tip, core::Vec3(head_b.x, terrain.worldHeight(head_b.x, head_b.z) + 0.45f, head_b.z),
                         arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
}

void EditorApp::drawSelectionGizmo() {
    if (selected_object_id_ == 0) return;
    core::Actor* obj = world_.findActor(selected_object_id_);
    if (!obj) return;

    // 选中框跟随物体旋转，而不是使用轴对齐的 AABB
    drawObjectWireBox(rasterizer_, world_, *obj, core::Vec3(1.0f, 0.78f, 0.22f), 0.95f, 2);

    // Pivot cross.
    core::Vec3 center = obj->position();
    float size = 2.0f;
    rasterizer_.drawLine(center - core::Vec3(size, 0.0f, 0.0f), center + core::Vec3(size, 0.0f, 0.0f),
                         core::Vec3(1.0f, 0.9f, 0.4f), 1.0f, true, 0.0f, 0.0f, 0.0f, 3);
    rasterizer_.drawLine(center - core::Vec3(0.0f, 0.0f, size), center + core::Vec3(0.0f, 0.0f, size),
                         core::Vec3(1.0f, 0.9f, 0.4f), 1.0f, true, 0.0f, 0.0f, 0.0f, 3);
}

void EditorApp::drawLightGizmos() {
    const auto& lights = world_.lights();

    // 光源本体：白色灯泡（白色发光球体 + 灯座），统一使用实例化绘制。
    if (!lights.empty()) {
        std::vector<core::MeshInstance> globes;
        std::vector<core::MeshInstance> bases;
        globes.reserve(lights.size());
        bases.reserve(lights.size());
        for (const core::Light& light : lights) {
            // 灯泡大小随相机距离缩放，保证拉远时依然清晰可见（类似引擎里的图标/公告板）。
            const float dist = core::length(camera_.position() - light.position);
            const float bulb = core::clampf(dist * 0.018f, 2.0f, 30.0f);
            core::MeshInstance globe;
            globe.position = light.position;
            globe.scale = core::Vec3(bulb);
            globe.albedo = core::Vec3(1.25f, 1.25f, 1.25f);
            globe.specular = 0.0f;
            globe.unlit = true;
            globes.push_back(globe);

            core::MeshInstance base;
            base.position = light.position - core::Vec3(0.0f, bulb * 0.77f, 0.0f);
            base.scale = core::Vec3(bulb * 0.58f, bulb * 0.68f, bulb * 0.58f);
            base.albedo = core::Vec3(1.0f, 1.0f, 1.0f);
            base.specular = 0.0f;
            base.unlit = true;
            bases.push_back(base);
        }
        rasterizer_.drawInstancedMesh(world_.primitive(core::PrimitiveKind::Sphere), globes);
        rasterizer_.drawInstancedMesh(world_.primitive(core::PrimitiveKind::Cylinder), bases);
    }

    // 范围辅助线：按类型绘制点光源大圆 / 圆锥锥体 / 定向范围球与平行箭头。
    for (size_t i = 0; i < lights.size(); ++i) {
        const core::Light& light = lights[i];
        const bool selected = (static_cast<int>(i) == selected_light_);
        const float alpha = selected ? 0.62f : 0.22f;
        const int width = selected ? 2 : 1;
        drawLightScopeWire(rasterizer_, light, core::Vec3(1.0f, 1.0f, 1.0f), alpha, width);
        if (selected && light.type != core::LightType::Point) {
            const float dir_len = core::length(light.direction);
            if (dir_len > 1e-5f) {
                const core::Vec3 handle =
                    light.position + light.direction * (lightDirectionHandleLength(light.position) / dir_len);
                rasterizer_.drawLine(light.position, handle, core::Vec3(0.45f, 0.88f, 1.0f), 0.85f, true, 0.0f, 0.0f,
                                     0.0f, 2);
            }
        }
    }

    // 太阳图标：仅作为太阳方向与位置的可视化标识，固定外观；太阳本体由天空渲染表现。
    // 未布置太阳时不显示太阳图标与方向手柄。
    if (world_.sun().enabled) {
        const core::Vec3 sun_center = sunIconCenter();
        const core::Vec3 sun_handle = sunDirectionHandleWorld();
        rasterizer_.drawLine(sun_center, sun_handle, core::Vec3(1.0f, 0.84f, 0.30f),
                             sun_direction_active_ ? 0.95f : 0.50f, true, 0.0f, 0.0f, 0.0f,
                             sun_direction_active_ ? 3 : 2);
        core::Vec3 cam_forward = camera_.target - camera_.position();
        if (core::length(cam_forward) > 1e-4f) {
            cam_forward = core::normalize(cam_forward);
            core::Vec3 cam_right = core::cross(cam_forward, core::Vec3(0.0f, 1.0f, 0.0f));
            if (core::length(cam_right) < 1e-4f) cam_right = core::Vec3(1.0f, 0.0f, 0.0f);
            else cam_right = core::normalize(cam_right);
            const core::Vec3 cam_up = core::normalize(core::cross(cam_right, cam_forward));

            core::MeshInstance sun_disc;
            sun_disc.position = sun_center;
            sun_disc.scale = core::Vec3(14.0f);
            sun_disc.albedo = core::Vec3(1.45f, 1.15f, 0.42f);
            sun_disc.specular = 0.0f;
            sun_disc.unlit = true;
            std::vector<core::MeshInstance> discs;
            discs.push_back(sun_disc);
            rasterizer_.drawInstancedMesh(world_.primitive(core::PrimitiveKind::Sphere), discs);

            const core::Vec3 ray_color(1.0f, 0.84f, 0.30f);
            const int rays = 12;
            for (int i = 0; i < rays; ++i) {
                const float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(rays);
                const core::Vec3 dir = cam_right * std::cos(angle) + cam_up * std::sin(angle);
                const bool major = (i % 2 == 0);
                const core::Vec3 inner = sun_center + dir * (major ? 9.5f : 9.0f);
                const core::Vec3 outer = sun_center + dir * (major ? 18.0f : 14.0f);
                rasterizer_.drawLine(inner, outer, ray_color, 0.95f, true, 0.0f, 0.0f, 0.0f, major ? 3 : 2);
            }
        }
    }
}

void EditorApp::drawSkyIcon() {
    if (!world_.sky().enabled) return;
    const core::Vec3 center = skyIconCenter();
    const float size = skyIconWorldSize();
    core::Vec3 cam_fwd = camera_.target - camera_.position();
    if (core::length(cam_fwd) < 1e-5f) return;
    cam_fwd = core::normalize(cam_fwd);
    core::Vec3 cam_right = core::cross(cam_fwd, core::Vec3(0.0f, 1.0f, 0.0f));
    if (core::length(cam_right) < 1e-4f) cam_right = core::Vec3(1.0f, 0.0f, 0.0f);
    else cam_right = core::normalize(cam_right);
    const core::Vec3 cam_up = core::normalize(core::cross(cam_right, cam_fwd));

    // 通用云朵图标：底部圆角胶囊 + 三段叠合的圆形云瓣，组成经典扁平云形。
    // 形状以图标中心为轴缩放，便于外扩出等宽描边。
    const float pivot_x = 0.03f;
    const float pivot_y = 0.11f;
    auto toWorld = [&](float x, float y, float scale) {
        return center + cam_right * ((x - pivot_x) * scale * size) +
               cam_up * ((y - pivot_y) * scale * size);
    };

    auto drawCloud = [&](float scale, const core::Vec3& color, bool depth_test) {
        core::Mesh mesh;
        const core::Vec3 nrm = cam_fwd * -1.0f;
        auto addDisc = [&](float cx, float cy, float r) {
            const int segments = 28;
            const core::Vec3 c = toWorld(cx, cy, scale);
            for (int i = 0; i < segments; ++i) {
                const float a0 = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
                const float a1 = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(segments);
                const core::Vec3 p0 = toWorld(cx + std::cos(a0) * r, cy + std::sin(a0) * r, scale);
                const core::Vec3 p1 = toWorld(cx + std::cos(a1) * r, cy + std::sin(a1) * r, scale);
                mesh.addTriangle(core::Vertex(c, nrm, color), core::Vertex(p0, nrm, color),
                                 core::Vertex(p1, nrm, color));
            }
        };
        auto addCapsule = [&](float x0, float x1, float cy, float half_h) {
            const int cap_segments = 16;
            std::vector<core::Vec3> pts;
            pts.reserve(static_cast<size_t>(cap_segments * 2 + 4));
            for (int i = 0; i <= cap_segments; ++i) {
                const float a = 1.5707963f + 3.1415927f * static_cast<float>(i) / static_cast<float>(cap_segments);
                pts.push_back(toWorld(x0 + std::cos(a) * half_h, cy + std::sin(a) * half_h, scale));
            }
            for (int i = 0; i <= cap_segments; ++i) {
                const float a = -1.5707963f + 3.1415927f * static_cast<float>(i) / static_cast<float>(cap_segments);
                pts.push_back(toWorld(x1 + std::cos(a) * half_h, cy + std::sin(a) * half_h, scale));
            }
            const core::Vec3 c = toWorld((x0 + x1) * 0.5f, cy, scale);
            const size_t count = pts.size();
            for (size_t i = 0; i < count; ++i) {
                mesh.addTriangle(core::Vertex(c, nrm, color), core::Vertex(pts[i], nrm, color),
                                 core::Vertex(pts[(i + 1) % count], nrm, color));
            }
        };

        addCapsule(-0.62f, 0.62f, -0.35f, 0.32f);
        addDisc(-0.60f, -0.05f, 0.38f);
        addDisc(0.02f, 0.35f, 0.55f);
        addDisc(0.62f, -0.02f, 0.42f);

        core::Material mat;
        mat.use_vertex_color = true;
        mat.unlit = true;
        mat.specular = 0.0f;
        mat.double_sided = true;
        mat.depth_test = depth_test;
        rasterizer_.drawMesh(mesh, mat);
    };

    const bool selected = sky_selected_;
    const bool hover = sky_icon_hover_ || selected;
    const core::Vec3 outline = selected ? core::Vec3(1.0f, 0.72f, 0.22f)
                                        : (hover ? core::Vec3(0.55f, 0.82f, 1.0f) : core::Vec3(0.06f, 0.10f, 0.18f));
    const core::Vec3 fill = selected ? core::Vec3(1.15f, 0.90f, 0.40f)
                                     : (hover ? core::Vec3(1.05f, 1.15f, 1.25f) : core::Vec3(0.78f, 0.90f, 1.08f));
    // 深色外轮廓保证在明亮云层上也能看清；悬停/选中时高亮。
    drawCloud(1.22f, outline, false);
    drawCloud(1.0f, fill, false);

    if (selected) {
        const int dashes = 28;
        const float radius = size * 2.1f;
        for (int i = 0; i < dashes; ++i) {
            if (i % 2 != 0) continue;
            const float a0 = 6.2831853f * static_cast<float>(i) / static_cast<float>(dashes);
            const float a1 = a0 + (6.2831853f / static_cast<float>(dashes)) * 0.9f;
            const core::Vec3 p0 = center + cam_right * (std::cos(a0) * radius) + cam_up * (std::sin(a0) * radius);
            const core::Vec3 p1 = center + cam_right * (std::cos(a1) * radius) + cam_up * (std::sin(a1) * radius);
            rasterizer_.drawLine(p0, p1, core::Vec3(1.0f, 0.82f, 0.34f), 0.95f, false, 0.0f, 0.0f, 0.0f, 2);
        }
    }
}

}  // namespace editor
}  // namespace cec
