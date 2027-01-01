#include "render/Material.h"
#include "render/MaterialNodeClass.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>

#include "diagnostics/Log.h"
#include "render/MaterialLibrary.h"
#include "render/TextureAsset.h"
#include "scene/MaterialSlot.h"

namespace cec {
namespace core {

namespace detail_material {

MaterialNode makeNode(int id, const char* type, float x, float y) {
    MaterialNode node;
    node.id = id;
    node.type = type ? type : "";
    node.x = x;
    node.y = y;
    return node;
}

MaterialNode makeColorNode(int id, const char* type, float x, float y, const Vec4& value,
                           const std::string& name = std::string()) {
    MaterialNode node = makeNode(id, type, x, y);
    node.value = value;
    node.name = name;
    return node;
}

MaterialNode makeFloatNode(int id, const char* type, float x, float y, float value,
                           const std::string& name = std::string()) {
    MaterialNode node = makeNode(id, type, x, y);
    node.value = Vec4(value, value, value, 1.0f);
    node.name = name;
    return node;
}

MaterialNode makeTextureNode(int id, const char* name, const std::string& path, bool srgb, bool normal_map,
                             float x, float y) {
    MaterialNode node = makeNode(id, "texture_sample", x, y);
    node.name = name ? name : "";
    node.texture = path;
    node.srgb = srgb;
    node.normal_map = normal_map;
    return node;
}

void bind(MaterialGraph& graph, int from_node, int from_pin, int to_node, int to_pin) {
    MaterialLink link;
    link.from_node = from_node;
    link.from_pin = from_pin;
    link.to_node = to_node;
    link.to_pin = to_pin;
    graph.links.push_back(link);
}

MaterialNode& add(MaterialGraph& graph, const MaterialNode& node) {
    graph.nodes.push_back(node);
    return graph.nodes.back();
}

void addSimplePbr(MaterialGraph& graph, const Vec4& base, float metallic, float roughness, float emission) {
    const int out = 100;
    add(graph, makeNode(out, "output", 460.0f, 100.0f));
    add(graph, makeColorNode(1, "const_color", 60.0f, 40.0f, base));
    bind(graph, 1, 0, out, 0);
    add(graph, makeFloatNode(2, "const_float", 60.0f, 110.0f, metallic));
    bind(graph, 2, 0, out, 1);
    add(graph, makeFloatNode(3, "const_float", 60.0f, 170.0f, roughness));
    bind(graph, 3, 0, out, 2);
    add(graph, makeFloatNode(4, "const_float", 60.0f, 230.0f, 1.0f));
    bind(graph, 4, 0, out, 3);
    if (emission > 0.0f) {
        add(graph, makeFloatNode(5, "const_float", 60.0f, 290.0f, emission));
        add(graph, makeNode(6, "multiply", 280.0f, 60.0f));
        bind(graph, 1, 0, 6, 0);
        bind(graph, 5, 0, 6, 1);
        bind(graph, 6, 0, out, 4);
    }
}

unsigned long long hashText(const std::string& text) {
    unsigned long long hash = 1469598103934665603ull;
    for (unsigned char c : text) {
        hash ^= c;
        hash *= 1099511628211ull;
    }
    return hash;
}

}  // namespace detail_material
using namespace detail_material;

int materialOutputInputCount() { return 7; }

const char* materialOutputInputKey(int index) {
    static const char* keys[] = {"base_color", "metallic", "roughness", "occlusion",
                                 "emission",   "normal",   "opacity_mask"};
    if (index < 0 || index >= materialOutputInputCount()) return "";
    return keys[index];
}

int materialNodeInputCount(const std::string& type) {
    const MaterialNodeClass* node_class = findMaterialNodeClass(type);
    return node_class ? node_class->inputCount() : 0;
}

int materialNodeOutputCount(const std::string& type) {
    const MaterialNodeClass* node_class = findMaterialNodeClass(type);
    return node_class ? node_class->outputCount() : 0;
}

bool materialNodeTypeValid(const std::string& type) {
    return findMaterialNodeClass(type) != nullptr;
}

const MaterialNode* findMaterialNode(const MaterialAsset& material, int id) {
    for (const MaterialNode& node : material.graph.nodes) {
        if (node.id == id) return &node;
    }
    return nullptr;
}

MaterialNode* findMaterialNode(MaterialAsset& material, int id) {
    for (MaterialNode& node : material.graph.nodes) {
        if (node.id == id) return &node;
    }
    return nullptr;
}

const MaterialNode* findMaterialOutput(const MaterialAsset& material) {
    for (const MaterialNode& node : material.graph.nodes) {
        if (materialNodeIsOutput(node.type)) return &node;
    }
    return nullptr;
}

MaterialNode* findMaterialOutput(MaterialAsset& material) {
    for (MaterialNode& node : material.graph.nodes) {
        if (materialNodeIsOutput(node.type)) return &node;
    }
    return nullptr;
}

const MaterialLink* findMaterialLink(const MaterialAsset& material, int to_node, int to_pin) {
    for (const MaterialLink& link : material.graph.links) {
        if (link.to_node == to_node && link.to_pin == to_pin) return &link;
    }
    return nullptr;
}

std::vector<MaterialParamInfo> enumerateMaterialParams(const MaterialAsset& material) {
    std::vector<MaterialParamInfo> result;
    std::vector<const MaterialNode*> nodes;
    for (const MaterialNode& node : material.graph.nodes) nodes.push_back(&node);
    std::sort(nodes.begin(), nodes.end(), [](const MaterialNode* a, const MaterialNode* b) { return a->id < b->id; });
    for (const MaterialNode* node : nodes) {
        if (!materialNodeIsParameter(node->type)) continue;
        MaterialParamInfo info;
        info.name = node->name.empty() ? ("param" + std::to_string(node->id)) : node->name;
        info.node_id = node->id;
        info.is_color = materialNodePropertyKind(node->type) == MaterialNodePropertyKind::Color;
        info.default_value = info.is_color ? node->value : Vec4(node->value.x, node->value.x, node->value.x, 1.0f);
        result.push_back(info);
        if (static_cast<int>(result.size()) >= kMaxMaterialParams) break;
    }
    return result;
}

std::vector<MaterialTextureInfo> enumerateMaterialTextures(const MaterialAsset& material) {
    std::vector<MaterialTextureInfo> result;
    std::vector<const MaterialNode*> nodes;
    for (const MaterialNode& node : material.graph.nodes) nodes.push_back(&node);
    std::sort(nodes.begin(), nodes.end(), [](const MaterialNode* a, const MaterialNode* b) { return a->id < b->id; });
    for (const MaterialNode* node : nodes) {
        if (!materialNodeIsTextureSample(node->type)) continue;
        MaterialTextureInfo info;
        info.name = node->name.empty() ? ("tex" + std::to_string(node->id)) : node->name;
        info.node_id = node->id;
        info.path = node->texture;
        info.srgb = node->srgb;
        info.normal_map = node->normal_map;
        result.push_back(info);
        if (static_cast<int>(result.size()) >= kMaxMaterialTextures) break;
    }
    return result;
}

void applyMaterialInstanceOverrides(MaterialAsset* material) {
    if (!material || !material->is_instance) return;
    const std::vector<MaterialParamInfo> params = enumerateMaterialParams(*material);
    for (const MaterialParamInfo& info : params) {
        const MaterialParamOverride* override_value = nullptr;
        for (const MaterialParamOverride& item : material->instance_overrides) {
            if (item.name == info.name) {
                override_value = &item;
                break;
            }
        }
        if (!override_value) continue;
        MaterialNode* node = findMaterialNode(*material, info.node_id);
        if (!node) continue;
        if (info.is_color) {
            node->value = override_value->value;
        } else {
            const float scalar = override_value->value.x;
            node->value = Vec4(scalar, scalar, scalar, 1.0f);
        }
    }
    const std::vector<MaterialTextureInfo> textures = enumerateMaterialTextures(*material);
    for (const MaterialTextureInfo& info : textures) {
        const MaterialTextureOverride* override_value = nullptr;
        for (const MaterialTextureOverride& item : material->instance_texture_overrides) {
            if (item.name == info.name) {
                override_value = &item;
                break;
            }
        }
        if (!override_value) continue;
        MaterialNode* node = findMaterialNode(*material, info.node_id);
        if (node) node->texture = override_value->path;
    }
}

std::string serializeMaterial(const MaterialAsset& material) {
    std::ostringstream out;
    if (material.is_instance) {
        out << "cec_material_instance 1\n";
        out << "name " << std::quoted(material.name) << "\n";
        out << "base " << std::quoted(material.base_material_id) << "\n";
        for (const MaterialParamOverride& item : material.instance_overrides) {
            out << "param " << std::quoted(item.name) << ' ' << item.value.x << ' ' << item.value.y << ' '
                << item.value.z << ' ' << item.value.w << "\n";
        }
        for (const MaterialTextureOverride& item : material.instance_texture_overrides) {
            out << "texture " << std::quoted(item.name) << ' ' << std::quoted(item.path) << "\n";
        }
        return out.str();
    }
    out << "cec_material 1\n";
    out << "name " << std::quoted(material.name) << "\n";
    out << "blend " << static_cast<int>(material.blend) << "\n";
    out << "shading " << static_cast<int>(material.shading) << "\n";
    out << "two_sided " << (material.two_sided ? 1 : 0) << "\n";
    out << "classic " << (material.classic ? 1 : 0) << "\n";
    out << "class " << std::quoted(material.material_class.empty() ? std::string(kMaterialClassKey) : material.material_class)
        << "\n";
    for (const MaterialNode& node : material.graph.nodes) {
        out << "node " << node.id << ' ' << node.type << ' ' << node.x << ' ' << node.y << ' ' << std::quoted(node.name)
            << ' ' << node.value.x << ' ' << node.value.y << ' ' << node.value.z << ' ' << node.value.w << ' '
            << std::quoted(node.texture) << ' ' << (node.srgb ? 1 : 0) << ' ' << (node.normal_map ? 1 : 0) << ' '
            << node.channel << "\n";
    }
    for (const MaterialLink& link : material.graph.links) {
        out << "link " << link.from_node << ' ' << link.from_pin << ' ' << link.to_node << ' ' << link.to_pin;
        if (!link.points.empty()) {
            out << ' ' << link.points.size();
            for (const Vec2& point : link.points) out << ' ' << point.x << ' ' << point.y;
        }
        out << "\n";
    }
    return out.str();
}

bool parseMaterial(const std::string& text, MaterialAsset* out, std::string* error) {
    if (!out) return false;
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line)) {
        if (error) *error = "empty material file";
        return false;
    }
    if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
        static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
        line.erase(0, 3);
    }
    std::istringstream header(line);
    std::string magic;
    int version = 0;
    if (!(header >> magic >> version)) {
        if (error) *error = "unsupported material format";
        return false;
    }
    if (magic == "cec_material_instance" && version == 1) {
        MaterialAsset instance;
        instance.is_instance = true;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            std::string key;
            row >> key;
            if (!row) continue;
            if (key == "name") {
                row >> std::quoted(instance.name);
            } else if (key == "base") {
                row >> std::quoted(instance.base_material_id);
            } else if (key == "param") {
                MaterialParamOverride item;
                if (!(row >> std::quoted(item.name) >> item.value.x >> item.value.y >> item.value.z >> item.value.w)) {
                    if (error) *error = "malformed instance param line";
                    return false;
                }
                instance.instance_overrides.push_back(item);
            } else if (key == "texture" || key == "tex") {
                MaterialTextureOverride item;
                if (!(row >> std::quoted(item.name) >> std::quoted(item.path))) {
                    if (error) *error = "malformed instance texture line";
                    return false;
                }
                instance.instance_texture_overrides.push_back(item);
            }
        }
        instance.id = "instance:" + instance.name;
        *out = std::move(instance);
        return true;
    }
    if (magic != "cec_material" || version != 1) {
        if (error) *error = "unsupported material format";
        return false;
    }
    MaterialAsset material;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream row(line);
        std::string key;
        row >> key;
        if (!row) continue;
        if (key == "name") {
            row >> std::quoted(material.name);
        } else if (key == "blend") {
            int value = 0;
            row >> value;
            material.blend = value != 0 ? MaterialBlend::Cutout : MaterialBlend::Opaque;
        } else if (key == "shading") {
            int value = 0;
            row >> value;
            material.shading = value != 0 ? MaterialShading::Unlit : MaterialShading::Lit;
        } else if (key == "two_sided") {
            int value = 0;
            row >> value;
            material.two_sided = value != 0;
        } else if (key == "classic") {
            int value = 0;
            row >> value;
            material.classic = value != 0;
        } else if (key == "class") {
            row >> std::quoted(material.material_class);
            if (!findMaterialClass(material.material_class)) material.material_class = kMaterialClassKey;
        } else if (key == "node") {
            MaterialNode node;
            int srgb = 1, normal_map = 0;
            if (!(row >> node.id >> node.type >> node.x >> node.y >> std::quoted(node.name) >> node.value.x >>
                  node.value.y >> node.value.z >> node.value.w >> std::quoted(node.texture) >> srgb >> normal_map >>
                  node.channel)) {
                if (error) *error = "malformed node line";
                return false;
            }
            node.srgb = srgb != 0;
            node.normal_map = normal_map != 0;
            material.graph.nodes.push_back(node);
        } else if (key == "link") {
            MaterialLink link;
            if (!(row >> link.from_node >> link.from_pin >> link.to_node >> link.to_pin)) {
                if (error) *error = "malformed link line";
                return false;
            }
            size_t point_count = 0;
            if (row >> point_count) {
                if (point_count > 64) {
                    if (error) *error = "too many link reroute points";
                    return false;
                }
                link.points.reserve(point_count);
                for (size_t i = 0; i < point_count; ++i) {
                    Vec2 point;
                    if (!(row >> point.x >> point.y)) {
                        if (error) *error = "malformed link reroute point";
                        return false;
                    }
                    link.points.push_back(point);
                }
            }
            material.graph.links.push_back(std::move(link));
        }
    }
    material.id = "project:" + material.name;
    *out = std::move(material);
    return true;
}

