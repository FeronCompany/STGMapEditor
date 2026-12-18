#include "scene/World.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

#include "diagnostics/Log.h"
#include "render/Sun.h"

namespace cec {
namespace core {

namespace detail_world {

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

Vec3 skyPaletteZenith(const Vec3& sun_direction) {
    const float up = clampf(-sun_direction.y, 0.0f, 1.0f);
    const Vec3 night(0.02f, 0.03f, 0.07f);
    const Vec3 dusk(0.20f, 0.18f, 0.34f);
    const Vec3 day(0.24f, 0.44f, 0.80f);
    if (up < 0.25f) return lerp(night, dusk, smoothstepf(up / 0.25f));
    return lerp(dusk, day, smoothstepf((up - 0.25f) / 0.75f));
}

Vec3 skyPaletteHorizon(const Vec3& sun_direction) {
    const float up = clampf(-sun_direction.y, 0.0f, 1.0f);
    const Vec3 night(0.05f, 0.06f, 0.11f);
    const Vec3 dusk(0.82f, 0.44f, 0.26f);
    const Vec3 day(0.66f, 0.76f, 0.90f);
    if (up < 0.25f) return lerp(night, dusk, smoothstepf(up / 0.25f));
    return lerp(dusk, day, smoothstepf((up - 0.25f) / 0.75f));
}

Vec3 skyPaletteGround(const Vec3& sun_direction) {
    const float up = clampf(-sun_direction.y, 0.0f, 1.0f);
    const Vec3 night(0.03f, 0.035f, 0.05f);
    const Vec3 day(0.34f, 0.36f, 0.30f);
    return lerp(night, day, smoothstepf(up));
}

bool aabbOverlap(const Aabb& a, const Aabb& b) {
    return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.y <= b.max.y && a.max.y >= b.min.y &&
           a.min.z <= b.max.z && a.max.z >= b.min.z;
}

}  // namespace detail_world
using namespace detail_world;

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
    scene_generation_ = nextRenderId();
    probes.clear();
    int ret = terrain_.init(cells_x, cells_z, cell_size);
    if (ret != 0) return ret;
    ret = region_map_.init(cells_x, cells_z);
    if (ret != 0) return ret;

    primitives_[static_cast<int>(PrimitiveKind::Cube)] = MeshBuilder::cube();
    primitives_[static_cast<int>(PrimitiveKind::Sphere)] = MeshBuilder::sphere(28, 18);
    primitives_[static_cast<int>(PrimitiveKind::Cylinder)] = MeshBuilder::cylinder(64);
    primitives_[static_cast<int>(PrimitiveKind::Cone)] = MeshBuilder::cone(28);
    primitives_[static_cast<int>(PrimitiveKind::Pyramid)] = MeshBuilder::pyramid();
    primitives_[static_cast<int>(PrimitiveKind::Torus)] = MeshBuilder::torus(32, 14);

    sun_.enabled = false;  // 新地图默认不布置太阳
    sun_.direction = normalize(Vec3(-0.55f, -0.72f, -0.42f));
    sun_.color = Vec3(1.0f, 0.94f, 0.82f);
    sun_.intensity = 1.45f;
    sun_.scatter = 0.35f;
    sun_.rays = 0.25f;
    sun_.ray_length = 0.3f;
    sun_.ray_density = 0.5f;
    sun_.physical = false; sun_.lux = 10000.0f; sun_.kelvin = 6500.0f; sun_.angular_diameter = 0.53f;

    sky_ = SkyEffect();  // 新地图默认不添加天空效果

    lights_.clear();
    actors_.clear();
    movers_.clear();
    next_actor_id_ = 1;
    paused_ = false;
    LOG_FILE_INFO("world created {}x{} cells", cells_x, cells_z);
    return 0;
}

void World::setPaused(bool paused) {
    paused_ = paused;
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor) actor->setPaused(paused);
    }
}

