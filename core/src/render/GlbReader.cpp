// winrt 头文件在 C++17 下会间接包含已弃用的 <experimental/coroutine>，
// 新版 MSVC 会因此触发 STL1011 静态断言；在包含 winrt 前关闭该弃用报错。
#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif

#include "render/GlbReader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace cec {
namespace core {
namespace detail_glb {

using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Apartment {
    bool initialized = false;
    Apartment() {
        try {
            winrt::init_apartment();
            initialized = true;
        } catch (const winrt::hresult_error& e) {
            if (e.code() != static_cast<int32_t>(0x80010106)) throw;
        }
    }
    ~Apartment() {
        if (initialized) {
            winrt::clear_factory_cache();
            winrt::uninit_apartment();
        }
    }
};

unsigned integer(double n) {
    require(n >= 0 && n <= 4294967295.0 && n == std::floor(n), "Invalid GLB integer");
    return static_cast<unsigned>(n);
}

unsigned number(const JsonObject& obj, const wchar_t* name, unsigned fallback = 0) {
    return obj.HasKey(name) ? integer(obj.GetNamedNumber(name)) : fallback;
}

JsonArray array(const JsonObject& obj, const wchar_t* name) {
    return obj.HasKey(name) ? obj.GetNamedArray(name) : JsonArray();
}

float scalar(double value) {
    const float f = static_cast<float>(value);
    require(std::isfinite(f), "Invalid GLB float");
    return f;
}

Vec4 vector(const JsonObject& obj, const wchar_t* key, unsigned size, Vec4 fallback) {
    if (!obj.HasKey(key)) return fallback;
    const auto a = obj.GetNamedArray(key);
    require(a.Size() == size, "Invalid GLB vector");
    return Vec4(scalar(a.GetNumberAt(0)), scalar(a.GetNumberAt(1)), scalar(a.GetNumberAt(2)),
                size == 4 ? scalar(a.GetNumberAt(3)) : 0);
}

Mat4 nodeTransform(const JsonObject& node) {
    if (node.HasKey(L"matrix")) {
        const auto m = node.GetNamedArray(L"matrix");
        require(m.Size() == 16 && !node.HasKey(L"translation") && !node.HasKey(L"scale") && !node.HasKey(L"rotation"),
                "Invalid GLB matrix");
        Mat4 out;
        for (unsigned i = 0; i < 16; ++i) out.m[i % 4][i / 4] = scalar(m.GetNumberAt(i));
        require(out.m[3][0] == 0 && out.m[3][1] == 0 && out.m[3][2] == 0 && out.m[3][3] == 1, "Non-affine GLB node");
        return out;
    }
    const Vec3 p = vector(node, L"translation", 3, Vec4()).xyz();
    const Vec3 s = vector(node, L"scale", 3, Vec4(1, 1, 1, 0)).xyz();
    const Vec4 r = vector(node, L"rotation", 4, Vec4(0, 0, 0, 1));
    require(std::fabs(dot(r.xyz(), r.xyz()) + r.w * r.w - 1) < 0.002f, "Invalid GLB quaternion");
    const auto q = normalizeQuat(Quat(r.w, r.x, r.y, r.z));
    Mat4 out = Mat4::translation(p);
    const Vec3 axes[] = {q.rotate(Vec3(s.x, 0, 0)), q.rotate(Vec3(0, s.y, 0)), q.rotate(Vec3(0, 0, s.z))};
    for (unsigned i = 0; i < 3; ++i) {
        out.m[0][i] = axes[i].x;
        out.m[1][i] = axes[i].y;
        out.m[2][i] = axes[i].z;
    }
    return out;
}

struct Accessor {
    const unsigned char* data = nullptr;
    unsigned count = 0, stride = 0, bytes = 0;
    unsigned index(unsigned i) const {
        unsigned value = 0;
        std::memcpy(&value, data + size_t(i) * stride, bytes);
        return value;
    }
    Vec4 read(unsigned i) const {
        float f[4] = {};
        std::memcpy(f, data + size_t(i) * stride, bytes);
        return Vec4(f[0], f[1], f[2], f[3]);
    }
};

struct Reader {
    JsonArray views, accessors, nodes, meshes;
    const unsigned char* bin = nullptr;
    unsigned size = 0;
    std::vector<bool> visited;
    MeshAsset result;
    int default_slot = -1;
    unsigned material_count = 0;

