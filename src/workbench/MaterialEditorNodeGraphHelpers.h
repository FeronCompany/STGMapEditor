#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <set>
#include <string>
#include <vector>

#include "editor/EditorUiIds.h"
#include "i18n/I18n.h"
#include "render/MaterialNodeClass.h"
#include "render/Mesh.h"
#include "ui/Ui.h"

namespace cec {
namespace editor {

namespace detail_material_editor {
constexpr int kIdBack = ui_id_ranges::kMaterialEditor.control(0);
constexpr int kIdAddNode = ui_id_ranges::kMaterialEditor.control(10);
constexpr int kIdDeleteNode = ui_id_ranges::kMaterialEditor.control(11);
constexpr int kIdBlendOpaque = ui_id_ranges::kMaterialEditor.control(20);
constexpr int kIdBlendCutout = ui_id_ranges::kMaterialEditor.control(21);
constexpr int kIdShadingLit = ui_id_ranges::kMaterialEditor.control(22);
constexpr int kIdShadingUnlit = ui_id_ranges::kMaterialEditor.control(23);
constexpr int kIdTwoSided = ui_id_ranges::kMaterialEditor.control(24);
constexpr int kIdSave = ui_id_ranges::kMaterialEditor.control(25);
constexpr int kIdCopyBuiltin = ui_id_ranges::kMaterialEditor.control(26);
constexpr int kIdShape = ui_id_ranges::kMaterialEditor.control(30);
constexpr int kIdFitGraph = ui_id_ranges::kMaterialEditor.control(35);
constexpr int kIdRename = ui_id_ranges::kMaterialEditor.control(40);
constexpr int kIdNameField = ui_id_ranges::kMaterialEditor.control(41);
constexpr int kIdNodeField = ui_id_ranges::kMaterialEditor.control(50);
constexpr int kIdAddItem = ui_id_ranges::kMaterialEditor.control(60);
constexpr int kIdNodeNameField = ui_id_ranges::kMaterialEditor.control(100);
constexpr int kIdTextureField = ui_id_ranges::kMaterialEditor.control(101);
constexpr int kIdSrgb = ui_id_ranges::kMaterialEditor.control(102);
constexpr int kIdNormalMap = ui_id_ranges::kMaterialEditor.control(103);
constexpr int kIdDisconnect = ui_id_ranges::kMaterialEditor.control(104);
constexpr int kIdInlineField = ui_id_ranges::kMaterialEditor.control(120);
constexpr int kIdExposedParamField = ui_id_ranges::kMaterialExposedParam.control(0);
constexpr int kIdTextureSlotDropdown = ui_id_ranges::kMaterialEditor.control(160);
constexpr int kIdTextureSlotReset = ui_id_ranges::kMaterialEditor.control(180);
constexpr int kIdInlineColor = ui_id_ranges::kMaterialEditor.control(130);
constexpr int kIdNodePalette = ui_id_ranges::kMaterialEditor.control(131);
constexpr int kIdLinkMenuItem = ui_id_ranges::kMaterialEditor.control(200);
constexpr int kIdContextSearch = ui_id_ranges::kMaterialEditor.control(310);
constexpr int kIdContextAdd = ui_id_ranges::kMaterialEditor.control(300);
constexpr int kIdContextNodeItem = ui_id_ranges::kMaterialEditor.control(320);
constexpr int kIdContextDelete = ui_id_ranges::kMaterialEditor.control(400);
constexpr int kIdContextRemoveLinks = ui_id_ranges::kMaterialEditor.control(401);

const char* const kBuiltinAddableOrder[] = {"const_color",  "const_float",  "param_color",   "param_float",
                                            "texcoord",     "vertex_color", "actor_color",   "texture_sample",
                                            "world_position", "normal_ws",  "value_noise",   "fbm_noise",
                                            "worley_noise", "smoothstep",   "bump_normal",   "uv_transform",
                                            "wood_rings",   "add",          "subtract",
                                            "multiply",     "divide",       "lerp",          "clamp",
                                            "channel"};

inline std::vector<std::string> addableMaterialNodeTypes() {
    std::vector<std::string> result;
    std::set<std::string> seen;
    for (const char* key : kBuiltinAddableOrder) {
        if (core::findMaterialNodeClass(key) && seen.insert(key).second) result.push_back(key);
    }
    for (const core::MaterialNodeClassInfo& info : core::listMaterialNodeClasses()) {
        if (info.source == core::MaterialNodeClassSource::EngineCpp ||
            info.source == core::MaterialNodeClassSource::EditorCpp) {
            continue;
        }
        if (core::materialNodeIsOutput(info.type_key)) continue;
        if (seen.insert(info.type_key).second) result.push_back(info.type_key);
    }
    return result;
}

struct MaterialNodeCategory {
    std::string label;
    std::string label_zh;
    std::string label_en;
    std::vector<std::string> types;
};

inline std::vector<MaterialNodeCategory> materialNodeCategories() {
    const std::vector<std::string> addable = addableMaterialNodeTypes();
    std::set<std::string> used;
    std::vector<MaterialNodeCategory> categories;
    auto pushCategory = [&](const char* zh, const char* en, std::initializer_list<const char*> keys) {
        MaterialNodeCategory category;
        category.label = pick(zh, en);
        category.label_zh = zh;
        category.label_en = en;
        for (const char* key : keys) {
            if (std::find(addable.begin(), addable.end(), key) == addable.end()) continue;
            category.types.push_back(key);
            used.insert(key);
        }
        if (!category.types.empty()) categories.push_back(category);
    };
    pushCategory("常量", "Constants", {"const_color", "const_float"});
    pushCategory("参数", "Parameters", {"param_color", "param_float"});
    pushCategory("输入", "Inputs", {"texcoord", "vertex_color", "actor_color", "texture_sample", "world_position",
                                    "normal_ws", "uv_transform"});
    pushCategory("程序化", "Procedural", {"value_noise", "fbm_noise", "worley_noise", "smoothstep", "bump_normal",
                                         "wood_rings"});
    pushCategory("运算", "Math", {"add", "subtract", "multiply", "divide", "lerp", "clamp", "channel"});
    MaterialNodeCategory custom;
    custom.label = pick("自定义", "Custom");
    custom.label_zh = "自定义";
    custom.label_en = "Custom";
    for (const std::string& type : addable) {
        if (!used.count(type)) custom.types.push_back(type);
    }
    if (!custom.types.empty()) categories.push_back(custom);
    return categories;
}

inline core::Rgba mixColor(core::Rgba a, core::Rgba b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto mix = [t](unsigned char x, unsigned char y) {
        const float value = static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t;
        return static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(value)), 0, 255));
    };
    return core::rgba(mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.a, b.a));
}

