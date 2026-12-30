#include "workbench/ClassEditorWorkbench.h"
#include "workbench/ClassEditorViews.h"
#include "editor/EditorContext.h"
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

#include "editor/EditorContext.h"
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

namespace detail_classeditor {

// 立即模式控件 id：与 UiNode 分配的控件 id（10 万段）及 slider 派生的数值框 id（+100 万）错开。
constexpr int kIdBack = 2010000;
constexpr int kIdComponentSearch = 2010020;
constexpr int kIdCtxAddMenu = 2010030;
constexpr int kIdCtxDelete = 2010033;
constexpr int kIdCtxAddSubItemBase = 2010060;
constexpr int kIdViewportSpeed = 2010040;
constexpr int kIdComponentModeMove = 2010050;
constexpr int kIdComponentModeRotate = 2010051;
constexpr int kIdComponentModeScale = 2010052;
constexpr int kIdGraphRoot = 2010990;
constexpr int kIdGraphRow = 2020000;
constexpr int kIdSearchResult = 2021000;
constexpr int kIdClassName = 2030000;
constexpr int kIdBasicScale = 2030001;
constexpr int kIdBasicPhys = 2030006;
constexpr int kIdBasicMotion = 2030010;
constexpr int kIdBasicManualMass = 2030014;
constexpr int kIdBasicMass = 2030015;
constexpr int kIdMeshDropdown = 2040000;
constexpr int kIdMeshMaterialBase = 2035500;
constexpr int kIdMatPbr = 2040002;
constexpr int kIdMatMetallic = 2040010;
constexpr int kIdMatRoughness = 2040011;
constexpr int kIdMatOcclusion = 2040012;
constexpr int kIdMatEmission = 2040013;
constexpr int kIdMatCutoff = 2040014;
constexpr int kIdMatBake = 2040015;
constexpr int kIdMatColorMap = 2040020;
constexpr int kIdMatNormalMap = 2040021;
constexpr int kIdMatOrmMap = 2040022;
constexpr int kIdColTrigger = 2040030;
constexpr int kIdColDensity = 2040031;
constexpr int kIdColFrictionStatic = 2040032;
constexpr int kIdColFrictionDynamic = 2040033;
constexpr int kIdColRestitution = 2040034;
constexpr int kIdColOffset = 2040035;
constexpr int kIdCompOffset = 2050000;
constexpr int kIdCompRotation = 2050003;
constexpr int kIdCompScale = 2050006;

constexpr int kMeshes = 7;
constexpr int kContextMenuItems = 2;
constexpr int kContextMenuWidth = 200;
constexpr int kContextMenuItemHeight = 26;
constexpr int kContextSubmenuWidth = 176;

struct SearchCatalogEntry {
    int kind = 0;
    Str label = Str::ClassEditorComponentMesh;
    const char* keywords = "";
};

const SearchCatalogEntry kSearchCatalog[] = {
    {0, Str::ClassEditorComponentMesh,
     "static mesh component|staticmesh|mesh|geometry|model|网格体组件|网格体|网格|几何体|模型"},
    {1, Str::ClassEditorComponentCollider,
     "collider component|collision|collider|trigger|碰撞体组件|碰撞体|碰撞|触发器"},
    {2, Str::ClassEditorComponentSound,
     "sound source component|sound|audio|speaker|音源组件|音源|音频|声音"},
};
constexpr int kSearchCatalogCount = static_cast<int>(sizeof(kSearchCatalog) / sizeof(kSearchCatalog[0]));

std::string lowerText(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

bool fuzzySubsequence(const std::string& query, const std::string& token) {
    size_t qi = 0;
    for (size_t ti = 0; ti < token.size() && qi < query.size(); ++ti) {
        if (query[qi] == token[ti]) ++qi;
    }
    return qi == query.size();
}

bool searchEntryMatches(const SearchCatalogEntry& entry, const std::string& query) {
    const std::string lower_query = lowerText(query);
    if (lower_query.empty()) return false;
    std::string haystack = tr(entry.label);
    haystack += "|";
    haystack += entry.keywords;
    size_t start = 0;
    while (start <= haystack.size()) {
        const size_t sep = haystack.find('|', start);
        const std::string token = lowerText(haystack.substr(
            start, sep == std::string::npos ? std::string::npos : sep - start));
        if (!token.empty() && fuzzySubsequence(lower_query, token)) return true;
        if (sep == std::string::npos) break;
        start = sep + 1;
    }
    return false;
}

const char* searchEntryLabel(const SearchCatalogEntry& entry) { return tr(entry.label); }

const core::Mesh& sharedPreviewMesh(int kind) {
    static const core::Mesh meshes[7] = {
        core::MeshBuilder::cube(),      core::MeshBuilder::sphere(28, 18), core::MeshBuilder::cylinder(64),
        core::MeshBuilder::cone(64),    core::MeshBuilder::pyramid(),      core::MeshBuilder::torus(32, 14),
        core::MeshBuilder::plane(),
    };
    return meshes[std::clamp(kind, 0, 6)];
}

void collectSubtreeRows(core::Component* component, int depth, std::vector<core::Component*>* out_components,
                        std::vector<int>* out_depths) {
    if (!component) return;
    out_components->push_back(component);
    out_depths->push_back(depth);
    for (core::Component* child : component->children()) {
        collectSubtreeRows(child, depth + 1, out_components, out_depths);
    }
}

// 组件在关系图中的显示文本：优先显示组件在类中的命名，并附带关键几何信息。
void componentLabel(core::Component* component, char* out, int out_size) {
    if (!out || out_size <= 0) return;
    out[0] = '\0';
    if (!component) return;
    const std::string& name = component->name();
    if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
        if (!name.empty()) {
            std::snprintf(out, static_cast<size_t>(out_size), "%s (%s)", name.c_str(),
                          core::primitiveKindName(mesh->mesh()));
        } else {
            std::snprintf(out, static_cast<size_t>(out_size), "%s (%s)", tr(Str::ClassEditorComponentMesh),
                          core::primitiveKindName(mesh->mesh()));
        }
        return;
    }
    if (auto* collider = dynamic_cast<core::ColliderComponent*>(component)) {
        if (!name.empty()) {
            std::snprintf(out, static_cast<size_t>(out_size), "%s (%s)", name.c_str(),
                          core::colliderShapeName(collider->shapeKind()));
        } else {
            std::snprintf(out, static_cast<size_t>(out_size), "%s (%s)", tr(Str::ClassEditorComponentCollider),
                          core::colliderShapeName(collider->shapeKind()));
        }
        return;
    }
    if (auto* sound = dynamic_cast<core::SoundSourceComponent*>(component)) {
        const std::string label = name.empty() ? std::string(tr(Str::ClassEditorComponentSound)) : name;
        if (!sound->audioAsset().empty()) {
            std::snprintf(out, static_cast<size_t>(out_size), "%s (%s)", label.c_str(), sound->audioAsset().c_str());
        } else {
            std::snprintf(out, static_cast<size_t>(out_size), "%s", label.c_str());
        }
        return;
    }
    if (dynamic_cast<core::CameraComponent*>(component) != nullptr) {
        const std::string label =
            (name.empty() || name == "camera") ? std::string(pick("相机组件", "Camera Component")) : name;
        std::snprintf(out, static_cast<size_t>(out_size), "%s", label.c_str());
        return;
    }
    if (!name.empty()) {
        std::snprintf(out, static_cast<size_t>(out_size), "%s (%s)", name.c_str(),
                      component->typeKey() ? component->typeKey() : "");
    } else {
        std::snprintf(out, static_cast<size_t>(out_size), "%s", component->typeKey());
    }
}

core::Mesh transformMeshByMatrix(const core::Mesh& source, const core::Mat4& matrix) {
    core::Mesh out;
    out.vertices.resize(source.vertices.size());
    out.indices = source.indices;
    out.revision = source.revision;
    for (size_t i = 0; i < source.vertices.size(); ++i) {
        core::Vertex vertex = source.vertices[i];
        vertex.position = matrix.transformPoint(source.vertices[i].position);
        vertex.normal = core::normalize(matrix.transformVector(source.vertices[i].normal));
        out.vertices[i] = vertex;
    }
    return out;
}

bool invertLinear3x3(const core::Mat4& m, core::Mat4* out) {
    if (!out) return false;
    const float a = m.m[0][0], b = m.m[0][1], c = m.m[0][2];
    const float d = m.m[1][0], e = m.m[1][1], f = m.m[1][2];
    const float g = m.m[2][0], h = m.m[2][1], i = m.m[2][2];
    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (std::fabs(det) < 1e-8f) return false;
    const float inv = 1.0f / det;
    core::Mat4 r;
    r.m[0][0] = (e * i - f * h) * inv;
    r.m[0][1] = (c * h - b * i) * inv;
    r.m[0][2] = (b * f - c * e) * inv;
    r.m[1][0] = (f * g - d * i) * inv;
    r.m[1][1] = (a * i - c * g) * inv;
    r.m[1][2] = (c * d - a * f) * inv;
    r.m[2][0] = (d * h - e * g) * inv;
    r.m[2][1] = (b * g - a * h) * inv;
    r.m[2][2] = (a * e - b * d) * inv;
    *out = r;
    return true;
}

bool invertAffineMatrix(const core::Mat4& m, core::Mat4* out) {
    if (!out) return false;
    core::Mat4 inv_linear;
    if (!invertLinear3x3(m, &inv_linear)) return false;
    const core::Vec3 translation(m.m[0][3], m.m[1][3], m.m[2][3]);
    const core::Vec3 inv_translation = inv_linear.transformVector(translation);
    inv_linear.m[0][3] = -inv_translation.x;
    inv_linear.m[1][3] = -inv_translation.y;
    inv_linear.m[2][3] = -inv_translation.z;
    inv_linear.m[3][0] = 0.0f;
    inv_linear.m[3][1] = 0.0f;
    inv_linear.m[3][2] = 0.0f;
    inv_linear.m[3][3] = 1.0f;
    *out = inv_linear;
    return true;
}

// 将局部矩阵分解为组件使用的 TRS（偏移、欧拉角、缩放）；旋转约定与 Mat4::rotationEuler 一致。
bool decomposeComponentMatrix(const core::Mat4& m, core::Vec3* out_offset, core::Vec3* out_euler,
                              core::Vec3* out_scale) {
    if (!out_offset || !out_euler || !out_scale) return false;
    *out_offset = core::Vec3(m.m[0][3], m.m[1][3], m.m[2][3]);
    const core::Vec3 c0(m.m[0][0], m.m[1][0], m.m[2][0]);
    const core::Vec3 c1(m.m[0][1], m.m[1][1], m.m[2][1]);
    const core::Vec3 c2(m.m[0][2], m.m[1][2], m.m[2][2]);
    float sx = core::length(c0);
    float sy = core::length(c1);
    float sz = core::length(c2);
    if (sx < 1e-6f || sy < 1e-6f || sz < 1e-6f) return false;
    if (core::dot(c0, core::cross(c1, c2)) < 0.0f) sx = -sx;
    *out_scale = core::Vec3(sx, sy, sz);
    const core::Vec3 xaxis = c0 * (1.0f / sx);
    const core::Vec3 yaxis = c1 * (1.0f / sy);
    const core::Vec3 zaxis = c2 * (1.0f / sz);
    const float r00 = xaxis.x, r01 = yaxis.x, r02 = zaxis.x;
    const float r10 = xaxis.y, r11 = yaxis.y, r12 = zaxis.y;
    const float r20 = xaxis.z, r21 = yaxis.z, r22 = zaxis.z;
    core::Quat q;
    const float trace = r00 + r11 + r22;
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (r21 - r12) / s;
        q.y = (r02 - r20) / s;
        q.z = (r10 - r01) / s;
    } else if (r00 > r11 && r00 > r22) {
        const float s = std::sqrt(std::max(0.0f, 1.0f + r00 - r11 - r22)) * 2.0f;
        if (s < 1e-8f) return false;
        q.w = (r21 - r12) / s;
        q.x = 0.25f * s;
        q.y = (r01 + r10) / s;
        q.z = (r02 + r20) / s;
    } else if (r11 > r22) {
        const float s = std::sqrt(std::max(0.0f, 1.0f + r11 - r00 - r22)) * 2.0f;
        if (s < 1e-8f) return false;
        q.w = (r02 - r20) / s;
        q.x = (r01 + r10) / s;
        q.y = 0.25f * s;
        q.z = (r12 + r21) / s;
    } else {
        const float s = std::sqrt(std::max(0.0f, 1.0f + r22 - r00 - r11)) * 2.0f;
        if (s < 1e-8f) return false;
        q.w = (r10 - r01) / s;
        q.x = (r02 + r20) / s;
        q.y = (r12 + r21) / s;
        q.z = 0.25f * s;
    }
    *out_euler = core::eulerFromQuat(core::normalizeQuat(q));
    return true;
}

bool rayIntersectsAabb(const core::Ray& ray, const core::Aabb& box, float* out_t) {
    float t_min = 0.0f;
    float t_max = 1.0e30f;
    const float origin[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float dir[3] = {ray.dir.x, ray.dir.y, ray.dir.z};
    const float bmin[3] = {box.min.x, box.min.y, box.min.z};
    const float bmax[3] = {box.max.x, box.max.y, box.max.z};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(dir[i]) < 1e-8f) {
            if (origin[i] < bmin[i] || origin[i] > bmax[i]) return false;
            continue;
        }
        const float inv = 1.0f / dir[i];
        float t0 = (bmin[i] - origin[i]) * inv;
        float t1 = (bmax[i] - origin[i]) * inv;
        if (t0 > t1) std::swap(t0, t1);
        t_min = std::max(t_min, t0);
        t_max = std::min(t_max, t1);
        if (t_min > t_max) return false;
    }
    if (t_max < 0.0f) return false;
    if (out_t) *out_t = t_min;
    return true;
}