    Accessor accessor(unsigned index, unsigned components) const {
        const auto a = accessors.GetObjectAt(index);
        require(a.HasKey(L"bufferView") && !a.HasKey(L"sparse") && !a.GetNamedBoolean(L"normalized", false),
                "Sparse or normalized GLB accessor not supported");
        const auto view = views.GetObjectAt(number(a, L"bufferView"));
        const unsigned base = number(view, L"byteOffset"), length = number(view, L"byteLength");
        require(number(view, L"buffer", ~0u) == 0 && base <= size && length <= size - base, "Invalid GLB buffer view");
        const auto type = a.GetNamedString(L"type");
        const unsigned component = number(a, L"componentType");
        const wchar_t* names[] = {L"", L"SCALAR", L"VEC2", L"VEC3", L"VEC4"};
        require(type == names[components], "Unexpected GLB attribute dimension");
        require(components == 1 ? (component == 5121 || component == 5123 || component == 5125) : component == 5126,
                "Unsupported GLB component type");
        const unsigned unit = component == 5121 ? 1 : component == 5123 ? 2 : 4;
        const unsigned bytes = components * unit, stride = number(view, L"byteStride", bytes);
        const unsigned start = number(a, L"byteOffset"), count = number(a, L"count");
        require(count && stride >= bytes && stride <= 252 && stride % unit == 0 && (base + start) % unit == 0 &&
                start <= length && bytes <= length - start && count - 1 <= (length - start - bytes) / stride,
                "GLB accessor exceeds buffer view");
        return {bin + base + start, count, stride, bytes};
    }

    JsonArray textures;
    std::string texture(const JsonObject& info) const {
        require(number(info, L"texCoord") == 0, "Only TEXCOORD_0 is supported");
        const auto tex = textures.GetObjectAt(number(info, L"index", ~0u));
        const unsigned source = number(tex, L"source", ~0u);
        require(source < result.images.size(), "Invalid GLB image reference");
        return "glb:image/" + std::to_string(source);
    }

    void material(const JsonObject& m) {
        const auto p = m.HasKey(L"pbrMetallicRoughness") ? m.GetNamedObject(L"pbrMetallicRoughness") : JsonObject();
        const auto mode = m.GetNamedString(L"alphaMode", L"OPAQUE");
        require(mode == L"OPAQUE" || mode == L"MASK", "Blended GLB transparency not supported");
        MaterialSlot slot;
        slot.material_id = "builtin:mesh_pbr";
        slot.setParam("base_color", vector(p, L"baseColorFactor", 4, Vec4(1, 1, 1, 1)));
        slot.setParam("two_sided", Vec4(m.GetNamedBoolean(L"doubleSided", false) ? 1.0f : 0.0f, 0, 0, 0));
        if (mode == L"MASK") slot.setParam("cutoff", Vec4(scalar(m.GetNamedNumber(L"alphaCutoff", 0.5)), 0, 0, 0));
        if (p.HasKey(L"baseColorTexture")) slot.setTexture("color_map", texture(p.GetNamedObject(L"baseColorTexture")));
        if (p.HasKey(L"metallicRoughnessTexture"))
            slot.setTexture("orm_map", texture(p.GetNamedObject(L"metallicRoughnessTexture")));
        if (m.HasKey(L"normalTexture")) {
            const auto info = m.GetNamedObject(L"normalTexture");
            const float scale = scalar(info.GetNamedNumber(L"scale", 1.0));
            slot.setTexture("normal_map", texture(info));
            slot.setParam("normal_scale", Vec4(scale, scale, 1, 1));
        }
        if (m.HasKey(L"occlusionTexture")) {
            const auto info = m.GetNamedObject(L"occlusionTexture");
            slot.setTexture("occlusion_map", texture(info));
            slot.setParam("occlusion", Vec4(scalar(info.GetNamedNumber(L"strength", 1.0)), 0, 0, 0));
        }
        if (m.HasKey(L"emissiveTexture")) slot.setTexture("emission_map", texture(m.GetNamedObject(L"emissiveTexture")));
        slot.setParam("metallic", Vec4(scalar(p.GetNamedNumber(L"metallicFactor", 1.0)), 0, 0, 0));
        slot.setParam("roughness", Vec4(scalar(p.GetNamedNumber(L"roughnessFactor", 1.0)), 0, 0, 0));
        slot.setParam("emission_color", vector(m, L"emissiveFactor", 3, Vec4()));
        result.materials.push_back(std::move(slot));
    }

    using VertexStreams = std::map<std::array<unsigned, 4>, unsigned>;