MaterialAsset createDefaultMaterial(const std::string& id, const std::string& name) {
    MaterialAsset material;
    material.id = id;
    material.name = name.empty() ? "Material" : name;
    addSimplePbr(material.graph, Vec4(0.8f, 0.8f, 0.8f, 1.0f), 0.0f, 0.5f, 0.0f);
    return material;
}

MaterialAsset createBuiltinMaterial(const std::string& key) {
    // 旧版顶点色地形材质已并入 Default Terrain；旧 ID 统一解析为同一个内置材质。
    if (key == "terrain") return createBuiltinMaterial("terrain_default");
    MaterialAsset material;
    material.id = "builtin:" + key;
    material.name = key;
    if (key == "pbr" || key == "mesh_pbr") {
        const bool mesh = key == "mesh_pbr";
        material.blend = MaterialBlend::Cutout;
        material.name = mesh ? "Mesh PBR" : "PBR";
        MaterialGraph& g = material.graph;
        const int out = 100;
        add(g, makeNode(out, "output", 620.0f, 120.0f));
        add(g, makeFloatNode(1, "param_float", 40.0f, 20.0f, 0.0f, "metallic"));
        add(g, makeFloatNode(2, "param_float", 40.0f, 80.0f, 0.55f, "roughness"));
        add(g, makeFloatNode(3, "param_float", 40.0f, 140.0f, 1.0f, "occlusion"));
        if (!mesh) add(g, makeFloatNode(4, "param_float", 40.0f, 200.0f, 0.0f, "emission"));
        add(g, makeFloatNode(5, "param_float", 40.0f, 260.0f, 0.0f, "cutoff"));
        add(g, makeTextureNode(6, "color_map", "", true, false, 40.0f, 320.0f));
        add(g, makeTextureNode(7, "normal_map", "", false, true, 40.0f, 400.0f));
        add(g, makeTextureNode(8, "orm_map", "", false, false, 40.0f, 480.0f));
        if (mesh) add(g, makeColorNode(9, "param_color", 40, 560, Vec4(1, 1, 1, 1), "base_color"));
        else add(g, makeNode(9, "actor_color", 40.0f, 560.0f));
        add(g, makeNode(10, "multiply", 260.0f, 340.0f));
        bind(g, 9, 0, 10, 0);
        bind(g, 6, 0, 10, 1);
        add(g, makeNode(11, "channel", 240.0f, 20.0f));
        findMaterialNode(material, 11)->channel = 2.0f;
        bind(g, 8, 0, 11, 0);
        add(g, makeNode(12, "multiply", 420.0f, 20.0f));
        bind(g, 1, 0, 12, 0);
        bind(g, 11, 0, 12, 1);
        add(g, makeNode(13, "channel", 240.0f, 90.0f));
        findMaterialNode(material, 13)->channel = 1.0f;
        bind(g, 8, 0, 13, 0);
        add(g, makeNode(14, "multiply", 420.0f, 90.0f));
        bind(g, 2, 0, 14, 0);
        bind(g, 13, 0, 14, 1);
        add(g, makeNode(15, "channel", 240.0f, 160.0f));
        findMaterialNode(material, 15)->channel = 0.0f;
        bind(g, 10, 0, out, 0);
        bind(g, 12, 0, out, 1);
        bind(g, 14, 0, out, 2);
        add(g, makeNode(17, "multiply", 460.0f, 250.0f));
        if (mesh) {
            add(g, makeTextureNode(18, "occlusion_map", "", false, false, 40, 640));
            add(g, makeTextureNode(19, "emission_map", "", true, false, 40, 720));
            add(g, makeColorNode(20, "param_color", 240, 720, Vec4(), "emission_color"));
            add(g, makeColorNode(21, "param_color", 240, 400, Vec4(1, 1, 1, 1), "normal_scale"));
            add(g, makeNode(22, "multiply", 440, 400));
            add(g, makeNode(23, "channel", 440, 500));
            findMaterialNode(material, 23)->channel = 3.0f;
            add(g, makeFloatNode(24, "const_float", 240, 640, 1.0f));
            add(g, makeNode(16, "lerp", 420, 160));
            bind(g, 18, 0, 15, 0);
            bind(g, 24, 0, 16, 0);
            bind(g, 15, 0, 16, 1);
            bind(g, 3, 0, 16, 2);
            bind(g, 19, 0, 17, 0);
            bind(g, 20, 0, 17, 1);
            bind(g, 7, 0, 22, 0);
            bind(g, 21, 0, 22, 1);
            bind(g, 22, 0, out, 5);
            bind(g, 10, 0, 23, 0);
            bind(g, 23, 0, out, 6);
        } else {
            bind(g, 8, 0, 15, 0);
            add(g, makeNode(16, "multiply", 420.0f, 160.0f));
            bind(g, 3, 0, 16, 0);
            bind(g, 15, 0, 16, 1);
            bind(g, 10, 0, 17, 0);
            bind(g, 4, 0, 17, 1);
            bind(g, 7, 0, out, 5);
            bind(g, 6, 1, out, 6);
        }
        bind(g, 16, 0, out, 3);
        bind(g, 17, 0, out, 4);
        return material;
    }
    if (key == "classic") {
        material.blend = MaterialBlend::Cutout;
        material.classic = true;
        material.name = "Classic";
        MaterialGraph& g = material.graph;
        const int out = 100;
        add(g, makeNode(out, "output", 520.0f, 100.0f));
        add(g, makeNode(1, "actor_color", 40.0f, 40.0f));
        add(g, makeTextureNode(2, "color_map", "", true, false, 40.0f, 120.0f));
        add(g, makeTextureNode(3, "normal_map", "", false, true, 40.0f, 200.0f));
        add(g, makeFloatNode(4, "param_float", 40.0f, 280.0f, 0.0f, "cutoff"));
        add(g, makeNode(5, "multiply", 280.0f, 60.0f));
        bind(g, 1, 0, 5, 0);
        bind(g, 2, 0, 5, 1);
        bind(g, 5, 0, out, 0);
        bind(g, 3, 0, out, 5);
        bind(g, 2, 1, out, 6);
        return material;
    }
    if (key == "unlit") {
        material.shading = MaterialShading::Unlit;
        material.name = "Unlit";
        MaterialGraph& g = material.graph;
        const int out = 100;
        add(g, makeNode(out, "output", 420.0f, 80.0f));
        add(g, makeColorNode(1, "const_color", 60.0f, 40.0f, Vec4(0.8f, 0.8f, 0.8f, 1.0f)));
        bind(g, 1, 0, out, 0);
        return material;
    }
    if (key == "terrain_default") {
        // 唯一内置地形材质：合并旧顶点色 Terrain 与 Default Terrain，并在高度/坡度分层之外增加
        // 可配置雪线、陡峭阈值、岩壁层理与细节噪声。参数可按材质槽覆盖并随地图保存。
        material.classic = true;
        material.material_class = kTerrainMaterialClassKey;
        material.name = "Default Terrain";
        MaterialGraph& g = material.graph;
        const int out = 100;
        add(g, makeNode(out, "output", 1720.0f, 80.0f));
        int next_id = 1;
        auto add_value = [&](const char* type, float x, float y, const Vec4& v) {
            const int id = next_id++;
            MaterialNode node = makeNode(id, type, x, y);
            node.value = v;
            add(g, node);
            return id;
        };
        auto add_node = [&](const char* type, float x, float y) {
            const int id = next_id++;
            add(g, makeNode(id, type, x, y));
            return id;
        };
        auto add_param = [&](const char* name, float value, float x, float y) {
            const int id = next_id++;
            add(g, makeFloatNode(id, "param_float", x, y, value, name));
            return id;
        };
        auto add_color = [&](float x, float y, const Vec4& value) {
            return add_value("const_color", x, y, value);
        };
        // 地形材质可配置参数（顺序与参数槽一致，最多 16 个）。
        const int snow_line = add_param("snow_line", 52.0f, 40.0f, 20.0f);
        const int snow_blend = add_param("snow_blend", 12.0f, 40.0f, 80.0f);
        const int cliff_threshold = add_param("cliff_threshold", 0.35f, 40.0f, 140.0f);
        const int cliff_blend = add_param("cliff_blend", 0.45f, 40.0f, 200.0f);
        const int detail_strength = add_param("detail_strength", 0.35f, 40.0f, 260.0f);

        // 与 Terrain.cpp 的 terrainColor 使用同一套 sRGB 调色板与高度阈值。
        const Vec4 sand(0.72f, 0.64f, 0.45f, 1.0f);
        const Vec4 grass(0.30f, 0.44f, 0.21f, 1.0f);
        const Vec4 dry_grass(0.46f, 0.46f, 0.26f, 1.0f);
        const Vec4 rock(0.42f, 0.40f, 0.38f, 1.0f);
        const Vec4 snow(0.90f, 0.92f, 0.95f, 1.0f);
        const Vec4 rock_dark(0.22f, 0.20f, 0.19f, 1.0f);
        const Vec4 rock_light(0.50f, 0.47f, 0.43f, 1.0f);
        const Vec4 strata_scale(0.12f, 0.55f, 0.12f, 1.0f);
        const int wpos = add_node("world_position", 20.0f, 20.0f);
        const int height = add_node("channel", 200.0f, 20.0f);
        findMaterialNode(material, height)->channel = 1.0f;  // 世界坐标 y 即高度
        bind(g, wpos, 0, height, 0);
        const int nrm = add_node("normal_ws", 20.0f, 320.0f);
        const int normal_y = add_node("channel", 200.0f, 320.0f);
        findMaterialNode(material, normal_y)->channel = 1.0f;
        bind(g, nrm, 0, normal_y, 0);
        const int one = add_value("const_float", 200.0f, 400.0f, Vec4(1.0f, 1.0f, 1.0f, 1.0f));
        const int two = add_value("const_float", 820.0f, 500.0f, Vec4(2.0f, 2.0f, 2.0f, 1.0f));
        const int slope = add_node("subtract", 360.0f, 340.0f);
        bind(g, one, 0, slope, 0);
        bind(g, normal_y, 0, slope, 1);  // slope = 1 - n.y
        // 高度分层：smoothstep 区间与 terrainColor 的 beach/meadow/rocky/snowy 一致。
        const int s1 = add_value("smoothstep", 380.0f, 20.0f, Vec4(-18.0f, 10.0f, 0.0f, 1.0f));
        const int s2 = add_value("smoothstep", 380.0f, 80.0f, Vec4(10.0f, 32.0f, 0.0f, 1.0f));
        const int s3 = add_value("smoothstep", 380.0f, 140.0f, Vec4(32.0f, 52.0f, 0.0f, 1.0f));
        const int snow_end = add_node("add", 260.0f, 260.0f);
        bind(g, snow_line, 0, snow_end, 0);
        bind(g, snow_blend, 0, snow_end, 1);
        const int s4 = add_node("smoothstep_range", 460.0f, 40.0f);
        bind(g, height, 0, s1, 0);
        bind(g, height, 0, s2, 0);
        bind(g, height, 0, s3, 0);
        bind(g, height, 0, s4, 0);
        bind(g, snow_line, 0, s4, 1);
        bind(g, snow_end, 0, s4, 2);
        const int c_sand = add_color(380.0f, 300.0f, sand);
        const int c_grass = add_color(380.0f, 370.0f, grass);
        const int c_dry = add_color(380.0f, 440.0f, dry_grass);
        const int c_rock = add_color(380.0f, 510.0f, rock);
        const int c_snow = add_color(380.0f, 580.0f, snow);
        const int l1 = add_node("lerp", 640.0f, 30.0f);
        const int l2 = add_node("lerp", 760.0f, 60.0f);
        const int l3 = add_node("lerp", 880.0f, 90.0f);
        const int l4 = add_node("lerp", 1000.0f, 120.0f);
        bind(g, c_sand, 0, l1, 0);
        bind(g, c_grass, 0, l1, 1);
        bind(g, s1, 0, l1, 2);
        bind(g, l1, 0, l2, 0);
        bind(g, c_dry, 0, l2, 1);
        bind(g, s2, 0, l2, 2);
        bind(g, l2, 0, l3, 0);
        bind(g, c_rock, 0, l3, 1);
        bind(g, s3, 0, l3, 2);
        bind(g, l3, 0, l4, 0);
        bind(g, c_snow, 0, l4, 1);
        bind(g, s4, 0, l4, 2);
        // 陡坡露岩：slope = 1 - n.y，按 cliff_threshold 开始、cliff_threshold + cliff_blend 达到全岩壁。
        const int cliff_end = add_node("add", 440.0f, 400.0f);
        bind(g, cliff_threshold, 0, cliff_end, 0);
        bind(g, cliff_blend, 0, cliff_end, 1);
        const int rockiness = add_node("smoothstep_range", 600.0f, 320.0f);
        bind(g, slope, 0, rockiness, 0);
        bind(g, cliff_threshold, 0, rockiness, 1);
        bind(g, cliff_end, 0, rockiness, 2);

        // 悬崖层理：把世界坐标拉伸成竖向噪声，再在亮/暗岩色之间插值，陡坡处替换普通岩色。
        const int strata_coord = add_node("multiply", 180.0f, 520.0f);
        const int strata_scale_node = add_color(40.0f, 520.0f, strata_scale);
        bind(g, wpos, 0, strata_coord, 0);
        bind(g, strata_scale_node, 0, strata_coord, 1);
        const int strata = add_node("fbm_noise", 360.0f, 520.0f);
        findMaterialNode(material, strata)->value = Vec4(1.0f, 4.0f, 0.55f, 17.0f);
        bind(g, strata_coord, 0, strata, 0);
        const int c_rock_dark = add_color(560.0f, 540.0f, rock_dark);
        const int c_rock_light = add_color(560.0f, 600.0f, rock_light);
        const int cliff_color = add_node("lerp", 760.0f, 540.0f);
        bind(g, c_rock_light, 0, cliff_color, 0);
        bind(g, c_rock_dark, 0, cliff_color, 1);
        bind(g, strata, 0, cliff_color, 2);
        const int l5 = add_node("lerp", 1040.0f, 220.0f);
        bind(g, l4, 0, l5, 0);
        bind(g, cliff_color, 0, l5, 1);
        bind(g, rockiness, 0, l5, 2);

        // 细节亮度变化：factor = 1 + (fbm * 2 - 1) * detail_strength，保留基础配色同时打散大面积平色。
        const int detail = add_node("fbm_noise", 620.0f, 700.0f);
        findMaterialNode(material, detail)->value = Vec4(0.16f, 4.0f, 0.55f, 3.0f);
        bind(g, wpos, 0, detail, 0);
        const int detail2 = add_node("multiply", 820.0f, 680.0f);
        bind(g, detail, 0, detail2, 0);
        bind(g, two, 0, detail2, 1);
        const int detail_centered = add_node("subtract", 980.0f, 680.0f);
        bind(g, detail2, 0, detail_centered, 0);
        bind(g, one, 0, detail_centered, 1);
        const int detail_scaled = add_node("multiply", 1120.0f, 680.0f);
        bind(g, detail_centered, 0, detail_scaled, 0);
        bind(g, detail_strength, 0, detail_scaled, 1);
        const int detail_factor = add_node("add", 1260.0f, 680.0f);
        bind(g, one, 0, detail_factor, 0);
        bind(g, detail_scaled, 0, detail_factor, 1);
        const int tinted = add_node("multiply", 1320.0f, 300.0f);
        bind(g, l5, 0, tinted, 0);
        bind(g, detail_factor, 0, tinted, 1);
        // 顶点色路径在着色前把 sRGB 调色板平方解码为线性值，这里对图里按 sRGB 插值的结果平方，保持观感一致。
        const int linear = add_node("multiply", 1480.0f, 300.0f);
        bind(g, tinted, 0, linear, 0);
        bind(g, tinted, 0, linear, 1);
        bind(g, linear, 0, out, 0);
        return material;
    }
    if (key == "metal") {
        material.name = "Metal";
        addSimplePbr(material.graph, Vec4(0.72f, 0.75f, 0.80f, 1.0f), 0.9f, 0.25f, 0.0f);
        return material;
    }
    if (key == "stone") {
        material.name = "Stone";
        addSimplePbr(material.graph, Vec4(0.55f, 0.53f, 0.50f, 1.0f), 0.0f, 0.85f, 0.0f);
        return material;
    }
    if (key == "wood") {
        material.name = "Wood";
        addSimplePbr(material.graph, Vec4(0.55f, 0.36f, 0.20f, 1.0f), 0.0f, 0.70f, 0.0f);
        return material;
    }
    if (key == "natural_rock") {
        material.name = "Natural Rock";
        addSimplePbr(material.graph, Vec4(0.40f, 0.38f, 0.34f, 1.0f), 0.0f, 0.92f, 0.0f);
        return material;
    }
    if (key == "natural_grass") {
        material.name = "Natural Grass";
        material.two_sided = true;
        addSimplePbr(material.graph, Vec4(0.28f, 0.48f, 0.18f, 1.0f), 0.0f, 0.84f, 0.0f);
        return material;
    }
    if (key == "natural_leaves") {
        material.name = "Natural Leaves";
        material.two_sided = true;
        addSimplePbr(material.graph, Vec4(0.20f, 0.42f, 0.15f, 1.0f), 0.0f, 0.78f, 0.0f);
        return material;
    }
    if (key == "natural_bark") {
        material.name = "Natural Bark";
        addSimplePbr(material.graph, Vec4(0.33f, 0.23f, 0.14f, 1.0f), 0.0f, 0.95f, 0.0f);
        return material;
    }
    if (key == "vertex_color") {
        material.name = "Vertex Color";
        material.classic = true;
        material.two_sided = true;
        MaterialGraph& g = material.graph;
        const int out = 100;
        add(g, makeNode(out, "output", 420.0f, 80.0f));
        add(g, makeNode(1, "vertex_color", 60.0f, 40.0f));
        bind(g, 1, 0, out, 0);
        return material;
    }
    if (key == "emissive") {
        material.name = "Emissive";
        addSimplePbr(material.graph, Vec4(1.0f, 0.55f, 0.20f, 1.0f), 0.0f, 0.5f, 2.0f);
        return material;
    }
    material = createDefaultMaterial("builtin:default", "Default");
    return material;
}

