#include "workbench/ClassEditorWorkbench.h"
#include "workbench/ClassEditorViews.h"
#include "workbench/ClassEditorHelpers.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorLayout.h"
#include "editor/EditorPorts.h"
#include "editor/EditorDocument.h"
#include "editor/MaterialService.h"
#include "editor/MeshService.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <system_error>

#include "editor/EditorDocument.h"
#include "editor/MaterialService.h"
#include "editor/EditorPreferences.h"
#include "app/KeyBindings.h"
#include "diagnostics/Log.h"
#include "editor/ProjectModule.h"
#include "editor/ViewportGrid.h"
#include "editor/PdClassStore.h"
#include "editor/TransformGizmo.h"
#include "audio/AudioAsset.h"
#include "editor/AudioService.h"
#include "render/MeshAsset.h"
#include "i18n/I18n.h"
#include "math/AxisMode.h"
#include "panels/EditorSectionShared.h"
#include "physics/ColliderShape.h"
#include "scene/Actor.h"
#include "scene/CameraComponent.h"
#include "scene/ColliderComponent.h"
#include "scene/Component.h"
#include "scene/MaterialSlot.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/SoundSourceComponent.h"
#include "scene/StaticMeshComponent.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"
#include "ui/ViewportWidgets.h"

namespace cec {
namespace editor {


using namespace detail_classeditor;

ClassEditorWorkbench::ClassEditorWorkbench(EditorViewContext ctx) : Workbench(ctx) {
    preview_rasterizer_.setSharedDevice(ctx.window.d3dDevice(), ctx.window.d3dContext());
    refreshMeshItems();
    initPreviewMeshes();
    header_view_ = static_cast<ClassEditorHeaderView*>(
        addChild(std::make_unique<ClassEditorHeaderView>(ctx, session_, *this)));
    graph_view_ = static_cast<ClassEditorGraphView*>(
        addChild(std::make_unique<ClassEditorGraphView>(ctx, session_, *this)));
    basic_view_ = static_cast<ClassEditorBasicParamsView*>(
        addChild(std::make_unique<ClassEditorBasicParamsView>(ctx, session_, *this)));
    component_params_view_ = static_cast<ClassEditorComponentParamsView*>(
        addChild(std::make_unique<ClassEditorComponentParamsView>(ctx, session_, *this)));
    viewport_frame_view_ = static_cast<ClassEditorViewportFrameView*>(
        addChild(std::make_unique<ClassEditorViewportFrameView>(ctx, session_, *this)));
    context_menu_view_ = static_cast<ClassEditorContextMenuView*>(
        addChild(std::make_unique<ClassEditorContextMenuView>(ctx, session_, *this)));
}

ClassEditorWorkbench::~ClassEditorWorkbench() = default;

void ClassEditorWorkbench::initPreviewMeshes() {
    for (int i = 0; i < kMeshes; ++i) preview_meshes_[i] = &sharedPreviewMesh(i);
}

int ClassEditorWorkbench::openForActor(const core::Actor& actor) {
    session_.modified_ = false;
    ensureBuiltinActorClasses();
    const std::string actor_key = actor.effectiveTypeKey() ? actor.effectiveTypeKey() : "";
    const ActorClassInfo* class_info = findActorClass(actor_key);
    std::shared_ptr<core::Actor> source_actor;
    if (class_info && class_info->source != ActorClassSource::EngineCpp &&
        class_info->source != ActorClassSource::EditorCpp) {
        source_actor = ctx_.document.createActorForClass(actor_key);
    }
    if (!source_actor) source_actor = actor.clone();
    session_.template_actor_ = source_actor;
    if (!session_.template_actor_) return -1;
    session_.template_actor_->setId(0);
    session_.template_actor_->setRotation(core::Vec3(0.0f));
    session_.class_type_key_ = session_.template_actor_->effectiveTypeKey() ? session_.template_actor_->effectiveTypeKey() : "";
    class_info = findActorClass(session_.class_type_key_);
    session_.class_source_ = class_info ? class_info->source : ActorClassSource::Custom;
    session_.editor_read_only_ = class_info ? class_info->editor_read_only : false;
    session_.base_class_display_.clear();
    session_.inherited_components_.clear();
    if (class_info) {
        session_.class_name_ = class_info->display_name.empty() ? session_.class_type_key_ : class_info->display_name;
        if ((session_.class_source_ == ActorClassSource::ProjectCpp || session_.class_source_ == ActorClassSource::PdScript) &&
            !class_info->base_type_key.empty()) {
            if (const ActorClassInfo* base_info = findActorClass(class_info->base_type_key)) {
                session_.base_class_display_ = base_info->display_name;
            }
            if (session_.base_class_display_.empty()) session_.base_class_display_ = class_info->base_type_key;
            if (std::shared_ptr<core::Actor> base_actor =
                    ctx_.document.createActorForClassImpl(class_info->base_type_key, false)) {
                collectInheritedComponents(*base_actor);
            } else {
                // 父类默认实例无法构造时保守锁定当前全部组件，避免误改父类组件。
                for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
                    if (component) session_.inherited_components_.push_back(component.get());
                }
            }
        }
    } else {
        session_.class_name_ = session_.template_actor_->name().empty() ? session_.class_type_key_ : session_.template_actor_->name();
    }
    session_.template_actor_->setName(session_.class_name_.empty() ? std::string("ClassTemplate") : session_.class_name_);
    session_.component_search_.clear();
    session_.selected_component_ = session_.template_actor_->rootComponent();
    if (!session_.selected_component_ && !session_.template_actor_->components().empty()) {
        session_.selected_component_ = session_.template_actor_->components().front().get();
    }
    session_.scroll_component_ = nullptr;
    if (component_params_view_) component_params_view_->resetScroll();
    if (basic_view_) basic_view_->resetScroll();
    session_.component_content_height_ = 0;
    session_.basic_content_height_ = 0;
    session_.row_hits_.clear();
    session_.drag_source_ = nullptr;
    session_.drag_active_ = false;
    session_.component_drag_active_ = false;
    session_.component_drag_undo_recorded_ = false;
    session_.component_drag_handle_ = -1;
    session_.component_gizmo_hover_ = -1;
    session_.context_menu_open_ = false;
    session_.context_submenu_open_ = false;
    session_.context_root_ = false;
    session_.context_component_ = nullptr;
    viewport_camera_.reset();
    syncComponentEditor();
    updatePreviewBounds(true, true);
    return 0;
}

void ClassEditorWorkbench::resetTemplate() {
    session_.modified_ = false;
    session_.template_actor_.reset();
    session_.selected_component_ = nullptr;
    session_.scroll_component_ = nullptr;
    session_.class_type_key_.clear();
    session_.class_name_.clear();
    session_.class_source_ = ActorClassSource::Custom;
    session_.editor_read_only_ = false;
    session_.base_class_display_.clear();
    session_.inherited_components_.clear();
    session_.component_search_.clear();
    session_.row_hits_.clear();
    session_.drag_source_ = nullptr;
    session_.drag_active_ = false;
    session_.component_drag_active_ = false;
    session_.component_drag_undo_recorded_ = false;
    session_.component_drag_handle_ = -1;
    session_.component_gizmo_hover_ = -1;
    session_.context_menu_open_ = false;
    session_.context_submenu_open_ = false;
    session_.context_root_ = false;
    session_.context_component_ = nullptr;
    for (WorkbenchRect& rect : session_.component_mode_rects_) rect = WorkbenchRect{0, 0, 0, 0};
    viewport_camera_.reset();
}

void ClassEditorWorkbench::updatePreviewBounds(bool reset_camera, bool ground_actor) {
    if (!session_.template_actor_) return;
    const bool empty = session_.template_actor_->components().empty();
    const core::Aabb local = computeTemplateBounds();
    float radius = 4.5f;
    float center_y = 0.4f;
    if (empty) {
        session_.template_actor_->setPosition(core::Vec3(0.0f));
    } else {
        // 仅在打开类模板等初始场景按包围盒落位 Actor；调整组件父子关系后保留新根建立的 Actor 位置基准。
        if (ground_actor) session_.template_actor_->setPosition(core::Vec3(0.0f, std::max(0.0f, -local.min.y), 0.0f));
        const core::Vec3 extent(local.max.x - local.min.x, local.max.y - local.min.y, local.max.z - local.min.z);
        radius = 0.5f * std::max({extent.x, extent.y, extent.z, 1.0f});
        center_y = session_.template_actor_->position().y + (local.min.y + local.max.y) * 0.5f;
    }
    if (reset_camera) {
        preview_camera_.fov_y_deg = 45.0f;
        preview_camera_.yaw = -2.35f;
        preview_camera_.pitch = 0.50f;
        if (empty) preview_camera_.focus(core::Vec3(0.0f, 0.4f, 0.0f), 17.0f);
        else preview_camera_.focus(core::Vec3(0.0f, center_y, 0.0f), std::clamp(radius * 5.0f, 3.0f, 500.0f));
    } else {
        preview_camera_.target.y = center_y;
    }
}

void ClassEditorWorkbench::layoutWorkbench(int width, int height) {
    const int top_h = ctx_.layout.workbench_tabs_.h > 0
                          ? ctx_.layout.workbench_tabs_.y + ctx_.layout.workbench_tabs_.h
                          : ((ctx_.layout.top_bar_.h > 0) ? ctx_.layout.top_bar_.h : 46);
    const int header_h = 46;
    header_rect_ = WorkbenchRect{0, top_h, width, header_h};
    const int body_y = top_h + header_h;
    const int margin = 8;
    const int avail_h = std::max(0, height - body_y - margin * 2);
    const bool has_selected = session_.selected_component_ != nullptr;

    int left_w = std::clamp(width / 4, 200, 340);
    int right_w = has_selected ? left_w : 0;
    const int gaps = has_selected ? margin * 4 : margin * 3;
    const int min_view_w = 200;
    if (left_w + right_w + gaps + min_view_w > width) {
        const int budget = std::max(160, width - gaps - min_view_w);
        if (has_selected) {
            const int each = budget / 2;
            left_w = std::max(120, std::min(left_w, each));
            right_w = std::max(120, std::min(right_w, budget - left_w));
        } else {
            left_w = std::max(120, std::min(left_w, budget));
        }
    }
    if (left_w + right_w + gaps >= width) {
        left_w = std::max(80, width / 4);
        right_w = has_selected ? std::max(0, std::min(right_w, width / 4)) : 0;
    }

    const int graph_h = std::clamp(avail_h * 42 / 100, 170, 360);
    graph_rect_ = WorkbenchRect{margin, body_y + margin, left_w, std::min(graph_h, std::max(80, avail_h))};
    const int basic_y = graph_rect_.y + graph_rect_.h + margin;
    basic_rect_ = WorkbenchRect{margin, basic_y, left_w, std::max(0, body_y + margin + avail_h - basic_y)};

    const int view_x = margin + left_w + margin;
    const int view_w_budget = has_selected ? width - margin * 4 - left_w - right_w : width - margin * 3 - left_w;
    const int view_w = std::max(80, view_w_budget);
    viewport_rect_ = WorkbenchRect{view_x, body_y + margin, view_w, avail_h};
    if (has_selected) {
        component_rect_ = WorkbenchRect{width - margin - right_w, body_y + margin, right_w, avail_h};
    } else {
        component_rect_ = WorkbenchRect{0, 0, 0, 0};
    }
    if (viewport_rect_.w > 340 && viewport_rect_.h > 120) {
        const int speed_w = std::min(176, viewport_rect_.w - 24);
        viewport_speed_rect_ = WorkbenchRect{viewport_rect_.x + viewport_rect_.w - speed_w - 12,
                                             viewport_rect_.y + 12, speed_w, 34};
    } else {
        viewport_speed_rect_ = WorkbenchRect{0, 0, 0, 0};
    }
    if (viewport_rect_.w > 240 && viewport_rect_.h > 160) {
        const int bw = 52;
        const int gap = 4;
        const int bx = viewport_rect_.x + 10;
        const int by = viewport_rect_.y + 42;
        for (int i = 0; i < 3; ++i) {
            session_.component_mode_rects_[i] = WorkbenchRect{bx + i * (bw + gap), by, bw, 24};
        }
    } else {
        for (WorkbenchRect& rect : session_.component_mode_rects_) rect = WorkbenchRect{0, 0, 0, 0};
    }
    preview_camera_.setViewport(std::max(1, viewport_rect_.w), std::max(1, viewport_rect_.h));
    if (header_view_) header_view_->setBounds(header_rect_.x, header_rect_.y, header_rect_.w, header_rect_.h);
    if (graph_view_) graph_view_->setBounds(graph_rect_.x, graph_rect_.y, graph_rect_.w, graph_rect_.h);
    if (basic_view_) basic_view_->setBounds(basic_rect_.x, basic_rect_.y, basic_rect_.w, basic_rect_.h);
    if (component_params_view_) {
        component_params_view_->setBounds(component_rect_.x, component_rect_.y, component_rect_.w, component_rect_.h);
    }
    if (viewport_frame_view_) {
        viewport_frame_view_->setBounds(viewport_rect_.x, viewport_rect_.y, viewport_rect_.w, viewport_rect_.h);
    }
    if (context_menu_view_) context_menu_view_->setBounds(0, 0, width, height);
}

void ClassEditorWorkbench::handleInput() {
    if (!visible || !session_.template_actor_) return;
    const core::InputState& input = ctx_.input;
    const core::MouseState& mouse = input.mouse;
    if (session_.context_menu_open_ && mouse.left_pressed) {
        const WorkbenchRect menu = contextMenuRect(ctx_.window.width(), ctx_.window.height(), session_.context_menu_x_,
                                                   session_.context_menu_y_, session_.context_root_ ? 1 : kContextMenuItems);
        const bool inside_menu =
            mouse.x >= menu.x && mouse.y >= menu.y && mouse.x < menu.x + menu.w && mouse.y < menu.y + menu.h;
        bool inside_submenu = false;
        if (session_.context_submenu_open_) {
            const WorkbenchRect submenu = contextSubmenuRect(ctx_.window.width(), ctx_.window.height(), menu,
                                                              menu.y + 6, kSearchCatalogCount);
            inside_submenu = mouse.x >= submenu.x && mouse.y >= submenu.y && mouse.x < submenu.x + submenu.w &&
                             mouse.y < submenu.y + submenu.h;
        }
        if (!inside_menu && !inside_submenu) {
            session_.context_menu_open_ = false;
            session_.context_submenu_open_ = false;
            session_.context_root_ = false;
            session_.context_component_ = nullptr;
        }
    }
    const bool typing = ctx_.ui.isEditingText();
    if (!typing && ctx_.preferences.shortcuts_.pressed(ShortcutAction::BackToMainWorkbench, input)) {
        if (ctx_.ui.popupOpen()) {
            ctx_.ui.closePopup();
            ctx_.ui.cancelEditing();
            return;
        }
        session_.context_menu_open_ = false;
        session_.context_submenu_open_ = false;
        session_.context_root_ = false;
        session_.context_component_ = nullptr;
        session_.drag_source_ = nullptr;
        session_.drag_active_ = false;
        session_.component_drag_active_ = false;
        viewport_camera_.reset();
        persistClassData();
        ctx_.workbenches.returnToMainWorkbench();
        return;
    }
    if (typing) return;
    const bool over_popup = ctx_.ui.popupOpen() && ctx_.ui.popupContains(mouse.x, mouse.y);
    const bool over_speed = viewport_speed_rect_.w > 0 && mouse.x >= viewport_speed_rect_.x &&
                            mouse.y >= viewport_speed_rect_.y &&
                            mouse.x < viewport_speed_rect_.x + viewport_speed_rect_.w &&
                            mouse.y < viewport_speed_rect_.y + viewport_speed_rect_.h;
    bool over_mode_buttons = false;
    for (const WorkbenchRect& rect : session_.component_mode_rects_) {
        if (rect.w <= 0 || rect.h <= 0) continue;
        if (mouse.x >= rect.x && mouse.y >= rect.y && mouse.x < rect.x + rect.w && mouse.y < rect.y + rect.h) {
            over_mode_buttons = true;
            break;
        }
    }
    const bool inside_viewport = !over_popup && !over_speed && !over_mode_buttons && mouse.x >= viewport_rect_.x &&
                                 mouse.y >= viewport_rect_.y && mouse.x < viewport_rect_.x + viewport_rect_.w &&
                                 mouse.y < viewport_rect_.y + viewport_rect_.h;

    // 左键在视口内拖动：优先拾取坐标轴/旋转环/缩放方块手柄，未命中手柄时自由拖动。
    if (session_.component_drag_active_) {
        if (mouse.left) {
            updateComponentDrag(mouse.x, mouse.y);
        } else {
            session_.component_drag_active_ = false;
            session_.component_drag_undo_recorded_ = false;
            session_.component_drag_handle_ = kGizmoHandleNone;
            session_.component_gizmo_drag_ = TransformGizmoDragState();
        }
        session_.component_gizmo_hover_ = -1;
    } else {
        session_.component_gizmo_hover_ = inside_viewport ? pickComponentGizmoHandle(mouse.x, mouse.y) : -1;
        if (mouse.left_pressed && inside_viewport && !input.alt) {
            if (session_.component_gizmo_hover_ >= 0) {
                beginComponentDrag(session_.component_gizmo_hover_);
            } else if (core::Component* picked = pickComponentAtViewport(mouse.x, mouse.y)) {
                if (picked != session_.selected_component_) {
                    session_.selected_component_ = picked;
                    syncComponentEditor();
    if (component_params_view_) component_params_view_->resetScroll();
                }
                session_.component_gizmo_hover_ = pickComponentGizmoHandle(mouse.x, mouse.y);
            }
        }
    }

    // 视口相机交互抽离到通用控制器，与主工作台视角操作模式保持一致，便于其它工作台复用。
    ViewportCameraControl control;
    control.pointer_in_viewport = inside_viewport && !session_.component_drag_active_;
    control.allow_keyboard = !session_.context_menu_open_ && !over_popup;
    control.dt = input.delta_time;
    control.speed = session_.class_editor_camera_speed_;
    viewport_camera_.update(preview_camera_, input, control);
}

core::ShadeEnv ClassEditorWorkbench::previewEnv(const core::Vec3& background) const {
    core::GraphicsSettings gfx;
    gfx.scale_percent = 100;
    gfx.aa = core::AntiAliasing::Fxaa;
    gfx.sun = core::SunShadows::Off;
    gfx.local_shadow_limit = 0;
    gfx.fog = false;
    gfx.clouds = false;
    gfx.hdr = false;
    gfx.bloom = false;
    gfx.contact_shadows = false;
    gfx.indirect = false;
    gfx.reflections = false;

    core::ShadeEnv env;
    env.graphics = gfx;
    env.mode = core::RenderMode::Lit;
    env.eye = preview_camera_.position();
    env.material_library = &ctx_.materials.materials_;
    env.asset_root = ctx_.document.world_.asset_root;
    env.sun.enabled = true;
    env.sun.direction = core::normalize(core::Vec3(-0.45f, -0.85f, -0.35f));
    env.sun.color = core::Vec3(1.0f, 0.98f, 0.95f);
    env.sun.intensity = 1.8f;
    env.ambient_sky = core::Vec3(0.52f, 0.55f, 0.60f);
    env.ambient_ground = core::Vec3(0.32f, 0.33f, 0.36f);
    env.fog_color = background;
    env.fog_density = 0.0f;
    env.sky_zenith = background;
    env.sky_ground = background;
    env.sky_visible = false;
    env.sun_brightness = 0.0f;
    env.sun_disc_scale = 0.0f;
    env.sun_halo_scale = 0.0f;
    env.sun_halo_alpha = 0.0f;
    env.sun_rays = 0.0f;
    env.cloud_density = 0.0f;
    env.debug_light = -1;
    return env;
}

void ClassEditorWorkbench::renderPreviewFrame() {
    if (!session_.template_actor_ || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return;
    preview_frame_.resize(viewport_rect_.w, viewport_rect_.h);
    preview_camera_.setViewport(viewport_rect_.w, viewport_rect_.h);

    const core::Vec3 background(0.075f, 0.085f, 0.10f);
    preview_frame_.clear(background);
    core::ShadeEnv env = previewEnv(background);
    preview_rasterizer_.begin(preview_frame_, env, preview_camera_.view(), preview_camera_.projection());

    // 无限延伸灰白网格与原点 XYZ 轴线（抽离为可复用的视口网格绘制工具）。
    drawInfiniteViewportGrid(preview_rasterizer_, preview_camera_);

    // 递归绘制类根组件的所有组件实体。
    for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
        if (!component || component->parent() != nullptr) continue;
        drawComponentSolid(component.get());
    }
    drawPreviewOverlay();
    preview_rasterizer_.end();
}

void ClassEditorWorkbench::prepare() {
    if (!session_.template_actor_) return;
    if (viewport_rect_.w <= 0 || viewport_rect_.h <= 0) {
        layoutWorkbench(ctx_.window.width(), ctx_.layout.bottom_bar_.y);
    }
    constexpr int kWarmSize = 64;
    const core::Vec3 background(0.075f, 0.085f, 0.10f);
    core::FrameBuffer warm_frame;
    warm_frame.resize(kWarmSize, kWarmSize);
    warm_frame.clear(background);
    core::OrbitCamera warm_camera = preview_camera_;
    warm_camera.setViewport(kWarmSize, kWarmSize);
    core::ShadeEnv env = previewEnv(background);
    env.eye = warm_camera.position();
    preview_rasterizer_.begin(warm_frame, env, warm_camera.view(), warm_camera.projection());
    if (preview_rasterizer_.usingGpu()) {
        for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
            if (!component || component->parent() != nullptr) continue;
            drawComponentSolid(component.get());
        }
    }
    preview_rasterizer_.end();
}

