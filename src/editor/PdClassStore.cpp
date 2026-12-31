#include "editor/PdClassStore.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <map>
#include <memory>
#include <sstream>
#include <system_error>

#include "diagnostics/Log.h"
#include "physics/PhysicsTypes.h"
#include "scene/ActorClasses.h"
#include "scene/ColliderComponent.h"
#include "scene/SoundSourceComponent.h"
#include "scene/StaticMeshComponent.h"
#include "scene/World.h"
#include "script/ScriptInterpreter.h"

namespace cec {
namespace editor {

namespace detail_pdclass {

std::string trim(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

bool isIdentStart(char c) {
    const unsigned char ch = static_cast<unsigned char>(c);
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' || ch >= 0x80;
}

bool isIdentContinue(char c) {
    const unsigned char ch = static_cast<unsigned char>(c);
    return isIdentStart(c) || (ch >= '0' && ch <= '9');
}

bool matchWord(const std::string& text, size_t pos, const char* word) {
    const size_t len = std::char_traits<char>::length(word);
    if (pos + len > text.size()) return false;
    if (pos > 0 && isIdentContinue(text[pos - 1])) return false;
    if (pos + len < text.size() && isIdentContinue(text[pos + len])) return false;
    return text.compare(pos, len, word) == 0;
}

void skipString(const std::string& text, size_t* pos) {
    size_t i = *pos;
    if (i >= text.size() || text[i] != '"') return;
    ++i;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\\' && i + 1 < text.size()) {
            i += 2;
            continue;
        }
        ++i;
        if (c == '"') break;
    }
    *pos = i;
}

void skipLineComment(const std::string& text, size_t* pos) {
    size_t i = *pos;
    if (i >= text.size() || text[i] != '#') return;
    while (i < text.size() && text[i] != '\n') ++i;
    *pos = i;
}

void skipTrivia(const std::string& text, size_t* pos) {
    size_t i = *pos;
    while (i < text.size()) {
        const char c = text[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++i;
            continue;
        }
        if (c == '#') {
            skipLineComment(text, &i);
            continue;
        }
        break;
    }
    *pos = i;
}

struct ClassSpan {
    size_t class_keyword = 0;
    size_t open_brace = 0;
    size_t close_brace = 0;
    bool has_pdclass = false;
    size_t pdclass_keyword = 0;
    size_t pdclass_open = 0;
    size_t pdclass_close = 0;
};

bool findClassSpan(const std::string& text, const std::string& class_name, ClassSpan* out_span) {
    if (!out_span) return false;
    size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '#') {
            skipLineComment(text, &i);
            continue;
        }
        if (c == '"') {
            skipString(text, &i);
            continue;
        }
        if (!isIdentStart(c)) {
            ++i;
            continue;
        }
        const size_t ident_start = i;
        while (i < text.size() && isIdentContinue(text[i])) ++i;
        if (text.compare(ident_start, i - ident_start, "class") != 0) continue;
        size_t j = i;
        skipTrivia(text, &j);
        if (j >= text.size() || !isIdentStart(text[j])) continue;
        const size_t name_start = j;
        while (j < text.size() && isIdentContinue(text[j])) ++j;
        const std::string name = text.substr(name_start, j - name_start);
        if (!class_name.empty() && name != class_name) {
            i = j;
            continue;
        }
        // 跳过基类（可含 package::Base）找到类体 '{'。
        while (j < text.size() && text[j] != '{') {
            if (text[j] == '#') {
                skipLineComment(text, &j);
                continue;
            }
            if (text[j] == '"') {
                skipString(text, &j);
                continue;
            }
            if (text[j] == ';' || text[j] == '}') break;
            ++j;
        }
        if (j >= text.size() || text[j] != '{') {
            i = j;
            continue;
        }
        ClassSpan span;
        span.class_keyword = ident_start;
        span.open_brace = j;
        ++j;
        int depth = 1;
        while (j < text.size() && depth > 0) {
            const char ch = text[j];
            if (ch == '#') {
                skipLineComment(text, &j);
                continue;
            }
            if (ch == '"') {
                skipString(text, &j);
                continue;
            }
            if (ch == '{') {
                ++depth;
                ++j;
                continue;
            }
            if (ch == '}') {
                --depth;
                if (depth == 0) {
                    span.close_brace = j;
                    break;
                }
                ++j;
                continue;
            }
            if (depth == 1 && matchWord(text, j, "pdclass")) {
                size_t k = j + 7;
                skipTrivia(text, &k);
                if (k < text.size() && text[k] == '{') {
                    const size_t pd_open = k;
                    ++k;
                    int pdepth = 1;
                    while (k < text.size() && pdepth > 0) {
                        const char pc = text[k];
                        if (pc == '#') {
                            skipLineComment(text, &k);
                            continue;
                        }
                        if (pc == '"') {
                            skipString(text, &k);
                            continue;
                        }
                        if (pc == '{') {
                            ++pdepth;
                        } else if (pc == '}') {
                            --pdepth;
                            if (pdepth == 0) break;
                        }
                        ++k;
                    }
                    if (pdepth == 0) {
                        span.has_pdclass = true;
                        span.pdclass_keyword = j;
                        span.pdclass_open = pd_open;
                        span.pdclass_close = k;
                        j = k + 1;
                        continue;
                    }
                    j = k;
                    continue;
                }
            }
            if (isIdentStart(ch)) {
                while (j < text.size() && isIdentContinue(text[j])) ++j;
                continue;
            }
            ++j;
        }
        if (span.close_brace == 0 || span.close_brace >= text.size()) return false;
        *out_span = span;
        return true;
    }
    return false;
}

size_t lineStart(const std::string& text, size_t pos) {
    size_t start = pos;
    while (start > 0 && text[start - 1] != '\n') --start;
    return start;
}

std::string lineIndent(const std::string& text, size_t pos) {
    const size_t start = lineStart(text, pos);
    std::string indent;
    for (size_t i = start; i < pos && (text[i] == ' ' || text[i] == '\t'); ++i) indent.push_back(text[i]);
    return indent;
}

std::string stripInlineComment(const std::string& line) {
    bool in_string = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"' && (i == 0 || line[i - 1] != '\\')) {
            in_string = !in_string;
            continue;
        }
        if (!in_string && c == '#') return line.substr(0, i);
    }
    return line;
}

bool parseNumberInt(const std::string& value, int* out) {
    if (!out) return false;
    std::istringstream in(value);
    int parsed = 0;
    if (!(in >> parsed)) return false;
    *out = parsed;
    return true;
}

bool parseFloatValue(const std::string& value, float* out) {
    if (!out) return false;
    std::istringstream in(value);
    float parsed = 0.0f;
    if (!(in >> parsed)) return false;
    *out = parsed;
    return true;
}

bool parseVec3Value(const std::string& value, core::Vec3* out) {
    if (!out) return false;
    std::istringstream in(value);
    core::Vec3 parsed;
    if (!(in >> parsed.x >> parsed.y >> parsed.z)) return false;
    *out = parsed;
    return true;
}

std::string parseStringValue(const std::string& raw) {
    const std::string value = trim(raw);
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
        std::istringstream in(value);
        std::string parsed;
        if (in >> std::quoted(parsed)) return parsed;
    }
    return value;
}