bool materialInheritsClass(const MaterialAsset& material, const std::string& base_type_key) {
    const std::string type_key =
        material.material_class.empty() ? std::string(kMaterialClassKey) : material.material_class;
    return materialClassInheritsFrom(type_key, base_type_key);
}

bool materialSupportsTerrainParameters(const MaterialAsset& material) {
    const std::string type_key =
        material.material_class.empty() ? std::string(kMaterialClassKey) : material.material_class;
    const MaterialClass* material_class = findMaterialClass(type_key);
    return material_class && material_class->supportsTerrainParameters();
}

std::string materialGraphKey(const MaterialAsset& material) {
    std::string key_text = material.id + "\n" + serializeMaterial(material);
    if (material.is_instance) {
        // 实例文件只存覆盖值，着色器缓存键还需包含解析后的基础图，避免基础材质变化后命中旧缓存。
        MaterialAsset resolved = material;
        resolved.is_instance = false;
        key_text += "\n--resolved--\n" + serializeMaterial(resolved);
    }
    const unsigned long long hash = hashText(key_text);
    std::ostringstream out;
    out << std::hex << hash;
    return out.str();
}

// ---- MaterialLibrary ----
MaterialLibrary::MaterialLibrary() { ensureBuiltins(); }

void MaterialLibrary::ensureBuiltins() {
    if (!builtins_.empty()) return;
    static const char* keys[] = {"default", "pbr", "classic", "unlit", "terrain_default",
                                 "metal", "stone", "wood", "natural_rock", "natural_grass", "natural_leaves",
                                 "natural_bark", "vertex_color", "emissive", "mesh_pbr"};
    for (const char* key : keys) builtins_.push_back(createBuiltinMaterial(key));
}