WorkbenchRect contextMenuRect(int screen_w, int screen_h, int x, int y, int item_count) {
    const int h = item_count * kContextMenuItemHeight + 12;
    WorkbenchRect rect;
    rect.w = kContextMenuWidth;
    rect.h = h;
    rect.x = std::clamp(x, 4, std::max(4, screen_w - rect.w - 4));
    rect.y = std::clamp(y, 4, std::max(4, screen_h - rect.h - 4));
    return rect;
}

// “添加组件”子菜单矩形：优先显示在主菜单右侧，空间不足时翻到左侧。
WorkbenchRect contextSubmenuRect(int screen_w, int screen_h, const WorkbenchRect& menu, int add_row_y,
                                 int item_count) {
    const int h = item_count * kContextMenuItemHeight + 12;
    WorkbenchRect rect;
    rect.w = kContextSubmenuWidth;
    rect.h = h;
    int x = menu.x + menu.w + 2;
    if (x + rect.w > screen_w - 4) x = std::max(4, menu.x - rect.w - 2);
    rect.x = x;
    rect.y = std::clamp(add_row_y - 6, 4, std::max(4, screen_h - rect.h - 4));
    return rect;
}

}  // namespace detail_classeditor
using namespace detail_classeditor;

ClassEditorWorkbench::ClassEditorWorkbench(EditorContext& ctx) : Workbench(ctx) {
    preview_rasterizer_.setSharedDevice(ctx.window.d3dDevice(), ctx.window.d3dContext());
    refreshMeshItems();
    initPreviewMeshes();
    header_view_ = static_cast<ClassEditorHeaderView*>(addChild(std::make_unique<ClassEditorHeaderView>(*this)));
    graph_view_ = static_cast<ClassEditorGraphView*>(addChild(std::make_unique<ClassEditorGraphView>(*this)));
    basic_view_ = static_cast<ClassEditorBasicParamsView*>(
        addChild(std::make_unique<ClassEditorBasicParamsView>(*this)));
    component_params_view_ = static_cast<ClassEditorComponentParamsView*>(
        addChild(std::make_unique<ClassEditorComponentParamsView>(*this)));
    basic_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    basic_scroll_view_->setRowStep(40.0f);
    basic_scroll_view_->setContentPainter([this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
        drawBasicParamsContent(ui, x, y, w, h, scroll);
    });
    component_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    component_scroll_view_->setRowStep(40.0f);
    component_scroll_view_->setContentPainter([this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
        drawComponentParamsContent(ui, x, y, w, h, scroll);
    });
    viewport_frame_view_ = static_cast<ClassEditorViewportFrameView*>(
        addChild(std::make_unique<ClassEditorViewportFrameView>(*this)));
    context_menu_view_ = static_cast<ClassEditorContextMenuView*>(
        addChild(std::make_unique<ClassEditorContextMenuView>(*this)));
}

ClassEditorWorkbench::~ClassEditorWorkbench() = default;

void ClassEditorWorkbench::initPreviewMeshes() {
    for (int i = 0; i < kMeshes; ++i) preview_meshes_[i] = &sharedPreviewMesh(i);
}

int ClassEditorWorkbench::openForActor(const core::Actor& actor) {
    modified_ = false;
    ensureBuiltinActorClasses();
    const std::string actor_key = actor.effectiveTypeKey() ? actor.effectiveTypeKey() : "";
    const ActorClassInfo* class_info = findActorClass(actor_key);
    std::shared_ptr<core::Actor> source_actor;
    if (class_info && class_info->source != ActorClassSource::EngineCpp &&
        class_info->source != ActorClassSource::EditorCpp) {
        source_actor = ctx_.document.createActorForClass(actor_key);
    }
    if (!source_actor) source_actor = actor.clone();
    template_actor_ = source_actor;
    if (!template_actor_) return -1;
    template_actor_->setId(0);
    template_actor_->setRotation(core::Vec3(0.0f));
    class_type_key_ = template_actor_->effectiveTypeKey() ? template_actor_->effectiveTypeKey() : "";
    class_info = findActorClass(class_type_key_);
    class_source_ = class_info ? class_info->source : ActorClassSource::Custom;
    editor_read_only_ = class_info ? class_info->editor_read_only : false;
    base_class_display_.clear();
    inherited_components_.clear();
    if (class_info) {
        class_name_ = class_info->display_name.empty() ? class_type_key_ : class_info->display_name;
        if ((class_source_ == ActorClassSource::ProjectCpp || class_source_ == ActorClassSource::PdScript) &&
            !class_info->base_type_key.empty()) {
            if (const ActorClassInfo* base_info = findActorClass(class_info->base_type_key)) {
                base_class_display_ = base_info->display_name;
            }
            if (base_class_display_.empty()) base_class_display_ = class_info->base_type_key;
            if (std::shared_ptr<core::Actor> base_actor =
                    ctx_.document.createActorForClassImpl(class_info->base_type_key, false)) {
                collectInheritedComponents(*base_actor);
            } else {
                // 父类默认实例无法构造时保守锁定当前全部组件，避免误改父类组件。
                for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
                    if (component) inherited_components_.push_back(component.get());
                }
            }
        }
    } else {
        class_name_ = template_actor_->name().empty() ? class_type_key_ : template_actor_->name();
    }
    template_actor_->setName(class_name_.empty() ? std::string("ClassTemplate") : class_name_);
    component_search_.clear();
    selected_component_ = template_actor_->rootComponent();
    if (!selected_component_ && !template_actor_->components().empty()) {
        selected_component_ = template_actor_->components().front().get();
    }
    scroll_component_ = nullptr;
    if (component_scroll_view_) component_scroll_view_->resetScroll();
    if (basic_scroll_view_) basic_scroll_view_->resetScroll();
    component_content_height_ = 0;
    basic_content_height_ = 0;
    row_hits_.clear();
    drag_source_ = nullptr;
    drag_active_ = false;
    component_drag_active_ = false;
    component_drag_undo_recorded_ = false;
    component_drag_handle_ = -1;
    component_gizmo_hover_ = -1;
    context_menu_open_ = false;
    context_submenu_open_ = false;
    context_root_ = false;
    context_component_ = nullptr;
    viewport_camera_.reset();
    syncComponentEditor();
    updatePreviewBounds(true, true);
    return 0;
}

void ClassEditorWorkbench::resetTemplate() {
    modified_ = false;
    template_actor_.reset();
    selected_component_ = nullptr;
    scroll_component_ = nullptr;
    class_type_key_.clear();
    class_name_.clear();
    class_source_ = ActorClassSource::Custom;
    editor_read_only_ = false;
    base_class_display_.clear();
    inherited_components_.clear();
    component_search_.clear();
    row_hits_.clear();
    drag_source_ = nullptr;
    drag_active_ = false;
    component_drag_active_ = false;
    component_drag_undo_recorded_ = false;
    component_drag_handle_ = -1;
    component_gizmo_hover_ = -1;
    context_menu_open_ = false;
    context_submenu_open_ = false;
    context_root_ = false;
    context_component_ = nullptr;
    for (WorkbenchRect& rect : component_mode_rects_) rect = WorkbenchRect{0, 0, 0, 0};
    viewport_camera_.reset();
}

void ClassEditorWorkbench::updatePreviewBounds(bool reset_camera, bool ground_actor) {
    if (!template_actor_) return;
    const bool empty = template_actor_->components().empty();
    const core::Aabb local = computeTemplateBounds();
    float radius = 4.5f;
    float center_y = 0.4f;
    if (empty) {
        template_actor_->setPosition(core::Vec3(0.0f));
    } else {
        // 仅在打开类模板等初始场景按包围盒落位 Actor；调整组件父子关系后保留新根建立的 Actor 位置基准。
        if (ground_actor) template_actor_->setPosition(core::Vec3(0.0f, std::max(0.0f, -local.min.y), 0.0f));
        const core::Vec3 extent(local.max.x - local.min.x, local.max.y - local.min.y, local.max.z - local.min.z);
        radius = 0.5f * std::max({extent.x, extent.y, extent.z, 1.0f});
        center_y = template_actor_->position().y + (local.min.y + local.max.y) * 0.5f;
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
    const bool has_selected = selected_component_ != nullptr;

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
            component_mode_rects_[i] = WorkbenchRect{bx + i * (bw + gap), by, bw, 24};
        }
    } else {
        for (WorkbenchRect& rect : component_mode_rects_) rect = WorkbenchRect{0, 0, 0, 0};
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
    if (!visible || !template_actor_) return;
    const core::InputState& input = ctx_.input;
    const core::MouseState& mouse = input.mouse;
    if (context_menu_open_ && mouse.left_pressed) {
        const WorkbenchRect menu = contextMenuRect(ctx_.window.width(), ctx_.window.height(), context_menu_x_,
                                                   context_menu_y_, context_root_ ? 1 : kContextMenuItems);
        const bool inside_menu =
            mouse.x >= menu.x && mouse.y >= menu.y && mouse.x < menu.x + menu.w && mouse.y < menu.y + menu.h;
        bool inside_submenu = false;
        if (context_submenu_open_) {
            const WorkbenchRect submenu = contextSubmenuRect(ctx_.window.width(), ctx_.window.height(), menu,
                                                              menu.y + 6, kSearchCatalogCount);
            inside_submenu = mouse.x >= submenu.x && mouse.y >= submenu.y && mouse.x < submenu.x + submenu.w &&
                             mouse.y < submenu.y + submenu.h;
        }
        if (!inside_menu && !inside_submenu) {
            context_menu_open_ = false;
            context_submenu_open_ = false;
            context_root_ = false;
            context_component_ = nullptr;
        }
    }
    const bool typing = ctx_.ui.isEditingText();
    if (!typing && ctx_.preferences.shortcuts_.pressed(ShortcutAction::BackToMainWorkbench, input)) {
        if (ctx_.ui.popupOpen()) {
            ctx_.ui.closePopup();
            ctx_.ui.cancelEditing();
            return;
        }
        context_menu_open_ = false;
        context_submenu_open_ = false;
        context_root_ = false;
        context_component_ = nullptr;
        drag_source_ = nullptr;
        drag_active_ = false;
        component_drag_active_ = false;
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
    for (const WorkbenchRect& rect : component_mode_rects_) {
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
    if (component_drag_active_) {
        if (mouse.left) {
            updateComponentDrag(mouse.x, mouse.y);
        } else {
            component_drag_active_ = false;
            component_drag_undo_recorded_ = false;
            component_drag_handle_ = kGizmoHandleNone;
            component_gizmo_drag_ = TransformGizmoDragState();
        }
        component_gizmo_hover_ = -1;
    } else {
        component_gizmo_hover_ = inside_viewport ? pickComponentGizmoHandle(mouse.x, mouse.y) : -1;
        if (mouse.left_pressed && inside_viewport && !input.alt) {
            if (component_gizmo_hover_ >= 0) {
                beginComponentDrag(component_gizmo_hover_);
            } else if (core::Component* picked = pickComponentAtViewport(mouse.x, mouse.y)) {
                if (picked != selected_component_) {
                    selected_component_ = picked;
                    syncComponentEditor();
                    if (component_scroll_view_) component_scroll_view_->resetScroll();
                }
                component_gizmo_hover_ = pickComponentGizmoHandle(mouse.x, mouse.y);
            }
        }
    }

    // 视口相机交互抽离到通用控制器，与主工作台视角操作模式保持一致，便于其它工作台复用。
    ViewportCameraControl control;
    control.pointer_in_viewport = inside_viewport && !component_drag_active_;
    control.allow_keyboard = !context_menu_open_ && !over_popup;
    control.dt = input.delta_time;
    control.speed = class_editor_camera_speed_;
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
    if (!template_actor_ || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return;
    preview_frame_.resize(viewport_rect_.w, viewport_rect_.h);
    preview_camera_.setViewport(viewport_rect_.w, viewport_rect_.h);

    const core::Vec3 background(0.075f, 0.085f, 0.10f);
    preview_frame_.clear(background);
    core::ShadeEnv env = previewEnv(background);
    preview_rasterizer_.begin(preview_frame_, env, preview_camera_.view(), preview_camera_.projection());

    // 无限延伸灰白网格与原点 XYZ 轴线（抽离为可复用的视口网格绘制工具）。
    drawInfiniteViewportGrid(preview_rasterizer_, preview_camera_);

    // 递归绘制类根组件的所有组件实体。
    for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
        if (!component || component->parent() != nullptr) continue;
        drawComponentSolid(component.get());
    }
    drawPreviewOverlay();
    preview_rasterizer_.end();
}

void ClassEditorWorkbench::prepare() {
    if (!template_actor_) return;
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
        for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
            if (!component || component->parent() != nullptr) continue;
            drawComponentSolid(component.get());
        }
    }
    preview_rasterizer_.end();
}