int World::moveActorSimple(int actor_id, const Vec3& target, float speed, bool stop_on_obstacle) {
    Actor* actor = findActor(actor_id);
    if (!actor) return -1;
    if (!std::isfinite(speed) || speed < 0.0f) return -2;
    movers_.erase(std::remove_if(movers_.begin(), movers_.end(),
                                 [actor_id](const ActorMoveState& move) { return move.actor_id == actor_id; }),
                  movers_.end());
    if (speed == 0.0f) {
        actor->setPosition(target);
        return 0;
    }
    movers_.push_back(ActorMoveState{actor_id, target, speed, stop_on_obstacle});
    return 0;
}

void World::update(float dt) {
    if (paused_ || dt <= 0.0f || movers_.empty()) return;
    for (size_t i = 0; i < movers_.size();) {
        const ActorMoveState move = movers_[i];
        Actor* actor = findActor(move.actor_id);
        if (!actor) {
            movers_.erase(movers_.begin() + static_cast<long>(i));
            continue;
        }
        Vec3 current = actor->position();
        const Vec3 to_target = move.target - current;
        float remaining = length(to_target);
        if (remaining <= 1e-4f) {
            movers_.erase(movers_.begin() + static_cast<long>(i));
            continue;
        }
        const Vec3 direction = to_target * (1.0f / remaining);
        float travel = std::min(move.speed * dt, remaining);
        bool blocked = false;
        bool reached = false;
        const float max_substep = 0.5f;
        while (travel > 1e-5f) {
            const float step = std::min(std::min(travel, max_substep), remaining);
            const Vec3 next = current + direction * step;
            if (move.stop_on_obstacle && collidesWithOtherActor(*actor, next)) {
                blocked = true;
                break;
            }
            current = next;
            remaining -= step;
            travel -= step;
            if (remaining <= 1e-4f) {
                reached = true;
                break;
            }
        }
        actor->setPosition(current);
        if (blocked || reached) {
            movers_.erase(movers_.begin() + static_cast<long>(i));
            continue;
        }
        ++i;
    }
}

bool World::isActorMoving(int actor_id) const {
    for (const ActorMoveState& move : movers_) {
        if (move.actor_id == actor_id) return true;
    }
    return false;
}

int World::destroy() {
    terrain_.destroy();
    region_map_.destroy();
    actors_.clear();
    movers_.clear();
    lights_.clear();
    paused_ = false;
    for (auto& mesh : primitives_) mesh.clear();
    return 0;
}

int World::buildDemoScene(int seed) {
    scene_generation_ = nextRenderId();
    probes.clear();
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

    actors_.clear();
    lights_.clear();
    movers_.clear();
    next_actor_id_ = 1;

    auto place = [&](PrimitiveKind kind, float wx, float wz, float size, const Vec3& color) {
        Vec3 pos(wx, terrain_.worldHeight(wx, wz) + size * 0.5f, wz);
        Actor& obj = spawnPrimitive(kind, pos);
        obj.setScale(Vec3(size, size, size));
        obj.setColor(color);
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

    if (actors_.size() > 2) {
        actors_[0]->setRotation(Vec3(0.0f, 0.4f, 0.0f));
        actors_[2]->setRotation(Vec3(0.0f, -0.7f, 0.0f));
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
    LOG_FILE_INFO("demo scene built: {} objects, {} regions, {} lights", actors_.size(),
                  region_map_.regions().size() - 1, lights_.size());
    return 0;
}

Actor& World::addActor(std::shared_ptr<Actor> actor) {
    if (!actor) actor = std::make_shared<Actor>();
    if (actor->id() == 0) actor->setId(next_actor_id_++);
    if (actor->name().empty()) {
        const StaticMeshComponent* mesh_component = actor->getComponent<StaticMeshComponent>();
        const std::string base = mesh_component ? primitiveKindName(mesh_component->mesh()) : "Actor";
        actor->setName(makeUniqueName(base + " " + std::to_string(actor->id())));
    }
    actor->setPaused(paused_);
    actors_.push_back(std::move(actor));
    return *actors_.back();
}

Actor& World::spawnPrimitive(PrimitiveKind kind, const Vec3& position) {
    std::shared_ptr<Actor> actor = std::make_shared<Actor>();
    actor->setPosition(position);
    actor->setColor(Vec3(0.80f, 0.80f, 0.84f));
    actor->addComponent(std::make_shared<StaticMeshComponent>(kind));
    return addActor(std::move(actor));
}

void World::removeActor(int actor_id) {
    movers_.erase(std::remove_if(movers_.begin(), movers_.end(),
                                 [actor_id](const ActorMoveState& move) { return move.actor_id == actor_id; }),
                  movers_.end());
    for (size_t i = 0; i < actors_.size(); ++i) {
        if (actors_[i] && actors_[i]->id() == actor_id) {
            actors_.erase(actors_.begin() + static_cast<long>(i));
            return;
        }
    }
}

Actor* World::findActor(int actor_id) {
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor && actor->id() == actor_id) return actor.get();
    }
    return nullptr;
}