bool applyComponentField(PdComponentData& comp, const std::string& key, const std::string& value) {
    if (key == "parent") {
        int v = -1;
        if (!parseNumberInt(value, &v)) return false;
        comp.parent_index = v;
        return true;
    }
    if (comp.kind == "static_mesh") {
        if (key == "mesh") {
            return parseNumberInt(value, &comp.mesh);
        } else if (key == "material_id" || key == "material") {
            comp.material_id = parseStringValue(value);
            return true;
        } else if (key == "mesh_asset" || key == "mesh_asset_id") {
            comp.mesh_asset_id = parseStringValue(value);
            return true;
        } else if (key == "material_count") {
            int count = 0;
            if (!parseNumberInt(value, &count) || count < 0 || count > 4096) return false;
            comp.material_ids.resize(static_cast<size_t>(count));
            return true;
        } else if (key.rfind("material_", 0) == 0) {
            const std::string suffix = key.substr(9);
            if (suffix.empty()) return true;
            for (char c : suffix) {
                if (c < '0' || c > '9') return true;
            }
            int index = 0;
            if (!parseNumberInt(suffix, &index) || index < 0 || index > 4096) return false;
            if (comp.material_ids.size() <= static_cast<size_t>(index)) {
                comp.material_ids.resize(static_cast<size_t>(index) + 1);
            }
            comp.material_ids[static_cast<size_t>(index)] = parseStringValue(value);
            return true;
        } else if (key == "pbr") {
            int v = 0;
            if (!parseNumberInt(value, &v)) return false;
            comp.pbr = v != 0;
            return true;
        } else if (key == "metallic") {
            return parseFloatValue(value, &comp.metallic);
        } else if (key == "roughness") {
            return parseFloatValue(value, &comp.roughness);
        } else if (key == "occlusion") {
            return parseFloatValue(value, &comp.occlusion);
        } else if (key == "emission") {
            return parseFloatValue(value, &comp.emission);
        } else if (key == "bake_static") {
            int v = 0;
            if (!parseNumberInt(value, &v)) return false;
            comp.bake_static = v != 0;
            return true;
        } else if (key == "cutoff") {
            return parseFloatValue(value, &comp.cutoff);
        } else if (key == "color_map") {
            comp.color_map = parseStringValue(value);
            return true;
        } else if (key == "normal_map") {
            comp.normal_map = parseStringValue(value);
            return true;
        } else if (key == "orm_map") {
            comp.orm_map = parseStringValue(value);
            return true;
        }
        return true;
    }
    if (comp.kind == "collider") {
        if (key == "generation_mode") {
            return parseNumberInt(value, &comp.generation_mode);
        } else if (key == "shape_kind") {
            return parseNumberInt(value, &comp.shape_kind);
        } else if (key == "shape_preset") {
            return parseNumberInt(value, &comp.shape_preset);
        } else if (key == "has_source_primitive") {
            int v = 0;
            if (!parseNumberInt(value, &v)) return false;
            comp.has_source_primitive = v != 0;
            return true;
        } else if (key == "source_primitive") {
            return parseNumberInt(value, &comp.source_primitive);
        } else if (key == "lod_level") {
            return parseNumberInt(value, &comp.lod_level);
        } else if (key == "hull_vertex_budget") {
            return parseNumberInt(value, &comp.hull_vertex_budget);
        } else if (key == "max_parts") {
            return parseNumberInt(value, &comp.max_parts);
        } else if (key == "local_offset") {
            return parseVec3Value(value, &comp.local_offset);
        } else if (key == "local_rotation") {
            return parseVec3Value(value, &comp.local_rotation);
        } else if (key == "local_scale") {
            return parseVec3Value(value, &comp.local_scale);
        } else if (key == "trigger") {
            int v = 0;
            if (!parseNumberInt(value, &v)) return false;
            comp.trigger = v != 0;
            return true;
        } else if (key == "density") {
            return parseFloatValue(value, &comp.density);
        } else if (key == "friction_static") {
            return parseFloatValue(value, &comp.friction_static);
        } else if (key == "friction_dynamic") {
            return parseFloatValue(value, &comp.friction_dynamic);
        } else if (key == "restitution") {
            return parseFloatValue(value, &comp.restitution);
        } else if (key == "layer") {
            int v = 0;
            if (!parseNumberInt(value, &v)) return false;
            comp.layer = static_cast<unsigned int>(v);
            return true;
        } else if (key == "mask") {
            unsigned int v = 0;
            std::istringstream in(value);
            if (!(in >> v)) return false;
            comp.mask = v;
            return true;
        }
        return true;
    }
    if (comp.kind == "sound_source") {
        if (key == "audio" || key == "audio_asset") {
            comp.audio_asset = parseStringValue(value);
            return true;
        } else if (key == "mode") {
            return parseNumberInt(value, &comp.playback_mode);
        } else if (key == "volume") {
            return parseFloatValue(value, &comp.sound_volume);
        } else if (key == "start_offset") {
            return parseFloatValue(value, &comp.start_offset);
        } else if (key == "start_delay") {
            return parseFloatValue(value, &comp.start_delay);
        } else if (key == "pitch") {
            return parseFloatValue(value, &comp.pitch);
        } else if (key == "min_distance") {
            return parseFloatValue(value, &comp.min_distance);
        } else if (key == "max_distance") {
            return parseFloatValue(value, &comp.max_distance);
        } else if (key == "attenuation") {
            return parseFloatValue(value, &comp.attenuation);
        } else if (key == "auto_play") {
            int v = 0;
            if (!parseNumberInt(value, &v)) return false;
            comp.auto_play = v != 0;
            return true;
        } else if (key == "loop") {
            int v = 0;
            if (!parseNumberInt(value, &v)) return false;
            comp.loop = v != 0;
            return true;
        } else if (key == "local_offset") {
            return parseVec3Value(value, &comp.local_offset);
        } else if (key == "local_rotation") {
            return parseVec3Value(value, &comp.local_rotation);
        } else if (key == "local_scale") {
            return parseVec3Value(value, &comp.local_scale);
        }
        return true;
    }
    return true;
}

bool parsePdClassBlock(const std::string& block, PdClassData* out_data) {
    if (!out_data) return false;
    PdClassData data;
    int current_component = -1;
    std::istringstream lines(block);
    std::string raw_line;
    while (std::getline(lines, raw_line)) {
        std::string line = trim(stripInlineComment(raw_line));
        if (line.empty()) continue;
        if (current_component < 0 && line.rfind("component", 0) == 0 &&
            (line.size() > 9 && (line[9] == ' ' || line[9] == '\t'))) {
            std::istringstream head(line);
            std::string keyword;
            std::string kind;
            head >> keyword >> kind;
            const size_t kind_pos = line.find(kind, keyword.size());
            std::string rest =
                kind_pos == std::string::npos ? std::string() : trim(line.substr(kind_pos + kind.size()));
            if (kind.empty()) return false;
            if (!rest.empty() && rest[0] == '{') {
                PdComponentData comp;
                comp.kind = kind;
                data.components.push_back(std::move(comp));
                current_component = static_cast<int>(data.components.size()) - 1;
                if (rest.find('}') != std::string::npos) current_component = -1;
                continue;
            }
            return false;
        }
        if (current_component >= 0 && line == "}") {
            current_component = -1;
            continue;
        }
        if (current_component >= 0 && line[0] == '}') {
            current_component = -1;
            line = trim(line.substr(1));
            if (line.empty()) continue;
        }
        const size_t equal_pos = line.find('=');
        if (equal_pos == std::string::npos) return false;
        const std::string key = trim(line.substr(0, equal_pos));
        std::string value = trim(line.substr(equal_pos + 1));
        if (!value.empty() && value.back() == ';') value = trim(value.substr(0, value.size() - 1));
        if (key.empty()) return false;
        if (current_component >= 0) {
            if (!applyComponentField(data.components[static_cast<size_t>(current_component)], key, value)) return false;
            continue;
        }
        if (key == "default_scale") {
            if (!parseVec3Value(value, &data.scale)) return false;
            data.has_scale = true;
        } else if (key == "physics") {
            std::istringstream in(value);
            int enabled = 0;
            std::string motion_key;
            int manual = 0;
            int lock = 0;
            if (!(in >> enabled >> motion_key >> manual >> data.mass >> data.linear_damping >> data.angular_damping >>
                  lock)) {
                return false;
            }
            data.physics_enabled = enabled != 0;
            data.motion = core::actorMotionTypeFromKey(motion_key);
            data.manual_mass = manual != 0;
            data.lock_rotation = lock != 0;
            data.has_physics = true;
        }
    }
    if (current_component >= 0) return false;
    *out_data = data;
    return true;
}

std::string formatFloat(float value) {
    std::ostringstream out;
    out << std::setprecision(9) << value;
    return out.str();
}

std::string formatVec3(const core::Vec3& v) {
    return formatFloat(v.x) + " " + formatFloat(v.y) + " " + formatFloat(v.z);
}

