#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "editor/EditorUiIds.h"
#include "i18n/I18n.h"
#include "render/Mesh.h"
#include "scene/Actor.h"
#include "scene/CameraComponent.h"
#include "scene/ColliderComponent.h"
#include "scene/Component.h"
#include "scene/SoundSourceComponent.h"
#include "scene/StaticMeshComponent.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

namespace detail_classeditor {

// 立即模式控件 id：与 UiNode 分配的控件 id（10 万段）及 slider 派生的数值框 id（+100 万）错开。
constexpr int kIdBack = ui_id_ranges::kClassHeader.control(0);
constexpr int kIdComponentSearch = ui_id_ranges::kClassHeader.control(20);
constexpr int kIdCtxAddMenu = ui_id_ranges::kClassHeader.control(30);
constexpr int kIdCtxDelete = ui_id_ranges::kClassHeader.control(33);
constexpr int kIdCtxAddSubItemBase = ui_id_ranges::kClassHeader.control(60);
constexpr int kIdViewportSpeed = ui_id_ranges::kClassHeader.control(40);
constexpr int kIdComponentModeMove = ui_id_ranges::kClassHeader.control(50);
constexpr int kIdComponentModeRotate = ui_id_ranges::kClassHeader.control(51);
constexpr int kIdComponentModeScale = ui_id_ranges::kClassHeader.control(52);
constexpr int kIdGraphRoot = ui_id_ranges::kClassHeader.control(990);
constexpr int kIdGraphRow = ui_id_ranges::kClassGraphRow.control(0);
constexpr int kIdSearchResult = ui_id_ranges::kClassSearchResult.control(0);
constexpr int kIdClassName = ui_id_ranges::kClassBasic.control(0);
constexpr int kIdBasicScale = ui_id_ranges::kClassBasic.control(1);
constexpr int kIdBasicPhys = ui_id_ranges::kClassBasic.control(6);
constexpr int kIdBasicMotion = ui_id_ranges::kClassBasic.control(10);
constexpr int kIdBasicManualMass = ui_id_ranges::kClassBasic.control(14);
constexpr int kIdBasicMass = ui_id_ranges::kClassBasic.control(15);
constexpr int kIdMeshDropdown = ui_id_ranges::kClassMesh.control(0);
constexpr int kIdMeshMaterialBase = ui_id_ranges::kClassBasic.control(5500);
constexpr int kIdMatPbr = ui_id_ranges::kClassMesh.control(2);
constexpr int kIdMatMetallic = ui_id_ranges::kClassMesh.control(10);
constexpr int kIdMatRoughness = ui_id_ranges::kClassMesh.control(11);
constexpr int kIdMatOcclusion = ui_id_ranges::kClassMesh.control(12);
constexpr int kIdMatEmission = ui_id_ranges::kClassMesh.control(13);
constexpr int kIdMatCutoff = ui_id_ranges::kClassMesh.control(14);
constexpr int kIdMatBake = ui_id_ranges::kClassMesh.control(15);
constexpr int kIdMatColorMap = ui_id_ranges::kClassMesh.control(20);
constexpr int kIdMatNormalMap = ui_id_ranges::kClassMesh.control(21);
constexpr int kIdMatOrmMap = ui_id_ranges::kClassMesh.control(22);
constexpr int kIdColTrigger = ui_id_ranges::kClassMesh.control(30);
constexpr int kIdColDensity = ui_id_ranges::kClassMesh.control(31);
constexpr int kIdColFrictionStatic = ui_id_ranges::kClassMesh.control(32);
constexpr int kIdColFrictionDynamic = ui_id_ranges::kClassMesh.control(33);
constexpr int kIdColRestitution = ui_id_ranges::kClassMesh.control(34);
constexpr int kIdColOffset = ui_id_ranges::kClassMesh.control(35);
constexpr int kIdColShapeBase = ui_id_ranges::kClassMesh.control(40);
constexpr int kIdCompOffset = ui_id_ranges::kClassComponent.control(0);
constexpr int kIdCompRotation = ui_id_ranges::kClassComponent.control(3);
constexpr int kIdCompScale = ui_id_ranges::kClassComponent.control(6);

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
    {1, Str::ClassEditorComponentColliderBox,
     "box collider|collider component|collision|cube|box|trigger|盒体碰撞体|碰撞体|碰撞|触发器|盒体|长方体"},
    {2, Str::ClassEditorComponentSound,
     "sound source component|sound|audio|speaker|音源组件|音源|音频|声音"},
    {3, Str::ClassEditorComponentColliderCapsule,
     "capsule collider|collider component|collision|capsule|pill|trigger|胶囊体碰撞体|碰撞体|碰撞|胶囊体|胶囊|触发器"},
    {4, Str::ClassEditorComponentColliderSphere,
     "sphere collider|collider component|collision|sphere|ball|trigger|球体碰撞体|碰撞体|碰撞|球体|球|触发器"},
};
constexpr int kSearchCatalogCount = static_cast<int>(sizeof(kSearchCatalog) / sizeof(kSearchCatalog[0]));