void MaterialLibrary::clearProject() {
    project_.clear();
    instances_.clear();
    ++revision_;
}

std::string MaterialLibrary::materialsDir(const std::string& resource_dir) {
    if (resource_dir.empty()) return "materials";
    return (std::filesystem::u8path(resource_dir) / "materials").u8string();
}

int MaterialLibrary::loadProject(const std::string& resource_dir) {
    ensureBuiltins();
    project_.clear();
    instances_.clear();
    resource_dir_ = resource_dir;
    ++revision_;
    namespace fs = std::filesystem;
    const fs::path dir = fs::u8path(materialsDir(resource_dir));
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) return 0;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        if (entry.path().extension() == ".mat") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    std::vector<MaterialAsset> deferred_instances;
    for (const fs::path& file : files) {
        std::ifstream in(file, std::ios::binary);
        if (!in.is_open()) continue;
        std::ostringstream buffer;
        buffer << in.rdbuf();
        MaterialAsset material;
        std::string error;
        if (!parseMaterial(buffer.str(), &material, &error)) {
            LOG_FILE_WARN("Material {} ignored: {}", file.u8string(), error);
            continue;
        }
        if (material.is_instance) {
            deferred_instances.push_back(std::move(material));
            continue;
        }
        const std::string stem = file.stem().u8string();
        material.name = stem;
        material.id = "project:" + stem;
        project_.push_back(std::move(material));
    }
    // 材质实例文件位于 materials/instances/，等普通项目材质加载后再按基础材质解析。
    const fs::path instances_dir = dir / "instances";
    if (fs::exists(instances_dir, ec) && fs::is_directory(instances_dir, ec)) {
        files.clear();
        for (const auto& entry : fs::directory_iterator(instances_dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;
            if (entry.path().extension() == ".mat") files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        for (const fs::path& file : files) {
            std::ifstream in(file, std::ios::binary);
            if (!in.is_open()) continue;
            std::ostringstream buffer;
            buffer << in.rdbuf();
            MaterialAsset material;
            std::string error;
            if (!parseMaterial(buffer.str(), &material, &error)) {
                LOG_FILE_WARN("Material instance {} ignored: {}", file.u8string(), error);
                continue;
            }
            if (!material.is_instance) {
                LOG_FILE_WARN("Material {} in instances directory ignored: not an instance", file.u8string());
                continue;
            }
            material.name = file.stem().u8string();
            deferred_instances.push_back(std::move(material));
        }
    }
    for (const MaterialAsset& descriptor : deferred_instances) {
        const MaterialAsset* base = find(descriptor.base_material_id);
        if (!base) {
            LOG_FILE_WARN("Material instance {} ignored: base material {} not found", descriptor.name,
                          descriptor.base_material_id);
            continue;
        }
        MaterialAsset instance = *base;
        instance.name = descriptor.name;
        instance.id = "instance:" + descriptor.name;
        instance.is_instance = true;
        instance.base_material_id = base->id;
        instance.instance_overrides = descriptor.instance_overrides;
        instance.instance_texture_overrides = descriptor.instance_texture_overrides;
        applyMaterialInstanceOverrides(&instance);
        bool duplicate = false;
        for (const MaterialAsset& existing : instances_) {
            if (existing.name == instance.name) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) instances_.push_back(std::move(instance));
    }
    std::sort(instances_.begin(), instances_.end(),
              [](const MaterialAsset& a, const MaterialAsset& b) { return a.name < b.name; });
    return 0;
}

int MaterialLibrary::saveProjectMaterial(const MaterialAsset& material, const std::string& resource_dir) {
    ensureBuiltins();
    if (material.name.empty()) {
        LOG_FILE_WARN("saveProjectMaterial: empty material name");
        return -1;
    }
    if (resource_dir.empty() && resource_dir_.empty()) {
        LOG_FILE_WARN("saveProjectMaterial: empty resource directory for {}", material.name);
        return -1;
    }
    const std::string dir_arg = resource_dir.empty() ? resource_dir_ : resource_dir;
    namespace fs = std::filesystem;
    if (material.is_instance) {
        if (material.base_material_id.empty()) return -1;
        const fs::path dir = fs::u8path(materialsDir(dir_arg)) / "instances";
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) return -1;
        MaterialAsset saved = material;
        saved.id = "instance:" + saved.name;
        saved.is_instance = true;
        applyMaterialInstanceOverrides(&saved);
        const fs::path file = dir / fs::u8path(saved.name + ".mat");
        std::ofstream out(file, std::ios::binary);
        if (!out.is_open()) return -1;
        out << serializeMaterial(saved);
        out.flush();
        if (!out.good()) return -1;
        if (!resource_dir.empty()) resource_dir_ = resource_dir;
        bool replaced = false;
        for (MaterialAsset& existing : instances_) {
            if (existing.name == saved.name) {
                existing = saved;
                replaced = true;
                break;
            }
        }
        if (!replaced) instances_.push_back(saved);
        std::sort(instances_.begin(), instances_.end(),
                  [](const MaterialAsset& a, const MaterialAsset& b) { return a.name < b.name; });
        ++revision_;
        return 0;
    }
    const fs::path dir = fs::u8path(materialsDir(dir_arg));
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        LOG_FILE_WARN("saveProjectMaterial: cannot create {}: {}", dir.u8string(), ec.message());
        return -1;
    }
    MaterialAsset saved = material;
    saved.id = "project:" + saved.name;
    saved.is_instance = false;
    saved.instance_overrides.clear();
    saved.instance_texture_overrides.clear();
    const fs::path file = dir / fs::u8path(saved.name + ".mat");
    std::ofstream out(file, std::ios::binary);
    if (!out.is_open()) {
        LOG_FILE_WARN("saveProjectMaterial: cannot open {} for writing", file.u8string());
        return -1;
    }
    out << serializeMaterial(saved);
    out.flush();
    if (!out.good()) {
        LOG_FILE_WARN("saveProjectMaterial: write failed for {}", file.u8string());
        return -1;
    }
    if (!resource_dir.empty()) resource_dir_ = resource_dir;
    bool replaced = false;
    for (MaterialAsset& existing : project_) {
        if (existing.name == saved.name) {
            existing = saved;
            replaced = true;
            break;
        }
    }
    if (!replaced) project_.push_back(saved);
    std::sort(project_.begin(), project_.end(),
              [](const MaterialAsset& a, const MaterialAsset& b) { return a.name < b.name; });
    // 基础材质图或默认值变化后，基于它的材质实例重新解析并保留覆盖参数。
    for (MaterialAsset& instance : instances_) {
        if (instance.base_material_id != saved.id) continue;
        MaterialAsset refreshed = saved;
        refreshed.name = instance.name;
        refreshed.id = instance.id;
        refreshed.is_instance = true;
        refreshed.base_material_id = instance.base_material_id;
        refreshed.instance_overrides = instance.instance_overrides;
        refreshed.instance_texture_overrides = instance.instance_texture_overrides;
        applyMaterialInstanceOverrides(&refreshed);
        instance = std::move(refreshed);
    }
    ++revision_;
    return 0;
}

