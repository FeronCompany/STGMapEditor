#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/MaterialService.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/PlacementState.h"
#include "editor/PlacementController.h"
#include "editor/EditorViewState.h"
#include "editor/InteractionController.h"
#include "editor/ViewportGizmoOverlay.h"
#include "editor/EditorActors.h"
#include "editor/ViewportOverlayRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <unordered_set>
#include <vector>

#include "app/EditorFormat.h"
#include "diagnostics/Log.h"
#include "i18n/I18n.h"
#include "render/SceneRenderer.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/ColliderComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/SoundSourceComponent.h"
#include "scene/StaticMeshComponent.h"
#include "ui/Theme.h"
#include "ui/ViewportWidgets.h"

namespace cec {
namespace editor {

ViewportOverlayRenderer::Context::Context(EditorContext& ctx)
    :       document(ctx.document),
      frame(ctx.frame),
      gizmo(ctx.gizmo),
      input(ctx.input),
      interaction(ctx.interaction),
      layout(ctx.layout),
      materials(ctx.materials),
      placement(ctx.placement),
      preferences(ctx.preferences),
      rasterizer(ctx.rasterizer),
      selection(ctx.selection),
      tool(ctx.tool),
      ui(ctx.ui),
      view(ctx.view),
      window(ctx.window) {}

void ViewportOverlayRenderer::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }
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
        local = mesh_component->meshAsset() ? mesh_component->meshAsset()->bounds : world.resolveMesh(*mesh_component).bounds();
    } else {
        const core::ColliderComponent* collider = dynamic_cast<const core::ColliderComponent*>(root);
        if (!collider) collider = obj.getComponent<core::ColliderComponent>();
        if (!collider) return;
        const core::ColliderShape& shape = const_cast<core::ColliderComponent*>(collider)->ensureShape(obj.scale());
        local = shape.local_bounds;
        corner_scale = core::Vec3(1.0f);
    }
    const core::Mat4 model = mesh_component ? mesh_component->worldTransformMatrix(obj) :
        core::Mat4::translation(obj.position()) * core::Mat4::rotationEulerDegrees(obj.rotationDegrees()) * core::Mat4::scaling(corner_scale);
    core::Vec3 c[8];
    for (int i = 0; i < 8; ++i) {
        const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                           ((i & 4) ? local.max.z : local.min.z));
        c[i] = model.transformPoint(p);
    }
    // 顶点按 (x,y,z) 位序排列：只连接仅有一位不同的顶点，组成完整长方体。
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7},
                                     {0, 2}, {1, 3}, {4, 6}, {5, 7},
                                     {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (int i = 0; i < 12; ++i) {
        rasterizer.drawLine(c[edges[i][0]], c[edges[i][1]], color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
    }
}

// 绘制 Actor 上所有碰撞体组件的线框（凸包绘制实际棱边，其余形状绘制局部包围盒）。
void drawColliderWireBox(core::Rasterizer& rasterizer, const core::Actor& obj, const core::Vec3& color,
                         float alpha, int width_px) {
    const core::Mat4 rot = core::Mat4::rotationEulerDegrees(obj.rotationDegrees());
    const core::Vec3 position = obj.position();
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7},
                                     {0, 2}, {1, 3}, {4, 6}, {5, 7},
                                     {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const std::shared_ptr<core::Component>& component : obj.components()) {
        const core::ColliderComponent* collider =
            component ? dynamic_cast<const core::ColliderComponent*>(component.get()) : nullptr;
        if (!collider) continue;
        const core::ColliderShape& shape = const_cast<core::ColliderComponent*>(collider)->ensureShape(obj.scale());
        if (shape.empty()) continue;
        const std::vector<core::Vec3>& wire_segments = collider->wireSegments();
        if (!wire_segments.empty()) {
            for (size_t i = 0; i + 1 < wire_segments.size(); i += 2) {
                const core::Vec3 a = rot.transformVector(wire_segments[i]) + position;
                const core::Vec3 b = rot.transformVector(wire_segments[i + 1]) + position;
                rasterizer.drawLine(a, b, color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
            }
            continue;
        }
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

// 绘制未创建碰撞体组件的静态网格体内置碰撞体线框。
void drawBuiltinMeshColliderWireBox(core::Rasterizer& rasterizer, const core::Actor& obj, const core::Vec3& color,
                                    float alpha, int width_px) {
    const core::Mat4 rot = core::Mat4::rotationEulerDegrees(obj.rotationDegrees());
    const core::Vec3 position = obj.position();
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7},
                                     {0, 2}, {1, 3}, {4, 6}, {5, 7},
                                     {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const std::shared_ptr<core::Component>& component : obj.components()) {
        auto* mesh = component ? dynamic_cast<core::StaticMeshComponent*>(component.get()) : nullptr;
        if (!mesh || dynamic_cast<core::SkeletalMeshComponent*>(mesh) != nullptr) continue;
        if (!mesh->hasBuiltinCollider() || core::hasColliderCoveringMesh(obj, *mesh)) continue;
        const core::ColliderShape& shape = mesh->builtinColliderShape(obj.scale());
        if (shape.empty()) continue;
        const std::vector<core::Vec3>& segments = mesh->builtinColliderWireSegments();
        if (!segments.empty()) {
            for (size_t i = 0; i + 1 < segments.size(); i += 2) {
                const core::Vec3 a = rot.transformVector(segments[i]) + position;
                const core::Vec3 b = rot.transformVector(segments[i + 1]) + position;
                rasterizer.drawLine(a, b, color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
            }
            continue;
        }
        const core::Aabb& local = shape.local_bounds;
        core::Vec3 corners[8];
        for (int i = 0; i < 8; ++i) {
            const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                               ((i & 4) ? local.max.z : local.min.z));
            corners[i] = rot.transformVector(p) + position;
        }
        for (int i = 0; i < 12; ++i) {
            rasterizer.drawLine(corners[edges[i][0]], corners[edges[i][1]], color, alpha, true, 0.0f, 0.0f, 0.0f,
                                width_px);
        }
    }
}

}  // namespace detail_editorscene
using namespace detail_editorscene;

void drawMeshWireframeEdges(core::Rasterizer& rasterizer, const core::Mesh& mesh, const core::Mat4& model,
                            const core::Vec3& eye, const core::Vec3& color, float front_alpha, float back_alpha,
                            bool depth_test, float pixel_offset) {
    if (mesh.vertices.empty() || mesh.indices.size() < 3) return;
    core::Vec3 bounds_min = mesh.vertices[0].position;
    core::Vec3 bounds_max = bounds_min;
    for (const core::Vertex& vertex : mesh.vertices) {
        bounds_min.x = std::min(bounds_min.x, vertex.position.x);
        bounds_min.y = std::min(bounds_min.y, vertex.position.y);
        bounds_min.z = std::min(bounds_min.z, vertex.position.z);
        bounds_max.x = std::max(bounds_max.x, vertex.position.x);
        bounds_max.y = std::max(bounds_max.y, vertex.position.y);
        bounds_max.z = std::max(bounds_max.z, vertex.position.z);
    }
    const float diagonal = length(bounds_max - bounds_min);
    const float expand = diagonal > 1e-6f ? diagonal * 0.004f : 0.0f;
    const core::Vec3 bounds_center = (bounds_min + bounds_max) * 0.5f;
    const size_t vertex_count = mesh.vertices.size();
    std::vector<core::Vec3> world_positions(vertex_count);
    std::vector<core::Vec3> world_normals(vertex_count);
    for (size_t i = 0; i < vertex_count; ++i) {
        const core::Vertex& vertex = mesh.vertices[i];
        const float normal_length = length(vertex.normal);
        core::Vec3 position = vertex.position;
        if (expand > 0.0f && normal_length > 1e-6f) {
            position = position + vertex.normal * (expand / normal_length);
        }
        world_positions[i] = model.transformPoint(position);
        world_normals[i] = model.transformVector(vertex.normal);
    }
    auto edgeKey = [](unsigned int a, unsigned int b) -> std::uint64_t {
        if (a > b) std::swap(a, b);
        return (static_cast<std::uint64_t>(a) << 32) | static_cast<std::uint64_t>(b);
    };
    if (depth_test) {
        // 普通网格线：重复边只提交一次。
        std::unordered_set<std::uint64_t> seen;
        seen.reserve(mesh.indices.size());
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            const unsigned int tri[3] = {mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]};
            for (int e = 0; e < 3; ++e) {
                const unsigned int a = tri[e];
                const unsigned int b = tri[(e + 1) % 3];
                if (a == b || a >= vertex_count || b >= vertex_count) continue;
                if (!seen.insert(edgeKey(a, b)).second) continue;
                rasterizer.drawLine(world_positions[a], world_positions[b], color, front_alpha, true, pixel_offset,
                                    pixel_offset, 0.0f, 1);
            }
        }
        return;
    }
    // 透视模式：按三角形朝向区分正面与背面边；背面边先画且透明度更低。
    std::unordered_set<std::uint64_t> front_edges;
    std::unordered_set<std::uint64_t> back_edges;
    front_edges.reserve(mesh.indices.size());
    back_edges.reserve(mesh.indices.size() / 3 + 1);
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const unsigned int a = mesh.indices[i];
        const unsigned int b = mesh.indices[i + 1];
        const unsigned int c = mesh.indices[i + 2];
        if (a >= vertex_count || b >= vertex_count || c >= vertex_count) continue;
        const core::Vec3& pa = world_positions[a];
        const core::Vec3& pb = world_positions[b];
        const core::Vec3& pc = world_positions[c];
        core::Vec3 normal = cross(pb - pa, pc - pa);
        if (length(normal) < 1e-10f) continue;
        const core::Vec3 centroid = (pa + pb + pc) * (1.0f / 3.0f);
        core::Vec3 reference = world_normals[a] + world_normals[b] + world_normals[c];
        if (length(reference) < 1e-6f) reference = centroid - model.transformPoint(bounds_center);
        if (dot(normal, reference) < 0.0f) normal = core::Vec3(-normal.x, -normal.y, -normal.z);
        const bool front = dot(normal, eye - centroid) > 0.0f;
        const unsigned int tri[3] = {a, b, c};
        for (int e = 0; e < 3; ++e) {
            const unsigned int ea = tri[e];
            const unsigned int eb = tri[(e + 1) % 3];
            if (ea == eb) continue;
            if (front) front_edges.insert(edgeKey(ea, eb));
            else back_edges.insert(edgeKey(ea, eb));
        }
    }
    for (const std::uint64_t key : back_edges) {
        if (front_edges.find(key) != front_edges.end()) continue;
        const unsigned int a = static_cast<unsigned int>(key >> 32);
        const unsigned int b = static_cast<unsigned int>(key & 0xffffffffu);
        rasterizer.drawLine(world_positions[a], world_positions[b], color, back_alpha, false, pixel_offset,
                            pixel_offset, 0.0f, 1);
    }
    for (const std::uint64_t key : front_edges) {
        const unsigned int a = static_cast<unsigned int>(key >> 32);
        const unsigned int b = static_cast<unsigned int>(key & 0xffffffffu);
        rasterizer.drawLine(world_positions[a], world_positions[b], color, front_alpha, false, pixel_offset,
                            pixel_offset, 0.0f, 1);
    }
}

