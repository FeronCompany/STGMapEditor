#include "render/Material.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

#include "diagnostics/Log.h"

namespace cec {
namespace core {

namespace detail_material_compiler {

#include "MaterialPrelude.inc"

std::string floatText(float value) {
    if (!std::isfinite(value)) value = 0.0f;
    std::ostringstream out;
    out.precision(9);
    out << value;
    std::string text = out.str();
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos && text.find('E') == std::string::npos) {
        text += ".0";
    }
    return text;
}

std::string vec4Text(const Vec4& value) {
    return "float4(" + floatText(value.x) + ", " + floatText(value.y) + ", " + floatText(value.z) + ", " +
           floatText(value.w) + ")";
}

bool collectOrder(const MaterialAsset& material, std::vector<const MaterialNode*>* out_order, std::string* error) {
    std::map<int, const MaterialNode*> by_id;
    for (const MaterialNode& node : material.graph.nodes) {
        if (!by_id.emplace(node.id, &node).second) {
            if (error) *error = "duplicate node id " + std::to_string(node.id);
            return false;
        }
    }
    std::map<int, std::vector<int>> deps;
    for (const MaterialLink& link : material.graph.links) {
        if (!by_id.count(link.from_node) || !by_id.count(link.to_node)) {
            if (error) *error = "link references missing node";
            return false;
        }
        if (link.to_node != 0) deps[link.to_node].push_back(link.from_node);
    }
    std::map<int, int> state;
    std::vector<const MaterialNode*> order;
    bool cycle = false;
    auto visit = [&](auto&& self, int id) -> void {
        if (cycle) return;
        int& current = state[id];
        if (current == 1) {
            cycle = true;
            return;
        }
        if (current == 2) return;
        current = 1;
        for (int dep : deps[id]) self(self, dep);
        current = 2;
        order.push_back(by_id[id]);
    };
    for (const MaterialNode& node : material.graph.nodes) visit(visit, node.id);
    if (cycle) {
        if (error) *error = "material graph contains a cycle";
        return false;
    }
    *out_order = std::move(order);
    return true;
}

const char* defaultValueForOutput(int pin) {
    switch (pin) {
        case 0: return "float4(0.8, 0.8, 0.8, 1.0)";
        case 1: return "float4(0.0, 0.0, 0.0, 0.0)";
        case 2: return "float4(0.5, 0.5, 0.5, 0.5)";
        case 3: return "float4(1.0, 1.0, 1.0, 1.0)";
        case 4: return "float4(0.0, 0.0, 0.0, 1.0)";
        case 5: return "float4(0.0, 0.0, 1.0, 0.0)";
        case 6: return "float4(1.0, 1.0, 1.0, 1.0)";
        default: return "float4(0.0, 0.0, 0.0, 0.0)";
    }
}

std::string emitShader(const MaterialAsset& material, bool shadow) {
    std::string error;
    if (!validateMaterialGraph(material, &error)) return std::string();
    std::vector<const MaterialNode*> order;
    if (!collectOrder(material, &order, &error)) return std::string();
    const std::vector<MaterialParamInfo> params = enumerateMaterialParams(material);
    const std::vector<MaterialTextureInfo> textures = enumerateMaterialTextures(material);
    std::map<int, int> param_index_by_node;
    int cutoff_index = -1;
    for (size_t i = 0; i < params.size(); ++i) {
        param_index_by_node[params[i].node_id] = static_cast<int>(i);
        if (params[i].name == "cutoff") cutoff_index = static_cast<int>(i);
    }
    std::map<int, int> tex_index_by_node;
    for (size_t i = 0; i < textures.size(); ++i) tex_index_by_node[textures[i].node_id] = static_cast<int>(i);

    auto find_link = [&](int to_node, int to_pin) -> const MaterialLink* {
        for (const MaterialLink& link : material.graph.links) {
            if (link.to_node == to_node && link.to_pin == to_pin) return &link;
        }
        return nullptr;
    };
    auto var = [](int node_id) { return "v" + std::to_string(node_id); };
    auto input_expr = [&](int node_id, int pin, const char* fallback) -> std::string {
        const MaterialLink* link = find_link(node_id, pin);
        if (!link) return fallback;
        const MaterialNode* from = findMaterialNode(material, link->from_node);
        std::string ref = var(link->from_node);
        if (from && from->type == "texture_sample" && link->from_pin == 1) return "float4(" + ref + ".www, " + ref + ".w)";
        return ref;
    };
    const std::string uv_expr = shadow ? "i.uvCut.xy" : "i.uv";
    std::ostringstream body;
    for (const MaterialNode* node : order) {
        if (!node || node->type == "output") continue;
        const std::string out = var(node->id);
        const std::string& type = node->type;
        if (type == "const_color") {
            body << "    float4 " << out << " = " << vec4Text(node->value) << ";\n";
        } else if (type == "const_float") {
            body << "    float4 " << out << " = " << vec4Text(Vec4(node->value.x, node->value.x, node->value.x, node->value.x))
                 << ";\n";
        } else if (type == "param_color" || type == "param_float") {
            const int index = param_index_by_node.count(node->id) ? param_index_by_node[node->id] : 0;
            body << "    float4 " << out << " = g_matParams[" << index << "];\n";
        } else if (type == "texcoord") {
            body << "    float4 " << out << " = float4(" << uv_expr << ", 0.0, 1.0);\n";
        } else if (type == "vertex_color") {
            body << "    float4 " << out << " = " << (shadow ? "float4(1.0, 1.0, 1.0, 1.0)" : "float4(i.col, 1.0)") << ";\n";
        } else if (type == "actor_color") {
            body << "    float4 " << out << " = "
                 << (shadow ? "float4(1.0, 1.0, 1.0, 1.0)"
                            : "float4(g_flags.y > 0.5 ? i.instColor.rgb : float3(1.0, 1.0, 1.0), 1.0)")
                 << ";\n";
        } else if (type == "texture_sample") {
            const int index = tex_index_by_node.count(node->id) ? tex_index_by_node[node->id] : 0;
            const int slot = std::clamp(index, 0, kMaxMaterialTextures - 1);
            const std::string uv = input_expr(node->id, 0, ("float4(" + uv_expr + ", 0.0, 1.0)").c_str());
            body << "    float4 tex" << node->id << " = g_matTex" << slot << ".Sample(g_materialSampler, (" << uv
                 << ").xy);\n";
            if (node->normal_map) {
                body << "    float4 " << out << " = float4(tex" << node->id << ".xyz * 2.0 - 1.0, tex" << node->id
                     << ".a);\n";
            } else {
                body << "    float4 " << out << " = tex" << node->id << ";\n";
            }
        } else if (type == "add" || type == "subtract" || type == "multiply" || type == "divide") {
            const char* op = type == "add" ? " + " : type == "subtract" ? " - " : type == "multiply" ? " * " : " / ";
            const std::string a = input_expr(node->id, 0, "float4(0.0, 0.0, 0.0, 0.0)");
            const std::string b = input_expr(node->id, 1, type == "multiply" || type == "divide"
                                                                 ? "float4(1.0, 1.0, 1.0, 1.0)"
                                                                 : "float4(0.0, 0.0, 0.0, 0.0)");
            if (type == "divide") {
                body << "    float4 " << out << " = " << a << " / max(" << b << ", float4(1e-6, 1e-6, 1e-6, 1e-6));\n";
            } else {
                body << "    float4 " << out << " = " << a << op << b << ";\n";
            }
        } else if (type == "lerp") {
            const std::string a = input_expr(node->id, 0, "float4(0.0, 0.0, 0.0, 1.0)");
            const std::string b = input_expr(node->id, 1, "float4(1.0, 1.0, 1.0, 1.0)");
            const std::string t = input_expr(node->id, 2, "float4(0.5, 0.5, 0.5, 0.5)");
            body << "    float4 " << out << " = lerp(" << a << ", " << b << ", (" << t << ").x);\n";
        } else if (type == "clamp") {
            const std::string a = input_expr(node->id, 0, "float4(0.0, 0.0, 0.0, 0.0)");
            const float lo = node->value.x;
            const float hi = std::max(node->value.x, node->value.y);
            body << "    float4 " << out << " = clamp(" << a << ", " << vec4Text(Vec4(lo, lo, lo, lo)) << ", "
                 << vec4Text(Vec4(hi, hi, hi, hi)) << ");\n";
        } else if (type == "channel") {
            const std::string a = input_expr(node->id, 0, "float4(0.0, 0.0, 0.0, 0.0)");
            static const char* comps[] = {".x", ".y", ".z", ".w"};
            const int channel = std::clamp(static_cast<int>(std::lround(node->channel)), 0, 3);
            body << "    float4 " << out << " = (" << a << ")" << comps[channel] << ".xxxx;\n";
        }
    }

    const MaterialNode* output = findMaterialOutput(material);
    if (!output) return std::string();
    const std::string cutoff_expr = cutoff_index >= 0 ? ("g_matParams[" + std::to_string(cutoff_index) + "].x") : "0.0";
    const std::string opacity_expr = input_expr(output->id, 6, "float4(1.0, 1.0, 1.0, 1.0)");

    std::ostringstream out;
    out << kMaterialPrelude << "\n";
    if (shadow) {
        out << "struct MaterialShadowIn { float4 pos : SV_POSITION; float3 uvCut : TEXCOORD0; };\n";
        out << "float4 PS_Cutout(MaterialShadowIn i) : SV_Target\n{\n";
        out << body.str();
        out << "    clip((" << opacity_expr << ").x - (" << cutoff_expr << "));\n";
        out << "    return 0;\n}\n";
        return out.str();
    }
    out << "MaterialSurface EvaluateMaterial(VSOut i)\n{\n";
    out << "    MaterialSurface s = (MaterialSurface)0;\n";
    out << "    " << "s.albedo = float3(0.8, 0.8, 0.8); s.normal_ts = float3(0.0, 0.0, 1.0);\n";
    out << "    s.opacity_mask = 1.0; s.occlusion = 1.0; s.roughness = 0.5; s.alpha = 1.0;\n";
    out << body.str();
    out << "    s.albedo = (" << input_expr(output->id, 0, defaultValueForOutput(0)) << ").xyz;\n";
    out << "    s.metallic = (" << input_expr(output->id, 1, defaultValueForOutput(1)) << ").x;\n";
    out << "    s.roughness = (" << input_expr(output->id, 2, defaultValueForOutput(2)) << ").x;\n";
    out << "    s.occlusion = (" << input_expr(output->id, 3, defaultValueForOutput(3)) << ").x;\n";
    out << "    s.emission = (" << input_expr(output->id, 4, defaultValueForOutput(4)) << ").xyz;\n";
    out << "    s.normal_ts = (" << input_expr(output->id, 5, defaultValueForOutput(5)) << ").xyz;\n";
    out << "    s.opacity_mask = (" << opacity_expr << ").x;\n";
    out << "    s.pbr = " << (material.classic ? "0.0" : "1.0") << ";\n";
    out << "    s.unlit = " << (material.shading == MaterialShading::Unlit ? "1.0" : "0.0") << ";\n";
    if (material.classic && material.id == "builtin:terrain") {
        out << "    s.specular = 0.0; s.shininess = 32.0;\n";
    } else if (material.classic) {
        out << "    s.specular = 0.35; s.shininess = 42.0;\n";
    } else {
        out << "    s.specular = 0.0; s.shininess = 32.0;\n";
    }
    out << "    s.cutout = " << (material.blend == MaterialBlend::Cutout ? "1.0" : "0.0") << ";\n";
    out << "    s.cutoff = " << cutoff_expr << ";\n";
    out << "    return s;\n}\n";
    out << "float4 PS_Mesh(VSOut i, out float4 motion : SV_Target1, out float4 indirect : SV_Target2,\n";
    out << "               out float4 sunlight : SV_Target3) : SV_Target0\n{\n";
    out << "    MaterialSurface s = EvaluateMaterial(i);\n";
    out << "    float4 color;\n";
    out << "    ShadeSurface(i, s, motion, indirect, sunlight, color);\n";
    out << "    return color;\n}\n";
    return out.str();
}

}  // namespace detail_material_compiler
using namespace detail_material_compiler;

bool validateMaterialGraph(const MaterialAsset& material, std::string* error) {
    const MaterialNode* output = nullptr;
    std::set<int> ids;
    for (const MaterialNode& node : material.graph.nodes) {
        if (!ids.insert(node.id).second) {
            if (error) *error = "duplicate node id " + std::to_string(node.id);
            return false;
        }
        if (!materialNodeTypeValid(node.type)) {
            if (error) *error = "node " + std::to_string(node.id) + ": unknown type " + node.type;
            return false;
        }
        if (node.type == "output") {
            if (output) {
                if (error) *error = "multiple output nodes";
                return false;
            }
            output = &node;
        }
    }
    if (!output) {
        if (error) *error = "missing material output node";
        return false;
    }
    int param_count = 0;
    for (const MaterialNode& node : material.graph.nodes) {
        if (node.type == "param_float" || node.type == "param_color") ++param_count;
    }
    if (param_count > kMaxMaterialParams) {
        if (error) *error = "too many parameters (max 16)";
        return false;
    }
    bool has_more_textures = false;
    int texture_count = 0;
    for (const MaterialNode& node : material.graph.nodes) {
        if (node.type == "texture_sample" && ++texture_count > kMaxMaterialTextures) has_more_textures = true;
    }
    if (has_more_textures) {
        if (error) *error = "too many texture slots (max 8)";
        return false;
    }
    std::set<std::pair<int, int>> used_inputs;
    for (const MaterialLink& link : material.graph.links) {
        const MaterialNode* from = findMaterialNode(material, link.from_node);
        const MaterialNode* to = findMaterialNode(material, link.to_node);
        if (!from || !to) {
            if (error) *error = "link references missing node";
            return false;
        }
        if (link.from_pin < 0 || link.from_pin >= materialNodeOutputCount(from->type)) {
            if (error) *error = "node " + std::to_string(from->id) + ": output pin out of range";
            return false;
        }
        if (link.to_pin < 0 || link.to_pin >= materialNodeInputCount(to->type)) {
            if (error) *error = "node " + std::to_string(to->id) + ": input pin out of range";
            return false;
        }
        if (!used_inputs.insert({link.to_node, link.to_pin}).second) {
            if (error) *error = "node " + std::to_string(to->id) + ": input pin " + std::to_string(link.to_pin) +
                                 " has multiple links";
            return false;
        }
    }
    std::vector<const MaterialNode*> order;
    std::string order_error;
    if (!collectOrder(material, &order, &order_error)) {
        if (error) *error = order_error;
        return false;
    }
    return true;
}

std::string generateMaterialPixelShader(const MaterialAsset& material, std::string* error) {
    if (error) error->clear();
    if (!validateMaterialGraph(material, error)) return std::string();
    std::string source = emitShader(material, false);
    if (source.empty() && error) *error = "failed to generate material shader";
    return source;
}

std::string generateMaterialShadowShader(const MaterialAsset& material, const std::string& cutoff_param,
                                         std::string* error) {
    (void)cutoff_param;
    if (error) error->clear();
    if (!validateMaterialGraph(material, error)) return std::string();
    std::string source = emitShader(material, true);
    if (source.empty() && error) *error = "failed to generate shadow shader";
    return source;
}

}  // namespace core
}  // namespace cec