void ClassEditorWorkbench::renderViewport() {
    if (!visible || !template_actor_ || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return;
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
}

void ClassEditorWorkbench::drawSelf(core::Ui& ui) {
    if (!template_actor_) return;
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

void ClassEditorWorkbench::drawHeaderBar(core::Ui& ui, const WorkbenchRect& r) {
    ui.fill(r.x, r.y, r.w, r.h, theme::palette().bar_bg);
    ui.fill(r.x, r.y + r.h - 1, r.w, 1, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);

    const std::string title = std::string(tr(Str::WorkbenchClassEditor)) + " · " + class_name_;
    ui.text(r.x + 16, r.y + 3, title.c_str(), theme::palette().text, 15, true);
    if (classReadOnly()) {
        const char* tag = tr(Str::ClassEditorReadOnlyTag);
        const int title_w = ui.textWidth(title.c_str(), 15, true);
        const int tag_w = ui.textWidth(tag, 11, true);
        const int tx = r.x + 16 + title_w + 12;
        ui.fill(tx, r.y + 4, tag_w + 14, 20, theme::palette().panel_bg_soft);
        ui.stroke(tx, r.y + 4, tag_w + 14, 20, theme::palette().warning);
        ui.text(tx + 7, r.y + 7, tag, theme::palette().warning, 11, true);
    }
    std::string subtitle = std::string(tr(Str::ClassEditorClassType)) + ": " + class_type_key_ + " · " + classSourceLabel();
    if (classReadOnly()) subtitle += std::string(" · ") + tr(Str::ClassEditorReadOnlyTag);
    ui.text(r.x + 17, r.y + 24, subtitle.c_str(), theme::palette().text_faint, 11);

    const std::string back_label = std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
                                   ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    if (ui.button(kIdBack, r.x + r.w - bw - 12, r.y + (r.h - 28) / 2, bw, 28, back_label.c_str(), false)) {
        persistClassData();
        ctx_.workbenches.returnToMainWorkbench();
    }
}

void ClassEditorWorkbench::pushUndo(Str label) {
    if (!template_actor_ || classReadOnly()) return;
    modified_ = true;
    ctx_.history.pushClassEditorUndo(label);
}

void ClassEditorWorkbench::persistClassData() {
    if (!template_actor_ || class_type_key_.empty() || classReadOnly() || ctx_.document.project_path_.empty()) return;
    // pdclass 数据直接保存在脚本类文件 .pdscript 的 class 内；C++ 类结构/实现以 cpp_source 为准。
    if (class_source_ != ActorClassSource::PdScript) {
        modified_ = false;
        return;
    }
    const ActorClassInfo* info = findActorClass(class_type_key_);
    if (!info || info->source_path.empty()) return;
    const std::filesystem::path script_path = std::filesystem::u8path(info->source_path);
    bool saved = savePdClassToScript(script_path, class_name_, *template_actor_, inherited_components_);
    if (!saved) {
        saved = saveScriptComponentParamsToScript(script_path, class_name_, *template_actor_, inherited_components_);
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
        ctx_.document.applyClassTemplateToInstances(class_type_key_, *template_actor_, false);
        ++ctx_.document.class_definition_revision_;
        modified_ = false;
    }
}

void ClassEditorWorkbench::collectComponentRows(std::vector<core::Component*>* components,
                                                std::vector<int>* depths) const {
    components->clear();
    depths->clear();
    if (!template_actor_) return;
    for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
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
    if (template_actor_) {
        const core::Vec3 scale = template_actor_->scale();
        for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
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
    if (!template_actor_) return core::Mat4();
    return core::Mat4::translation(template_actor_->position()) *
           core::Mat4::rotationEulerDegrees(template_actor_->rotationDegrees()) *
           core::Mat4::scaling(template_actor_->scale());
}

core::Mat4 ClassEditorWorkbench::componentLocalMatrix(const core::Component* component) const {
    if (!component) return core::Mat4();
    return core::Mat4::translation(component->localOffset()) *
           core::Mat4::rotationEulerDegrees(component->localRotationDegrees()) *
           core::Mat4::scaling(component->localScale());
}

core::Mat4 ClassEditorWorkbench::componentWorldMatrix(const core::Component* component) const {
    if (!template_actor_ || !component) return core::Mat4();
    std::vector<const core::Component*> chain;
    for (const core::Component* node = component; node; node = node->parent()) chain.push_back(node);
    core::Mat4 matrix = actorMatrix();
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        matrix = matrix * componentLocalMatrix(*it);
    }
    return matrix;
}

bool ClassEditorWorkbench::canTransformSelectedComponent() const {
    if (!template_actor_ || !selected_component_ || classReadOnly()) return false;
    if (!componentInTemplate(selected_component_)) return false;
    if (isComponentLocked(selected_component_)) return false;
    return true;
}

bool ClassEditorWorkbench::isRootComponent(const core::Component* component) const {
    return component != nullptr && component->parent() == nullptr;
}

TransformGizmoFrame ClassEditorWorkbench::selectedComponentGizmoFrame() const {
    TransformGizmoFrame frame;
    if (!template_actor_ || !selected_component_) return frame;
    frame.origin = componentWorldMatrix(selected_component_).transformPoint(core::Vec3(0.0f));
    frame.length = transformGizmoLength(preview_camera_, frame.origin, 0.35f, 4.0f, 0.12f);
    return frame;
}

GizmoViewport ClassEditorWorkbench::gizmoViewport() const {
    return GizmoViewport{viewport_rect_.x, viewport_rect_.y, std::max(1, viewport_rect_.w),
                         std::max(1, viewport_rect_.h)};
}

int ClassEditorWorkbench::pickComponentGizmoHandle(int mouse_x, int mouse_y) const {
    if (!template_actor_ || !selected_component_ || !canTransformSelectedComponent()) return kGizmoHandleNone;
    // 根组件禁止移动，不参与移动模式手柄拾取；旋转/缩放手柄仍可操作。
    if (component_transform_mode_ == TransformMode::Move && isRootComponent(selected_component_)) {
        return kGizmoHandleNone;
    }
    return pickTransformGizmoHandle(preview_camera_, gizmoViewport(), selectedComponentGizmoFrame(),
                                    component_transform_mode_, ctx_.document.axisMode(), mouse_x, mouse_y);
}

core::Component* ClassEditorWorkbench::pickComponentAtViewport(int mouse_x, int mouse_y) const {
    if (!template_actor_ || viewport_rect_.w <= 0 || viewport_rect_.h <= 0) return nullptr;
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
            const core::ColliderShape& shape = collider->ensureShape(template_actor_->scale());
            const core::Aabb local = shape.local_bounds;
            const core::Vec3 position = template_actor_->position();
            const core::Mat4 rot = core::Mat4::rotationEulerDegrees(template_actor_->rotationDegrees());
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
    for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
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
    component_drag_handle_ = kGizmoHandleNone;
    component_drag_active_ = false;
    component_drag_undo_recorded_ = false;
    component_gizmo_drag_ = TransformGizmoDragState();
    if (!canTransformSelectedComponent()) return;
    if (handle < kGizmoHandleX || handle > kGizmoHandleYZ) return;
    // 根组件固定在 Actor 原点，不允许在视口中平移（旋转/缩放仍可用）。
    if (component_transform_mode_ == TransformMode::Move && isRootComponent(selected_component_)) return;

    component_drag_start_offset_ = selected_component_->localOffset();
    component_drag_start_rotation_ = selected_component_->localRotation();
    component_drag_start_scale_ = selected_component_->localScale();

    // 父组件链的世界矩阵（不含当前组件自身），用于把世界空间平移增量换算到组件局部空间。
    core::Mat4 parent_matrix = actorMatrix();
    std::vector<const core::Component*> ancestors;
    for (const core::Component* node = selected_component_->parent(); node; node = node->parent()) {
        ancestors.push_back(node);
    }
    for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) {
        parent_matrix = parent_matrix * componentLocalMatrix(*it);
    }
    if (!invertLinear3x3(parent_matrix, &component_drag_parent_inverse_linear_)) {
        component_drag_parent_inverse_linear_ = core::Mat4();
    }

    const TransformGizmoFrame frame = selectedComponentGizmoFrame();
    if (!beginTransformGizmoDrag(preview_camera_, gizmoViewport(), frame, component_transform_mode_, handle,
                                 ctx_.input.mouse.x, ctx_.input.mouse.y, &component_gizmo_drag_)) {
        return;
    }
    component_drag_active_ = true;
    component_drag_handle_ = handle;
}

void ClassEditorWorkbench::updateComponentDrag(int mouse_x, int mouse_y) {
    if (!component_drag_active_) return;
    if (!canTransformSelectedComponent()) {
        component_drag_active_ = false;
        component_drag_undo_recorded_ = false;
        component_drag_handle_ = kGizmoHandleNone;
        return;
    }
    TransformGizmoDelta delta;
    if (!updateTransformGizmoDrag(preview_camera_, gizmoViewport(), component_gizmo_drag_, mouse_x, mouse_y,
                                  ctx_.input.shift, &delta)) {
        return;
    }
    if (component_transform_mode_ == TransformMode::Move) {
        if (isRootComponent(selected_component_)) return;
        const core::Vec3 local_delta = component_drag_parent_inverse_linear_.transformVector(delta.translation);
        const core::Vec3 target = component_drag_start_offset_ + local_delta;
        if (core::length(target - selected_component_->localOffset()) <= 1e-6f) return;
        if (!component_drag_undo_recorded_) {
            pushUndo(Str::UndoClassTransform);
            component_drag_undo_recorded_ = true;
        }
        selected_component_->setLocalOffset(target);
        return;
    }
    if (component_transform_mode_ == TransformMode::Rotate) {
        const int axis = component_drag_handle_;
        if (axis < 0 || axis > 2) return;
        core::Vec3 rotation = component_drag_start_rotation_;
        if (axis == 0) rotation.x += delta.rotation_angle;
        else if (axis == 1) rotation.y += delta.rotation_angle;
        else rotation.z += delta.rotation_angle;
        if (core::length(rotation - selected_component_->localRotation()) <= 1e-6f) return;
        if (!component_drag_undo_recorded_) {
            pushUndo(Str::UndoClassTransform);
            component_drag_undo_recorded_ = true;
        }
        selected_component_->setLocalRotation(rotation);
        return;
    }
    // Scale：单轴手柄修改对应轴，双轴手柄同时修改两个轴。
    core::Vec3 scale = component_drag_start_scale_;
    auto applyScaleFactor = [&](int axis, float factor) {
        if (axis == 0) scale.x = std::max(0.05f, component_drag_start_scale_.x * factor);
        else if (axis == 1) scale.y = std::max(0.05f, component_drag_start_scale_.y * factor);
        else if (axis == 2) scale.z = std::max(0.05f, component_drag_start_scale_.z * factor);
    };
    auto factorOfAxis = [&](int axis) {
        if (axis == 0) return delta.scale_factors.x;
        if (axis == 1) return delta.scale_factors.y;
        return delta.scale_factors.z;
    };
    if (component_drag_handle_ >= kGizmoHandleXY) {
        int a = 0, b = 1;
        gizmoDualAxis(component_drag_handle_, &a, &b);
        applyScaleFactor(a, factorOfAxis(a));
        applyScaleFactor(b, factorOfAxis(b));
    } else if (component_drag_handle_ >= kGizmoHandleX) {
        applyScaleFactor(component_drag_handle_, factorOfAxis(component_drag_handle_));
    }
    if (core::length(scale - selected_component_->localScale()) <= 1e-6f) return;
    if (!component_drag_undo_recorded_) {
        pushUndo(Str::UndoClassTransform);
        component_drag_undo_recorded_ = true;
    }
    selected_component_->setLocalScale(scale);
}

std::string ClassEditorWorkbench::uniqueComponentName(const char* prefix) const {
    const std::string base = prefix ? prefix : "component_";
    if (!template_actor_) return base + "1";
    for (int index = 1; index < 10000; ++index) {
        const std::string candidate = base + std::to_string(index);
        bool used = false;
        for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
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
    if (scroll_component_ != selected_component_) {
        scroll_component_ = selected_component_;
        if (component_scroll_view_) component_scroll_view_->resetScroll();
        material_dropdown_indices_.clear();
        material_synced_ids_.clear();
        mesh_dropdown_synced_kind_ = -1;
        mesh_dropdown_synced_asset_.clear();
        mesh_dropdown_synced_revision_ = 0;
    }
}

void ClassEditorWorkbench::selectComponent(core::Component* component) {
    selected_component_ = (component == selected_component_) ? nullptr : component;
    syncComponentEditor();
}

void ClassEditorWorkbench::refreshMeshItems() {
    mesh_items_storage_.clear();
    mesh_items_search_.clear();
    mesh_items_details_.clear();
    mesh_items_asset_paths_.clear();
    const int primitive_count = core::primitiveKindCount();
    const std::string builtin_tag = std::string("[") + pick("内置", "Built-in") + "]";
    const std::string builtin_detail = pick("内置图元", "Built-in primitive");
    for (int i = 0; i < primitive_count; ++i) {
        const char* text = primitiveLabel(i);
        const std::string name = text ? text : "";
        mesh_items_storage_.push_back(name);
        mesh_items_search_.push_back(name + " " + builtin_tag + " " +
                                     core::primitiveKindName(static_cast<core::PrimitiveKind>(i)));
        mesh_items_details_.push_back(builtin_detail);
        mesh_items_asset_paths_.push_back(std::string());
    }
    const std::string project_tag = std::string("[") + pick("项目", "Project") + "]";
    const std::string project_detail = pick("项目网格体", "Project mesh");
    for (const MeshAssetEntry& entry : ctx_.meshes.listMeshes()) {
        mesh_items_storage_.push_back(entry.display_name);
        mesh_items_search_.push_back(entry.display_name + " " + project_tag + " " + entry.relative_path);
        mesh_items_details_.push_back(project_detail);
        mesh_items_asset_paths_.push_back(entry.relative_path);
    }
    mesh_items_revision_ = ctx_.meshes.revision();
    mesh_items_root_ = ctx_.meshes.meshResourceDir();
}

bool ClassEditorWorkbench::componentInTemplate(core::Component* component) const {
    if (!template_actor_ || !component) return false;
    for (const std::shared_ptr<core::Component>& entry : template_actor_->components()) {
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
    return class_source_ == ActorClassSource::EngineCpp || class_source_ == ActorClassSource::EditorCpp ||
           class_source_ == ActorClassSource::ProjectCpp;
}

bool ClassEditorWorkbench::classDefaultsEditable() const { return !classReadOnly(); }

bool ClassEditorWorkbench::classCustom() const { return class_source_ == ActorClassSource::Custom; }

bool ClassEditorWorkbench::isComponentLocked(const core::Component* component) const {
    if (!component) return false;
    if (classReadOnly()) return true;
    if (class_source_ == ActorClassSource::ProjectCpp || class_source_ == ActorClassSource::PdScript) {
        return std::find(inherited_components_.begin(), inherited_components_.end(), component) !=
               inherited_components_.end();
    }
    return false;
}

const char* ClassEditorWorkbench::classSourceLabel() const {
    switch (class_source_) {
        case ActorClassSource::EngineCpp: return tr(Str::ClassEditorEngineClass);
        case ActorClassSource::EditorCpp: return tr(Str::ClassEditorEditorClass);
        case ActorClassSource::ProjectCpp: return tr(Str::ClassEditorProjectClass);
        case ActorClassSource::PdScript: return tr(Str::ClassEditorScriptClass);
        case ActorClassSource::Custom: return tr(Str::ClassEditorCustomClass);
    }
    return tr(Str::ClassEditorCustomClass);
}

void ClassEditorWorkbench::collectInheritedComponents(const core::Actor& base_actor) {
    inherited_components_.clear();
    if (!template_actor_) return;
    const std::vector<std::shared_ptr<core::Component>>& base_components = base_actor.components();
    const std::vector<std::shared_ptr<core::Component>>& derived_components = template_actor_->components();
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
        inherited_components_.push_back(derived_comp);
    }
}

void ClassEditorWorkbench::addComponentOfKind(int kind, core::Component* parent) {
    if (!template_actor_ || classReadOnly()) return;
    if (parent && !componentInTemplate(parent)) parent = nullptr;
    // 继承锁定的父组件允许添加新的自有子组件（子组件本身可编辑）。
    // 根节点不允许存在同级别组件：已有根组件时，新组件必须作为根组件的子组件加入。
    if (!parent && template_actor_) {
        if (core::Component* root = template_actor_->rootComponent()) parent = root;
    }
    pushUndo(Str::UndoClassAddComponent);
    core::Component* added = nullptr;
    if (kind == 0) {
        auto mesh = std::make_shared<core::StaticMeshComponent>(core::PrimitiveKind::Cube);
        mesh->setName(uniqueComponentName("static_mesh_"));
        added = parent ? template_actor_->addChildComponent(parent, mesh) : template_actor_->addComponent(mesh);
    } else if (kind == 1) {
        auto collider = std::make_shared<core::ColliderComponent>();
        collider->setName(uniqueComponentName("collider_"));
        const core::StaticMeshComponent* mesh = dynamic_cast<core::StaticMeshComponent*>(parent);
        if (!mesh) mesh = template_actor_->getComponent<core::StaticMeshComponent>();
        if (mesh) collider->setSourcePrimitive(mesh->mesh());
        added = parent ? template_actor_->addChildComponent(parent, collider) : template_actor_->addComponent(collider);
    } else {
        auto sound = std::make_shared<core::SoundSourceComponent>();
        sound->setName(uniqueComponentName("sound_source_"));
        added = parent ? template_actor_->addChildComponent(parent, sound) : template_actor_->addComponent(sound);
    }
    if (!added) return;
    if (context_menu_open_) {
        context_menu_open_ = false;
        context_submenu_open_ = false;
        context_root_ = false;
        context_component_ = nullptr;
    }
    selected_component_ = added;
    syncComponentEditor();
    updatePreviewBounds(true);
}

bool ClassEditorWorkbench::reparentComponentPreservingWorld(core::Component* source, core::Component* target,
                                                           bool invert) {
    if (!template_actor_ || !source || !target || source == target) return false;
    // 父子倒转仅对直系父子成立；孙节点及更深后代拖到祖先上时只作为该祖先的直接子节点。
    if (invert && source->parent() != target) invert = false;
    std::map<core::Component*, core::Mat4> old_world;
    for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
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
        if (!template_actor_->attachComponent(source, target, true)) return false;
        core::Mat4 inv_parent;
        if (!invertAffineMatrix(oldWorldOf(target), &inv_parent)) return false;
        const core::Mat4 local = inv_parent * oldWorldOf(source);
        return applyLocalTransform(source, local, false);
    }

    core::Component* target_parent = target->parent();
    template_actor_->detachComponent(source);
    if (target->parent()) template_actor_->detachComponent(target);
    if (target_parent && !template_actor_->attachComponent(source, target_parent, true)) return false;
    core::Mat4 parent_world;
    if (target_parent) {
        parent_world = oldWorldOf(target_parent);
    } else {
        // 子组件成为新根节点：Actor 位置迁移到新根的世界位置，新根局部偏移归零。
        template_actor_->setPosition(oldWorldOf(source).transformPoint(core::Vec3(0.0f)));
        parent_world = actorMatrix();
    }
    core::Mat4 inv_parent;
    if (!invertAffineMatrix(parent_world, &inv_parent)) return false;
    const core::Mat4 local_source = inv_parent * oldWorldOf(source);
    applyLocalTransform(source, local_source, source->parent() == nullptr);

    // 原父组件挂到新父组件下，并重算其相对变换以保持世界变换不变。
    if (!template_actor_->attachComponent(target, source, true)) return false;
    const core::Mat4 source_world = componentWorldMatrix(source);
    core::Mat4 inv_source;
    if (!invertAffineMatrix(source_world, &inv_source)) return false;
    const core::Mat4 local_target = inv_source * oldWorldOf(target);
    return applyLocalTransform(target, local_target, false);
}

void ClassEditorWorkbench::removeComponentSubtree(core::Component* component) {
    if (!component || !template_actor_ || !componentInTemplate(component)) return;
    if (isComponentLocked(component)) return;
    std::vector<core::Component*> subtree;
    std::vector<int> depths;
    collectSubtreeRows(component, 0, &subtree, &depths);
    auto in_subtree = [&](core::Component* candidate) {
        if (!candidate) return false;
        return std::find(subtree.begin(), subtree.end(), candidate) != subtree.end();
    };
    const bool selected_removed = in_subtree(selected_component_);
    const bool dragged_removed = in_subtree(drag_source_);
    pushUndo(Str::UndoClassRemoveComponent);
    template_actor_->removeComponent(component);
    if (selected_removed || !componentInTemplate(selected_component_)) {
        selected_component_ = nullptr;
    }
    if (dragged_removed) {
        drag_source_ = nullptr;
        drag_active_ = false;
    }
    if (context_component_ && !componentInTemplate(context_component_)) {
        context_component_ = nullptr;
        context_menu_open_ = false;
    }
    syncComponentEditor();
    updatePreviewBounds(true);
}

void ClassEditorWorkbench::drawComponentGraph(core::Ui& ui, const WorkbenchRect& r) {
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = std::max(80, r.w - 24);
    ui.header(cx, r.y + 10, cw, tr(Str::ClassEditorComponents));
    ui.fill(cx, r.y + 28, cw, 1, theme::palette().panel_border);
    const int bottom = r.y + r.h - 8;
    int cy = r.y + 36;

    // 只读 C++ 类用只读提示替代搜索框；可写类显示组件搜索框。
    const bool read_only = classReadOnly();
    if (read_only) {
        if (cy + 24 <= bottom) {
            ui.fill(cx, cy, cw, 24, theme::palette().panel_bg_soft);
            ui.stroke(cx, cy, cw, 24, theme::palette().panel_border);
            ui.text(cx + 6, cy + 5, tr(Str::ClassEditorReadOnlyShort), theme::palette().text_dim, 11, false,
                    cw - 12);
        }
        cy += 30;
    } else {
        if (cy + 24 <= bottom) {
            ui.textField(kIdComponentSearch, cx, cy, cw, 24, &component_search_);
            if (component_search_.empty() && !ctx_.ui.isEditingText()) {
                ui.text(cx + 6, cy + 5, tr(Str::ClassEditorSearchHint), theme::palette().text_faint, 11);
            }
        }
        cy += 30;
    }
    if (!template_actor_) return;
    row_hits_.clear();

    // 搜索结果列表：点击后添加为当前选中组件的子组件；选中只读组件或无选中时自动成为根组件。
    const std::string query = read_only ? std::string() : trimName(component_search_);
    if (!query.empty()) {
        std::vector<int> matches;
        for (int i = 0; i < kSearchCatalogCount; ++i) {
            if (searchEntryMatches(kSearchCatalog[i], query)) matches.push_back(i);
        }
        if (matches.empty()) {
            if (cy + 20 <= bottom) {
                ui.text(cx, cy + 2, tr(Str::ClassEditorNoSearchResult), theme::palette().text_dim, 12);
            }
            cy += 24;
        } else {
            const int max_results = 5;
            for (size_t i = 0; i < matches.size() && static_cast<int>(i) < max_results; ++i) {
                if (cy + 24 > bottom) break;
                const SearchCatalogEntry& entry = kSearchCatalog[matches[i]];
                if (ui.listRow(kIdSearchResult + static_cast<int>(i), cx, cy, cw, 24, searchEntryLabel(entry),
                               false)) {
                    const int component_kind = entry.kind;
                    component_search_.clear();
                    core::Component* parent = selected_component_;
                    if (isComponentLocked(parent)) parent = nullptr;
                    addComponentOfKind(component_kind, parent);
                    return;
                }
                cy += 27;
            }
            cy += 4;
        }
        if (cy + 8 <= bottom) {
            ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
            cy += 8;
        }
    }

    if (template_actor_->components().empty()) {
        const int root_row_h = 24;
        if (cy + root_row_h <= bottom) {
            // 空类显示 root 节点占位：右键可快速添加组件，添加后由新组件覆盖 root。
            ui.listRow(kIdGraphRoot, cx, cy, cw, root_row_h, tr(Str::ClassEditorRootNode), false);
            ui.stroke(cx + 10, cy + 6, 12, 12, theme::palette().text_dim);
            const core::MouseState& mouse = ctx_.input.mouse;
            const bool root_hovered =
                mouse.x >= cx && mouse.y >= cy && mouse.x < cx + cw && mouse.y < cy + root_row_h;
            if (mouse.right_pressed) {
                if (root_hovered && !classReadOnly() && !ctx_.ui.popupOpen()) {
                    selected_component_ = nullptr;
                    context_component_ = nullptr;
                    context_root_ = true;
                    context_menu_open_ = true;
                    context_submenu_open_ = false;
                    context_menu_x_ = mouse.x;
                    context_menu_y_ = mouse.y;
                } else {
                    context_menu_open_ = false;
                    context_submenu_open_ = false;
                    context_root_ = false;
                    context_component_ = nullptr;
                }
            }
            cy += root_row_h + 4;
        }
        if (cy + 20 <= bottom) {
            ui.text(cx, cy + 2, tr(Str::ClassEditorNoComponents), theme::palette().text_faint, 11, false, cw);
        }
        return;
    }

    std::vector<core::Component*> components;
    std::vector<int> depths;
    collectComponentRows(&components, &depths);
    const int row_h = 24;
    for (size_t i = 0; i < components.size(); ++i) {
        core::Component* component = components[i];
        if (!component) continue;
        if (cy + row_h > bottom) break;
        const int depth = std::min(depths[i], 6);
        const int indent = depth * 14;
        const int rx = cx + indent;
        const int rw = std::max(40, cw - indent);
        if (component->parent() != nullptr && indent > 0) {
            ui.fill(rx - 8, cy + 1, 1, row_h - 2, theme::palette().panel_border);
            ui.fill(rx - 8, cy + row_h / 2, 6, 1, theme::palette().panel_border);
        }
        char label[160];
        componentLabel(component, label, sizeof(label));
        std::string row_label = label;
        const bool locked = isComponentLocked(component);
        if (locked) {
            const bool inherited = !classReadOnly() &&
                                   std::find(inherited_components_.begin(), inherited_components_.end(), component) !=
                                       inherited_components_.end();
            row_label += "  [";
            row_label += inherited ? tr(Str::ClassEditorInheritedTag) : tr(Str::ClassEditorReadOnlyTag);
            row_label += "]";
        }
        const bool active = (component == selected_component_);
        ui.listRow(kIdGraphRow + static_cast<int>(i), rx, cy, rw, row_h, row_label.c_str(), active);
        row_hits_.push_back(RowHit{component, rx, cy, rw, row_h});
        const Rgba icon_color = active ? theme::palette().text_on_active : theme::palette().text_dim;
        if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
            drawPrimitiveIcon(ui, static_cast<int>(mesh->mesh()), rx + 8, cy + 4, icon_color);
        } else if (dynamic_cast<core::ColliderComponent*>(component) != nullptr) {
            drawCollisionVolumeIcon(ui, rx + 8, cy + 4, icon_color);
        } else if (dynamic_cast<core::CameraComponent*>(component) != nullptr) {
            drawCameraIcon(ui, rx + 8, cy + 4, icon_color);
        } else {
            ui.fill(rx + 10, cy + 6, 12, 12, icon_color);
        }
        cy += row_h + 3;
    }

    const core::MouseState& mouse = ctx_.input.mouse;
    core::Component* hovered = nullptr;
    RowHit hovered_hit;
    for (const RowHit& hit : row_hits_) {
        if (mouse.x >= hit.x && mouse.y >= hit.y && mouse.x < hit.x + hit.w && mouse.y < hit.y + hit.h) {
            hovered = hit.component;
            hovered_hit = hit;
            break;
        }
    }

    // 右键组件弹出上下文菜单：只读类不弹菜单；脚本类继承的父组件允许打开菜单并添加子组件，
    // 但不提供删除/修改父组件本身的选项。
    if (mouse.right_pressed) {
        if (hovered && !ctx_.ui.popupOpen()) {
            if (selected_component_ != hovered) {
                selected_component_ = hovered;
                syncComponentEditor();
            }
            if (!classReadOnly()) {
                context_component_ = hovered;
                context_root_ = false;
                context_menu_open_ = true;
                context_submenu_open_ = false;
                context_menu_x_ = mouse.x;
                context_menu_y_ = mouse.y;
            } else {
                context_menu_open_ = false;
                context_submenu_open_ = false;
                context_root_ = false;
                context_component_ = nullptr;
            }
        } else if (!hovered) {
            context_menu_open_ = false;
            context_submenu_open_ = false;
            context_root_ = false;
            context_component_ = nullptr;
        }
    }

    if (!context_menu_open_) {
        // 左键按下记录拖拽起点；按住并移动超过阈值后视为拖拽组件（只读组件不可拖拽）。
        if (mouse.left_pressed) {
            drag_source_ = hovered;
            drag_start_x_ = mouse.x;
            drag_start_y_ = mouse.y;
            drag_active_ = false;
        }
        if (mouse.left && drag_source_ && !isComponentLocked(drag_source_)) {
            if (std::abs(mouse.x - drag_start_x_) > 5 || std::abs(mouse.y - drag_start_y_) > 5) {
                drag_active_ = true;
            }
        }
        if (drag_active_ && drag_source_ && hovered) {
            const bool valid_target = hovered != drag_source_ && !isComponentLocked(hovered) &&
                                      !isSameOrDescendant(drag_source_, hovered);
            ui.stroke(hovered_hit.x - 1, hovered_hit.y - 1, hovered_hit.w + 2, hovered_hit.h + 2,
                      valid_target ? theme::palette().accent : theme::palette().warning);
        }
        if (mouse.left_released && drag_source_) {
            core::Component* source = drag_source_;
            if (drag_active_) {
                if (hovered && hovered != source && template_actor_ && !isComponentLocked(source) &&
                    !isComponentLocked(hovered)) {
                    if (!isSameOrDescendant(source, hovered)) {
                        pushUndo(Str::UndoClassReParent);
                        // 只有直系子组件拖到父组件上才倒转父子关系；
                        // 孙节点/更深后代拖到祖先上只成为该祖先的直接子组件。
                        const bool invert = source->parent() == hovered;
                        reparentComponentPreservingWorld(source, hovered, invert);
                    }
                }
            } else if (hovered == source) {
                selectComponent(source);
            }
            drag_source_ = nullptr;
            drag_active_ = false;
        }
        if (drag_active_ && drag_source_) {
            char drag_label[160];
            componentLabel(drag_source_, drag_label, sizeof(drag_label));
            const int label_w = ui.textWidth(drag_label, 12);
            const int gx = mouse.x + 12;
            const int gy = mouse.y + 10;
            ui.fill(gx - 6, gy - 3, label_w + 16, 22, theme::palette().canvas_badge_bg);
            ui.stroke(gx - 6, gy - 3, label_w + 16, 22, theme::palette().accent);
            ui.text(gx + 2, gy, drag_label, theme::palette().canvas_badge_text, 12);
        }
    }
}