void ViewportOverlayRenderer::renderScene() {
    if (ctx_->layout.canvas_.w <= 0 || ctx_->layout.canvas_.h <= 0) return;

    core::RenderSettings settings;
    settings.mode = static_cast<core::RenderMode>(ctx_->view.render_mode_);
    settings.profile = ctx_->view.show_render_stats_;
    settings.debug_light = ctx_->selection.selected_light_ >= 0 ? ctx_->selection.selected_light_ : 0;
    settings.mesh_shadows = ctx_->view.mesh_shadows_;
    const bool lit = settings.mode == core::RenderMode::Lit;
    settings.regions = lit && ctx_->view.show_regions_;
    settings.highlight_region = lit ? ctx_->interaction.hover_region_id_ : 0;
    if (lit && ctx_->interaction.hover_object_id_ != 0) {
        settings.style_instance = [this](const core::Actor& actor, core::MeshInstance& inst) {
            if (actor.id() != ctx_->interaction.hover_object_id_) return;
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
    const core::Vec3 focus = ctx_->document.world_.hasSun() ? ctx_->view.camera_.terrainFocus(ctx_->document.world_.terrain()) : ctx_->view.camera_.target;
    settings.graphics = ctx_->preferences.effectiveGraphics();
    settings.effect_view = ctx_->view.effect_view_;
    settings.materials = &ctx_->materials.materials_;
    const core::RenderOutput output{ctx_->ui.usingGpu() ? ctx_->window.backbufferView() : nullptr, ctx_->layout.canvas_.x, ctx_->layout.canvas_.y};
    const core::RenderView view{ctx_->view.camera_, ctx_->rasterizer, ctx_->frame, focus, output};
    ctx_->view.render_result_ = core::SceneRenderer::render(ctx_->document.world_, view, settings);
    ctx_->view.region_band_width_ = ctx_->view.render_result_.region_band_width;
    if (ctx_->view.render_result_.direct) return;
    if (!ctx_->rasterizer.copyGpuCanvasTo(ctx_->window.surface(), ctx_->window.width(), ctx_->window.height(), ctx_->layout.canvas_.x, ctx_->layout.canvas_.y)) {
        if (ctx_->view.render_result_.effective.aa != core::AntiAliasing::Off) ctx_->frame.applyAntiAlias();
        ctx_->frame.resolveToBgra(ctx_->window.surface(), ctx_->window.width(), ctx_->window.height(), ctx_->layout.canvas_.x, ctx_->layout.canvas_.y);
    }
}

void ViewportOverlayRenderer::drawTerrainGrid() {
    if (ctx_->view.show_contours_) {
        const core::Terrain& terrain = ctx_->document.world_.terrain();
        const core::Vec3 grid_color(0.0f, 0.0f, 0.0f);
        const float ox = terrain.originX();
        const float oz = terrain.originZ();
        const float cell = terrain.cellSize();
        auto drawVerticalLine = [&](int cell_x, float alpha, int width_px) {
            const float wx = ox + static_cast<float>(cell_x) * cell;
            core::Vec3 prev(wx, terrain.worldHeight(wx, oz) + 0.25f, oz);
            for (int z_cell = 0; z_cell < terrain.cellsZ(); z_cell += 4) {
                const int z_next = std::min(z_cell + 4, terrain.cellsZ());
                const float wz = oz + static_cast<float>(z_next) * cell;
                core::Vec3 p(wx, terrain.worldHeight(wx, wz) + 0.25f, wz);
                bool visible = false;
                for (int z = z_cell; z < z_next && !visible; ++z) {
                    visible = terrain.cellActiveAt(cell_x - 1, z) || terrain.cellActiveAt(cell_x, z);
                }
                if (visible) ctx_->rasterizer.drawLine(prev, p, grid_color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
                prev = p;
            }
        };
        auto drawHorizontalLine = [&](int cell_z, float alpha, int width_px) {
            const float wz = oz + static_cast<float>(cell_z) * cell;
            core::Vec3 prev(ox, terrain.worldHeight(ox, wz) + 0.25f, wz);
            for (int x_cell = 0; x_cell < terrain.cellsX(); x_cell += 4) {
                const int x_next = std::min(x_cell + 4, terrain.cellsX());
                const float wx = ox + static_cast<float>(x_next) * cell;
                core::Vec3 p(wx, terrain.worldHeight(wx, wz) + 0.25f, wz);
                bool visible = false;
                for (int x = x_cell; x < x_next && !visible; ++x) {
                    visible = terrain.cellActiveAt(x, cell_z - 1) || terrain.cellActiveAt(x, cell_z);
                }
                if (visible) ctx_->rasterizer.drawLine(prev, p, grid_color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
                prev = p;
            }
        };
        for (int cell_x = 0; cell_x <= terrain.cellsX(); cell_x += 8) drawVerticalLine(cell_x, 0.18f, 1);
        for (int cell_z = 0; cell_z <= terrain.cellsZ(); cell_z += 8) drawHorizontalLine(cell_z, 0.18f, 1);

        const core::World& world = ctx_->document.world_;
        const int tile_cells_x = std::max(1, world.tileCellsX());
        const int tile_cells_z = std::max(1, world.tileCellsZ());
        for (int tx = 0; tx <= world.tilesX(); ++tx) {
            const int cell_x = std::min(terrain.cellsX(), tx * tile_cells_x);
            drawVerticalLine(cell_x, 0.38f, 4);
        }
        for (int tz = 0; tz <= world.tilesZ(); ++tz) {
            const int cell_z = std::min(terrain.cellsZ(), tz * tile_cells_z);
            drawHorizontalLine(cell_z, 0.38f, 4);
        }
    }

}

void ViewportOverlayRenderer::drawSelectedTileOutline() {
    if (!ctx_->tool.tile_selected_) return;
    const core::World& world = ctx_->document.world_;
    const core::TileCoord tile{ctx_->tool.selected_tile_x_, ctx_->tool.selected_tile_z_};
    if (!world.tileIsActive(tile)) return;
    float x0 = 0.0f, z0 = 0.0f, x1 = 0.0f, z1 = 0.0f;
    if (!world.tileWorldBounds(tile, &x0, &z0, &x1, &z1)) return;
    const core::Terrain& terrain = world.terrain();
    const float sample_step = terrain.cellSize() * 4.0f;
    std::vector<core::Vec3> points;
    auto appendEdge = [&](float ax, float az, float bx, float bz) {
        const float length_x = bx - ax;
        const float length_z = bz - az;
        const float length = std::sqrt(length_x * length_x + length_z * length_z);
        const int segments = std::max(1, static_cast<int>(std::ceil(length / sample_step)));
        for (int i = 0; i < segments; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(segments);
            const float x = ax + length_x * t;
            const float z = az + length_z * t;
            points.emplace_back(x, terrain.worldHeight(x, z) + 0.42f, z);
        }
    };
    appendEdge(x0, z0, x1, z0);
    appendEdge(x1, z0, x1, z1);
    appendEdge(x1, z1, x0, z1);
    appendEdge(x0, z1, x0, z0);
    if (points.empty()) return;
    const core::Vec3 glow(1.0f, 0.82f, 0.35f);
    const core::Vec3 outline(0.18f, 0.10f, 0.02f);
    const core::Vec3 core(1.0f, 0.62f, 0.08f);
    ctx_->rasterizer.drawPolyline(points, true, glow, 0.34f, 13, 2.0f);
    ctx_->rasterizer.drawPolyline(points, true, outline, 0.85f, 7, 2.3f);
    ctx_->rasterizer.drawPolyline(points, true, core, 1.0f, 4, 2.6f);
}

void ViewportOverlayRenderer::drawSceneOverlay() {
    drawMeshWireframes();
    drawSelectedTileOutline();
    if (ctx_->interaction.hover_object_id_ != 0 && ctx_->interaction.hover_object_id_ != ctx_->selection.selected_object_id_) {
        const core::Actor* hovered = ctx_->document.world_.findActor(ctx_->interaction.hover_object_id_);
        if (hovered && hovered->getComponent<core::StaticMeshComponent>()) {
            drawObjectWireBox(ctx_->rasterizer, ctx_->document.world_, *hovered, core::Vec3(1.0f, 0.86f, 0.40f), 0.80f, 2);
        }
    }

    // 悬停高亮：高亮行政区轮廓加一圈更亮更粗的光边，配合地表提亮形成明确反馈。
    if (ctx_->view.show_regions_ && ctx_->interaction.hover_region_id_ > 0) {
        const core::RegionInfo* info = ctx_->document.world_.regions().find(ctx_->interaction.hover_region_id_);
        if (info && info->visible) {
            const core::Terrain& terrain = ctx_->document.world_.terrain();
            const core::Vec3 display_color =
                ctx_->document.world_.regions().regionDisplayColor(ctx_->interaction.hover_region_id_);
            const core::Vec3 glow(std::min(1.0f, display_color.x * 1.10f + 0.30f),
                                  std::min(1.0f, display_color.y * 1.10f + 0.30f),
                                  std::min(1.0f, display_color.z * 1.10f + 0.30f));
            for (const core::RegionMap::BorderLoop& loop : ctx_->document.world_.regions().regionBorderLoops()) {
                if (loop.region_id != ctx_->interaction.hover_region_id_ || loop.points.size() < 2) continue;
                std::vector<core::Vec3> lifted;
                lifted.reserve(loop.points.size());
                for (const core::Vec3& p : loop.points) {
                    lifted.push_back(core::Vec3(p.x, terrain.worldHeight(p.x, p.z) + 0.85f, p.z));
                }
                ctx_->rasterizer.drawPolyline(lifted, loop.closed, glow, 0.32f, 8, 2.4f);
                ctx_->rasterizer.drawPolyline(lifted, loop.closed, glow, 0.95f, 3, 2.4f);
            }
        }
    }

    // 碰撞体积（空气墙）编辑态始终以青色线框显示（不论是否选中）；"碰撞体"选项开启时
    // 额外显示其它 Actor 的碰撞体线框（绿色）。
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        const core::Component* root = actor->rootComponent();
        const bool root_is_collider = dynamic_cast<const core::ColliderComponent*>(root) != nullptr &&
                                      dynamic_cast<const core::StaticMeshComponent*>(root) == nullptr;
        if (root_is_collider) {
            drawObjectWireBox(ctx_->rasterizer, ctx_->document.world_, *actor, core::Vec3(0.25f, 0.85f, 0.95f), 0.72f, 2);
        } else if (ctx_->view.show_colliders_) {
            if (actor->getComponent<core::ColliderComponent>() != nullptr) {
                drawColliderWireBox(ctx_->rasterizer, *actor, core::Vec3(0.35f, 0.95f, 0.55f), 0.65f, 2);
            }
            drawBuiltinMeshColliderWireBox(ctx_->rasterizer, *actor, core::Vec3(0.35f, 0.95f, 0.55f), 0.65f, 2);
        }
    }
    // 物体轮廓线：显示所有网格体 Actor 的包围框。
    if (ctx_->view.show_object_outlines_) {
        for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
            if (!actor || actor->getComponent<core::StaticMeshComponent>() == nullptr) continue;
            drawObjectWireBox(ctx_->rasterizer, ctx_->document.world_, *actor, core::Vec3(0.78f, 0.88f, 1.0f), 0.50f, 1);
        }
    }

    drawPlacementGhost();
    drawSelectionGizmo();
    drawCameraGizmos();
    drawAudioRangeGizmos();
    if (ctx_->view.show_light_gizmos_) drawLightGizmos();
    if (ctx_->document.world_.sky().enabled) drawSkyIcon();
    drawBrushRing();
    ctx_->gizmo.drawTransformGizmo();  // 变换 gizmo 最后绘制并关闭深度测试，始终压在最上层
}

void ViewportOverlayRenderer::drawMeshWireframes() {
    const bool show_wireframe = ctx_->view.show_mesh_wireframe_;
    const bool xray = ctx_->view.show_xray_;
    if (!show_wireframe && !xray) return;
    const core::Vec3 eye = ctx_->view.camera_.position();
    const core::Vec3 color = xray ? core::Vec3(0.35f, 0.86f, 1.0f) : core::Vec3(0.15f, 0.19f, 0.25f);
    const bool depth_test = !xray;
    const float front_alpha = xray ? (show_wireframe ? 0.82f : 0.60f) : 0.88f;
    const float back_alpha = show_wireframe ? 0.26f : 0.18f;
    const float pixel_offset = depth_test ? 0.5f : 0.0f;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            if (!component) continue;
            const auto* static_mesh = dynamic_cast<const core::StaticMeshComponent*>(component.get());
            if (!static_mesh) continue;
            const core::Mat4 model = component->worldTransformMatrix(*actor);
            const auto* skeletal = dynamic_cast<const core::SkeletalMeshComponent*>(component.get());
            if (skeletal) {
                core::Mesh deformed;
                if (skeletal->buildDeformedMesh(&deformed)) {
                    drawMeshWireframeEdges(ctx_->rasterizer, deformed, model, eye, color, front_alpha, back_alpha,
                                           depth_test, pixel_offset);
                }
                continue;
            }
            const core::Mesh& mesh = ctx_->document.world_.resolveMesh(*static_mesh);
            if (mesh.empty()) continue;
            drawMeshWireframeEdges(ctx_->rasterizer, mesh, model, eye, color, front_alpha, back_alpha, depth_test,
                                   pixel_offset);
        }
    }
}