int MaterialLibrary::deleteProjectMaterial(const std::string& name, const std::string& resource_dir) {
    namespace fs = std::filesystem;
    const std::string dir_arg = resource_dir.empty() ? resource_dir_ : resource_dir;
    std::string base_name = name;
    bool instance = false;
    if (base_name.rfind("instance:", 0) == 0) {
        base_name = base_name.substr(9);
        instance = true;
    } else if (base_name.rfind("project:", 0) == 0) {
        base_name = base_name.substr(8);
    }
    const fs::path base_dir = fs::u8path(materialsDir(dir_arg));
    const bool explicit_project = name.rfind("project:", 0) == 0;
    bool found_instance = false;
    for (const MaterialAsset& material : instances_) {
        if (material.name == base_name || material.id == name) {
            found_instance = true;
            break;
        }
    }
    if (explicit_project) {
        instance = false;
    } else if (!instance) {
        instance = found_instance && findProject(base_name) == nullptr;
    }
    const fs::path file = instance ? (base_dir / "instances" / fs::u8path(base_name + ".mat"))
                                   : (base_dir / fs::u8path(base_name + ".mat"));
    std::error_code ec;
    fs::remove(file, ec);
    if (instance) {
        instances_.erase(std::remove_if(instances_.begin(), instances_.end(),
                                        [&](const MaterialAsset& m) { return m.name == base_name || m.id == name; }),
                         instances_.end());
    } else {
        project_.erase(std::remove_if(project_.begin(), project_.end(),
                                      [&](const MaterialAsset& m) { return m.name == base_name || m.id == name; }),
                       project_.end());
    }
    ++revision_;
    return ec ? -1 : 0;
}