const Actor* World::findActor(int actor_id) const {
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor && actor->id() == actor_id) return actor.get();
    }
    return nullptr;
}

std::vector<std::shared_ptr<Actor>> World::cloneActors() const {
    std::vector<std::shared_ptr<Actor>> out;
    out.reserve(actors_.size());
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor) out.push_back(actor->clone());
    }
    return out;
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

bool World::isNameTaken(const std::string& name, int ignore_actor_id, int ignore_light_index) const {
    const std::string key = canonicalName(name);
    if (key.empty()) return false;
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (!actor || actor->id() == ignore_actor_id) continue;
        if (canonicalName(actor->name()) == key) return true;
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

Mesh World::objectMesh(const Actor& actor) const {
    const StaticMeshComponent* mesh_component = actor.getComponent<StaticMeshComponent>();
    if (!mesh_component) return Mesh();
    return primitive(mesh_component->mesh())
        .transformed(actor.position(), actor.rotation(), actor.scale());
}

Aabb World::objectBounds(const Actor& actor) const {
    Aabb box;
    box.min = Vec3(1e30f);
    box.max = Vec3(-1e30f);
    const StaticMeshComponent* mesh_component = actor.getComponent<StaticMeshComponent>();
    if (!mesh_component) {
        box.grow(actor.position());
        return box;
    }
    const Aabb local = primitive(mesh_component->mesh()).bounds();
    const Mat4 rot = Mat4::rotationEuler(actor.rotation());
    const Vec3 scale = actor.scale();
    const Vec3 position = actor.position();
    for (int i = 0; i < 8; ++i) {
        Vec3 corner(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                    ((i & 4) ? local.max.z : local.min.z));
        Vec3 world = rot.transformVector(corner * scale) + position;
        box.grow(world);
    }
    return box;
}

Vec3 World::skyZenith() const {
    if (!sky_.enabled) return Vec3(0.0f);
    return skyPaletteZenith(sun_.direction);
}

Vec3 World::skyHorizon() const {
    if (!sky_.enabled) return Vec3(0.0f);
    return skyPaletteHorizon(sun_.direction);
}

Vec3 World::skyGround() const {
    if (!sky_.enabled) return Vec3(0.0f);
    return skyPaletteGround(sun_.direction);
}

ShadeEnv World::makeShadeEnv(const Vec3& eye) const {
    ShadeEnv env;
    env.eye = eye;
    env.sun = sun_;
    env.lights = lights_;
    env.fog_density = 0.00040f;
    const Vec3 palette_zenith = skyPaletteZenith(sun_.direction);
    const Vec3 palette_horizon = skyPaletteHorizon(sun_.direction);
    const Vec3 palette_ground = skyPaletteGround(sun_.direction);
    if (sun_.enabled) {
        const float sun_scale = clampf(sun_.intensity / 1.45f, 0.06f, 1.0f);
        env.ambient_sky = (decodeColor(palette_zenith) * 0.60f + Vec3(0.025f)) * sun_scale;
        env.ambient_ground = decodeColor(palette_ground) * 0.45f * sun_scale;
    } else {
        env.sun.intensity = 0.0f;
        env.ambient_sky = Vec3(0.0f);
        env.ambient_ground = Vec3(0.0f);
    }
    if (sky_.enabled) {
        env.fog_color = decodeColor(palette_horizon) * 0.95f;
        env.sky_zenith = decodeColor(palette_zenith);
        env.sky_ground = decodeColor(palette_ground);
        env.cloud_color = decodeColor(sky_.clouds.color);
        env.cloud_size = sky_.clouds.size;
        env.cloud_density = sky_.clouds.density;
        env.cloud_thickness = sky_.clouds.thickness;
        env.cloud_clarity = sky_.clouds.clarity;
        env.cloud_light = sun_.enabled ? sun_.intensity : 1.45f;
        // 天空太阳外观：由太阳高度、色调与散光度决定；仅天空无太阳时只用于云层受光，不绘制太阳圆盘。
        const float sun_elev_deg = std::asin(clampf(-sun_.direction.y, -1.0f, 1.0f)) * kRadToDeg;
        const SunAppearance sun_app = computeSunAppearance(sun_.color, sun_elev_deg, sun_.scatter);
        env.sun_disc_color = sun_app.disc_color;
        env.sun_halo_color = sun_app.halo_color;
        if (sun_.enabled) {
            env.sun_brightness = sun_app.brightness;
            env.sun_disc_scale = sun_app.disc_scale;
            env.sun_halo_scale = sun_app.halo_scale;
            env.sun_halo_alpha = sun_app.halo_alpha;
            env.sun_rays = sun_.rays;
            env.sun_ray_length = sun_.ray_length;
            env.sun_ray_density = sun_.ray_density;
        } else {
            // 天空存在但未布置太阳：不显示太阳圆盘、光晕与光芒。
            env.sun_brightness = 0.0f;
            env.sun_disc_scale = 1.0f;
            env.sun_halo_scale = 1.0f;
            env.sun_halo_alpha = 0.0f;
            env.sun_rays = 0.0f;
            env.sun_ray_length = 0.0f;
            env.sun_ray_density = 0.0f;
        }
    } else {
        // 未添加天空效果：天空渐变与云层全黑；有太阳时保留地平线雾色与太阳光照明。
        env.fog_color = sun_.enabled ? decodeColor(palette_horizon) * 0.95f : Vec3(0.0f);
        env.sky_zenith = Vec3(0.0f);
        env.sky_ground = Vec3(0.0f);
        env.cloud_color = Vec3(0.0f);
        env.cloud_size = 1.0f;
        env.cloud_density = 0.0f;
        env.cloud_thickness = 0.55f;
        env.cloud_clarity = 0.55f;
        env.cloud_light = 0.0f;
        env.sun_disc_color = Vec3(0.0f);
        env.sun_halo_color = Vec3(0.0f);
        env.sun_brightness = 0.0f;
        env.sun_disc_scale = 1.0f;
        env.sun_halo_scale = 1.0f;
        env.sun_halo_alpha = 0.0f;
        env.sun_rays = 0.0f;
        env.sun_ray_length = 0.0f;
        env.sun_ray_density = 0.0f;
    }
    env.shadow_center = Vec3(0.0f, 20.0f, 0.0f);
    // 阴影正交范围只需覆盖地形外接圆；收紧范围提高有效阴影像素密度，减少低角度侧光下边缘的拉伸与模糊。
    const float half_diag = 0.5f * std::sqrt(terrain_.sizeX() * terrain_.sizeX() + terrain_.sizeZ() * terrain_.sizeZ());
    env.shadow_extent = half_diag * 1.08f + 10.0f;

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
    applyLighting(*this, env);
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
    out << std::setprecision(9) << "cec_scene 14\n";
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

    size_t actor_count = 0;
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor) ++actor_count;
    }
    out << "actors " << actor_count << "\n";
    for (const std::shared_ptr<Actor>& actor_ptr : actors_) {
        if (!actor_ptr) continue;
        const Actor& actor = *actor_ptr;
        size_t component_count = 0;
        for (const std::shared_ptr<Component>& component : actor.components()) {
            if (component) ++component_count;
        }
        out << actor.id() << ' ' << actor.position().x << ' ' << actor.position().y << ' ' << actor.position().z
            << ' ' << actor.rotation().x << ' ' << actor.rotation().y << ' ' << actor.rotation().z << ' '
            << actor.scale().x << ' ' << actor.scale().y << ' ' << actor.scale().z << ' ' << actor.color().x << ' '
            << actor.color().y << ' ' << actor.color().z << ' ' << std::quoted(actor.name()) << ' '
            << actor.typeKey() << ' ' << component_count;
        const std::vector<std::shared_ptr<Component>>& components = actor.components();
        for (const std::shared_ptr<Component>& component : components) {
            if (!component) continue;
            int parent_index = -1;
            for (size_t p = 0; p < components.size(); ++p) {
                if (components[p].get() == component->parent()) {
                    parent_index = static_cast<int>(p);
                    break;
                }
            }
            const StaticMeshComponent* mesh_component = dynamic_cast<const StaticMeshComponent*>(component.get());
            if (mesh_component) {
                out << ' ' << mesh_component->typeKey() << ' ' << parent_index << ' '
                    << primitiveKindKey(mesh_component->mesh());
            } else {
                out << ' ' << component->typeKey() << ' ' << parent_index;
            }
        }
        out << "\n";
    }

    out << "sun " << (sun_.enabled ? 1 : 0) << ' ' << sun_.direction.x << ' ' << sun_.direction.y << ' '
        << sun_.direction.z << ' ' << sun_.color.x << ' ' << sun_.color.y << ' ' << sun_.color.z << ' '
        << sun_.intensity << ' ' << sun_.scatter << ' ' << sun_.rays << ' ' << sun_.ray_length << ' '
        << sun_.ray_density << "\n";

    out << "sky " << (sky_.enabled ? 1 : 0) << ' ' << sky_.clouds.size << ' ' << sky_.clouds.density << ' '
        << sky_.clouds.thickness << ' ' << sky_.clouds.clarity << ' ' << sky_.clouds.color.x << ' '
        << sky_.clouds.color.y << ' ' << sky_.clouds.color.z << "\n";

    out << "lights " << lights_.size() << "\n";
    for (const Light& light : lights_) {
        out << lightTypeKey(light.type) << ' ' << light.position.x << ' ' << light.position.y << ' '
            << light.position.z << ' ' << light.direction.x << ' ' << light.direction.y << ' ' << light.direction.z
            << ' ' << light.color.x << ' ' << light.color.y << ' ' << light.color.z << ' ' << light.intensity << ' '
            << light.radius << ' ' << light.cone_angle << ' ' << light.attenuation << ' ' << std::quoted(light.name)
            << ' ' << light.cast_shadows << ' ' << light.shadow_priority << "\n";
    }

    writeLighting(out, *this);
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
    scene_generation_ = nextRenderId();
    probes.clear();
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

    size_t actor_count = 0;
    in >> token >> actor_count;
    actors_.clear();
    next_actor_id_ = 1;
    if (version >= 6) {
        if (token != "actors") return -1;
        std::string line;
        std::getline(in, line);  // 吃掉 actors 行尾
        for (size_t i = 0; i < actor_count; ++i) {
            if (!std::getline(in, line)) return -1;
            std::istringstream row(line);
            int id = 0;
            Vec3 position(0.0f);
            Vec3 rotation(0.0f);
            Vec3 scale(1.0f);
            Vec3 color(0.85f, 0.85f, 0.88f);
            std::string name;
            std::string type_key;
            size_t component_count = 0;
            row >> id >> position.x >> position.y >> position.z >> rotation.x >> rotation.y >> rotation.z >>
                scale.x >> scale.y >> scale.z >> color.x >> color.y >> color.z >> std::quoted(name) >> type_key >>
                component_count;
            if (!row) return -1;
            std::shared_ptr<Actor> actor = std::make_shared<Actor>();
            actor->setId(id);
            actor->setName(name);
            actor->setPosition(position);
            actor->setRotation(rotation);
            actor->setScale(scale);
            actor->setColor(color);
            std::vector<std::shared_ptr<Component>> loaded_components;
            std::vector<int> parent_indices;
            loaded_components.reserve(component_count);
            parent_indices.reserve(component_count);
            for (size_t c = 0; c < component_count; ++c) {
                std::string component_key;
                int parent_index = -1;
                row >> component_key;
                if (version >= 7) row >> parent_index;
                if (!row) return -1;
                std::shared_ptr<Component> component;
                if (component_key == "static_mesh") {
                    std::string mesh_key;
                    row >> mesh_key;
                    if (!row) return -1;
                    component = std::make_shared<StaticMeshComponent>(primitiveKindFromKey(mesh_key));
                } else {
                    LOG_FILE_ERROR("unknown component key in scene: {}", component_key);
                    return -1;
                }
                actor->addComponent(component);
                loaded_components.push_back(component);
                parent_indices.push_back(parent_index);
            }
            for (size_t c = 0; c < loaded_components.size(); ++c) {
                const int parent_index = parent_indices[c];
                if (parent_index < 0 || parent_index >= static_cast<int>(loaded_components.size())) continue;
                if (parent_index == static_cast<int>(c)) continue;
                actor->attachComponent(loaded_components[c].get(),
                                       loaded_components[static_cast<size_t>(parent_index)].get(), false);
            }
            if (actor->name().empty()) {
                const StaticMeshComponent* mesh_component = actor->getComponent<StaticMeshComponent>();
                const std::string base = mesh_component ? primitiveKindName(mesh_component->mesh()) : "Actor";
                actor->setName(base + " " + std::to_string(actor->id()));
            }
            next_actor_id_ = std::max(next_actor_id_, actor->id() + 1);
            actors_.push_back(actor);
        }
    } else {
        if (token != "objects") return -1;
        for (size_t i = 0; i < actor_count; ++i) {
            int id = 0;
            Vec3 position(0.0f);
            Vec3 rotation(0.0f);
            Vec3 scale(1.0f);
            Vec3 color(0.85f, 0.85f, 0.88f);
            std::string name;
            std::string key;
            if (version >= 2) {
                in >> id >> key >> position.x >> position.y >> position.z >> rotation.x >> rotation.y >> rotation.z >>
                    scale.x >> scale.y >> scale.z >> color.x >> color.y >> color.z;
                if (version >= 3) in >> std::quoted(name);
            } else {
                // v1 只存绕 Y 的旋转
                float rotation_y = 0.0f;
                in >> id >> key >> position.x >> position.y >> position.z >> rotation_y >> scale.x >> scale.y >>
                    scale.z >> color.x >> color.y >> color.z;
                rotation = Vec3(0.0f, rotation_y, 0.0f);
            }
            const PrimitiveKind kind = primitiveKindFromKey(key);
            std::shared_ptr<Actor> actor = std::make_shared<Actor>();
            actor->setId(id);
            actor->setName(name.empty() ? primitiveKindName(kind) + std::string(" ") + std::to_string(id) : name);
            actor->setPosition(position);
            actor->setRotation(rotation);
            actor->setScale(scale);
            actor->setColor(color);
            actor->addComponent(std::make_shared<StaticMeshComponent>(kind));
            next_actor_id_ = std::max(next_actor_id_, id + 1);
            actors_.push_back(actor);
        }
    }

    in >> token;
    if (token == "sun") {
        sun_.enabled = true;  // 旧版本地图默认已有太阳
        if (version >= 11) {
            int enabled_flag = 1;
            in >> enabled_flag;
            sun_.enabled = enabled_flag != 0;
        }
        in >> sun_.direction.x >> sun_.direction.y >> sun_.direction.z >> sun_.color.x >> sun_.color.y >>
            sun_.color.z >> sun_.intensity;
        sun_.scatter = 0.35f;
        if (version >= 8) in >> sun_.scatter;
        sun_.scatter = clampf(sun_.scatter, 0.0f, 1.0f);
        sun_.rays = 0.25f;
        if (version >= 9) in >> sun_.rays;
        sun_.rays = clampf(sun_.rays, 0.0f, 1.0f);
        sun_.ray_length = 0.3f;
        sun_.ray_density = 0.5f;
        if (version >= 10) in >> sun_.ray_length >> sun_.ray_density;
        sun_.ray_length = clampf(sun_.ray_length, 0.0f, 1.0f);
        sun_.ray_density = clampf(sun_.ray_density, 0.0f, 1.0f);
        sun_.direction = normalize(sun_.direction);
    }

    // 旧版本地图没有独立天空效果：有太阳即有天空；新版本读取独立的 sky 行。
    sky_ = SkyEffect();
    sky_.enabled = sun_.enabled;
    in >> token;
    if (token == "sky") {
        int enabled_flag = 1;
        CloudSettings& clouds = sky_.clouds;
        in >> enabled_flag >> clouds.size >> clouds.density >> clouds.thickness >> clouds.clarity >>
            clouds.color.x >> clouds.color.y >> clouds.color.z;
        sky_.enabled = enabled_flag != 0;
        clouds.size = clampf(clouds.size, 0.15f, 4.0f);
        clouds.density = clampf(clouds.density, 0.0f, 1.0f);
        clouds.thickness = clampf(clouds.thickness, 0.0f, 1.0f);
        clouds.clarity = clampf(clouds.clarity, 0.0f, 1.0f);
        in >> token;
    }

    size_t light_count = 0;
    if (token == "lights") {
        in >> light_count;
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
                if (version >= 13) {
                    int enabled = 1;
                    float priority = 1.0f;
                    if (!(row >> enabled >> priority) || !std::isfinite(priority)) return -1;
                    light.cast_shadows = enabled != 0;
                    light.shadow_priority = std::clamp(priority, 0.25f, 4.0f);
                }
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

    probes.clear();
    sun_.physical = false;
    sun_.lux = 10000;
    sun_.kelvin = 6500;
    sun_.angular_diameter = 0.53f;
    if (version >= 14 && !readLighting(in, *this)) return -1;
    paused_ = false;
    movers_.clear();
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor) actor->setPaused(false);
    }
    terrain_.markDirty();
    region_map_.markDirty();
    LOG_FILE_INFO("scene loaded from data ({} actors)", actors_.size());
    return 0;
}

Aabb World::boundsAtPosition(const Actor& actor, const Vec3& position) const {
    Aabb box;
    box.min = Vec3(1e30f);
    box.max = Vec3(-1e30f);
    const StaticMeshComponent* mesh_component = actor.getComponent<StaticMeshComponent>();
    if (!mesh_component) {
        box.grow(position);
        return box;
    }
    const Aabb local = primitive(mesh_component->mesh()).bounds();
    const Mat4 rot = Mat4::rotationEuler(actor.rotation());
    const Vec3 scale = actor.scale();
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                          ((i & 4) ? local.max.z : local.min.z));
        const Vec3 world = rot.transformVector(corner * scale) + position;
        box.grow(world);
    }
    return box;
}

bool World::collidesWithOtherActor(const Actor& actor, const Vec3& position) const {
    const Aabb moved_box = boundsAtPosition(actor, position);
    for (const std::shared_ptr<Actor>& other : actors_) {
        if (!other || other.get() == &actor) continue;
        if (aabbOverlap(moved_box, objectBounds(*other))) return true;
    }
    return false;
}

}  // namespace core
}  // namespace cec