inline core::Rgba shadeColor(core::Rgba color, int delta) {
    auto shift = [delta](unsigned char c) {
        return static_cast<unsigned char>(std::clamp(static_cast<int>(c) + delta, 0, 255));
    };
    return core::rgba(shift(color.r), shift(color.g), shift(color.b), color.a);
}

inline int roundedCornerInset(int row, int height, int radius) {
    if (radius <= 0 || height <= 0) return 0;
    int dy = 0;
    if (row < radius) {
        dy = radius - row;
    } else if (row >= height - radius) {
        dy = row - (height - radius) + 1;
    } else {
        return 0;
    }
    const float offset = static_cast<float>(dy) - 0.5f;
    const float squared = static_cast<float>(radius * radius) - offset * offset;
    const float inset = static_cast<float>(radius) - std::sqrt(std::max(0.0f, squared));
    return static_cast<int>(std::lround(inset));
}

inline void drawNodeSurface(core::Ui& ui, int x, int y, int w, int h, int radius, int header_h, core::Rgba header_top,
                     core::Rgba header_bottom, core::Rgba body_top, core::Rgba body_bottom, core::Rgba separator) {
    for (int row = 0; row < h; ++row) {
        const int inset = roundedCornerInset(row, h, radius);
        core::Rgba color = body_bottom;
        if (row < header_h) {
            const int span = std::max(1, header_h - 1);
            color = mixColor(header_top, header_bottom, static_cast<float>(row) / static_cast<float>(span));
        } else if (row == header_h) {
            color = separator;
        } else {
            const int body_span = std::max(1, h - header_h - 1);
            color = mixColor(body_top, body_bottom, static_cast<float>(row - header_h - 1) / static_cast<float>(body_span));
        }
        ui.fill(x + inset, y + row, w - inset * 2, 1, color);
    }
}

inline int nodeWidth() { return 168; }
inline int nodePinSpacing(const std::string& type) { return core::materialNodeIsOutput(type) ? 22 : 16; }
constexpr int kNodeTexturePreviewCanvas = 96;
inline int nodePreviewExtraHeight(const core::MaterialNode& node) {
    return core::materialNodeIsTextureSample(node.type) ? 100 : 0;
}
inline int nodeHeight(const core::MaterialNode& node) {
    const int pins = std::max(1, core::materialNodeInputCount(node.type));
    return 34 + pins * nodePinSpacing(node.type) + nodePreviewExtraHeight(node);
}

