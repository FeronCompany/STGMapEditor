#include "render/MaterialNodeClass.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>

namespace cec {
namespace core {

namespace detail_material_nodeclass {

std::string floatText(float value) {
    if (!std::isfinite(value)) value = 0.0f;
    std::ostringstream out;
    out.precision(9);
    out << value;
    std::string text = out.str();
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos &&
        text.find('E') == std::string::npos) {
        text += ".0";
    }
    return text;
}

std::string vec4Text(const Vec4& value) {
    return "float4(" + floatText(value.x) + ", " + floatText(value.y) + ", " + floatText(value.z) + ", " +
           floatText(value.w) + ")";
}

std::string inputExpr(const MaterialNodeEmitContext& ctx, const MaterialNode& node, int pin, const char* fallback) {
    if (ctx.input_expr) return ctx.input_expr(node.id, pin, fallback);
    return fallback ? fallback : "float4(0.0, 0.0, 0.0, 0.0)";
}

// ---- 内置节点类（统一继承自 MaterialNodeClass） ---------------------------------

class OutputNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "output"; }
    int inputCount() const override { return materialOutputInputCount(); }
    int outputCount() const override { return 0; }
    std::string inputLabel(int pin) const override { return materialOutputInputKey(pin); }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.name = "output";
    }
    bool emitHlsl(const MaterialNode&, const MaterialNodeEmitContext&, const std::string&, std::string* out_code,
                  std::string*) const override {
        if (out_code) out_code->clear();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::None; }
    bool isOutput() const override { return true; }
};

class ConstantColorNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "const_color"; }
    int inputCount() const override { return 0; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.value = Vec4(0.8f, 0.8f, 0.8f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext&, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        if (out_code) *out_code = "    float4 " + out_var + " = " + vec4Text(node.value) + ";\n";
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::Color; }
};

class ParamColorNodeClass : public ConstantColorNodeClass {
public:
    const char* typeKey() const override { return "param_color"; }
    void applyDefaults(MaterialNode& node) const override {
        ConstantColorNodeClass::applyDefaults(node);
        node.type = typeKey();
        node.name = "color";
        node.value = Vec4(0.8f, 0.8f, 0.8f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const int index = ctx.param_index ? ctx.param_index(node.id) : 0;
        if (out_code) *out_code = "    float4 " + out_var + " = g_matParams[" + std::to_string(index) + "];\n";
        return true;
    }
    bool isParameter() const override { return true; }
};

class ConstantFloatNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "const_float"; }
    int inputCount() const override { return 0; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.value = Vec4(0.5f, 0.5f, 0.5f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext&, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        if (out_code) {
            *out_code = "    float4 " + out_var + " = " +
                        vec4Text(Vec4(node.value.x, node.value.x, node.value.x, node.value.x)) + ";\n";
        }
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::Float; }
};

class ParamFloatNodeClass : public ConstantFloatNodeClass {
public:
    const char* typeKey() const override { return "param_float"; }
    void applyDefaults(MaterialNode& node) const override {
        ConstantFloatNodeClass::applyDefaults(node);
        node.type = typeKey();
        node.name = "param";
        node.value = Vec4(0.5f, 0.5f, 0.5f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const int index = ctx.param_index ? ctx.param_index(node.id) : 0;
        if (out_code) *out_code = "    float4 " + out_var + " = g_matParams[" + std::to_string(index) + "];\n";
        return true;
    }
    bool isParameter() const override { return true; }
};

class TexCoordNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "texcoord"; }
    int inputCount() const override { return 0; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override { node.type = typeKey(); }
    bool emitHlsl(const MaterialNode&, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        if (out_code) *out_code = "    float4 " + out_var + " = float4(" + ctx.uv_expr + ", 0.0, 1.0);\n";
        return true;
    }
};

class VertexColorNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "vertex_color"; }
    int inputCount() const override { return 0; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override { node.type = typeKey(); }
    bool emitHlsl(const MaterialNode&, const MaterialNodeEmitContext&, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        if (out_code) *out_code = "    float4 " + out_var + " = float4(i.col, 1.0);\n";
        return true;
    }
};

class ActorColorNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "actor_color"; }
    int inputCount() const override { return 0; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override { node.type = typeKey(); }
    bool emitHlsl(const MaterialNode&, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        if (out_code) {
            *out_code = "    float4 " + out_var + " = " +
                        std::string(ctx.shadow ? "float4(i.instColor.rgb, 1.0)"
                                               : "float4(g_flags.y > 0.5 ? i.instColor.rgb : float3(1.0, 1.0, 1.0), 1.0)") +
                        ";\n";
        }
        return true;
    }
};

class TextureSampleNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "texture_sample"; }
    int inputCount() const override { return 1; }
    int outputCount() const override { return 2; }
    std::string outputLabel(int pin) const override { return pin == 1 ? "Alpha" : "Color"; }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.name = "texture";
        node.srgb = true;
        node.normal_map = false;
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const int index = ctx.texture_index ? ctx.texture_index(node.id) : 0;
        const int slot = std::clamp(index, 0, kMaxMaterialTextures - 1);
        const std::string fallback = "float4(" + ctx.uv_expr + ", 0.0, 1.0)";
        const std::string uv = inputExpr(ctx, node, 0, fallback.c_str());
        std::ostringstream code;
        code << "    float4 tex" << node.id << " = g_matTex" << slot << ".Sample(g_materialSampler, (" << uv
             << ").xy);\n";
        if (node.normal_map) {
            code << "    float4 " << out_var << " = float4(tex" << node.id << ".xyz * 2.0 - 1.0, tex" << node.id
                 << ".a);\n";
        } else {
            code << "    float4 " << out_var << " = tex" << node.id << ";\n";
        }
        if (out_code) *out_code = code.str();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::TexturePath; }
    bool isTextureSample() const override { return true; }
};

class BinaryOpNodeClass : public MaterialNodeClass {
public:
    int inputCount() const override { return 2; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override { node.type = typeKey(); }
    virtual const char* opSymbol() const = 0;
    virtual const char* defaultB() const { return "float4(0.0, 0.0, 0.0, 0.0)"; }
    virtual bool divideSafe() const { return false; }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string a = inputExpr(ctx, node, 0, "float4(0.0, 0.0, 0.0, 0.0)");
        const std::string b = inputExpr(ctx, node, 1, defaultB());
        if (divideSafe()) {
            if (out_code) {
                *out_code = "    float4 " + out_var + " = " + a + " / max(" + b +
                            ", float4(1e-6, 1e-6, 1e-6, 1e-6));\n";
            }
        } else if (out_code) {
            *out_code = "    float4 " + out_var + " = " + a + opSymbol() + b + ";\n";
        }
        return true;
    }
};