int MaterialLibrary::renameProjectMaterial(const std::string& old_name, const std::string& new_name,
                                           const std::string& resource_dir) {
    if (old_name.empty() || new_name.empty() || old_name == new_name) return -1;
    if (findProject(new_name)) return -1;
    for (size_t i = 0; i < project_.size(); ++i) {
        if (project_[i].name != old_name) continue;
        MaterialAsset copy = project_[i];
        copy.name = new_name;
        copy.id = "project:" + new_name;
        if (saveProjectMaterial(copy, resource_dir) != 0) return -1;
        project_.erase(std::remove_if(project_.begin(), project_.end(),
                                      [&](const MaterialAsset& m) { return m.name == old_name; }),
                       project_.end());
        std::sort(project_.begin(), project_.end(),
                  [](const MaterialAsset& a, const MaterialAsset& b) { return a.name < b.name; });
        const std::string dir_arg = resource_dir.empty() ? resource_dir_ : resource_dir;
        std::error_code ec;
        std::filesystem::remove(std::filesystem::u8path(materialsDir(dir_arg)) / std::filesystem::u8path(old_name + ".mat"),
                                ec);
        ++revision_;
        return 0;
    }
    return -1;
}

int MaterialLibrary::renameProjectInstance(const std::string& old_name, const std::string& new_name,
                                           const std::string& resource_dir) {
    std::string old_base = old_name;
    if (old_base.rfind("instance:", 0) == 0) old_base = old_base.substr(9);
    std::string new_base = new_name;
    if (new_base.rfind("instance:", 0) == 0) new_base = new_base.substr(9);
    if (old_base.empty() || new_base.empty() || old_base == new_base) return -1;
    if (new_base.find('/') != std::string::npos || new_base.find('\\') != std::string::npos) return -1;
    if (findProject(new_base) || findInstance(new_base)) return -1;
    for (size_t i = 0; i < instances_.size(); ++i) {
        if (instances_[i].name != old_base) continue;
        MaterialAsset copy = instances_[i];
        copy.name = new_base;
        copy.id = "instance:" + new_base;
        if (saveProjectMaterial(copy, resource_dir) != 0) return -1;
        instances_.erase(std::remove_if(instances_.begin(), instances_.end(),
                                        [&](const MaterialAsset& m) { return m.name == old_base; }),
                         instances_.end());
        std::sort(instances_.begin(), instances_.end(),
                  [](const MaterialAsset& a, const MaterialAsset& b) { return a.name < b.name; });
        const std::string dir_arg = resource_dir.empty() ? resource_dir_ : resource_dir;
        std::error_code ec;
        std::filesystem::remove(
            std::filesystem::u8path(materialsDir(dir_arg)) / "instances" / std::filesystem::u8path(old_base + ".mat"), ec);
        ++revision_;
        return 0;
    }
    return -1;
}