std::string buildPdClassBlock(const PdClassData& data, const std::string& class_indent) {
    const std::string indent = class_indent + "    ";
    const std::string inner = indent + "    ";
    const std::string field = inner + "    ";
    std::ostringstream out;
    out << indent << "pdclass {\n";
    if (data.has_scale) out << inner << "default_scale = " << formatVec3(data.scale) << ";\n";
    if (data.has_physics) {
        out << inner << "physics = " << (data.physics_enabled ? 1 : 0) << ' '
            << core::actorMotionTypeKey(data.motion) << ' ' << (data.manual_mass ? 1 : 0) << ' '
            << formatFloat(data.mass) << ' ' << formatFloat(data.linear_damping) << ' '
            << formatFloat(data.angular_damping) << ' ' << (data.lock_rotation ? 1 : 0) << ";\n";
    }
    for (const PdComponentData& comp : data.components) {
        out << inner << "component " << comp.kind << " {\n";
        out << field << "parent = " << comp.parent_index << ";\n";
        if (comp.kind == "static_mesh") {
            out << field << "mesh = " << comp.mesh << ";\n";
            out << field << "mesh_asset = " << std::quoted(comp.mesh_asset_id) << ";\n";
            out << field << "material_id = " << std::quoted(comp.material_id) << ";\n";
            out << field << "material_count = " << comp.material_ids.size() << ";\n";
            for (size_t i = 0; i < comp.material_ids.size(); ++i) {
                out << field << "material_" << i << " = " << std::quoted(comp.material_ids[i]) << ";\n";
            }
            out << field << "pbr = " << (comp.pbr ? 1 : 0) << ";\n";
            out << field << "metallic = " << formatFloat(comp.metallic) << ";\n";
            out << field << "roughness = " << formatFloat(comp.roughness) << ";\n";
            out << field << "occlusion = " << formatFloat(comp.occlusion) << ";\n";
            out << field << "emission = " << formatFloat(comp.emission) << ";\n";
            out << field << "bake_static = " << (comp.bake_static ? 1 : 0) << ";\n";
            out << field << "cutoff = " << formatFloat(comp.cutoff) << ";\n";
            out << field << "color_map = " << std::quoted(comp.color_map) << ";\n";
            out << field << "normal_map = " << std::quoted(comp.normal_map) << ";\n";
            out << field << "orm_map = " << std::quoted(comp.orm_map) << ";\n";
        } else if (comp.kind == "collider") {
            out << field << "generation_mode = " << comp.generation_mode << ";\n";
            out << field << "shape_kind = " << comp.shape_kind << ";\n";
            out << field << "shape_preset = " << comp.shape_preset << ";\n";
            out << field << "has_source_primitive = " << (comp.has_source_primitive ? 1 : 0) << ";\n";
            out << field << "source_primitive = " << comp.source_primitive << ";\n";
            out << field << "lod_level = " << comp.lod_level << ";\n";
            out << field << "hull_vertex_budget = " << comp.hull_vertex_budget << ";\n";
            out << field << "max_parts = " << comp.max_parts << ";\n";
            out << field << "local_offset = " << formatVec3(comp.local_offset) << ";\n";
            out << field << "local_rotation = " << formatVec3(comp.local_rotation) << ";\n";
            out << field << "local_scale = " << formatVec3(comp.local_scale) << ";\n";
            out << field << "trigger = " << (comp.trigger ? 1 : 0) << ";\n";
            out << field << "density = " << formatFloat(comp.density) << ";\n";
            out << field << "friction_static = " << formatFloat(comp.friction_static) << ";\n";
            out << field << "friction_dynamic = " << formatFloat(comp.friction_dynamic) << ";\n";
            out << field << "restitution = " << formatFloat(comp.restitution) << ";\n";
            out << field << "layer = " << comp.layer << ";\n";
            out << field << "mask = " << comp.mask << ";\n";
        } else if (comp.kind == "sound_source") {
            out << field << "audio = " << std::quoted(comp.audio_asset) << ";\n";
            out << field << "mode = " << comp.playback_mode << ";\n";
            out << field << "volume = " << formatFloat(comp.sound_volume) << ";\n";
            out << field << "start_offset = " << formatFloat(comp.start_offset) << ";\n";
            out << field << "start_delay = " << formatFloat(comp.start_delay) << ";\n";
            out << field << "pitch = " << formatFloat(comp.pitch) << ";\n";
            out << field << "min_distance = " << formatFloat(comp.min_distance) << ";\n";
            out << field << "max_distance = " << formatFloat(comp.max_distance) << ";\n";
            out << field << "attenuation = " << formatFloat(comp.attenuation) << ";\n";
            out << field << "auto_play = " << (comp.auto_play ? 1 : 0) << ";\n";
            out << field << "loop = " << (comp.loop ? 1 : 0) << ";\n";
            out << field << "local_offset = " << formatVec3(comp.local_offset) << ";\n";
            out << field << "local_rotation = " << formatVec3(comp.local_rotation) << ";\n";
            out << field << "local_scale = " << formatVec3(comp.local_scale) << ";\n";
        }
        out << inner << "}\n";
    }
    out << indent << "}\n";
    return out.str();
}

}  // namespace detail_pdclass
using namespace detail_pdclass;

bool readPdScriptClassData(const std::filesystem::path& script_path, const std::string& class_name,
                           PdClassData* out_data) {
    if (!out_data) return false;
    std::ifstream in(script_path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const std::string text = buffer.str();
    ClassSpan span;
    if (!findClassSpan(text, class_name, &span) || !span.has_pdclass) return false;
    const std::string block = text.substr(span.pdclass_open + 1, span.pdclass_close - span.pdclass_open - 1);
    PdClassData data;
    if (!parsePdClassBlock(block, &data)) {
        LOG_FILE_WARN("invalid pdclass block in '{}' for class '{}'", script_path.u8string(), class_name);
        return false;
    }
    *out_data = data;
    return true;
}

std::string ensureClassScriptPackageHeader(const std::string& text, const std::string& class_name) {
    size_t pos = 0;
    while (pos < text.size()) {
        size_t line_end = text.find('\n', pos);
        if (line_end == std::string::npos) line_end = text.size();
        std::string line = text.substr(pos, line_end - pos);
        size_t first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos) {
            pos = line_end + 1;
            continue;
        }
        if (line[first] == '#') {
            pos = line_end + 1;
            continue;
        }
        if (line.compare(first, 8, "package ") == 0) return text;
        break;
    }
    return "package " + core::normalizeScriptPackageName(class_name) + ";\n\n" + text;
}

bool writePdScriptClassData(const std::filesystem::path& script_path, const std::string& class_name,
                            const PdClassData& data) {
    std::ifstream in(script_path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::string text = buffer.str();
    ClassSpan span;
    if (!findClassSpan(text, class_name, &span) || !span.has_pdclass) {
        // 新语法（强类型组件字段 + init 方法）由脚本代码描述，不在类体中注入旧 pdclass 块。
        return false;
    }
    const std::string class_indent = lineIndent(text, span.class_keyword);
    const std::string block = buildPdClassBlock(data, class_indent);
    const size_t replace_start = lineStart(text, span.pdclass_keyword);
    size_t replace_end = span.pdclass_close + 1;
    while (replace_end < text.size() && (text[replace_end] == ' ' || text[replace_end] == '\t')) ++replace_end;
    if (replace_end < text.size() && text[replace_end] == '\r') ++replace_end;
    if (replace_end < text.size() && text[replace_end] == '\n') ++replace_end;
    text.replace(replace_start, replace_end - replace_start, block);
    text = ensureClassScriptPackageHeader(text, class_name);
    std::ofstream out(script_path, std::ios::binary);
    if (!out.is_open()) return false;
    out << text;
    out.flush();
    return out.good();
}

namespace {

std::string formatBracedVec3(const core::Vec3& v) {
    return "{ " + formatFloat(v.x) + ", " + formatFloat(v.y) + ", " + formatFloat(v.z) + " }";
}

std::string formatScriptString(const std::string& text) {
    std::ostringstream out;
    out << std::quoted(text);
    return out.str();
}

std::string formatScriptStringArray(const std::vector<std::string>& values) {
    if (values.empty()) return "{}";
    std::ostringstream out;
    out << "{ ";
    for (size_t i = 0; i < values.size(); ++i) {
        if (i > 0) out << ", ";
        out << formatScriptString(values[i]);
    }
    out << " }";
    return out.str();
}

struct ScriptFieldValue {
    std::string name;
    std::string value;
};

struct ScriptTextEdit {
    size_t start = 0;
    size_t end = 0;
    std::string replacement;
};

void skipQuotedText(const std::string& text, size_t* pos) {
    size_t i = *pos;
    if (i >= text.size() || text[i] != '"') return;
    ++i;
    while (i < text.size()) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            i += 2;
            continue;
        }
        const char c = text[i++];
        if (c == '"') break;
    }
    *pos = i;
}

void skipHashComment(const std::string& text, size_t* pos) {
    size_t i = *pos;
    while (i < text.size() && text[i] != '\n') ++i;
    *pos = i;
}