void ViewportOverlayRenderer::drawBrushRing() {
    if (!ctx_->interaction.hover_valid_) return;
    // 物体工具未选择放置类型时只做选中/拖动，不画放置范围圈。
    if (ctx_->tool.tool_ == ToolMode::Object && !ctx_->placement.place_enabled_) return;
    if (ctx_->tool.tool_ == ToolMode::Object && ctx_->tool.object_category_ == ObjectCategory::Light) return;
    if (ctx_->tool.tool_ == ToolMode::Object && ctx_->placement.place_camera_actor_) return;
    if (ctx_->tool.tool_ == ToolMode::Terrain && !ctx_->tool.vegetation_paint_ &&
        !ctx_->tool.terrain_material_paint_ &&
        ctx_->tool.sculpt_mode_ == core::SculptMode::None) {
        return;
    }

    core::Vec3 color(1.0f, 1.0f, 1.0f);
    if (ctx_->tool.tool_ == ToolMode::Region) {
        const core::RegionInfo* info = ctx_->document.world_.regions().find(ctx_->tool.active_region_id_);
        if (info) color = info->color;
    } else if (ctx_->tool.tool_ == ToolMode::Object) {
        color = core::Vec3(1.0f, 0.85f, 0.35f);
    } else if (ctx_->tool.tool_ == ToolMode::Terrain && ctx_->tool.vegetation_paint_) {
        color = ctx_->tool.vegetation_erase_ ? core::Vec3(0.98f, 0.38f, 0.30f) : core::Vec3(0.55f, 0.92f, 0.38f);
    } else if (ctx_->tool.tool_ == ToolMode::Terrain && ctx_->tool.terrain_material_paint_) {
        // 材质涂抹模式：擦除 / 移除绘制（或底材槽/未选中）显示白色，其余按材质槽序号显示可区分的提示色。
        const int slot_count = std::max(1, ctx_->document.world_.terrainMaterials().slotCount());
        const int slot =
            (!ctx_->tool.terrain_material_erase_ && ctx_->tool.terrain_material_slot_ >= 0)
                ? std::clamp(ctx_->tool.terrain_material_slot_, 0, slot_count - 1)
                : 0;
        static const core::Vec3 kSlotColors[] = {core::Vec3(1.0f, 1.0f, 1.0f), core::Vec3(0.55f, 0.85f, 0.45f),
                                                 core::Vec3(0.90f, 0.72f, 0.45f), core::Vec3(0.55f, 0.72f, 0.95f),
                                                 core::Vec3(0.92f, 0.55f, 0.55f), core::Vec3(0.80f, 0.62f, 0.95f)};
        color = kSlotColors[static_cast<size_t>(slot) % (sizeof(kSlotColors) / sizeof(kSlotColors[0]))];
    }

    const core::Terrain& terrain = ctx_->document.world_.terrain();
    const int segments = 72;
    float radius = (ctx_->tool.tool_ == ToolMode::Object) ? std::max(1.5f, ctx_->placement.place_size_ * 0.5f) : ctx_->tool.brush_radius_;

    for (int ring = 0; ring < 2; ++ring) {
        float r = (ring == 0) ? radius : radius * 0.25f;
        core::Vec3 prev(0.0f);
        for (int i = 0; i <= segments; ++i) {
            float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
            float wx = ctx_->interaction.hover_point_.x + std::cos(angle) * r;
            float wz = ctx_->interaction.hover_point_.z + std::sin(angle) * r;
            core::Vec3 p(wx, terrain.worldHeight(wx, wz) + 0.35f, wz);
            if (i > 0) {
                ctx_->rasterizer.drawLine(prev, p, color, ring == 0 ? 0.95f : 0.55f, true, 0.0f, 0.0f, 0.0f,
                                     ring == 0 ? 3 : 2);
            }
            prev = p;
        }
    }
}