void ClassEditorWorkbench::drawContextMenu(core::Ui& ui) {
    if (!context_menu_open_ || !template_actor_) return;
    if (context_root_) {
        if (classReadOnly() || !template_actor_->components().empty()) {
            context_menu_open_ = false;
            context_submenu_open_ = false;
            context_root_ = false;
            return;
        }
    } else if (!context_component_ || !componentInTemplate(context_component_) || classReadOnly()) {
        context_menu_open_ = false;
        context_submenu_open_ = false;
        context_root_ = false;
        context_component_ = nullptr;
        return;
    }

    auto pointInside = [](const WorkbenchRect& rect, int x, int y) {
        return x >= rect.x && y >= rect.y && x < rect.x + rect.w && y < rect.y + rect.h;
    };
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const bool root_target = context_root_;
    core::Component* target = context_component_;
    const bool target_locked = !root_target && target != nullptr && isComponentLocked(target);
    const int item_count = root_target ? 1 : (target_locked ? 1 : kContextMenuItems);
    const WorkbenchRect menu = contextMenuRect(screen_w, screen_h, context_menu_x_, context_menu_y_, item_count);
    const core::MouseState& mouse = ctx_.input.mouse;
    const bool menu_hovered = pointInside(menu, mouse.x, mouse.y);

    ui.fill(menu.x + 2, menu.y + 2, menu.w, menu.h, theme::palette().popup_shadow);
    ui.fill(menu.x, menu.y, menu.w, menu.h, theme::palette().panel_bg_soft);
    ui.stroke(menu.x, menu.y, menu.w, menu.h, theme::palette().panel_border);
    ui.blockRect(menu.x, menu.y, menu.w, menu.h);

    int action = 0;
    int iy = menu.y + 6;

    // 顶层“添加组件”项：悬停/点击展开子菜单。
    const int add_row_y = iy;
    const WorkbenchRect add_row{menu.x + 6, iy, menu.w - 12, 24};
    const bool add_hovered = pointInside(add_row, mouse.x, mouse.y);
    if (!ctx_.input.ui_draw_phase && add_hovered) context_submenu_open_ = true;
    if (ui.button(kIdCtxAddMenu, add_row.x, add_row.y, add_row.w, add_row.h,
                  tr(Str::ClassEditorAddComponent), context_submenu_open_)) {
        context_submenu_open_ = true;
    }
    const char* submenu_arrow = ">";
    const int arrow_w = ui.textWidth(submenu_arrow, 12, true);
    ui.text(add_row.x + add_row.w - arrow_w - 6, iy + 5, submenu_arrow, theme::palette().text_dim, 12, true);
    iy += kContextMenuItemHeight;

    if (!root_target && !target_locked) {
        if (ui.button(kIdCtxDelete, menu.x + 6, iy, menu.w - 12, 24, tr(Str::ClassEditorRemoveComponent))) {
            action = 1;
        }
        const WorkbenchRect delete_row{menu.x + 6, iy, menu.w - 12, 24};
        if (!ctx_.input.ui_draw_phase && pointInside(delete_row, mouse.x, mouse.y)) context_submenu_open_ = false;
        iy += kContextMenuItemHeight;
    }

    if (context_submenu_open_) {
        const WorkbenchRect submenu =
            contextSubmenuRect(screen_w, screen_h, menu, add_row_y, kSearchCatalogCount);
        const bool submenu_hovered = pointInside(submenu, mouse.x, mouse.y);
        if (!add_hovered && !submenu_hovered && menu_hovered) {
            context_submenu_open_ = false;
        } else {
            ui.fill(submenu.x + 2, submenu.y + 2, submenu.w, submenu.h, theme::palette().popup_shadow);
            ui.fill(submenu.x, submenu.y, submenu.w, submenu.h, theme::palette().panel_bg_soft);
            ui.stroke(submenu.x, submenu.y, submenu.w, submenu.h, theme::palette().panel_border);
            ui.blockRect(submenu.x, submenu.y, submenu.w, submenu.h);
            int sy = submenu.y + 6;
            for (int i = 0; i < kSearchCatalogCount; ++i) {
                if (ui.button(kIdCtxAddSubItemBase + i, submenu.x + 6, sy, submenu.w - 12, 24,
                              searchEntryLabel(kSearchCatalog[i]))) {
                    action = 100 + i;
                }
                sy += kContextMenuItemHeight;
            }
        }
    }

    if (action == 0) return;
    context_menu_open_ = false;
    context_submenu_open_ = false;
    context_root_ = false;
    context_component_ = nullptr;
    if (action >= 100) {
        const int index = action - 100;
        if (index >= 0 && index < kSearchCatalogCount) {
            component_search_.clear();
                    addComponentOfKind(kSearchCatalog[index].kind, root_target ? nullptr : target);
        }
    } else if (action == 1 && target) {
        removeComponentSubtree(target);
    }
}