    void primitive(const JsonObject& part, const Mat4& model, VertexStreams& streams) {
        require(number(part, L"mode", 4) == 4 && !part.HasKey(L"targets"), "Expected static triangle primitives");
        const auto attrs = part.GetNamedObject(L"attributes");
        const auto pos = accessor(number(attrs, L"POSITION", ~0u), 3);
        auto optional = [&](const wchar_t* key, unsigned components) {
            if (!attrs.HasKey(key)) return Accessor{};
            const auto a = accessor(number(attrs, key), components);
            require(a.count == pos.count, "Mismatched GLB attribute lengths");
            return a;
        };
        const auto normal = optional(L"NORMAL", 3), uv = optional(L"TEXCOORD_0", 2), tangent = optional(L"TANGENT", 4);
        const auto indices = part.HasKey(L"indices") ? accessor(number(part, L"indices"), 1) : Accessor{};
        const unsigned count = indices.data ? indices.count : pos.count;
        auto& mesh = result.mesh;
        const std::array<unsigned, 4> key = {number(attrs, L"POSITION", ~0u), number(attrs, L"NORMAL", ~0u),
                                             number(attrs, L"TEXCOORD_0", ~0u), number(attrs, L"TANGENT", ~0u)};
        const auto [stream, fresh] = streams.emplace(key, static_cast<unsigned>(mesh.vertices.size()));
        require(count % 3 == 0 && (!fresh || pos.count <= 4000000 - mesh.vertices.size()) &&
                count <= 12000000 - mesh.indices.size() && result.parts.size() < 65536,
                "Invalid GLB triangle count or resource budget exceeded");
        Mat4 nm;
        const float sign = Mesh::normalMatrix(model, nm);
        require(sign != 0, "Singular GLB node");
        const unsigned base = stream->second;
        const unsigned first = static_cast<unsigned>(mesh.indices.size());
        result.has_uv = result.has_uv || uv.data != nullptr;
        if (fresh) for (unsigned i = 0; i < pos.count; ++i) {
            Vertex v(model.transformPoint(pos.read(i).xyz()), normal.data ? nm.transformVector(normal.read(i).xyz()) : Vec3());
            if (uv.data) {
                const Vec4 tex = uv.read(i);
                v.uv = Vec2(tex.x, tex.y);
                if (tangent.data) {
                    const Vec4 t = tangent.read(i);
                    v.tangent = Vec4(model.transformVector(t.xyz()), sign * t.w);
                }
            } else v.tangent = Vec4(0, 0, 0, 1);
            mesh.vertices.push_back(v);
        }
        for (unsigned i = 0; i < count; ++i) {
            const unsigned id = indices.data ? indices.index(i) : i;
            require(id < pos.count, "GLB index outside primitive");
            mesh.indices.push_back(base + id);
            if (sign < 0 && i % 3 == 2) std::swap(mesh.indices[first + i], mesh.indices[first + i - 1]);
        }
        unsigned slot;
        if (part.HasKey(L"material")) {
            slot = number(part, L"material");
            require(slot < material_count, "Invalid GLB material slot");
        } else {
            if (default_slot < 0) {
                default_slot = static_cast<int>(result.materials.size());
                material(JsonObject());
                result.slot_ids.push_back("default");
            }
            slot = static_cast<unsigned>(default_slot);
        }
        require(uv.data || result.materials[slot].textures.empty(), "GLB textured primitive requires TEXCOORD_0");
        result.parts.push_back({first, count, slot});
    }

    void node(unsigned id, const Mat4& parent, unsigned depth) {
        require(depth <= 128 && id < visited.size() && !visited[id], "Invalid GLB node, cycle or multiple parents");
        visited[id] = true;
        const auto n = nodes.GetObjectAt(id);
        require(!n.HasKey(L"skin") && !n.HasKey(L"weights"), "Skinned or morph GLB not supported");
        const auto model = parent * nodeTransform(n);
        if (n.HasKey(L"mesh")) {
            auto parts = meshes.GetObjectAt(number(n, L"mesh")).GetNamedArray(L"primitives");
            VertexStreams streams;
            for (unsigned i = 0; i < parts.Size(); ++i) {
                try {
                    primitive(parts.GetObjectAt(i), model, streams);
                } catch (const std::exception& e) {
                    throw std::runtime_error("GLB node " + std::to_string(id) + ", primitive " + std::to_string(i) + ": " + e.what());
                }
            }
        }
        auto children = array(n, L"children");
        for (unsigned i = 0; i < children.Size(); ++i) node(integer(children.GetNumberAt(i)), model, depth + 1);
    }