std::vector<const MaterialAsset*> MaterialLibrary::instanceMaterials() const {
    std::vector<const MaterialAsset*> result;
    for (const MaterialAsset& material : instances_) result.push_back(&material);
    return result;
}

void MaterialLibrary::updateInstanceBaseIds(const std::string& old_id, const std::string& new_id,
                                            const std::string& resource_dir) {
    if (old_id.empty() || new_id.empty() || old_id == new_id) return;
    std::vector<std::string> affected;
    for (const MaterialAsset& material : instances_) {
        if (material.base_material_id == old_id) affected.push_back(material.name);
    }
    const std::string dir_arg = resource_dir.empty() ? resource_dir_ : resource_dir;
    if (dir_arg.empty()) return;
    for (const std::string& name : affected) {
        const MaterialAsset* existing = findInstance(name);
        if (!existing) continue;
        MaterialAsset saved = *existing;
        saved.base_material_id = new_id;
        saveProjectMaterial(saved, dir_arg);
    }
    ++revision_;
}

int MaterialLibrary::replaceTextureReferences(const std::string& old_path, const std::string& new_path,
                                              const std::string& resource_dir) {
    if (old_path.empty() || new_path.empty() || old_path == new_path) return 0;
    int replaced_count = 0;
    std::vector<MaterialAsset> changed_project;
    for (MaterialAsset& material : project_) {
        bool changed = false;
        for (MaterialNode& node : material.graph.nodes) {
            std::string replaced;
            if (replaceTextureReference(node.texture, old_path, new_path, &replaced)) {
                node.texture = replaced;
                changed = true;
                ++replaced_count;
            }
        }
        if (changed) changed_project.push_back(material);
    }
    std::vector<std::string> changed_instance_names;
    for (MaterialAsset& instance : instances_) {
        for (MaterialNode& node : instance.graph.nodes) {
            std::string replaced;
            if (replaceTextureReference(node.texture, old_path, new_path, &replaced)) {
                node.texture = replaced;
                ++replaced_count;
            }
        }
        bool instance_override_changed = false;
        for (MaterialTextureOverride& item : instance.instance_texture_overrides) {
            std::string replaced;
            if (replaceTextureReference(item.path, old_path, new_path, &replaced)) {
                item.path = replaced;
                ++replaced_count;
                instance_override_changed = true;
            }
        }
        if (instance_override_changed) changed_instance_names.push_back(instance.name);
    }
    const std::string dir_arg = resource_dir.empty() ? resource_dir_ : resource_dir;
    for (const MaterialAsset& material : changed_project) {
        if (saveProjectMaterial(material, dir_arg) != 0) {
            LOG_FILE_WARN("failed to save material after texture rename: {}", material.name);
        }
    }
    for (const std::string& instance_name : changed_instance_names) {
        const MaterialAsset* instance = findInstance(instance_name);
        if (instance && saveProjectMaterial(*instance, dir_arg) != 0) {
            LOG_FILE_WARN("failed to save material instance after texture rename: {}", instance_name);
        }
    }
    if (replaced_count > 0) ++revision_;
    return replaced_count;
}

int MaterialLibrary::clearTextureReferences(const std::string& old_path, const std::string& resource_dir) {
    if (old_path.empty()) return 0;
    int cleared_count = 0;
    std::vector<MaterialAsset> changed_project;
    for (MaterialAsset& material : project_) {
        bool changed = false;
        for (MaterialNode& node : material.graph.nodes) {
            std::string replaced;
            if (replaceTextureReference(node.texture, old_path, "", &replaced)) {
                node.texture.clear();
                changed = true;
                ++cleared_count;
            }
        }
        if (changed) changed_project.push_back(material);
    }
    std::vector<std::string> changed_instance_names;
    for (MaterialAsset& instance : instances_) {
        bool changed = false;
        for (MaterialNode& node : instance.graph.nodes) {
            std::string replaced;
            if (replaceTextureReference(node.texture, old_path, "", &replaced)) {
                node.texture.clear();
                changed = true;
                ++cleared_count;
            }
        }
        const size_t previous_overrides = instance.instance_texture_overrides.size();
        instance.instance_texture_overrides.erase(
            std::remove_if(instance.instance_texture_overrides.begin(), instance.instance_texture_overrides.end(),
                           [&](const MaterialTextureOverride& item) {
                               std::string replaced;
                               return replaceTextureReference(item.path, old_path, "", &replaced);
                           }),
            instance.instance_texture_overrides.end());
        if (instance.instance_texture_overrides.size() != previous_overrides) {
            changed = true;
            cleared_count += static_cast<int>(previous_overrides - instance.instance_texture_overrides.size());
        }
        if (changed) changed_instance_names.push_back(instance.name);
    }
    const std::string dir_arg = resource_dir.empty() ? resource_dir_ : resource_dir;
    for (const MaterialAsset& material : changed_project) {
        if (saveProjectMaterial(material, dir_arg) != 0) {
            LOG_FILE_WARN("failed to save material after texture removal: {}", material.name);
        }
    }
    for (const std::string& instance_name : changed_instance_names) {
        const MaterialAsset* instance = findInstance(instance_name);
        if (instance && saveProjectMaterial(*instance, dir_arg) != 0) {
            LOG_FILE_WARN("failed to save material instance after texture removal: {}", instance_name);
        }
    }
    if (cleared_count > 0) ++revision_;
    return cleared_count;
}