class AddNodeClass : public BinaryOpNodeClass {
public:
    const char* typeKey() const override { return "add"; }
    const char* opSymbol() const override { return " + "; }
};

class SubtractNodeClass : public BinaryOpNodeClass {
public:
    const char* typeKey() const override { return "subtract"; }
    const char* opSymbol() const override { return " - "; }
};

class MultiplyNodeClass : public BinaryOpNodeClass {
public:
    const char* typeKey() const override { return "multiply"; }
    const char* opSymbol() const override { return " * "; }
    const char* defaultB() const override { return "float4(1.0, 1.0, 1.0, 1.0)"; }
};

class DivideNodeClass : public BinaryOpNodeClass {
public:
    const char* typeKey() const override { return "divide"; }
    const char* opSymbol() const override { return " / "; }
    const char* defaultB() const override { return "float4(1.0, 1.0, 1.0, 1.0)"; }
    bool divideSafe() const override { return true; }
};

class LerpNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "lerp"; }
    int inputCount() const override { return 3; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override { node.type = typeKey(); }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string a = inputExpr(ctx, node, 0, "float4(0.0, 0.0, 0.0, 1.0)");
        const std::string b = inputExpr(ctx, node, 1, "float4(1.0, 1.0, 1.0, 1.0)");
        const std::string t = inputExpr(ctx, node, 2, "float4(0.5, 0.5, 0.5, 0.5)");
        if (out_code) *out_code = "    float4 " + out_var + " = lerp(" + a + ", " + b + ", (" + t + ").x);\n";
        return true;
    }
};

class ClampNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "clamp"; }
    int inputCount() const override { return 1; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.value = Vec4(0.0f, 1.0f, 0.0f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string a = inputExpr(ctx, node, 0, "float4(0.0, 0.0, 0.0, 0.0)");
        const float lo = node.value.x;
        const float hi = std::max(node.value.x, node.value.y);
        if (out_code) {
            *out_code = "    float4 " + out_var + " = clamp(" + a + ", " + vec4Text(Vec4(lo, lo, lo, lo)) + ", " +
                        vec4Text(Vec4(hi, hi, hi, hi)) + ");\n";
        }
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::ClampRange; }
};

class ChannelNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "channel"; }
    int inputCount() const override { return 1; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.channel = 0.0f;
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string a = inputExpr(ctx, node, 0, "float4(0.0, 0.0, 0.0, 0.0)");
        static const char* comps[] = {".x", ".y", ".z", ".w"};
        const int channel = std::clamp(static_cast<int>(std::lround(node.channel)), 0, 3);
        if (out_code) *out_code = "    float4 " + out_var + " = (" + a + ")" + comps[channel] + ".xxxx;\n";
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::ChannelIndex; }
};

const char* worldCoordFallback(const MaterialNodeEmitContext& ctx) {
    return ctx.shadow ? "float4(0.0, 0.0, 0.0, 1.0)" : "float4(i.wpos, 1.0)";
}

class WorldPositionNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "world_position"; }
    int inputCount() const override { return 0; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override { node.type = typeKey(); }
    bool emitHlsl(const MaterialNode&, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        if (out_code) *out_code = std::string("    float4 ") + out_var + " = " + worldCoordFallback(ctx) + ";\n";
        return true;
    }
};

class NormalWorldNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "normal_ws"; }
    int inputCount() const override { return 0; }
    int outputCount() const override { return 1; }
    void applyDefaults(MaterialNode& node) const override { node.type = typeKey(); }
    bool emitHlsl(const MaterialNode&, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        if (out_code) {
            *out_code = std::string("    float4 ") + out_var + " = " +
                        (ctx.shadow ? "float4(0.0, 1.0, 0.0, 0.0)"
                                    : "float4(dot(i.nrm, i.nrm) > 0.0 ? normalize(i.nrm) : float3(0.0, 1.0, 0.0), 0.0)") +
                        ";\n";
        }
        return true;
    }
};

class ValueNoiseNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "value_noise"; }
    int inputCount() const override { return 1; }
    int outputCount() const override { return 1; }
    std::string inputLabel(int pin) const override { return pin == 0 ? "Coord" : std::string(); }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.name = "noise";
        node.value = Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string fallback = worldCoordFallback(ctx);
        const std::string coord = inputExpr(ctx, node, 0, fallback.c_str());
        const float scale = std::fabs(node.value.x) > 1e-5f ? node.value.x : 1.0f;
        std::ostringstream code;
        code << "    float n" << node.id << " = CecValueNoise3((" << coord << ").xyz * " << floatText(scale) << ");\n";
        code << "    float4 " << out_var << " = float4(n" << node.id << ", n" << node.id << ", n" << node.id << ", 1.0);\n";
        if (out_code) *out_code = code.str();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::Float; }
};

class FbmNoiseNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "fbm_noise"; }
    int inputCount() const override { return 1; }
    int outputCount() const override { return 1; }
    std::string inputLabel(int pin) const override { return pin == 0 ? "Coord" : std::string(); }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.name = "fbm";
        node.value = Vec4(1.0f, 4.0f, 0.5f, 0.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string fallback = worldCoordFallback(ctx);
        const std::string coord = inputExpr(ctx, node, 0, fallback.c_str());
        const float scale = std::fabs(node.value.x) > 1e-5f ? node.value.x : 1.0f;
        const float octaves = std::clamp(node.value.y, 1.0f, 8.0f);
        const float roughness = std::clamp(node.value.z, 0.0f, 1.0f);
        const float seed = node.value.w;
        std::ostringstream code;
        code << "    float3 q" << node.id << " = (" << coord << ").xyz * " << floatText(scale) << " + CecSeedOffset("
             << floatText(seed) << ");\n";
        code << "    float n" << node.id << " = CecFbm3(q" << node.id << ", " << floatText(octaves) << ", "
             << floatText(roughness) << ");\n";
        code << "    float4 " << out_var << " = float4(n" << node.id << ", n" << node.id << ", n" << node.id << ", 1.0);\n";
        if (out_code) *out_code = code.str();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::Vector4; }
};

class WorleyNoiseNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "worley_noise"; }
    int inputCount() const override { return 1; }
    int outputCount() const override { return 1; }
    std::string inputLabel(int pin) const override { return pin == 0 ? "Coord" : std::string(); }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.name = "worley";
        node.value = Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string fallback = worldCoordFallback(ctx);
        const std::string coord = inputExpr(ctx, node, 0, fallback.c_str());
        const float scale = std::fabs(node.value.x) > 1e-5f ? node.value.x : 1.0f;
        const std::string id = std::to_string(node.id);
        std::ostringstream code;
        code << "    float3 wq" << id << " = (" << coord << ").xyz * " << floatText(scale) << ";\n";
        code << "    float2 w" << id << " = CecWorley3(wq" << id << ");\n";
        code << "    float wcrack" << id << " = w" << id << ".y - w" << id << ".x;\n";
        if (!ctx.shadow) {
            // 裂纹宽度远小于细胞尺寸；当细胞在屏幕上不足几个像素时，按屏幕覆盖宽度平滑淡出裂纹，避免远处采样成黑色噪点。
            code << "    float wfoot" << id << " = max(max(fwidth(wq" << id
                 << ".x), fwidth(wq" << id << ".y)), fwidth(wq" << id << ".z));\n";
            code << "    float wfade" << id << " = 1.0 - smoothstep(0.06, 0.20, wfoot" << id << ");\n";
            code << "    wcrack" << id << " = lerp(1.0, wcrack" << id << ", wfade" << id << ");\n";
        }
        code << "    float4 " << out_var << " = float4(w" << id << ".x, w" << id << ".y, wcrack" << id
             << ", 1.0);\n";
        if (out_code) *out_code = code.str();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::Float; }
};

class SmoothStepNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "smoothstep"; }
    int inputCount() const override { return 1; }
    int outputCount() const override { return 1; }
    std::string inputLabel(int pin) const override { return pin == 0 ? "Value" : std::string(); }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.name = "smoothstep";
        node.value = Vec4(0.0f, 1.0f, 0.0f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string value = inputExpr(ctx, node, 0, "float4(0.5, 0.5, 0.5, 1.0)");
        const float lo = node.value.x;
        const float hi = node.value.y;
        std::ostringstream code;
        code << "    float s" << node.id << " = CecSmoothStep(" << floatText(lo) << ", " << floatText(hi) << ", ("
             << value << ").x);\n";
        code << "    float4 " << out_var << " = float4(s" << node.id << ", s" << node.id << ", s" << node.id << ", 1.0);\n";
        if (out_code) *out_code = code.str();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::ClampRange; }
};

// 三段输入的平滑阶跃：Edge 0 / Edge 1 均可由参数节点驱动，适合雪线、陡峭度等可配置阈值。
class SmoothStepRangeNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "smoothstep_range"; }
    int inputCount() const override { return 3; }
    int outputCount() const override { return 1; }
    std::string inputLabel(int pin) const override {
        if (pin == 0) return "Value";
        if (pin == 1) return "Edge 0";
        if (pin == 2) return "Edge 1";
        return std::string();
    }
    void applyDefaults(MaterialNode& node) const override { node.type = typeKey(); }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string value = inputExpr(ctx, node, 0, "float4(0.5, 0.5, 0.5, 1.0)");
        const std::string edge0 = inputExpr(ctx, node, 1, "float4(0.0, 0.0, 0.0, 1.0)");
        const std::string edge1 = inputExpr(ctx, node, 2, "float4(1.0, 1.0, 1.0, 1.0)");
        std::ostringstream code;
        code << "    float s" << node.id << " = CecSmoothStep((" << edge0 << ").x, (" << edge1 << ").x, ("
             << value << ").x);\n";
        code << "    float4 " << out_var << " = float4(s" << node.id << ", s" << node.id << ", s" << node.id
             << ", 1.0);\n";
        if (out_code) *out_code = code.str();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::None; }
};

class BumpNormalNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "bump_normal"; }
    int inputCount() const override { return 2; }
    int outputCount() const override { return 1; }
    std::string inputLabel(int pin) const override {
        if (pin == 0) return "Height";
        if (pin == 1) return "Strength";
        return std::string();
    }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.name = "bump";
        node.value = Vec4(0.02f, 0.02f, 0.02f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        if (ctx.shadow) {
            if (out_code) *out_code = "    float4 " + out_var + " = float4(0.0, 0.0, 1.0, 0.0);\n";
            return true;
        }
        const std::string height = inputExpr(ctx, node, 0, "float4(0.5, 0.5, 0.5, 1.0)");
        const std::string strength_fallback = vec4Text(Vec4(node.value.x, node.value.x, node.value.x, node.value.x));
        const std::string strength = inputExpr(ctx, node, 1, strength_fallback.c_str());
        const std::string id = std::to_string(node.id);
        std::ostringstream code;
        code << "    float3 bumpN" << id << " = dot(i.nrm, i.nrm) > 0.0 ? normalize(i.nrm) : float3(0.0, 1.0, 0.0);\n";
        code << "    float bumpH" << id << " = (" << height << ").x * (" << strength << ").x;\n";
        code << "    float3 bumpDx" << id << " = ddx(i.wpos);\n";
        code << "    float3 bumpDy" << id << " = ddy(i.wpos);\n";
        code << "    float bumpDhx" << id << " = ddx(bumpH" << id << ");\n";
        code << "    float bumpDhy" << id << " = ddy(bumpH" << id << ");\n";
        code << "    float3 bumpR1" << id << " = cross(bumpDy" << id << ", bumpN" << id << ");\n";
        code << "    float3 bumpR2" << id << " = cross(bumpN" << id << ", bumpDx" << id << ");\n";
        code << "    float bumpDet" << id << " = dot(bumpDx" << id << ", bumpR1" << id << ");\n";
        code << "    float3 bumpGrad" << id << " = sign(bumpDet" << id << ") * (bumpDhx" << id << " * bumpR1" << id
             << " + bumpDhy" << id << " * bumpR2" << id << ");\n";
        code << "    float3 bumpWorld" << id << " = abs(bumpDet" << id << ") > 1e-12 ? normalize(abs(bumpDet" << id
             << ") * bumpN" << id << " - bumpGrad" << id << ") : bumpN" << id << ";\n";
        code << "    float3 bumpT" << id << " = i.tangent.xyz - bumpN" << id << " * dot(i.tangent.xyz, bumpN" << id
             << ");\n";
        code << "    float bumpT2" << id << " = dot(bumpT" << id << ", bumpT" << id << ");\n";
        code << "    float3 bumpLocal" << id << " = float3(0.0, 0.0, 1.0);\n";
        code << "    if (bumpT2" << id << " > 1e-6 && i.tangent.w != 0.0)\n    {\n";
        code << "        bumpT" << id << " *= rsqrt(bumpT2" << id << ");\n";
        code << "        float3 bumpB" << id << " = cross(bumpN" << id << ", bumpT" << id << ") * i.tangent.w;\n";
        code << "        bumpLocal" << id << " = normalize(float3(dot(bumpWorld" << id << ", bumpT" << id << "), dot(bumpWorld"
             << id << ", bumpB" << id << "), dot(bumpWorld" << id << ", bumpN" << id << ")));\n";
        code << "    }\n";
        code << "    float4 " << out_var << " = float4(bumpLocal" << id << ", 0.0);\n";
        if (out_code) *out_code = code.str();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::Float; }
};

class UvTransformNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "uv_transform"; }
    int inputCount() const override { return 4; }
    int outputCount() const override { return 1; }
    std::string inputLabel(int pin) const override {
        if (pin == 0) return "UV";
        if (pin == 1) return "Scale";
        if (pin == 2) return "Offset X";
        if (pin == 3) return "Offset Y";
        return std::string();
    }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.name = "uv_transform";
        node.value = Vec4(1.0f, 0.0f, 0.0f, 0.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string uv_fallback = "float4(" + ctx.uv_expr + ", 0.0, 1.0)";
        const std::string coord = inputExpr(ctx, node, 0, uv_fallback.c_str());
        const std::string scale = inputExpr(ctx, node, 1, "float4(1.0, 1.0, 1.0, 1.0)");
        const std::string offset_x = inputExpr(ctx, node, 2, "float4(0.0, 0.0, 0.0, 0.0)");
        const std::string offset_y = inputExpr(ctx, node, 3, "float4(0.0, 0.0, 0.0, 0.0)");
        const std::string id = std::to_string(node.id);
        std::ostringstream code;
        code << "    float2 uvT" << id << " = ((" << coord << ").xy - 0.5) * (" << scale << ").x + 0.5 + float2(("
             << offset_x << ").x, (" << offset_y << ").x);\n";
        code << "    float4 " << out_var << " = float4(uvT" << id << ", 0.0, 1.0);\n";
        if (out_code) *out_code = code.str();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::None; }
};

class WoodRingsNodeClass : public MaterialNodeClass {
public:
    const char* typeKey() const override { return "wood_rings"; }
    int inputCount() const override { return 3; }
    int outputCount() const override { return 1; }
    std::string inputLabel(int pin) const override {
        if (pin == 0) return "UV";
        if (pin == 1) return "Density";
        if (pin == 2) return "Warp";
        return std::string();
    }
    void applyDefaults(MaterialNode& node) const override {
        node.type = typeKey();
        node.name = "wood_rings";
        node.value = Vec4(14.0f, 14.0f, 14.0f, 1.0f);
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string*) const override {
        const std::string uv_fallback = "float4(" + ctx.uv_expr + ", 0.0, 1.0)";
        const std::string coord = inputExpr(ctx, node, 0, uv_fallback.c_str());
        const float fallback_density = std::fabs(node.value.x) > 1e-4f ? node.value.x : 14.0f;
        const std::string density_fallback =
            vec4Text(Vec4(fallback_density, fallback_density, fallback_density, fallback_density));
        const std::string density = inputExpr(ctx, node, 1, density_fallback.c_str());
        const std::string warp = inputExpr(ctx, node, 2, "float4(1.0, 1.0, 1.0, 1.0)");
        const std::string id = std::to_string(node.id);
        std::ostringstream code;
        code << "    float2 wp" << id << " = (" << coord << ").xy;\n";
        code << "    float wden" << id << " = max(abs((" << density << ").x), 0.01);\n";
        code << "    float wwarpAmt" << id << " = max(abs((" << warp << ").x), 0.0);\n";
        code << "    float wwarp" << id << " = CecFbm3(float3(wp" << id << ".x * 1.1, wp" << id
             << ".y * 1.7, 3.1), 3.0, 0.5);\n";
        code << "    float wwarp2" << id << " = CecFbm3(float3(wp" << id << ".x * 3.2, wp" << id
             << ".y * 4.5, 8.4), 2.0, 0.5);\n";
        // 年轮中心放在木板外侧，形成沿木纹方向延伸的轻微弧形条纹。
        code << "    float2 wc" << id << " = float2((wp" << id << ".x - 0.5) * 0.55 + (wwarp" << id
             << " - 0.5) * 0.14 * wwarpAmt" << id << ", wp" << id << ".y + 1.6 + (wwarp" << id
             << " - 0.5) * 0.34 * wwarpAmt" << id << ");\n";
        code << "    float wrad" << id << " = length(wc" << id << ");\n";
        code << "    float wring" << id << " = wrad" << id << " * wden" << id << " + (wwarp" << id
             << " - 0.5) * 0.42 * wwarpAmt" << id << " + (wwarp2" << id << " - 0.5) * 0.14 * wwarpAmt" << id
             << ";\n";
        code << "    float wt" << id << " = frac(wring" << id << ");\n";
        // 每个年轮周期内：宽浅色早材 → 深色晚材带 → 快速过渡回下一轮。
        code << "    float wlate" << id << " = smoothstep(0.42, 0.80, wt" << id << ") * (1.0 - smoothstep(0.90, 1.0, wt"
             << id << "));\n";
        // 沿木纹方向的细纤维与整体色差。
        code << "    float wgrain" << id << " = CecFbm3(float3(wp" << id << ".x * 1.8, wp" << id
             << ".y * 36.0 + (wwarp" << id << " - 0.5) * 1.5 * wwarpAmt" << id << ", 17.0), 3.0, 0.55);\n";
        code << "    wgrain" << id << " = saturate((wgrain" << id << " - 0.5) * 1.6 + 0.5);\n";
        code << "    float wtone" << id << " = CecFbm3(float3(wp" << id << ".x * 1.5, wp" << id
             << ".y * 2.2, 23.0), 3.0, 0.55);\n";
        // 不同年轮的深浅与宽度有自然差异，避免完全均匀的规则条纹。
        code << "    wlate" << id << " = wlate" << id << " * lerp(0.60, 1.0, wtone" << id << ");\n";
        if (!ctx.shadow) {
            // 年轮与纤维纹理在远处低于像素尺度时平滑淡出，避免高频走样。
            code << "    float wringFoot" << id << " = fwidth(wring" << id << ");\n";
            code << "    float wringFade" << id << " = 1.0 - smoothstep(0.30, 0.85, wringFoot" << id << ");\n";
            code << "    wlate" << id << " = lerp(0.22, wlate" << id << ", wringFade" << id << ");\n";
            code << "    float wgrainFoot" << id << " = max(fwidth(wp" << id << ".x * 1.8), fwidth(wp" << id
                 << ".y * 36.0));\n";
            code << "    float wgrainFade" << id << " = 1.0 - smoothstep(0.30, 0.85, wgrainFoot" << id << ");\n";
            code << "    wgrain" << id << " = lerp(0.5, wgrain" << id << ", wgrainFade" << id << ");\n";
        }
        code << "    float4 " << out_var << " = float4(saturate(wlate" << id << "), saturate(wgrain" << id
             << "), saturate(wtone" << id << "), 1.0);\n";
        if (out_code) *out_code = code.str();
        return true;
    }
    MaterialNodePropertyKind propertyKind() const override { return MaterialNodePropertyKind::Float; }
};