void ClassEditorWorkbench::drawBasicParams(core::Ui& ui, const WorkbenchRect& r) {
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    const bool read_only = classReadOnly();
    const bool defaults_editable = classDefaultsEditable();
    ui.header(cx, r.y + 10, cw, tr(Str::ClassEditorBasicParams));
    if (read_only) {
        const char* tag = tr(Str::ClassEditorReadOnlyTag);
        const int tag_w = ui.textWidth(tag, 11, true);
        ui.text(r.x + r.w - 12 - tag_w - 4, r.y + 11, tag, theme::palette().warning, 11, true);
    }
    ui.fill(cx, r.y + 28, cw, 1, theme::palette().panel_border);
    const int top = r.y + 36;
    const int bottom = r.y + r.h - 8;
    if (bottom - top < 8 || !template_actor_) {
        if (basic_scroll_view_) basic_scroll_view_->visible = false;
        return;
    }

    const int view_h = bottom - top;
    if (basic_scroll_view_) {
        basic_scroll_view_->visible = true;
        basic_scroll_view_->setBounds(r.x, top, r.w, view_h);
        basic_scroll_view_->setContentHeight(static_cast<float>(std::max(basic_content_height_, view_h)));
    }
}

void ClassEditorWorkbench::drawBasicParamsContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                  int viewport_h, float scroll) {
    const bool read_only = classReadOnly();
    const bool defaults_editable = classDefaultsEditable();
    const int cx = viewport_x + 12;
    const int top = viewport_y;
    const int bottom = viewport_y + viewport_h;
    const int inner_w = std::max(60, viewport_w - 38);
    int cy = top - static_cast<int>(scroll);
    auto visible = [&](int y, int h) { return y + h > top && y < bottom; };
    auto label = [&](int y, const char* text) {
        if (visible(y, 16)) ui.text(cx, y, text, theme::palette().text_dim, 11);
    };

    label(cy + 2, tr(Str::ClassEditorClassName));
    cy += 16;
    if (visible(cy, 20)) {
        if (classCustom() && !read_only) {
            if (ui.textField(kIdClassName, cx, cy, inner_w, 20, &class_name_)) {
                if (template_actor_->name() != class_name_) {
                    pushUndo(Str::UndoClassDefaultParam);
                    template_actor_->setName(class_name_);
                }
            }
        } else {
            ui.text(cx, cy + 3, class_name_.c_str(), theme::palette().text, 12);
        }
    }
    cy += 26;

    label(cy + 2, tr(Str::ClassEditorClassType));
    cy += 16;
    if (visible(cy, 18)) ui.text(cx, cy + 1, class_type_key_.c_str(), theme::palette().text, 12);
    cy += 24;

    label(cy + 2, tr(Str::ClassEditorDefaultScale));
    cy += 16;
    const int fw = std::max(24, (inner_w - 12) / 3);
    if (visible(cy, 18)) {
        const core::Vec3 user_scale = core::axisScaleFromInternal(ctx_.document.axisMode(), template_actor_->scale());
        if (defaults_editable) {
            basic_scale_[0] = user_scale.x;
            basic_scale_[1] = user_scale.y;
            basic_scale_[2] = user_scale.z;
            bool changed = false;
            for (int i = 0; i < 3; ++i) {
                if (ui.numberField(kIdBasicScale + i, cx + i * (fw + 6), cy, fw, &basic_scale_[i], 0.05f, 200.0f, "",
                                   core::toRgba(transformGizmoAxisColor(i)))) {
                    changed = true;
                }
            }
            if (changed) {
                const core::Vec3 target_scale = core::axisScaleToInternal(
                    ctx_.document.axisMode(), core::Vec3(basic_scale_[0], basic_scale_[1], basic_scale_[2]));
                if (core::length(target_scale - template_actor_->scale()) > 1e-6f) {
                    pushUndo(Str::UndoClassDefaultParam);
                    template_actor_->setScale(target_scale);
                    updatePreviewBounds(false);
                }
            }
        } else {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%.2f   %.2f   %.2f", static_cast<double>(user_scale.x),
                          static_cast<double>(user_scale.y), static_cast<double>(user_scale.z));
            ui.text(cx, cy + 1, buf, theme::palette().text, 12);
        }
    }
    cy += 24;

    ui.header(cx, cy + 2, inner_w, tr(Str::PhysicsBodyHeader));
    cy += 22;
    if (defaults_editable) {
        if (visible(cy, 18)) {
            bool enabled = template_actor_->physics().enabled;
            if (ui.checkbox(kIdBasicPhys, cx, cy, inner_w, tr(Str::PhysicsEnable), &enabled)) {
                if (template_actor_->physics().enabled != enabled) {
                    pushUndo(Str::UndoClassDefaultParam);
                    template_actor_->physics().enabled = enabled;
                }
            }
        }
        cy += 22;
        if (visible(cy, 22)) {
            const Str motion_labels[3] = {Str::PhysicsMotionStatic, Str::PhysicsMotionDynamic,
                                          Str::PhysicsMotionKinematic};
            const int bw = std::max(30, (inner_w - 12) / 3);
            for (int i = 0; i < 3; ++i) {
                const bool active = static_cast<int>(template_actor_->physics().motion) == i;
                if (ui.button(kIdBasicMotion + i, cx + i * (bw + 6), cy, bw, 22, tr(motion_labels[i]), active)) {
                    if (static_cast<int>(template_actor_->physics().motion) != i) {
                        pushUndo(Str::UndoClassDefaultParam);
                        template_actor_->physics().motion = static_cast<core::ActorMotionType>(i);
                    }
                }
            }
        }
        cy += 28;
        if (visible(cy, 18)) {
            bool manual = template_actor_->physics().manual_mass;
            if (ui.checkbox(kIdBasicManualMass, cx, cy, inner_w, tr(Str::PhysicsManualMass), &manual)) {
                if (template_actor_->physics().manual_mass != manual) {
                    pushUndo(Str::UndoClassDefaultParam);
                    template_actor_->physics().manual_mass = manual;
                }
            }
        }
        cy += 22;
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, tr(Str::PhysicsMass), theme::palette().text_dim, 11);
            float mass = template_actor_->physics().manual_mass ? template_actor_->physics().mass : 0.0f;
            if (ui.numberField(kIdBasicMass, cx + 76, cy, std::max(30, inner_w - 76), &mass, 0.0f, 1000000.0f)) {
                if (!template_actor_->physics().manual_mass ||
                    std::fabs(template_actor_->physics().mass - mass) > 1e-6f) {
                    pushUndo(Str::UndoClassDefaultParam);
                    template_actor_->physics().manual_mass = true;
                    template_actor_->physics().mass = mass;
                }
            }
        }
        cy += 24;
    } else {
        const core::ActorPhysics& physics = template_actor_->physics();
        auto read_only_row = [&](Str label_id, const std::string& value) {
            if (visible(cy, 20)) {
                ui.text(cx, cy + 1, tr(label_id), theme::palette().text_dim, 11);
                ui.text(cx + 86, cy + 1, value.c_str(), theme::palette().text, 12, false,
                        std::max(20, inner_w - 86));
            }
            cy += 22;
        };
        const Str motion_labels[3] = {Str::PhysicsMotionStatic, Str::PhysicsMotionDynamic, Str::PhysicsMotionKinematic};
        const int motion_index = std::clamp(static_cast<int>(physics.motion), 0, 2);
        const char* on_text = tr(Str::GraphicsOn);
        const char* off_text = tr(Str::GraphicsOff);
        read_only_row(Str::PhysicsEnable, physics.enabled ? on_text : off_text);
        read_only_row(Str::ClassEditorMotionType, tr(motion_labels[motion_index]));
        read_only_row(Str::PhysicsManualMass, physics.manual_mass ? on_text : off_text);
        char mass_buf[64];
        std::snprintf(mass_buf, sizeof(mass_buf), "%.2f",
                      static_cast<double>(physics.manual_mass ? physics.mass : 0.0f));
        read_only_row(Str::PhysicsMass, mass_buf);
        if (visible(cy, 16)) {
            ui.text(cx, cy + 2, tr(Str::ClassEditorReadOnlyBasic), theme::palette().text_faint, 11, false, inner_w);
        }
        cy += 22;
    }

    basic_content_height_ = std::max(0, (cy + static_cast<int>(scroll)) - top);
    if (basic_scroll_view_) {
        basic_scroll_view_->setContentHeight(static_cast<float>(std::max(basic_content_height_, viewport_h)));
    }
}