core::Vec3 ViewportOverlayRenderer::lightPlacementPosition() const {
    return ctx_->interaction.hover_point_ + core::Vec3(0.0f, 12.0f, 0.0f);
}

void ViewportOverlayRenderer::drawPlacementGhost() {
    if (ctx_->tool.tool_ != ToolMode::Object || !ctx_->placement.place_enabled_ || !ctx_->interaction.hover_valid_) return;
    if (!ctx_->layout.canvas_.contains(ctx_->input.mouse.x, ctx_->input.mouse.y)) return;
    if (ctx_->interaction.anyDragActive()) return;
    if (!ctx_->placement.place_custom_class_key_.empty()) {
        drawCustomPlacementGhost();
        return;
    }
    if (ctx_->tool.object_category_ == ObjectCategory::Light) {
        drawLightPlacementGhost();
        return;
    }
    if (ctx_->placement.place_camera_actor_) return;
    drawPrimitivePlacementGhost();
}

void ViewportOverlayRenderer::drawCustomPlacementGhost() {
    std::shared_ptr<core::Actor> ghost_actor = ctx_->document.createActorForClass(ctx_->placement.place_custom_class_key_);
    if (!ghost_actor) ghost_actor = std::make_shared<core::Actor>();
    ghost_actor->setRotation(core::Vec3(0.0f, ctx_->placement.place_rotation_y_, 0.0f));
    const core::Aabb local = ctx_->document.world_.objectBounds(*ghost_actor);
    ghost_actor->setPosition(ctx_->interaction.hover_point_ +
                             core::Vec3(0.0f, -local.min.y * ghost_actor->scale().y, 0.0f));
    core::Mesh ghost_mesh = ctx_->document.world_.objectMesh(*ghost_actor);
    core::Material mat;
    mat.albedo = core::Vec3(0.45f, 0.82f, 1.0f);
    mat.alpha = 0.42f;
    mat.unlit = true;
    mat.specular = 0.0f;
    mat.double_sided = true;
    if (!ghost_mesh.empty()) {
        ghost_mesh.revision = 0;  // 动态虚影不得复用静态网格缓存
        ctx_->rasterizer.drawMesh(ghost_mesh, mat);
    } else {
        const core::Vec3 extent(std::max(0.5f, local.max.x - local.min.x), std::max(0.5f, local.max.y - local.min.y),
                                std::max(0.5f, local.max.z - local.min.z));
        core::Mesh box = ctx_->document.world_.primitive(core::PrimitiveKind::Cube)
                             .transformed(ghost_actor->position(), ghost_actor->rotation(), extent);
        box.revision = 0;
        ctx_->rasterizer.drawMesh(box, mat);
    }
    drawPlacementArrow(std::max(2.0f, local.max.z - local.min.z));
}