    void decode(const JsonObject& doc) {
        require(doc.GetNamedObject(L"asset").GetNamedString(L"version") == L"2.0" &&
                !array(doc, L"extensionsRequired").Size() && !array(doc, L"animations").Size(),
                "Expected static GLB 2.0 without required extensions");
        const auto buffers = doc.GetNamedArray(L"buffers");
        require(buffers.Size() == 1 && !buffers.GetObjectAt(0).HasKey(L"uri"), "Expected a single embedded GLB buffer");
        const auto declared = number(buffers.GetObjectAt(0), L"byteLength");
        require(declared <= size && size - declared <= 3, "Invalid GLB binary length");
        size = declared;
        views = doc.GetNamedArray(L"bufferViews");
        accessors = doc.GetNamedArray(L"accessors");
        nodes = doc.GetNamedArray(L"nodes");
        meshes = doc.GetNamedArray(L"meshes");
        textures = array(doc, L"textures");
        const auto images = array(doc, L"images");
        require(images.Size() <= 4096, "Too many GLB images");
        size_t image_bytes = 0;
        for (unsigned i = 0; i < images.Size(); ++i) {
            const auto image = images.GetObjectAt(i);
            const auto mime = image.GetNamedString(L"mimeType");
            require(!image.HasKey(L"uri") && (mime == L"image/png" || mime == L"image/jpeg"),
                    "Expected embedded GLB PNG or JPEG");
            const auto view = views.GetObjectAt(number(image, L"bufferView", ~0u));
            const auto offset = number(view, L"byteOffset"), bytes = number(view, L"byteLength");
            image_bytes += bytes;
            require(number(view, L"buffer", ~0u) == 0 && offset <= size && bytes && bytes <= size - offset &&
                    image_bytes <= 128 * 1024 * 1024, "Invalid GLB image data or image budget exceeded");
            result.images.emplace_back(bin + offset, bin + offset + bytes);
        }
        const auto materials = array(doc, L"materials");
        material_count = materials.Size();
        require(material_count <= 4096 && nodes.Size() <= 65536, "Too many GLB materials or nodes");
        std::map<std::string, unsigned> occurrences;
        for (unsigned i = 0; i < material_count; ++i) {
            const auto source = materials.GetObjectAt(i);
            material(source);
            const auto name = winrt::to_string(source.GetNamedString(L"name", L""));
            require(name.size() <= 1024 && name.find_first_of("\r\n\0", 0, 3) == std::string::npos, "Invalid GLB material name");
            const auto identity = name.empty() ? "unnamed:" + materialSlotKey(result.materials.back()) : "name:" + name;
            result.slot_ids.push_back(std::to_string(occurrences[identity]++) + ":" + identity);
        }
        const auto roots = doc.GetNamedArray(L"scenes").GetObjectAt(number(doc, L"scene")).GetNamedArray(L"nodes");
        visited.resize(nodes.Size());
        for (unsigned i = 0; i < roots.Size(); ++i) node(integer(roots.GetNumberAt(i)), Mat4(), 0);
        require(!result.parts.empty(), "GLB scene contains no triangle meshes");
    }
};

}  // namespace detail_glb

bool readStaticGlb(const std::string& path, MeshAsset* out, std::string* error) {
    using namespace detail_glb;
    if (error) error->clear();
    if (!out) return false;
    try {
        std::ifstream file(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
        const auto length = file.tellg();
        require(file && length >= 28 && length <= 256 * 1024 * 1024, "Missing GLB or invalid file size");
        file.seekg(0);
        std::uint32_t header[5] = {};
        file.read(reinterpret_cast<char*>(header), sizeof(header));
        require(file && header[0] == 0x46546c67 && header[1] == 2 && header[2] == length && header[4] == 0x4e4f534a &&
                header[3] <= header[2] - 28 && header[3] % 4 == 0 && header[3] <= 16 * 1024 * 1024, "Invalid GLB header");
        std::string json(header[3], ' ');
        file.read(json.data(), header[3]);
        std::uint32_t chunk[2] = {};
        file.read(reinterpret_cast<char*>(chunk), sizeof(chunk));
        require(file && chunk[1] == 0x004e4942 && chunk[0] == header[2] - 28 - header[3] && chunk[0] % 4 == 0,
                "Invalid GLB binary chunk");
        std::vector<unsigned char> bin(chunk[0]);
        file.read(reinterpret_cast<char*>(bin.data()), chunk[0]);
        require(file.good(), "Incomplete GLB binary chunk");
        Apartment apartment;
        Reader reader;
        reader.bin = bin.data();
        reader.size = chunk[0];
        reader.decode(JsonObject::Parse(winrt::to_hstring(json)));
        *out = std::move(reader.result);
        return true;
    } catch (const winrt::hresult_error& e) {
        if (error) *error = "GLB JSON: " + winrt::to_string(e.message());
    } catch (const std::exception& e) {
        if (error) *error = e.what();
    }
    return false;
}

}  // namespace core
}  // namespace cec