inline void buildNodePreviewBgra(const std::vector<unsigned char>& rgba, int width, int height, core::Rgba background,
                          std::vector<unsigned char>* out_bgra) {
    out_bgra->assign(static_cast<size_t>(kNodeTexturePreviewCanvas) * kNodeTexturePreviewCanvas * 4u, 255u);
    for (size_t i = 0; i < out_bgra->size(); i += 4u) {
        (*out_bgra)[i + 0] = background.b;
        (*out_bgra)[i + 1] = background.g;
        (*out_bgra)[i + 2] = background.r;
        (*out_bgra)[i + 3] = 255u;
    }
    if (rgba.empty() || width <= 0 || height <= 0) return;
    if (static_cast<size_t>(width) * static_cast<size_t>(height) * 4u > rgba.size()) return;
    const float scale = std::min(static_cast<float>(kNodeTexturePreviewCanvas) / static_cast<float>(width),
                                 static_cast<float>(kNodeTexturePreviewCanvas) / static_cast<float>(height));
    const int dst_w = std::clamp(static_cast<int>(static_cast<float>(width) * scale), 1, kNodeTexturePreviewCanvas);
    const int dst_h = std::clamp(static_cast<int>(static_cast<float>(height) * scale), 1, kNodeTexturePreviewCanvas);
    const int offset_x = (kNodeTexturePreviewCanvas - dst_w) / 2;
    const int offset_y = (kNodeTexturePreviewCanvas - dst_h) / 2;
    for (int y = 0; y < dst_h; ++y) {
        const int sy = std::min(height - 1, (y * height) / dst_h);
        for (int x = 0; x < dst_w; ++x) {
            const int sx = std::min(width - 1, (x * width) / dst_w);
            const unsigned char* src = rgba.data() +
                                       (static_cast<size_t>(sy) * static_cast<size_t>(width) + static_cast<size_t>(sx)) * 4u;
            unsigned char* dst = out_bgra->data() +
                                 (static_cast<size_t>(offset_y + y) * kNodeTexturePreviewCanvas + (offset_x + x)) * 4u;
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = src[3];
        }
    }
}

inline float bezierHandle(float ax, float ay, float bx, float by, float zoom) {
    const float scale = std::max(0.6f, zoom);
    return std::max(std::fabs(bx - ax) * 0.5f, 46.0f * scale) + std::min(std::fabs(by - ay) * 0.12f, 32.0f * scale);
}

inline core::Vec2 bezierPoint(float ax, float ay, float bx, float by, float handle, float t) {
    const float c1x = ax + handle;
    const float c2x = bx - handle;
    const float u = 1.0f - t;
    const float u2 = u * u;
    const float t2 = t * t;
    core::Vec2 point;
    point.x = u2 * u * ax + 3.0f * u2 * t * c1x + 3.0f * u * t2 * c2x + t2 * t * bx;
    point.y = u2 * u * ay + 3.0f * u2 * t * ay + 3.0f * u * t2 * by + t2 * t * by;
    return point;
}

inline void drawBezierWire(core::Ui& ui, float ax, float ay, float bx, float by, core::Rgba color, float zoom,
                    int thickness = 2) {
    const float handle = bezierHandle(ax, ay, bx, by, zoom);
    const int steps = 24;
    // 深色描边 + 彩色线芯，增强曲线层次与对比度。
    core::Vec2 prev{ax, ay};
    for (int i = 1; i <= steps; ++i) {
        const core::Vec2 point = bezierPoint(ax, ay, bx, by, handle, static_cast<float>(i) / static_cast<float>(steps));
        ui.lineThick(prev.x, prev.y, point.x, point.y, core::rgba(8, 10, 14, 120), thickness + 3);
        prev = point;
    }
    prev = core::Vec2{ax, ay};
    for (int i = 1; i <= steps; ++i) {
        const core::Vec2 point = bezierPoint(ax, ay, bx, by, handle, static_cast<float>(i) / static_cast<float>(steps));
        ui.lineThick(prev.x, prev.y, point.x, point.y, color, thickness);
        prev = point;
    }
}

inline std::vector<std::string> compatibleNodeTypesForPin(bool from_output) {
    std::vector<std::string> result;
    for (const std::string& type : addableMaterialNodeTypes()) {
        if (from_output) {
            if (core::materialNodeInputCount(type) > 0) result.push_back(type);
        } else if (core::materialNodeOutputCount(type) > 0) {
            result.push_back(type);
        }
    }
    return result;
}

inline core::MaterialNode makeMaterialNode(const char* type, int id, float x, float y) {
    core::MaterialNode node;
    node.id = id;
    node.type = type ? type : "const_float";
    node.x = x;
    node.y = y;
    if (const core::MaterialNodeClass* node_class = core::findMaterialNodeClass(node.type)) {
        node_class->applyDefaults(node);
    }
    node.id = id;
    node.type = type ? type : "const_float";
    node.x = x;
    node.y = y;
    return node;
}

inline const core::Mesh& sharedPreviewMesh(int shape) {
    static const core::Mesh meshes[3] = {
        core::MeshBuilder::sphere(28, 18),
        core::MeshBuilder::cube(),
        core::MeshBuilder::cylinder(64),
    };
    return meshes[std::clamp(shape, 0, 2)];
}

}  // namespace detail_material_editor

}  // namespace editor
}  // namespace cec