bool ClassEditorWorkbench::renderViewport() {
    if (!visible || !session_.template_actor_ || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return true;
    renderPreviewFrame();
    unsigned char* surface = ctx_.window.surface();
    const int surface_w = ctx_.window.width();
    const int surface_h = ctx_.window.height();
    const bool gpu_canvas = preview_rasterizer_.usingGpu();
    if (!gpu_canvas || !preview_rasterizer_.copyGpuCanvasTo(surface, surface_w, surface_h, viewport_rect_.x,
                                                           viewport_rect_.y)) {
        if (!gpu_canvas) preview_frame_.applyAntiAlias();
        preview_frame_.resolveToBgra(surface, surface_w, surface_h, viewport_rect_.x, viewport_rect_.y);
    }
    return true;
}

void ClassEditorWorkbench::drawSelf(core::Ui& ui) {
    if (!session_.template_actor_) return;
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const int body_y = header_rect_.y + header_rect_.h;
    // 只填充预览视口以外的工作台底色，避免盖住已经渲染到表面的预览画面。
    const int vp_left = viewport_rect_.x;
    const int vp_right = viewport_rect_.x + viewport_rect_.w;
    const int vp_top = viewport_rect_.y;
    const int vp_bottom = viewport_rect_.y + viewport_rect_.h;
    if (vp_top > body_y) ui.fill(0, body_y, screen_w, vp_top - body_y, theme::palette().panel_bg);
    if (vp_bottom < screen_h) ui.fill(0, vp_bottom, screen_w, screen_h - vp_bottom, theme::palette().panel_bg);
    if (vp_left > 0) ui.fill(0, vp_top, vp_left, std::max(0, vp_bottom - vp_top), theme::palette().panel_bg);
    if (vp_right < screen_w) {
        ui.fill(vp_right, vp_top, screen_w - vp_right, std::max(0, vp_bottom - vp_top), theme::palette().panel_bg);
    }
}

void ClassEditorWorkbench::pushUndo(Str label) {
    if (!session_.template_actor_ || classReadOnly()) return;
    session_.modified_ = true;
    ctx_.history.pushClassEditorUndo(label);
}

void ClassEditorWorkbench::persistClassData() {
    if (!session_.template_actor_ || session_.class_type_key_.empty() || classReadOnly() || ctx_.document.project_path_.empty()) return;
    // pdclass 数据直接保存在脚本类文件 .pdscript 的 class 内；C++ 类结构/实现以 cpp_source 为准。
    if (session_.class_source_ != ActorClassSource::PdScript) {
        session_.modified_ = false;
        return;
    }
    const ActorClassInfo* info = findActorClass(session_.class_type_key_);
    if (!info || info->source_path.empty()) return;
    const std::filesystem::path script_path = std::filesystem::u8path(info->source_path);
    bool saved = savePdClassToScript(script_path, session_.class_name_, *session_.template_actor_, session_.inherited_components_);
    if (!saved) {
        saved = saveScriptComponentParamsToScript(script_path, session_.class_name_, *session_.template_actor_, session_.inherited_components_);
    }
    if (saved) {
        // 脚本类新语法（组件参数字段等）以常驻脚本解释器中的类定义为准，写盘后必须重新加载脚本类，
        // 否则重新进入类编辑器或参数面板比较类默认值时仍会读到旧的材质/参数值。
        const std::filesystem::path project_dir = std::filesystem::u8path(ctx_.document.project_path_).parent_path();
        std::string script_error;
        if (!loadProjectScriptClasses(project_dir, ctx_.document.project_, &script_error) && !script_error.empty()) {
            LOG_FILE_WARN("reload project script classes after class save: {}", script_error);
        }
        std::string material_node_error;
        if (!loadProjectMaterialNodeScripts(project_dir, ctx_.document.project_, &material_node_error) &&
            !material_node_error.empty()) {
            LOG_FILE_WARN("reload project material node scripts after class save: {}", material_node_error);
        }
        // 同步类组件结构到已放置实例，但保留实例已有参数值：
        // 修改类默认参数不会立刻覆盖地图中的对象，需在参数面板点击撤回箭头手动恢复默认值。
        ctx_.document.applyClassTemplateToInstances(session_.class_type_key_, *session_.template_actor_, false);
        ++ctx_.document.class_definition_revision_;
        session_.modified_ = false;
    }
}

void ClassEditorWorkbench::collectComponentRows(std::vector<core::Component*>* components,
                                                std::vector<int>* depths) const {
    components->clear();
    depths->clear();
    if (!session_.template_actor_) return;
    for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
        if (!component || component->parent() != nullptr) continue;
        collectSubtreeRows(component.get(), 0, components, depths);
    }
}