std::string scriptClassBaseName(const std::string& text, const ClassSpan& span) {
    if (span.open_brace <= span.class_keyword || span.open_brace > text.size()) return std::string();
    size_t i = span.class_keyword;
    while (i < span.open_brace) {
        const char c = text[i];
        if (c == '#') {
            skipLineComment(text, &i);
            continue;
        }
        if (c == '"') {
            skipString(text, &i);
            continue;
        }
        if (c == ':') {
            ++i;
            std::string last;
            while (i < span.open_brace) {
                const char cc = text[i];
                if (cc == '#') {
                    skipLineComment(text, &i);
                    continue;
                }
                if (cc == '"') {
                    skipString(text, &i);
                    continue;
                }
                if (isIdentStart(cc)) {
                    const size_t start = i;
                    while (i < span.open_brace && isIdentContinue(text[i])) ++i;
                    last = text.substr(start, i - start);
                    continue;
                }
                if (cc == '.' || cc == ' ' || cc == '\t' || cc == '\r' || cc == '\n') {
                    ++i;
                    continue;
                }
                break;
            }
            return last;
        }
        ++i;
    }
    return std::string();
}

bool baseClassNeedsParentInit(const std::string& base_name) {
    if (base_name.empty()) return false;
    core::ensureBuiltinActorClasses();
    for (const core::ActorClassInfo& info : core::listActorClasses()) {
        if (info.type_key == base_name || info.display_name == base_name) {
            return info.source == core::ActorClassSource::PdScript;
        }
    }
    return true;
}

bool scriptTextCallsParentInit(const std::string& text) {
    size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '#') {
            skipHashComment(text, &i);
            continue;
        }
        if (c == '"') {
            skipQuotedText(text, &i);
            continue;
        }
        if (c == '$') {
            size_t j = i + 1;
            while (j < text.size() && (text[j] == ' ' || text[j] == '\t')) ++j;
            if (j + 1 < text.size() && text[j] == ':' && text[j + 1] == ':') {
                j += 2;
                while (j < text.size() && (text[j] == ' ' || text[j] == '\t')) ++j;
                if (text.compare(j, 4, "init") == 0 &&
                    (j + 4 >= text.size() || !isIdentContinue(text[j + 4]))) {
                    return true;
                }
            }
        }
        ++i;
    }
    return false;
}

bool findScriptInitMethod(const std::string& body, size_t* out_open, size_t* out_close);

void ensureParentInitCall(std::string& body) {
    size_t init_open = 0;
    size_t init_close = 0;
    if (!findScriptInitMethod(body, &init_open, &init_close)) return;
    if (init_close <= init_open) return;
    const std::string init_text = body.substr(init_open + 1, init_close - init_open - 1);
    if (scriptTextCallsParentInit(init_text)) return;
    const std::string closing_indent = lineIndent(body, init_close);
    const std::string call_indent = closing_indent + "    ";
    const size_t insert_pos = init_open + 1;
    size_t probe = insert_pos;
    while (probe < body.size() && (body[probe] == ' ' || body[probe] == '\t' || body[probe] == '\r')) ++probe;
    if (probe < body.size() && body[probe] == '\n') {
        body.insert(probe + 1, call_indent + "$::init();\n");
    } else {
        body.insert(insert_pos, "\n" + call_indent + "$::init();\n" + closing_indent);
    }
}

bool scriptBodyHasComponentDeclaration(const std::string& body, const std::string& component_name,
                                       std::string* out_type) {
    int depth = 0;
    size_t i = 0;
    while (i < body.size()) {
        const char c = body[i];
        if (c == '#') {
            skipHashComment(body, &i);
            continue;
        }
        if (c == '"') {
            skipQuotedText(body, &i);
            continue;
        }
        if (c == '{') {
            ++depth;
            ++i;
            continue;
        }
        if (c == '}') {
            if (depth > 0) --depth;
            ++i;
            continue;
        }
        if (depth == 0 && isIdentStart(c)) {
            const size_t type_start = i;
            while (i < body.size() && isIdentContinue(body[i])) ++i;
            const std::string type_name = body.substr(type_start, i - type_start);
            if (type_name != "StaticMeshComponent" && type_name != "ColliderComponent" &&
                type_name != "SoundSourceComponent") {
                continue;
            }
            size_t j = i;
            while (j < body.size() && (body[j] == ' ' || body[j] == '\t')) ++j;
            if (j >= body.size() || !isIdentStart(body[j])) continue;
            const size_t name_start = j;
            while (j < body.size() && isIdentContinue(body[j])) ++j;
            const std::string field_name = body.substr(name_start, j - name_start);
            while (j < body.size() && (body[j] == ' ' || body[j] == '\t')) ++j;
            if (j < body.size() && (body[j] == ';' || body[j] == '=') && field_name == component_name) {
                if (out_type) *out_type = type_name;
                return true;
            }
            continue;
        }
        ++i;
    }
    return false;
}

bool findScriptInitMethod(const std::string& body, size_t* out_open, size_t* out_close) {
    int depth = 0;
    size_t i = 0;
    while (i < body.size()) {
        const char c = body[i];
        if (c == '#') {
            skipHashComment(body, &i);
            continue;
        }
        if (c == '"') {
            skipQuotedText(body, &i);
            continue;
        }
        if (c == '{') {
            ++depth;
            ++i;
            continue;
        }
        if (c == '}') {
            if (depth > 0) --depth;
            ++i;
            continue;
        }
        if (depth == 0 && isIdentStart(c)) {
            const size_t token_start = i;
            while (i < body.size() && isIdentContinue(body[i])) ++i;
            const std::string token = body.substr(token_start, i - token_start);
            if (token != "void") continue;
            size_t j = i;
            while (j < body.size() && (body[j] == ' ' || body[j] == '\t' || body[j] == '\r' || body[j] == '\n')) ++j;
            if (j >= body.size() || !isIdentStart(body[j])) continue;
            const size_t name_start = j;
            while (j < body.size() && isIdentContinue(body[j])) ++j;
            if (body.compare(name_start, j - name_start, "init") != 0) continue;
            while (j < body.size() && (body[j] == ' ' || body[j] == '\t')) ++j;
            if (j >= body.size() || body[j] != '(') continue;
            int paren = 1;
            ++j;
            while (j < body.size() && paren > 0) {
                const char pc = body[j];
                if (pc == '#') {
                    skipHashComment(body, &j);
                    continue;
                }
                if (pc == '"') {
                    skipQuotedText(body, &j);
                    continue;
                }
                if (pc == '(') ++paren;
                else if (pc == ')') --paren;
                ++j;
            }
            while (j < body.size() && (body[j] == ' ' || body[j] == '\t' || body[j] == '\r' || body[j] == '\n')) ++j;
            if (j >= body.size() || body[j] != '{') continue;
            const size_t open = j;
            int brace = 1;
            ++j;
            while (j < body.size() && brace > 0) {
                const char bc = body[j];
                if (bc == '#') {
                    skipHashComment(body, &j);
                    continue;
                }
                if (bc == '"') {
                    skipQuotedText(body, &j);
                    continue;
                }
                if (bc == '{') {
                    ++brace;
                } else if (bc == '}') {
                    --brace;
                    if (brace == 0) {
                        if (out_open) *out_open = open;
                        if (out_close) *out_close = j;
                        return true;
                    }
                }
                ++j;
            }
            return false;
        }
        ++i;
    }
    return false;
}

void appendScriptClassLines(std::string& body, const std::string& lines) {
    if (lines.empty()) return;
    size_t last_non_ws = body.size();
    while (last_non_ws > 0 && (body[last_non_ws - 1] == ' ' || body[last_non_ws - 1] == '\t' ||
                               body[last_non_ws - 1] == '\r' || body[last_non_ws - 1] == '\n')) {
        --last_non_ws;
    }
    if (last_non_ws == 0) {
        if (!body.empty() && body.back() == '\n') {
            body += lines;
        } else {
            body += "\n" + lines;
        }
        return;
    }
    const size_t line_end = body.find('\n', last_non_ws);
    if (line_end == std::string::npos) {
        body += "\n" + lines;
        return;
    }
    body.insert(line_end + 1, lines);
}

