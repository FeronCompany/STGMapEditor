#include "editor/EditorContext.h"
#include "scene/ActorClasses.h"
#include "editor/EditorActors.h"
#include "app/EditorFormat.h"
#include "diagnostics/Log.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace cec {
namespace editor {
void InteractionController::applyTerrainStroke() {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        ctx_->tool.stroke_active_ = false;
        return;
    }
    if (!ctx_->layout.canvas_.contains(m.x, m.y) || !ctx_->interaction.hover_valid_) return;

    if (!ctx_->tool.stroke_active_) {
        ctx_->history.pushUndo(Str::UndoSculpt);
        ctx_->tool.stroke_active_ = true;
        ctx_->tool.flatten_target_ = ctx_->interaction.hover_point_.y;
    }

    core::SculptMode mode = ctx_->tool.sculpt_mode_;
    if (ctx_->input.shift) {
        if (mode == core::SculptMode::Raise) {
            mode = core::SculptMode::Lower;
        } else if (mode == core::SculptMode::Lower) {
            mode = core::SculptMode::Raise;
        }
    }

    float amount = ctx_->tool.brush_strength_ * ctx_->input.delta_time * 6.0f;
    int changed = ctx_->document.world_.terrain().sculpt(ctx_->interaction.hover_point_, ctx_->tool.brush_radius_, amount, mode, ctx_->tool.flatten_target_);
    if (changed > 0) {
        ctx_->status.setStatus(trf(Str::StatusSculpt, tr(sculptModeLabel(static_cast<int>(mode))), changed,
                      static_cast<double>(ctx_->interaction.hover_point_.y)));
    }
}

void InteractionController::applyRegionStroke() {
    const core::MouseState& m = ctx_->input.mouse;
    if (!m.left) {
        ctx_->tool.stroke_active_ = false;
        return;
    }
    if (!ctx_->layout.canvas_.contains(m.x, m.y) || !ctx_->interaction.hover_valid_) return;

    if (!ctx_->tool.stroke_active_) {
        ctx_->history.pushUndo(Str::UndoPaintRegion);
        ctx_->tool.stroke_active_ = true;
    }

    int region_id = ctx_->input.shift ? 0 : ctx_->tool.active_region_id_;
    int painted = ctx_->document.world_.regions().paintWorld(ctx_->document.world_.terrain(), ctx_->interaction.hover_point_, ctx_->tool.brush_radius_, region_id);
    if (painted > 0) {
        const core::RegionInfo* info = ctx_->document.world_.regions().find(region_id);
        ctx_->status.setStatus(trf(Str::StatusPaint, info ? info->name.c_str() : tr(Str::NameNone), painted));
    }
}