const MaterialAsset* MaterialLibrary::find(const std::string& id) const {
    if (id.empty()) return findBuiltin("default");
    const std::string lookup = id == "builtin:terrain" ? std::string("builtin:terrain_default") : id;
    for (const MaterialAsset& material : builtins_) {
        if (material.id == lookup) return &material;
    }
    for (const MaterialAsset& material : project_) {
        if (material.id == lookup) return &material;
    }
    for (const MaterialAsset& material : instances_) {
        if (material.id == lookup) return &material;
    }
    return nullptr;
}

const MaterialAsset* MaterialLibrary::findBuiltin(const std::string& key) const {
    std::string id = key;
    if (id.rfind("builtin:", 0) != 0) id = "builtin:" + id;
    if (id == "builtin:terrain") id = "builtin:terrain_default";
    for (const MaterialAsset& material : builtins_) {
        if (material.id == id) return &material;
    }
    return nullptr;
}

const MaterialAsset* MaterialLibrary::findProject(const std::string& name) const {
    std::string id = name;
    if (id.rfind("project:", 0) != 0) id = "project:" + name;
    for (const MaterialAsset& material : project_) {
        if (material.id == id) return &material;
    }
    return nullptr;
}

const MaterialAsset* MaterialLibrary::findInstance(const std::string& name) const {
    std::string id = name;
    if (id.rfind("instance:", 0) != 0) id = "instance:" + name;
    for (const MaterialAsset& material : instances_) {
        if (material.id == id) return &material;
    }
    return nullptr;
}

MaterialAsset* MaterialLibrary::findMutable(const std::string& id) {
    for (MaterialAsset& material : project_) {
        if (material.id == id) return &material;
    }
    for (MaterialAsset& material : instances_) {
        if (material.id == id) return &material;
    }
    return nullptr;
}

std::vector<const MaterialAsset*> MaterialLibrary::builtinMaterials() const {
    std::vector<const MaterialAsset*> result;
    for (const MaterialAsset& material : builtins_) result.push_back(&material);
    return result;
}

std::vector<const MaterialAsset*> MaterialLibrary::projectMaterials() const {
    std::vector<const MaterialAsset*> result;
    for (const MaterialAsset& material : project_) result.push_back(&material);
    return result;
}

std::vector<std::string> MaterialLibrary::projectMaterialNames() const {
    std::vector<std::string> names;
    for (const MaterialAsset& material : project_) names.push_back(material.name);
    return names;
}

bool MaterialLibrary::isBuiltin(const std::string& id) const { return id.rfind("builtin:", 0) == 0; }

bool MaterialLibrary::isInstance(const std::string& id) const { return id.rfind("instance:", 0) == 0; }

bool MaterialLibrary::isReadOnly(const std::string& id) const { return id.empty() || isBuiltin(id); }

const MaterialLibrary& builtinMaterialLibrary() {
    static const MaterialLibrary library;
    return library;
}

// ---- MaterialSlot ----
void MaterialSlot::setParam(const std::string& name, const Vec4& value) {
    for (MaterialParamOverride& item : params) {
        if (item.name == name) {
            item.value = value;
            return;
        }
    }
    params.push_back(MaterialParamOverride{name, value});
}

void MaterialSlot::setTexture(const std::string& name, const std::string& path) {
    for (MaterialTextureOverride& item : textures) {
        if (item.name == name) {
            item.path = path;
            return;
        }
    }
    textures.push_back(MaterialTextureOverride{name, path});
}

const MaterialParamOverride* MaterialSlot::findParam(const std::string& name) const {
    for (const MaterialParamOverride& item : params) {
        if (item.name == name) return &item;
    }
    return nullptr;
}

const MaterialTextureOverride* MaterialSlot::findTexture(const std::string& name) const {
    for (const MaterialTextureOverride& item : textures) {
        if (item.name == name) return &item;
    }
    return nullptr;
}

void MaterialSlot::clearOverrides() {
    params.clear();
    textures.clear();
}

MaterialSlot convertLegacySurface(const Surface& surface) {
    MaterialSlot slot;
    if (surface.pbr) {
        slot.material_id = "builtin:pbr";
        slot.setParam("metallic", Vec4(surface.metallic, surface.metallic, surface.metallic, 1.0f));
        slot.setParam("roughness", Vec4(surface.roughness, surface.roughness, surface.roughness, 1.0f));
        slot.setParam("occlusion", Vec4(surface.occlusion, surface.occlusion, surface.occlusion, 1.0f));
        slot.setParam("emission", Vec4(surface.emission, surface.emission, surface.emission, 1.0f));
        slot.setParam("cutoff", Vec4(surface.cutoff, surface.cutoff, surface.cutoff, 1.0f));
        if (!surface.color_map.empty()) slot.setTexture("color_map", surface.color_map);
        if (!surface.normal_map.empty()) slot.setTexture("normal_map", surface.normal_map);
        if (!surface.orm_map.empty()) slot.setTexture("orm_map", surface.orm_map);
    } else {
        slot.material_id = "builtin:classic";
        slot.setParam("cutoff", Vec4(surface.cutoff, surface.cutoff, surface.cutoff, 1.0f));
        if (!surface.color_map.empty()) slot.setTexture("color_map", surface.color_map);
        if (!surface.normal_map.empty()) slot.setTexture("normal_map", surface.normal_map);
    }
    return slot;
}

MaterialSlot effectiveMaterialSlot(const MaterialSlot& slot, const Surface& legacy) {
    if (!slot.material_id.empty()) return slot;
    return convertLegacySurface(legacy);
}

std::string materialSlotKey(const MaterialSlot& slot) {
    std::ostringstream out;
    out << std::setprecision(std::numeric_limits<float>::max_digits10) << slot.material_id;
    std::vector<const MaterialParamOverride*> params;
    for (const MaterialParamOverride& item : slot.params) params.push_back(&item);
    std::sort(params.begin(), params.end(),
              [](const MaterialParamOverride* a, const MaterialParamOverride* b) { return a->name < b->name; });
    for (const MaterialParamOverride* item : params) {
        out << '|' << item->name << ':' << item->value.x << ',' << item->value.y << ',' << item->value.z << ','
            << item->value.w;
    }
    std::vector<const MaterialTextureOverride*> textures;
    for (const MaterialTextureOverride& item : slot.textures) textures.push_back(&item);
    std::sort(textures.begin(), textures.end(),
              [](const MaterialTextureOverride* a, const MaterialTextureOverride* b) { return a->name < b->name; });
    for (const MaterialTextureOverride* item : textures) out << '|' << item->name << '=' << item->path;
    return out.str();
}

}  // namespace core
}  // namespace cec