bool isScriptSpaceChar(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// pdclass 规范顺序：函数在前、类成员在后；保存时若原类体顺序不符则自动重排，保留注释与空行。
void reorderScriptClassMethodsFirst(std::string& body) {
    struct Item {
        std::string text;
        bool method = false;
    };
    std::vector<Item> items;
    std::string trailing;
    size_t pos = 0;
    while (pos < body.size()) {
        const size_t item_start = pos;
        size_t p = pos;
        while (p < body.size()) {
            while (p < body.size() && isScriptSpaceChar(body[p])) ++p;
            if (p < body.size() && body[p] == '#') {
                skipHashComment(body, &p);
                continue;
            }
            break;
        }
        if (p >= body.size()) {
            trailing = body.substr(item_start);
            break;
        }
        if (!isIdentStart(body[p])) {
            size_t m = p;
            while (m < body.size() && body[m] != '\n') ++m;
            if (m < body.size()) ++m;
            items.push_back(Item{body.substr(item_start, m - item_start), false});
            pos = m;
            continue;
        }
        size_t q = p;
        while (q < body.size() && isIdentContinue(body[q])) ++q;
        const std::string first = body.substr(p, q - p);
        bool method = false;
        if (first == "void" || first == "var") {
            size_t r = q;
            while (r < body.size() && isScriptSpaceChar(body[r])) ++r;
            if (r < body.size() && isIdentStart(body[r])) {
                while (r < body.size() && isIdentContinue(body[r])) ++r;
                while (r < body.size() && (body[r] == ' ' || body[r] == '\t')) ++r;
                if (r < body.size() && body[r] == '(') method = true;
            }
        }
        size_t item_end = std::string::npos;
        if (method || first == "pdclass") {
            size_t k = p;
            bool brace_found = false;
            while (k < body.size()) {
                const char ch = body[k];
                if (ch == '#') {
                    skipHashComment(body, &k);
                    continue;
                }
                if (ch == '"') {
                    skipQuotedText(body, &k);
                    continue;
                }
                if (ch == '{') {
                    brace_found = true;
                    break;
                }
                if (ch == ';') break;
                ++k;
            }
            if (brace_found) {
                int braces = 1;
                size_t m = k + 1;
                while (m < body.size() && braces > 0) {
                    const char ch = body[m];
                    if (ch == '#') {
                        skipHashComment(body, &m);
                        continue;
                    }
                    if (ch == '"') {
                        skipQuotedText(body, &m);
                        continue;
                    }
                    if (ch == '{') {
                        ++braces;
                        ++m;
                        continue;
                    }
                    if (ch == '}') {
                        --braces;
                        ++m;
                        if (braces == 0) break;
                        continue;
                    }
                    ++m;
                }
                while (m < body.size() && (body[m] == ' ' || body[m] == '\t' || body[m] == '\r')) ++m;
                if (m < body.size() && body[m] == '\n') ++m;
                item_end = m;
            }
        }
        if (item_end == std::string::npos) {
            size_t m = p;
            int braces = 0;
            while (m < body.size()) {
                const char ch = body[m];
                if (ch == '#') {
                    skipHashComment(body, &m);
                    continue;
                }
                if (ch == '"') {
                    skipQuotedText(body, &m);
                    continue;
                }
                if (ch == '{') {
                    ++braces;
                    ++m;
                    continue;
                }
                if (ch == '}') {
                    if (braces > 0) --braces;
                    ++m;
                    continue;
                }
                if (ch == ';' && braces == 0) {
                    ++m;
                    while (m < body.size() && (body[m] == ' ' || body[m] == '\t' || body[m] == '\r')) ++m;
                    if (m < body.size() && body[m] == '\n') ++m;
                    item_end = m;
                    break;
                }
                ++m;
            }
        }
        if (item_end == std::string::npos || item_end <= item_start) {
            trailing = body.substr(item_start);
            break;
        }
        items.push_back(Item{body.substr(item_start, item_end - item_start), method});
        pos = item_end;
    }

    bool needs_reorder = false;
    bool seen_member = false;
    for (const Item& item : items) {
        if (item.method) {
            if (seen_member) needs_reorder = true;
        } else {
            seen_member = true;
        }
    }
    if (!needs_reorder) return;

    auto normalizedItem = [](std::string text) {
        size_t start = 0;
        while (start < text.size() && (text[start] == '\r' || text[start] == '\n')) ++start;
        size_t end = text.size();
        while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' ||
                               text[end - 1] == '\n')) {
            --end;
        }
        return text.substr(start, end - start);
    };

    std::string result = "\n";
    bool any_method = false;
    for (const Item& item : items) {
        if (!item.method) continue;
        const std::string chunk = normalizedItem(item.text);
        if (chunk.empty()) continue;
        result += chunk;
        result += "\n";
        any_method = true;
    }
    bool any_member = false;
    for (const Item& item : items) {
        if (item.method) continue;
        const std::string chunk = normalizedItem(item.text);
        if (chunk.empty()) continue;
        if (any_method && !any_member) result += "\n";
        result += chunk;
        result += "\n";
        any_member = true;
    }
    result += trailing;
    body = std::move(result);
}

}  // namespace

