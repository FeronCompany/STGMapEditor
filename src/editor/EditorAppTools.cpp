#include "app/EditorApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <fstream>
#include <locale>
#include <string>

#include "render/Image.h"
#include "diagnostics/Log.h"
#include "app/EditorFormat.h"

namespace cec {
namespace editor {

void EditorApp::applyTerrainStroke() {
    const core::MouseState& m = input_.mouse;
    if (!m.left) {
        stroke_active_ = false;
        return;
    }
    if (!canvas_.contains(m.x, m.y) || !hover_valid_) return;

    if (!stroke_active_) {
        pushUndo(Str::UndoSculpt);
        stroke_active_ = true;
        flatten_target_ = hover_point_.y;
    }

    core::SculptMode mode = sculpt_mode_;
    if (input_.shift) {
        if (mode == core::SculptMode::Raise) {
            mode = core::SculptMode::Lower;
        } else if (mode == core::SculptMode::Lower) {
            mode = core::SculptMode::Raise;
        }
    }

    float amount = brush_strength_ * input_.delta_time * 6.0f;
    int changed = world_.terrain().sculpt(hover_point_, brush_radius_, amount, mode, flatten_target_);
    if (changed > 0) {
        setStatus(trf(Str::StatusSculpt, tr(sculptModeLabel(static_cast<int>(mode))), changed,
                      static_cast<double>(hover_point_.y)));
    }
}

void EditorApp::applyRegionStroke() {
    const core::MouseState& m = input_.mouse;
    if (!m.left) {
        stroke_active_ = false;
        return;
    }
    if (!canvas_.contains(m.x, m.y) || !hover_valid_) return;

    if (!stroke_active_) {
        pushUndo(Str::UndoPaintRegion);
        stroke_active_ = true;
    }

    int region_id = input_.shift ? 0 : active_region_id_;
    int painted = world_.regions().paintWorld(world_.terrain(), hover_point_, brush_radius_, region_id);
    if (painted > 0) {
        const core::RegionInfo* info = world_.regions().find(region_id);
        setStatus(trf(Str::StatusPaint, info ? info->name.c_str() : tr(Str::NameNone), painted));
    }
}

void EditorApp::handleObjectTool() {
    const core::MouseState& m = input_.mouse;
    const int canvas_x = m.x - canvas_.x;
    const int canvas_y = m.y - canvas_.y;
    const int light_count = static_cast<int>(world_.lights().size());

    // 正在拖动光源范围球手柄：按鼠标到光源中心投影的距离调整辐射半径。
    if (dragging_light_radius_) {
        if (!m.left) {
            dragging_light_radius_ = false;
            light_radius_undo_ = false;
            return;
        }
        if (selected_light_ >= 0 && selected_light_ < light_count) {
            core::Light& light = world_.lights()[static_cast<size_t>(selected_light_)];
            const float max_radius = core::maxLightRange(light.type);
            float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
            if (lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) {
                const float dx = static_cast<float>(canvas_x) - cx;
                const float dy = static_cast<float>(canvas_y) - cy;
                const float radius = core::clampf(std::sqrt(dx * dx + dy * dy) / std::max(ppm, 1e-4f), 5.0f,
                                                  max_radius);
                if (std::fabs(radius - light.radius) > 0.01f) {
                    if (!light_radius_undo_) {
                        pushUndo(Str::UndoResizeLight);
                        light_radius_undo_ = true;
                    }
                    light.radius = radius;
                    setStatus(trf(Str::StatusLightRadius, selected_light_ + 1, static_cast<double>(radius)));
                }
            }
        }
        return;
    }

    if (!canvas_.contains(m.x, m.y)) {
        if (!m.left) {
            gizmo_drag_axis_ = -1;
            gizmo_drag_direction_ = false;
            sun_drag_ring_ = -1;
            sun_hover_ring_ = -1;
            dragging_light_ = false;
            light_drag_active_ = false;
            light_drag_undo_ = false;
        }
        dragging_object_ = false;
        sky_icon_hover_ = false;
        return;
    }

    sky_icon_hover_ = world_.sky().enabled && hitSkyIcon(canvas_x, canvas_y);

    // 太阳方向编辑模式：拖动纬度（南北向）旋转线上的滑块直接调整太阳纬度倾斜。
    if (sun_direction_active_) {
        int ring = -1;
        if (m.left && sun_drag_ring_ >= 0) ring = sun_drag_ring_;
        else if (!hitSunRing(canvas_x, canvas_y, &ring)) ring = -1;
        sun_hover_ring_ = ring;
        if (m.left_pressed) {
            if (ring >= 0) {
                beginSunRingDrag(ring, canvas_x, canvas_y);
                return;
            }
            // 左键点击旋转线之外：退出方向编辑，并继续走下方的正常选择流程，
            // 以便点到物体/光源时直接替换选中（而不是先取消太阳再点一次）。
            sun_direction_active_ = false;
            sun_drag_ring_ = -1;
            sun_hover_ring_ = -1;
        } else {
            if (m.left && sun_drag_ring_ >= 0) {
                updateSunRingDrag(canvas_x, canvas_y);
                return;
            }
            if (!m.left) sun_drag_ring_ = -1;
            return;
        }
    }

    // 正在拖动点光源：优先处理，不让物体/放置逻辑抢走输入
    if (m.left && dragging_light_) {
        light_drag_accum_ += std::fabs(static_cast<float>(m.delta_x)) + std::fabs(static_cast<float>(m.delta_y));
        if (!light_drag_active_ && light_drag_accum_ > 4.0f) light_drag_active_ = true;
        if (light_drag_active_ && hover_valid_ && selected_light_ >= 0 && selected_light_ < light_count) {
            core::Light& light = world_.lights()[static_cast<size_t>(selected_light_)];
            core::Vec3 target = hover_point_ + light_drag_offset_;
            if (core::length(target - light.position) > 0.01f) {
                if (!light_drag_undo_) {
                    pushUndo(Str::UndoMoveLight);
                    light_drag_undo_ = true;
                }
                light.position = target;
                setStatus(trf(Str::StatusLightMoved, selected_light_ + 1, static_cast<double>(target.x),
                              static_cast<double>(target.y), static_cast<double>(target.z)));
            }
        }
        if (!m.left) {
            dragging_light_ = false;
            light_drag_active_ = false;
            light_drag_undo_ = false;
        }
        return;
    }

    // 悬停高亮：鼠标压在某个坐标轴 / 旋转环上时提示
    gizmo_axis_ = (m.left && gizmo_drag_axis_ >= 0) ? gizmo_drag_axis_ : pickGizmoAxis(canvas_x, canvas_y);

    // 正在拖动 gizmo：整段拖动只管这一件事
    if (m.left && gizmo_drag_axis_ >= 0) {
        updateGizmoDrag(canvas_x, canvas_y);
        return;
    }

    if (m.left_pressed) {
        // 天空/云朵图标：点击选中天空效果并展示云层参数面板。
        if (world_.sky().enabled && hitSkyIcon(canvas_x, canvas_y)) {
            sky_selected_ = true;
            sun_selected_ = false;
            sun_direction_active_ = false;
            sun_drag_ring_ = -1;
            sun_hover_ring_ = -1;
            selected_object_id_ = 0;
            selected_light_ = -1;
            light_axes_hidden_ = false;
            dragging_object_ = false;
            dragging_light_ = false;
            light_drag_active_ = false;
            object_category_ = ObjectCategory::Light;
            setStatus(tr(Str::StatusSkySelected));
            return;
        }
        // 太阳方向柄：点击进入太阳方向编辑模式，显示纬度（南北向）旋转线。
        if (show_light_gizmos_ && world_.sun().enabled) {
            float shx = 0.0f, shy = 0.0f;
            bool hit_sun = false;
            if (sunDirectionHandleScreen(&shx, &shy)) {
                const float dx = static_cast<float>(canvas_x) - shx;
                const float dy = static_cast<float>(canvas_y) - shy;
                hit_sun = dx * dx + dy * dy <= 14.0f * 14.0f;
            }
            float icx = 0.0f, icy = 0.0f;
            if (!hit_sun && projectToCanvas(sunIconCenter(), &icx, &icy)) {
                const float dx = static_cast<float>(canvas_x) - icx;
                const float dy = static_cast<float>(canvas_y) - icy;
                hit_sun = dx * dx + dy * dy <= 18.0f * 18.0f;
            }
            if (hit_sun) {
                sun_selected_ = true;
                sun_direction_active_ = true;
                sky_selected_ = false;
                selected_object_id_ = 0;
                selected_light_ = -1;
                light_axes_hidden_ = false;
                dragging_object_ = false;
                dragging_light_ = false;
                light_drag_active_ = false;
                // 太阳参数面板在光源分类下展示。
                object_category_ = ObjectCategory::Light;
                const core::Vec3 dir = world_.sun().direction;
                setStatus(trf(Str::StatusSunDirection, static_cast<double>(dir.x), static_cast<double>(dir.y),
                              static_cast<double>(dir.z)));
                return;
            }
        }
        // 方向柄激活前点击方向柄会切换到方向编辑模式；激活后该位置由 XYZ 轴接管交互。
        if (!light_axes_hidden_ && selected_light_ >= 0 && selected_light_ < light_count) {
            float hx = 0.0f, hy = 0.0f;
            if (lightDirectionHandleScreen(&hx, &hy)) {
                const float dx = static_cast<float>(canvas_x) - hx;
                const float dy = static_cast<float>(canvas_y) - hy;
                if (dx * dx + dy * dy <= 14.0f * 14.0f) {
                    light_axes_hidden_ = true;
                    return;
                }
            }
        }

        // 优先命中 gizmo 的轴（只有已选中物体时才有）
        int axis = pickGizmoAxis(canvas_x, canvas_y);
        if (axis >= 0) {
            beginGizmoDrag(axis, canvas_x, canvas_y);
            setStatus(tr(Str::HintGizmo));
            return;
        }

        // 优先命中选中光源范围球上的白色手柄：按下后可拖动调整辐射半径。
        if (selected_light_ >= 0 && selected_light_ < light_count) {
            float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
            if (lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) {
                const float dx = static_cast<float>(canvas_x) - hx;
                const float dy = static_cast<float>(canvas_y) - hy;
                if (dx * dx + dy * dy <= 14.0f * 14.0f) {
                    dragging_light_radius_ = true;
                    light_radius_undo_ = false;
                    return;
                }
            }
        }

        // Shift + 左键：沿用原光源工具的手势，在地面落点新建点光源（仅非放置模式）
        if (input_.shift && hover_valid_ && !place_enabled_) {
            pushUndo(Str::UndoAddLight);
            world_.addLight(place_light_type_, lightPlacementPosition());
            selected_light_ = light_count;
            selected_object_id_ = 0;
            sun_selected_ = false;
            sky_selected_ = false;
            sun_direction_active_ = false;
            object_category_ = ObjectCategory::Light;
            light_axes_hidden_ = false;
            if (transform_mode_ == TransformMode::Scale) transform_mode_ = TransformMode::Move;
            dragging_light_ = false;
            light_drag_active_ = false;
            setStatus(trf(Str::StatusLightAdded, selected_light_ + 1));
            return;
        }

        // 点击点光源：只选中并抓取，指针移动超过阈值才真正拖动。
        int picked_light = -1;
        if (pickLight(canvas_x, canvas_y, &picked_light)) {
            selected_light_ = picked_light;
            selected_object_id_ = 0;
            sun_selected_ = false;
            sky_selected_ = false;
            sun_direction_active_ = false;
            sun_drag_ring_ = -1;
            sun_hover_ring_ = -1;
            object_category_ = ObjectCategory::Light;
            light_axes_hidden_ = false;
            if (transform_mode_ == TransformMode::Scale) transform_mode_ = TransformMode::Move;
            dragging_light_ = true;
            light_drag_active_ = false;
            light_drag_undo_ = false;
            light_drag_accum_ = 0.0f;
            const core::Light& light = world_.lights()[static_cast<size_t>(picked_light)];
            light_drag_offset_ = hover_valid_
                                     ? (light.position - hover_point_)
                                     : core::Vec3(0.0f, std::max(6.0f, light.position.y), 0.0f);
            setStatus(trf(Str::StatusLightSelected, picked_light + 1));
            return;
        }

        int picked = 0;
        if (pickObject(canvas_x, canvas_y, &picked)) {
            selected_object_id_ = picked;
            selected_light_ = -1;
            sun_selected_ = false;
            sky_selected_ = false;
            sun_direction_active_ = false;
            sun_drag_ring_ = -1;
            sun_hover_ring_ = -1;
            light_axes_hidden_ = false;
            if (object_category_ == ObjectCategory::Light) object_category_ = ObjectCategory::Basic;
            core::Actor* obj = world_.findActor(picked);
            if (obj && hover_valid_) {
                dragging_object_ = true;
                drag_start_object_pos_ = obj->position();
                drag_start_hit_ = hover_point_;
            }
            setStatus(trf(Str::StatusObjectSelected, picked));
        } else if (hover_valid_ && place_enabled_) {
            if (object_category_ == ObjectCategory::Light) {
                pushUndo(Str::UndoAddLight);
                world_.addLight(place_light_type_, lightPlacementPosition());
                selected_light_ = static_cast<int>(world_.lights().size()) - 1;
                selected_object_id_ = 0;
                sun_selected_ = false;
                sky_selected_ = false;
                sun_direction_active_ = false;
                light_axes_hidden_ = false;
                dragging_light_ = false;
                light_drag_active_ = false;
                setStatus(trf(Str::StatusLightAdded, selected_light_ + 1));
            } else {
                pushUndo(Str::UndoPlaceObject);
                core::Vec3 position = hover_point_ + core::Vec3(0.0f, place_size_ * 0.5f, 0.0f);
                core::Actor& obj = world_.spawnPrimitive(place_kind_, position);
                obj.setScale(core::Vec3(place_size_));
                obj.setRotation(core::Vec3(0.0f, place_rotation_y_, 0.0f));
                obj.setColor(core::Vec3(0.82f, 0.80f, 0.78f));
                selected_object_id_ = obj.id();
                selected_light_ = -1;
                sun_selected_ = false;
                sky_selected_ = false;
                sun_direction_active_ = false;
                dragging_object_ = false;
                setStatus(trf(Str::StatusObjectPlaced, primitiveLabel(static_cast<int>(place_kind_)), obj.id()));
            }
        } else {
            // 左键点空地：取消所有选中（物体/光源/太阳/天空），并退出太阳方向编辑。
            selected_object_id_ = 0;
            selected_light_ = -1;
            sun_selected_ = false;
            sky_selected_ = false;
            sun_direction_active_ = false;
            sun_drag_ring_ = -1;
            sun_hover_ring_ = -1;
            light_axes_hidden_ = false;
            dragging_object_ = false;
            if (place_enabled_) {
                // 左键取消放置模式（原先由右键触发）。
                place_enabled_ = false;
                setStatus(tr(Str::StatusPlacementCancelled));
            }
        }
    }

    if (m.left && dragging_object_) {
        core::Actor* obj = world_.findActor(selected_object_id_);
        if (obj && hover_valid_) {
            core::Vec3 delta = hover_point_ - drag_start_hit_;
            obj->setPosition(drag_start_object_pos_ + core::Vec3(delta.x, 0.0f, delta.z));
        }
    }
    if (!m.left) {
        dragging_object_ = false;
        gizmo_drag_axis_ = -1;
        gizmo_drag_direction_ = false;
        gizmo_drag_undo_ = false;
        dragging_light_ = false;
        light_drag_active_ = false;
        light_drag_undo_ = false;
    }
}

bool EditorApp::pickLight(int canvas_x, int canvas_y, int* out_light_index) const {
    const auto& lights = world_.lights();
    if (lights.empty()) return false;

    // 屏幕空间命中：光源本体是小光点，用 20px 半径做拾取最直观。
    core::Mat4 vp = camera_.projection() * camera_.view();
    const float radius = 20.0f;
    float best = radius * radius;
    int best_index = -1;
    for (int i = 0; i < static_cast<int>(lights.size()); ++i) {
        core::Vec4 clip = vp * core::Vec4(lights[i].position, 1.0f);
        if (clip.w <= 0.001f) continue;
        float sx = (clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(canvas_.w);
        float sy = (0.5f - clip.y / clip.w * 0.5f) * static_cast<float>(canvas_.h);
        float dx = sx - static_cast<float>(canvas_x);
        float dy = sy - static_cast<float>(canvas_y);
        float d2 = dx * dx + dy * dy;
        if (d2 < best) {
            best = d2;
            best_index = i;
        }
    }
    if (best_index >= 0 && out_light_index) *out_light_index = best_index;
    return best_index >= 0;
}

bool EditorApp::pickObject(int canvas_x, int canvas_y, int* out_object_id) const {
    core::Ray ray = camera_.rayFromScreen(canvas_x, canvas_y);
    float best_t = 1e30f;
    int best_id = 0;
    for (const std::shared_ptr<core::Actor>& obj : world_.actors()) {
        if (!obj) continue;
        core::Aabb box = world_.objectBounds(*obj);
        float t = 0.0f;
        if (core::rayAabb(ray, box, &t) && t < best_t) {
            best_t = t;
            best_id = obj->id();
        }
    }
    if (best_id != 0 && out_object_id) *out_object_id = best_id;
    return best_id != 0;
}

int EditorApp::pickHoverObject(int canvas_x, int canvas_y) const {
    core::Ray ray = camera_.rayFromScreen(canvas_x, canvas_y);
    float terrain_t = 1e30f;
    core::Vec3 terrain_hit(0.0f);
    if (world_.terrain().raycast(ray, &terrain_hit)) terrain_t = core::length(terrain_hit - ray.origin);

    float best_t = 1e30f;
    int best_id = 0;
    for (const std::shared_ptr<core::Actor>& obj : world_.actors()) {
        if (!obj) continue;
        core::Aabb box = world_.objectBounds(*obj);
        float t = 0.0f;
        if (core::rayAabb(ray, box, &t) && t < best_t && t <= terrain_t + 0.5f) {
            best_t = t;
            best_id = obj->id();
        }
    }
    return best_id;
}

void EditorApp::pushUndo(Str label) {
    Snapshot snapshot;
    snapshot.heights = world_.terrain().heights();
    snapshot.cells = world_.regions().cells();
    snapshot.actors = world_.cloneActors();
    snapshot.lights = world_.lights();
    snapshot.sun = world_.sun();
    snapshot.sky = world_.sky();
    snapshot.label = label;
    undo_stack_.push_back(std::move(snapshot));
    if (undo_stack_.size() > 24) undo_stack_.erase(undo_stack_.begin());
}

void EditorApp::pushUndoWithSun(Str label, const core::DirectionalLight& sun) {
    Snapshot snapshot;
    snapshot.heights = world_.terrain().heights();
    snapshot.cells = world_.regions().cells();
    snapshot.actors = world_.cloneActors();
    snapshot.lights = world_.lights();
    snapshot.sun = sun;
    snapshot.sky = world_.sky();
    snapshot.label = label;
    undo_stack_.push_back(std::move(snapshot));
    if (undo_stack_.size() > 24) undo_stack_.erase(undo_stack_.begin());
}

void EditorApp::pushUndoWithSky(Str label, const core::SkyEffect& sky) {
    Snapshot snapshot;
    snapshot.heights = world_.terrain().heights();
    snapshot.cells = world_.regions().cells();
    snapshot.actors = world_.cloneActors();
    snapshot.lights = world_.lights();
    snapshot.sun = world_.sun();
    snapshot.sky = sky;
    snapshot.label = label;
    undo_stack_.push_back(std::move(snapshot));
    if (undo_stack_.size() > 24) undo_stack_.erase(undo_stack_.begin());
}

void EditorApp::pollSunUndo() {
    if (!input_.mouse.left && !ui_.isEditingText()) sun_change_active_ = false;
    const core::DirectionalLight& sun = world_.sun();
    const core::DirectionalLight& last = sun_last_state_;
    const bool changed =
        std::fabs(sun.intensity - last.intensity) > 1e-4f ||
        std::fabs(sun.color.x - last.color.x) > 1e-4f ||
        std::fabs(sun.color.y - last.color.y) > 1e-4f ||
        std::fabs(sun.color.z - last.color.z) > 1e-4f ||
        std::fabs(sun.direction.x - last.direction.x) > 1e-4f ||
        std::fabs(sun.direction.y - last.direction.y) > 1e-4f ||
        std::fabs(sun.direction.z - last.direction.z) > 1e-4f;
    if (!changed) return;
    if (!sun_change_active_) {
        pushUndoWithSun(Str::UndoAdjustSun, sun_last_state_);
        sun_change_active_ = true;
    }
    sun_last_state_ = sun;
}

void EditorApp::pollSkyUndo() {
    if (!input_.mouse.left && !ui_.isEditingText()) sky_change_active_ = false;
    const core::CloudSettings& clouds = world_.sky().clouds;
    const core::CloudSettings& last = sky_last_state_.clouds;
    const bool changed =
        std::fabs(clouds.size - last.size) > 1e-4f || std::fabs(clouds.density - last.density) > 1e-4f ||
        std::fabs(clouds.thickness - last.thickness) > 1e-4f ||
        std::fabs(clouds.clarity - last.clarity) > 1e-4f ||
        std::fabs(clouds.color.x - last.color.x) > 1e-4f ||
        std::fabs(clouds.color.y - last.color.y) > 1e-4f ||
        std::fabs(clouds.color.z - last.color.z) > 1e-4f;
    if (!changed) return;
    if (!sky_change_active_) {
        pushUndoWithSky(Str::UndoAdjustSky, sky_last_state_);
        sky_change_active_ = true;
    }
    sky_last_state_ = world_.sky();
}

void EditorApp::undo() {
    if (undo_stack_.empty()) {
        setStatus(tr(Str::StatusNothingToUndo));
        return;
    }
    Snapshot snapshot = undo_stack_.back();
    undo_stack_.pop_back();
    world_.terrain().setHeights(snapshot.heights);
    world_.regions().setCells(snapshot.cells);
    world_.actors() = std::move(snapshot.actors);
    world_.lights() = snapshot.lights;
    if (selected_object_id_ != 0 && world_.findActor(selected_object_id_) == nullptr) selected_object_id_ = 0;
    if (selected_light_ >= static_cast<int>(world_.lights().size())) selected_light_ = -1;
    light_axes_hidden_ = false;
    world_.sun() = snapshot.sun;
    syncSunAngles();
    sun_last_state_ = world_.sun();
    sun_change_active_ = false;
    world_.sky() = snapshot.sky;
    sky_last_state_ = world_.sky();
    sky_change_active_ = false;
    setStatus(trf(Str::StatusUndone, tr(snapshot.label)));
    LOG_FILE_INFO("undo {}", tr(snapshot.label));
}

void EditorApp::exportRenderStats() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const std::string path = "render_stats_" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()) + ".csv";
    std::ofstream out(path);
    out.imbue(std::locale::classic());
    out << "viewport,frame,width,height,mode,draws,triangles,instances,lights,sun_maps,local_faces,readback_bytes,"
           "cpu_ms,gpu_ms,global_ms,near_ms,ground_ms,local_ms,scene_ms,ambient_ms,contact_ms,temporal_ms,bloom_ms,display_ms,resolve_ms,"
           "shadow_reused,shadow_redrawn,cold,projection,geometry,terrain,reassigned,forced,"
           "slot0_light,slot1_light,slot2_light,slot3_light,debug_slot,debug_selection,debug_score\n";
    auto write = [&](const char* name, const core::RenderProfile& stats) {
        out << name << ',' << stats.frame << ',' << stats.width << ',' << stats.height << ','
            << static_cast<int>(stats.mode) << ',' << stats.draws << ',' << stats.triangles << ',' << stats.instances
            << ',' << stats.lights << ',' << stats.sun_maps << ',' << stats.local_faces << ',' << stats.readback_bytes
            << ',' << stats.cpu_ms << ',';
        if (stats.gpu_ms >= 0.0) out << stats.gpu_ms;
        for (double ms : stats.pass_ms) {
            out << ',';
            if (stats.gpu_ms >= 0.0) out << ms;
        }
        const auto& s = stats.shadows;
        out << ',' << s.reused << ',' << s.redrawn << ',' << s.cold << ',' << s.projection << ',' << s.geometry
            << ',' << s.terrain << ',' << s.reassigned << ',' << s.forced;
        for (int index : s.lights) out << ',' << index;
        out << ',' << s.debug_slot << ',' << static_cast<int>(s.debug_selection) << ',' << s.debug_score << '\n';
    };
    write("editor", render_result_.profile);
    if (play_window_.handle() && play_render_result_.profile.frame) write("play", play_render_result_.profile);
    out.close();
    setStatus(out ? trf(Str::RenderSaved, path.c_str()) : std::string(tr(Str::RenderFailed)));
}

void EditorApp::exportScreenshot(const std::string& path) {
    if (core::writePngBgra(path, window_.surface(), window_.width(), window_.height()) == 0) {
        LOG_FILE_INFO("screenshot written: {}", path);
        setStatus(trf(Str::StatusScreenshot, path.c_str()));
    } else {
        LOG_FILE_ERROR("failed to write screenshot {}", path);
    }
}

void EditorApp::syncSunAngles() {
    sunAnglesFromDirection(world_.sun().direction, &sun_north_south_, &sun_elevation_);
    syncSolarFromDirection();
}

}  // namespace editor
}  // namespace cec