void ViewportOverlayRenderer::drawLightPlacementGhost() {
    const core::Vec3 pos = lightPlacementPosition();
    core::Light preview = core::defaultLight(ctx_->placement.place_light_type_);
    preview.position = pos;
    const core::Vec3 white(1.0f, 1.0f, 1.0f);
    drawLightScopeWire(ctx_->rasterizer, preview, white, 0.20f, 1);
    const core::Terrain& terrain = ctx_->document.world_.terrain();
    const core::Vec3 ground(ctx_->interaction.hover_point_.x,
                            terrain.worldHeight(ctx_->interaction.hover_point_.x, ctx_->interaction.hover_point_.z) + 0.35f,
                            ctx_->interaction.hover_point_.z);
    ctx_->rasterizer.drawCircleXZ(ground, 2.5f, white, 0.85f, 24, 2);
}

void ViewportOverlayRenderer::drawPrimitivePlacementGhost() {
    const bool flat_plane =
        !ctx_->placement.place_collision_volume_ && ctx_->placement.place_kind_ == core::PrimitiveKind::Plane;
    const core::Vec3 ghost_pos =
        ctx_->interaction.hover_point_ +
        core::Vec3(0.0f, flat_plane ? 0.0f : ctx_->placement.place_size_ * 0.5f, 0.0f);
    const core::Vec3 ghost_rot(0.0f, ctx_->placement.place_rotation_y_, 0.0f);
    core::Mesh mesh;
    core::Vec3 ghost_color(0.45f, 0.82f, 1.0f);
    if (ctx_->placement.place_collision_volume_) {
        mesh = ctx_->document.world_.primitive(core::PrimitiveKind::Cube)
                   .transformed(ghost_pos, ghost_rot, core::Vec3(ctx_->placement.place_size_));
        ghost_color = core::Vec3(0.25f, 0.85f, 0.95f);
    } else {
        core::Actor ghost;
        ghost.setPosition(ghost_pos);
        ghost.setRotation(ghost_rot);
        ghost.setScale(core::Vec3(ctx_->placement.place_size_));
        ghost.addComponent(std::make_shared<core::StaticMeshComponent>(ctx_->placement.place_kind_));
        mesh = ctx_->document.world_.objectMesh(ghost);
    }
    core::Material mat;
    mat.albedo = ghost_color;
    mat.alpha = 0.42f;
    mat.unlit = true;
    mat.specular = 0.0f;
    mat.double_sided = true;
    mesh.revision = 0;  // 动态虚影不得复用静态网格缓存
    ctx_->rasterizer.drawMesh(mesh, mat);
    drawPlacementArrow(std::max(2.0f, ctx_->placement.place_size_ * 0.65f));
}