struct RegistryEntry {
    MaterialNodeClassInfo info;
    MaterialNodeClassPtr node_class;
};

std::map<std::string, RegistryEntry>& table() {
    static std::map<std::string, RegistryEntry> entries;
    return entries;
}

MaterialNodeClassPtr builtinNodeClass(const std::string& key) {
    if (key == "output") return std::make_shared<OutputNodeClass>();
    if (key == "const_color") return std::make_shared<ConstantColorNodeClass>();
    if (key == "param_color") return std::make_shared<ParamColorNodeClass>();
    if (key == "const_float") return std::make_shared<ConstantFloatNodeClass>();
    if (key == "param_float") return std::make_shared<ParamFloatNodeClass>();
    if (key == "texcoord") return std::make_shared<TexCoordNodeClass>();
    if (key == "vertex_color") return std::make_shared<VertexColorNodeClass>();
    if (key == "actor_color") return std::make_shared<ActorColorNodeClass>();
    if (key == "texture_sample") return std::make_shared<TextureSampleNodeClass>();
    if (key == "add") return std::make_shared<AddNodeClass>();
    if (key == "subtract") return std::make_shared<SubtractNodeClass>();
    if (key == "multiply") return std::make_shared<MultiplyNodeClass>();
    if (key == "divide") return std::make_shared<DivideNodeClass>();
    if (key == "lerp") return std::make_shared<LerpNodeClass>();
    if (key == "clamp") return std::make_shared<ClampNodeClass>();
    if (key == "channel") return std::make_shared<ChannelNodeClass>();
    if (key == "world_position") return std::make_shared<WorldPositionNodeClass>();
    if (key == "normal_ws") return std::make_shared<NormalWorldNodeClass>();
    if (key == "value_noise") return std::make_shared<ValueNoiseNodeClass>();
    if (key == "fbm_noise") return std::make_shared<FbmNoiseNodeClass>();
    if (key == "worley_noise") return std::make_shared<WorleyNoiseNodeClass>();
    if (key == "smoothstep") return std::make_shared<SmoothStepNodeClass>();
    if (key == "smoothstep_range") return std::make_shared<SmoothStepRangeNodeClass>();
    if (key == "bump_normal") return std::make_shared<BumpNormalNodeClass>();
    if (key == "uv_transform") return std::make_shared<UvTransformNodeClass>();
    if (key == "wood_rings") return std::make_shared<WoodRingsNodeClass>();
    return nullptr;
}

void registerBuiltin(const char* key, const char* display_name, const char* base_key) {
    RegistryEntry entry;
    entry.info.type_key = key;
    entry.info.display_name = display_name;
    entry.info.source = MaterialNodeClassSource::EngineCpp;
    entry.info.base_type_key = base_key ? base_key : "material_node";
    entry.node_class = builtinNodeClass(key);
    table()[entry.info.type_key] = std::move(entry);
}

void ensureBuiltins() {
    if (table().count("output")) return;
    registerBuiltin("output", "Material Output", "material_node");
    registerBuiltin("const_color", "Const Color", "material_node");
    registerBuiltin("const_float", "Const Float", "material_node");
    registerBuiltin("texcoord", "TexCoord", "material_node");
    registerBuiltin("vertex_color", "Vertex Color", "material_node");
    registerBuiltin("actor_color", "Actor Color", "material_node");
    registerBuiltin("texture_sample", "Texture Sample", "material_node");
    registerBuiltin("add", "Add", "material_node");
    registerBuiltin("subtract", "Subtract", "material_node");
    registerBuiltin("multiply", "Multiply", "material_node");
    registerBuiltin("divide", "Divide", "material_node");
    registerBuiltin("lerp", "Lerp", "material_node");
    registerBuiltin("clamp", "Clamp", "material_node");
    registerBuiltin("channel", "Channel", "material_node");
    registerBuiltin("world_position", "World Position", "material_node");
    registerBuiltin("normal_ws", "Normal", "material_node");
    registerBuiltin("value_noise", "Noise", "material_node");
    registerBuiltin("fbm_noise", "FBM Noise", "material_node");
    registerBuiltin("worley_noise", "Worley Noise", "material_node");
    registerBuiltin("smoothstep", "Smoothstep", "material_node");
    registerBuiltin("smoothstep_range", "Smoothstep (Edges)", "material_node");
    registerBuiltin("bump_normal", "Bump Normal", "material_node");
    registerBuiltin("uv_transform", "UV Transform", "material_node");
    registerBuiltin("wood_rings", "Wood Rings", "material_node");
    registerBuiltin("param_color", "Color Parameter", "const_color");
    registerBuiltin("param_float", "Float Parameter", "const_float");
}

// 自定义衍生节点类：持有父类节点类实例，未覆盖的行为/端口/属性继承父类。
class DerivedMaterialNodeClass : public MaterialNodeClass {
public:
    DerivedMaterialNodeClass(std::string type_key, MaterialNodeClassPtr base, MaterialNodeClassOverrides overrides)
        : type_key_(std::move(type_key)), base_(std::move(base)), overrides_(std::move(overrides)) {}