bool ClassEditorWorkbench::componentMeshBounds(const core::StaticMeshComponent& mesh, core::Aabb* out) const {
    if (!out) return false;
    if (const std::shared_ptr<const core::MeshAsset>& asset = mesh.meshAsset()) {
        *out = asset->bounds;
        return true;
    }
    const int kind = static_cast<int>(mesh.mesh());
    if (kind < 0 || kind >= kMeshes || !preview_meshes_[kind] || preview_meshes_[kind]->empty()) return false;
    *out = preview_meshes_[kind]->bounds();
    return true;
}

core::Aabb ClassEditorWorkbench::computeTemplateBounds() const {
    core::Aabb bounds;
    bounds.min = core::Vec3(1.0e9f);
    bounds.max = core::Vec3(-1.0e9f);
    bool any = false;
    auto merge = [&](const core::Aabb& box) {
        if (!any) {
            bounds = box;
            any = true;
            return;
        }
        bounds.min.x = std::min(bounds.min.x, box.min.x);
        bounds.min.y = std::min(bounds.min.y, box.min.y);
        bounds.min.z = std::min(bounds.min.z, box.min.z);
        bounds.max.x = std::max(bounds.max.x, box.max.x);
        bounds.max.y = std::max(bounds.max.y, box.max.y);
        bounds.max.z = std::max(bounds.max.z, box.max.z);
    };
    if (session_.template_actor_) {
        const core::Vec3 scale = session_.template_actor_->scale();
        for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
            if (!component) continue;
            if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component.get())) {
                core::Aabb mesh_box;
                if (!componentMeshBounds(*mesh, &mesh_box)) continue;
                core::Aabb scaled_box;
                scaled_box.min =
                    core::Vec3(mesh_box.min.x * scale.x, mesh_box.min.y * scale.y, mesh_box.min.z * scale.z);
                scaled_box.max =
                    core::Vec3(mesh_box.max.x * scale.x, mesh_box.max.y * scale.y, mesh_box.max.z * scale.z);
                merge(scaled_box);
            } else if (auto* collider = dynamic_cast<core::ColliderComponent*>(component.get())) {
                const core::ColliderShape& shape = collider->ensureShape(scale);
                merge(shape.local_bounds);
            }
        }
    }
    if (!any) {
        bounds.min = core::Vec3(-0.5f);
        bounds.max = core::Vec3(0.5f);
    }
    return bounds;
}

