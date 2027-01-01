#include "scene/World.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <utility>

#include "audio/SoundSystem.h"
#include "diagnostics/Log.h"
#include "physics/ColliderShape.h"
#include "render/MeshAsset.h"
#include "render/Sun.h"
#include "scene/ColliderComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/SoundSourceComponent.h"
#include "scene/CameraComponent.h"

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

std::string trimmedName(const std::string& name) {
    const size_t first = name.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = name.find_last_not_of(" \t\r\n");
    return name.substr(first, last - first + 1);
}

std::string canonicalName(const std::string& name) {
    const size_t first = name.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = name.find_last_not_of(" \t\r\n");
    std::string out = name.substr(first, last - first + 1);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// 太阳光强归一化系数：普通强度默认 1.35 对应满日光；物理模式 10000 lux 对应满日光。
float sunLightLevel(const DirectionalLight& sun) {
    if (!sun.enabled) return 0.0f;
    if (sun.physical) return clampf(sun.lux / 10000.0f, 0.0f, 1.0f);
    return clampf(sun.intensity / 1.35f, 0.0f, 1.0f);
}

// 夜空强度：太阳越低、光强越弱，天空越接近夜晚并显示星空。
float skyNightFactor(const Vec3& sun_direction, float light) {
    const float up_eff = clampf(-sun_direction.y, 0.0f, 1.0f) * clampf(light, 0.0f, 1.0f);
    return 1.0f - smoothstepf((up_eff - 0.08f) / 0.27f);
}

Vec3 skyPaletteZenith(const Vec3& sun_direction, float light) {
    const float up = clampf(-sun_direction.y, 0.0f, 1.0f) * clampf(light, 0.0f, 1.0f);
    const Vec3 night(0.02f, 0.03f, 0.07f);
    const Vec3 dusk(0.20f, 0.18f, 0.34f);
    const Vec3 day(0.24f, 0.44f, 0.80f);
    if (up < 0.25f) return lerp(night, dusk, smoothstepf(up / 0.25f));
    return lerp(dusk, day, smoothstepf((up - 0.25f) / 0.75f));
}

Vec3 skyPaletteHorizon(const Vec3& sun_direction, float light) {
    const float up = clampf(-sun_direction.y, 0.0f, 1.0f) * clampf(light, 0.0f, 1.0f);
    const Vec3 night(0.05f, 0.06f, 0.11f);
    const Vec3 dusk(0.82f, 0.44f, 0.26f);
    const Vec3 day(0.66f, 0.76f, 0.90f);
    if (up < 0.25f) return lerp(night, dusk, smoothstepf(up / 0.25f));
    return lerp(dusk, day, smoothstepf((up - 0.25f) / 0.75f));
}

Vec3 skyPaletteGround(const Vec3& sun_direction, float light) {
    const float up = clampf(-sun_direction.y, 0.0f, 1.0f) * clampf(light, 0.0f, 1.0f);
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

World::World() { terrain_materials_.reset(0, 0); }

int World::init(int cells_x, int cells_z, float cell_size) {
    scene_generation_ = nextRenderId();
    probes.clear();
    int ret = terrain_.init(cells_x, cells_z, cell_size);
    if (ret != 0) return ret;
    ret = region_map_.init(cells_x, cells_z);
    if (ret != 0) return ret;
    terrain_materials_.reset(cells_x, cells_z);
    terrain_materials_.setGridOffset(0.0f, 0.0f);
    vegetation_.reset(cells_x, cells_z);
    vegetation_.addDefaultType();
    tile_cells_x_ = cells_x;
    tile_cells_z_ = cells_z;
    tiles_x_ = 1;
    tiles_z_ = 1;
    tile_origin_x_ = 0;
    tile_origin_z_ = 0;
    tile_base_origin_x_ = terrain_.originX();
    tile_base_origin_z_ = terrain_.originZ();
    tile_ownership_.clear();
    tile_active_.assign(1, 1);

    primitives_[static_cast<int>(PrimitiveKind::Cube)] = MeshBuilder::cube();
    primitives_[static_cast<int>(PrimitiveKind::Sphere)] = MeshBuilder::sphere(28, 18);
    primitives_[static_cast<int>(PrimitiveKind::Cylinder)] = MeshBuilder::cylinder(64);
    primitives_[static_cast<int>(PrimitiveKind::Cone)] = MeshBuilder::cone(64);
    primitives_[static_cast<int>(PrimitiveKind::Pyramid)] = MeshBuilder::pyramid();
    primitives_[static_cast<int>(PrimitiveKind::Torus)] = MeshBuilder::torus();
    primitives_[static_cast<int>(PrimitiveKind::Plane)] = MeshBuilder::plane();
    mesh_cache_.clear();
    for (int i = 0; i < primitiveKindCount(); ++i) {
        std::string error;
        if (!prepareMesh(primitives_[i], &primitive_topology_[i], &error, false)) {
            LOG_FILE_WARN("Primitive {} topology unavailable: {}", i, error);
            primitive_topology_[i] = {};
        }
    }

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
    groups_.clear();
    next_group_id_ = 1;
    actors_.clear();
    movers_.clear();
    next_actor_id_ = 1;
    paused_ = false;
    physics_.clear();
    physics_.resetAccumulator();
    physics_.setTerrain([this](float wx, float wz) {
        return terrain_.isWorldCellActive(wx, wz) ? terrain_.worldHeight(wx, wz) : -1000000.0f;
    },
                        [this](float wx, float wz) { return terrain_.normalAtWorld(wx, wz); });
    physics_signature_.clear();
    LOG_FILE_INFO("world created {}x{} cells", cells_x, cells_z);
    return 0;
}

bool World::canExpandMap(int left_tiles, int right_tiles, int top_tiles, int bottom_tiles) const {
    if (left_tiles < 0 || right_tiles < 0 || top_tiles < 0 || bottom_tiles < 0) return false;
    if (left_tiles == 0 && right_tiles == 0 && top_tiles == 0 && bottom_tiles == 0) return true;
    if (tile_cells_x_ <= 0 || tile_cells_z_ <= 0 || terrain_.cellsX() <= 0 || terrain_.cellsZ() <= 0) return false;
    const long long new_cells_x = static_cast<long long>(terrain_.cellsX()) +
                                  static_cast<long long>(left_tiles + right_tiles) * tile_cells_x_;
    const long long new_cells_z = static_cast<long long>(terrain_.cellsZ()) +
                                  static_cast<long long>(top_tiles + bottom_tiles) * tile_cells_z_;
    constexpr long long kMaxCellsPerAxis = 2048;
    return new_cells_x <= kMaxCellsPerAxis && new_cells_z <= kMaxCellsPerAxis;
}

WorldLayoutState World::captureLayoutState() const {
    WorldLayoutState layout;
    layout.cells_x = terrain_.cellsX();
    layout.cells_z = terrain_.cellsZ();
    layout.cell_size = terrain_.cellSize();
    layout.terrain_origin_x = terrain_.originX();
    layout.terrain_origin_z = terrain_.originZ();
    layout.tile_cells_x = tile_cells_x_;
    layout.tile_cells_z = tile_cells_z_;
    layout.tiles_x = tiles_x_;
    layout.tiles_z = tiles_z_;
    layout.tile_origin_x = tile_origin_x_;
    layout.tile_origin_z = tile_origin_z_;
    layout.tile_base_origin_x = tile_base_origin_x_;
    layout.tile_base_origin_z = tile_base_origin_z_;
    layout.tile_active = tile_active_;
    return layout;
}

bool World::restoreLayoutState(const WorldLayoutState& layout) {
    if (layout.cells_x < 2 || layout.cells_z < 2 || layout.cell_size <= 0.0f) return false;
    if (layout.tile_cells_x < 2 || layout.tile_cells_z < 2 || layout.tiles_x < 1 || layout.tiles_z < 1) return false;
    if (!std::isfinite(layout.terrain_origin_x) || !std::isfinite(layout.terrain_origin_z) ||
        !std::isfinite(layout.tile_base_origin_x) || !std::isfinite(layout.tile_base_origin_z)) {
        return false;
    }
    const size_t expected_tiles = static_cast<size_t>(layout.tiles_x) * static_cast<size_t>(layout.tiles_z);
    if (layout.tile_active.size() != expected_tiles) return false;
    if (terrain_.initWithOrigin(layout.cells_x, layout.cells_z, layout.cell_size, layout.terrain_origin_x,
                                layout.terrain_origin_z) != 0) {
        return false;
    }
    if (region_map_.init(layout.cells_x, layout.cells_z) != 0) return false;
    terrain_materials_.reset(layout.cells_x, layout.cells_z);
    terrain_materials_.setGridOffset(terrain_.originX() + terrain_.sizeX() * 0.5f,
                                     terrain_.originZ() + terrain_.sizeZ() * 0.5f);
    vegetation_.reset(layout.cells_x, layout.cells_z);
    tile_cells_x_ = layout.tile_cells_x;
    tile_cells_z_ = layout.tile_cells_z;
    tiles_x_ = layout.tiles_x;
    tiles_z_ = layout.tiles_z;
    tile_origin_x_ = layout.tile_origin_x;
    tile_origin_z_ = layout.tile_origin_z;
    tile_base_origin_x_ = layout.tile_base_origin_x;
    tile_base_origin_z_ = layout.tile_base_origin_z;
    tile_active_ = layout.tile_active;
    for (unsigned char& active : tile_active_) active = active != 0 ? 1 : 0;
    tile_ownership_.clear();
    physics_.setTerrain([this](float wx, float wz) {
        return terrain_.isWorldCellActive(wx, wz) ? terrain_.worldHeight(wx, wz) : -1000000.0f;
    },
                        [this](float wx, float wz) { return terrain_.normalAtWorld(wx, wz); });
    physics_signature_.clear();
    probes.clear();
    scene_generation_ = nextRenderId();
    return true;
}

bool World::expandMap(int left_tiles, int right_tiles, int top_tiles, int bottom_tiles) {
    if (!canExpandMap(left_tiles, right_tiles, top_tiles, bottom_tiles)) return false;
    if (left_tiles == 0 && right_tiles == 0 && top_tiles == 0 && bottom_tiles == 0) return true;
    if (tile_cells_x_ <= 0 || tile_cells_z_ <= 0 || terrain_.cellsX() <= 0 || terrain_.cellsZ() <= 0) return false;
    const long long add_left = static_cast<long long>(left_tiles) * tile_cells_x_;
    const long long add_right = static_cast<long long>(right_tiles) * tile_cells_x_;
    const long long add_top = static_cast<long long>(top_tiles) * tile_cells_z_;
    const long long add_bottom = static_cast<long long>(bottom_tiles) * tile_cells_z_;
    const long long new_cells_x = static_cast<long long>(terrain_.cellsX()) + add_left + add_right;
    const long long new_cells_z = static_cast<long long>(terrain_.cellsZ()) + add_top + add_bottom;
    constexpr long long kMaxCellsPerAxis = 2048;
    if (new_cells_x > kMaxCellsPerAxis || new_cells_z > kMaxCellsPerAxis) return false;
    if (!terrain_.expand(static_cast<int>(add_left), static_cast<int>(add_right), static_cast<int>(add_top),
                         static_cast<int>(add_bottom))) {
        return false;
    }
    terrain_materials_.expand(static_cast<int>(add_left), static_cast<int>(add_right), static_cast<int>(add_top),
                              static_cast<int>(add_bottom));
    terrain_materials_.setGridOffset(terrain_.originX() + terrain_.sizeX() * 0.5f,
                                     terrain_.originZ() + terrain_.sizeZ() * 0.5f);
    vegetation_.expand(static_cast<int>(add_left), static_cast<int>(add_right), static_cast<int>(add_top),
                       static_cast<int>(add_bottom));
    region_map_.expand(static_cast<int>(add_left), static_cast<int>(add_right), static_cast<int>(add_top),
                       static_cast<int>(add_bottom));
    const int old_tiles_x = tiles_x_;
    const int old_tiles_z = tiles_z_;
    const int new_tiles_x = old_tiles_x + left_tiles + right_tiles;
    const int new_tiles_z = old_tiles_z + top_tiles + bottom_tiles;
    std::vector<unsigned char> next_active(static_cast<size_t>(new_tiles_x) * static_cast<size_t>(new_tiles_z), 1);
    for (int tz = 0; tz < old_tiles_z; ++tz) {
        for (int tx = 0; tx < old_tiles_x; ++tx) {
            const size_t source = static_cast<size_t>(tz) * static_cast<size_t>(old_tiles_x) + static_cast<size_t>(tx);
            const size_t target = static_cast<size_t>(tz + top_tiles) * static_cast<size_t>(new_tiles_x) +
                                  static_cast<size_t>(tx + left_tiles);
            next_active[target] = source < tile_active_.size() ? tile_active_[source] : 1;
        }
    }
    tile_active_ = std::move(next_active);
    tiles_x_ += left_tiles + right_tiles;
    tiles_z_ += top_tiles + bottom_tiles;
    tile_origin_x_ -= left_tiles;
    tile_origin_z_ -= top_tiles;
    refreshTileOwnership();
    probes.clear();
    scene_generation_ = nextRenderId();
    LOG_FILE_INFO("world expanded to {}x{} cells, tiles {}x{}", terrain_.cellsX(), terrain_.cellsZ(), tiles_x_,
                  tiles_z_);
    return true;
}

bool World::removeMapTiles(int left_tiles, int right_tiles, int top_tiles, int bottom_tiles) {
    if (left_tiles < 0 || right_tiles < 0 || top_tiles < 0 || bottom_tiles < 0) return false;
    if (left_tiles == 0 && right_tiles == 0 && top_tiles == 0 && bottom_tiles == 0) return true;
    if (tile_cells_x_ <= 0 || tile_cells_z_ <= 0 || terrain_.cellsX() <= 0 || terrain_.cellsZ() <= 0) return false;
    if (static_cast<long long>(left_tiles) + right_tiles >= tiles_x_ ||
        static_cast<long long>(top_tiles) + bottom_tiles >= tiles_z_) {
        return false;
    }
    const long long left_cells = static_cast<long long>(left_tiles) * tile_cells_x_;
    const long long right_cells = static_cast<long long>(right_tiles) * tile_cells_x_;
    const long long top_cells = static_cast<long long>(top_tiles) * tile_cells_z_;
    const long long bottom_cells = static_cast<long long>(bottom_tiles) * tile_cells_z_;
    refreshTileOwnership();
    std::vector<TileCoord> removed_tiles;
    removed_tiles.reserve(static_cast<size_t>(tiles_x_) * static_cast<size_t>(tiles_z_));
    for (int iz = 0; iz < tiles_z_; ++iz) {
        for (int ix = 0; ix < tiles_x_; ++ix) {
            const bool removed = ix < left_tiles || ix >= tiles_x_ - right_tiles || iz < top_tiles ||
                                 iz >= tiles_z_ - bottom_tiles;
            if (removed) removed_tiles.push_back(TileCoord{tile_origin_x_ + ix, tile_origin_z_ + iz});
        }
    }
    const std::vector<TileResourceImpact> impacts = tile_ownership_.removeTiles(removed_tiles);
    if (!terrain_.shrink(static_cast<int>(left_cells), static_cast<int>(right_cells), static_cast<int>(top_cells),
                         static_cast<int>(bottom_cells))) {
        refreshTileOwnership();
        return false;
    }
    terrain_materials_.shrink(static_cast<int>(left_cells), static_cast<int>(right_cells), static_cast<int>(top_cells),
                              static_cast<int>(bottom_cells));
    terrain_materials_.setGridOffset(terrain_.originX() + terrain_.sizeX() * 0.5f,
                                     terrain_.originZ() + terrain_.sizeZ() * 0.5f);
    vegetation_.shrink(static_cast<int>(left_cells), static_cast<int>(right_cells), static_cast<int>(top_cells),
                       static_cast<int>(bottom_cells));
    region_map_.shrink(static_cast<int>(left_cells), static_cast<int>(right_cells), static_cast<int>(top_cells),
                       static_cast<int>(bottom_cells));
    const int old_tiles_x = tiles_x_;
    const int old_tiles_z = tiles_z_;
    const int new_tiles_x = old_tiles_x - left_tiles - right_tiles;
    const int new_tiles_z = old_tiles_z - top_tiles - bottom_tiles;
    std::vector<unsigned char> next_active(static_cast<size_t>(new_tiles_x) * static_cast<size_t>(new_tiles_z), 1);
    for (int tz = 0; tz < new_tiles_z; ++tz) {
        for (int tx = 0; tx < new_tiles_x; ++tx) {
            const size_t source = static_cast<size_t>(tz + top_tiles) * static_cast<size_t>(old_tiles_x) +
                                  static_cast<size_t>(tx + left_tiles);
            next_active[static_cast<size_t>(tz) * static_cast<size_t>(new_tiles_x) + static_cast<size_t>(tx)] =
                source < tile_active_.size() ? tile_active_[source] : 1;
        }
    }
    tile_active_ = std::move(next_active);
    tiles_x_ -= left_tiles + right_tiles;
    tiles_z_ -= top_tiles + bottom_tiles;
    tile_origin_x_ += left_tiles;
    tile_origin_z_ += top_tiles;
    refreshTileOwnership();
    for (const TileResourceImpact& impact : impacts) {
        if (impact.resource.kind == kTileResourceRegion) continue;
        if (tile_resource_impact_handler_) {
            tile_resource_impact_handler_(impact.resource, impact.fully_removed);
        }
    }
    probes.clear();
    scene_generation_ = nextRenderId();
    LOG_FILE_INFO("world tiles removed: left {} right {} top {} bottom {}, now {}x{} cells, tiles {}x{}", left_tiles,
                  right_tiles, top_tiles, bottom_tiles, terrain_.cellsX(), terrain_.cellsZ(), tiles_x_, tiles_z_);
    return true;
}

bool World::tileInRange(const TileCoord& tile) const {
    return tile.x >= tile_origin_x_ && tile.x < tile_origin_x_ + tiles_x_ && tile.z >= tile_origin_z_ &&
           tile.z < tile_origin_z_ + tiles_z_;
}

bool World::canAddMapTile(const TileCoord& tile) const {
    if (tileIsActive(tile)) return false;
    const bool adjacent = tileIsActive(TileCoord{tile.x - 1, tile.z}) ||
                          tileIsActive(TileCoord{tile.x + 1, tile.z}) ||
                          tileIsActive(TileCoord{tile.x, tile.z - 1}) ||
                          tileIsActive(TileCoord{tile.x, tile.z + 1});
    if (!adjacent) return false;
    const int left = std::max(0, tile_origin_x_ - tile.x);
    const int right = std::max(0, tile.x - (tile_origin_x_ + tiles_x_ - 1));
    const int top = std::max(0, tile_origin_z_ - tile.z);
    const int bottom = std::max(0, tile.z - (tile_origin_z_ + tiles_z_ - 1));
    if (left > 1 || right > 1 || top > 1 || bottom > 1) return false;
    return canExpandMap(left, right, top, bottom);
}

bool World::addMapTile(const TileCoord& tile) {
    if (!canAddMapTile(tile)) return false;
    const int old_origin_x = tile_origin_x_;
    const int old_origin_z = tile_origin_z_;
    const int old_tiles_x = tiles_x_;
    const int old_tiles_z = tiles_z_;
    const int left = std::max(0, old_origin_x - tile.x);
    const int right = std::max(0, tile.x - (old_origin_x + old_tiles_x - 1));
    const int top = std::max(0, old_origin_z - tile.z);
    const int bottom = std::max(0, tile.z - (old_origin_z + old_tiles_z - 1));
    const bool expanded = left > 0 || right > 0 || top > 0 || bottom > 0;
    if (expanded && !expandMap(left, right, top, bottom)) return false;
    auto clear_tile_cells = [&](int ix, int iz) {
        const int cell_x0 = std::clamp(ix * tile_cells_x_, 0, terrain_.cellsX());
        const int cell_z0 = std::clamp(iz * tile_cells_z_, 0, terrain_.cellsZ());
        const int cell_x1 = std::clamp(cell_x0 + tile_cells_x_, 0, terrain_.cellsX());
        const int cell_z1 = std::clamp(cell_z0 + tile_cells_z_, 0, terrain_.cellsZ());
        terrain_.setCellsActive(cell_x0, cell_z0, cell_x1, cell_z1, false);
        terrain_materials_.clearCellsRect(cell_x0, cell_z0, cell_x1, cell_z1);
        vegetation_.clearCellsRect(cell_x0, cell_z0, cell_x1, cell_z1);
        region_map_.clearCellsRect(cell_x0, cell_z0, cell_x1, cell_z1);
    };
    if (expanded) {
        for (int nz = 0; nz < tiles_z_; ++nz) {
            for (int nx = 0; nx < tiles_x_; ++nx) {
                const int tx = tile_origin_x_ + nx;
                const int tz = tile_origin_z_ + nz;
                const bool inside_old = tx >= old_origin_x && tx < old_origin_x + old_tiles_x &&
                                        tz >= old_origin_z && tz < old_origin_z + old_tiles_z;
                if (inside_old || (tx == tile.x && tz == tile.z)) continue;
                tile_active_[static_cast<size_t>(nz) * static_cast<size_t>(tiles_x_) + static_cast<size_t>(nx)] = 0;
                clear_tile_cells(nx, nz);
            }
        }
    }
    const int target_ix = tile.x - tile_origin_x_;
    const int target_iz = tile.z - tile_origin_z_;
    if (target_ix < 0 || target_ix >= tiles_x_ || target_iz < 0 || target_iz >= tiles_z_) return false;
    const size_t target_index =
        static_cast<size_t>(target_iz) * static_cast<size_t>(tiles_x_) + static_cast<size_t>(target_ix);
    if (target_index >= tile_active_.size()) return false;
    tile_active_[target_index] = 1;
    const int cell_x0 = std::clamp(target_ix * tile_cells_x_, 0, terrain_.cellsX());
    const int cell_z0 = std::clamp(target_iz * tile_cells_z_, 0, terrain_.cellsZ());
    const int cell_x1 = std::clamp(cell_x0 + tile_cells_x_, 0, terrain_.cellsX());
    const int cell_z1 = std::clamp(cell_z0 + tile_cells_z_, 0, terrain_.cellsZ());
    terrain_.setCellsActive(cell_x0, cell_z0, cell_x1, cell_z1, true);
    terrain_.markDirty();
    refreshTileOwnership();
    probes.clear();
    scene_generation_ = nextRenderId();
    LOG_FILE_INFO("world tile ({},{}) added{}, active tiles {}/{}, grid {}x{}", tile.x, tile.z,
                  expanded ? " with grid expansion" : " inside existing bounds", activeTileCount(),
                  tiles_x_ * tiles_z_, tiles_x_, tiles_z_);
    return true;
}

bool World::tileIsActive(const TileCoord& tile) const {
    if (!tileInRange(tile)) return false;
    const int ix = tile.x - tile_origin_x_;
    const int iz = tile.z - tile_origin_z_;
    const size_t index = static_cast<size_t>(iz) * static_cast<size_t>(tiles_x_) + static_cast<size_t>(ix);
    return index >= tile_active_.size() || tile_active_[index] != 0;
}

int World::activeTileCount() const {
    int count = 0;
    const size_t expected = static_cast<size_t>(tiles_x_) * static_cast<size_t>(tiles_z_);
    if (tile_active_.size() != expected) return tiles_x_ * tiles_z_;
    for (unsigned char active : tile_active_) {
        if (active != 0) ++count;
    }
    return count;
}

bool World::tileWorldBounds(const TileCoord& tile, float* min_x, float* min_z, float* max_x, float* max_z) const {
    if (tile_cells_x_ <= 0 || tile_cells_z_ <= 0 || terrain_.cellSize() <= 0.0f) return false;
    const float tile_world_x = static_cast<float>(tile_cells_x_) * terrain_.cellSize();
    const float tile_world_z = static_cast<float>(tile_cells_z_) * terrain_.cellSize();
    const float x0 = tile_base_origin_x_ + static_cast<float>(tile.x) * tile_world_x;
    const float z0 = tile_base_origin_z_ + static_cast<float>(tile.z) * tile_world_z;
    if (min_x) *min_x = x0;
    if (min_z) *min_z = z0;
    if (max_x) *max_x = x0 + tile_world_x;
    if (max_z) *max_z = z0 + tile_world_z;
    return true;
}

bool World::deleteMapTile(const TileCoord& tile) {
    if (!tileIsActive(tile)) return false;
    if (activeTileCount() <= 1) return false;
    const int ix = tile.x - tile_origin_x_;
    const int iz = tile.z - tile_origin_z_;
    refreshTileOwnership();
    const std::vector<TileResourceImpact> impacts = tile_ownership_.removeTiles({tile});
    tile_active_[static_cast<size_t>(iz) * static_cast<size_t>(tiles_x_) + static_cast<size_t>(ix)] = 0;
    const int cell_x0 = std::clamp(ix * tile_cells_x_, 0, terrain_.cellsX());
    const int cell_z0 = std::clamp(iz * tile_cells_z_, 0, terrain_.cellsZ());
    const int cell_x1 = std::clamp(cell_x0 + tile_cells_x_, 0, terrain_.cellsX());
    const int cell_z1 = std::clamp(cell_z0 + tile_cells_z_, 0, terrain_.cellsZ());
    terrain_.setCellsActive(cell_x0, cell_z0, cell_x1, cell_z1, false);
    terrain_materials_.clearCellsRect(cell_x0, cell_z0, cell_x1, cell_z1);
    vegetation_.clearCellsRect(cell_x0, cell_z0, cell_x1, cell_z1);
    region_map_.clearCellsRect(cell_x0, cell_z0, cell_x1, cell_z1);
    refreshTileOwnership();
    for (const TileResourceImpact& impact : impacts) {
        if (impact.resource.kind == kTileResourceRegion) continue;
        if (tile_resource_impact_handler_) {
            tile_resource_impact_handler_(impact.resource, impact.fully_removed);
        }
    }
    probes.clear();
    scene_generation_ = nextRenderId();
    terrain_.markDirty();
    LOG_FILE_INFO("world tile ({},{}) deleted, active tiles {}/{}", tile.x, tile.z, activeTileCount(),
                  tiles_x_ * tiles_z_);
    return true;
}

bool World::tileCoordAtWorld(const Vec3& world, TileCoord* out_coord) const {
    if (!out_coord || tile_cells_x_ <= 0 || tile_cells_z_ <= 0 || terrain_.cellSize() <= 0.0f) return false;
    const float tile_world_x = static_cast<float>(tile_cells_x_) * terrain_.cellSize();
    const float tile_world_z = static_cast<float>(tile_cells_z_) * terrain_.cellSize();
    const float rel_x = (world.x - tile_base_origin_x_) / tile_world_x;
    const float rel_z = (world.z - tile_base_origin_z_) / tile_world_z;
    if (!std::isfinite(rel_x) || !std::isfinite(rel_z)) return false;
    const int tx = static_cast<int>(std::floor(rel_x));
    const int tz = static_cast<int>(std::floor(rel_z));
    out_coord->x = tx;
    out_coord->z = tz;
    return tx >= tile_origin_x_ && tx < tile_origin_x_ + tiles_x_ && tz >= tile_origin_z_ &&
           tz < tile_origin_z_ + tiles_z_;
}

void World::refreshTileOwnership() {
    tile_ownership_.removeResourceKind(kTileResourceRegion);
    if (tile_cells_x_ <= 0 || tile_cells_z_ <= 0) return;
    const int cells_x = region_map_.cellsX();
    const int cells_z = region_map_.cellsZ();
    const std::vector<int>& cells = region_map_.cells();
    if (static_cast<int>(cells.size()) != cells_x * cells_z) return;
    std::vector<int> tile_regions;
    tile_regions.reserve(static_cast<size_t>(tile_cells_x_) * static_cast<size_t>(tile_cells_z_));
    for (int tz = 0; tz < tiles_z_; ++tz) {
        const int z0 = tz * tile_cells_z_;
        const int z1 = std::min(z0 + tile_cells_z_, cells_z);
        for (int tx = 0; tx < tiles_x_; ++tx) {
            const size_t tile_index = static_cast<size_t>(tz) * static_cast<size_t>(tiles_x_) + static_cast<size_t>(tx);
            if (tile_index < tile_active_.size() && tile_active_[tile_index] == 0) continue;
            const int x0 = tx * tile_cells_x_;
            const int x1 = std::min(x0 + tile_cells_x_, cells_x);
            tile_regions.clear();
            for (int z = z0; z < z1; ++z) {
                for (int x = x0; x < x1; ++x) {
                    const int region_id =
                        cells[static_cast<size_t>(z) * static_cast<size_t>(cells_x) + static_cast<size_t>(x)];
                    if (region_id > 0) tile_regions.push_back(region_id);
                }
            }
            std::sort(tile_regions.begin(), tile_regions.end());
            tile_regions.erase(std::unique(tile_regions.begin(), tile_regions.end()), tile_regions.end());
            const TileCoord coord{tile_origin_x_ + tx, tile_origin_z_ + tz};
            for (int region_id : tile_regions) {
                tile_ownership_.add(coord, kTileResourceRegion, region_id);
            }
        }
    }
}

void World::setPaused(bool paused) {
    paused_ = paused;
    SoundSystem::instance().setPaused(paused);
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

int World::applyImpulseToActor(int actor_id, const Vec3& impulse) {
    Actor* actor = findActor(actor_id);
    if (!actor) return -1;
    if (!std::isfinite(impulse.x) || !std::isfinite(impulse.y) || !std::isfinite(impulse.z)) return -4;
    // 首次在游戏开始脚本中调用时物理刚体可能尚未构建，先按当前场景同步。
    syncPhysicsFromScene();
    RigidBody* body = physics_.findBody(actor_id);
    if (!body) return -2;
    if (body->motion != ActorMotionType::Dynamic) return -3;
    if (!physics_.applyImpulseToActor(actor_id, impulse)) return -3;
    return 0;
}

void World::update(float dt) {
    SoundSystem::instance().setAssetRoot(asset_root);
    if (paused_ || dt <= 0.0f) return;
    SoundSystem::instance().update(dt);
    if (!movers_.empty()) {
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
            const float current_terrain_penetration = terrainPenetrationAt(*actor, current);
            const float allowed_terrain_penetration = std::max(current_terrain_penetration, 0.0f) + 0.01f;
            while (travel > 1e-5f) {
                const float step = std::min(std::min(travel, max_substep), remaining);
                const Vec3 next = current + direction * step;
                if (move.stop_on_obstacle &&
                    (collidesWithOtherActor(*actor, next) ||
                     terrainPenetrationAt(*actor, next) > allowed_terrain_penetration)) {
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
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (!actor) continue;
        for (const std::shared_ptr<Component>& component : actor->components()) {
            auto* skeletal = component ? dynamic_cast<SkeletalMeshComponent*>(component.get()) : nullptr;
            if (skeletal) skeletal->advanceAnimation(dt);
        }
    }
    vegetation_.advance(dt);
    syncPhysicsFromScene();
    physics_.step(dt);
    writeBackPhysicsToActors();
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
    vegetation_.reset(0, 0);
    tile_ownership_.clear();
    tile_active_.clear();
    actors_.clear();
    movers_.clear();
    lights_.clear();
    groups_.clear();
    next_group_id_ = 1;
    paused_ = false;
    physics_.clear();
    physics_signature_.clear();
    skeletal_cache_.clear();
    animation_cache_.clear();
    for (auto& mesh : primitives_) mesh.clear();
    return 0;
}

int World::buildDemoScene(int seed) {
    scene_generation_ = nextRenderId();
    probes.clear();
    terrain_.reset(0.0f);
    terrain_.generateHills(46.0f, seed);
    vegetation_.clearCoverage();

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
    groups_.clear();
    next_group_id_ = 1;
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
    refreshTileOwnership();
    LOG_FILE_INFO("demo scene built: {} objects, {} regions, {} lights", actors_.size(),
                  region_map_.regions().size() - 1, lights_.size());
    return 0;
}

std::shared_ptr<Actor> World::createActorByType(const std::string& type_key) const {
    if (actor_factory_) {
        if (std::shared_ptr<Actor> created = actor_factory_(type_key)) return created;
    }
    return std::make_shared<Actor>();
}

Actor& World::addActor(std::shared_ptr<Actor> actor) {
    if (!actor) actor = std::make_shared<Actor>();
    if (actor->id() == 0) actor->setId(next_actor_id_++);
    if (actor->name().empty()) {
        actor->setName(makeUniqueName(std::string(actor->defaultNamePrefix()) + " " + std::to_string(actor->id())));
    }
    actor->setPaused(paused_);
    actors_.push_back(std::move(actor));
    return *actors_.back();
}

Actor& World::spawnPrimitive(PrimitiveKind kind, const Vec3& position) {
    std::shared_ptr<Actor> actor = std::make_shared<Actor>();
    actor->setPosition(position);
    actor->setColor(Vec3(0.80f, 0.80f, 0.84f));
    actor->physics().enabled = true;
    actor->physics().motion = ActorMotionType::Static;
    Component* mesh_component = actor->addComponent(std::make_shared<StaticMeshComponent>(kind));
    actor->addChildComponent(mesh_component, std::make_shared<ColliderComponent>(kind));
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

int World::addGroup(const std::string& name) {
    GroupInfo info;
    info.id = next_group_id_++;
    std::string candidate = trimmedName(name);
    if (candidate.empty()) candidate = "Group " + std::to_string(info.id);
    if (std::any_of(groups_.begin(), groups_.end(), [&](const GroupInfo& existing) {
            return canonicalName(existing.name) == canonicalName(candidate);
        })) {
        for (int suffix = 2;; ++suffix) {
            const std::string unique = candidate + " " + std::to_string(suffix);
            const bool used = std::any_of(groups_.begin(), groups_.end(), [&](const GroupInfo& existing) {
                return canonicalName(existing.name) == canonicalName(unique);
            });
            if (!used) {
                candidate = unique;
                break;
            }
        }
    }
    info.name = candidate;
    info.color = RegionMap::paletteColor(static_cast<int>(groups_.size()));
    groups_.push_back(std::move(info));
    return groups_.back().id;
}

bool World::removeGroup(int group_id) {
    if (group_id <= 0) return false;
    auto it = std::find_if(groups_.begin(), groups_.end(),
                           [group_id](const GroupInfo& info) { return info.id == group_id; });
    if (it == groups_.end()) return false;
    groups_.erase(it);
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor && actor->groupId() == group_id) actor->setGroupId(0);
    }
    for (RegionInfo& region : region_map_.regions()) {
        if (region.group_id == group_id) region.group_id = 0;
    }
    region_map_.markDirty();
    return true;
}

bool World::renameGroup(int group_id, const std::string& name) {
    GroupInfo* info = findGroup(group_id);
    if (!info) return false;
    const std::string trimmed = trimmedName(name);
    if (trimmed.empty()) return false;
    const std::string key = canonicalName(trimmed);
    for (const GroupInfo& other : groups_) {
        if (other.id != group_id && canonicalName(other.name) == key) return false;
    }
    info->name = trimmed;
    return true;
}

bool World::setGroupColor(int group_id, const Vec3& color) {
    GroupInfo* info = findGroup(group_id);
    if (!info) return false;
    info->color = Vec3(clampf(color.x, 0.0f, 1.0f), clampf(color.y, 0.0f, 1.0f), clampf(color.z, 0.0f, 1.0f));
    region_map_.markDirty();
    return true;
}

const GroupInfo* World::findGroup(int group_id) const {
    for (const GroupInfo& info : groups_) {
        if (info.id == group_id) return &info;
    }
    return nullptr;
}

GroupInfo* World::findGroup(int group_id) {
    for (GroupInfo& info : groups_) {
        if (info.id == group_id) return &info;
    }
    return nullptr;
}

bool World::setActorGroup(int actor_id, int group_id) {
    if (group_id != 0 && !findGroup(group_id)) return false;
    Actor* actor = findActor(actor_id);
    if (!actor) return false;
    actor->setGroupId(group_id);
    return true;
}

bool World::setRegionGroup(int region_id, int group_id) {
    if (group_id != 0 && !findGroup(group_id)) return false;
    for (RegionInfo& region : region_map_.regions()) {
        if (region.id != region_id) continue;
        if (region.group_id == group_id) return true;
        region.group_id = group_id;
        region_map_.markDirty();
        return true;
    }
    return false;
}

void World::replaceGroups(const std::vector<GroupInfo>& groups) {
    groups_ = groups;
    next_group_id_ = 1;
    for (const GroupInfo& info : groups_) next_group_id_ = std::max(next_group_id_, info.id + 1);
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
    Mesh combined;
    for (const std::shared_ptr<Component>& component_ptr : actor.components()) {
        const StaticMeshComponent* mesh_component =
            component_ptr ? dynamic_cast<const StaticMeshComponent*>(component_ptr.get()) : nullptr;
        if (!mesh_component) continue;
        const Mesh base = resolveMesh(*mesh_component).transformed(mesh_component->worldTransformMatrix(actor));
        if (base.empty()) continue;
        const unsigned int base_index = static_cast<unsigned int>(combined.vertices.size());
        combined.vertices.insert(combined.vertices.end(), base.vertices.begin(), base.vertices.end());
        combined.indices.reserve(combined.indices.size() + base.indices.size());
        for (unsigned int index : base.indices) combined.indices.push_back(base_index + index);
    }
    // 返回的是临时组合网格，保持 revision = 0，避免被 GPU 静态网格缓存按对象地址错误复用。
    return combined;
}

namespace detail_world {

// 根组件为碰撞体的 Actor（如碰撞体积/空气墙）的世界包围盒：用碰撞体形状局部包围盒按旋转/位置变换。
Aabb actorColliderBounds(const Actor& actor, const Vec3& position) {
    Aabb box;
    box.min = Vec3(1e30f);
    box.max = Vec3(-1e30f);
    bool found = false;
    const Mat4 rot = Mat4::rotationEulerDegrees(actor.rotationDegrees());
    const ColliderComponent* root_collider = dynamic_cast<const ColliderComponent*>(actor.rootComponent());
    for (const std::shared_ptr<Component>& component : actor.components()) {
        const ColliderComponent* collider = component ? dynamic_cast<const ColliderComponent*>(component.get()) : nullptr;
        if (!collider) continue;
        if (root_collider && collider != root_collider) continue;
        const ColliderShape& shape = const_cast<ColliderComponent*>(collider)->ensureShape(actor.scale());
        const Aabb& local = shape.local_bounds;
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                              ((i & 4) ? local.max.z : local.min.z));
            box.grow(rot.transformVector(corner) + position);
        }
        found = true;
    }
    if (!found) box.grow(position);
    return box;
}

}  // namespace detail_world

Aabb World::objectBounds(const Actor& actor) const {
    Aabb box;
    box.min = Vec3(1e30f);
    box.max = Vec3(-1e30f);
    bool any_mesh = false;
    for (const std::shared_ptr<Component>& component_ptr : actor.components()) {
        const StaticMeshComponent* mesh_component =
            component_ptr ? dynamic_cast<const StaticMeshComponent*>(component_ptr.get()) : nullptr;
        if (!mesh_component) continue;
        const Aabb local = mesh_component->meshAsset() ? mesh_component->meshAsset()->bounds : resolveMesh(*mesh_component).bounds();
        const Mat4 model = mesh_component->worldTransformMatrix(actor);
        for (int i = 0; i < 8; ++i) {
            Vec3 corner(((i & 1) ? local.max.x : local.min.x), ((i & 2) ? local.max.y : local.min.y),
                        ((i & 4) ? local.max.z : local.min.z));
            box.grow(model.transformPoint(corner));
        }
        any_mesh = true;
    }
    if (!any_mesh) return actorColliderBounds(actor, actor.position());
    return box;
}

Vec3 World::skyZenith() const {
    if (!sky_.enabled) return Vec3(0.0f);
    const float light = sun_.enabled ? sunLightLevel(sun_) : 1.0f;
    return skyPaletteZenith(sun_.direction, light);
}

Vec3 World::skyHorizon() const {
    if (!sky_.enabled) return Vec3(0.0f);
    const float light = sun_.enabled ? sunLightLevel(sun_) : 1.0f;
    return skyPaletteHorizon(sun_.direction, light);
}

Vec3 World::skyGround() const {
    if (!sky_.enabled) return Vec3(0.0f);
    const float light = sun_.enabled ? sunLightLevel(sun_) : 1.0f;
    return skyPaletteGround(sun_.direction, light);
}

ShadeEnv World::makeShadeEnv(const Vec3& eye) const {
    ShadeEnv env;
    env.eye = eye;
    env.sun = sun_;
    env.lights = lights_;
    env.fog_density = 0.00040f;
    const float sun_light = sun_.enabled ? sunLightLevel(sun_) : 1.0f;
    const Vec3 palette_zenith = skyPaletteZenith(sun_.direction, sun_light);
    const Vec3 palette_horizon = skyPaletteHorizon(sun_.direction, sun_light);
    const Vec3 palette_ground = skyPaletteGround(sun_.direction, sun_light);
    if (sun_.enabled) {
        const float ambient_scale = sun_.physical ? clampf(sun_light, 0.0f, 1.0f)
                                                  : clampf(sun_.intensity / 1.45f, 0.0f, 1.0f);
        env.ambient_sky = (decodeColor(palette_zenith) * 0.60f + Vec3(0.025f)) * ambient_scale;
        env.ambient_ground = decodeColor(palette_ground) * 0.45f * ambient_scale;
    } else {
        env.sun.intensity = 0.0f;
        env.ambient_sky = Vec3(0.0f);
        env.ambient_ground = Vec3(0.0f);
    }
    if (sky_.enabled) {
        env.fog_color = decodeColor(palette_horizon) * 0.95f;
        env.sky_zenith = decodeColor(palette_zenith);
        env.sky_ground = decodeColor(palette_ground);
        env.sky_night = skyNightFactor(sun_.direction, sun_light);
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
            env.sun_brightness = sun_app.brightness * sun_light;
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
        env.sky_night = 0.0f;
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
    env.shadow_center = Vec3(terrain_.originX() + terrain_.sizeX() * 0.5f, 20.0f,
                             terrain_.originZ() + terrain_.sizeZ() * 0.5f);
    // 阴影正交范围只需覆盖地形外接圆；收紧范围提高有效阴影像素密度，减少低角度侧光下边缘的拉伸与模糊。
    const float half_diag = 0.5f * std::sqrt(terrain_.sizeX() * terrain_.sizeX() + terrain_.sizeZ() * terrain_.sizeZ());
    env.shadow_extent = half_diag * 1.08f + 10.0f;

    // 地面着色层（行政区划）：直接把覆盖图交给着色器，逐像素调制地表反照率。
    env.overlay.texels = region_map_.overlayTexels();
    env.overlay.distance = region_map_.overlayDistance();
    env.overlay.width = region_map_.overlayWidth();
    env.overlay.height = region_map_.overlayHeight();
    env.overlay.world_origin = Vec3(terrain_.originX(), 0.0f, terrain_.originZ());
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
            env.overlay.highlight_color = decodeColor(region_map_.regionDisplayColor(hover_region));
        }
    }
    applyLighting(*this, env);
    return env;
}

int World::saveScene(const std::string& path) const {
    return saveSceneText(path, saveSceneToString());
}

int World::saveSceneText(const std::string& path, const std::string& text) {
    if (text.empty()) return -1;
    const auto file = std::filesystem::u8path(path);
    if (text.compare(0, 12, "cec_scene 18") == 0 || text.compare(0, 12, "cec_scene 19") == 0) {
        std::ifstream old(file, std::ios::binary);
        std::string tag;
        int version = 0;
        if (old >> tag >> version && tag == "cec_scene" && version < 18) {
            old.close();
            auto backup = file;
            backup += ".pre18.bak";
            std::error_code ec;
            std::filesystem::copy_file(file, backup, std::filesystem::copy_options::skip_existing, ec);
            if (ec) return -1;
        }
    }
    std::ofstream out(file, std::ios::binary);
    if (!out.is_open()) {
        LOG_FILE_ERROR("cannot open scene for writing: {}", path);
        return -1;
    }
    out << text;
    out.flush();
    if (!out.good()) return -1;
    LOG_FILE_INFO("scene saved to {}", path);
    return 0;
}

std::string World::saveSceneToString() const {
    std::ostringstream out;
    bool external = false;
    bool skeletal = false;
    for (const auto& actor : actors_) if (actor) {
        for (const auto& c : actor->components()) {
            const auto* mesh = dynamic_cast<const StaticMeshComponent*>(c.get());
            if (!mesh) continue;
            if (dynamic_cast<const SkeletalMeshComponent*>(mesh) != nullptr) skeletal = true;
            if (mesh->meshAsset() && mesh->meshAssetId().empty()) {
                LOG_FILE_ERROR("Cannot serialize a transient mesh without an asset reference");
                return {};
            }
            if (!mesh->meshAssetId().empty()) external = true;
        }
    }
    out << std::setprecision(9) << "cec_scene " << (skeletal ? 19 : (external ? 18 : 17)) << '\n';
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
            << actor.effectiveTypeKey() << ' ' << component_count;
        // v15：Actor 级物理参数集合追加在头部行末尾。
        const ActorPhysics& actor_physics = actor.physics();
        out << ' ' << (actor_physics.enabled ? 1 : 0) << ' ' << actorMotionTypeKey(actor_physics.motion) << ' '
            << (actor_physics.manual_mass ? 1 : 0) << ' ' << actor_physics.mass << ' ' << actor_physics.linear_damping
            << ' ' << actor_physics.angular_damping << ' ' << (actor_physics.lock_rotation ? 1 : 0) << ' '
            << actor_physics.initial_velocity.x << ' ' << actor_physics.initial_velocity.y << ' '
            << actor_physics.initial_velocity.z << ' ' << actor_physics.initial_angular_velocity.x << ' '
            << actor_physics.initial_angular_velocity.y << ' ' << actor_physics.initial_angular_velocity.z << "\n";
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
            const SkeletalMeshComponent* skeletal_component =
                dynamic_cast<const SkeletalMeshComponent*>(component.get());
            const ColliderComponent* collider = dynamic_cast<const ColliderComponent*>(component.get());
            const SoundSourceComponent* sound_component = dynamic_cast<const SoundSourceComponent*>(component.get());
            const CameraComponent* camera_component = dynamic_cast<const CameraComponent*>(component.get());
            if (skeletal_component) {
                out << skeletal_component->typeKey() << ' ' << parent_index << ' '
                    << skeletal_component->localOffset().x << ' ' << skeletal_component->localOffset().y << ' '
                    << skeletal_component->localOffset().z << ' ' << skeletal_component->localRotation().x << ' '
                    << skeletal_component->localRotation().y << ' ' << skeletal_component->localRotation().z << ' '
                    << skeletal_component->localScale().x << ' ' << skeletal_component->localScale().y << ' '
                    << skeletal_component->localScale().z << ' ' << std::quoted(skeletal_component->meshAssetId()) << ' '
                    << skeletal_component->materialSlotCount() << " slots";
                for (int i = 0; i < skeletal_component->materialSlotCount(); ++i) {
                    out << ' ' << std::quoted(i < static_cast<int>(skeletal_component->slot_ids_.size())
                                                  ? skeletal_component->slot_ids_[static_cast<size_t>(i)]
                                                  : std::string());
                }
                out << ' ' << std::quoted(skeletal_component->animationAssetId()) << ' '
                    << skeletal_component->animationClipIndex() << ' ' << skeletal_component->animationTime() << ' '
                    << skeletal_component->animationSpeed() << ' ' << (skeletal_component->animationLoop() ? 1 : 0)
                    << ' ' << (skeletal_component->animationPlaying() ? 1 : 0) << '\n';
            } else if (mesh_component) {
                out << mesh_component->typeKey() << ' ' << parent_index << ' '
                    << primitiveKindKey(mesh_component->mesh());
                // v16：网格体组件的局部变换（偏移 / 旋转 / 缩放）一并序列化。
                out << ' ' << mesh_component->localOffset().x << ' ' << mesh_component->localOffset().y << ' '
                    << mesh_component->localOffset().z << ' ' << mesh_component->localRotation().x << ' '
                    << mesh_component->localRotation().y << ' ' << mesh_component->localRotation().z << ' '
                    << mesh_component->localScale().x << ' ' << mesh_component->localScale().y << ' '
                    << mesh_component->localScale().z;
                if (external) {
                    if (mesh_component->materialSlotCount() > 4096) return {};
                    out << ' ' << std::quoted(mesh_component->meshAssetId()) << ' ' << mesh_component->materialSlotCount();
                    if (!mesh_component->slot_ids_.empty()) {
                        out << " slots";
                        for (const auto& id : mesh_component->slot_ids_) out << ' ' << std::quoted(id);
                    }
                }
                out << '\n';
            } else if (collider) {
                out << collider->typeKey() << ' ' << parent_index << ' '
                    << colliderShapeKey(collider->shapeKind()) << ' ' << collider->lodLevel() << ' '
                    << colliderGenerationModeKey(collider->generationMode()) << ' ' << (collider->trigger() ? 1 : 0)
                    << ' ' << collider->hullVertexBudget() << ' ' << collider->maxParts() << ' '
                    << (collider->hasSourcePrimitive() ? 1 : 0) << ' '
                    << primitiveKindKey(collider->sourcePrimitive()) << ' ' << collider->localOffset().x << ' '
                    << collider->localOffset().y << ' ' << collider->localOffset().z << ' '
                    << collider->localRotation().x << ' ' << collider->localRotation().y << ' '
                    << collider->localRotation().z << ' ' << collider->localScale().x << ' '
                    << collider->localScale().y << ' ' << collider->localScale().z << ' ' << collider->density() << ' '
                    << collider->frictionStatic() << ' ' << collider->frictionDynamic() << ' '
                    << collider->restitution() << ' ' << collider->layer() << ' ' << collider->mask() << ' '
                    << collider->overrideVertices().size();
                for (const Vec3& v : collider->overrideVertices()) {
                    out << ' ' << v.x << ' ' << v.y << ' ' << v.z;
                }
                out << ' ' << colliderShapePresetKey(collider->shapePreset());
                out << "\n";
            } else if (sound_component) {
                out << sound_component->typeKey() << ' ' << parent_index << ' '
                    << sound_component->localOffset().x << ' ' << sound_component->localOffset().y << ' '
                    << sound_component->localOffset().z << ' ' << sound_component->localRotation().x << ' '
                    << sound_component->localRotation().y << ' ' << sound_component->localRotation().z << ' '
                    << sound_component->localScale().x << ' ' << sound_component->localScale().y << ' '
                    << sound_component->localScale().z << ' ' << std::quoted(sound_component->audioAsset()) << ' '
                    << soundPlaybackModeKey(sound_component->playbackMode()) << ' ' << sound_component->volume() << ' '
                    << sound_component->startOffset() << ' ' << sound_component->startDelay() << ' '
                    << sound_component->pitch() << ' ' << sound_component->minDistance() << ' '
                    << sound_component->maxDistance() << ' ' << sound_component->attenuationExponent() << ' '
                    << (sound_component->autoPlay() ? 1 : 0) << ' ' << (sound_component->loop() ? 1 : 0) << "\n";
            } else if (camera_component) {
                out << camera_component->typeKey() << ' ' << parent_index << ' '
                    << camera_component->localOffset().x << ' ' << camera_component->localOffset().y << ' '
                    << camera_component->localOffset().z << ' ' << camera_component->localRotation().x << ' '
                    << camera_component->localRotation().y << ' ' << camera_component->localRotation().z << ' '
                    << camera_component->localScale().x << ' ' << camera_component->localScale().y << ' '
                    << camera_component->localScale().z << ' ' << camera_component->fovDegrees() << ' '
                    << camera_component->nearPlane() << ' ' << camera_component->farPlane() << "\n";
            } else {
                out << component->typeKey() << ' ' << parent_index << "\n";
            }
        }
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
    // 可选尾部段（位于探针之后）：组定义与 Actor/行政区归属。旧版本读取器会忽略尾部，
    // 因此不需要改变场景主版本号；新版本读取时在灯光段之后解析。
    out << "groups " << groups_.size() << '\n';
    for (const GroupInfo& info : groups_) {
        out << info.id << ' ' << info.color.x << ' ' << info.color.y << ' ' << info.color.z << ' '
            << std::quoted(info.name) << '\n';
    }
    size_t grouped_actors = 0;
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor && actor->groupId() > 0) ++grouped_actors;
    }
    out << "actor_groups " << grouped_actors;
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor && actor->groupId() > 0) out << ' ' << actor->id() << ':' << actor->groupId();
    }
    out << '\n';
    size_t grouped_regions = 0;
    for (const RegionInfo& info : regions) {
        if (info.id > 0 && info.group_id > 0) ++grouped_regions;
    }
    out << "region_groups " << grouped_regions;
    for (const RegionInfo& info : regions) {
        if (info.id > 0 && info.group_id > 0) out << ' ' << info.id << ':' << info.group_id;
    }
    out << '\n';
    out << "terrain_layout " << terrain_.originX() << ' ' << terrain_.originZ() << ' ' << tile_cells_x_ << ' '
        << tile_cells_z_ << ' ' << tiles_x_ << ' ' << tiles_z_ << ' ' << tile_base_origin_x_ << ' '
        << tile_base_origin_z_ << ' ' << tile_origin_x_ << ' ' << tile_origin_z_ << '\n';
    size_t inactive_tiles = 0;
    for (unsigned char active : tile_active_) {
        if (active == 0) ++inactive_tiles;
    }
    out << "tile_inactive " << inactive_tiles;
    for (size_t i = 0; i < tile_active_.size(); ++i) {
        if (tile_active_[i] == 0) out << ' ' << i;
    }
    out << '\n';
    out << "vegetation_types " << vegetation_.types().size() << '\n';
    for (const VegetationType& type : vegetation_.types()) {
        out << type.id << ' ' << std::quoted(type.name) << ' ' << type.meshes.size() << ' '
            << type.display_distance << ' ' << type.density << ' ' << type.min_scale << ' ' << type.max_scale << ' '
            << (type.align_to_ground ? 1 : 0) << ' ' << (type.cast_shadow ? 1 : 0) << ' '
            << (type.use_mesh_collision ? 1 : 0) << ' ' << (type.animation_enabled ? 1 : 0) << ' '
            << std::quoted(type.animation_asset_id) << ' ' << type.animation_clip << ' '
            << vegetationAnimationTriggerKey(type.animation_trigger) << ' ' << type.animation_speed << ' '
            << type.wind_strength << ' ' << type.animation_trigger_distance << ' ' << type.seed << ' '
            << type.sparse_distance << '\n';
        for (const VegetationMeshEntry& mesh : type.meshes) {
            out << std::quoted(mesh.mesh_asset_id) << ' ' << (mesh.skeletal ? 1 : 0) << ' ' << mesh.weight << '\n';
        }
        out << type.coverage.size() << ' ' << vegetationPackCoverage(type.coverage) << '\n';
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
    std::string normalized_text;
    const std::string* source_text = &text;
    if (text.find('\r') != std::string::npos) {
        normalized_text = text;
        normalized_text.erase(std::remove(normalized_text.begin(), normalized_text.end(), '\r'),
                              normalized_text.end());
        source_text = &normalized_text;
    }
    std::istringstream in(*source_text);
    std::string token;
    int version = 0;
    in >> token >> version;
    if (!in || token != "cec_scene" || version > 19) {
        LOG_FILE_ERROR("not a scene data");
        return -1;
    }

    int cells_x = 0, cells_z = 0;
    float cell_size = 1.0f;
    in >> token >> cells_x >> cells_z >> cell_size;
    if (!in || token != "grid") return -1;
    if (primitives_[0].empty()) {
        if (init(cells_x, cells_z, cell_size) != 0) return -1;
    } else {
        scene_generation_ = nextRenderId();
        probes.clear();
        if (terrain_.init(cells_x, cells_z, cell_size) != 0 || region_map_.init(cells_x, cells_z) != 0) return -1;
    }
    mesh_cache_.clear();
    skeletal_cache_.clear();
    animation_cache_.clear();

    size_t count = 0;
    in >> token >> count;
    if (token != "heights") return -1;
    std::vector<float> heights(count);
    for (size_t i = 0; i < count; ++i) in >> heights[i];
    terrain_.setHeights(heights);
    tile_cells_x_ = cells_x;
    tile_cells_z_ = cells_z;
    tiles_x_ = 1;
    tiles_z_ = 1;
    tile_origin_x_ = 0;
    tile_origin_z_ = 0;
    tile_base_origin_x_ = terrain_.originX();
    tile_base_origin_z_ = terrain_.originZ();
    tile_ownership_.clear();
    tile_active_.assign(1, 1);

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
    groups_.clear();
    next_group_id_ = 1;
    next_actor_id_ = 1;
    physics_.clear();
    physics_.resetAccumulator();
    physics_.setTerrain([this](float wx, float wz) {
        return terrain_.isWorldCellActive(wx, wz) ? terrain_.worldHeight(wx, wz) : -1000000.0f;
    },
                        [this](float wx, float wz) { return terrain_.normalAtWorld(wx, wz); });
    physics_signature_.clear();
    if (version >= 15) {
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
            int physics_enabled = 0;
            std::string motion_key;
            int manual_mass = 0;
            float mass = 0.0f;
            float linear_damping = 0.0f;
            float angular_damping = 0.05f;
            int lock_rotation = 0;
            Vec3 initial_velocity(0.0f);
            Vec3 initial_angular_velocity(0.0f);
            row >> physics_enabled >> motion_key >> manual_mass >> mass >> linear_damping >> angular_damping >>
                lock_rotation >> initial_velocity.x >> initial_velocity.y >> initial_velocity.z >>
                initial_angular_velocity.x >> initial_angular_velocity.y >> initial_angular_velocity.z;
            if (!row) return -1;
            std::shared_ptr<Actor> actor = createActorByType(type_key);
            actor->setId(id);
            actor->setName(name);
            actor->setPosition(position);
            actor->setRotation(rotation);
            actor->setScale(scale);
            actor->setColor(color);
            ActorPhysics& actor_physics = actor->physics();
            actor_physics.enabled = physics_enabled != 0;
            actor_physics.motion = actorMotionTypeFromKey(motion_key);
            actor_physics.manual_mass = manual_mass != 0;
            actor_physics.mass = mass;
            actor_physics.linear_damping = linear_damping;
            actor_physics.angular_damping = angular_damping;
            actor_physics.lock_rotation = lock_rotation != 0;
            actor_physics.initial_velocity = initial_velocity;
            actor_physics.initial_angular_velocity = initial_angular_velocity;
            // 场景中已序列化的组件列表是实例的权威数据；清掉工厂/类模板可能预置的组件，避免重复或与 surface 行数错位。
            actor->clearComponents();
            std::vector<std::shared_ptr<Component>> loaded_components;
            std::vector<int> parent_indices;
            loaded_components.reserve(component_count);
            parent_indices.reserve(component_count);
            for (size_t c = 0; c < component_count; ++c) {
                std::string component_line;
                if (!std::getline(in, component_line)) return -1;
                std::istringstream crow(component_line);
                std::string component_key;
                int parent_index = -1;
                crow >> component_key >> parent_index;
                if (!crow) return -1;
                std::shared_ptr<Component> component;
                if (component_key == "skeletal_mesh") {
                    Vec3 offset(0.0f);
                    Vec3 local_rotation(0.0f);
                    Vec3 local_scale(1.0f);
                    std::string id;
                    unsigned slots = 0;
                    crow >> offset.x >> offset.y >> offset.z >> local_rotation.x >> local_rotation.y >>
                        local_rotation.z >> local_scale.x >> local_scale.y >> local_scale.z >> std::quoted(id) >>
                        slots;
                    if (!crow || slots == 0 || slots > 4096) return -1;
                    auto mesh = std::make_shared<SkeletalMeshComponent>();
                    mesh->setLocalOffset(offset);
                    mesh->setLocalRotation(local_rotation);
                    mesh->setLocalScale(local_scale);
                    std::string error;
                    if (id.empty()) {
                        mesh->setSkeletalResource(nullptr, id);
                    } else if (!setSkeletalMeshAsset(*mesh, id, &error)) {
                        mesh->setSkeletalResource(nullptr, id);
                        LOG_FILE_WARN("Missing skeletal mesh {}: {}", id, error);
                    }
                    mesh->extra_slots_.resize(slots - 1);
                    std::string marker;
                    if (!(crow >> marker) || marker != "slots") return -1;
                    mesh->slot_ids_.resize(slots);
                    for (auto& key : mesh->slot_ids_)
                        if (!(crow >> std::quoted(key)) || key.size() > 4096) return -1;
                    std::string animation_id;
                    int clip = 0;
                    float time = 0.0f;
                    float speed = 1.0f;
                    int loop = 1;
                    int playing = 1;
                    if (!(crow >> std::quoted(animation_id) >> clip >> time >> speed >> loop >> playing)) return -1;
                    if (!animation_id.empty() && !setAnimationAsset(*mesh, animation_id, &error)) {
                        mesh->setAnimationResource(nullptr, animation_id);
                        LOG_FILE_WARN("Missing animation {}: {}", animation_id, error);
                    }
                    mesh->setAnimationClip(clip);
                    mesh->setAnimationTime(time);
                    mesh->setAnimationSpeed(speed);
                    mesh->setAnimationLoop(loop != 0);
                    mesh->setAnimationPlaying(playing != 0);
                    component = mesh;
                } else if (component_key == "static_mesh") {
                    std::string mesh_key;
                    crow >> mesh_key;
                    if (!crow) return -1;
                    auto mesh = std::make_shared<StaticMeshComponent>(primitiveKindFromKey(mesh_key));
                    if (version >= 16) {
                        Vec3 offset(0.0f);
                        Vec3 local_rotation(0.0f);
                        Vec3 local_scale(1.0f);
                        crow >> offset.x >> offset.y >> offset.z >> local_rotation.x >> local_rotation.y >>
                            local_rotation.z >> local_scale.x >> local_scale.y >> local_scale.z;
                        if (!crow) return -1;
                        mesh->setLocalOffset(offset);
                        mesh->setLocalRotation(local_rotation);
                        mesh->setLocalScale(local_scale);
                    }
                    if (version >= 18) {
                        std::string id, error;
                        unsigned slots = 0;
                        if (!(crow >> std::quoted(id) >> slots) || !slots || slots > 4096 || (id.empty() && slots != 1)) return -1;
                        if (!id.empty() && !setMeshAsset(*mesh, id, &error)) {
                            mesh->setMeshResource(nullptr, id);
                            LOG_FILE_WARN("Missing mesh {}: {}", id, error);
                        }
                        mesh->extra_slots_.resize(slots - 1);
                        mesh->slot_ids_.clear();
                        std::string marker;
                        if (crow >> marker) {
                            if (marker != "slots" || id.empty()) return -1;
                            mesh->slot_ids_.resize(slots);
                            for (auto& key : mesh->slot_ids_)
                                if (!(crow >> std::quoted(key)) || key.empty() || key.size() > 4096) return -1;
                        }
                    }
                    component = mesh;
                } else if (component_key == "collider") {
                    std::string shape_key;
                    int lod = -1;
                    std::string mode_key;
                    int trigger = 0;
                    int hull_budget = 64;
                    int max_parts = 16;
                    int has_source = 0;
                    std::string source_key;
                    Vec3 offset(0.0f);
                    Vec3 local_rotation(0.0f);
                    Vec3 local_scale(1.0f);
                    float density = 1000.0f;
                    float friction_static = 0.6f;
                    float friction_dynamic = 0.5f;
                    float restitution = 0.1f;
                    unsigned int layer = 1u;
                    unsigned int mask = 0xffffffffu;
                    size_t override_count = 0;
                    crow >> shape_key >> lod >> mode_key >> trigger >> hull_budget >> max_parts >> has_source >>
                        source_key >> offset.x >> offset.y >> offset.z >> local_rotation.x >> local_rotation.y >>
                        local_rotation.z >> local_scale.x >> local_scale.y >> local_scale.z >> density >>
                        friction_static >> friction_dynamic >> restitution >> layer >> mask >> override_count;
                    if (!crow) return -1;
                    auto collider = std::make_shared<ColliderComponent>();
                    collider->setLodLevel(lod);
                    collider->setGenerationMode(colliderGenerationModeFromKey(mode_key));
                    collider->setTrigger(trigger != 0);
                    collider->setHullVertexBudget(hull_budget);
                    collider->setMaxParts(max_parts);
                    if (has_source != 0) collider->setSourcePrimitive(primitiveKindFromKey(source_key));
                    collider->setLocalOffset(offset);
                    collider->setLocalRotation(local_rotation);
                    collider->setLocalScale(local_scale);
                    collider->setDensity(density);
                    collider->setFrictionStatic(friction_static);
                    collider->setFrictionDynamic(friction_dynamic);
                    collider->setRestitution(restitution);
                    collider->setLayer(layer);
                    collider->setMask(mask);
                    if (override_count > 0) {
                        std::vector<Vec3> override_verts;
                        override_verts.reserve(override_count);
                        for (size_t v = 0; v < override_count; ++v) {
                            Vec3 point(0.0f);
                            crow >> point.x >> point.y >> point.z;
                            override_verts.push_back(point);
                        }
                        collider->setOverrideVertices(override_verts);
                    }
                    std::string preset_key;
                    if (crow >> preset_key) collider->setShapePreset(colliderShapePresetFromKey(preset_key));
                    component = collider;
                } else if (component_key == "sound_source") {
                    Vec3 offset(0.0f);
                    Vec3 local_rotation(0.0f);
                    Vec3 local_scale(1.0f);
                    std::string audio_asset;
                    std::string mode_key;
                    float volume = 0.8f;
                    float start_offset = 0.0f;
                    float start_delay = 0.0f;
                    float pitch = 1.0f;
                    float min_distance = 2.0f;
                    float max_distance = 30.0f;
                    float attenuation = 2.0f;
                    crow >> offset.x >> offset.y >> offset.z >> local_rotation.x >> local_rotation.y >>
                        local_rotation.z >> local_scale.x >> local_scale.y >> local_scale.z >>
                        std::quoted(audio_asset) >> mode_key >> volume >> start_offset >> start_delay >> pitch >>
                        min_distance >> max_distance >> attenuation;
                    if (!crow) return -1;
                    auto sound = std::make_shared<SoundSourceComponent>();
                    sound->setLocalOffset(offset);
                    sound->setLocalRotation(local_rotation);
                    sound->setLocalScale(local_scale);
                    sound->setAudioAsset(audio_asset);
                    sound->setPlaybackMode(soundPlaybackModeFromKey(mode_key));
                    sound->setVolume(volume);
                    sound->setStartOffset(start_offset);
                    sound->setStartDelay(start_delay);
                    sound->setPitch(pitch);
                    sound->setMinDistance(min_distance);
                    sound->setMaxDistance(max_distance);
                    sound->setAttenuationExponent(attenuation);
                    int auto_play = 0;
                    int loop = 1;
                    if (crow >> auto_play >> loop) {
                        sound->setAutoPlay(auto_play != 0);
                        sound->setLoop(loop != 0);
                    } else {
                        sound->setAutoPlay(false);
                        sound->setLoop(true);
                    }
                    component = sound;
                } else if (component_key == "camera") {
                    Vec3 offset(0.0f);
                    Vec3 local_rotation(0.0f);
                    Vec3 local_scale(1.0f);
                    float fov = 70.0f;
                    float near_plane = 0.1f;
                    float far_plane = 1000.0f;
                    crow >> offset.x >> offset.y >> offset.z >> local_rotation.x >> local_rotation.y >>
                        local_rotation.z >> local_scale.x >> local_scale.y >> local_scale.z >> fov >> near_plane >>
                        far_plane;
                    if (!crow) return -1;
                    auto camera = std::make_shared<CameraComponent>();
                    camera->setLocalOffset(offset);
                    camera->setLocalRotation(local_rotation);
                    camera->setLocalScale(local_scale);
                    camera->setNearPlane(near_plane);
                    camera->setFarPlane(far_plane);
                    camera->setFovDegrees(fov);
                    component = camera;
                } else {
                    LOG_FILE_WARN("unknown component key in scene, skipped: {}", component_key);
                    continue;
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
                actor->setName(std::string(actor->defaultNamePrefix()) + " " + std::to_string(actor->id()));
            }
            next_actor_id_ = std::max(next_actor_id_, actor->id() + 1);
            actors_.push_back(actor);
        }
    } else if (version >= 6) {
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
            std::shared_ptr<Actor> actor = createActorByType(type_key);
            actor->setId(id);
            actor->setName(name);
            actor->setPosition(position);
            actor->setRotation(rotation);
            actor->setScale(scale);
            actor->setColor(color);
            // 场景中已序列化的组件列表是实例的权威数据；清掉工厂可能预置的默认组件。
            actor->clearComponents();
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
                actor->setName(std::string(actor->defaultNamePrefix()) + " " + std::to_string(actor->id()));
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

    // 旧图（v<15）补建碰撞体组件：带静态网格体但没有碰撞体的 Actor 按 Auto 模式补建并启用物理（默认 Static）。
    if (version < 15) {
        for (const std::shared_ptr<Actor>& actor : actors_) {
            if (!actor) continue;
            if (actor->getComponent<ColliderComponent>() != nullptr) continue;
            Component* mesh_component = actor->getComponent<StaticMeshComponent>();
            if (!mesh_component) continue;
            actor->addChildComponent(mesh_component, std::make_shared<ColliderComponent>());
            actor->physics().enabled = true;
            actor->physics().motion = ActorMotionType::Static;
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
    terrain_materials_.reset(cells_x, cells_z);
    terrain_materials_.setGridOffset(terrain_.originX() + terrain_.sizeX() * 0.5f,
                                     terrain_.originZ() + terrain_.sizeZ() * 0.5f);
    vegetation_.reset(cells_x, cells_z);
    if (version >= 14 && !readLighting(in, *this, version)) return -1;
    // 可选尾部段：组定义与对象/行政区归属。旧场景没有该段，读取失败时保持空分组。
    {
        std::string tail;
        in.clear();
        if (in >> tail && tail == "groups") {
            size_t group_count = 0;
            if (!(in >> group_count) || group_count > 4096) return -1;
            for (size_t i = 0; i < group_count; ++i) {
                GroupInfo info;
                if (!(in >> info.id >> info.color.x >> info.color.y >> info.color.z >> std::quoted(info.name))) {
                    return -1;
                }
                if (info.id <= 0 || info.name.empty()) continue;
                groups_.push_back(std::move(info));
                next_group_id_ = std::max(next_group_id_, groups_.back().id + 1);
            }
            if (in >> tail && tail == "actor_groups") {
                size_t count = 0;
                if (!(in >> count) || count > 100000) return -1;
                for (size_t i = 0; i < count; ++i) {
                    int actor_id = 0;
                    int group_id = 0;
                    char separator = 0;
                    if (!(in >> actor_id >> separator >> group_id) || separator != ':') return -1;
                    if (Actor* actor = findActor(actor_id)) actor->setGroupId(group_id);
                }
                if (in >> tail && tail == "region_groups") {
                    size_t count2 = 0;
                    if (!(in >> count2) || count2 > 100000) return -1;
                    for (size_t i = 0; i < count2; ++i) {
                        int region_id = 0;
                        int group_id = 0;
                        char separator = 0;
                        if (!(in >> region_id >> separator >> group_id) || separator != ':') return -1;
                        for (RegionInfo& info : region_map_.regions()) {
                            if (info.id == region_id) {
                                info.group_id = group_id;
                                break;
                            }
                        }
                    }
                    if (in >> tail && tail == "terrain_layout") {
                        float origin_x = 0.0f, origin_z = 0.0f;
                        int tile_x = 0, tile_z = 0, count_x = 0, count_z = 0;
                        if (!(in >> origin_x >> origin_z >> tile_x >> tile_z >> count_x >> count_z) ||
                            !std::isfinite(origin_x) || !std::isfinite(origin_z) || tile_x < 2 || tile_z < 2 ||
                            count_x < 1 || count_z < 1) {
                            return -1;
                        }
                        if (origin_x != terrain_.originX() || origin_z != terrain_.originZ()) {
                            terrain_.setOrigin(origin_x, origin_z);
                        }
                        tile_cells_x_ = tile_x;
                        tile_cells_z_ = tile_z;
                        tiles_x_ = count_x;
                        tiles_z_ = count_z;
                        tile_origin_x_ = 0;
                        tile_origin_z_ = 0;
                        tile_base_origin_x_ = terrain_.originX();
                        tile_base_origin_z_ = terrain_.originZ();
                        tile_active_.assign(static_cast<size_t>(count_x) * static_cast<size_t>(count_z), 1);
                        float base_origin_x = 0.0f, base_origin_z = 0.0f;
                        int layout_origin_x = 0, layout_origin_z = 0;
                        if (in >> base_origin_x >> base_origin_z >> layout_origin_x >> layout_origin_z) {
                            if (!std::isfinite(base_origin_x) || !std::isfinite(base_origin_z) ||
                                std::abs(layout_origin_x) > 1000000 || std::abs(layout_origin_z) > 1000000) {
                                return -1;
                            }
                            tile_base_origin_x_ = base_origin_x;
                            tile_base_origin_z_ = base_origin_z;
                            tile_origin_x_ = layout_origin_x;
                            tile_origin_z_ = layout_origin_z;
                        }
                        terrain_materials_.setGridOffset(terrain_.originX() + terrain_.sizeX() * 0.5f,
                                                         terrain_.originZ() + terrain_.sizeZ() * 0.5f);
                        if (in >> tail && tail == "tile_inactive") {
                            size_t inactive_count = 0;
                            if (!(in >> inactive_count) || inactive_count > tile_active_.size()) return -1;
                            for (size_t i = 0; i < inactive_count; ++i) {
                                size_t inactive_index = 0;
                                if (!(in >> inactive_index) || inactive_index >= tile_active_.size()) return -1;
                                if (tile_active_[inactive_index] == 0) continue;
                                tile_active_[inactive_index] = 0;
                                const int ix = static_cast<int>(inactive_index % static_cast<size_t>(count_x));
                                const int iz = static_cast<int>(inactive_index / static_cast<size_t>(count_x));
                                const int cell_x0 = std::clamp(ix * tile_cells_x_, 0, terrain_.cellsX());
                                const int cell_z0 = std::clamp(iz * tile_cells_z_, 0, terrain_.cellsZ());
                                const int cell_x1 = std::clamp(cell_x0 + tile_cells_x_, 0, terrain_.cellsX());
                                const int cell_z1 = std::clamp(cell_z0 + tile_cells_z_, 0, terrain_.cellsZ());
                                terrain_.setCellsActive(cell_x0, cell_z0, cell_x1, cell_z1, false);
                                terrain_materials_.clearCellsRect(cell_x0, cell_z0, cell_x1, cell_z1);
                                vegetation_.clearCellsRect(cell_x0, cell_z0, cell_x1, cell_z1);
                                region_map_.clearCellsRect(cell_x0, cell_z0, cell_x1, cell_z1);
                            }
                            if (in >> tail && tail == "vegetation_types") {
                                size_t type_count = 0;
                                if (!(in >> type_count) || type_count > kMaxVegetationTypes) return -1;
                                std::string line;
                                std::getline(in, line);
                                for (size_t i = 0; i < type_count; ++i) {
                                    if (!std::getline(in, line)) return -1;
                                    std::istringstream header(line);
                                    VegetationType type;
                                    size_t mesh_count = 0;
                                    int align = 1, cast_shadow = 1, collision = 0, animation = 0;
                                    std::string trigger_key;
                                    if (!(header >> type.id >> std::quoted(type.name) >> mesh_count >>
                                          type.display_distance >> type.density >> type.min_scale >> type.max_scale >>
                                          align >> cast_shadow >> collision >> animation >>
                                          std::quoted(type.animation_asset_id) >> type.animation_clip >> trigger_key >>
                                          type.animation_speed >> type.wind_strength >>
                                          type.animation_trigger_distance >> type.seed)) {
                                        return -1;
                                    }
                                    header >> type.sparse_distance;
                                    if (mesh_count > static_cast<size_t>(kMaxVegetationMeshesPerType)) return -1;
                                    type.align_to_ground = align != 0;
                                    type.cast_shadow = cast_shadow != 0;
                                    type.use_mesh_collision = collision != 0;
                                    type.animation_enabled = animation != 0;
                                    type.animation_trigger = vegetationAnimationTriggerFromKey(trigger_key);
                                    for (size_t m = 0; m < mesh_count; ++m) {
                                        if (!std::getline(in, line)) return -1;
                                        std::istringstream mesh_row(line);
                                        VegetationMeshEntry mesh;
                                        int skeletal = 0;
                                        if (!(mesh_row >> std::quoted(mesh.mesh_asset_id) >> skeletal >> mesh.weight)) {
                                            return -1;
                                        }
                                        mesh.skeletal = skeletal != 0;
                                        type.meshes.push_back(std::move(mesh));
                                    }
                                    if (!std::getline(in, line)) return -1;
                                    std::istringstream coverage_row(line);
                                    size_t coverage_size = 0;
                                    std::string hex;
                                    if (!(coverage_row >> coverage_size >> hex) || coverage_size > 4000000u) return -1;
                                    std::vector<unsigned char> coverage;
                                    if (!vegetationUnpackCoverage(hex, coverage_size, &coverage)) return -1;
                                    if (coverage_size != static_cast<size_t>(cells_x) * static_cast<size_t>(cells_z)) {
                                        coverage.assign(static_cast<size_t>(cells_x) * static_cast<size_t>(cells_z), 0);
                                    }
                                    type.coverage = std::move(coverage);
                                    vegetation_.types().push_back(std::move(type));
                                }
                                vegetation_.sanitize();
                                int painted_types = 0;
                                for (const VegetationType& loaded_type : vegetation_.types()) {
                                    if (vegetation_.paintedCellCount(loaded_type.id) > 0) ++painted_types;
                                }
                                LOG_FILE_INFO("vegetation loaded: {} type(s), {} with coverage data",
                                              vegetation_.types().size(), painted_types);
                            }
                        }
                    }
                }
            }
        }
    }
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor && actor->groupId() > 0 && !findGroup(actor->groupId())) actor->setGroupId(0);
    }
    for (RegionInfo& info : region_map_.regions()) {
        if (info.group_id > 0 && !findGroup(info.group_id)) info.group_id = 0;
    }
    if (version >= 18) {
        for (const auto& actor : actors_) if (actor) for (const auto& component : actor->components()) {
            auto* mesh = dynamic_cast<StaticMeshComponent*>(component.get());
            if (mesh && mesh->meshAsset()) mesh->reconcileSlots(nullptr);
        }
    }
    paused_ = false;
    movers_.clear();
    for (const std::shared_ptr<Actor>& actor : actors_) {
        if (actor) actor->setPaused(false);
    }
    terrain_.markDirty();
    region_map_.markDirty();
    refreshTileOwnership();
    LOG_FILE_INFO("scene loaded from data ({} actors)", actors_.size());
    return 0;
}

Aabb World::boundsAtPosition(const Actor& actor, const Vec3& position) const {
    Aabb box = objectBounds(actor);
    const Vec3 offset = position - actor.position();
    box.min += offset;
    box.max += offset;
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

float World::terrainPenetrationAt(const Actor& actor, const Vec3& position) const {
    const Aabb box = boundsAtPosition(actor, position);
    if (!box.valid()) return 0.0f;
    // 采样 Actor 足迹范围（中心与四角）内的最高地表，避免斜向移动时局部切入地形。
    const float sample_x[3] = {box.min.x, (box.min.x + box.max.x) * 0.5f, box.max.x};
    const float sample_z[3] = {box.min.z, (box.min.z + box.max.z) * 0.5f, box.max.z};
    float max_ground = -1e30f;
    for (float sx : sample_x) {
        for (float sz : sample_z) {
            max_ground = std::max(max_ground, terrain_.worldHeight(sx, sz));
        }
    }
    return max_ground - box.min.y;
}

namespace detail_world_physics {

Vec3 partCenterApprox(const ConvexPart& part) {
    const Aabb box = part.localBounds();
    return (box.min + box.max) * 0.5f;
}

Quat quatFromRotationBasis(const Mat4& model) {
    const Vec3 x = normalize(Vec3(model.m[0][0], model.m[1][0], model.m[2][0]));
    const Vec3 y = normalize(Vec3(model.m[0][1], model.m[1][1], model.m[2][1]));
    const Vec3 z = normalize(Vec3(model.m[0][2], model.m[1][2], model.m[2][2]));
    const float r00 = x.x, r01 = y.x, r02 = z.x;
    const float r10 = x.y, r11 = y.y, r12 = z.y;
    const float r20 = x.z, r21 = y.z, r22 = z.z;
    const float trace = r00 + r11 + r22;
    if (trace > 0.0f) {
        const float s = 0.5f / std::sqrt(trace + 1.0f);
        return normalizeQuat(Quat(0.25f / s, (r21 - r12) * s, (r02 - r20) * s, (r10 - r01) * s));
    }
    if (r00 > r11 && r00 > r22) {
        const float s = 2.0f * std::sqrt(std::max(0.0f, 1.0f + r00 - r11 - r22));
        if (s > 1e-6f) {
            return normalizeQuat(Quat((r21 - r12) / s, 0.25f * s, (r01 + r10) / s, (r02 + r20) / s));
        }
    } else if (r11 > r22) {
        const float s = 2.0f * std::sqrt(std::max(0.0f, 1.0f + r11 - r00 - r22));
        if (s > 1e-6f) {
            return normalizeQuat(Quat((r02 - r20) / s, (r01 + r10) / s, 0.25f * s, (r12 + r21) / s));
        }
    } else {
        const float s = 2.0f * std::sqrt(std::max(0.0f, 1.0f + r22 - r00 - r11));
        if (s > 1e-6f) {
            return normalizeQuat(Quat((r10 - r01) / s, (r02 + r20) / s, (r12 + r21) / s, 0.25f * s));
        }
    }
    return Quat();
}

}  // namespace detail_world_physics
using namespace detail_world_physics;

std::string World::computePhysicsSignature() const {
    std::ostringstream out;
    out << std::setprecision(6);
    for (const std::shared_ptr<Actor>& actor_ptr : actors_) {
        if (!actor_ptr) continue;
        const Actor& actor = *actor_ptr;
        const ActorPhysics& actor_physics = actor.physics();
        out << actor.id() << ',' << (actor_physics.enabled ? 1 : 0) << ','
            << actorMotionTypeKey(actor_physics.motion) << ',' << (actor_physics.manual_mass ? 1 : 0) << ','
            << actor_physics.mass << ',' << actor_physics.linear_damping << ',' << actor_physics.angular_damping << ','
            << (actor_physics.lock_rotation ? 1 : 0) << ',' << actor_physics.initial_velocity.x << ','
            << actor_physics.initial_velocity.y << ',' << actor_physics.initial_velocity.z << ','
            << actor_physics.initial_angular_velocity.x << ',' << actor_physics.initial_angular_velocity.y << ','
            << actor_physics.initial_angular_velocity.z << ','
            << actor.scale().x << ',' << actor.scale().y << ',' << actor.scale().z << ';';
        for (const std::shared_ptr<Component>& component : actor.components()) {
            if (!component) continue;
            out << component->typeKey() << ',';
            const StaticMeshComponent* mesh_component = dynamic_cast<const StaticMeshComponent*>(component.get());
            if (mesh_component) {
                const std::shared_ptr<const MeshAsset> asset = mesh_component->meshAsset();
                out << primitiveKindKey(mesh_component->mesh()) << ',' << mesh_component->meshAssetId() << ','
                    << mesh_component->localOffset().x << ',' << mesh_component->localOffset().y << ','
                    << mesh_component->localOffset().z << ',' << mesh_component->localRotation().x << ','
                    << mesh_component->localRotation().y << ',' << mesh_component->localRotation().z << ','
                    << mesh_component->localScale().x << ',' << mesh_component->localScale().y << ','
                    << mesh_component->localScale().z << ',';
                if (asset) {
                    out << static_cast<int>(asset->default_collision) << ',' << asset->content_id << ',';
                } else {
                    out << "-1,0,";
                }
            }
            const ColliderComponent* collider = dynamic_cast<const ColliderComponent*>(component.get());
            if (collider) {
                out << collider->revision() << ',' << colliderGenerationModeKey(collider->generationMode()) << ','
                    << collider->lodLevel() << ',' << collider->hullVertexBudget() << ',' << collider->maxParts() << ','
                    << collider->localOffset().x << ',' << collider->localOffset().y << ',' << collider->localOffset().z << ','
                    << collider->localRotation().x << ',' << collider->localRotation().y << ',' << collider->localRotation().z << ','
                    << collider->localScale().x << ',' << collider->localScale().y << ',' << collider->localScale().z << ','
                    << (collider->trigger() ? 1 : 0) << ',' << collider->density() << ',' << collider->frictionStatic()
                    << ',' << collider->frictionDynamic() << ',' << collider->restitution() << ',' << collider->layer() << ','
                    << collider->mask() << ',' << (collider->hasSourcePrimitive() ? 1 : 0) << ','
                    << primitiveKindKey(collider->sourcePrimitive()) << ',';
            }
            out << ';';
        }
        out << '|';
    }
    out << "|vegetation:" << vegetation_.revision();
    return out.str();
}

int World::rebuildPhysicsFromScene() {
    physics_.clear();
    physics_.resetAccumulator();
    physics_signature_ = computePhysicsSignature();
    vegetation_.rebuildInstancesIfNeeded(terrain_);
    for (const std::shared_ptr<Actor>& actor_ptr : actors_) {
        if (!actor_ptr) continue;
        Actor& actor = *actor_ptr;
        if (!actor.physics().enabled) continue;
        std::vector<ColliderComponent*> colliders;
        std::vector<StaticMeshComponent*> builtin_meshes;
        for (const std::shared_ptr<Component>& component : actor.components()) {
            if (!component) continue;
            ColliderComponent* collider = dynamic_cast<ColliderComponent*>(component.get());
            if (collider) {
                colliders.push_back(collider);
                continue;
            }
            StaticMeshComponent* mesh_component = dynamic_cast<StaticMeshComponent*>(component.get());
            if (mesh_component && dynamic_cast<SkeletalMeshComponent*>(mesh_component) == nullptr &&
                mesh_component->hasBuiltinCollider() && !hasColliderCoveringMesh(actor, *mesh_component)) {
                builtin_meshes.push_back(mesh_component);
            }
        }
        if (colliders.empty() && builtin_meshes.empty()) continue;
        RigidBody body;
        const ActorPhysics& actor_physics = actor.physics();
        body.actor_id = actor.id();
        body.motion = actor_physics.motion;
        body.position = actor.position();
        body.rotation = quatFromEuler(actor.rotation());
        body.velocity = actor_physics.initial_velocity;
        body.angular_velocity = actor_physics.initial_angular_velocity;
        body.lock_rotation = actor_physics.lock_rotation;
        body.linear_damping = actor_physics.linear_damping;
        body.angular_damping = actor_physics.angular_damping;
        body.last_actor_position = actor.position();
        body.last_actor_rotation = actor.rotation();
        for (ColliderComponent* collider : colliders) {
            const ColliderShape& shape = collider->ensureShape(actor.scale());
            auto append_part = [&](const ConvexPart& source_part, float density_scale) {
                ConvexPart part = source_part;
                part.trigger = collider->trigger();
                part.density = collider->density() * density_scale;
                part.friction_static = collider->frictionStatic();
                part.friction_dynamic = collider->frictionDynamic();
                part.restitution = collider->restitution();
                part.layer = collider->layer();
                part.mask = collider->mask();
                body.parts.push_back(part);
            };
            for (const ConvexPart& source_part : shape.parts) {
                if (source_part.kind != ColliderShapeKind::Capsule) {
                    append_part(source_part, 1.0f);
                    continue;
                }
                const float radius = std::max(1e-3f, source_part.radius);
                const float half_height = std::max(0.0f, source_part.half_height);
                int sphere_count = 1;
                if (half_height > 1e-4f) {
                    sphere_count = std::clamp(static_cast<int>(std::ceil(2.0f * half_height / radius)) + 1, 2, 8);
                }
                const float sphere_volume = (4.0f / 3.0f) * kPi * radius * radius * radius;
                const float proxy_volume = static_cast<float>(sphere_count) * sphere_volume;
                const float density_scale =
                    proxy_volume > 1e-9f ? source_part.volume() / proxy_volume : 1.0f;
                for (int i = 0; i < sphere_count; ++i) {
                    const float t = sphere_count > 1 ? static_cast<float>(i) / static_cast<float>(sphere_count - 1) : 0.5f;
                    const float y = -half_height + 2.0f * half_height * t;
                    ConvexPart sphere;
                    sphere.kind = ColliderShapeKind::Sphere;
                    sphere.radius = radius;
                    sphere.offset = source_part.offset + source_part.rotation.rotate(Vec3(0.0f, y, 0.0f));
                    sphere.rotation = source_part.rotation;
                    append_part(sphere, density_scale);
                }
            }
        }
        for (StaticMeshComponent* mesh_component : builtin_meshes) {
            const ColliderShape& shape = mesh_component->builtinColliderShape(actor.scale());
            for (const ConvexPart& part : shape.parts) body.parts.push_back(part);
        }
        if (body.parts.empty()) continue;

        float total_mass = 0.0f;
        Vec3 inertia(0.0f);
        for (const ConvexPart& part : body.parts) {
            if (part.trigger) continue;
            const float part_mass = part.volume() * std::max(0.0f, part.density);
            if (part_mass <= 0.0f) continue;
            const Vec3 center = partCenterApprox(part);
            const Vec3 unit = part.unitInertia();
            inertia.x += part_mass * (unit.x + center.y * center.y + center.z * center.z);
            inertia.y += part_mass * (unit.y + center.x * center.x + center.z * center.z);
            inertia.z += part_mass * (unit.z + center.x * center.x + center.y * center.y);
            total_mass += part_mass;
        }
        if (total_mass <= 1e-6f) {
            Aabb local_bounds;
            local_bounds.min = Vec3(1e30f);
            local_bounds.max = Vec3(-1e30f);
            for (const ConvexPart& part : body.parts) {
                const Aabb box = part.localBounds();
                local_bounds.min.x = std::min(local_bounds.min.x, box.min.x);
                local_bounds.min.y = std::min(local_bounds.min.y, box.min.y);
                local_bounds.min.z = std::min(local_bounds.min.z, box.min.z);
                local_bounds.max.x = std::max(local_bounds.max.x, box.max.x);
                local_bounds.max.y = std::max(local_bounds.max.y, box.max.y);
                local_bounds.max.z = std::max(local_bounds.max.z, box.max.z);
            }
            const Vec3 size = local_bounds.max - local_bounds.min;
            total_mass = std::max(1e-3f, size.x * size.y * size.z * 1000.0f);
            const float cx = std::max(0.0f, (local_bounds.min.x + local_bounds.max.x) * 0.5f);
            const float cy = std::max(0.0f, (local_bounds.min.y + local_bounds.max.y) * 0.5f);
            const float cz = std::max(0.0f, (local_bounds.min.z + local_bounds.max.z) * 0.5f);
            inertia = Vec3(total_mass * ((size.y * size.y + size.z * size.z) / 12.0f + cy * cy + cz * cz),
                           total_mass * ((size.x * size.x + size.z * size.z) / 12.0f + cx * cx + cz * cz),
                           total_mass * ((size.x * size.x + size.y * size.y) / 12.0f + cx * cx + cy * cy));
        }
        if (actor_physics.manual_mass && actor_physics.mass > 0.0f) {
            const float scale = actor_physics.mass / total_mass;
            total_mass = actor_physics.mass;
            inertia = inertia * scale;
        }
        body.mass = total_mass;
        if (body.motion == ActorMotionType::Dynamic) {
            body.inv_mass = total_mass > 1e-6f ? (1.0f / total_mass) : 0.0f;
            if (!body.lock_rotation) {
                body.inv_inertia_local = Vec3(inertia.x > 1e-6f ? (1.0f / inertia.x) : 0.0f,
                                              inertia.y > 1e-6f ? (1.0f / inertia.y) : 0.0f,
                                              inertia.z > 1e-6f ? (1.0f / inertia.z) : 0.0f);
            }
            body.awake = true;
            body.sleep_time = 0.0f;
        } else {
            body.inv_mass = 0.0f;
            body.inv_inertia_local = Vec3(0.0f);
            body.awake = false;
        }
        physics_.addBody(body);
    }
    // 植被碰撞：仅对启用碰撞且网格体资产声明了默认碰撞体的实例追加静态刚体。
    std::map<std::pair<int, int>, std::shared_ptr<const MeshAsset>> vegetation_assets;
    int vegetation_body_id = -1000000;
    int vegetation_bodies = 0;
    for (int type_index = 0; type_index < static_cast<int>(vegetation_.types().size()); ++type_index) {
        const VegetationType& type = vegetation_.types()[static_cast<size_t>(type_index)];
        if (!type.use_mesh_collision || type.meshes.empty()) continue;
        for (const VegetationInstance& instance : vegetation_.instances()) {
            if (instance.type_index != type_index) continue;
            if (vegetation_bodies >= 2048) break;
            if (instance.mesh_index < 0 || instance.mesh_index >= static_cast<int>(type.meshes.size())) continue;
            const VegetationMeshEntry& entry = type.meshes[static_cast<size_t>(instance.mesh_index)];
            if (entry.skeletal || entry.mesh_asset_id.empty()) continue;
            const std::pair<int, int> key{type_index, instance.mesh_index};
            auto found_cache = vegetation_assets.find(key);
            if (found_cache == vegetation_assets.end()) {
                std::shared_ptr<const MeshAsset> asset;
                StaticMeshComponent loader;
                std::string error;
                if (findVegetationBuiltinMesh(entry.mesh_asset_id) != nullptr) {
                    asset = vegetation_.builtinMeshAsset(entry.mesh_asset_id);
                } else if (setMeshAsset(loader, entry.mesh_asset_id, &error)) {
                    asset = loader.meshAsset();
                }
                found_cache = vegetation_assets.emplace(key, asset).first;
            }
            const std::shared_ptr<const MeshAsset>& asset = found_cache->second;
            if (!asset || asset->default_collision == MeshDefaultCollision::None) continue;
            StaticMeshComponent probe;
            probe.setMeshResource(asset, entry.mesh_asset_id);
            const ColliderShape& shape = probe.builtinColliderShape(Vec3(instance.scale));
            if (shape.parts.empty()) continue;
            RigidBody body;
            body.actor_id = vegetation_body_id--;
            body.motion = ActorMotionType::Static;
            body.position =
                instance.position + normalize(instance.normal) * (-asset->bounds.min.y * instance.scale);
            body.rotation = quatFromRotationBasis(instance.model_matrix);
            body.parts = shape.parts;
            body.last_actor_position = body.position;
            body.mass = 0.0f;
            body.inv_mass = 0.0f;
            body.awake = false;
            physics_.addBody(body);
            ++vegetation_bodies;
        }
        if (vegetation_bodies >= 2048) break;
    }
    return static_cast<int>(physics_.bodyCount());
}

void World::syncPhysicsFromScene() {
    const std::string signature = computePhysicsSignature();
    if (signature != physics_signature_) {
        rebuildPhysicsFromScene();
        return;
    }
    for (const std::shared_ptr<Actor>& actor_ptr : actors_) {
        if (!actor_ptr) continue;
        Actor& actor = *actor_ptr;
        RigidBody* body = physics_.findBody(actor.id());
        if (!body) continue;
        const bool moved = length(actor.position() - body->last_actor_position) > 1e-4f ||
                           length(actor.rotation() - body->last_actor_rotation) > 1e-4f;
        if (!moved) continue;
        body->position = actor.position();
        body->rotation = quatFromEuler(actor.rotation());
        body->last_actor_position = actor.position();
        body->last_actor_rotation = actor.rotation();
        if (body->motion == ActorMotionType::Dynamic) {
            body->velocity = Vec3(0.0f);
            body->angular_velocity = Vec3(0.0f);
            body->awake = true;
            body->sleep_time = 0.0f;
        }
    }
}

void World::writeBackPhysicsToActors() {
    const int count = physics_.bodyCount();
    for (int i = 0; i < count; ++i) {
        RigidBody& body = physics_.body(i);
        if (body.motion != ActorMotionType::Dynamic) continue;
        Actor* actor = findActor(body.actor_id);
        if (!actor) continue;
        actor->setPosition(body.position);
        actor->setRotation(eulerFromQuat(body.rotation));
        body.last_actor_position = actor->position();
        body.last_actor_rotation = actor->rotation();
    }
}

}  // namespace core
}  // namespace cec