void ClassEditorWorkbench::drawLockedComponentParams(core::Ui& ui, const WorkbenchRect& r) {
    if (!selected_component_ || !template_actor_) return;
    const int cx = r.x + 12;
    const int inner_w = std::max(60, r.w - 24);
    const int top = r.y + 36;
    const int bottom = r.y + r.h - 8;
    if (bottom - top < 8) return;

    const bool inherited = !classReadOnly() &&
                           std::find(inherited_components_.begin(), inherited_components_.end(),
                                     selected_component_) != inherited_components_.end();
    std::string note;
    if (inherited && !base_class_display_.empty()) {
        note = trf(Str::ClassEditorInheritedFrom, base_class_display_.c_str());
    } else {
        note = tr(Str::ClassEditorReadOnlyShort);
    }
    int cy = top + 2;
    ui.text(cx, cy, note.c_str(), theme::palette().warning, 11, false, std::max(20, inner_w));
    cy += 26;

    auto read_only_row = [&](const char* label_text, const std::string& value) {
        if (cy + 20 > bottom) return;
        ui.text(cx, cy + 1, label_text, theme::palette().text_dim, 11);
        ui.text(cx + 86, cy + 1, value.c_str(), theme::palette().text, 12, false, std::max(20, inner_w - 86));
        cy += 22;
    };

    const char* on_text = tr(Str::GraphicsOn);
    const char* off_text = tr(Str::GraphicsOff);
    char buf[192];
    if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(selected_component_)) {
        std::string mesh_label;
        if (mesh->meshAssetId().empty()) {
            mesh_label = primitiveLabel(static_cast<int>(mesh->mesh()));
        } else {
            mesh_label = mesh->meshAssetId();
            for (int i = core::primitiveKindCount(); i < static_cast<int>(mesh_items_asset_paths_.size()); ++i) {
                if (mesh_items_asset_paths_[static_cast<size_t>(i)] == mesh->meshAssetId()) {
                    mesh_label = mesh_items_storage_[static_cast<size_t>(i)];
                    break;
                }
            }
            if (mesh_label == mesh->meshAssetId() && !ctx_.meshes.exists(mesh->meshAssetId())) {
                mesh_label += pick(" [缺失]", " [Missing]");
            }
        }
        read_only_row(tr(Str::ClassEditorMesh), mesh_label);
        if (!mesh->meshAssetId().empty()) read_only_row(pick("引用", "Asset"), mesh->meshAssetId());
        const int slot_count = std::max(1, mesh->materialSlotCount());
        for (int i = 0; i < slot_count; ++i) {
            const core::MaterialSlot* slot = mesh->materialSlot(i);
            if (!slot) slot = &mesh->material;
            const core::MaterialSlot effective =
                i == 0 ? core::effectiveMaterialSlot(*slot, mesh->surface) : *slot;
            const std::string material_id =
                effective.material_id.empty() ? std::string("builtin:default") : effective.material_id;
            const std::string label =
                slot_count > 1 ? std::string(pick("材质槽", "Material Slot")) + " " + std::to_string(i + 1)
                               : std::string(pick("材质", "Material"));
            read_only_row(label.c_str(), material_id);
        }
    } else if (auto* collider = dynamic_cast<core::ColliderComponent*>(selected_component_)) {
        const core::ColliderShape& shape = collider->ensureShape(template_actor_->scale());
        std::snprintf(buf, sizeof(buf), "%s  LOD%d  parts %d  verts %d", core::colliderShapeName(collider->shapeKind()),
                      collider->generatedLod(), static_cast<int>(shape.parts.size()), shape.totalVertexCount());
        read_only_row(tr(Str::ColliderInfo), buf);
        read_only_row(tr(Str::ColliderTrigger), collider->trigger() ? on_text : off_text);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(collider->density()));
        read_only_row(tr(Str::ColliderDensity), buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(collider->frictionStatic()));
        read_only_row(tr(Str::ColliderFrictionStatic), buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(collider->frictionDynamic()));
        read_only_row(tr(Str::ColliderFrictionDynamic), buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(collider->restitution()));
        read_only_row(tr(Str::ColliderRestitution), buf);
        const core::Vec3 offset = collider->localOffset();
        std::snprintf(buf, sizeof(buf), "%.2f, %.2f, %.2f", static_cast<double>(offset.x),
                      static_cast<double>(offset.y), static_cast<double>(offset.z));
        read_only_row(tr(Str::ClassEditorLocalOffset), buf);
    } else if (auto* sound = dynamic_cast<core::SoundSourceComponent*>(selected_component_)) {
        read_only_row(pick("音频", "Audio"),
                      core::isBuiltinAudioReference(sound->audioAsset())
                          ? std::string(pick("内置：", "Built-in: ")) +
                                core::builtinAudioFileName(sound->audioAsset())
                          : sound->audioAsset());
        read_only_row(pick("模式", "Mode"),
                      sound->playbackMode() == core::SoundPlaybackMode::Global ? pick("全局", "Global")
                                                                               : pick("范围", "Range"));
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(sound->volume()));
        read_only_row(pick("音量", "Volume"), buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(sound->pitch()));
        read_only_row(pick("频率", "Pitch"), buf);
    } else if (auto* camera = dynamic_cast<core::CameraComponent*>(selected_component_)) {
        std::snprintf(buf, sizeof(buf), "%.1f°", static_cast<double>(camera->fovDegrees()));
        read_only_row(pick("视场角", "Field of View"), buf);
        std::snprintf(buf, sizeof(buf), "%.2f m", static_cast<double>(camera->nearPlane()));
        read_only_row(pick("近裁剪面", "Near Plane"), buf);
        std::snprintf(buf, sizeof(buf), "%.1f m", static_cast<double>(camera->farPlane()));
        read_only_row(pick("远裁剪面", "Far Plane"), buf);
    } else {
        read_only_row(tr(Str::ClassEditorClassType),
                      selected_component_->typeKey() ? selected_component_->typeKey() : "");
    }
}

void ClassEditorWorkbench::refreshMaterialItems() {
    if (material_items_revision_ != ctx_.materials.materials_.revision() || material_items_ids_.empty()) {
        material_items_revision_ = ctx_.materials.materials_.revision();
        material_items_storage_.clear();
        material_items_ids_.clear();
        const std::string builtin_tag = std::string(" [") + pick("内置", "Built-in") + "]";
        for (const core::MaterialAsset* material : ctx_.materials.materials_.builtinMaterials()) {
            if (!material) continue;
            material_items_storage_.push_back(material->name + builtin_tag);
            material_items_ids_.push_back(material->id);
        }
        for (const core::MaterialAsset* material : ctx_.materials.materials_.projectMaterials()) {
            if (!material) continue;
            material_items_storage_.push_back(material->name);
            material_items_ids_.push_back(material->id);
        }
        const std::string instance_tag = std::string(" [") + pick("实例", "Instance") + "]";
        for (const core::MaterialAsset* material : ctx_.materials.materials_.instanceMaterials()) {
            if (!material) continue;
            material_items_storage_.push_back(material->name + instance_tag);
            material_items_ids_.push_back(material->id);
        }
        material_items_ptrs_.clear();
        for (const std::string& label : material_items_storage_) material_items_ptrs_.push_back(label.c_str());
    }
}

void ClassEditorWorkbench::drawComponentParams(core::Ui& ui, const WorkbenchRect& r) {
    if (!selected_component_ || !template_actor_ || r.w <= 0 || r.h <= 0) {
        if (component_scroll_view_) component_scroll_view_->visible = false;
        return;
    }
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    char header_label[160];
    componentLabel(selected_component_, header_label, sizeof(header_label));
    ui.header(cx, r.y + 10, cw, header_label);
    ui.fill(cx, r.y + 28, cw, 1, theme::palette().panel_border);
    if (!ctx_.ui.popupOpen() &&
        (mesh_items_revision_ != ctx_.meshes.revision() || mesh_items_root_ != ctx_.meshes.meshResourceDir())) {
        refreshMeshItems();
    }
    if (isComponentLocked(selected_component_)) {
        if (component_scroll_view_) component_scroll_view_->visible = false;
        drawLockedComponentParams(ui, r);
        return;
    }
    const int top = r.y + 36;
    const int bottom = r.y + r.h - 8;
    if (bottom - top < 8) {
        if (component_scroll_view_) component_scroll_view_->visible = false;
        return;
    }

    const int view_h = bottom - top;
    if (component_scroll_view_) {
        component_scroll_view_->visible = true;
        component_scroll_view_->setBounds(r.x, top, r.w, view_h);
        component_scroll_view_->setContentHeight(static_cast<float>(std::max(component_content_height_, view_h)));
    }
}