    const char* typeKey() const override { return type_key_.c_str(); }
    int inputCount() const override {
        if (overrides_.input_count >= 0) return overrides_.input_count;
        return base_ ? base_->inputCount() : 0;
    }
    int outputCount() const override {
        if (overrides_.output_count >= 0) return overrides_.output_count;
        return base_ ? base_->outputCount() : 0;
    }
    std::string inputLabel(int pin) const override {
        if (pin >= 0 && pin < static_cast<int>(overrides_.input_labels.size()) && !overrides_.input_labels[pin].empty()) {
            return overrides_.input_labels[static_cast<size_t>(pin)];
        }
        return base_ ? base_->inputLabel(pin) : std::string();
    }
    std::string outputLabel(int pin) const override {
        if (pin >= 0 && pin < static_cast<int>(overrides_.output_labels.size()) &&
            !overrides_.output_labels[static_cast<size_t>(pin)].empty()) {
            return overrides_.output_labels[static_cast<size_t>(pin)];
        }
        return base_ ? base_->outputLabel(pin) : std::string();
    }
    void applyDefaults(MaterialNode& node) const override {
        if (base_) base_->applyDefaults(node);
        node.type = type_key_;
        if (overrides_.has_default_value) node.value = overrides_.default_value;
        if (!overrides_.default_name.empty()) node.name = overrides_.default_name;
    }
    bool emitHlsl(const MaterialNode& node, const MaterialNodeEmitContext& ctx, const std::string& out_var,
                  std::string* out_code, std::string* error) const override {
        if (!overrides_.hlsl.empty()) {
            return emitTemplateHlsl(overrides_.hlsl, node, ctx, out_var, out_code, error);
        }
        if (base_) return base_->emitHlsl(node, ctx, out_var, out_code, error);
        if (error) *error = "custom material node class " + type_key_ + " has no HLSL implementation";
        return false;
    }
    MaterialNodePropertyKind propertyKind() const override {
        if (overrides_.property_kind != MaterialNodePropertyKind::Inherit) return overrides_.property_kind;
        return base_ ? base_->propertyKind() : MaterialNodePropertyKind::None;
    }
    bool isParameter() const override {
        if (overrides_.is_parameter >= 0) return overrides_.is_parameter != 0;
        return base_ ? base_->isParameter() : false;
    }
    bool isTextureSample() const override {
        if (overrides_.is_texture >= 0) return overrides_.is_texture != 0;
        return base_ ? base_->isTextureSample() : false;
    }
    bool isOutput() const override { return base_ ? base_->isOutput() : false; }

private:
    bool emitTemplateHlsl(const std::string& templ, const MaterialNode& node, const MaterialNodeEmitContext& ctx,
                          const std::string& out_var, std::string* out_code, std::string* error) const {
        const bool has_out_placeholder = templ.find("{out}") != std::string::npos;
        std::string text;
        text.reserve(templ.size() + 32);
        for (size_t i = 0; i < templ.size();) {
            if (templ[i] != '{') {
                text.push_back(templ[i++]);
                continue;
            }
            const size_t end = templ.find('}', i + 1);
            if (end == std::string::npos) {
                text.push_back(templ[i++]);
                continue;
            }
            const std::string token = templ.substr(i + 1, end - i - 1);
            bool replaced = false;
            std::string value;
            if (token == "out") {
                value = out_var;
                replaced = true;
            } else if (token == "uv") {
                value = ctx.uv_expr;
                replaced = true;
            } else if (token == "channel") {
                value = std::to_string(std::clamp(static_cast<int>(std::lround(node.channel)), 0, 3));
                replaced = true;
            } else if (token == "value.x" || token == "value.y" || token == "value.z" || token == "value.w") {
                const char c = token.back();
                const float v = c == 'x' ? node.value.x : c == 'y' ? node.value.y : c == 'z' ? node.value.z : node.value.w;
                value = floatText(v);
                replaced = true;
            } else if (token == "tex") {
                const int index = ctx.texture_index ? ctx.texture_index(node.id) : 0;
                const int slot = std::clamp(index, 0, kMaxMaterialTextures - 1);
                const std::string fallback = "float4(" + ctx.uv_expr + ", 0.0, 1.0)";
                value = "g_matTex" + std::to_string(slot) + ".Sample(g_materialSampler, (" +
                        inputExpr(ctx, node, 0, fallback.c_str()) + ").xy)";
                replaced = true;
            } else if (token.rfind("in", 0) == 0 && token.size() >= 3 && std::isdigit(static_cast<unsigned char>(token[2]))) {
                size_t digit_end = 2;
                while (digit_end < token.size() && std::isdigit(static_cast<unsigned char>(token[digit_end]))) ++digit_end;
                const int pin = std::atoi(token.substr(2, digit_end - 2).c_str());
                std::string fallback = "float4(0.0, 0.0, 0.0, 1.0)";
                if (digit_end < token.size() && token[digit_end] == ':') fallback = token.substr(digit_end + 1);
                value = inputExpr(ctx, node, pin, fallback.c_str());
                replaced = true;
            }
            if (replaced) {
                text += value;
            } else {
                text += templ.substr(i, end - i + 1);
            }
            i = end + 1;
        }
        if (text.empty()) {
            if (error) *error = "material node class " + type_key_ + " produced empty HLSL";
            return false;
        }
        if (out_code) {
            if (has_out_placeholder) {
                *out_code = "    " + text + "\n";
            } else {
                *out_code = "    float4 " + out_var + " = (" + text + ");\n";
            }
        }
        return true;
    }

    std::string type_key_;
    MaterialNodeClassPtr base_;
    MaterialNodeClassOverrides overrides_;
};

int registerCustomNodeClass(const std::string& type_key, const std::string& display_name,
                            const std::string& base_type_key, const MaterialNodeClassInfo& base_info_template,
                            const MaterialNodeClassOverrides& overrides) {
    ensureBuiltins();
    if (type_key.empty()) return -1;
    auto existing = table().find(type_key);
    if (existing != table().end() &&
        (existing->second.info.source == MaterialNodeClassSource::EngineCpp ||
         existing->second.info.source == MaterialNodeClassSource::EditorCpp)) {
        return -1;
    }
    const bool root = base_type_key.empty() || base_type_key == "material_node";
    MaterialNodeClassPtr base;
    if (!root) {
        auto base_it = table().find(base_type_key);
        if (base_it == table().end() || !base_it->second.node_class) return -2;
        base = base_it->second.node_class;
    }
    MaterialNodeClassInfo info = base_info_template;
    info.type_key = type_key;
    info.display_name = display_name.empty() ? type_key : display_name;
    info.base_type_key = root ? "material_node" : base_type_key;
    MaterialNodeClassPtr node_class =
        std::make_shared<DerivedMaterialNodeClass>(type_key, base, overrides);
    table()[type_key] = RegistryEntry{info, node_class};
    return 0;
}

// ---- 脚本材质节点类解析 --------------------------------------------------------

std::string trimText(const std::string& text) {
    size_t first = 0;
    while (first < text.size() && std::isspace(static_cast<unsigned char>(text[first]))) ++first;
    size_t last = text.size();
    while (last > first && std::isspace(static_cast<unsigned char>(text[last - 1]))) --last;
    return text.substr(first, last - first);
}

std::string stripComment(const std::string& line) {
    bool quoted = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"' && (i == 0 || line[i - 1] != '\\')) quoted = !quoted;
        if (!quoted && c == '/' && i + 1 < line.size() && line[i + 1] == '/') return line.substr(0, i);
        if (!quoted && c == '#') return line.substr(0, i);
    }
    return line;
}