bool saveScriptComponentParamsToScript(const std::filesystem::path& script_path, const std::string& class_name,
                                       const core::Actor& actor,
                                       const std::vector<const core::Component*>& excluded_components) {
    std::ifstream in(script_path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::string text = buffer.str();
    ClassSpan span;
    if (!findClassSpan(text, class_name, &span)) return false;
    const std::string base_name = scriptClassBaseName(text, span);
    const bool needs_parent_init = baseClassNeedsParentInit(base_name);

    std::vector<ScriptFieldValue> fields;
    std::map<std::string, std::string> legacy_to_new;
    fields.push_back({"default_scale", formatBracedVec3(actor.scale())});
    for (const std::shared_ptr<core::Component>& component_ptr : actor.components()) {
        const core::Component* component = component_ptr.get();
        if (!component || component->name().empty()) continue;
        if (std::find(excluded_components.begin(), excluded_components.end(), component) != excluded_components.end()) {
            continue;
        }
        const std::string& name = component->name();
        fields.push_back({name + ".offset", formatBracedVec3(component->localOffset())});
        fields.push_back({name + ".rotation", formatBracedVec3(component->localRotation())});
        fields.push_back({name + ".scale", formatBracedVec3(component->localScale())});
        legacy_to_new[name + "_offset"] = name + ".offset";
        legacy_to_new[name + "_rotation"] = name + ".rotation";
        legacy_to_new[name + "_scale"] = name + ".scale";
        if (const auto* mesh = dynamic_cast<const core::StaticMeshComponent*>(component)) {
            fields.push_back({name + ".mesh", std::to_string(static_cast<int>(mesh->mesh()))});
            legacy_to_new[name + "_mesh"] = name + ".mesh";
            fields.push_back({name + ".mesh_asset", formatScriptString(mesh->meshAssetId())});
            std::vector<std::string> material_ids;
            for (int i = 0; i < mesh->materialSlotCount(); ++i) {
                const core::MaterialSlot* slot = mesh->materialSlot(i);
                if (!slot) {
                    material_ids.push_back(std::string());
                    continue;
                }
                const core::MaterialSlot effective =
                    i == 0 ? core::effectiveMaterialSlot(*slot, mesh->surface) : *slot;
                material_ids.push_back(effective.material_id);
            }
            const std::string first_material = material_ids.empty() ? std::string() : material_ids.front();
            fields.push_back({name + ".material", formatScriptString(first_material)});
            legacy_to_new[name + "_material"] = name + ".material";
            fields.push_back({name + ".materials", formatScriptStringArray(material_ids)});
        } else if (const auto* sound = dynamic_cast<const core::SoundSourceComponent*>(component)) {
            fields.push_back({name + ".audio", formatScriptString(sound->audioAsset())});
            fields.push_back({name + ".mode", std::to_string(static_cast<int>(sound->playbackMode()))});
            fields.push_back({name + ".volume", formatFloat(sound->volume())});
            fields.push_back({name + ".start_offset", formatFloat(sound->startOffset())});
            fields.push_back({name + ".start_delay", formatFloat(sound->startDelay())});
            fields.push_back({name + ".pitch", formatFloat(sound->pitch())});
            fields.push_back({name + ".min_distance", formatFloat(sound->minDistance())});
            fields.push_back({name + ".max_distance", formatFloat(sound->maxDistance())});
            fields.push_back({name + ".attenuation", formatFloat(sound->attenuationExponent())});
        } else if (const auto* collider = dynamic_cast<const core::ColliderComponent*>(component)) {
            fields.push_back({name + ".shape_preset", std::to_string(static_cast<int>(collider->shapePreset()))});
            fields.push_back({name + ".generation_mode", std::to_string(static_cast<int>(collider->generationMode()))});
            fields.push_back({name + ".has_source_primitive", collider->hasSourcePrimitive() ? "1" : "0"});
            fields.push_back(
                {name + ".source_primitive", std::to_string(static_cast<int>(collider->sourcePrimitive()))});
            fields.push_back({name + ".lod_level", std::to_string(collider->lodLevel())});
            fields.push_back({name + ".hull_vertex_budget", std::to_string(collider->hullVertexBudget())});
            fields.push_back({name + ".max_parts", std::to_string(collider->maxParts())});
            fields.push_back({name + ".trigger", collider->trigger() ? "1" : "0"});
            fields.push_back({name + ".density", formatFloat(collider->density())});
            fields.push_back({name + ".friction_static", formatFloat(collider->frictionStatic())});
            fields.push_back({name + ".friction_dynamic", formatFloat(collider->frictionDynamic())});
            fields.push_back({name + ".restitution", formatFloat(collider->restitution())});
            fields.push_back({name + ".layer", std::to_string(collider->layer())});
            fields.push_back({name + ".mask", std::to_string(collider->mask())});
        }
    }

    std::string before = text.substr(0, span.open_brace + 1);
    std::string body = text.substr(span.open_brace + 1, span.close_brace - span.open_brace - 1);
    std::string after = text.substr(span.close_brace);

    std::map<std::string, std::string> values;
    for (const ScriptFieldValue& field : fields) values[field.name] = field.value;

    std::vector<ScriptTextEdit> edits;
    std::map<std::string, bool> found;
    int depth = 0;
    size_t i = 0;
    while (i < body.size()) {
        const char c = body[i];
        if (c == '#') {
            skipHashComment(body, &i);
            continue;
        }
        if (c == '"') {
            skipQuotedText(body, &i);
            continue;
        }
        if (c == '{') {
            ++depth;
            ++i;
            continue;
        }
        if (c == '}') {
            if (depth > 0) --depth;
            ++i;
            continue;
        }
        if (depth == 0 && isIdentStart(c)) {
            const size_t ident_start = i;
            while (i < body.size() && isIdentContinue(body[i])) ++i;
            const std::string ident = body.substr(ident_start, i - ident_start);
            size_t after_name = i;
            std::string canonical;
            if (values.find(ident) != values.end()) canonical = ident;
            size_t dot_pos = i;
            while (dot_pos < body.size() && (body[dot_pos] == ' ' || body[dot_pos] == '\t')) ++dot_pos;
            if (canonical.empty() && dot_pos < body.size() && body[dot_pos] == '.') {
                size_t member_pos = dot_pos + 1;
                while (member_pos < body.size() && (body[member_pos] == ' ' || body[member_pos] == '\t')) ++member_pos;
                if (member_pos < body.size() && isIdentStart(body[member_pos])) {
                    const size_t member_start = member_pos;
                    while (member_pos < body.size() && isIdentContinue(body[member_pos])) ++member_pos;
                    const std::string dotted = ident + "." + body.substr(member_start, member_pos - member_start);
                    if (values.find(dotted) != values.end()) {
                        canonical = dotted;
                        after_name = member_pos;
                    }
                }
            }
            if (canonical.empty()) {
                auto legacy = legacy_to_new.find(ident);
                if (legacy != legacy_to_new.end()) canonical = legacy->second;
            }
            if (canonical.empty()) continue;
            size_t j = after_name;
            while (j < body.size() && (body[j] == ' ' || body[j] == '\t')) ++j;
            if (j >= body.size() || body[j] != '=') continue;
            ++j;
            int expr_depth = 0;
            size_t end_stmt = std::string::npos;
            while (j < body.size()) {
                const char ec = body[j];
                if (ec == '#') {
                    skipHashComment(body, &j);
                    continue;
                }
                if (ec == '"') {
                    skipQuotedText(body, &j);
                    continue;
                }
                if (ec == '{') {
                    ++expr_depth;
                    ++j;
                    continue;
                }
                if (ec == '}') {
                    if (expr_depth > 0) --expr_depth;
                    ++j;
                    continue;
                }
                if (ec == ';' && expr_depth == 0) {
                    end_stmt = j + 1;
                    break;
                }
                ++j;
            }
            if (end_stmt == std::string::npos) continue;
            const size_t ls = lineStart(body, ident_start);
            bool own_line = true;
            for (size_t k = ls; k < ident_start; ++k) {
                if (body[k] != ' ' && body[k] != '\t') {
                    own_line = false;
                    break;
                }
            }
            size_t edit_start = own_line ? ls : ident_start;
            size_t edit_end = end_stmt;
            if (own_line) {
                size_t t = end_stmt;
                while (t < body.size() && (body[t] == ' ' || body[t] == '\t' || body[t] == '\r')) ++t;
                if (t < body.size() && body[t] == '\n') ++t;
                edit_end = t;
            }
            const std::string indent = own_line ? lineIndent(body, ident_start) : std::string();
            const std::string replacement =
                own_line ? (indent + canonical + " = " + values[canonical] + ";\n")
                         : (canonical + " = " + values[canonical] + ";");
            edits.push_back(ScriptTextEdit{edit_start, edit_end, replacement});
            found[canonical] = true;
            i = end_stmt;
            continue;
        }
        ++i;
    }

    std::sort(edits.begin(), edits.end(), [](const ScriptTextEdit& a, const ScriptTextEdit& b) {
        return a.start > b.start;
    });
    for (const ScriptTextEdit& edit : edits) {
        if (edit.start <= body.size() && edit.end <= body.size() && edit.start <= edit.end) {
            body.replace(edit.start, edit.end - edit.start, edit.replacement);
        }
    }

    const std::string class_indent = lineIndent(text, span.class_keyword);
    const std::string member_indent = class_indent + "    ";
    std::string missing;
    for (const ScriptFieldValue& field : fields) {
        if (found[field.name]) continue;
        missing += member_indent + field.name + " = " + field.value + ";\n";
    }
    appendScriptClassLines(body, missing);

    // 新语法类：类编辑器中新增的组件需要同步写入 class 的强类型字段声明与 init() 挂载调用；
    // 否则只写组件参数字段，重新加载脚本类时不会创建这些新组件。
    std::vector<const core::Component*> managed_components;
    for (const std::shared_ptr<core::Component>& component_ptr : actor.components()) {
        const core::Component* component = component_ptr.get();
        if (!component || component->name().empty()) continue;
        if (std::find(excluded_components.begin(), excluded_components.end(), component) != excluded_components.end()) {
            continue;
        }
        if (dynamic_cast<const core::StaticMeshComponent*>(component) == nullptr &&
            dynamic_cast<const core::ColliderComponent*>(component) == nullptr &&
            dynamic_cast<const core::SoundSourceComponent*>(component) == nullptr) {
            continue;
        }
        managed_components.push_back(component);
    }
    auto componentDepth = [](const core::Component* component) {
        int depth = 0;
        for (const core::Component* node = component ? component->parent() : nullptr; node; node = node->parent()) {
            ++depth;
        }
        return depth;
    };
    std::stable_sort(managed_components.begin(), managed_components.end(),
                     [&](const core::Component* a, const core::Component* b) {
                         return componentDepth(a) < componentDepth(b);
                     });

    std::string new_declarations;
    std::vector<std::string> desired_calls;
    std::map<std::string, bool> managed_names;
    for (const core::Component* component : managed_components) {
        const std::string& name = component->name();
        std::string type_name;
        if (dynamic_cast<const core::StaticMeshComponent*>(component) != nullptr) {
            type_name = "StaticMeshComponent";
        } else if (dynamic_cast<const core::ColliderComponent*>(component) != nullptr) {
            type_name = "ColliderComponent";
        } else if (dynamic_cast<const core::SoundSourceComponent*>(component) != nullptr) {
            type_name = "SoundSourceComponent";
        }
        if (type_name.empty()) continue;
        managed_names[name] = true;
        if (!scriptBodyHasComponentDeclaration(body, name, nullptr)) {
            new_declarations += member_indent + type_name + " " + name + ";\n";
        }
        const core::Component* parent = component->parent();
        const bool parent_known =
            parent && !parent->name().empty() &&
            (dynamic_cast<const core::StaticMeshComponent*>(parent) != nullptr ||
             dynamic_cast<const core::ColliderComponent*>(parent) != nullptr ||
             dynamic_cast<const core::SoundSourceComponent*>(parent) != nullptr);
        if (parent_known) {
            desired_calls.push_back("$::addChildComponent(" + parent->name() + ", " + name + ");");
        } else {
            desired_calls.push_back("$::addComponent(" + name + ");");
        }
    }

    size_t init_open = 0;
    size_t init_close = 0;
    const bool has_init = findScriptInitMethod(body, &init_open, &init_close);
    if (has_init) {
        std::string init_body_text;
        if (init_close > init_open) {
            init_body_text = body.substr(init_open + 1, init_close - init_open - 1);
        }
        struct AttachCallSpan {
            size_t start = 0;
            size_t end = 0;
            bool own_line = false;
        };
        std::vector<AttachCallSpan> spans;
        size_t scan = 0;
        while (scan < init_body_text.size()) {
            const char c = init_body_text[scan];
            if (c == '#') {
                skipHashComment(init_body_text, &scan);
                continue;
            }
            if (c == '"') {
                skipQuotedText(init_body_text, &scan);
                continue;
            }
            if (c == '$' && scan + 3 < init_body_text.size() && init_body_text[scan + 1] == ':' &&
                init_body_text[scan + 2] == ':') {
                const bool child_call = init_body_text.compare(scan + 3, 17, "addChildComponent") == 0;
                const bool single_call = !child_call && init_body_text.compare(scan + 3, 12, "addComponent") == 0;
                if (child_call || single_call) {
                    const size_t keyword_end = scan + 3 + (child_call ? 17 : 12);
                    const size_t open_paren = init_body_text.find('(', keyword_end);
                    const size_t close_paren =
                        open_paren == std::string::npos ? std::string::npos : init_body_text.find(')', open_paren + 1);
                    std::string component_name;
                    if (open_paren != std::string::npos && close_paren != std::string::npos) {
                        size_t arg_pos = open_paren + 1;
                        while (arg_pos < close_paren) {
                            while (arg_pos < close_paren &&
                                   (init_body_text[arg_pos] == ' ' || init_body_text[arg_pos] == '\t' ||
                                    init_body_text[arg_pos] == '\r' || init_body_text[arg_pos] == '\n' ||
                                    init_body_text[arg_pos] == ',')) {
                                ++arg_pos;
                            }
                            if (arg_pos >= close_paren) break;
                            if (!isIdentStart(init_body_text[arg_pos])) break;
                            const size_t ident_start = arg_pos;
                            while (arg_pos < close_paren && isIdentContinue(init_body_text[arg_pos])) ++arg_pos;
                            component_name = init_body_text.substr(ident_start, arg_pos - ident_start);
                        }
                        if (!component_name.empty() && managed_names.find(component_name) != managed_names.end()) {
                            size_t semicolon = close_paren + 1;
                            while (semicolon < init_body_text.size() &&
                                   (init_body_text[semicolon] == ' ' || init_body_text[semicolon] == '\t')) {
                                ++semicolon;
                            }
                            if (semicolon < init_body_text.size() && init_body_text[semicolon] == ';') {
                                const size_t stmt_end = semicolon + 1;
                                const size_t line_begin = lineStart(init_body_text, scan);
                                bool own_line = true;
                                for (size_t k = line_begin; k < scan; ++k) {
                                    if (init_body_text[k] != ' ' && init_body_text[k] != '\t') {
                                        own_line = false;
                                        break;
                                    }
                                }
                                size_t edit_end = stmt_end;
                                if (own_line) {
                                    size_t tail = stmt_end;
                                    while (tail < init_body_text.size() &&
                                           (init_body_text[tail] == ' ' || init_body_text[tail] == '\t' ||
                                            init_body_text[tail] == '\r')) {
                                        ++tail;
                                    }
                                    if (tail < init_body_text.size() && init_body_text[tail] == '#') {
                                        skipHashComment(init_body_text, &tail);
                                    }
                                    if (tail < init_body_text.size() && init_body_text[tail] == '\n') ++tail;
                                    edit_end = tail;
                                }
                                spans.push_back(AttachCallSpan{own_line ? line_begin : scan, edit_end, own_line});
                                scan = edit_end;
                                continue;
                            }
                        }
                    }
                }
            }
            ++scan;
        }
        if (!desired_calls.empty()) {
            if (!spans.empty()) {
                std::sort(spans.begin(), spans.end(),
                          [](const AttachCallSpan& a, const AttachCallSpan& b) { return a.start < b.start; });
                const AttachCallSpan first_span = spans.front();
                const size_t insert_pos = init_open + 1 + first_span.start;
                size_t indent_end = insert_pos;
                while (indent_end < body.size() && (body[indent_end] == ' ' || body[indent_end] == '\t')) {
                    ++indent_end;
                }
                const std::string call_indent = body.substr(insert_pos, indent_end - insert_pos);
                std::string inserted;
                for (const std::string& call : desired_calls) inserted += call_indent + call + "\n";
                for (auto it = spans.rbegin(); it != spans.rend(); ++it) {
                    const size_t abs_start = init_open + 1 + it->start;
                    const size_t abs_end = init_open + 1 + it->end;
                    if (abs_start <= body.size() && abs_end <= body.size() && abs_start <= abs_end) {
                        body.erase(abs_start, abs_end - abs_start);
                    }
                }
                if (insert_pos <= body.size()) body.insert(insert_pos, inserted);
            } else {
                const std::string init_indent = lineIndent(body, init_close);
                const std::string call_indent = init_indent + "    ";
                std::string inserted;
                for (const std::string& call : desired_calls) inserted += call_indent + call + "\n";
                const size_t line_begin = lineStart(body, init_close);
                bool own_line = true;
                for (size_t k = line_begin; k < init_close; ++k) {
                    if (body[k] != ' ' && body[k] != '\t') {
                        own_line = false;
                        break;
                    }
                }
                if (own_line) {
                    body.insert(line_begin, inserted);
                } else {
                    body.insert(init_close, "\n" + inserted + init_indent);
                }
            }
        }
    }

    if (!has_init && !new_declarations.empty()) {
        appendScriptClassLines(body, new_declarations);
        new_declarations.clear();
    }
    if (!has_init && !desired_calls.empty()) {
        std::string method = member_indent + "void init() {\n";
        if (needs_parent_init) method += member_indent + "    $::init();\n";
        for (const std::string& call : desired_calls) method += member_indent + "    " + call + "\n";
        method += member_indent + "}\n";
        appendScriptClassLines(body, method);
    } else if (has_init && needs_parent_init) {
        // 继承脚本类时先执行父类 init()，确保继承组件在挂载自有子组件前已创建。
        ensureParentInitCall(body);
    }
    if (!new_declarations.empty()) appendScriptClassLines(body, new_declarations);
    reorderScriptClassMethodsFirst(body);


    std::ofstream out(script_path, std::ios::binary);
    if (!out.is_open()) return false;
    out << ensureClassScriptPackageHeader(before + body + after, class_name);
    out.flush();
    return out.good();
}

bool savePdClassToScript(const std::filesystem::path& script_path, const std::string& class_name,
                         const core::Actor& actor,
                         const std::vector<const core::Component*>& excluded_components) {
    PdClassData data;
    data.has_scale = true;
    data.scale = actor.scale();
    data.has_physics = true;
    data.physics_enabled = actor.physics().enabled;
    data.motion = actor.physics().motion;
    data.manual_mass = actor.physics().manual_mass;
    data.mass = actor.physics().mass;
    data.linear_damping = actor.physics().linear_damping;
    data.angular_damping = actor.physics().angular_damping;
    data.lock_rotation = actor.physics().lock_rotation;

    const std::vector<std::shared_ptr<core::Component>>& actor_components = actor.components();
    std::map<const core::Component*, int> saved_index;
    for (const std::shared_ptr<core::Component>& component : actor_components) {
        if (!component) continue;
        if (std::find(excluded_components.begin(), excluded_components.end(), component.get()) !=
            excluded_components.end()) {
            continue;
        }
        PdComponentData comp;
        if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component.get())) {
            comp.kind = "static_mesh";
            comp.mesh = static_cast<int>(mesh->mesh());
            comp.mesh_asset_id = mesh->meshAssetId();
            comp.material_ids.clear();
            for (int i = 0; i < mesh->materialSlotCount(); ++i) {
                const core::MaterialSlot* slot = mesh->materialSlot(i);
                if (!slot) {
                    comp.material_ids.push_back(std::string());
                    continue;
                }
                const core::MaterialSlot effective =
                    i == 0 ? core::effectiveMaterialSlot(*slot, mesh->surface) : *slot;
                comp.material_ids.push_back(effective.material_id);
            }
            comp.material_id = comp.material_ids.empty() ? std::string() : comp.material_ids.front();
            const core::Surface& surface = mesh->surface;
            comp.pbr = surface.pbr;
            comp.metallic = surface.metallic;
            comp.roughness = surface.roughness;
            comp.occlusion = surface.occlusion;
            comp.emission = surface.emission;
            comp.bake_static = surface.bake_static;
            comp.cutoff = surface.cutoff;
            comp.color_map = surface.color_map;
            comp.normal_map = surface.normal_map;
            comp.orm_map = surface.orm_map;
        } else if (auto* collider = dynamic_cast<core::ColliderComponent*>(component.get())) {
            comp.kind = "collider";
            comp.generation_mode = static_cast<int>(collider->generationMode());
            comp.shape_kind = static_cast<int>(collider->shapeKind());
            comp.shape_preset = static_cast<int>(collider->shapePreset());
            comp.has_source_primitive = collider->hasSourcePrimitive();
            comp.source_primitive = static_cast<int>(collider->sourcePrimitive());
            comp.lod_level = collider->lodLevel();
            comp.hull_vertex_budget = collider->hullVertexBudget();
            comp.max_parts = collider->maxParts();
            comp.local_offset = collider->localOffset();
            comp.local_rotation = collider->localRotation();
            comp.local_scale = collider->localScale();
            comp.trigger = collider->trigger();
            comp.density = collider->density();
            comp.friction_static = collider->frictionStatic();
            comp.friction_dynamic = collider->frictionDynamic();
            comp.restitution = collider->restitution();
            comp.layer = collider->layer();
            comp.mask = collider->mask();
        } else if (auto* sound = dynamic_cast<core::SoundSourceComponent*>(component.get())) {
            comp.kind = "sound_source";
            comp.audio_asset = sound->audioAsset();
            comp.playback_mode = static_cast<int>(sound->playbackMode());
            comp.sound_volume = sound->volume();
            comp.start_offset = sound->startOffset();
            comp.start_delay = sound->startDelay();
            comp.pitch = sound->pitch();
            comp.min_distance = sound->minDistance();
            comp.max_distance = sound->maxDistance();
            comp.attenuation = sound->attenuationExponent();
            comp.auto_play = sound->autoPlay();
            comp.loop = sound->loop();
            comp.local_offset = sound->localOffset();
            comp.local_rotation = sound->localRotation();
            comp.local_scale = sound->localScale();
        } else {
            continue;
        }
        const core::Component* parent = component->parent();
        if (parent) {
            const auto it = saved_index.find(parent);
            if (it != saved_index.end()) comp.parent_index = it->second;
        }
        saved_index[component.get()] = static_cast<int>(data.components.size());
        data.components.push_back(std::move(comp));
    }
    return writePdScriptClassData(script_path, class_name, data);
}