void InteractionController::handleObjectTool() {
    const core::MouseState& m = ctx_->input.mouse;
    const int canvas_x = m.x - ctx_->layout.canvas_.x;
    const int canvas_y = m.y - ctx_->layout.canvas_.y;
    const int light_count = static_cast<int>(ctx_->document.world_.lights().size());

    // 正在拖动光源范围球手柄：按鼠标到光源中心投影的距离调整辐射半径。
    if (ctx_->interaction.ctx_->interaction.dragging_light_radius_) {
        if (!m.left) {
            ctx_->interaction.ctx_->interaction.dragging_light_radius_ = false;
            ctx_->interaction.light_radius_undo_ = false;
            return;
        }
        if (ctx_->selection.selected_light_ >= 0 && ctx_->selection.selected_light_ < light_count) {
            core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(ctx_->selection.selected_light_)];
            const float max_radius = core::maxLightRange(light.type);
            float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
            if (ctx_->viewport.lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) {
                const float dx = static_cast<float>(canvas_x) - cx;
                const float dy = static_cast<float>(canvas_y) - cy;
                const float radius = core::clampf(std::sqrt(dx * dx + dy * dy) / std::max(ppm, 1e-4f), 5.0f,
                                                  max_radius);
                if (std::fabs(radius - light.radius) > 0.01f) {
                    if (!ctx_->interaction.light_radius_undo_) {
                        ctx_->history.pushUndo(Str::UndoResizeLight);
                        ctx_->interaction.light_radius_undo_ = true;
                    }
                    light.radius = radius;
                    ctx_->status.setStatus(trf(Str::StatusLightRadius, ctx_->selection.selected_light_ + 1, static_cast<double>(radius)));
                }
            }
        }
        return;
    }

    // 正在直接拖动方向手柄：按鼠标位移在相机平面内旋转方向，拖动时阴影立即更新。
    if (ctx_->interaction.light_direction_drag_) {
        if (!m.left) {
            ctx_->interaction.light_direction_drag_ = false;
            if (!ctx_->interaction.ctx_->interaction.light_direction_drag_moved_) {
                // 单击不拖动：沿用原行为，切到方向轴模式。
                ctx_->interaction.light_axes_hidden_ = true;
            }
            ctx_->interaction.ctx_->interaction.light_direction_drag_moved_ = false;
            ctx_->interaction.ctx_->interaction.light_direction_drag_undo_ = false;
            return;
        }
        const float dx = static_cast<float>(m.x - ctx_->interaction.ctx_->interaction.light_direction_drag_x_);
        const float dy = static_cast<float>(m.y - ctx_->interaction.ctx_->interaction.light_direction_drag_y_);
        if (!ctx_->interaction.ctx_->interaction.light_direction_drag_moved_ && std::fabs(dx) + std::fabs(dy) <= 2.0f) return;
        if (ctx_->selection.selected_light_ < 0 || ctx_->selection.selected_light_ >= light_count) return;
        core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(ctx_->selection.selected_light_)];
        if (light.type == core::LightType::Point) return;
        if (!ctx_->interaction.ctx_->interaction.light_direction_drag_moved_) {
            if (!ctx_->interaction.ctx_->interaction.light_direction_drag_undo_) {
                ctx_->history.pushUndo(Str::UndoTransformLight);
                ctx_->interaction.ctx_->interaction.light_direction_drag_undo_ = true;
            }
            ctx_->interaction.ctx_->interaction.light_direction_drag_moved_ = true;
        }
        const core::Vec3 forward = core::normalize(ctx_->view.camera_.target - ctx_->view.camera_.position());
        core::Vec3 right = core::cross(forward, core::Vec3(0.0f, 1.0f, 0.0f));
        if (core::length(right) < 1e-4f) right = core::Vec3(1.0f, 0.0f, 0.0f);
        right = core::normalize(right);
        const core::Vec3 up = core::normalize(core::cross(right, forward));
        auto rotateAxis = [](const core::Vec3& v, const core::Vec3& axis, float angle) {
            const float c = std::cos(angle), s = std::sin(angle);
            return v * c + core::cross(axis, v) * s + axis * (core::dot(axis, v) * (1.0f - c));
        };
        const float k = 0.008f;
        core::Vec3 dir = rotateAxis(ctx_->interaction.ctx_->interaction.light_direction_drag_start_, up, -dx * k);
        dir = rotateAxis(dir, right, -dy * k);
        if (core::length(dir) > 1e-5f) {
            dir = core::normalize(dir);
            const core::Vec3 old = light.direction;
            light.direction = dir;
            if (core::length(dir - old) > 1e-5f) {
                ctx_->status.setStatus(trf(Str::StatusLightDirection, ctx_->selection.selected_light_ + 1, static_cast<double>(dir.x),
                              static_cast<double>(dir.y), static_cast<double>(dir.z)));
            }
        }
        return;
    }

    if (!ctx_->layout.canvas_.contains(m.x, m.y)) {
        if (!m.left) {
            ctx_->interaction.gizmo_drag_axis_ = -1;
            ctx_->interaction.gizmo_drag_direction_ = false;
            ctx_->sun_sky.sun_drag_ring_ = -1;
            ctx_->sun_sky.sun_hover_ring_ = -1;
            ctx_->interaction.dragging_light_ = false;
            ctx_->interaction.light_drag_active_ = false;
            ctx_->interaction.light_drag_undo_ = false;
        }
        ctx_->interaction.dragging_object_ = false;
        ctx_->interaction.sky_icon_hover_ = false;
        return;
    }

    ctx_->interaction.sky_icon_hover_ = ctx_->document.world_.sky().enabled && ctx_->viewport.hitSkyIcon(canvas_x, canvas_y);

    // 太阳方向编辑模式：拖动纬度（南北向）旋转线上的滑块直接调整太阳纬度倾斜。
    if (ctx_->sun_sky.sun_direction_active_) {
        int ring = -1;
        if (m.left && ctx_->sun_sky.sun_drag_ring_ >= 0) ring = ctx_->sun_sky.sun_drag_ring_;
        else if (!ctx_->viewport.hitSunRing(canvas_x, canvas_y, &ring)) ring = -1;
        ctx_->sun_sky.sun_hover_ring_ = ring;
        if (m.left_pressed) {
            if (ring >= 0) {
                ctx_->viewport.beginSunRingDrag(ring, canvas_x, canvas_y);
                return;
            }
            // 左键点击旋转线之外：退出方向编辑，并继续走下方的正常选择流程，
            // 以便点到物体/光源时直接替换选中（而不是先取消太阳再点一次）。
            ctx_->sun_sky.sun_direction_active_ = false;
            ctx_->sun_sky.sun_drag_ring_ = -1;
            ctx_->sun_sky.sun_hover_ring_ = -1;
        } else {
            if (m.left && ctx_->sun_sky.sun_drag_ring_ >= 0) {
                ctx_->viewport.updateSunRingDrag(canvas_x, canvas_y);
                return;
            }
            if (!m.left) ctx_->sun_sky.sun_drag_ring_ = -1;
            return;
        }
    }

    // 正在拖动点光源：优先处理，不让物体/放置逻辑抢走输入
    if (m.left && ctx_->interaction.dragging_light_) {
        ctx_->interaction.light_drag_accum_ += std::fabs(static_cast<float>(m.delta_x)) + std::fabs(static_cast<float>(m.delta_y));
        if (!ctx_->interaction.light_drag_active_ && ctx_->interaction.light_drag_accum_ > 4.0f) ctx_->interaction.light_drag_active_ = true;
        if (ctx_->interaction.light_drag_active_ && ctx_->interaction.hover_valid_ && ctx_->selection.selected_light_ >= 0 && ctx_->selection.selected_light_ < light_count) {
            core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(ctx_->selection.selected_light_)];
            core::Vec3 target = ctx_->interaction.hover_point_ + ctx_->interaction.light_drag_offset_;
            if (core::length(target - light.position) > 0.01f) {
                if (!ctx_->interaction.light_drag_undo_) {
                    ctx_->history.pushUndo(Str::UndoMoveLight);
                    ctx_->interaction.light_drag_undo_ = true;
                }
                light.position = target;
                ctx_->status.setStatus(trf(Str::StatusLightMoved, ctx_->selection.selected_light_ + 1, static_cast<double>(target.x),
                              static_cast<double>(target.y), static_cast<double>(target.z)));
            }
        }
        if (!m.left) {
            ctx_->interaction.dragging_light_ = false;
            ctx_->interaction.light_drag_active_ = false;
            ctx_->interaction.light_drag_undo_ = false;
        }
        return;
    }

    // 悬停高亮：鼠标压在某个坐标轴 / 旋转环上时提示
    ctx_->interaction.gizmo_axis_ = (m.left && ctx_->interaction.gizmo_drag_axis_ >= 0) ? ctx_->interaction.gizmo_drag_axis_ : ctx_->viewport.pickGizmoAxis(canvas_x, canvas_y);

    // 正在拖动 gizmo：整段拖动只管这一件事
    if (m.left && ctx_->interaction.gizmo_drag_axis_ >= 0) {
        ctx_->viewport.updateGizmoDrag(canvas_x, canvas_y);
        return;
    }

    if (m.left_pressed) {
        // 天空/云朵图标：点击选中天空效果并展示云层参数面板。
        if (ctx_->document.world_.sky().enabled && ctx_->viewport.hitSkyIcon(canvas_x, canvas_y)) {
            ctx_->selection.sky_selected_ = true;
            ctx_->selection.sun_selected_ = false;
            ctx_->sun_sky.sun_direction_active_ = false;
            ctx_->sun_sky.sun_drag_ring_ = -1;
            ctx_->sun_sky.sun_hover_ring_ = -1;
            ctx_->selection.selected_object_id_ = 0;
            ctx_->selection.selected_light_ = -1;
            ctx_->interaction.light_axes_hidden_ = false;
            ctx_->interaction.dragging_object_ = false;
            ctx_->interaction.dragging_light_ = false;
            ctx_->interaction.light_drag_active_ = false;
            ctx_->tool.object_category_ = ObjectCategory::Light;
            ctx_->dock.openParamPanel();
            ctx_->status.setStatus(tr(Str::StatusSkySelected));
            return;
        }
        // 太阳方向柄：点击进入太阳方向编辑模式，显示纬度（南北向）旋转线。
        if (ctx_->view.show_light_gizmos_ && ctx_->document.world_.sun().enabled) {
            float shx = 0.0f, shy = 0.0f;
            bool hit_sun = false;
            if (ctx_->viewport.sunDirectionHandleScreen(&shx, &shy)) {
                const float dx = static_cast<float>(canvas_x) - shx;
                const float dy = static_cast<float>(canvas_y) - shy;
                hit_sun = dx * dx + dy * dy <= 14.0f * 14.0f;
            }
            float icx = 0.0f, icy = 0.0f;
            if (!hit_sun && ctx_->viewport.projectToCanvas(ctx_->viewport.sunIconCenter(), &icx, &icy)) {
                const float dx = static_cast<float>(canvas_x) - icx;
                const float dy = static_cast<float>(canvas_y) - icy;
                hit_sun = dx * dx + dy * dy <= 60.0f * 60.0f;
            }
            if (hit_sun) {
                ctx_->selection.sun_selected_ = true;
                ctx_->sun_sky.sun_direction_active_ = true;
                ctx_->selection.sky_selected_ = false;
                ctx_->selection.selected_object_id_ = 0;
                ctx_->selection.selected_light_ = -1;
                ctx_->interaction.light_axes_hidden_ = false;
                ctx_->interaction.dragging_object_ = false;
                ctx_->interaction.dragging_light_ = false;
                ctx_->interaction.light_drag_active_ = false;
                // 太阳参数面板在光源分类下展示，并自动切到参数面板。
                ctx_->tool.object_category_ = ObjectCategory::Light;
                ctx_->dock.openParamPanel();
                const core::Vec3 dir = core::axisVectorFromInternal(ctx_->document.axisMode(), ctx_->document.world_.sun().direction);
                ctx_->status.setStatus(trf(Str::StatusSunDirection, static_cast<double>(dir.x), static_cast<double>(dir.y),
                              static_cast<double>(dir.z)));
                return;
            }
        }
        // 方向柄：按下后可直接拖动旋转；单击不拖动时再切到 XYZ 轴模式。
        if (!ctx_->interaction.light_axes_hidden_ && ctx_->selection.selected_light_ >= 0 && ctx_->selection.selected_light_ < light_count) {
            float hx = 0.0f, hy = 0.0f;
            if (ctx_->viewport.lightDirectionHandleScreen(&hx, &hy)) {
                const float dx = static_cast<float>(canvas_x) - hx;
                const float dy = static_cast<float>(canvas_y) - hy;
                if (dx * dx + dy * dy <= 14.0f * 14.0f) {
                    const core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(ctx_->selection.selected_light_)];
                    if (light.type == core::LightType::Point) {
                        ctx_->interaction.light_axes_hidden_ = true;
                        return;
                    }
                    ctx_->interaction.light_direction_drag_ = true;
                    ctx_->interaction.ctx_->interaction.light_direction_drag_moved_ = false;
                    ctx_->interaction.ctx_->interaction.light_direction_drag_undo_ = false;
                    ctx_->interaction.ctx_->interaction.light_direction_drag_x_ = m.x;
                    ctx_->interaction.ctx_->interaction.light_direction_drag_y_ = m.y;
                    ctx_->interaction.ctx_->interaction.light_direction_drag_start_ = light.direction;
                    return;
                }
            }
        }

        // 优先命中 gizmo 的轴（只有已选中物体时才有）
        int axis = ctx_->viewport.pickGizmoAxis(canvas_x, canvas_y);
        if (axis >= 0) {
            ctx_->viewport.beginGizmoDrag(axis, canvas_x, canvas_y);
            ctx_->status.setStatus(tr(Str::HintGizmo));
            return;
        }

        // 优先命中选中光源范围球上的白色手柄：按下后可拖动调整辐射半径。
        if (ctx_->selection.selected_light_ >= 0 && ctx_->selection.selected_light_ < light_count) {
            float cx = 0.0f, cy = 0.0f, hx = 0.0f, hy = 0.0f, ppm = 1.0f;
            if (ctx_->viewport.lightRangeHandleScreen(&cx, &cy, &hx, &hy, &ppm)) {
                const float dx = static_cast<float>(canvas_x) - hx;
                const float dy = static_cast<float>(canvas_y) - hy;
                if (dx * dx + dy * dy <= 14.0f * 14.0f) {
                    ctx_->interaction.ctx_->interaction.dragging_light_radius_ = true;
                    ctx_->interaction.light_radius_undo_ = false;
                    return;
                }
            }
        }

        // Shift + 左键：沿用原光源工具的手势，在地面落点新建点光源（仅非放置模式）
        if (ctx_->input.shift && ctx_->interaction.hover_valid_ && !ctx_->placement.place_enabled_) {
            ctx_->history.pushUndo(Str::UndoAddLight);
            ctx_->document.world_.addLight(ctx_->placement.place_light_type_, ctx_->viewport.lightPlacementPosition());
            ctx_->selection.selected_light_ = light_count;
            ctx_->selection.selected_object_id_ = 0;
            ctx_->selection.sun_selected_ = false;
            ctx_->selection.sky_selected_ = false;
            ctx_->sun_sky.sun_direction_active_ = false;
            ctx_->tool.object_category_ = ObjectCategory::Light;
            ctx_->dock.openParamPanel();
            ctx_->interaction.light_axes_hidden_ = false;
            if (ctx_->tool.transform_mode_ == TransformMode::Scale) ctx_->tool.transform_mode_ = TransformMode::Move;
            ctx_->interaction.dragging_light_ = false;
            ctx_->interaction.light_drag_active_ = false;
            ctx_->status.setStatus(trf(Str::StatusLightAdded, ctx_->selection.selected_light_ + 1));
            return;
        }

        // 点击点光源：只选中并抓取，指针移动超过阈值才真正拖动。
        int picked_light = -1;
        if (pickLight(canvas_x, canvas_y, &picked_light)) {
            ctx_->selection.selected_light_ = picked_light;
            ctx_->selection.selected_object_id_ = 0;
            ctx_->selection.sun_selected_ = false;
            ctx_->selection.sky_selected_ = false;
            ctx_->sun_sky.sun_direction_active_ = false;
            ctx_->sun_sky.sun_drag_ring_ = -1;
            ctx_->sun_sky.sun_hover_ring_ = -1;
            ctx_->tool.object_category_ = ObjectCategory::Light;
            ctx_->dock.openParamPanel();
            ctx_->interaction.light_axes_hidden_ = false;
            if (ctx_->tool.transform_mode_ == TransformMode::Scale) ctx_->tool.transform_mode_ = TransformMode::Move;
            ctx_->interaction.dragging_light_ = true;
            ctx_->interaction.light_drag_active_ = false;
            ctx_->interaction.light_drag_undo_ = false;
            ctx_->interaction.light_drag_accum_ = 0.0f;
            const core::Light& light = ctx_->document.world_.lights()[static_cast<size_t>(picked_light)];
            ctx_->interaction.light_drag_offset_ = ctx_->interaction.hover_valid_
                                     ? (light.position - ctx_->interaction.hover_point_)
                                     : core::Vec3(0.0f, std::max(6.0f, light.position.y), 0.0f);
            ctx_->status.setStatus(trf(Str::StatusLightSelected, picked_light + 1));
            return;
        }

        int picked = 0;
        if (pickObject(canvas_x, canvas_y, &picked)) {
            ctx_->selection.selected_object_id_ = picked;
            ctx_->selection.selected_light_ = -1;
            ctx_->selection.sun_selected_ = false;
            ctx_->selection.sky_selected_ = false;
            ctx_->sun_sky.sun_direction_active_ = false;
            ctx_->sun_sky.sun_drag_ring_ = -1;
            ctx_->sun_sky.sun_hover_ring_ = -1;
            ctx_->interaction.light_axes_hidden_ = false;
            if (ctx_->tool.object_category_ == ObjectCategory::Light) ctx_->tool.object_category_ = ObjectCategory::Basic;
            ctx_->dock.openParamPanel();
            core::Actor* obj = ctx_->document.world_.findActor(picked);
            if (obj && ctx_->interaction.hover_valid_) {
                ctx_->interaction.dragging_object_ = true;
                ctx_->interaction.drag_start_object_pos_ = obj->position();
                ctx_->interaction.drag_start_hit_ = ctx_->interaction.hover_point_;
            }
            ctx_->status.setStatus(trf(Str::StatusObjectSelected, picked));
        } else if (ctx_->interaction.hover_valid_ && ctx_->placement.place_enabled_) {
            if (!ctx_->placement.place_custom_class_key_.empty()) {
                ctx_->history.pushUndo(Str::UndoPlaceObject);
                std::shared_ptr<core::Actor> actor = ctx_->document.createActorForClass(ctx_->placement.place_custom_class_key_);
                if (!actor) actor = std::make_shared<core::Actor>();
                actor->setRotation(core::Vec3(0.0f, ctx_->placement.place_rotation_y_, 0.0f));
                const core::Aabb bounds = ctx_->document.world_.objectBounds(*actor);
                const core::Vec3 position = ctx_->interaction.hover_point_ + core::Vec3(0.0f, -bounds.min.y * actor->scale().y, 0.0f);
                actor->setPosition(position);
                core::Actor& placed_actor = ctx_->document.world_.addActor(actor);
                const core::ActorClassInfo* info = core::findActorClass(ctx_->placement.place_custom_class_key_);
                const std::string label = info ? info->display_name : ctx_->placement.place_custom_class_key_;
                ctx_->selection.selected_object_id_ = placed_actor.id();
                ctx_->selection.selected_light_ = -1;
                ctx_->selection.sun_selected_ = false;
                ctx_->selection.sky_selected_ = false;
                ctx_->sun_sky.sun_direction_active_ = false;
                ctx_->interaction.dragging_object_ = false;
                ctx_->dock.openParamPanel();
                ctx_->status.setStatus(trf(Str::StatusObjectPlaced, label.c_str(), placed_actor.id()));
            } else if (ctx_->tool.object_category_ == ObjectCategory::Light) {
                ctx_->history.pushUndo(Str::UndoAddLight);
                ctx_->document.world_.addLight(ctx_->placement.place_light_type_, ctx_->viewport.lightPlacementPosition());
                ctx_->selection.selected_light_ = static_cast<int>(ctx_->document.world_.lights().size()) - 1;
                ctx_->selection.selected_object_id_ = 0;
                ctx_->selection.sun_selected_ = false;
                ctx_->selection.sky_selected_ = false;
                ctx_->sun_sky.sun_direction_active_ = false;
                ctx_->interaction.light_axes_hidden_ = false;
                ctx_->interaction.dragging_light_ = false;
                ctx_->interaction.light_drag_active_ = false;
                ctx_->dock.openParamPanel();
                ctx_->status.setStatus(trf(Str::StatusLightAdded, ctx_->selection.selected_light_ + 1));
            } else {
                ctx_->history.pushUndo(Str::UndoPlaceObject);
                core::Vec3 position = ctx_->interaction.hover_point_ + core::Vec3(0.0f, ctx_->placement.place_size_ * 0.5f, 0.0f);
                const char* placed_label = primitiveLabel(static_cast<int>(ctx_->placement.place_kind_));
                core::Actor* placed_actor = nullptr;
                if (ctx_->placement.place_collision_volume_) {
                    auto volume = std::make_shared<CollisionVolume>(position);
                    volume->setScale(core::Vec3(ctx_->placement.place_size_));
                    volume->setRotation(core::Vec3(0.0f, ctx_->placement.place_rotation_y_, 0.0f));
                    placed_actor = &ctx_->document.world_.addActor(volume);
                    placed_label = tr(Str::PrimitiveCollisionVolume);
                } else {
                    auto geometry = std::make_shared<BaseGeometry>(ctx_->placement.place_kind_, position);
                    geometry->setScale(core::Vec3(ctx_->placement.place_size_));
                    geometry->setRotation(core::Vec3(0.0f, ctx_->placement.place_rotation_y_, 0.0f));
                    geometry->setColor(core::Vec3(0.82f, 0.80f, 0.78f));
                    placed_actor = &ctx_->document.world_.addActor(geometry);
                }
                ctx_->selection.selected_object_id_ = placed_actor->id();
                ctx_->selection.selected_light_ = -1;
                ctx_->selection.sun_selected_ = false;
                ctx_->selection.sky_selected_ = false;
                ctx_->sun_sky.sun_direction_active_ = false;
                ctx_->interaction.dragging_object_ = false;
                ctx_->dock.openParamPanel();
                ctx_->status.setStatus(trf(Str::StatusObjectPlaced, placed_label, placed_actor->id()));
            }
        } else {
            // 左键点空地：取消所有选中（物体/光源/太阳/天空），并退出太阳方向编辑。
            ctx_->selection.selected_object_id_ = 0;
            ctx_->selection.selected_light_ = -1;
            ctx_->selection.sun_selected_ = false;
            ctx_->selection.sky_selected_ = false;
            ctx_->sun_sky.sun_direction_active_ = false;
            ctx_->sun_sky.sun_drag_ring_ = -1;
            ctx_->sun_sky.sun_hover_ring_ = -1;
            ctx_->interaction.light_axes_hidden_ = false;
            ctx_->interaction.dragging_object_ = false;
            if (ctx_->placement.place_enabled_) {
                // 左键取消放置模式（原先由右键触发）。
                ctx_->placement.place_enabled_ = false;
                ctx_->placement.place_collision_volume_ = false;
                ctx_->placement.place_custom_class_key_.clear();
                ctx_->status.setStatus(tr(Str::StatusPlacementCancelled));
            }
        }
    }

    if (m.left && ctx_->interaction.dragging_object_) {
        core::Actor* obj = ctx_->document.world_.findActor(ctx_->selection.selected_object_id_);
        if (obj && ctx_->interaction.hover_valid_) {
            core::Vec3 delta = ctx_->interaction.hover_point_ - ctx_->interaction.drag_start_hit_;
            obj->setPosition(ctx_->interaction.drag_start_object_pos_ + core::Vec3(delta.x, 0.0f, delta.z));
        }
    }
    if (!m.left) {
        ctx_->interaction.dragging_object_ = false;
        ctx_->interaction.gizmo_drag_axis_ = -1;
        ctx_->interaction.gizmo_drag_direction_ = false;
        ctx_->interaction.gizmo_drag_undo_ = false;
        ctx_->interaction.dragging_light_ = false;
        ctx_->interaction.light_drag_active_ = false;
        ctx_->interaction.light_drag_undo_ = false;
    }
}