core::Mat4 ClassEditorWorkbench::actorMatrix() const {
    if (!session_.template_actor_) return core::Mat4();
    return core::Mat4::translation(session_.template_actor_->position()) *
           core::Mat4::rotationEulerDegrees(session_.template_actor_->rotationDegrees()) *
           core::Mat4::scaling(session_.template_actor_->scale());
}

core::Mat4 ClassEditorWorkbench::componentLocalMatrix(const core::Component* component) const {
    if (!component) return core::Mat4();
    return core::Mat4::translation(component->localOffset()) *
           core::Mat4::rotationEulerDegrees(component->localRotationDegrees()) *
           core::Mat4::scaling(component->localScale());
}

core::Mat4 ClassEditorWorkbench::componentWorldMatrix(const core::Component* component) const {
    if (!session_.template_actor_ || !component) return core::Mat4();
    std::vector<const core::Component*> chain;
    for (const core::Component* node = component; node; node = node->parent()) chain.push_back(node);
    core::Mat4 matrix = actorMatrix();
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        matrix = matrix * componentLocalMatrix(*it);
    }
    return matrix;
}

bool ClassEditorWorkbench::canTransformSelectedComponent() const {
    if (!session_.template_actor_ || !session_.selected_component_ || classReadOnly()) return false;
    if (!componentInTemplate(session_.selected_component_)) return false;
    if (isComponentLocked(session_.selected_component_)) return false;
    return true;
}

bool ClassEditorWorkbench::isRootComponent(const core::Component* component) const {
    return component != nullptr && component->parent() == nullptr;
}

TransformGizmoFrame ClassEditorWorkbench::selectedComponentGizmoFrame() const {
    TransformGizmoFrame frame;
    if (!session_.template_actor_ || !session_.selected_component_) return frame;
    frame.origin = componentWorldMatrix(session_.selected_component_).transformPoint(core::Vec3(0.0f));
    frame.length = transformGizmoLength(preview_camera_, frame.origin, 0.35f, 4.0f, 0.12f);
    return frame;
}

GizmoViewport ClassEditorWorkbench::gizmoViewport() const {
    return GizmoViewport{viewport_rect_.x, viewport_rect_.y, std::max(1, viewport_rect_.w),
                         std::max(1, viewport_rect_.h)};
}

int ClassEditorWorkbench::pickComponentGizmoHandle(int mouse_x, int mouse_y) const {
    if (!session_.template_actor_ || !session_.selected_component_ || !canTransformSelectedComponent()) return kGizmoHandleNone;
    // 根组件禁止移动，不参与移动模式手柄拾取；旋转/缩放手柄仍可操作。
    if (session_.component_transform_mode_ == TransformMode::Move && isRootComponent(session_.selected_component_)) {
        return kGizmoHandleNone;
    }
    return pickTransformGizmoHandle(preview_camera_, gizmoViewport(), selectedComponentGizmoFrame(),
                                    session_.component_transform_mode_, ctx_.document.axisMode(), mouse_x, mouse_y);
}

core::Component* ClassEditorWorkbench::pickComponentAtViewport(int mouse_x, int mouse_y) const {
    if (!session_.template_actor_ || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return nullptr;
    const int local_x = mouse_x - viewport_rect_.x;
    const int local_y = mouse_y - viewport_rect_.y;
    if (local_x < 0 || local_y < 0 || local_x >= viewport_rect_.w || local_y >= viewport_rect_.h) return nullptr;
    const core::Ray ray = preview_camera_.rayFromScreen(local_x, local_y);

    auto collectWorldBounds = [&](core::Component* component, core::Aabb* out_box) -> bool {
        if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
            core::Aabb local;
            if (!componentMeshBounds(*mesh, &local)) return false;
            const core::Mat4 matrix = componentWorldMatrix(component);
            core::Aabb box;
            box.min = core::Vec3(1.0e30f);
            box.max = core::Vec3(-1.0e30f);
            for (int i = 0; i < 8; ++i) {
                const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                                   ((i & 4) ? local.max.z : local.min.z));
                box.grow(matrix.transformPoint(p));
            }
            *out_box = box;
            return true;
        }
        if (auto* collider = dynamic_cast<core::ColliderComponent*>(component)) {
            const core::ColliderShape& shape = collider->ensureShape(session_.template_actor_->scale());
            const core::Aabb local = shape.local_bounds;
            const core::Vec3 position = session_.template_actor_->position();
            const core::Mat4 rot = core::Mat4::rotationEulerDegrees(session_.template_actor_->rotationDegrees());
            core::Aabb box;
            box.min = core::Vec3(1.0e30f);
            box.max = core::Vec3(-1.0e30f);
            for (int i = 0; i < 8; ++i) {
                const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                                   ((i & 4) ? local.max.z : local.min.z));
                box.grow(rot.transformVector(p) + position);
            }
            *out_box = box;
            return true;
        }
        return false;
    };
    auto componentDepth = [](const core::Component* component) {
        int depth = 0;
        for (const core::Component* node = component ? component->parent() : nullptr; node; node = node->parent()) {
            ++depth;
        }
        return depth;
    };

    core::Component* best = nullptr;
    float best_t = 1.0e30f;
    int best_depth = -1;
    for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
        if (!component) continue;
        core::Aabb bounds;
        if (!collectWorldBounds(component.get(), &bounds)) continue;
        float t = 0.0f;
        if (!rayIntersectsAabb(ray, bounds, &t)) continue;
        const int depth = componentDepth(component.get());
        if (t < best_t - 1e-3f || (std::fabs(t - best_t) <= 1e-3f && depth > best_depth)) {
            best = component.get();
            best_t = t;
            best_depth = depth;
        }
    }
    return best;
}