std::string parseQuotedOrRaw(const std::string& value) {
    std::string text = trimText(value);
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        std::string out;
        for (size_t i = 1; i + 1 < text.size(); ++i) {
            if (text[i] == '\\' && i + 2 < text.size()) {
                const char next = text[++i];
                if (next == 'n') out.push_back('\n');
                else if (next == 't') out.push_back('\t');
                else out.push_back(next);
            } else {
                out.push_back(text[i]);
            }
        }
        return out;
    }
    return text;
}

MaterialNodePropertyKind parsePropertyKind(const std::string& raw, int* explicit_value) {
    *explicit_value = 1;
    std::string text = raw;
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (text == "none" || text == "0") return MaterialNodePropertyKind::None;
    if (text == "float" || text == "1") return MaterialNodePropertyKind::Float;
    if (text == "color" || text == "2") return MaterialNodePropertyKind::Color;
    if (text == "clamp" || text == "3") return MaterialNodePropertyKind::ClampRange;
    if (text == "channel" || text == "4") return MaterialNodePropertyKind::ChannelIndex;
    if (text == "texture" || text == "5") return MaterialNodePropertyKind::TexturePath;
    if (text == "vector4" || text == "6") return MaterialNodePropertyKind::Vector4;
    *explicit_value = 0;
    return MaterialNodePropertyKind::Inherit;
}

struct ScriptMaterialNodeDef {
    std::string class_name;
    std::string base_name;
    std::string type_key;
    std::string display_name;
    std::string source_path;
    MaterialNodeClassOverrides overrides;
};

bool parseScriptMaterialNodeFile(const std::filesystem::path& file, ScriptMaterialNodeDef* out, std::string* error) {
    std::ifstream in(file, std::ios::binary);
    if (!in.is_open()) {
        if (error) *error = "cannot open script file: " + file.u8string();
        return false;
    }
    ScriptMaterialNodeDef def;
    def.source_path = file.u8string();
    bool in_matnode = false;
    bool found_class = false;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string clean = trimText(stripComment(line));
        if (clean.empty()) continue;
        if (!in_matnode) {
            std::istringstream row(clean);
            std::string key;
            row >> key;
            if (key == "class") {
                std::string name;
                row >> name;
                if (name.empty()) continue;
                def.class_name = name;
                found_class = true;
                std::string colon;
                if (row >> colon) {
                    if (colon == ":") {
                        std::string base;
                        row >> base;
                        def.base_name = base;
                    }
                }
            } else if (key == "pdmatnode") {
                in_matnode = clean.find('{') != std::string::npos && clean.find('}') == std::string::npos;
            }
            continue;
        }
        if (clean == "}" || clean == "};") {
            in_matnode = false;
            continue;
        }
        const size_t eq = clean.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trimText(clean.substr(0, eq));
        const std::string value = trimText(clean.substr(eq + 1));
        if (key == "display_name") {
            def.display_name = parseQuotedOrRaw(value);
        } else if (key == "hlsl") {
            def.overrides.hlsl = parseQuotedOrRaw(value);
        } else if (key == "default_name") {
            def.overrides.default_name = parseQuotedOrRaw(value);
        } else if (key == "default_value") {
            std::istringstream nums(value);
            float values[4] = {1.0f, 1.0f, 1.0f, 1.0f};
            int count = 0;
            while (count < 4 && (nums >> values[count])) ++count;
            if (count == 1) {
                values[1] = values[2] = values[3] = values[0];
            } else if (count >= 3) {
                if (count == 3) values[3] = 1.0f;
            }
            if (count > 0) {
                def.overrides.has_default_value = 1;
                def.overrides.default_value = Vec4(values[0], values[1], values[2], values[3]);
            }
        } else if (key == "input_count") {
            def.overrides.input_count = std::atoi(value.c_str());
        } else if (key == "output_count") {
            def.overrides.output_count = std::atoi(value.c_str());
        } else if (key == "is_parameter") {
            def.overrides.is_parameter = std::atoi(value.c_str());
        } else if (key == "is_texture") {
            def.overrides.is_texture = std::atoi(value.c_str());
        } else if (key == "property_kind") {
            int parsed = 0;
            const MaterialNodePropertyKind kind = parsePropertyKind(value, &parsed);
            if (parsed) def.overrides.property_kind = kind;
        } else if (key == "input_labels" || key == "output_labels") {
            std::vector<std::string>& labels =
                key == "input_labels" ? def.overrides.input_labels : def.overrides.output_labels;
            std::string text = value;
            for (char& c : text) {
                if (c == ',') c = ' ';
            }
            std::istringstream parts(text);
            std::string part;
            while (parts >> part) labels.push_back(parseQuotedOrRaw(part));
        }
        if (clean.find('}') != std::string::npos && clean.find('{') == std::string::npos) in_matnode = false;
    }
    if (!found_class) {
        if (error) *error = "material node script missing class declaration: " + file.u8string();
        return false;
    }
    def.type_key = "script:" + def.class_name;
    if (def.display_name.empty()) def.display_name = def.class_name;
    *out = std::move(def);
    return true;
}

}  // namespace detail_material_nodeclass
using namespace detail_material_nodeclass;

void ensureBuiltinMaterialNodeClasses() { ensureBuiltins(); }

void registerMaterialNodeClass(const MaterialNodeClassInfo& info, MaterialNodeClassPtr node_class) {
    ensureBuiltins();
    if (info.type_key.empty() || !node_class) return;
    RegistryEntry entry;
    entry.info = info;
    if (entry.info.display_name.empty()) entry.info.display_name = info.type_key;
    if (entry.info.base_type_key.empty()) entry.info.base_type_key = "material_node";
    entry.node_class = std::move(node_class);
    table()[entry.info.type_key] = std::move(entry);
}

const MaterialNodeClassInfo* findMaterialNodeClassInfo(const std::string& type_key) {
    ensureBuiltins();
    auto found = table().find(type_key);
    if (found == table().end()) return nullptr;
    return &found->second.info;
}

const MaterialNodeClass* findMaterialNodeClass(const std::string& type_key) {
    ensureBuiltins();
    auto found = table().find(type_key);
    if (found == table().end()) return nullptr;
    return found->second.node_class.get();
}

std::vector<MaterialNodeClassInfo> listMaterialNodeClasses() {
    ensureBuiltins();
    std::vector<MaterialNodeClassInfo> result;
    result.reserve(table().size());
    for (const auto& entry : table()) result.push_back(entry.second.info);
    return result;
}

