#include "render/Lighting.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

#include "render/MeshAsset.h"
#include "scene/World.h"

namespace cec {
namespace core {

Vec3 temperatureTint(float kelvin) {
    const float t = clampf(kelvin, 1000, 20000) / 100;
    const float r = t <= 66 ? 1 : 1.29294f * std::pow(t - 60, -0.133205f);
    const float g = t <= 66 ? 0.39008f * std::log(t) - 0.63184f : 1.12989f * std::pow(t - 60, -0.075515f);
    const float b = t >= 66 ? 1 : t <= 19 ? 0 : 0.54321f * std::log(t - 10) - 1.19625f;
    return decodeColor(Vec3(clampf(r, 0, 1), clampf(g, 0, 1), clampf(b, 0, 1)));
}

float physicalIlluminance(float candela, float distance, float radius, float source_radius) {
    const float fade = 1 - smoothstepf(clampf((distance / std::max(radius, 0.001f) - 0.8f) * 5, 0, 1));
    return candela * fade / std::max({distance * distance, source_radius * source_radius, 0.0001f});
}

namespace detail_lighting { unsigned long long signature(const World& world); }

void applyLighting(const World& world, ShadeEnv& env) {
    const auto& sky = world.sky();
    env.asset_root = world.asset_root;
    env.sky_visible = sky.enabled;
    env.environment_map = sky.environment_map;
    env.environment_rotation = sky.rotation * kDegToRad;
    env.environment_strength = sky.independent ? sky.skylight : (env.sun.enabled ? 1.0f : 0.0f);
    if (sky.independent) {
        env.ambient_sky = Vec3(0.36f, 0.46f, 0.64f) * sky.skylight;
        env.ambient_ground = Vec3(0.13f, 0.11f, 0.09f) * sky.skylight;
    }
    if (env.sun.enabled && env.sun.physical) {
        env.sun.intensity = env.sun.lux;
        env.sun.color = env.sun.color * temperatureTint(env.sun.kelvin);
    }
    for (auto& light : env.lights) {
        if (!light.physical || light.type == LightType::Directional) continue;
        light.intensity = light.candela;
        light.color = light.color * temperatureTint(light.kelvin);
    }
    if (world.probes.data.size() == ProbeVolume::count && !world.probes.baking &&
        world.probes.signature == detail_lighting::signature(world)) env.probes = &world.probes;
}

namespace detail_lighting {

struct Key {
    unsigned long long hash = 14695981039346656037ull;
    void add(const std::string& s) {
        for (unsigned char c : s) hash = (hash ^ c) * 1099511628211ull;
        hash = (hash ^ 255) * 1099511628211ull;
    }
    void add(float n) {
        unsigned value = static_cast<unsigned>(static_cast<int>(std::round(clampf(n, -200000, 200000) * 10000)));
        hash = (hash ^ value) * 1099511628211ull;
    }
    void add(Vec3 v) { add(v.x); add(v.y); add(v.z); }
};

unsigned long long signature(const World& world) {
    Key k;
    k.add(world.terrain().sizeX()); k.add(world.terrain().sizeZ());
    for (float h : world.terrain().heights()) k.add(h);
    k.add(world.sky().independent); k.add(world.sky().skylight); k.add(world.sky().environment_map);
    k.add(world.sky().rotation);
    for (const MaterialSlot& slot : world.terrainMaterials().slots()) k.add(materialSlotKey(slot));
    {
        const int layers = world.terrainMaterials().slotCount();
        const int cells = world.terrainMaterials().cellCount();
        for (int layer = 1; layer < layers; ++layer) {
            const float* weights = world.terrainMaterials().layerWeights(layer);
            for (int cell = 0; weights && cell < cells; ++cell) k.add(weights[cell]);
        }
    }
    for (const auto& actor : world.actors()) if (actor) for (const auto& component : actor->components()) {
        const auto* c = dynamic_cast<const StaticMeshComponent*>(component.get());
        if (!c || !c->surface.bake_static) continue;
        const auto& m = c->surface;
        k.add(c->meshAssetId().empty() ? primitiveKindKey(c->mesh()) : c->meshAssetId());
        if (const auto& asset = c->meshAsset()) k.add(std::to_string(asset->content_id));
        const Mat4 model = c->worldTransformMatrix(*actor);
        for (const auto& row : model.m) for (float value : row) k.add(value);
        k.add(static_cast<float>(c->materialSlotCount()));
        k.add(materialSlotKey(effectiveMaterialSlot(c->material, m)));
        for (int i = 1; i < c->materialSlotCount(); ++i) k.add(materialSlotKey(*c->materialSlot(i)));
        k.add(actor->color()); k.add(m.emission); k.add(m.metallic);
        k.add(m.roughness); k.add(m.occlusion); k.add(m.pbr); k.add(m.cutoff);
        k.add(m.color_map); k.add(m.normal_map); k.add(m.orm_map);
    }
    for (const auto& l : world.lights()) {
        k.add(static_cast<int>(l.type)); k.add(l.position); k.add(l.direction); k.add(l.color);
        k.add(l.physical); k.add(l.candela); k.add(l.kelvin); k.add(l.intensity); k.add(l.radius);
        k.add(l.cone_angle); k.add(l.inner_cone); k.add(l.source_radius); k.add(l.attenuation);
    }
    return k.hash;
}

Vec3 gridPosition(int i, Vec3 origin, Vec3 spacing) {
    return origin + spacing * Vec3(float(i % ProbeVolume::nx), float(i / (ProbeVolume::nx * ProbeVolume::nz)),
                                   float((i / ProbeVolume::nx) % ProbeVolume::nz));
}

struct Block { Aabb box; Vec3 albedo; float emission; };

LightProbe capture(Vec3 p, const World& world, const std::vector<Block>& blocks, const ShadeEnv& env) {
    LightProbe result{};
    Vec3 diffuse;
    Vec3 face[6] = {};
    float hits[6] = {}, weights[6] = {};
    const Vec3 axes[] = {Vec3(1,0,0),Vec3(-1,0,0),Vec3(0,1,0),Vec3(0,-1,0),Vec3(0,0,1),Vec3(0,0,-1)};
    constexpr int samples = 64;
    int blocked = 0;
    for (int j = 0; j < samples; ++j) {
        const float y = 1 - (2.0f * j + 1) / samples, a = j * 2.39996323f, r = std::sqrt(1 - y*y);
        const Vec3 d(r * std::cos(a), y, r * std::sin(a));
        const Block* hit = nullptr;
        float t = 48;
        for (const auto& b : blocks) {
            float test;
            if (rayAabb({p, d}, b.box, &test) && test < t) { hit = &b; t = test; }
        }
        bool ground = false;
        for (float s = 0.35f; s < t; s = s * 1.25f + 0.2f) {
            const auto q = p + d * s;
            if (q.y < world.terrain().worldHeight(q.x, q.z)) { ground = true; hit = nullptr; t = s; break; }
        }
        Vec3 radiance;
        if (ground || hit) {
            ++blocked;
            const Vec3 q = p + d * t;
            Vec3 incoming = Vec3(world.sky().independent ? world.sky().skylight * 0.22f : 0.16f);
            for (const auto& l : env.lights) {
                const float dist = length(l.position - q);
                if (dist > l.radius) continue;
                const float power = l.physical ? physicalIlluminance(l.intensity, dist, l.radius, l.source_radius) :
                    l.intensity * std::pow(std::max(0.0f, 1 - dist / l.radius), l.attenuation);
                incoming += l.color * (0.16f * power);
            }
            radiance = (hit ? hit->albedo : Vec3(0.23f,0.21f,0.16f)) *
                       (incoming + Vec3(hit ? hit->emission : 0)) * (1 / (1 + t * 0.04f));
            diffuse += radiance;
        }
        for (int f = 0; f < 6; ++f) {
            const float w = std::pow(std::max(0.0f, dot(d, axes[f])), 5.0f);
            weights[f] += w;
            if (ground || hit) { face[f] += radiance * w; hits[f] += w; }
        }
    }
    result.diffuse = Vec4(diffuse / float(samples), 1.0f - float(blocked) / samples);
    for (int f = 0; f < 6; ++f) result.faces[f] = Vec4(face[f] / weights[f], hits[f] / weights[f]);
    return result;
}

}  // namespace detail_lighting

Vec3 ProbeVolume::position(int i) const { return detail_lighting::gridPosition(i, origin, spacing); }
void ProbeVolume::cancel() { pending_.clear(); progress = 0; baking = false; }
void ProbeVolume::clear() { *this = ProbeVolume{}; }
void ProbeVolume::validate(const World& world) {
    if (data.empty() && !baking) return;
    const auto key = detail_lighting::signature(world);
    stale = !data.empty() && signature != key;
    if (baking && pending_key_ != key) cancel();
}
void ProbeVolume::begin(const World& world, Vec3 focus, float radius, bool local) {
    validate(world);
    const bool patch = local && valid();
    radius = clampf(radius, 2, 512);
    next_origin_ = patch ? origin : focus - Vec3(radius, -0.3f, radius);
    next_spacing_ = patch ? spacing : Vec3(radius * 2 / (nx - 1), std::max(1.0f, radius / 8), radius * 2 / (nz - 1));
    local_center_ = focus;
    local_radius_ = patch ? radius : 0;
    pending_ = patch ? data : std::vector<LightProbe>(count);
    pending_key_ = detail_lighting::signature(world);
    progress = 0;
    baking = true;
}
void ProbeVolume::advance(const World& world, int budget) {
    if (!baking || budget <= 0) return;
    validate(world);
    if (!baking) return;
    std::vector<detail_lighting::Block> blocks;
    for (const auto& a : world.actors()) if (a) for (const auto& component : a->components()) {
        const auto* c = dynamic_cast<const StaticMeshComponent*>(component.get());
        if (!c || !c->surface.bake_static) continue;
        const auto& asset = c->meshAsset();
        const Aabb local = asset ? asset->bounds : world.resolveMesh(*c).bounds();
        const Mat4 model = c->worldTransformMatrix(*a);
        const Vec3 first = model.transformPoint(local.min);
        Aabb box{first, first};
        for (int i = 1; i < 8; ++i) {
            const Vec3 corner((i & 1) ? local.max.x : local.min.x, (i & 2) ? local.max.y : local.min.y,
                              (i & 4) ? local.max.z : local.min.z);
            box.grow(model.transformPoint(corner));
        }
        blocks.push_back({box, Vec3(1.0f), c->surface.emission});
    }
    const auto env = world.makeShadeEnv(next_origin_);
    while (progress < count && budget > 0) {
        const int i = progress++;
        const Vec3 p = detail_lighting::gridPosition(i, next_origin_, next_spacing_);
        if (local_radius_ > 0 && length(p - local_center_) > local_radius_) continue;
        pending_[i] = detail_lighting::capture(p, world, blocks, env);
        --budget;
    }
    if (progress == count) {
        data.swap(pending_); pending_.clear(); origin = next_origin_; spacing = next_spacing_;
        revision = nextRenderId(); signature = pending_key_; baking = stale = false;
    }
}

namespace detail_lighting {

void writeMaterialSlot(std::ostream& out, const MaterialSlot& slot) {
    out << std::quoted(slot.material_id) << ' ' << slot.params.size();
    for (const MaterialParamOverride& item : slot.params) {
        out << ' ' << std::quoted(item.name) << ' ' << item.value.x << ' ' << item.value.y << ' ' << item.value.z << ' '
            << item.value.w;
    }
    out << ' ' << slot.textures.size();
    for (const MaterialTextureOverride& item : slot.textures) {
        out << ' ' << std::quoted(item.name) << ' ' << std::quoted(item.path);
    }
}

bool readMaterialSlot(std::istream& in, MaterialSlot* slot) {
    if (!slot) return false;
    MaterialSlot loaded;
    size_t param_count = 0;
    size_t texture_count = 0;
    if (!(in >> std::quoted(loaded.material_id) >> param_count) || param_count > 64) return false;
    for (size_t i = 0; i < param_count; ++i) {
        MaterialParamOverride item;
        if (!(in >> std::quoted(item.name) >> item.value.x >> item.value.y >> item.value.z >> item.value.w)) return false;
        loaded.params.push_back(std::move(item));
    }
    if (!(in >> texture_count) || texture_count > 64) return false;
    for (size_t i = 0; i < texture_count; ++i) {
        MaterialTextureOverride item;
        if (!(in >> std::quoted(item.name) >> std::quoted(item.path))) return false;
        loaded.textures.push_back(std::move(item));
    }
    if (loaded.material_id == "builtin:terrain") loaded.material_id = "builtin:terrain_default";
    *slot = std::move(loaded);
    return true;
}

}  // namespace detail_lighting

void writeLighting(std::ostream& out, const World& world) {
    const auto& sun = world.sun(); const auto& sky = world.sky();
    out << "lighting " << sun.physical << ' ' << sun.lux << ' ' << sun.kelvin << ' ' << sun.angular_diameter << ' '
        << sky.independent << ' ' << sky.skylight << ' ' << sky.rotation << ' ' << std::quoted(sky.environment_map) << '\n';
    for (const auto& l : world.lights()) out << "emitter " << l.physical << ' ' << l.candela << ' ' << l.kelvin << ' '
        << l.source_radius << ' ' << l.inner_cone << '\n';
    for (const auto& a : world.actors()) if (a) for (const auto& c : a->components()) {
        const auto* mesh = dynamic_cast<const StaticMeshComponent*>(c.get());
        if (!mesh) continue;
        const auto& m = mesh->surface;
        out << "surface " << m.pbr << ' ' << m.metallic << ' ' << m.roughness << ' ' << m.occlusion << ' ' << m.emission
            << ' ' << m.bake_static << ' ' << m.cutoff << ' ' << std::quoted(m.color_map) << ' ' << std::quoted(m.normal_map)
            << ' ' << std::quoted(m.orm_map) << '\n';
    }
    // v18 沿用 v17 的材质行，组件内按槽序排列，槽 0 保留旧 Surface 回退。
    out << "terrain_material ";
    detail_lighting::writeMaterialSlot(out, world.terrainMaterial());
    out << '\n';
    for (const auto& a : world.actors()) if (a) for (const auto& c : a->components()) {
        const auto* mesh = dynamic_cast<const StaticMeshComponent*>(c.get());
        if (!mesh) continue;
        out << "surface_material ";
        detail_lighting::writeMaterialSlot(out, effectiveMaterialSlot(mesh->material, mesh->surface));
        out << '\n';
        for (int i = 1; i < mesh->materialSlotCount(); ++i) {
            out << "surface_material ";
            detail_lighting::writeMaterialSlot(out, *mesh->materialSlot(i));
            out << '\n';
        }
    }
    // 地形多材质层（材质槽 + 涂抹权重）位于材质段与探针段之间；旧读取逻辑遇到 "probes" 即停止。
    out << world.terrainMaterials().serialize() << '\n';
    const auto& v = world.probes;
    if (!v.valid() || v.signature != detail_lighting::signature(world)) { out << "probes 0\n"; return; }
    out << "probes " << v.data.size() << ' ' << v.signature << ' ' << v.origin.x << ' ' << v.origin.y << ' ' << v.origin.z
        << ' ' << v.spacing.x << ' ' << v.spacing.y << ' ' << v.spacing.z << '\n';
    auto put = [&](Vec4 x) { out << x.x << ' ' << x.y << ' ' << x.z << ' ' << x.w << '\n'; };
    for (const auto& p : v.data) { put(p.diffuse); for (auto f : p.faces) put(f); }
}

bool readTerrainMaterials(std::istream& in, World& world) {
    // 按行读取：跳过前一材质行留下的空行；找到 terrain_materials 行则解析，否则回退到读取前位置。
    std::streampos position = in.tellg();
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        if (line.rfind("terrain_materials ", 0) == 0) {
            TerrainMaterialSet loaded;
            if (!loaded.deserialize(world.terrain().cellsX(), world.terrain().cellsZ(), line)) return false;
            world.terrainMaterials() = std::move(loaded);
            return true;
        }
        break;
    }
    in.clear();
    in.seekg(position);
    return true;
}

bool readLighting(std::istream& in, World& world, int version) {
    std::string tag;
    auto& sun = world.sun(); auto& sky = world.sky();
    if (!(in >> tag >> sun.physical >> sun.lux >> sun.kelvin >> sun.angular_diameter >> sky.independent >> sky.skylight
          >> sky.rotation >> std::quoted(sky.environment_map)) || tag != "lighting") return false;
    sun.lux = clampf(sun.lux, 0, 150000); sun.angular_diameter = clampf(sun.angular_diameter, 0.01f, 10);
    sky.skylight = clampf(sky.skylight, 0, 20);
    for (auto& l : world.lights()) {
        if (!(in >> tag >> l.physical >> l.candela >> l.kelvin >> l.source_radius >> l.inner_cone) || tag != "emitter") return false;
        l.candela = clampf(l.candela, 0, 100000); l.source_radius = clampf(l.source_radius, 0.01f, 10);
    }
    std::vector<StaticMeshComponent*> meshes;
    for (auto& a : world.actors()) if (a) for (auto& c : a->components()) {
        auto* mesh = const_cast<StaticMeshComponent*>(dynamic_cast<const StaticMeshComponent*>(c.get()));
        if (!mesh) continue;
        auto& m = mesh->surface;
        if (!(in >> tag >> m.pbr >> m.metallic >> m.roughness >> m.occlusion >> m.emission >> m.bake_static >> m.cutoff
              >> std::quoted(m.color_map) >> std::quoted(m.normal_map) >> std::quoted(m.orm_map)) || tag != "surface") return false;
        m.metallic = clampf(m.metallic, 0, 1); m.roughness = clampf(m.roughness, 0.04f, 1);
        m.occlusion = clampf(m.occlusion, 0, 1); m.emission = clampf(m.emission, 0, 1000); m.cutoff = clampf(m.cutoff, 0, 1);
        meshes.push_back(mesh);
    }
    if (version >= 17) {
        if (!(in >> tag) || tag != "terrain_material" || !detail_lighting::readMaterialSlot(in, &world.terrainMaterial()))
            return false;
        for (StaticMeshComponent* mesh : meshes) {
            const int slots = version >= 18 ? mesh->materialSlotCount() : 1;
            for (int i = 0; i < slots; ++i) {
                if (!(in >> tag) || tag != "surface_material" || !detail_lighting::readMaterialSlot(in, mesh->materialSlot(i)))
                    return false;
            }
        }
    } else {
        world.terrainMaterial() = MaterialSlot();
        world.terrainMaterial().material_id = "builtin:terrain_default";
        for (StaticMeshComponent* mesh : meshes) mesh->material = convertLegacySurface(mesh->surface);
    }
    if (!readTerrainMaterials(in, world)) return false;
    ProbeVolume v;
    int count = 0;
    if (!(in >> tag >> count) || tag != "probes" || count != ProbeVolume::count) return true;
    if (!(in >> v.signature >> v.origin.x >> v.origin.y >> v.origin.z >> v.spacing.x >> v.spacing.y >> v.spacing.z) ||
        !(v.spacing.x > 0 && v.spacing.y > 0 && v.spacing.z > 0)) return true;
    v.data.resize(count);
    auto get = [&](Vec4& p) { return bool(in >> p.x >> p.y >> p.z >> p.w); };
    for (auto& p : v.data) { if (!get(p.diffuse)) return true; for (auto& f : p.faces) if (!get(f)) return true; }
    v.revision = nextRenderId(); v.validate(world); world.probes = std::move(v);
    return true;
}

}  // namespace core
}  // namespace cec
