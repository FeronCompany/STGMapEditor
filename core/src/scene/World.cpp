#include "cec/core/scene/World.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

#include "cec/core/diagnostics/Log.h"

namespace cec {
namespace core {

namespace detail_world {

const char* kKindNames[] = {"Cube", "Sphere", "Cylinder", "Cone", "Pyramid", "Torus"};
const char* kKindKeys[] = {"cube", "sphere", "cylinder", "cone", "pyramid", "torus"};
const char* kLightTypeKeys[] = {"point", "spot", "directional"};

const char* lightTypeKey(LightType type) {
    const int index = static_cast<int>(type);
    if (index < 0 || index >= 3) return kLightTypeKeys[0];
    return kLightTypeKeys[index];
}

LightType lightTypeFromKey(const std::string& key) {
    for (int i = 0; i < 3; ++i) {
        if (key == kLightTypeKeys[i]) return static_cast<LightType>(i);
    }
    return LightType::Point;
}

std::string sanitizeName(const std::string& name) {
    std::string out = name;
    for (char& c : out) {
        if (c == ' ' || c == '\t') c = '_';
    }
    return out;
}

std::string canonicalName(const std::string& name) {
    const size_t first = name.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = name.find_last_not_of(" \t\r\n");
    std::string out = name.substr(first, last - first + 1);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

}  // namespace detail_world
using namespace detail_world;

int primitiveKindCount() { return static_cast<int>(PrimitiveKind::Count); }

const char* primitiveKindName(PrimitiveKind kind) {
    int index = static_cast<int>(kind);
    if (index < 0 || index >= primitiveKindCount()) return "Unknown";
    return kKindNames[index];
}

const char* primitiveKindKey(PrimitiveKind kind) {
    int index = static_cast<int>(kind);
    if (index < 0 || index >= primitiveKindCount()) return "cube";
    return kKindKeys[index];
}

PrimitiveKind primitiveKindFromKey(const std::string& key) {
    for (int i = 0; i < primitiveKindCount(); ++i) {
        if (key == kKindKeys[i]) return static_cast<PrimitiveKind>(i);
    }
    return PrimitiveKind::Cube;
}

Light defaultLight(LightType type) {
    Light light;
    light.type = type;
    if (type == LightType::Spot) {
        light.color = Vec3(1.0f, 0.86f, 0.62f);
        light.intensity = 3.0f;
        light.radius = 55.0f;
        light.cone_angle = 32.0f;
        light.attenuation = 2.0f;
        light.direction = normalize(Vec3(0.0f, -1.0f, 0.0f));
    } else if (type == LightType::Directional) {
        light.color = Vec3(0.86f, 0.92f, 1.0f);
        light.intensity = 2.0f;
        light.radius = 120.0f;
        light.attenuation = 1.5f;
        light.direction = normalize(Vec3(-0.35f, -0.85f, -0.4f));
    }
    return light;
}

int World::init(int cells_x, int cells_z, float cell_size) {
    int ret = terrain_.init(cells_x, cells_z, cell_size);
    if (ret != 0) return ret;
    ret = region_map_.init(cells_x, cells_z);
    if (ret != 0) return ret;

    primitives_[static_cast<int>(PrimitiveKind::Cube)] = MeshBuilder::cube();
    primitives_[static_cast<int>(PrimitiveKind::Sphere)] = MeshBuilder::sphere(28, 18);
    primitives_[static_cast<int>(PrimitiveKind::Cylinder)] = MeshBuilder::cylinder(28);
    primitives_[static_cast<int>(PrimitiveKind::Cone)] = MeshBuilder::cone(28);
    primitives_[static_cast<int>(PrimitiveKind::Pyramid)] = MeshBuilder::pyramid();
    primitives_[static_cast<int>(PrimitiveKind::Torus)] = MeshBuilder::torus(32, 14);

    sun_.direction = normalize(Vec3(-0.55f, -0.72f, -0.42f));
    sun_.color = Vec3(1.0f, 0.94f, 0.82f);
    sun_.intensity = 1.45f;

    lights_.clear();
    objects_.clear();
    next_object_id_ = 1;
    LOG_FILE_INFO("world created {}x{} cells", cells_x, cells_z);
    return 0;
}

int World::destroy() {
    terrain_.destroy();
    region_map_.destroy();
    objects_.clear();
    lights_.clear();
    for (auto& mesh : primitives_) mesh.clear();
    return 0;
}

int World::buildDemoScene(int seed) {
    terrain_.reset(0.0f);
    terrain_.generateHills(46.0f, seed);

    region_map_.regions().clear();
    region_map_.regions().push_back(RegionInfo{0, "None", Vec3(0.0f), true});

    int id_north = region_map_.createRegion("North_Reach", RegionMap::paletteColor(1));
    int id_east = region_map_.createRegion("East_March", RegionMap::paletteColor(2));
    int id_south = region_map_.createRegion("South_Vale", RegionMap::paletteColor(3));
    int id_west = region_map_.createRegion("West_Wood", RegionMap::paletteColor(4));

    const float half = terrain_.sizeX() * 0.5f;
    region_map_.paintWorld(terrain_, Vec3(-half * 0.58f, 0.0f, -half * 0.58f), half * 0.40f, id_north);
    region_map_.paintWorld(terrain_, Vec3(half * 0.58f, 0.0f, -half * 0.50f), half * 0.36f, id_east);
    region_map_.paintWorld(terrain_, Vec3(half * 0.30f, 0.0f, half * 0.62f), half * 0.38f, id_south);
    region_map_.paintWorld(terrain_, Vec3(-half * 0.62f, 0.0f, half * 0.52f), half * 0.34f, id_west);

    objects_.clear();
    lights_.clear();
    next_object_id_ = 1;

    auto place = [&](PrimitiveKind kind, float wx, float wz, float size, const Vec3& color) {
        Vec3 pos(wx, terrain_.worldHeight(wx, wz) + size * 0.5f, wz);
        SceneObject& obj = addObject(kind, pos);
        obj.scale = Vec3(size, size, size);
        obj.color = color;
    };

    const Vec3 stone(0.72f, 0.72f, 0.74f);
    const Vec3 warm_stone(0.82f, 0.76f, 0.66f);
    const Vec3 accent(0.86f, 0.45f, 0.34f);

    place(PrimitiveKind::Cube, -30.0f, 26.0f, 18.0f, warm_stone);
    place(PrimitiveKind::Cube, -6.0f, 40.0f, 12.0f, warm_stone);
    place(PrimitiveKind::Cube, 18.0f, 20.0f, 15.0f, stone);
    place(PrimitiveKind::Cylinder, 42.0f, 40.0f, 11.0f, stone);
    place(PrimitiveKind::Cone, 52.0f, 62.0f, 20.0f, accent);
    place(PrimitiveKind::Sphere, -54.0f, 56.0f, 13.0f, Vec3(0.48f, 0.64f, 0.90f));
    place(PrimitiveKind::Pyramid, -66.0f, 4.0f, 26.0f, accent);
    place(PrimitiveKind::Torus, 8.0f, 74.0f, 20.0f, Vec3(0.92f, 0.78f, 0.36f));

    if (objects_.size() > 2) {
        objects_[0].rotation = Vec3(0.0f, 0.4f, 0.0f);
        objects_[2].rotation = Vec3(0.0f, -0.7f, 0.0f);
    }

    auto lightAt = [&](float x, float z, float lift) {
        float base = std::max(terrain_.worldHeight(x, z), 8.0f);
        return Vec3(x, base + lift, z);
    };

    Light lamp;
    lamp.name = makeUniqueName("Light 1");
    lamp.position = lightAt(-18.0f, 28.0f, 26.0f);
    lamp.color = Vec3(1.0f, 0.74f, 0.42f);
    lamp.intensity = 3.6f;
    lamp.radius = 75.0f;
    lights_.push_back(lamp);

    Light cool;
    cool.name = makeUniqueName("Light 2");
    cool.position = lightAt(30.0f, 38.0f, 32.0f);
    cool.color = Vec3(0.48f, 0.72f, 1.0f);
    cool.intensity = 2.8f;
    cool.radius = 65.0f;
    lights_.push_back(cool);

    region_map_.markDirty();
    terrain_.markDirty();
    LOG_FILE_INFO("demo scene built: {} objects, {} regions, {} lights", objects_.size(),
                  region_map_.regions().size() - 1, lights_.size());
    return 0;
}

SceneObject& World::addObject(PrimitiveKind kind, const Vec3& position) {
    SceneObject obj;
    obj.id = next_object_id_++;
    obj.name = makeUniqueName(std::string(primitiveKindName(kind)) + " " + std::to_string(obj.id));
    obj.kind = kind;
    obj.position = position;
    obj.color = Vec3(0.80f, 0.80f, 0.84f);
    objects_.push_back(obj);
    return objects_.back();
}

void World::removeObject(int object_id) {
    for (size_t i = 0; i < objects_.size(); ++i) {
        if (objects_[i].id == object_id) {
            objects_.erase(objects_.begin() + static_cast<long>(i));
            return;
        }
    }
}

SceneObject* World::findObject(int object_id) {
    for (SceneObject& obj : objects_) {
        if (obj.id == object_id) return &obj;
    }
    return nullptr;
}

const SceneObject* World::findObject(int object_id) const {
    for (const SceneObject& obj : objects_) {
        if (obj.id == object_id) return &obj;
    }
    return nullptr;
}

Light& World::addLight(LightType type, const Vec3& position) {
    Light light = defaultLight(type);
    light.position = position;
    light.name = makeUniqueName("Light " + std::to_string(lights_.size() + 1));
    lights_.push_back(light);
    return lights_.back();
}

void World::removeLight(int index) {
    if (index < 0 || index >= static_cast<int>(lights_.size())) return;
    lights_.erase(lights_.begin() + index);
}

bool World::isNameTaken(const std::string& name, int ignore_object_id, int ignore_light_index) const {
    const std::string key = canonicalName(name);
    if (key.empty()) return false;
    for (const SceneObject& obj : objects_) {
        if (obj.id == ignore_object_id) continue;
        if (canonicalName(obj.name) == key) return true;
    }
    for (int i = 0; i < static_cast<int>(lights_.size()); ++i) {
        if (i == ignore_light_index) continue;
        if (canonicalName(lights_[static_cast<size_t>(i)].name) == key) return true;
    }
    return false;
}

std::string World::makeUniqueName(const std::string& base) const {
    if (!isNameTaken(base, 0, -1)) return base;
    for (int suffix = 2;; ++suffix) {
        const std::string candidate = base + " " + std::to_string(suffix);
        if (!isNameTaken(candidate, 0, -1)) return candidate;
    }
}

const Mesh& World::primitive(PrimitiveKind kind) const {
    return primitives_[static_cast<int>(kind)];
}

Mesh World::objectMesh(const SceneObject& object) const {
    return primitive(object.kind).transformed(object.position, object.rotation, object.scale);
}

Aabb World::objectBounds(const SceneObject& object) const {
    Aabb local = primitive(object.kind).bounds();
    Aabb box;
    box.min = Vec3(1e30f);
    box.max = Vec3(-1e30f);

    Mat4 rot = Mat4::rotationEuler(object.rotation);
    for (int i = 0; i < 8; ++i) {
        Vec3 corner(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                    ((i & 4) ? local.max.z : local.min.z));
        Vec3 world = rot.transformVector(corner * object.scale) + object.position;
        box.grow(world);
    }
    return box;
}

Vec3 World::skyZenith() const {
    float up = clampf(-sun_.direction.y, 0.0f, 1.0f);
    const Vec3 night(0.02f, 0.03f, 0.07f);
    const Vec3 dusk(0.20f, 0.18f, 0.34f);
    const Vec3 day(0.24f, 0.44f, 0.80f);
    if (up < 0.25f) return lerp(night, dusk, smoothstepf(up / 0.25f));
    return lerp(dusk, day, smoothstepf((up - 0.25f) / 0.75f));
}

Vec3 World::skyHorizon() const {
    float up = clampf(-sun_.direction.y, 0.0f, 1.0f);
    const Vec3 night(0.05f, 0.06f, 0.11f);
    const Vec3 dusk(0.82f, 0.44f, 0.26f);
    const Vec3 day(0.66f, 0.76f, 0.90f);
    if (up < 0.25f) return lerp(night, dusk, smoothstepf(up / 0.25f));
    return lerp(dusk, day, smoothstepf((up - 0.25f) / 0.75f));
}

Vec3 World::skyGround() const {
    float up = clampf(-sun_.direction.y, 0.0f, 1.0f);
    const Vec3 night(0.03f, 0.035f, 0.05f);
    const Vec3 day(0.34f, 0.36f, 0.30f);
    return lerp(night, day, smoothstepf(up));
}

ShadeEnv World::makeShadeEnv(const Vec3& eye) const {
    ShadeEnv env;
    env.eye = eye;
    env.sun = sun_;
    env.lights = lights_;
    const float sun_scale = clampf(sun_.intensity / 1.45f, 0.06f, 1.0f);
    env.ambient_sky = (decodeColor(skyZenith()) * 0.60f + Vec3(0.025f)) * sun_scale;
    env.ambient_ground = decodeColor(skyGround()) * 0.45f * sun_scale;
    env.fog_color = decodeColor(skyHorizon()) * 0.95f;
    env.fog_density = 0.00040f;
    env.sky_zenith = decodeColor(skyZenith());
    env.sky_ground = decodeColor(skyGround());
    env.shadow_center = Vec3(0.0f, 20.0f, 0.0f);
    env.shadow_extent = std::max(terrain_.sizeX(), terrain_.sizeZ()) * 0.75f + 160.0f;

    // 地面着色层（行政区划）：直接把覆盖图交给着色器，逐像素调制地表反照率。
    env.overlay.texels = region_map_.overlayTexels();
    env.overlay.distance = region_map_.overlayDistance();
    env.overlay.width = region_map_.overlayWidth();
    env.overlay.height = region_map_.overlayHeight();
    env.overlay.world_origin = Vec3(-terrain_.sizeX() * 0.5f, 0.0f, -terrain_.sizeZ() * 0.5f);
    env.overlay.world_size = Vec3(terrain_.sizeX(), 1.0f, terrain_.sizeZ());
    env.overlay.strength = 0.75f;
    env.overlay.band_width = 30.0f;
    env.overlay.far_blend = 1.0f;
    const int hover_region = region_map_.highlightRegion();
    if (hover_region > 0 && region_map_.highlightMask()) {
        const RegionInfo* info = region_map_.find(hover_region);
        if (info && info->visible) {
            env.overlay.highlight = region_map_.highlightMask();
            env.overlay.highlight_revision = region_map_.highlightRevision();
            env.overlay.highlight_color = decodeColor(info->color);
        }
    }
    return env;
}

int World::saveScene(const std::string& path) const {
    std::ofstream out(std::filesystem::u8path(path), std::ios::binary);
    if (!out.is_open()) {
        LOG_FILE_ERROR("cannot open scene for writing: {}", path);
        return -1;
    }
    out << saveSceneToString();
    out.flush();
    if (!out.good()) return -1;
    LOG_FILE_INFO("scene saved to {}", path);
    return 0;
}

std::string World::saveSceneToString() const {
    std::ostringstream out;
    out << "cec_scene 5\n";
    out << "grid " << terrain_.cellsX() << ' ' << terrain_.cellsZ() << ' ' << terrain_.cellSize() << "\n";

    const std::vector<float>& heights = terrain_.heights();
    out << "heights " << heights.size() << "\n";
    for (size_t i = 0; i < heights.size(); ++i) {
        out << heights[i] << ((i + 1) % 12 == 0 ? '\n' : ' ');
    }
    out << "\n";

    const std::vector<RegionInfo>& regions = region_map_.regions();
    out << "regiondefs " << regions.size() << "\n";
    for (const RegionInfo& r : regions) {
        out << r.id << ' ' << (r.visible ? 1 : 0) << ' ' << r.color.x << ' ' << r.color.y << ' ' << r.color.z << ' '
            << sanitizeName(r.name) << "\n";
    }

    const std::vector<int>& cells = region_map_.cells();
    out << "cells " << cells.size() << "\n";
    for (size_t i = 0; i < cells.size(); ++i) {
        out << cells[i] << ((i + 1) % 40 == 0 ? '\n' : ' ');
    }
    out << "\n";

    out << "objects " << objects_.size() << "\n";
    for (const SceneObject& obj : objects_) {
        out << obj.id << ' ' << primitiveKindKey(obj.kind) << ' ' << obj.position.x << ' ' << obj.position.y << ' '
            << obj.position.z << ' ' << obj.rotation.x << ' ' << obj.rotation.y << ' ' << obj.rotation.z << ' '
            << obj.scale.x << ' ' << obj.scale.y << ' ' << obj.scale.z << ' ' << obj.color.x << ' '
            << obj.color.y << ' ' << obj.color.z << ' ' << std::quoted(obj.name) << "\n";
    }

    out << "sun " << sun_.direction.x << ' ' << sun_.direction.y << ' ' << sun_.direction.z << ' ' << sun_.color.x
        << ' ' << sun_.color.y << ' ' << sun_.color.z << ' ' << sun_.intensity << "\n";

    out << "lights " << lights_.size() << "\n";
    for (const Light& light : lights_) {
        out << lightTypeKey(light.type) << ' ' << light.position.x << ' ' << light.position.y << ' '
            << light.position.z << ' ' << light.direction.x << ' ' << light.direction.y << ' ' << light.direction.z
            << ' ' << light.color.x << ' ' << light.color.y << ' ' << light.color.z << ' ' << light.intensity << ' '
            << light.radius << ' ' << light.cone_angle << ' ' << light.attenuation << ' ' << std::quoted(light.name)
            << "\n";
    }

    return out.str();
}

int World::loadScene(const std::string& path) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in.is_open()) {
        LOG_FILE_ERROR("cannot open scene for reading: {}", path);
        return -1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const int result = loadSceneFromString(buffer.str());
    if (result == 0) LOG_FILE_INFO("scene loaded from {}", path);
    return result;
}

int World::loadSceneFromString(const std::string& text) {
    std::istringstream in(text);
    std::string token;
    int version = 0;
    in >> token >> version;
    if (token != "cec_scene") {
        LOG_FILE_ERROR("not a scene data");
        return -1;
    }

    int cells_x = 0, cells_z = 0;
    float cell_size = 1.0f;
    in >> token >> cells_x >> cells_z >> cell_size;
    if (token != "grid") return -1;
    terrain_.init(cells_x, cells_z, cell_size);
    region_map_.init(cells_x, cells_z);

    size_t count = 0;
    in >> token >> count;
    if (token != "heights") return -1;
    std::vector<float> heights(count);
    for (size_t i = 0; i < count; ++i) in >> heights[i];
    terrain_.setHeights(heights);

    size_t region_count = 0;
    in >> token >> region_count;
    if (token != "regiondefs") return -1;
    region_map_.regions().clear();
    for (size_t i = 0; i < region_count; ++i) {
        RegionInfo info;
        int visible = 1;
        in >> info.id >> visible >> info.color.x >> info.color.y >> info.color.z >> info.name;
        info.visible = visible != 0;
        region_map_.regions().push_back(info);
    }
    if (region_map_.regions().empty()) {
        region_map_.regions().push_back(RegionInfo{0, "None", Vec3(0.0f), true});
    }

    size_t cell_count = 0;
    in >> token >> cell_count;
    if (token != "cells") return -1;
    std::vector<int> cells(cell_count);
    for (size_t i = 0; i < cell_count; ++i) in >> cells[i];
    region_map_.setCells(cells);

    size_t object_count = 0;
    in >> token >> object_count;
    if (token != "objects") return -1;
    objects_.clear();
    next_object_id_ = 1;
    for (size_t i = 0; i < object_count; ++i) {
        SceneObject obj;
        std::string key;
        if (version >= 2) {
            in >> obj.id >> key >> obj.position.x >> obj.position.y >> obj.position.z >> obj.rotation.x >>
                obj.rotation.y >> obj.rotation.z >> obj.scale.x >> obj.scale.y >> obj.scale.z >> obj.color.x >>
                obj.color.y >> obj.color.z;
            if (version >= 3) in >> std::quoted(obj.name);
        } else {
            // v1 只存绕 Y 的旋转
            float rotation_y = 0.0f;
            in >> obj.id >> key >> obj.position.x >> obj.position.y >> obj.position.z >> rotation_y >> obj.scale.x >>
                obj.scale.y >> obj.scale.z >> obj.color.x >> obj.color.y >> obj.color.z;
            obj.rotation = Vec3(0.0f, rotation_y, 0.0f);
        }
        obj.kind = primitiveKindFromKey(key);
        if (obj.name.empty()) obj.name = primitiveKindName(obj.kind) + std::string(" ") + std::to_string(obj.id);
        next_object_id_ = std::max(next_object_id_, obj.id + 1);
        objects_.push_back(obj);
    }

    in >> token;
    if (token == "sun") {
        in >> sun_.direction.x >> sun_.direction.y >> sun_.direction.z >> sun_.color.x >> sun_.color.y >>
            sun_.color.z >> sun_.intensity;
        sun_.direction = normalize(sun_.direction);
    }

    size_t light_count = 0;
    in >> token >> light_count;
    if (token == "lights") {
        lights_.clear();
        std::string line;
        std::getline(in, line);  // 吃掉 lights 行尾
        for (size_t i = 0; i < light_count; ++i) {
            if (!std::getline(in, line)) break;
            std::istringstream row(line);
            Light light;
            if (version >= 5) {
                std::string type_key;
                row >> type_key >> light.position.x >> light.position.y >> light.position.z >> light.direction.x >>
                    light.direction.y >> light.direction.z >> light.color.x >> light.color.y >> light.color.z >>
                    light.intensity >> light.radius >> light.cone_angle >> light.attenuation >> std::quoted(light.name);
                light.type = lightTypeFromKey(type_key);
                if (length(light.direction) > 1e-5f) light.direction = normalize(light.direction);
            } else {
                row >> light.position.x >> light.position.y >> light.position.z >> light.color.x >> light.color.y >>
                    light.color.z >> light.intensity >> light.radius;
                if (version >= 4) {
                    row >> std::quoted(light.name);
                } else {
                    // 旧版本光源带 3 个旋转分量，读取时跳过（点光源不再支持旋转）。
                    float rx = 0.0f, ry = 0.0f, rz = 0.0f;
                    row >> rx >> ry >> rz;
                    if (version >= 3) row >> std::quoted(light.name);
                }
                light.type = LightType::Point;
                light.direction = Vec3(0.0f, -1.0f, 0.0f);
            }
            if (light.name.empty()) light.name = "Light " + std::to_string(i + 1);
            if (light.radius < 1.0f) light.radius = 1.0f;
            if (light.attenuation < 0.05f) light.attenuation = 0.05f;
            lights_.push_back(light);
        }
    }

    terrain_.markDirty();
    region_map_.markDirty();
    LOG_FILE_INFO("scene loaded from data ({} objects)", objects_.size());
    return 0;
}

}  // namespace core
}  // namespace cec