bool isBuiltinMaterialNodeClass(const std::string& type_key) {
    ensureBuiltins();
    auto found = table().find(type_key);
    if (found == table().end()) return false;
    return found->second.info.source == MaterialNodeClassSource::EngineCpp ||
           found->second.info.source == MaterialNodeClassSource::EditorCpp;
}

bool materialNodeClassInheritsFrom(const std::string& type_key, const std::string& base_type_key) {
    ensureBuiltins();
    std::string current = type_key;
    std::set<std::string> visited;
    while (!current.empty() && current != "material_node" && visited.insert(current).second) {
        if (current == base_type_key) return true;
        auto found = table().find(current);
        if (found == table().end()) return false;
        current = found->second.info.base_type_key;
    }
    return false;
}

void removeMaterialNodeClassesBySource(MaterialNodeClassSource source) {
    ensureBuiltins();
    for (auto it = table().begin(); it != table().end();) {
        if (it->second.info.source == source &&
            it->second.info.source != MaterialNodeClassSource::EngineCpp &&
            it->second.info.source != MaterialNodeClassSource::EditorCpp) {
            it = table().erase(it);
        } else {
            ++it;
        }
    }
}

bool instantiateMaterialNodeClass(const std::string& type_key, MaterialNode* node) {
    if (!node) return false;
    const MaterialNodeClass* node_class = findMaterialNodeClass(type_key);
    if (!node_class) return false;
    MaterialNode fresh;
    fresh.id = node->id;
    fresh.x = node->x;
    fresh.y = node->y;
    fresh.type = type_key;
    node_class->applyDefaults(fresh);
    fresh.type = type_key;
    *node = std::move(fresh);
    return true;
}

int registerProjectMaterialNodeClass(const std::string& type_key, const std::string& display_name,
                                     const std::string& base_type_key,
                                     const MaterialNodeClassOverrides& overrides) {
    MaterialNodeClassInfo info;
    info.source = MaterialNodeClassSource::ProjectCpp;
    return registerCustomNodeClass(type_key, display_name, base_type_key, info, overrides);
}

int registerScriptMaterialNodeClass(const std::string& type_key, const std::string& display_name,
                                    const std::string& base_type_key, const std::string& source_path,
                                    const MaterialNodeClassOverrides& overrides) {
    MaterialNodeClassInfo info;
    info.source = MaterialNodeClassSource::PdScript;
    info.source_path = source_path;
    return registerCustomNodeClass(type_key, display_name, base_type_key, info, overrides);
}

std::string materialNodeDisplayName(const std::string& type_key) {
    const MaterialNodeClassInfo* info = findMaterialNodeClassInfo(type_key);
    return info ? info->display_name : type_key;
}

MaterialNodePropertyKind materialNodePropertyKind(const std::string& type_key) {
    const MaterialNodeClass* node_class = findMaterialNodeClass(type_key);
    return node_class ? node_class->propertyKind() : MaterialNodePropertyKind::None;
}

bool materialNodeIsParameter(const std::string& type_key) {
    const MaterialNodeClass* node_class = findMaterialNodeClass(type_key);
    return node_class && node_class->isParameter();
}

bool materialNodeIsTextureSample(const std::string& type_key) {
    const MaterialNodeClass* node_class = findMaterialNodeClass(type_key);
    return node_class && node_class->isTextureSample();
}

bool materialNodeIsOutput(const std::string& type_key) {
    const MaterialNodeClass* node_class = findMaterialNodeClass(type_key);
    return node_class && node_class->isOutput();
}

std::string materialNodeInputLabel(const std::string& type_key, int pin) {
    const MaterialNodeClass* node_class = findMaterialNodeClass(type_key);
    return node_class ? node_class->inputLabel(pin) : std::string();
}

bool loadMaterialNodeScripts(const std::string& script_dir_str, std::string* out_error) {
    ensureBuiltins();
    removeMaterialNodeClassesBySource(MaterialNodeClassSource::PdScript);
    namespace fs = std::filesystem;
    const fs::path script_dir = fs::u8path(script_dir_str);
    std::error_code ec;
    std::vector<fs::path> files;
    const fs::path node_dir = script_dir / "material_nodes";
    if (fs::is_directory(node_dir, ec)) {
        for (fs::recursive_directory_iterator it(node_dir, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code file_ec;
            if (it->is_regular_file(file_ec) && it->path().extension() == ".pdscript") files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    std::string first_error;
    std::map<std::string, ScriptMaterialNodeDef> pending;
    std::map<std::string, std::string> file_errors;
    for (const fs::path& file : files) {
        ScriptMaterialNodeDef def;
        std::string err;
        if (!parseScriptMaterialNodeFile(file, &def, &err)) {
            if (first_error.empty()) first_error = err;
            continue;
        }
        if (pending.count(def.class_name)) {
            if (first_error.empty()) first_error = "duplicate material node script class: " + def.class_name;
            continue;
        }
        pending[def.class_name] = std::move(def);
    }
    bool progress = true;
    while (progress && !pending.empty()) {
        progress = false;
        for (auto it = pending.begin(); it != pending.end();) {
            const ScriptMaterialNodeDef& def = it->second;
            std::string resolved_base = def.base_name;
            bool waiting = false;
            if (resolved_base.empty() || resolved_base == "MaterialNode" || resolved_base == "material_node") {
                resolved_base = "material_node";
            } else if (pending.count(resolved_base)) {
                waiting = true;
            } else if (table().count(resolved_base) == 0) {
                if (table().count("script:" + resolved_base) > 0) {
                    resolved_base = "script:" + resolved_base;
                } else {
                    if (first_error.empty()) {
                        first_error = "material node script class '" + def.class_name + "' has invalid base '" +
                                      def.base_name + "'";
                    }
                    ++it;
                    continue;
                }
            }
            if (waiting) {
                ++it;
                continue;
            }
            const int result =
                registerScriptMaterialNodeClass(def.type_key, def.display_name, resolved_base, def.source_path,
                                                def.overrides);
            if (result != 0) {
                if (first_error.empty()) {
                    first_error = "material node script class '" + def.class_name + "' registration failed (" +
                                  std::to_string(result) + ")";
                }
                ++it;
                continue;
            }
            it = pending.erase(it);
            progress = true;
        }
    }
    if (!pending.empty() && first_error.empty()) {
        first_error = "material node script class inheritance cycle or missing base: " + pending.begin()->first;
    }
    if (out_error) *out_error = first_error;
    return first_error.empty();
}

}  // namespace core
}  // namespace cec