void ViewportOverlayRenderer::drawPlacementArrow(float arrow_len) {
    const core::Terrain& terrain = ctx_->document.world_.terrain();
    const core::Vec3 forward = core::Mat4::rotationEuler(core::Vec3(0.0f, ctx_->placement.place_rotation_y_, 0.0f))
                                   .transformVector(core::Vec3(0.0f, 0.0f, 1.0f));
    const core::Vec3 base(ctx_->interaction.hover_point_.x,
                          terrain.worldHeight(ctx_->interaction.hover_point_.x, ctx_->interaction.hover_point_.z) + 0.45f,
                          ctx_->interaction.hover_point_.z);
    const core::Vec3 tip_flat = base + forward * arrow_len;
    const core::Vec3 tip(tip_flat.x, terrain.worldHeight(tip_flat.x, tip_flat.z) + 0.45f, tip_flat.z);
    const core::Vec3 side = core::Vec3(-forward.z, 0.0f, forward.x);
    const core::Vec3 arrow_color(0.55f, 0.88f, 1.0f);
    ctx_->rasterizer.drawLine(base, tip, arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 3);
    const core::Vec3 head_a = tip - forward * (arrow_len * 0.25f) + side * (arrow_len * 0.15f);
    const core::Vec3 head_b = tip - forward * (arrow_len * 0.25f) - side * (arrow_len * 0.15f);
    ctx_->rasterizer.drawLine(tip, core::Vec3(head_a.x, terrain.worldHeight(head_a.x, head_a.z) + 0.45f, head_a.z),
                              arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
    ctx_->rasterizer.drawLine(tip, core::Vec3(head_b.x, terrain.worldHeight(head_b.x, head_b.z) + 0.45f, head_b.z),
                              arrow_color, 0.95f, true, 0.0f, 0.0f, 0.0f, 2);
}

void ViewportOverlayRenderer::drawSelectionGizmo() {
    if (ctx_->selection.selected_object_id_ == 0) return;
    core::Actor* obj = ctx_->document.world_.findActor(ctx_->selection.selected_object_id_);
    if (!obj) return;

    // 选中框跟随物体旋转，而不是使用轴对齐的 AABB
    drawObjectWireBox(ctx_->rasterizer, ctx_->document.world_, *obj, core::Vec3(1.0f, 0.78f, 0.22f), 0.95f, 2);

    // Pivot cross.
    core::Vec3 center = obj->position();
    float size = 2.0f;
    ctx_->rasterizer.drawLine(center - core::Vec3(size, 0.0f, 0.0f), center + core::Vec3(size, 0.0f, 0.0f),
                         core::Vec3(1.0f, 0.9f, 0.4f), 1.0f, true, 0.0f, 0.0f, 0.0f, 3);
    ctx_->rasterizer.drawLine(center - core::Vec3(0.0f, 0.0f, size), center + core::Vec3(0.0f, 0.0f, size),
                         core::Vec3(1.0f, 0.9f, 0.4f), 1.0f, true, 0.0f, 0.0f, 0.0f, 3);
}

void ViewportOverlayRenderer::drawCameraGizmos() {
    if (ctx_->tool.tool_ != ToolMode::Object) return;
    core::Actor* actor = ctx_->gizmo.selectedRootCameraActor();
    const auto* camera = ctx_->gizmo.selectedRootCamera();
    if (!actor || !camera) return;
    const core::Vec3 origin = camera->worldPosition(*actor);
    const core::Vec3 forward = camera->worldForward(*actor);
    if (ctx_->view.show_camera_angle_guides_) {
        const core::Vec3 up = camera->worldUp(*actor);
        core::Vec3 right = core::cross(forward, up);
        if (core::length(right) < 1e-4f) right = core::cross(forward, core::Vec3(0.0f, 1.0f, 0.0f));
        if (core::length(right) < 1e-4f) right = core::Vec3(1.0f, 0.0f, 0.0f);
        right = core::normalize(right);
        const float depth = ctx_->gizmo.cameraGizmoDepth(origin);
        const float aspect = std::clamp(static_cast<float>(ctx_->layout.canvas_.w) /
                                            static_cast<float>(std::max(1, ctx_->layout.canvas_.h)),
                                        0.5f, 2.5f);
        const float half_height =
            depth * std::tan(std::clamp(camera->fovDegrees(), 1.0f, 179.0f) * core::kDegToRad * 0.5f);
        const float half_width = half_height * aspect;
        const core::Vec3 far_center = origin + forward * depth;
        const core::Vec3 near_center = origin + forward * (depth * 0.25f);
        const core::Vec3 far_corners[4] = {
            far_center - right * half_width - up * half_height, far_center + right * half_width - up * half_height,
            far_center + right * half_width + up * half_height, far_center - right * half_width + up * half_height};
        const core::Vec3 near_corners[4] = {
            near_center - right * (half_width * 0.25f) - up * (half_height * 0.25f),
            near_center + right * (half_width * 0.25f) - up * (half_height * 0.25f),
            near_center + right * (half_width * 0.25f) + up * (half_height * 0.25f),
            near_center - right * (half_width * 0.25f) + up * (half_height * 0.25f)};
        const core::Vec3 frustum_color(0.82f, 0.91f, 1.0f);
        for (int i = 0; i < 4; ++i) {
            ctx_->rasterizer.drawLine(origin, far_corners[i], frustum_color, 0.38f, true, 0.0f, 0.0f, 0.0f, 2);
            ctx_->rasterizer.drawLine(far_corners[i], far_corners[(i + 1) % 4], frustum_color, 0.55f, true, 0.0f,
                                      0.0f, 0.0f, 2);
            ctx_->rasterizer.drawLine(near_corners[i], near_corners[(i + 1) % 4], frustum_color, 0.30f, true, 0.0f,
                                      0.0f, 0.0f, 1);
        }
    }
    const core::Vec3 handle = origin + forward * ctx_->gizmo.cameraDirectionHandleLength(origin);
    ctx_->rasterizer.drawLine(origin, handle, core::Vec3(0.45f, 0.88f, 1.0f), 0.88f, true, 0.0f, 0.0f, 0.0f, 2);
}

void ViewportOverlayRenderer::drawLightGizmos() {
    const auto& lights = ctx_->document.world_.lights();

    // 光源图标改由 CanvasOverlayPanel 以 2D UI 图标绘制（见 light_icon_paint_），
    // 这里只保留范围辅助线与选中光源的 3D 方向引导线。
    // 范围辅助线：按类型绘制点光源大圆 / 圆锥锥体 / 定向范围球与平行箭头。
    for (size_t i = 0; i < lights.size(); ++i) {
        const core::Light& light = lights[i];
        const bool selected = (static_cast<int>(i) == ctx_->selection.selected_light_);
        const float alpha = selected ? 0.62f : 0.22f;
        const int width = selected ? 2 : 1;
        drawLightScopeWire(ctx_->rasterizer, light, core::Vec3(1.0f, 1.0f, 1.0f), alpha, width);
        if (selected && light.type != core::LightType::Point) {
            const float dir_len = core::length(light.direction);
            if (dir_len > 1e-5f) {
                const core::Vec3 handle =
                    light.position + light.direction * (ctx_->gizmo.lightDirectionHandleLength(light.position) / dir_len);
                ctx_->rasterizer.drawLine(light.position, handle, core::Vec3(0.45f, 0.88f, 1.0f), 0.85f, true, 0.0f, 0.0f,
                                     0.0f, 2);
            }
        }
    }

    // 太阳图标改在 CanvasOverlayPanel 中以 2D UI 图标绘制（见 sun_icon_paint_），
    // 不再在场景中绘制球体/3D 光芒；未布置太阳时不显示太阳图标与方向手柄。
}

void ViewportOverlayRenderer::drawAudioRangeGizmos() {
    if (!ctx_->view.show_audio_ranges_) return;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            const auto* sound = dynamic_cast<const core::SoundSourceComponent*>(component.get());
            if (!sound || sound->playbackMode() != core::SoundPlaybackMode::Range) continue;
            const float radius = std::max(1.0f, sound->maxDistance());
            const core::Vec3 origin = sound->worldTransformMatrix(*actor).transformPoint(core::Vec3(0.0f));
            const bool selected = actor->id() == ctx_->selection.selected_object_id_;
            const core::Vec3 color = selected ? core::Vec3(1.0f, 0.72f, 0.30f) : core::Vec3(0.32f, 0.86f, 1.0f);
            drawRangeSphereWire(ctx_->rasterizer, origin, radius, color, selected ? 0.62f : 0.20f,
                                selected ? 2 : 1);
        }
    }
}