void ClassEditorWorkbench::beginComponentDrag(int handle) {
    session_.component_drag_handle_ = kGizmoHandleNone;
    session_.component_drag_active_ = false;
    session_.component_drag_undo_recorded_ = false;
    session_.component_gizmo_drag_ = TransformGizmoDragState();
    if (!canTransformSelectedComponent()) return;
    if (handle < kGizmoHandleX || handle > kGizmoHandleYZ) return;
    // 根组件固定在 Actor 原点，不允许在视口中平移（旋转/缩放仍可用）。
    if (session_.component_transform_mode_ == TransformMode::Move && isRootComponent(session_.selected_component_)) return;

    session_.component_drag_start_offset_ = session_.selected_component_->localOffset();
    session_.component_drag_start_rotation_ = session_.selected_component_->localRotation();
    session_.component_drag_start_scale_ = session_.selected_component_->localScale();

    // 父组件链的世界矩阵（不含当前组件自身），用于把世界空间平移增量换算到组件局部空间。
    core::Mat4 parent_matrix = actorMatrix();
    std::vector<const core::Component*> ancestors;
    for (const core::Component* node = session_.selected_component_->parent(); node; node = node->parent()) {
        ancestors.push_back(node);
    }
    for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) {
        parent_matrix = parent_matrix * componentLocalMatrix(*it);
    }
    if (!invertLinear3x3(parent_matrix, &session_.component_drag_parent_inverse_linear_)) {
        session_.component_drag_parent_inverse_linear_ = core::Mat4();
    }

    const TransformGizmoFrame frame = selectedComponentGizmoFrame();
    if (!beginTransformGizmoDrag(preview_camera_, gizmoViewport(), frame, session_.component_transform_mode_, handle,
                                 ctx_.input.mouse.x, ctx_.input.mouse.y, &session_.component_gizmo_drag_)) {
        return;
    }
    session_.component_drag_active_ = true;
    session_.component_drag_handle_ = handle;
}

void ClassEditorWorkbench::updateComponentDrag(int mouse_x, int mouse_y) {
    if (!session_.component_drag_active_) return;
    if (!canTransformSelectedComponent()) {
        session_.component_drag_active_ = false;
        session_.component_drag_undo_recorded_ = false;
        session_.component_drag_handle_ = kGizmoHandleNone;
        return;
    }
    TransformGizmoDelta delta;
    if (!updateTransformGizmoDrag(preview_camera_, gizmoViewport(), session_.component_gizmo_drag_, mouse_x, mouse_y,
                                  ctx_.input.shift, &delta)) {
        return;
    }
    if (session_.component_transform_mode_ == TransformMode::Move) {
        if (isRootComponent(session_.selected_component_)) return;
        const core::Vec3 local_delta = session_.component_drag_parent_inverse_linear_.transformVector(delta.translation);
        const core::Vec3 target = session_.component_drag_start_offset_ + local_delta;
        if (core::length(target - session_.selected_component_->localOffset()) <= 1e-6f) return;
        if (!session_.component_drag_undo_recorded_) {
            pushUndo(Str::UndoClassTransform);
            session_.component_drag_undo_recorded_ = true;
        }
        session_.selected_component_->setLocalOffset(target);
        return;
    }
    if (session_.component_transform_mode_ == TransformMode::Rotate) {
        const int axis = session_.component_drag_handle_;
        if (axis < 0 || axis > 2) return;
        core::Vec3 rotation = session_.component_drag_start_rotation_;
        if (axis == 0) rotation.x += delta.rotation_angle;
        else if (axis == 1) rotation.y += delta.rotation_angle;
        else rotation.z += delta.rotation_angle;
        if (core::length(rotation - session_.selected_component_->localRotation()) <= 1e-6f) return;
        if (!session_.component_drag_undo_recorded_) {
            pushUndo(Str::UndoClassTransform);
            session_.component_drag_undo_recorded_ = true;
        }
        session_.selected_component_->setLocalRotation(rotation);
        return;
    }
    // Scale：单轴手柄修改对应轴，双轴手柄同时修改两个轴。
    core::Vec3 scale = session_.component_drag_start_scale_;
    auto applyScaleFactor = [&](int axis, float factor) {
        if (axis == 0) scale.x = std::max(0.05f, session_.component_drag_start_scale_.x * factor);
        else if (axis == 1) scale.y = std::max(0.05f, session_.component_drag_start_scale_.y * factor);
        else if (axis == 2) scale.z = std::max(0.05f, session_.component_drag_start_scale_.z * factor);
    };
    auto factorOfAxis = [&](int axis) {
        if (axis == 0) return delta.scale_factors.x;
        if (axis == 1) return delta.scale_factors.y;
        return delta.scale_factors.z;
    };
    if (session_.component_drag_handle_ >= kGizmoHandleXY) {
        int a = 0, b = 1;
        gizmoDualAxis(session_.component_drag_handle_, &a, &b);
        applyScaleFactor(a, factorOfAxis(a));
        applyScaleFactor(b, factorOfAxis(b));
    } else if (session_.component_drag_handle_ >= kGizmoHandleX) {
        applyScaleFactor(session_.component_drag_handle_, factorOfAxis(session_.component_drag_handle_));
    }
    if (core::length(scale - session_.selected_component_->localScale()) <= 1e-6f) return;
    if (!session_.component_drag_undo_recorded_) {
        pushUndo(Str::UndoClassTransform);
        session_.component_drag_undo_recorded_ = true;
    }
    session_.selected_component_->setLocalScale(scale);
}

std::string ClassEditorWorkbench::uniqueComponentName(const char* prefix) const {
    const std::string base = prefix ? prefix : "component_";
    if (!session_.template_actor_) return base + "1";
    for (int index = 1; index < 10000; ++index) {
        const std::string candidate = base + std::to_string(index);
        bool used = false;
        for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
            if (component && component->name() == candidate) {
                used = true;
                break;
            }
        }
        if (!used) return candidate;
    }
    return base + "x";
}

void ClassEditorWorkbench::syncComponentEditor() {
    if (session_.scroll_component_ != session_.selected_component_) {
        session_.scroll_component_ = session_.selected_component_;
    if (component_params_view_) component_params_view_->resetScroll();
        session_.material_dropdown_indices_.clear();
        session_.material_synced_ids_.clear();
        session_.mesh_dropdown_synced_kind_ = -1;
        session_.mesh_dropdown_synced_asset_.clear();
        session_.mesh_dropdown_synced_revision_ = 0;
    }
}

void ClassEditorWorkbench::selectComponent(core::Component* component) {
    session_.selected_component_ = (component == session_.selected_component_) ? nullptr : component;
    syncComponentEditor();
}

void ClassEditorWorkbench::refreshMeshItems() {
    session_.mesh_items_storage_.clear();
    session_.mesh_items_search_.clear();
    session_.mesh_items_details_.clear();
    session_.mesh_items_asset_paths_.clear();
    const int primitive_count = core::primitiveKindCount();
    const std::string builtin_tag = std::string("[") + pick("内置", "Built-in") + "]";
    const std::string builtin_detail = pick("内置图元", "Built-in primitive");
    for (int i = 0; i < primitive_count; ++i) {
        const char* text = primitiveLabel(i);
        const std::string name = text ? text : "";
        session_.mesh_items_storage_.push_back(name);
        session_.mesh_items_search_.push_back(name + " " + builtin_tag + " " +
                                     core::primitiveKindName(static_cast<core::PrimitiveKind>(i)));
        session_.mesh_items_details_.push_back(builtin_detail);
        session_.mesh_items_asset_paths_.push_back(std::string());
    }
    const std::string project_tag = std::string("[") + pick("项目", "Project") + "]";
    const std::string project_detail = pick("项目网格体", "Project mesh");
    for (const MeshAssetEntry& entry : ctx_.meshes.listMeshes()) {
        session_.mesh_items_storage_.push_back(entry.display_name);
        session_.mesh_items_search_.push_back(entry.display_name + " " + project_tag + " " + entry.relative_path);
        session_.mesh_items_details_.push_back(project_detail);
        session_.mesh_items_asset_paths_.push_back(entry.relative_path);
    }
    session_.mesh_items_revision_ = ctx_.meshes.revision();
    session_.mesh_items_root_ = ctx_.meshes.meshResourceDir();
}

