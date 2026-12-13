#include "EditorApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "cec/core/Image.h"
#include "cec/core/Log.h"

namespace cec {
namespace editor {

std::string formatString(const char* fmt, ...);
void textf(Ui& ui, int x, int y, Rgba color, int size, const char* fmt, ...);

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

    if (!canvas_.contains(m.x, m.y)) {
        if (!m.left) gizmo_drag_axis_ = -1;
        dragging_object_ = false;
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
        // 优先命中 gizmo 的轴（只有已选中物体时才有）
        int axis = pickGizmoAxis(canvas_x, canvas_y);
        if (axis >= 0) {
            beginGizmoDrag(axis, canvas_x, canvas_y);
            setStatus(tr(Str::HintGizmo));
            return;
        }

        int picked = 0;
        if (pickObject(m.x - canvas_.x, m.y - canvas_.y, &picked)) {
            selected_object_id_ = picked;
            core::SceneObject* obj = world_.findObject(picked);
            if (obj && hover_valid_) {
                dragging_object_ = true;
                drag_start_object_pos_ = obj->position;
                drag_start_hit_ = hover_point_;
            }
            setStatus(trf(Str::StatusObjectSelected, picked));
        } else if (hover_valid_ && place_enabled_) {
            pushUndo(Str::UndoPlaceObject);
            core::Vec3 position = hover_point_ + core::Vec3(0.0f, place_size_ * 0.5f, 0.0f);
            core::SceneObject& obj = world_.addObject(place_kind_, position);
            obj.scale = core::Vec3(place_size_);
            obj.color = core::Vec3(0.82f, 0.80f, 0.78f);
            selected_object_id_ = obj.id;
            dragging_object_ = false;
            setStatus(trf(Str::StatusObjectPlaced, primitiveLabel(static_cast<int>(place_kind_)), obj.id));
        } else {
            // 未选择放置类型时，点空地只是取消选中，绝不会新建物体。
            selected_object_id_ = 0;
            dragging_object_ = false;
        }
    }

    if (m.left && dragging_object_) {
        core::SceneObject* obj = world_.findObject(selected_object_id_);
        if (obj && hover_valid_) {
            core::Vec3 delta = hover_point_ - drag_start_hit_;
            obj->position = drag_start_object_pos_ + core::Vec3(delta.x, 0.0f, delta.z);
        }
    }
    if (!m.left) {
        dragging_object_ = false;
        gizmo_drag_axis_ = -1;
        gizmo_drag_undo_ = false;
    }
}

void EditorApp::handleLightTool() {
    const core::MouseState& m = input_.mouse;
    const int light_count = static_cast<int>(world_.pointLights().size());

    if (!canvas_.contains(m.x, m.y)) {
        if (!m.left) {
            dragging_light_ = false;
            light_drag_active_ = false;
            light_drag_undo_ = false;
        }
        return;
    }

    if (m.left_pressed) {
        // Shift + 左键：只做一件事——新建点光源。
        if (input_.shift && hover_valid_) {
            pushUndo(Str::UndoAddLight);
            world_.addPointLight(hover_point_ + core::Vec3(0.0f, 12.0f, 0.0f));
            selected_light_ = light_count;
            dragging_light_ = false;
            light_drag_active_ = false;
            setStatus(trf(Str::StatusLightAdded, selected_light_ + 1));
            return;
        }

        // 普通左键：只做一件事——选中鼠标下方的那盏灯；此时不动它。
        int picked = -1;
        if (pickLight(m.x - canvas_.x, m.y - canvas_.y, &picked)) {
            selected_light_ = picked;
            dragging_light_ = true;
            light_drag_active_ = false;
            light_drag_undo_ = false;
            light_drag_accum_ = 0.0f;
            const core::PointLight& light = world_.pointLights()[picked];
            // 记录「灯相对光标落点」的偏移，拖动时保持它，灯就不会跳到光标正下方。
            light_drag_offset_ = hover_valid_
                                     ? (light.position - hover_point_)
                                     : core::Vec3(0.0f, std::max(6.0f, light.position.y), 0.0f);
            setStatus(trf(Str::StatusLightSelected, picked + 1));
        } else {
            dragging_light_ = false;
            light_drag_active_ = false;
        }
    }

    // 指针累计移动超过 4px 才认为在拖动，纯点击永远不改变光源位置。
    if (m.left && dragging_light_) {
        light_drag_accum_ += std::fabs(static_cast<float>(m.delta_x)) + std::fabs(static_cast<float>(m.delta_y));
        if (!light_drag_active_ && light_drag_accum_ > 4.0f) light_drag_active_ = true;

        if (light_drag_active_ && hover_valid_ && selected_light_ >= 0 && selected_light_ < light_count) {
            core::PointLight& light = world_.pointLights()[selected_light_];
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
    }

    if (!m.left) {
        dragging_light_ = false;
        light_drag_active_ = false;
        light_drag_undo_ = false;
    }
}

bool EditorApp::pickLight(int canvas_x, int canvas_y, int* out_light_index) const {
    const auto& lights = world_.pointLights();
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
    for (const core::SceneObject& obj : world_.objects()) {
        core::Aabb box = world_.objectBounds(obj);
        float t = 0.0f;
        if (core::rayAabb(ray, box, &t) && t < best_t) {
            best_t = t;
            best_id = obj.id;
        }
    }
    if (best_id != 0 && out_object_id) *out_object_id = best_id;
    return best_id != 0;
}

void EditorApp::pushUndo(Str label) {
    Snapshot snapshot;
    snapshot.heights = world_.terrain().heights();
    snapshot.cells = world_.regions().cells();
    snapshot.label = label;
    undo_stack_.push_back(snapshot);
    if (undo_stack_.size() > 24) undo_stack_.erase(undo_stack_.begin());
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
    setStatus(trf(Str::StatusUndone, tr(snapshot.label)));
    LOG_FILE_INFO("undo {}", tr(snapshot.label));
}

void EditorApp::saveScene(const std::string& path) {
    if (world_.saveScene(path) == 0) {
        setStatus(trf(Str::StatusSceneSaved, path.c_str()));
    } else {
        setStatus(trf(Str::StatusSceneSaveFailed, path.c_str()));
    }
}

void EditorApp::loadScene(const std::string& path) {
    if (world_.loadScene(path) == 0) {
        syncSunAngles();
        const auto& regions = world_.regions().regions();
        active_region_id_ = regions.size() > 1 ? regions[1].id : 0;
        selected_object_id_ = 0;
        selected_light_ = -1;
        undo_stack_.clear();
        setStatus(trf(Str::StatusSceneLoaded, path.c_str()));
    } else {
        setStatus(trf(Str::StatusSceneLoadFailed, path.c_str()));
    }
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
    core::Vec3 to_sun = core::normalize(-world_.sun().direction);
    sun_azimuth_ = std::atan2(to_sun.x, to_sun.z) * core::kRadToDeg;
    if (sun_azimuth_ < 0.0f) sun_azimuth_ += 360.0f;
    sun_elevation_ = std::asin(core::clampf(to_sun.y, -1.0f, 1.0f)) * core::kRadToDeg;
}

}  // namespace editor
}  // namespace cec