void ClassEditorWorkbench::drawComponentParamsContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                      int viewport_h, float scroll) {
    const int cx = viewport_x + 12;
    const int top = viewport_y;
    const int bottom = viewport_y + viewport_h;
    const int inner_w = std::max(60, viewport_w - 38);
    int cy = top - static_cast<int>(scroll);
    auto visible = [&](int y, int h) { return y + h > top && y < bottom; };
    auto label = [&](int y, const char* text) {
        if (visible(y, 16)) ui.text(cx, y, text, theme::palette().text_dim, 11);
    };

    // 所有可编辑组件均可设置局部变换（也可在视口中按移动/旋转/缩放模式左键拖动）。
    const int fw3 = std::max(24, (inner_w - 12) / 3);
    auto transform_row = [&](int id_base, Str label_id, const core::Vec3& value, float lo, float hi,
                             auto apply) {
        label(cy + 2, tr(label_id));
        cy += 16;
        if (visible(cy, 18)) {
            float fields[3] = {value.x, value.y, value.z};
            bool changed = false;
            for (int i = 0; i < 3; ++i) {
                if (ui.numberField(id_base + i, cx + i * (fw3 + 6), cy, fw3, &fields[i], lo, hi, "",
                                   core::toRgba(transformGizmoAxisColor(i)))) {
                    changed = true;
                }
            }
            if (changed) apply(core::Vec3(fields[0], fields[1], fields[2]));
        }
        cy += 24;
    };
    ui.header(cx, cy + 2, inner_w, tr(Str::ClassEditorLocalTransform));
    cy += 20;
    if (isRootComponent(selected_component_)) {
        // 根组件固定在 Actor 原点，禁止移动/修改局部偏移。
        label(cy + 2, tr(Str::ClassEditorLocalOffset));
        cy += 16;
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, tr(Str::ClassEditorRootMoveLocked), theme::palette().text_faint, 11, false, inner_w);
        }
        cy += 24;
    } else {
        transform_row(kIdCompOffset, Str::ClassEditorLocalOffset, selected_component_->localOffset(), -100.0f,
                      100.0f, [&](const core::Vec3& value) {
                          if (core::length(value - selected_component_->localOffset()) <= 1e-6f) return;
                          pushUndo(Str::UndoClassTransform);
                          selected_component_->setLocalOffset(value);
                      });
    }
    {
        const core::Vec3d rotation = selected_component_->localRotationDegrees();
        const core::Vec3 degrees(static_cast<float>(rotation.x), static_cast<float>(rotation.y),
                                 static_cast<float>(rotation.z));
        transform_row(kIdCompRotation, Str::ClassEditorLocalRotation, degrees, -360.0f, 360.0f,
                      [&](const core::Vec3& value) {
                          const core::Vec3d current = selected_component_->localRotationDegrees();
                          if (std::fabs(value.x - current.x) <= 1e-6 &&
                              std::fabs(value.y - current.y) <= 1e-6 &&
                              std::fabs(value.z - current.z) <= 1e-6) {
                              return;
                          }
                          pushUndo(Str::UndoClassTransform);
                          selected_component_->setLocalRotationDegrees(core::Vec3d(value.x, value.y, value.z));
                      });
    }
    transform_row(kIdCompScale, Str::ClassEditorLocalScale, selected_component_->localScale(), 0.01f, 100.0f,
                  [&](const core::Vec3& value) {
                      const core::Vec3 target(std::max(0.01f, value.x), std::max(0.01f, value.y),
                                              std::max(0.01f, value.z));
                      if (core::length(target - selected_component_->localScale()) <= 1e-6f) return;
                      pushUndo(Str::UndoClassTransform);
                      selected_component_->setLocalScale(target);
                  });
    cy += 6;

    if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(selected_component_)) {
        auto currentChoice = [&]() -> int {
            if (mesh->meshAssetId().empty()) {
                const int kind = static_cast<int>(mesh->mesh());
                return kind >= 0 && kind < core::primitiveKindCount() ? kind : 0;
            }
            for (int i = core::primitiveKindCount(); i < static_cast<int>(mesh_items_asset_paths_.size()); ++i) {
                if (mesh_items_asset_paths_[static_cast<size_t>(i)] == mesh->meshAssetId()) return i;
            }
            return -1;
        };
        int current_choice = currentChoice();
        const int mesh_kind = static_cast<int>(mesh->mesh());
        if (mesh_dropdown_synced_kind_ != mesh_kind || mesh_dropdown_synced_asset_ != mesh->meshAssetId() ||
            mesh_dropdown_synced_revision_ != mesh_items_revision_) {
            mesh_dropdown_synced_kind_ = mesh_kind;
            mesh_dropdown_synced_asset_ = mesh->meshAssetId();
            mesh_dropdown_synced_revision_ = mesh_items_revision_;
            mesh_dropdown_index_ = current_choice;
        }
        if (mesh_dropdown_index_ >= 0 && mesh_dropdown_index_ < static_cast<int>(mesh_items_storage_.size()) &&
            mesh_dropdown_index_ != current_choice) {
            if (mesh_dropdown_index_ < core::primitiveKindCount()) {
                const auto kind = static_cast<core::PrimitiveKind>(mesh_dropdown_index_);
                if (!(mesh->meshAssetId().empty() && mesh->mesh() == kind)) {
                    pushUndo(Str::UndoClassComponentParam);
                    mesh->setMesh(kind);
                    updatePreviewBounds(false);
                }
            } else {
                const std::string path = mesh_items_asset_paths_[static_cast<size_t>(mesh_dropdown_index_)];
                std::string error;
                pushUndo(Str::UndoClassComponentParam);
                if (!ctx_.document.world_.setMeshAsset(*mesh, path, &error)) {
                    ctx_.status.setStatusTransient(
                        std::string(pick("网格加载失败：", "Mesh load failed: ")) + error, 5.0f);
                } else {
                    updatePreviewBounds(false);
                }
            }
            current_choice = currentChoice();
            mesh_dropdown_synced_kind_ = static_cast<int>(mesh->mesh());
            mesh_dropdown_synced_asset_ = mesh->meshAssetId();
            mesh_dropdown_synced_revision_ = mesh_items_revision_;
            mesh_dropdown_index_ = current_choice;
        }
        if (mesh_dropdown_index_ < -1 || mesh_dropdown_index_ >= static_cast<int>(mesh_items_storage_.size())) {
            mesh_dropdown_index_ = current_choice;
        }
        std::string current_label;
        if (mesh_dropdown_index_ >= 0 && mesh_dropdown_index_ < static_cast<int>(mesh_items_storage_.size())) {
            current_label = mesh_items_storage_[static_cast<size_t>(mesh_dropdown_index_)];
        } else if (!mesh->meshAssetId().empty()) {
            current_label = mesh->meshAssetId();
            if (!ctx_.meshes.exists(mesh->meshAssetId())) current_label += pick(" [缺失]", " [Missing]");
        } else {
            current_label = primitiveLabel(static_cast<int>(mesh->mesh()));
        }
        const int label_w = 64;
        const int field_x = cx + label_w;
        const int fields_w = std::max(40, inner_w - label_w);
        if (visible(cy, 22)) {
            ui.text(cx, cy + 4, tr(Str::ClassEditorMesh), theme::palette().text_dim, 11, false, label_w - 4);
            ui.searchableDropdown(kIdMeshDropdown, field_x, cy, fields_w, 22, current_label.c_str(),
                                  mesh_items_search_, &mesh_dropdown_index_, &mesh_search_,
                                  pick("搜索内置图元或项目网格体...", "Search built-in or project meshes..."), {},
                                  mesh_items_storage_, mesh_items_details_);
        }
        cy += 26;
        if (!mesh->meshAssetId().empty()) {
            if (visible(cy, 18)) {
                ui.text(cx, cy + 1, pick("引用", "Asset"), theme::palette().text_dim, 11, false, label_w - 4);
                ui.text(field_x, cy + 1, mesh->meshAssetId().c_str(), theme::palette().accent, 11, false, fields_w);
            }
            cy += 22;
        }
        const int slot_count = std::max(1, mesh->materialSlotCount());
        refreshMaterialItems();
        if (material_dropdown_indices_.size() != static_cast<size_t>(slot_count)) {
            material_dropdown_indices_.resize(static_cast<size_t>(slot_count), 0);
            material_synced_ids_.resize(static_cast<size_t>(slot_count));
        }
        for (int slot = 0; slot < slot_count; ++slot) {
            core::MaterialSlot* material_slot = mesh->materialSlot(slot);
            if (!material_slot) material_slot = &mesh->material;
            const core::MaterialSlot material =
                slot == 0 ? core::effectiveMaterialSlot(*material_slot, mesh->surface) : *material_slot;
            const size_t slot_array_index = static_cast<size_t>(slot);
            if (material_synced_ids_[slot_array_index] != material.material_id) {
                material_synced_ids_[slot_array_index] = material.material_id;
                material_dropdown_indices_[slot_array_index] = 0;
                for (int i = 0; i < static_cast<int>(material_items_ids_.size()); ++i) {
                    if (material_items_ids_[static_cast<size_t>(i)] == material.material_id) {
                        material_dropdown_indices_[slot_array_index] = i;
                        break;
                    }
                }
            }
            if (visible(cy, 22)) {
                const std::string slot_label =
                    slot_count == 1 ? std::string(pick("材质", "Material"))
                                    : (std::string(pick("材质槽 ", "Slot ")) + std::to_string(slot + 1));
                ui.text(cx, cy + 4, slot_label.c_str(), theme::palette().text_dim, 11, false, label_w - 4);
                ui.dropdown(kIdMeshMaterialBase + slot, field_x, cy, fields_w, 22, material_items_ptrs_.data(),
                            static_cast<int>(material_items_ptrs_.size()),
                            &material_dropdown_indices_[slot_array_index]);
                if (material_dropdown_indices_[slot_array_index] >= 0 &&
                    material_dropdown_indices_[slot_array_index] < static_cast<int>(material_items_ids_.size())) {
                    const std::string& chosen =
                        material_items_ids_[static_cast<size_t>(material_dropdown_indices_[slot_array_index])];
                    if (chosen != material.material_id) {
                        pushUndo(Str::UndoClassComponentParam);
                        material_slot->material_id = chosen;
                        material_slot->clearOverrides();
                        if (slot == 0) mesh->surface = core::Surface();
                        material_synced_ids_[slot_array_index] = chosen;
                        ctx_.materials.materials_.touch();
                    }
                }
            }
            cy += 26;
        }
    } else if (auto* collider = dynamic_cast<core::ColliderComponent*>(selected_component_)) {
        const core::ColliderShape& shape = collider->ensureShape(template_actor_->scale());
        char info[224];
        std::snprintf(info, sizeof(info), "%s  LOD%d  parts %d  verts %d  layer %u  mask 0x%08X",
                      core::colliderShapeName(collider->shapeKind()), collider->generatedLod(),
                      static_cast<int>(shape.parts.size()), shape.totalVertexCount(), collider->layer(),
                      collider->mask());
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, info, theme::palette().text_dim, 11, false, inner_w);
        }
        cy += 24;
        if (visible(cy, 18)) {
            bool value = collider->trigger();
            if (ui.checkbox(kIdColTrigger, cx, cy, inner_w, tr(Str::ColliderTrigger), &value)) {
                if (value != collider->trigger()) {
                    pushUndo(Str::UndoClassComponentParam);
                    collider->setTrigger(value);
                }
            }
        }
        cy += 22;
        auto slider_row = [&](int id, Str label_id, float lo, float hi, float current, auto apply) {
            if (!visible(cy, 26)) {
                cy += 28;
                return;
            }
            float value = current;
            if (ui.slider(id, cx, cy, inner_w, 26, tr(label_id), &value, lo, hi) &&
                std::fabs(value - current) > 1e-6f) {
                pushUndo(Str::UndoClassComponentParam);
                apply(value);
            }
            cy += 28;
        };
        slider_row(kIdColDensity, Str::ColliderDensity, 0.0f, 5000.0f, collider->density(),
                   [&](float value) { collider->setDensity(value); });
        slider_row(kIdColFrictionStatic, Str::ColliderFrictionStatic, 0.0f, 1.5f, collider->frictionStatic(),
                   [&](float value) { collider->setFrictionStatic(value); });
        slider_row(kIdColFrictionDynamic, Str::ColliderFrictionDynamic, 0.0f, 1.5f, collider->frictionDynamic(),
                   [&](float value) { collider->setFrictionDynamic(value); });
        slider_row(kIdColRestitution, Str::ColliderRestitution, 0.0f, 1.0f, collider->restitution(),
                   [&](float value) { collider->setRestitution(value); });
    } else if (auto* sound = dynamic_cast<core::SoundSourceComponent*>(selected_component_)) {
        label(cy + 2, pick("音频", "Audio"));
        cy += 16;
        const std::vector<AudioAssetChoice> choices = ctx_.audios.audioChoices();
        std::vector<std::string> choice_labels;
        std::vector<std::string> choice_names;
        std::vector<std::string> choice_details;
        choice_labels.reserve(choices.size());
        choice_names.reserve(choices.size());
        choice_details.reserve(choices.size());
        for (const AudioAssetChoice& choice : choices) {
            choice_labels.push_back(choice.label);
            choice_names.push_back(choice.name);
            choice_details.push_back(choice.detail);
        }
        if (sound_audio_synced_ref_ != sound->audioAsset()) {
            sound_audio_synced_ref_ = sound->audioAsset();
            sound_audio_index_ = -1;
            for (int i = 0; i < static_cast<int>(choices.size()); ++i) {
                if (choices[static_cast<size_t>(i)].reference == sound->audioAsset()) {
                    sound_audio_index_ = i;
                    break;
                }
            }
        }
        if (visible(cy, 24)) {
            const std::string current_label = ctx_.audios.audioAssetLabel(sound->audioAsset());
            EditorContext* preview_ctx = &ctx_;
            ui.searchableDropdown(2035600, cx, cy, inner_w, 24, current_label.c_str(), choice_labels,
                                  &sound_audio_index_, &sound_audio_search_, pick("搜索音频...", "Search audio..."),
                                  [preview_ctx](int index) {
                                      if (index < 0) {
                                          preview_ctx->audios.stopPreview();
                                          return;
                                      }
                                      std::string error;
                                      if (!preview_ctx->audios.previewChoice(index, &error)) {
                                          preview_ctx->status.setStatusTransient(
                                              std::string(pick("试听失败：", "Preview failed: ")) + error, 4.0f);
                                      }
                                  },
                                  choice_names, choice_details);
        }
        if (sound_audio_index_ >= 0 && sound_audio_index_ < static_cast<int>(choices.size()) &&
            choices[static_cast<size_t>(sound_audio_index_)].reference != sound->audioAsset()) {
            pushUndo(Str::UndoClassComponentParam);
            sound->setAudioAsset(choices[static_cast<size_t>(sound_audio_index_)].reference);
            sound_audio_synced_ref_ = sound->audioAsset();
        }
        cy += 30;
        label(cy + 2, pick("播放模式", "Playback Mode"));
        cy += 16;
        if (visible(cy, 24)) {
            const int half = (inner_w - 6) / 2;
            if (ui.button(2035601, cx, cy, half, 24, pick("全局", "Global"),
                          sound->playbackMode() == core::SoundPlaybackMode::Global)) {
                if (sound->playbackMode() != core::SoundPlaybackMode::Global) {
                    pushUndo(Str::UndoClassComponentParam);
                    sound->setPlaybackMode(core::SoundPlaybackMode::Global);
                }
            }
            if (ui.button(2035602, cx + half + 6, cy, inner_w - half - 6, 24, pick("范围", "Range"),
                          sound->playbackMode() == core::SoundPlaybackMode::Range)) {
                if (sound->playbackMode() != core::SoundPlaybackMode::Range) {
                    pushUndo(Str::UndoClassComponentParam);
                    sound->setPlaybackMode(core::SoundPlaybackMode::Range);
                }
            }
        }
        cy += 30;
        auto slider_row = [&](int id, const char* text, float lo, float hi, float current, auto apply) {
            if (!visible(cy, 26)) {
                cy += 28;
                return;
            }
            float value = current;
            if (ui.slider(id, cx, cy, inner_w, 26, text, &value, lo, hi) &&
                std::fabs(value - current) > 1e-6f) {
                pushUndo(Str::UndoClassComponentParam);
                apply(value);
            }
            cy += 28;
        };
        slider_row(2035603, pick("音量", "Volume"), 0.0f, 1.0f, sound->volume(),
                   [&](float value) { sound->setVolume(value); });
        slider_row(2035604, pick("起始偏移（秒）", "Start Offset (s)"), 0.0f, 600.0f, sound->startOffset(),
                   [&](float value) { sound->setStartOffset(value); });
        slider_row(2035605, pick("启动延迟（秒）", "Start Delay (s)"), 0.0f, 60.0f, sound->startDelay(),
                   [&](float value) { sound->setStartDelay(value); });
        slider_row(2035606, pick("频率倍率", "Pitch"), 0.25f, 4.0f, sound->pitch(),
                   [&](float value) { sound->setPitch(value); });
        if (sound->playbackMode() == core::SoundPlaybackMode::Range) {
            slider_row(2035607, pick("衰减起点（米）", "Range Start (m)"), 0.0f, 200.0f, sound->minDistance(),
                       [&](float value) { sound->setMinDistance(value); });
            slider_row(2035608, pick("最大距离（米）", "Max Distance (m)"), 1.0f, 1000.0f, sound->maxDistance(),
                       [&](float value) { sound->setMaxDistance(value); });
            slider_row(2035609, pick("衰减指数", "Attenuation"), 0.1f, 8.0f, sound->attenuationExponent(),
                       [&](float value) { sound->setAttenuationExponent(value); });
        }
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, pick("仅在游玩和调试模式下发声", "Sounds only in Play and Test modes"),
                    theme::palette().text_faint, 11, false, inner_w);
        }
        cy += 24;
    } else {
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, selected_component_->typeKey() ? selected_component_->typeKey() : "",
                    theme::palette().text, 12, false, inner_w);
        }
        cy += 24;
    }

    cy += 8;
    component_content_height_ = std::max(0, (cy + static_cast<int>(scroll)) - top);
    if (component_scroll_view_) {
        component_scroll_view_->setContentHeight(static_cast<float>(std::max(component_content_height_, viewport_h)));
    }
}