void applyPdClassToActor(core::Actor& actor, const PdClassData& data, core::World* mesh_world) {
    if (data.has_scale) actor.setScale(data.scale);
    if (data.has_physics) {
        core::ActorPhysics& physics = actor.physics();
        physics.enabled = data.physics_enabled;
        physics.motion = data.motion;
        physics.manual_mass = data.manual_mass;
        physics.mass = data.mass;
        physics.linear_damping = data.linear_damping;
        physics.angular_damping = data.angular_damping;
        physics.lock_rotation = data.lock_rotation;
    }
    if (data.components.empty()) return;
    std::vector<core::Component*> added;
    for (const PdComponentData& comp_data : data.components) {
        std::shared_ptr<core::Component> component;
        if (comp_data.kind == "static_mesh") {
            auto mesh = std::make_shared<core::StaticMeshComponent>(
                static_cast<core::PrimitiveKind>(std::clamp(comp_data.mesh, 0, core::primitiveKindCount() - 1)));
            core::Surface& surface = mesh->surface;
            surface.pbr = comp_data.pbr;
            surface.metallic = comp_data.metallic;
            surface.roughness = comp_data.roughness;
            surface.occlusion = comp_data.occlusion;
            surface.emission = comp_data.emission;
            surface.bake_static = comp_data.bake_static;
            surface.cutoff = comp_data.cutoff;
            surface.color_map = comp_data.color_map;
            surface.normal_map = comp_data.normal_map;
            surface.orm_map = comp_data.orm_map;
            if (!comp_data.mesh_asset_id.empty()) {
                if (mesh_world) {
                    std::string error;
                    if (!mesh_world->setMeshAsset(*mesh, comp_data.mesh_asset_id, &error)) {
                        mesh->setMeshResource(nullptr, comp_data.mesh_asset_id);
                        LOG_FILE_WARN("class mesh asset load failed: {}: {}", comp_data.mesh_asset_id, error);
                    }
                } else {
                    mesh->setMeshResource(nullptr, comp_data.mesh_asset_id);
                }
            }
            std::vector<std::string> material_ids = comp_data.material_ids;
            if (material_ids.empty() && !comp_data.material_id.empty()) {
                material_ids.push_back(comp_data.material_id);
            }
            for (size_t i = 0; i < material_ids.size(); ++i) {
                core::MaterialSlot* slot = mesh->materialSlot(static_cast<int>(i));
                if (!slot) break;
                slot->material_id = material_ids[i];
                slot->clearOverrides();
            }
            component = mesh;
        } else if (comp_data.kind == "collider") {
            auto collider = std::make_shared<core::ColliderComponent>();
            collider->setGenerationMode(static_cast<core::ColliderGenerationMode>(comp_data.generation_mode));
            collider->setShapePreset(static_cast<core::ColliderShapePreset>(
                std::clamp(comp_data.shape_preset, 0, static_cast<int>(core::ColliderShapePreset::Cylinder))));
            if (comp_data.has_source_primitive) {
                collider->setSourcePrimitive(static_cast<core::PrimitiveKind>(
                    std::clamp(comp_data.source_primitive, 0, core::primitiveKindCount() - 1)));
            }
            collider->setLodLevel(comp_data.lod_level);
            collider->setHullVertexBudget(comp_data.hull_vertex_budget);
            collider->setMaxParts(comp_data.max_parts);
            collider->setLocalOffset(comp_data.local_offset);
            collider->setLocalRotation(comp_data.local_rotation);
            collider->setLocalScale(comp_data.local_scale);
            collider->setTrigger(comp_data.trigger);
            collider->setDensity(comp_data.density);
            collider->setFrictionStatic(comp_data.friction_static);
            collider->setFrictionDynamic(comp_data.friction_dynamic);
            collider->setRestitution(comp_data.restitution);
            collider->setLayer(comp_data.layer);
            collider->setMask(comp_data.mask);
            component = collider;
        } else if (comp_data.kind == "sound_source") {
            auto sound = std::make_shared<core::SoundSourceComponent>();
            sound->setAudioAsset(comp_data.audio_asset);
            sound->setPlaybackMode(static_cast<core::SoundPlaybackMode>(comp_data.playback_mode));
            sound->setVolume(comp_data.sound_volume);
            sound->setStartOffset(comp_data.start_offset);
            sound->setStartDelay(comp_data.start_delay);
            sound->setPitch(comp_data.pitch);
            sound->setMinDistance(comp_data.min_distance);
            sound->setMaxDistance(comp_data.max_distance);
            sound->setAttenuationExponent(comp_data.attenuation);
            sound->setAutoPlay(comp_data.auto_play);
            sound->setLoop(comp_data.loop);
            sound->setLocalOffset(comp_data.local_offset);
            sound->setLocalRotation(comp_data.local_rotation);
            sound->setLocalScale(comp_data.local_scale);
            component = sound;
        } else {
            added.push_back(nullptr);
            continue;
        }
        core::Component* raw = actor.addComponent(component);
        if (raw && comp_data.parent_index >= 0 && comp_data.parent_index < static_cast<int>(added.size()) &&
            added[comp_data.parent_index]) {
            actor.attachComponent(raw, added[comp_data.parent_index], false);
        }
        added.push_back(raw);
    }
}

}  // namespace editor
}  // namespace cec