inline std::string lowerText(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

inline bool fuzzySubsequence(const std::string& query, const std::string& token) {
    size_t qi = 0;
    for (size_t ti = 0; ti < token.size() && qi < query.size(); ++ti) {
        if (query[qi] == token[ti]) ++qi;
    }
    return qi == query.size();
}

inline bool searchEntryMatches(const SearchCatalogEntry& entry, const std::string& query) {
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

inline const char* searchEntryLabel(const SearchCatalogEntry& entry) { return tr(entry.label); }

inline const core::Mesh& sharedPreviewMesh(int kind) {
    static const core::Mesh meshes[7] = {
        core::MeshBuilder::cube(),      core::MeshBuilder::sphere(28, 18), core::MeshBuilder::cylinder(64),
        core::MeshBuilder::cone(64),    core::MeshBuilder::pyramid(),      core::MeshBuilder::torus(32, 14),
        core::MeshBuilder::plane(),
    };
    return meshes[std::clamp(kind, 0, 6)];
}

inline void collectSubtreeRows(core::Component* component, int depth, std::vector<core::Component*>* out_components,
                        std::vector<int>* out_depths) {
    if (!component) return;
    out_components->push_back(component);
    out_depths->push_back(depth);
    for (core::Component* child : component->children()) {
        collectSubtreeRows(child, depth + 1, out_components, out_depths);
    }
}

// 组件在关系图中的显示文本：优先显示组件在类中的命名，并附带关键几何信息。
inline void componentLabel(core::Component* component, char* out, int out_size) {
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

inline core::Mesh transformMeshByMatrix(const core::Mesh& source, const core::Mat4& matrix) {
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

inline bool invertLinear3x3(const core::Mat4& m, core::Mat4* out) {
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

inline bool invertAffineMatrix(const core::Mat4& m, core::Mat4* out) {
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
inline bool decomposeComponentMatrix(const core::Mat4& m, core::Vec3* out_offset, core::Vec3* out_euler,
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

inline bool rayIntersectsAabb(const core::Ray& ray, const core::Aabb& box, float* out_t) {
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

inline WorkbenchRect contextMenuRect(int screen_w, int screen_h, int x, int y, int item_count) {
    const int h = item_count * kContextMenuItemHeight + 12;
    WorkbenchRect rect;
    rect.w = kContextMenuWidth;
    rect.h = h;
    rect.x = std::clamp(x, 4, std::max(4, screen_w - rect.w - 4));
    rect.y = std::clamp(y, 4, std::max(4, screen_h - rect.h - 4));
    return rect;
}

// “添加组件”子菜单矩形：优先显示在主菜单右侧，空间不足时翻到左侧。
inline WorkbenchRect contextSubmenuRect(int screen_w, int screen_h, const WorkbenchRect& menu, int add_row_y,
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

}  // namespace editor
}  // namespace cec