bool ClassEditorWorkbench::componentInTemplate(core::Component* component) const {
    if (!session_.template_actor_ || !component) return false;
    for (const std::shared_ptr<core::Component>& entry : session_.template_actor_->components()) {
        if (entry.get() == component) return true;
    }
    return false;
}

bool ClassEditorWorkbench::isSameOrDescendant(core::Component* ancestor, core::Component* node) const {
    for (core::Component* current = node; current; current = current->parent()) {
        if (current == ancestor) return true;
    }
    return false;
}

bool ClassEditorWorkbench::classReadOnly() const {
    // 内核/编辑器/项目 C++ 类在编辑器中均只读；脚本类与自定义类可在类编辑器中编辑。
    return session_.class_source_ == ActorClassSource::EngineCpp || session_.class_source_ == ActorClassSource::EditorCpp ||
           session_.class_source_ == ActorClassSource::ProjectCpp;
}

bool ClassEditorWorkbench::classDefaultsEditable() const { return !classReadOnly(); }

bool ClassEditorWorkbench::classCustom() const { return session_.class_source_ == ActorClassSource::Custom; }

bool ClassEditorWorkbench::isComponentLocked(const core::Component* component) const {
    if (!component) return false;
    if (classReadOnly()) return true;
    if (session_.class_source_ == ActorClassSource::ProjectCpp || session_.class_source_ == ActorClassSource::PdScript) {
        return std::find(session_.inherited_components_.begin(), session_.inherited_components_.end(), component) !=
               session_.inherited_components_.end();
    }
    return false;
}

const char* ClassEditorWorkbench::classSourceLabel() const {
    switch (session_.class_source_) {
        case ActorClassSource::EngineCpp: return tr(Str::ClassEditorEngineClass);
        case ActorClassSource::EditorCpp: return tr(Str::ClassEditorEditorClass);
        case ActorClassSource::ProjectCpp: return tr(Str::ClassEditorProjectClass);
        case ActorClassSource::PdScript: return tr(Str::ClassEditorScriptClass);
        case ActorClassSource::Custom: return tr(Str::ClassEditorCustomClass);
    }
    return tr(Str::ClassEditorCustomClass);
}

void ClassEditorWorkbench::collectInheritedComponents(const core::Actor& base_actor) {
    session_.inherited_components_.clear();
    if (!session_.template_actor_) return;
    const std::vector<std::shared_ptr<core::Component>>& base_components = base_actor.components();
    const std::vector<std::shared_ptr<core::Component>>& derived_components = session_.template_actor_->components();
    auto parent_index = [](const std::vector<std::shared_ptr<core::Component>>& list, size_t index) -> int {
        if (index >= list.size() || !list[index]) return -1;
        core::Component* parent = list[index]->parent();
        if (!parent) return -1;
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i].get() == parent) return static_cast<int>(i);
        }
        return -1;
    };
    for (size_t i = 0; i < base_components.size() && i < derived_components.size(); ++i) {
        const core::Component* base_comp = base_components[i].get();
        const core::Component* derived_comp = derived_components[i].get();
        if (!base_comp || !derived_comp || !base_comp->typeKey() || !derived_comp->typeKey()) break;
        if (std::string(base_comp->typeKey()) != derived_comp->typeKey()) break;
        if (parent_index(base_components, i) != parent_index(derived_components, i)) break;
        session_.inherited_components_.push_back(derived_comp);
    }
}

void ClassEditorWorkbench::addComponentOfKind(int kind, core::Component* parent) {
    if (!session_.template_actor_ || classReadOnly()) return;
    if (parent && !componentInTemplate(parent)) parent = nullptr;
    // 继承锁定的父组件允许添加新的自有子组件（子组件本身可编辑）。
    // 根节点不允许存在同级别组件：已有根组件时，新组件必须作为根组件的子组件加入。
    if (!parent && session_.template_actor_) {
        if (core::Component* root = session_.template_actor_->rootComponent()) parent = root;
    }
    pushUndo(Str::UndoClassAddComponent);
    core::Component* added = nullptr;
    if (kind == 0) {
        auto mesh = std::make_shared<core::StaticMeshComponent>(core::PrimitiveKind::Cube);
        mesh->setName(uniqueComponentName("static_mesh_"));
        added = parent ? session_.template_actor_->addChildComponent(parent, mesh) : session_.template_actor_->addComponent(mesh);
    } else if (kind == 1 || kind == 3 || kind == 4) {
        auto collider = std::make_shared<core::ColliderComponent>();
        const core::ColliderShapePreset preset = kind == 3   ? core::ColliderShapePreset::Capsule
                                                 : kind == 4 ? core::ColliderShapePreset::Sphere
                                                             : core::ColliderShapePreset::Box;
        collider->setName(uniqueComponentName(preset == core::ColliderShapePreset::Capsule
                                                  ? "capsule_collider_"
                                                  : (preset == core::ColliderShapePreset::Sphere ? "sphere_collider_"
                                                                                                 : "collider_")));
        collider->setShapePreset(preset);
        const core::StaticMeshComponent* mesh = dynamic_cast<core::StaticMeshComponent*>(parent);
        if (!mesh) mesh = session_.template_actor_->getComponent<core::StaticMeshComponent>();
        core::Aabb mesh_bounds;
        if (mesh && componentMeshBounds(*mesh, &mesh_bounds)) {
            const core::Mat4 matrix = core::Mat4::translation(mesh->localOffset()) *
                                      core::Mat4::rotationEulerDegrees(mesh->localRotationDegrees()) *
                                      core::Mat4::scaling(mesh->localScale());
            core::Aabb placed;
            placed.min = core::Vec3(1.0e30f);
            placed.max = core::Vec3(-1.0e30f);
            for (int corner = 0; corner < 8; ++corner) {
                const core::Vec3 point(((corner & 1) ? mesh_bounds.max.x : mesh_bounds.min.x),
                                       ((corner & 2) ? mesh_bounds.max.y : mesh_bounds.min.y),
                                       ((corner & 4) ? mesh_bounds.max.z : mesh_bounds.min.z));
                placed.grow(matrix.transformPoint(point));
            }
            const core::Vec3 size = placed.max - placed.min;
            const core::Vec3 center = (placed.min + placed.max) * 0.5f;
            collider->setLocalOffset(center);
            if (preset == core::ColliderShapePreset::Box) {
                collider->setLocalScale(core::Vec3(std::max(0.01f, size.x), std::max(0.01f, size.y),
                                                   std::max(0.01f, size.z)));
            } else if (preset == core::ColliderShapePreset::Sphere) {
                const float diameter = std::max(0.01f, std::min({size.x, size.y, size.z}));
                collider->setLocalScale(core::Vec3(diameter));
            } else {
                const float height = std::max(0.01f, size.y);
                const float diameter = std::max(0.01f, std::min({size.x, size.z, height * 0.5f}));
                collider->setLocalScale(core::Vec3(diameter, std::max(0.01f, height - diameter), diameter));
            }
        }
        added = parent ? session_.template_actor_->addChildComponent(parent, collider) : session_.template_actor_->addComponent(collider);
    } else {
        auto sound = std::make_shared<core::SoundSourceComponent>();
        sound->setName(uniqueComponentName("sound_source_"));
        added = parent ? session_.template_actor_->addChildComponent(parent, sound) : session_.template_actor_->addComponent(sound);
    }
    if (!added) return;
    if (session_.context_menu_open_) {
        session_.context_menu_open_ = false;
        session_.context_submenu_open_ = false;
        session_.context_root_ = false;
        session_.context_component_ = nullptr;
    }
    session_.selected_component_ = added;
    syncComponentEditor();
    updatePreviewBounds(true);
}

