#include "scene/Vegetation.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <sstream>

#include "scene/Terrain.h"

namespace cec {
namespace core {

namespace detail_vegetation {

constexpr int kMaxInstancesPerType = 40000;
constexpr int kMaxInstancesPerCell = 256;
constexpr float kTwoPi = 6.28318530717958647692f;

const VegetationBuiltinMesh kBuiltinMeshes[] = {
    {"builtin:veg_grass_tuft", "草丛", "Grass Tuft", NaturalObjectType::GrassTuft},
    {"builtin:veg_grass_tall", "高草", "Tall Grass", NaturalObjectType::GrassTall},
    {"builtin:veg_shrub", "灌木", "Shrub", NaturalObjectType::TreeShrub},
    {"builtin:veg_broadleaf", "阔叶树", "Broadleaf Tree", NaturalObjectType::TreeBroadleaf},
    {"builtin:veg_conifer", "针叶树", "Conifer", NaturalObjectType::TreeConifer},
    {"builtin:veg_rock", "圆石", "Rounded Rock", NaturalObjectType::RockRounded},
};

unsigned long long mixHash(unsigned long long value) {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

unsigned long long cellHash(unsigned int seed, int cx, int cz, int index, int salt) {
    unsigned long long h = mixHash(static_cast<unsigned long long>(seed) * 2654435761ULL + 0x1234567ULL);
    h = mixHash(h ^ (static_cast<unsigned long long>(static_cast<unsigned int>(cx)) << 1));
    h = mixHash(h ^ (static_cast<unsigned long long>(static_cast<unsigned int>(cz)) << 17));
    h = mixHash(h ^ (static_cast<unsigned long long>(static_cast<unsigned int>(index)) << 33));
    h = mixHash(h ^ (static_cast<unsigned long long>(static_cast<unsigned int>(salt)) << 47));
    return h;
}

float unitFloat(unsigned long long hash) {
    return static_cast<float>((hash >> 11) * (1.0 / 9007199254740992.0));
}

Mat4 makeInstanceMatrix(const Vec3& position, const Vec3& normal, float yaw, float scale, bool align) {
    Vec3 up = align ? normalize(normal) : Vec3(0.0f, 1.0f, 0.0f);
    if (!std::isfinite(up.x) || !std::isfinite(up.y) || !std::isfinite(up.z) || up.y < 0.05f) {
        up = Vec3(0.0f, 1.0f, 0.0f);
    }
    Vec3 reference = std::fabs(up.y) > 0.95f ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
    Vec3 right = normalize(cross(reference, up));
    Vec3 forward = normalize(cross(up, right));
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    const Vec3 rotated_right = right * c + forward * s;
    const Vec3 rotated_forward = forward * c - right * s;
    Mat4 matrix;
    matrix.m[0][0] = rotated_right.x * scale;
    matrix.m[1][0] = rotated_right.y * scale;
    matrix.m[2][0] = rotated_right.z * scale;
    matrix.m[0][1] = up.x * scale;
    matrix.m[1][1] = up.y * scale;
    matrix.m[2][1] = up.z * scale;
    matrix.m[0][2] = rotated_forward.x * scale;
    matrix.m[1][2] = rotated_forward.y * scale;
    matrix.m[2][2] = rotated_forward.z * scale;
    matrix.m[0][3] = position.x;
    matrix.m[1][3] = position.y;
    matrix.m[2][3] = position.z;
    return matrix;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace detail_vegetation
using namespace detail_vegetation;

int vegetationBuiltinMeshCount() {
    return static_cast<int>(sizeof(kBuiltinMeshes) / sizeof(kBuiltinMeshes[0]));
}

const VegetationBuiltinMesh& vegetationBuiltinMesh(int index) {
    const int count = vegetationBuiltinMeshCount();
    const int clamped = std::clamp(index, 0, count - 1);
    return kBuiltinMeshes[clamped];
}

const VegetationBuiltinMesh* findVegetationBuiltinMesh(const std::string& id) {
    for (int i = 0; i < vegetationBuiltinMeshCount(); ++i) {
        if (id == kBuiltinMeshes[i].id) return &kBuiltinMeshes[i];
    }
    return nullptr;
}

const char* vegetationAnimationTriggerKey(VegetationAnimationTrigger trigger) {
    switch (trigger) {
        case VegetationAnimationTrigger::Always: return "always";
        case VegetationAnimationTrigger::Proximity: return "proximity";
        case VegetationAnimationTrigger::Gust: return "gust";
        case VegetationAnimationTrigger::Count: break;
    }
    return "gust";
}

VegetationAnimationTrigger vegetationAnimationTriggerFromKey(const std::string& key) {
    if (key == "always") return VegetationAnimationTrigger::Always;
    if (key == "proximity") return VegetationAnimationTrigger::Proximity;
    return VegetationAnimationTrigger::Gust;
}

std::string vegetationPackCoverage(const std::vector<unsigned char>& coverage) {
    static const char kHex[] = "0123456789abcdef";
    const size_t bytes = (coverage.size() + 7u) / 8u;
    std::string out;
    out.resize(bytes * 2u);
    for (size_t byte = 0; byte < bytes; ++byte) {
        unsigned int value = 0;
        for (size_t bit = 0; bit < 8; ++bit) {
            const size_t cell = byte * 8u + bit;
            if (cell < coverage.size() && coverage[cell] != 0) value |= (1u << bit);
        }
        out[byte * 2u] = kHex[(value >> 4) & 0x0fu];
        out[byte * 2u + 1u] = kHex[value & 0x0fu];
    }
    return out;
}

bool vegetationUnpackCoverage(const std::string& hex, size_t expected_cells, std::vector<unsigned char>* out) {
    if (!out) return false;
    const size_t bytes = (expected_cells + 7u) / 8u;
    if (hex.size() != bytes * 2u) return false;
    out->assign(expected_cells, 0);
    for (size_t byte = 0; byte < bytes; ++byte) {
        const int hi = hexValue(hex[byte * 2u]);
        const int lo = hexValue(hex[byte * 2u + 1u]);
        if (hi < 0 || lo < 0) return false;
        const unsigned int value = static_cast<unsigned int>((hi << 4) | lo);
        for (size_t bit = 0; bit < 8; ++bit) {
            const size_t cell = byte * 8u + bit;
            if (cell < expected_cells) (*out)[cell] = (value & (1u << bit)) != 0 ? 1 : 0;
        }
    }
    return true;
}

float vegetationWindGust(float time, float phase) {
    const float primary = 0.32f * std::sin(time * 1.10f + phase * 1.70f);
    const float secondary = 0.18f * std::sin(time * 2.30f + phase * 0.60f + 1.1f);
    return clampf(0.5f + primary + secondary, 0.0f, 1.0f);
}

bool vegetationAnimationActive(const VegetationType& type, const VegetationInstance& instance, const Vec3& eye,
                               float time) {
    if (!type.animation_enabled) return false;
    switch (type.animation_trigger) {
        case VegetationAnimationTrigger::Always:
            return true;
        case VegetationAnimationTrigger::Proximity:
            return length(instance.position - eye) <= std::max(0.0f, type.animation_trigger_distance);
        case VegetationAnimationTrigger::Gust: {
            const float threshold = clampf(1.0f - clampf(type.wind_strength, 0.0f, 1.0f) * 0.9f, 0.0f, 1.0f);
            return vegetationWindGust(time, instance.phase) >= threshold;
        }
        case VegetationAnimationTrigger::Count:
            break;
    }
    return false;
}

bool vegetationInstanceVisible(const VegetationType& type, const VegetationInstance& instance, const Vec3& eye) {
    const float distance = length(instance.position - eye);
    const float full_distance = std::max(0.0f, type.display_distance);
    if (distance <= full_distance) return true;
    const float sparse_distance = std::max(0.0f, type.sparse_distance);
    if (sparse_distance <= 1e-4f) return false;
    const float t = (distance - full_distance) / sparse_distance;
    if (t >= 1.0f) return false;
    // 用平滑曲线逐步降低保留比例；visibility_roll 由实例生成阶段固定，避免逐帧闪烁。
    const float keep = 1.0f - smoothstepf(t);
    return instance.visibility_roll < keep;
}

VegetationSystem::VegetationSystem() = default;

void VegetationSystem::reset(int cells_x, int cells_z) {
    cells_x_ = std::max(0, cells_x);
    cells_z_ = std::max(0, cells_z);
    types_.clear();
    instances_.clear();
    built_cells_x_ = -1;
    built_cells_z_ = -1;
    built_terrain_version_ = -1;
    built_time_ = 0.0f;
    elapsed_time_ = 0.0f;
    dirty_ = true;
    ++revision_;
}

bool VegetationSystem::expand(int left, int right, int top, int bottom) {
    if (left < 0 || right < 0 || top < 0 || bottom < 0) return false;
    const int new_x = cells_x_ + left + right;
    const int new_z = cells_z_ + top + bottom;
    for (VegetationType& type : types_) {
        std::vector<unsigned char> next(static_cast<size_t>(new_x) * static_cast<size_t>(new_z), 0);
        const bool valid = type.coverage.size() == static_cast<size_t>(cells_x_) * static_cast<size_t>(cells_z_);
        if (valid) {
            for (int z = 0; z < cells_z_; ++z) {
                for (int x = 0; x < cells_x_; ++x) {
                    next[static_cast<size_t>(z + top) * static_cast<size_t>(new_x) + static_cast<size_t>(x + left)] =
                        type.coverage[static_cast<size_t>(z) * static_cast<size_t>(cells_x_) + static_cast<size_t>(x)];
                }
            }
        }
        type.coverage = std::move(next);
    }
    cells_x_ = new_x;
    cells_z_ = new_z;
    markDirty();
    return true;
}

bool VegetationSystem::shrink(int left, int right, int top, int bottom) {
    if (left < 0 || right < 0 || top < 0 || bottom < 0) return false;
    const int new_x = cells_x_ - left - right;
    const int new_z = cells_z_ - top - bottom;
    if (new_x < 0 || new_z < 0) return false;
    for (VegetationType& type : types_) {
        std::vector<unsigned char> next(static_cast<size_t>(new_x) * static_cast<size_t>(new_z), 0);
        const bool valid = type.coverage.size() == static_cast<size_t>(cells_x_) * static_cast<size_t>(cells_z_);
        if (valid) {
            for (int z = 0; z < new_z; ++z) {
                for (int x = 0; x < new_x; ++x) {
                    next[static_cast<size_t>(z) * static_cast<size_t>(new_x) + static_cast<size_t>(x)] =
                        type.coverage[static_cast<size_t>(z + top) * static_cast<size_t>(cells_x_) +
                                      static_cast<size_t>(x + left)];
                }
            }
        }
        type.coverage = std::move(next);
    }
    cells_x_ = new_x;
    cells_z_ = new_z;
    markDirty();
    return true;
}

void VegetationSystem::clearCellsRect(int x0, int z0, int x1, int z1) {
    x0 = std::clamp(x0, 0, cells_x_);
    z0 = std::clamp(z0, 0, cells_z_);
    x1 = std::clamp(x1, 0, cells_x_);
    z1 = std::clamp(z1, 0, cells_z_);
    if (x0 >= x1 || z0 >= z1) return;
    for (VegetationType& type : types_) {
        if (type.coverage.size() != static_cast<size_t>(cellCount())) continue;
        for (int z = z0; z < z1; ++z) {
            for (int x = x0; x < x1; ++x) {
                type.coverage[static_cast<size_t>(z) * static_cast<size_t>(cells_x_) + static_cast<size_t>(x)] = 0;
            }
        }
    }
    markDirty();
}

void VegetationSystem::clearCoverage() {
    for (VegetationType& type : types_) {
        type.coverage.assign(static_cast<size_t>(cellCount()), 0);
    }
    markDirty();
}

VegetationType* VegetationSystem::findType(int id) {
    for (VegetationType& type : types_) {
        if (type.id == id) return &type;
    }
    return nullptr;
}

const VegetationType* VegetationSystem::findType(int id) const {
    for (const VegetationType& type : types_) {
        if (type.id == id) return &type;
    }
    return nullptr;
}

VegetationType* VegetationSystem::findTypeByIndex(int index) {
    if (index < 0 || index >= static_cast<int>(types_.size())) return nullptr;
    return &types_[static_cast<size_t>(index)];
}

const VegetationType* VegetationSystem::findTypeByIndex(int index) const {
    if (index < 0 || index >= static_cast<int>(types_.size())) return nullptr;
    return &types_[static_cast<size_t>(index)];
}

int VegetationSystem::allocateTypeId() const {
    int max_id = 0;
    for (const VegetationType& type : types_) max_id = std::max(max_id, type.id);
    return max_id + 1;
}

void VegetationSystem::normalizeType(VegetationType* type) {
    if (!type) return;
    type->name = type->name.empty() ? std::string("Vegetation") : type->name;
    type->display_distance = clampf(std::isfinite(type->display_distance) ? type->display_distance : 140.0f, 1.0f, 5000.0f);
    type->sparse_distance =
        clampf(std::isfinite(type->sparse_distance) ? type->sparse_distance : 80.0f, 0.0f, 2000.0f);
    type->density = clampf(std::isfinite(type->density) ? type->density : 0.5f, 0.0f, 8.0f);
    type->min_scale = clampf(std::isfinite(type->min_scale) ? type->min_scale : 0.75f, 0.05f, 10.0f);
    type->max_scale = clampf(std::isfinite(type->max_scale) ? type->max_scale : 1.35f, 0.05f, 10.0f);
    if (type->max_scale < type->min_scale) type->max_scale = type->min_scale;
    type->animation_speed =
        clampf(std::isfinite(type->animation_speed) ? type->animation_speed : 1.0f, 0.05f, 4.0f);
    type->wind_strength =
        clampf(std::isfinite(type->wind_strength) ? type->wind_strength : 0.5f, 0.0f, 1.0f);
    type->animation_trigger_distance =
        clampf(std::isfinite(type->animation_trigger_distance) ? type->animation_trigger_distance : 40.0f, 1.0f,
               1000.0f);
    type->animation_clip = std::max(0, type->animation_clip);
    if (type->animation_trigger < VegetationAnimationTrigger::Always ||
        type->animation_trigger >= VegetationAnimationTrigger::Count) {
        type->animation_trigger = VegetationAnimationTrigger::Gust;
    }
    if (type->seed == 0) type->seed = 1;
    type->coverage.resize(static_cast<size_t>(cellCount()), 0);
}

int VegetationSystem::addType(const std::string& name, const std::string& mesh_id, bool skeletal) {
    if (static_cast<int>(types_.size()) >= kMaxVegetationTypes) return 0;
    VegetationType type;
    type.id = allocateTypeId();
    type.name = makeUniqueName(name.empty() ? std::string("Vegetation") : name);
    type.seed = static_cast<unsigned int>(type.id * 97 + 13);
    type.coverage.assign(static_cast<size_t>(cellCount()), 0);
    if (!mesh_id.empty()) {
        VegetationMeshEntry entry;
        entry.mesh_asset_id = mesh_id;
        entry.skeletal = skeletal;
        type.meshes.push_back(std::move(entry));
    }
    normalizeType(&type);
    const int id = type.id;
    types_.push_back(std::move(type));
    markDirty();
    return id;
}

int VegetationSystem::addDefaultType() {
    if (!types_.empty()) return types_.front().id;
    const int id = addType("草地", "builtin:veg_grass_tuft", false);
    if (VegetationType* type = findType(id)) {
        VegetationMeshEntry tall;
        tall.mesh_asset_id = "builtin:veg_grass_tall";
        tall.weight = 0.75f;
        type->meshes.push_back(std::move(tall));
        type->density = 0.55f;
        type->display_distance = 130.0f;
        type->cast_shadow = true;
        type->align_to_ground = true;
        type->animation_enabled = false;
        type->animation_trigger = VegetationAnimationTrigger::Gust;
        normalizeType(type);
        markDirty();
    }
    return id;
}

bool VegetationSystem::removeType(int id) {
    for (size_t i = 0; i < types_.size(); ++i) {
        if (types_[i].id != id) continue;
        types_.erase(types_.begin() + static_cast<std::ptrdiff_t>(i));
        markDirty();
        return true;
    }
    return false;
}

std::string VegetationSystem::makeUniqueName(const std::string& base) const {
    if (base.empty()) return "Vegetation";
    bool taken = false;
    for (const VegetationType& type : types_) {
        if (type.name == base) {
            taken = true;
            break;
        }
    }
    if (!taken) return base;
    for (int suffix = 2; suffix < 10000; ++suffix) {
        const std::string candidate = base + " " + std::to_string(suffix);
        taken = false;
        for (const VegetationType& type : types_) {
            if (type.name == candidate) {
                taken = true;
                break;
            }
        }
        if (!taken) return candidate;
    }
    return base + " " + std::to_string(10000 + static_cast<int>(types_.size()));
}

int VegetationSystem::paintWorld(const Terrain& terrain, const Vec3& center, float radius, int type_id, bool erase) {
    VegetationType* type = findType(type_id);
    if (!type || cells_x_ <= 0 || cells_z_ <= 0 || radius <= 0.0f) return 0;
    const float cell_size = terrain.cellSize();
    if (cell_size <= 1e-5f) return 0;
    if (type->coverage.size() != static_cast<size_t>(cellCount())) type->coverage.assign(static_cast<size_t>(cellCount()), 0);
    const float inv_cell = 1.0f / cell_size;
    const float gx = (center.x - terrain.originX()) * inv_cell - 0.5f;
    const float gz = (center.z - terrain.originZ()) * inv_cell - 0.5f;
    const float gr = radius * inv_cell;
    const int x0 = std::max(0, static_cast<int>(std::floor(gx - gr)));
    const int x1 = std::min(cells_x_ - 1, static_cast<int>(std::ceil(gx + gr)));
    const int z0 = std::max(0, static_cast<int>(std::floor(gz - gr)));
    const int z1 = std::min(cells_z_ - 1, static_cast<int>(std::ceil(gz + gr)));
    if (x0 > x1 || z0 > z1) return 0;
    int modified = 0;
    const unsigned char target = erase ? 0 : 1;
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) - gx;
            const float dz = (static_cast<float>(z) + 0.5f) - gz;
            if (dx * dx + dz * dz > gr * gr) continue;
            if (!terrain.cellActiveAt(x, z)) continue;
            unsigned char& value = type->coverage[static_cast<size_t>(z) * static_cast<size_t>(cells_x_) + static_cast<size_t>(x)];
            if (value == target) continue;
            value = target;
            ++modified;
        }
    }
    if (modified > 0) markDirty();
    return modified;
}

int VegetationSystem::paintedCellCount(int type_id) const {
    const VegetationType* type = findType(type_id);
    if (!type) return 0;
    int count = 0;
    for (unsigned char value : type->coverage) {
        if (value != 0) ++count;
    }
    return count;
}

void VegetationSystem::markDirty() {
    dirty_ = true;
    ++revision_;
}

int VegetationSystem::instanceCountForType(int type_id) const {
    const VegetationType* type = findType(type_id);
    if (!type) return 0;
    const int type_index = static_cast<int>(type - types_.data());
    int count = 0;
    for (const VegetationInstance& instance : instances_) {
        if (instance.type_index == type_index) ++count;
    }
    return count;
}

void VegetationSystem::rebuildInstancesIfNeeded(const Terrain& terrain) {
    if (dirty_ || built_terrain_version_ != terrain.version() || built_cells_x_ != cells_x_ ||
        built_cells_z_ != cells_z_) {
        rebuildInstances(terrain);
    }
}

void VegetationSystem::rebuildInstances(const Terrain& terrain) {
    instances_.clear();
    built_cells_x_ = cells_x_;
    built_cells_z_ = cells_z_;
    built_terrain_version_ = terrain.version();
    built_time_ = elapsed_time_;
    dirty_ = false;
    if (cells_x_ <= 0 || cells_z_ <= 0) return;
    const float cell_size = terrain.cellSize();
    if (cell_size <= 1e-5f) return;
    const float cell_area = cell_size * cell_size;
    const size_t expected_cells = static_cast<size_t>(cells_x_) * static_cast<size_t>(cells_z_);
    std::vector<int> cell_counts(expected_cells, 0);

    for (const VegetationType& type : types_) {
        if (type.coverage.size() != expected_cells || type.meshes.empty()) continue;
        std::fill(cell_counts.begin(), cell_counts.end(), 0);
        long long total = 0;
        const float expected_per_cell = clampf(type.density, 0.0f, 8.0f) * cell_area;
        const int base_count = std::min(static_cast<int>(std::floor(expected_per_cell)), kMaxInstancesPerCell);
        const float fraction = expected_per_cell - static_cast<float>(base_count);
        for (int z = 0; z < cells_z_; ++z) {
            for (int x = 0; x < cells_x_; ++x) {
                const size_t cell = static_cast<size_t>(z) * static_cast<size_t>(cells_x_) + static_cast<size_t>(x);
                if (type.coverage[cell] == 0 || !terrain.cellActiveAt(x, z)) continue;
                int count = base_count;
                if (fraction > 0.0f) {
                    const float roll = unitFloat(cellHash(type.seed, x, z, 0, 91));
                    if (roll < fraction) ++count;
                }
                count = std::min(count, kMaxInstancesPerCell);
                cell_counts[cell] = count;
                total += count;
            }
        }
        if (total <= 0) continue;
        const float keep_probability = total > kMaxInstancesPerType
                                           ? static_cast<float>(kMaxInstancesPerType) / static_cast<float>(total)
                                           : 1.0f;
        float total_weight = 0.0f;
        for (const VegetationMeshEntry& mesh : type.meshes) total_weight += std::max(0.001f, mesh.weight);
        const int type_index = static_cast<int>(&type - types_.data());
        int generated = 0;
        for (int z = 0; z < cells_z_ && generated < kMaxInstancesPerType; ++z) {
            for (int x = 0; x < cells_x_ && generated < kMaxInstancesPerType; ++x) {
                const size_t cell = static_cast<size_t>(z) * static_cast<size_t>(cells_x_) + static_cast<size_t>(x);
                const int count = cell_counts[cell];
                if (count <= 0) continue;
                for (int j = 0; j < count && generated < kMaxInstancesPerType; ++j) {
                    if (keep_probability < 1.0f) {
                        const float keep_roll = unitFloat(cellHash(type.seed, x, z, j, 173));
                        if (keep_roll > keep_probability) continue;
                    }
                    const float jitter_x = 0.06f + 0.88f * unitFloat(cellHash(type.seed, x, z, j, 11));
                    const float jitter_z = 0.06f + 0.88f * unitFloat(cellHash(type.seed, x, z, j, 23));
                    const float wx = terrain.originX() + (static_cast<float>(x) + jitter_x) * cell_size;
                    const float wz = terrain.originZ() + (static_cast<float>(z) + jitter_z) * cell_size;
                    if (!terrain.isWorldCellActive(wx, wz)) continue;
                    const float wy = terrain.worldHeight(wx, wz);
                    if (!std::isfinite(wy)) continue;
                    Vec3 normal = type.align_to_ground ? terrain.normalAtWorld(wx, wz) : Vec3(0.0f, 1.0f, 0.0f);
                    if (!std::isfinite(normal.x) || !std::isfinite(normal.y) || !std::isfinite(normal.z)) {
                        normal = Vec3(0.0f, 1.0f, 0.0f);
                    }
                    const float yaw = kTwoPi * unitFloat(cellHash(type.seed, x, z, j, 37));
                    const float scale_roll = unitFloat(cellHash(type.seed, x, z, j, 53));
                    const float scale = lerpf(type.min_scale, type.max_scale, scale_roll);
                    const float weight_roll = unitFloat(cellHash(type.seed, x, z, j, 71)) * total_weight;
                    int mesh_index = 0;
                    float accumulated = 0.0f;
                    for (int m = 0; m < static_cast<int>(type.meshes.size()); ++m) {
                        accumulated += std::max(0.001f, type.meshes[static_cast<size_t>(m)].weight);
                        if (weight_roll <= accumulated) {
                            mesh_index = m;
                            break;
                        }
                        mesh_index = m;
                    }
                    VegetationInstance instance;
                    instance.type_index = type_index;
                    instance.mesh_index = mesh_index;
                    instance.position = Vec3(wx, wy, wz);
                    instance.normal = normal;
                    instance.yaw = yaw;
                    instance.scale = scale;
                    instance.phase = kTwoPi * unitFloat(cellHash(type.seed, x, z, j, 113));
                    instance.visibility_roll = unitFloat(cellHash(type.seed, x, z, j, 157));
                    instance.model_matrix =
                        makeInstanceMatrix(instance.position, instance.normal, instance.yaw, instance.scale,
                                           type.align_to_ground);
                    instances_.push_back(instance);
                    ++generated;
                }
            }
        }
    }
}

void VegetationSystem::advance(float dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) return;
    elapsed_time_ = std::fmod(elapsed_time_ + dt, 3600.0f);
}

std::shared_ptr<const MeshAsset> VegetationSystem::builtinMeshAsset(const std::string& id) const {
    const auto found_cache = builtin_meshes_.find(id);
    if (found_cache != builtin_meshes_.end()) return found_cache->second;
    const VegetationBuiltinMesh* builtin = findVegetationBuiltinMesh(id);
    if (!builtin) return nullptr;
    NaturalObjectParams params = defaultNaturalObjectParams(builtin->type);
    params.seed = 17u + static_cast<unsigned int>(builtin->type) * 131u;
    if (builtin->type == NaturalObjectType::GrassTuft || builtin->type == NaturalObjectType::GrassTall) {
        params.detail = 2;
        params.density = builtin->type == NaturalObjectType::GrassTall ? 0.46f : 0.52f;
        params.roughness = builtin->type == NaturalObjectType::GrassTall ? 0.64f : 0.48f;
    } else if (naturalObjectCategory(builtin->type) == NaturalObjectCategory::Tree) {
        params.detail = 2;
    }
    MeshAsset asset;
    std::string error;
    if (!buildNaturalObjectMesh(params, &asset, &error)) return nullptr;
    if (naturalObjectCategory(builtin->type) == NaturalObjectCategory::Tree) {
        asset.default_collision = MeshDefaultCollision::Box;
        if (auto republished = makeMeshAsset(asset, &error)) asset = *republished;
    }
    auto published = makeMeshAsset(std::move(asset), &error);
    if (!published) return nullptr;
    builtin_meshes_[id] = published;
    return published;
}

void VegetationSystem::sanitize() {
    int seen_ids = 0;
    for (VegetationType& type : types_) {
        if (type.id <= 0) {
            int candidate = allocateTypeId();
            while (findType(candidate) != nullptr) ++candidate;
            type.id = candidate;
        }
        if (++seen_ids > kMaxVegetationTypes) break;
        normalizeType(&type);
        if (type.meshes.size() > static_cast<size_t>(kMaxVegetationMeshesPerType)) {
            type.meshes.resize(static_cast<size_t>(kMaxVegetationMeshesPerType));
        }
        for (VegetationMeshEntry& mesh : type.meshes) {
            if (!std::isfinite(mesh.weight)) mesh.weight = 1.0f;
            mesh.weight = clampf(mesh.weight, 0.001f, 100.0f);
        }
    }
    if (static_cast<int>(types_.size()) > kMaxVegetationTypes) {
        types_.resize(static_cast<size_t>(kMaxVegetationTypes));
    }
    markDirty();
}

}  // namespace core
}  // namespace cec