void ViewportOverlayRenderer::drawSkyIcon() {
    if (!ctx_->document.world_.sky().enabled) return;
    const core::Vec3 center = ctx_->gizmo.skyIconCenter();
    const float size = ctx_->gizmo.skyIconWorldSize();
    core::Vec3 cam_fwd = ctx_->view.camera_.target - ctx_->view.camera_.position();
    if (core::length(cam_fwd) < 1e-5f) return;
    cam_fwd = core::normalize(cam_fwd);
    core::Vec3 cam_right = core::cross(cam_fwd, core::Vec3(0.0f, 1.0f, 0.0f));
    if (core::length(cam_right) < 1e-4f) cam_right = core::Vec3(1.0f, 0.0f, 0.0f);
    else cam_right = core::normalize(cam_right);
    const core::Vec3 cam_up = core::normalize(core::cross(cam_right, cam_fwd));
    const bool selected = ctx_->selection.sky_selected_;
    const bool hover = ctx_->interaction.sky_icon_hover_ || selected;
    const core::Vec3 outline = selected ? core::Vec3(1.0f, 0.72f, 0.22f)
                                        : (hover ? core::Vec3(0.55f, 0.82f, 1.0f) : core::Vec3(0.06f, 0.10f, 0.18f));
    const core::Vec3 fill = selected ? core::Vec3(1.15f, 0.90f, 0.40f)
                                     : (hover ? core::Vec3(1.05f, 1.15f, 1.25f) : core::Vec3(0.78f, 0.90f, 1.08f));
    drawSkyCloud(1.22f, outline, false, center, size, cam_right, cam_up, cam_fwd);
    drawSkyCloud(1.0f, fill, false, center, size, cam_right, cam_up, cam_fwd);
    if (selected) drawSkySelectionDashes(center, size, cam_right, cam_up);
}