bool ClassEditorWorkbench::reparentComponentPreservingWorld(core::Component* source, core::Component* target,
                                                           bool invert) {
    if (!session_.template_actor_ || !source || !target || source == target) return false;
    // 父子倒转仅对直系父子成立；孙节点及更深后代拖到祖先上时只作为该祖先的直接子节点。
    if (invert && source->parent() != target) invert = false;
    std::map<core::Component*, core::Mat4> old_world;
    for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
        if (component) old_world[component.get()] = componentWorldMatrix(component.get());
    }
    auto oldWorldOf = [&](core::Component* component) {
        auto it = old_world.find(component);
        return it == old_world.end() ? core::Mat4() : it->second;
    };
    auto applyLocalTransform = [](core::Component* component, const core::Mat4& local, bool lock_offset) {
        core::Vec3 offset;
        core::Vec3 euler;
        core::Vec3 scale;
        if (!decomposeComponentMatrix(local, &offset, &euler, &scale)) return false;
        if (lock_offset) offset = core::Vec3(0.0f);
        auto clampScale = [](float value) {
            if (std::fabs(value) < 0.01f) return value < 0.0f ? -0.01f : 0.01f;
            return value;
        };
        component->setLocalOffset(offset);
        component->setLocalRotation(euler);
        component->setLocalScale(core::Vec3(clampScale(scale.x), clampScale(scale.y), clampScale(scale.z)));
        return true;
    };

    if (!invert) {
        // 普通重新挂载：保持被拖组件及其子树的世界变换不变。
        if (!session_.template_actor_->attachComponent(source, target, true)) return false;
        core::Mat4 inv_parent;
        if (!invertAffineMatrix(oldWorldOf(target), &inv_parent)) return false;
        const core::Mat4 local = inv_parent * oldWorldOf(source);
        return applyLocalTransform(source, local, false);
    }

    core::Component* target_parent = target->parent();
    session_.template_actor_->detachComponent(source);
    if (target->parent()) session_.template_actor_->detachComponent(target);
    if (target_parent && !session_.template_actor_->attachComponent(source, target_parent, true)) return false;
    core::Mat4 parent_world;
    if (target_parent) {
        parent_world = oldWorldOf(target_parent);
    } else {
        // 子组件成为新根节点：Actor 位置迁移到新根的世界位置，新根局部偏移归零。
        session_.template_actor_->setPosition(oldWorldOf(source).transformPoint(core::Vec3(0.0f)));
        parent_world = actorMatrix();
    }
    core::Mat4 inv_parent;
    if (!invertAffineMatrix(parent_world, &inv_parent)) return false;
    const core::Mat4 local_source = inv_parent * oldWorldOf(source);
    applyLocalTransform(source, local_source, source->parent() == nullptr);

    // 原父组件挂到新父组件下，并重算其相对变换以保持世界变换不变。
    if (!session_.template_actor_->attachComponent(target, source, true)) return false;
    const core::Mat4 source_world = componentWorldMatrix(source);
    core::Mat4 inv_source;
    if (!invertAffineMatrix(source_world, &inv_source)) return false;
    const core::Mat4 local_target = inv_source * oldWorldOf(target);
    return applyLocalTransform(target, local_target, false);
}

void ClassEditorWorkbench::removeComponentSubtree(core::Component* component) {
    if (!component || !session_.template_actor_ || !componentInTemplate(component)) return;
    if (isComponentLocked(component)) return;
    std::vector<core::Component*> subtree;
    std::vector<int> depths;
    collectSubtreeRows(component, 0, &subtree, &depths);
    auto in_subtree = [&](core::Component* candidate) {
        if (!candidate) return false;
        return std::find(subtree.begin(), subtree.end(), candidate) != subtree.end();
    };
    const bool selected_removed = in_subtree(session_.selected_component_);
    const bool dragged_removed = in_subtree(session_.drag_source_);
    pushUndo(Str::UndoClassRemoveComponent);
    session_.template_actor_->removeComponent(component);
    if (selected_removed || !componentInTemplate(session_.selected_component_)) {
        session_.selected_component_ = nullptr;
    }
    if (dragged_removed) {
        session_.drag_source_ = nullptr;
        session_.drag_active_ = false;
    }
    if (session_.context_component_ && !componentInTemplate(session_.context_component_)) {
        session_.context_component_ = nullptr;
        session_.context_menu_open_ = false;
    }
    syncComponentEditor();
    updatePreviewBounds(true);
}

void ClassEditorWorkbench::refreshMaterialItems() {
    if (session_.material_items_revision_ != ctx_.materials.materials_.revision() || session_.material_items_ids_.empty()) {
        session_.material_items_revision_ = ctx_.materials.materials_.revision();
        session_.material_items_storage_.clear();
        session_.material_items_ids_.clear();
        const std::string builtin_tag = std::string(" [") + pick("内置", "Built-in") + "]";
        for (const core::MaterialAsset* material : ctx_.materials.materials_.builtinMaterials()) {
            if (!material) continue;
            session_.material_items_storage_.push_back(material->name + builtin_tag);
            session_.material_items_ids_.push_back(material->id);
        }
        for (const core::MaterialAsset* material : ctx_.materials.materials_.projectMaterials()) {
            if (!material) continue;
            session_.material_items_storage_.push_back(material->name);
            session_.material_items_ids_.push_back(material->id);
        }
        const std::string instance_tag = std::string(" [") + pick("实例", "Instance") + "]";
        for (const core::MaterialAsset* material : ctx_.materials.materials_.instanceMaterials()) {
            if (!material) continue;
            session_.material_items_storage_.push_back(material->name + instance_tag);
            session_.material_items_ids_.push_back(material->id);
        }
        session_.material_items_ptrs_.clear();
        for (const std::string& label : session_.material_items_storage_) session_.material_items_ptrs_.push_back(label.c_str());
    }
}

void ClassEditorWorkbench::drawComponentSolid(core::Component* component) {
    if (!component || !session_.template_actor_) return;
    if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
        // 类编辑器视口按组件材质槽渲染：项目网格体按子网格部件分别取材质槽。
        const std::shared_ptr<const core::MeshAsset>& asset = mesh->meshAsset();
        const core::Mesh* base_mesh = nullptr;
        std::vector<core::MeshInstance> instances;
        core::MeshInstance base_instance;
        base_instance.position = session_.template_actor_->position();
        base_instance.rotation = session_.template_actor_->rotation();
        base_instance.scale = session_.template_actor_->scale();
        base_instance.model_matrix = componentWorldMatrix(component);
        base_instance.use_model_matrix = true;
        base_instance.albedo = core::Vec3(1.0f);
        base_instance.surface = mesh->surface;
        base_instance.instance_id = mesh->instanceId();
        base_instance.actor_id = session_.template_actor_->id();
        if (asset) {
            base_mesh = &asset->mesh;
            base_instance.resource = asset.get();
            base_instance.mesh_version = asset->version;
            if (asset->parts.empty()) {
                core::MeshInstance item = base_instance;
                const core::MaterialSlot* slot = mesh->materialSlot(0);
                if (!slot && !asset->materials.empty()) slot = &asset->materials.front();
                item.material = slot ? core::effectiveMaterialSlot(*slot, mesh->surface) : core::MaterialSlot();
                instances.push_back(item);
            } else {
                instances.reserve(asset->parts.size());
                for (size_t i = 0; i < asset->parts.size(); ++i) {
                    const core::SubMesh& part = asset->parts[i];
                    core::MeshInstance item = base_instance;
                    item.part_id = static_cast<unsigned>(i);
                    item.first_index = part.first_index;
                    item.index_count = part.index_count;
                    const core::MaterialSlot* slot = mesh->materialSlot(static_cast<int>(part.material_slot));
                    if (!slot && part.material_slot < asset->materials.size()) {
                        slot = &asset->materials[part.material_slot];
                    }
                    if (!slot) slot = mesh->materialSlot(0);
                    item.material = slot ? core::effectiveMaterialSlot(*slot, mesh->surface) : core::MaterialSlot();
                    instances.push_back(item);
                }
            }
        } else {
            const int kind = static_cast<int>(mesh->mesh());
            if (kind >= 0 && kind < kMeshes && preview_meshes_[kind] && !preview_meshes_[kind]->empty()) {
                base_mesh = preview_meshes_[kind];
                core::MeshInstance item = base_instance;
                item.material = core::effectiveMaterialSlot(mesh->material, mesh->surface);
                instances.push_back(item);
            }
        }
        if (base_mesh && !instances.empty()) {
            // GPU 实例化绘制使用批次首个实例的子网格区间与材质：项目网格体的各子网格必须分别提交。
            for (const core::MeshInstance& item : instances) {
                preview_rasterizer_.drawInstancedMesh(*base_mesh, std::vector<core::MeshInstance>{item});
            }
        }
    }
    for (core::Component* child : component->children()) drawComponentSolid(child);
}