void ClassEditorWorkbench::drawViewportFrame(core::Ui& ui, const WorkbenchRect& r) {
    if (r.w <= 0 || r.h <= 0) return;
    ui.stroke(r.x, r.y, r.w, r.h, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);

    const char* title = tr(Str::ClassEditorViewport);
    const int title_w = ui.textWidth(title, 12);
    ui.fill(r.x + 10, r.y + 10, title_w + 20, 24, theme::palette().canvas_badge_bg);
    ui.text(r.x + 20, r.y + 16, title, theme::palette().canvas_badge_text, 12);

    // 视口顶部右侧的相机速度滑条（共用 HUD 控件，绑定并记录到编辑器设置）。
    if (viewport_speed_rect_.w > 0 && viewport_speed_rect_.h > 0) {
        const WorkbenchRect& sr = viewport_speed_rect_;
        drawCameraSpeedControl(ui, kIdViewportSpeed, sr.x, sr.y, sr.w, sr.h, &class_editor_camera_speed_,
                               tr(Str::SliderCameraSpeed));
    }

    // 组件变换模式按钮：移动 / 旋转 / 缩放（左键在视口中拖动选中组件）。
    const Str mode_labels[3] = {Str::TransformMove, Str::TransformRotate, Str::TransformScale};
    const int mode_ids[3] = {kIdComponentModeMove, kIdComponentModeRotate, kIdComponentModeScale};
    for (int i = 0; i < 3; ++i) {
        const WorkbenchRect& mr = component_mode_rects_[i];
        if (mr.w <= 0 || mr.h <= 0) continue;
        const bool active = static_cast<int>(component_transform_mode_) == i;
        if (ui.button(mode_ids[i], mr.x, mr.y, mr.w, mr.h, tr(mode_labels[i]), active)) {
            component_transform_mode_ = static_cast<TransformMode>(i);
        }
    }
    if (component_transform_mode_ == TransformMode::Move && selected_component_ &&
        isRootComponent(selected_component_) && component_mode_rects_[0].w > 0) {
        ui.text(component_mode_rects_[0].x, component_mode_rects_[0].y + component_mode_rects_[0].h + 6,
                tr(Str::ClassEditorRootMoveLocked), theme::palette().text_dim, 11, false,
                std::max(40, r.w - 24));
    }
    if (component_drag_active_) {
        component_gizmo_hover_ = -1;
    }

    // 视口底部右侧的操作提示。
    const char* hint = tr(Str::ClassEditorViewportHint);
    const int hint_w = ui.textWidth(hint, 11);
    const int hint_x = r.x + r.w - hint_w - 26;
    const int hint_y = r.y + r.h - 32;
    if (hint_x > r.x + 120) {
        ui.fill(hint_x, hint_y, hint_w + 16, 22, theme::palette().canvas_badge_bg);
        ui.text(hint_x + 8, hint_y + 4, hint, theme::palette().canvas_badge_text, 11);
    }

    // 视口左下角 XYZ 轴向指示器（共用绘制函数）。
    if (r.w >= 200 && r.h >= 180) {
        drawViewportAxisIndicator(ui, preview_camera_.view(), ctx_.document.axisMode(), r.x + 54, r.y + r.h - 56, 40, 22.0f,
                                  29.0f);
    }

    // 没有任何组件时在世界根节点位置显示问号占位：投影到屏幕并随相机距离缩放，
    // 使其固定在场景原点而不是始终贴屏幕中心跟随镜头。
    if (template_actor_ && template_actor_->components().empty()) {
        const core::Vec3 anchor = template_actor_->position() + core::Vec3(0.0f, 0.5f, 0.0f);
        const core::Mat4 vp = preview_camera_.projection() * preview_camera_.view();
        const core::Vec4 clip = vp * core::Vec4(anchor, 1.0f);
        if (clip.w > 1e-4f) {
            const float ndc_x = clip.x / clip.w;
            const float ndc_y = clip.y / clip.w;
            if (ndc_x >= -1.0f && ndc_x <= 1.0f && ndc_y >= -1.0f && ndc_y <= 1.0f) {
                const float dist = core::length(anchor - preview_camera_.position());
                const float tan_half =
                    std::tan(preview_camera_.fov_y_deg * 0.5f * 3.14159265358979323846f / 180.0f);
                const float pixels_per_unit =
                    (static_cast<float>(r.h) * 0.5f) / std::max(0.001f, tan_half * std::max(0.01f, dist));
                const int mark_size = std::clamp(static_cast<int>(1.6f * pixels_per_unit), 18, 140);
                const int center_x = r.x + static_cast<int>((ndc_x * 0.5f + 0.5f) * static_cast<float>(r.w));
                const int center_y = r.y + static_cast<int>((0.5f - ndc_y * 0.5f) * static_cast<float>(r.h));
                const char* mark = "?";
                const int mark_w = ui.textWidth(mark, mark_size, true);
                const int mark_x = center_x - mark_w / 2;
                const int mark_y = center_y - mark_size / 2 - 6;
                if (mark_x + mark_w >= r.x && mark_x < r.x + r.w && mark_y >= r.y && mark_y + mark_size <= r.y + r.h) {
                    ui.text(mark_x, mark_y, mark, theme::palette().text_bright, mark_size, true);
                    const char* empty_label = tr(Str::ClassEditorEmptyRoot);
                    const int label_w = ui.textWidth(empty_label, 12);
                    ui.text(center_x - label_w / 2, mark_y + mark_size + 6, empty_label,
                            theme::palette().text_dim, 12);
                }
            }
        }
    }
}

void ClassEditorWorkbench::drawComponentSolid(core::Component* component) {
    if (!component || !template_actor_) return;
    if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
        // 类编辑器视口按组件材质槽渲染：项目网格体按子网格部件分别取材质槽。
        const std::shared_ptr<const core::MeshAsset>& asset = mesh->meshAsset();
        const core::Mesh* base_mesh = nullptr;
        std::vector<core::MeshInstance> instances;
        core::MeshInstance base_instance;
        base_instance.position = template_actor_->position();
        base_instance.rotation = template_actor_->rotation();
        base_instance.scale = template_actor_->scale();
        base_instance.model_matrix = componentWorldMatrix(component);
        base_instance.use_model_matrix = true;
        base_instance.albedo = core::Vec3(1.0f);
        base_instance.surface = mesh->surface;
        base_instance.instance_id = mesh->instanceId();
        base_instance.actor_id = template_actor_->id();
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
    if (!component || !template_actor_) return;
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
        const core::ColliderShape& shape = collider->ensureShape(template_actor_->scale());
        if (shape.empty()) return;
        const core::Vec3 position = template_actor_->position();
        const core::Mat4 rot = core::Mat4::rotationEulerDegrees(template_actor_->rotationDegrees());
        const std::vector<core::Vec3>& hull_segments = collider->convexHullWireSegments();
        if (!hull_segments.empty()) {
            for (size_t i = 0; i + 1 < hull_segments.size(); i += 2) {
                const core::Vec3 a = rot.transformVector(hull_segments[i]) + position;
                const core::Vec3 b = rot.transformVector(hull_segments[i + 1]) + position;
                preview_rasterizer_.drawLine(a, b, color, alpha, true, 0.0f, 0.0f, 0.0f, width_px);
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
    if (!template_actor_ || !selected_component_) return;
    if (!componentInTemplate(selected_component_)) return;
    const int hot = (component_drag_active_ && component_drag_handle_ >= 0) ? component_drag_handle_
                                                                            : component_gizmo_hover_;
    drawTransformGizmoHandles(preview_rasterizer_, selectedComponentGizmoFrame(), component_transform_mode_, hot,
                              ctx_.document.axisMode());
}
void ClassEditorWorkbench::drawComponentWires(core::Component* component) {
    if (!component) return;
    const bool selected = (component == selected_component_);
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
    if (!template_actor_) return;
    const core::Vec3 actor_position = template_actor_->position();
    const core::Mat4 actor_rotation = core::Mat4::rotationEulerDegrees(template_actor_->rotationDegrees());
    for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
        auto* mesh = component ? dynamic_cast<core::StaticMeshComponent*>(component.get()) : nullptr;
        if (!mesh || dynamic_cast<core::SkeletalMeshComponent*>(mesh) != nullptr) continue;
        if (!mesh->hasBuiltinCollider() || core::hasColliderCoveringMesh(*template_actor_, *mesh)) continue;
        const core::ColliderShape& shape = mesh->builtinColliderShape(template_actor_->scale());
        if (shape.empty()) continue;
        const std::vector<core::Vec3>& segments = mesh->builtinColliderWireSegments();
        for (size_t i = 0; i + 1 < segments.size(); i += 2) {
            const core::Vec3 a = actor_rotation.transformVector(segments[i]) + actor_position;
            const core::Vec3 b = actor_rotation.transformVector(segments[i + 1]) + actor_position;
            preview_rasterizer_.drawLine(a, b, core::Vec3(0.25f, 0.85f, 0.95f), 0.85f, true, 0.0f, 0.0f, 0.0f, 2);
        }
    }
    for (const std::shared_ptr<core::Component>& component : template_actor_->components()) {
        if (!component || component->parent() != nullptr) continue;
        drawComponentWires(component.get());
    }
    if (selected_component_) {
        drawComponentWire(selected_component_, core::Vec3(1.0f, 0.72f, 0.22f), 1.0f, 3);
        drawComponentTransformGizmo();
    }
}

bool ClassEditorWorkbench::captureClassEditorSnapshot(ClassEditorSnapshot* out) const {
    if (!out || !template_actor_) return false;
    out->type_key = class_type_key_;
    out->class_name = class_name_;
    out->source = class_source_;
    out->read_only = editor_read_only_;
    out->base_display = base_class_display_;
    out->template_actor = template_actor_->clone();
    const std::vector<std::shared_ptr<core::Component>>& components = template_actor_->components();
    for (size_t i = 0; i < components.size(); ++i) {
        if (std::find(inherited_components_.begin(), inherited_components_.end(), components[i].get()) !=
            inherited_components_.end()) {
            out->inherited_indices.push_back(static_cast<int>(i));
        }
        if (components[i].get() == selected_component_) {
            out->selected_index = static_cast<int>(i);
        }
    }
    return true;
}

bool ClassEditorWorkbench::restoreClassEditorSnapshot(const ClassEditorSnapshot& snapshot) {
    if (!snapshot.template_actor) return false;
    template_actor_ = snapshot.template_actor->clone();
    if (template_actor_) {
        template_actor_->setId(0);
        template_actor_->setRotation(core::Vec3(0.0f));
    }
    class_type_key_ = snapshot.type_key;
    class_name_ = snapshot.class_name;
    class_source_ = snapshot.source;
    editor_read_only_ = snapshot.read_only;
    modified_ = !classReadOnly();
    base_class_display_ = snapshot.base_display;
    inherited_components_.clear();
    scroll_component_ = nullptr;
    if (component_scroll_view_) component_scroll_view_->resetScroll();
    if (basic_scroll_view_) basic_scroll_view_->resetScroll();
    context_menu_open_ = false;
    context_submenu_open_ = false;
    context_root_ = false;
    context_component_ = nullptr;
    drag_source_ = nullptr;
    drag_active_ = false;
    component_drag_active_ = false;
    component_drag_undo_recorded_ = false;
    component_drag_handle_ = kGizmoHandleNone;
    component_gizmo_hover_ = -1;
    component_gizmo_drag_ = TransformGizmoDragState();
    const std::vector<std::shared_ptr<core::Component>>& components =
        template_actor_ ? template_actor_->components() : std::vector<std::shared_ptr<core::Component>>();
    for (int index : snapshot.inherited_indices) {
        if (index >= 0 && index < static_cast<int>(components.size()) && components[static_cast<size_t>(index)]) {
            inherited_components_.push_back(components[static_cast<size_t>(index)].get());
        }
    }
    selected_component_ = nullptr;
    if (snapshot.selected_index >= 0 && snapshot.selected_index < static_cast<int>(components.size())) {
        selected_component_ = components[static_cast<size_t>(snapshot.selected_index)].get();
    }
    component_drag_parent_inverse_linear_ = core::Mat4();
    syncComponentEditor();
    updatePreviewBounds(false);
    return true;
}
void ClassEditorWorkbench::onActivated() {}

void ClassEditorWorkbench::onDeactivated() {}
}  // namespace editor
}  // namespace cec