bool InteractionController::pickLight(int canvas_x, int canvas_y, int* out_light_index) const {
    const auto& lights = ctx_->document.world_.lights();
    if (lights.empty()) return false;

    // 屏幕空间命中：光源本体是小光点，用 20px 半径做拾取最直观。
    core::Mat4 vp = ctx_->view.camera_.projection() * ctx_->view.camera_.view();
    const float radius = 20.0f;
    float best = radius * radius;
    int best_index = -1;
    for (int i = 0; i < static_cast<int>(lights.size()); ++i) {
        core::Vec4 clip = vp * core::Vec4(lights[i].position, 1.0f);
        if (clip.w <= 0.001f) continue;
        float sx = (clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(ctx_->layout.canvas_.w);
        float sy = (0.5f - clip.y / clip.w * 0.5f) * static_cast<float>(ctx_->layout.canvas_.h);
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

bool InteractionController::pickObject(int canvas_x, int canvas_y, int* out_object_id) const {
    core::Ray ray = ctx_->view.camera_.rayFromScreen(canvas_x, canvas_y);
    float best_t = 1e30f;
    int best_id = 0;
    for (const std::shared_ptr<core::Actor>& obj : ctx_->document.world_.actors()) {
        if (!obj) continue;
        core::Aabb box = ctx_->document.world_.objectBounds(*obj);
        float t = 0.0f;
        if (core::rayAabb(ray, box, &t) && t < best_t) {
            best_t = t;
            best_id = obj->id();
        }
    }
    if (best_id != 0 && out_object_id) *out_object_id = best_id;
    return best_id != 0;
}

int InteractionController::pickHoverObject(int canvas_x, int canvas_y) const {
    core::Ray ray = ctx_->view.camera_.rayFromScreen(canvas_x, canvas_y);
    float terrain_t = 1e30f;
    core::Vec3 terrain_hit(0.0f);
    if (ctx_->document.world_.terrain().raycast(ray, &terrain_hit)) terrain_t = core::length(terrain_hit - ray.origin);

    float best_t = 1e30f;
    int best_id = 0;
    for (const std::shared_ptr<core::Actor>& obj : ctx_->document.world_.actors()) {
        if (!obj) continue;
        core::Aabb box = ctx_->document.world_.objectBounds(*obj);
        float t = 0.0f;
        if (core::rayAabb(ray, box, &t) && t < best_t && t <= terrain_t + 0.5f) {
            best_t = t;
            best_id = obj->id();
        }
    }
    return best_id;
}

void InteractionController::deleteSelectedObject() {
    if (ctx_->selection.selected_object_id_ == 0) return;
    ctx_->history.pushUndo(Str::UndoDeleteObject);
    ctx_->document.world_.removeActor(ctx_->selection.selected_object_id_);
    ctx_->selection.selected_object_id_ = 0;
    ctx_->status.setStatus(tr(Str::StatusObjectDeleted));
}

void InteractionController::deleteSelectedLight() {
    if (ctx_->selection.selected_light_ < 0 ||
        ctx_->selection.selected_light_ >= static_cast<int>(ctx_->document.world_.lights().size())) {
        return;
    }
    ctx_->history.pushUndo(Str::UndoDeleteLight);
    ctx_->document.world_.removeLight(ctx_->selection.selected_light_);
    ctx_->selection.selected_light_ = -1;
    light_axes_hidden_ = false;
    ctx_->status.setStatus(tr(Str::StatusLightDeleted));
}
}  // namespace editor
}  // namespace cec