void ClassEditorWorkbench::drawComponentWire(core::Component* component, const core::Vec3& color, float alpha,
                                             int width_px) {
    if (!component || !session_.template_actor_) return;
    core::Vec3 corners[8];
    if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
        core::Aabb local;
        if (!componentMeshBounds(*mesh, &local)) return;
        const core::Mat4 matrix = componentWorldMatrix(component);
        for (int i = 0; i < 8; ++i) {
            const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                               ((i & 4) ? local.max.z : local.min.z));
            corners[i] = matrix.transformPoint(p);
        }
    } else if (auto* collider = dynamic_cast<core::ColliderComponent*>(component)) {
        const core::ColliderShape& shape = collider->ensureShape(session_.template_actor_->scale());
        if (shape.empty()) return;
        const core::Vec3 position = session_.template_actor_->position();
        const core::Mat4 rot = core::Mat4::rotationEulerDegrees(session_.template_actor_->rotationDegrees());
        const std::vector<core::Vec3>& wire_segments = collider->wireSegments();
        if (!wire_segments.empty()) {
            for (size_t i = 0; i + 1 < wire_segments.size(); i += 2) {
                const core::Vec3 a = rot.transformVector(wire_segments[i]) + position;
                const core::Vec3 b = rot.transformVector(wire_segments[i + 1]) + position;
                preview_rasterizer_.drawLine(a, b, color, alpha, false, 0.0f, 0.0f, 0.0f, width_px);
            }
            return;
        }
        const core::Aabb local = shape.local_bounds;
        for (int i = 0; i < 8; ++i) {
            const core::Vec3 p(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                               ((i & 4) ? local.max.z : local.min.z));
            corners[i] = rot.transformVector(p) + position;
        }
    } else {
        return;
    }
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7},
                                     {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (int i = 0; i < 12; ++i) {
        preview_rasterizer_.drawLine(corners[edges[i][0]], corners[edges[i][1]], color, alpha, true, 0.0f, 0.0f,
                                     0.0f, width_px);
    }
}

void ClassEditorWorkbench::drawComponentTransformGizmo() {
    if (!session_.template_actor_ || !session_.selected_component_) return;
    if (!componentInTemplate(session_.selected_component_)) return;
    const int hot = (session_.component_drag_active_ && session_.component_drag_handle_ >= 0) ? session_.component_drag_handle_
                                                                            : session_.component_gizmo_hover_;
    drawTransformGizmoHandles(preview_rasterizer_, selectedComponentGizmoFrame(), session_.component_transform_mode_, hot,
                              ctx_.document.axisMode());
}
void ClassEditorWorkbench::drawComponentWires(core::Component* component) {
    if (!component) return;
    const bool selected = (component == session_.selected_component_);
    if (!selected) {
        if (dynamic_cast<core::ColliderComponent*>(component) != nullptr) {
            drawComponentWire(component, core::Vec3(0.25f, 0.85f, 0.95f), 0.85f, 2);
        } else if (dynamic_cast<core::StaticMeshComponent*>(component) != nullptr) {
            drawComponentWire(component, core::Vec3(0.85f, 0.88f, 0.95f), 0.45f, 1);
        }
    }
    for (core::Component* child : component->children()) drawComponentWires(child);
}

void ClassEditorWorkbench::drawPreviewOverlay() {
    if (!session_.template_actor_) return;
    const core::Vec3 actor_position = session_.template_actor_->position();
    const core::Mat4 actor_rotation = core::Mat4::rotationEulerDegrees(session_.template_actor_->rotationDegrees());
    for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
        auto* mesh = component ? dynamic_cast<core::StaticMeshComponent*>(component.get()) : nullptr;
        if (!mesh || dynamic_cast<core::SkeletalMeshComponent*>(mesh) != nullptr) continue;
        if (!mesh->hasBuiltinCollider() || core::hasColliderCoveringMesh(*session_.template_actor_, *mesh)) continue;
        const core::ColliderShape& shape = mesh->builtinColliderShape(session_.template_actor_->scale());
        if (shape.empty()) continue;
        const std::vector<core::Vec3>& segments = mesh->builtinColliderWireSegments();
        for (size_t i = 0; i + 1 < segments.size(); i += 2) {
            const core::Vec3 a = actor_rotation.transformVector(segments[i]) + actor_position;
            const core::Vec3 b = actor_rotation.transformVector(segments[i + 1]) + actor_position;
            preview_rasterizer_.drawLine(a, b, core::Vec3(0.25f, 0.85f, 0.95f), 0.85f, true, 0.0f, 0.0f, 0.0f, 2);
        }
    }
    for (const std::shared_ptr<core::Component>& component : session_.template_actor_->components()) {
        if (!component || component->parent() != nullptr) continue;
        drawComponentWires(component.get());
    }
    if (session_.selected_component_) {
        drawComponentWire(session_.selected_component_, core::Vec3(1.0f, 0.72f, 0.22f), 1.0f, 3);
        drawComponentTransformGizmo();
    }
}

bool ClassEditorWorkbench::captureClassEditorSnapshot(ClassEditorSnapshot* out) const {
    if (!out || !session_.template_actor_) return false;
    out->type_key = session_.class_type_key_;
    out->class_name = session_.class_name_;
    out->source = session_.class_source_;
    out->read_only = session_.editor_read_only_;
    out->base_display = session_.base_class_display_;
    out->template_actor = session_.template_actor_->clone();
    const std::vector<std::shared_ptr<core::Component>>& components = session_.template_actor_->components();
    for (size_t i = 0; i < components.size(); ++i) {
        if (std::find(session_.inherited_components_.begin(), session_.inherited_components_.end(), components[i].get()) !=
            session_.inherited_components_.end()) {
            out->inherited_indices.push_back(static_cast<int>(i));
        }
        if (components[i].get() == session_.selected_component_) {
            out->selected_index = static_cast<int>(i);
        }
    }
    return true;
}

bool ClassEditorWorkbench::restoreClassEditorSnapshot(const ClassEditorSnapshot& snapshot) {
    if (!snapshot.template_actor) return false;
    session_.template_actor_ = snapshot.template_actor->clone();
    if (session_.template_actor_) {
        session_.template_actor_->setId(0);
        session_.template_actor_->setRotation(core::Vec3(0.0f));
    }
    session_.class_type_key_ = snapshot.type_key;
    session_.class_name_ = snapshot.class_name;
    session_.class_source_ = snapshot.source;
    session_.editor_read_only_ = snapshot.read_only;
    session_.modified_ = !classReadOnly();
    session_.base_class_display_ = snapshot.base_display;
    session_.inherited_components_.clear();
    session_.scroll_component_ = nullptr;
    if (component_params_view_) component_params_view_->resetScroll();
    if (basic_view_) basic_view_->resetScroll();
    session_.context_menu_open_ = false;
    session_.context_submenu_open_ = false;
    session_.context_root_ = false;
    session_.context_component_ = nullptr;
    session_.drag_source_ = nullptr;
    session_.drag_active_ = false;
    session_.component_drag_active_ = false;
    session_.component_drag_undo_recorded_ = false;
    session_.component_drag_handle_ = kGizmoHandleNone;
    session_.component_gizmo_hover_ = -1;
    session_.component_gizmo_drag_ = TransformGizmoDragState();
    const std::vector<std::shared_ptr<core::Component>>& components =
        session_.template_actor_ ? session_.template_actor_->components() : std::vector<std::shared_ptr<core::Component>>();
    for (int index : snapshot.inherited_indices) {
        if (index >= 0 && index < static_cast<int>(components.size()) && components[static_cast<size_t>(index)]) {
            session_.inherited_components_.push_back(components[static_cast<size_t>(index)].get());
        }
    }
    session_.selected_component_ = nullptr;
    if (snapshot.selected_index >= 0 && snapshot.selected_index < static_cast<int>(components.size())) {
        session_.selected_component_ = components[static_cast<size_t>(snapshot.selected_index)].get();
    }
    session_.component_drag_parent_inverse_linear_ = core::Mat4();
    syncComponentEditor();
    updatePreviewBounds(false);
    return true;
}
void ClassEditorWorkbench::onActivated() {}

void ClassEditorWorkbench::onDeactivated() {}
}  // namespace editor
}  // namespace cec