void ViewportOverlayRenderer::drawSkyCloud(float scale, const core::Vec3& color, bool depth_test,
                                          const core::Vec3& center, float size, const core::Vec3& cam_right,
                                          const core::Vec3& cam_up, const core::Vec3& cam_fwd) {
    const float pivot_x = 0.03f;
    const float pivot_y = 0.11f;
    auto toWorld = [&](float x, float y, float s) {
        return center + cam_right * ((x - pivot_x) * s * size) + cam_up * ((y - pivot_y) * s * size);
    };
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
            mesh.addTriangle(core::Vertex(c, nrm, color), core::Vertex(p0, nrm, color), core::Vertex(p1, nrm, color));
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
    ctx_->rasterizer.drawMesh(mesh, mat);
}

void ViewportOverlayRenderer::drawSkySelectionDashes(const core::Vec3& center, float size, const core::Vec3& cam_right,
                                                     const core::Vec3& cam_up) {
    const int dashes = 28;
    const float radius = size * 2.1f;
    for (int i = 0; i < dashes; ++i) {
        if (i % 2 != 0) continue;
        const float a0 = 6.2831853f * static_cast<float>(i) / static_cast<float>(dashes);
        const float a1 = a0 + (6.2831853f / static_cast<float>(dashes)) * 0.9f;
        const core::Vec3 p0 = center + cam_right * (std::cos(a0) * radius) + cam_up * (std::sin(a0) * radius);
        const core::Vec3 p1 = center + cam_right * (std::cos(a1) * radius) + cam_up * (std::sin(a1) * radius);
        ctx_->rasterizer.drawLine(p0, p1, core::Vec3(1.0f, 0.82f, 0.34f), 0.95f, false, 0.0f, 0.0f, 0.0f, 2);
    }
}

void ViewportOverlayRenderer::drawAxisIndicator() {
    if (ctx_->layout.canvas_.w < 220 || ctx_->layout.canvas_.h < 220) return;
    drawViewportAxisIndicator(ctx_->ui, ctx_->view.camera_.view(), ctx_->document.axisMode(),
                              ctx_->layout.canvas_.x + 60, ctx_->layout.canvas_.y + ctx_->layout.canvas_.h - 104, 48,
                              26.0f, 34.0f);
}
}  // namespace editor
}  // namespace cec
