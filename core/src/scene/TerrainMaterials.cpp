#include "scene/TerrainMaterials.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace cec {
namespace core {

namespace detail_terrain_materials {

constexpr float kBaseLayerEpsilon = 0.002f;
// 新的默认地形材质：把原先的顶点色地形配色提取为可编辑的节点图内置材质（新建地形 / 底色槽默认值）。
constexpr const char* kDefaultTerrainMaterial = "builtin:terrain_default";

}  // namespace detail_terrain_materials
using namespace detail_terrain_materials;

void TerrainMaterialSet::reset(int cells_x, int cells_z) {
    cells_x_ = std::max(0, cells_x);
    cells_z_ = std::max(0, cells_z);
    origin_offset_x_ = 0.0f;
    origin_offset_z_ = 0.0f;
    resetSlots();
    clearWeights();
}

void TerrainMaterialSet::setGridOffset(float offset_x, float offset_z) {
    origin_offset_x_ = offset_x;
    origin_offset_z_ = offset_z;
}

bool TerrainMaterialSet::expand(int left, int right, int top, int bottom) {
    if (cells_x_ <= 0 || cells_z_ <= 0 || left < 0 || right < 0 || top < 0 || bottom < 0) return false;
    if (left == 0 && right == 0 && top == 0 && bottom == 0) return true;
    const int old_cells_x = cells_x_;
    const int old_cells_z = cells_z_;
    const int new_cells_x = old_cells_x + left + right;
    const int new_cells_z = old_cells_z + top + bottom;
    const size_t old_cells = static_cast<size_t>(old_cells_x) * static_cast<size_t>(old_cells_z);
    const size_t new_cells = static_cast<size_t>(new_cells_x) * static_cast<size_t>(new_cells_z);
    std::vector<float> next(static_cast<size_t>(kMaxTerrainMaterialSlots) * new_cells, 0.0f);
    for (int z = 0; z < new_cells_z; ++z) {
        const int oz = std::clamp(z - top, 0, old_cells_z - 1);
        for (int x = 0; x < new_cells_x; ++x) {
            const int ox = std::clamp(x - left, 0, old_cells_x - 1);
            const size_t source = static_cast<size_t>(oz) * static_cast<size_t>(old_cells_x) + static_cast<size_t>(ox);
            const size_t cell = static_cast<size_t>(z) * static_cast<size_t>(new_cells_x) + static_cast<size_t>(x);
            for (int layer = 0; layer < kMaxTerrainMaterialSlots; ++layer) {
                next[static_cast<size_t>(layer) * new_cells + cell] =
                    weights_[static_cast<size_t>(layer) * old_cells + source];
            }
        }
    }
    cells_x_ = new_cells_x;
    cells_z_ = new_cells_z;
    weights_ = std::move(next);
    return true;
}

bool TerrainMaterialSet::shrink(int left, int right, int top, int bottom) {
    if (cells_x_ <= 0 || cells_z_ <= 0 || left < 0 || right < 0 || top < 0 || bottom < 0) return false;
    if (left == 0 && right == 0 && top == 0 && bottom == 0) return true;
    const long long new_cells_x = static_cast<long long>(cells_x_) - left - right;
    const long long new_cells_z = static_cast<long long>(cells_z_) - top - bottom;
    if (new_cells_x < 2 || new_cells_z < 2) return false;
    const int old_cells_x = cells_x_;
    const int old_cells_z = cells_z_;
    const int new_x = static_cast<int>(new_cells_x);
    const int new_z = static_cast<int>(new_cells_z);
    const size_t old_cells = static_cast<size_t>(old_cells_x) * static_cast<size_t>(old_cells_z);
    const size_t new_cells = static_cast<size_t>(new_x) * static_cast<size_t>(new_z);
    std::vector<float> next(static_cast<size_t>(kMaxTerrainMaterialSlots) * new_cells, 0.0f);
    for (int z = 0; z < new_z; ++z) {
        const int oz = z + top;
        for (int x = 0; x < new_x; ++x) {
            const int ox = x + left;
            const size_t source = static_cast<size_t>(oz) * static_cast<size_t>(old_cells_x) + static_cast<size_t>(ox);
            const size_t cell = static_cast<size_t>(z) * static_cast<size_t>(new_x) + static_cast<size_t>(x);
            for (int layer = 0; layer < kMaxTerrainMaterialSlots; ++layer) {
                next[static_cast<size_t>(layer) * new_cells + cell] =
                    weights_[static_cast<size_t>(layer) * old_cells + source];
            }
        }
    }
    cells_x_ = new_x;
    cells_z_ = new_z;
    weights_ = std::move(next);
    return true;
}

void TerrainMaterialSet::clearCellsRect(int x0, int z0, int x1, int z1) {
    if (cells_x_ <= 0 || cells_z_ <= 0 || weights_.empty()) return;
    x0 = std::clamp(x0, 0, cells_x_);
    x1 = std::clamp(x1, 0, cells_x_);
    z0 = std::clamp(z0, 0, cells_z_);
    z1 = std::clamp(z1, 0, cells_z_);
    for (int z = z0; z < z1; ++z) {
        for (int x = x0; x < x1; ++x) {
            const int cell = z * cells_x_ + x;
            layerWeights(0)[cell] = 1.0f;
            for (int layer = 1; layer < kMaxTerrainMaterialSlots; ++layer) layerWeights(layer)[cell] = 0.0f;
        }
    }
}

void TerrainMaterialSet::ensureSlotNames() {
    if (static_cast<int>(slot_names_.size()) < slotCount()) slot_names_.resize(static_cast<size_t>(slotCount()));
}

void TerrainMaterialSet::resetSlots() {
    slots_.clear();
    slot_names_.clear();
    MaterialSlot base;
    base.material_id = kDefaultTerrainMaterial;
    slots_.push_back(std::move(base));
    slot_names_.emplace_back();
}

std::string TerrainMaterialSet::slotName(int index) const {
    if (index < 0 || index >= static_cast<int>(slot_names_.size())) return std::string();
    return slot_names_[static_cast<size_t>(index)];
}

void TerrainMaterialSet::setSlotName(int index, const std::string& name) {
    if (index < 0 || index >= slotCount()) return;
    ensureSlotNames();
    std::string trimmed;
    size_t first = name.find_first_not_of(" \t\r\n");
    if (first != std::string::npos) {
        size_t last = name.find_last_not_of(" \t\r\n");
        trimmed = name.substr(first, last - first + 1);
    }
    // 按 UTF-8 字符边界截断，避免出现半个多字节字符。
    if (static_cast<int>(trimmed.size()) > kMaxTerrainMaterialNameBytes) {
        size_t cut = static_cast<size_t>(kMaxTerrainMaterialNameBytes);
        while (cut > 0 && (static_cast<unsigned char>(trimmed[cut]) & 0xC0) == 0x80) --cut;
        trimmed.resize(cut);
        while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();
    }
    slot_names_[static_cast<size_t>(index)] = std::move(trimmed);
}

float TerrainMaterialSet::slotUvJitter(int index) const {
    if (index < 0 || index >= slotCount()) return 0.0f;
    const MaterialParamOverride* param = slots_[static_cast<size_t>(index)].findParam(kTerrainUvJitterParam);
    return param ? clampf(param->value.x, 0.0f, 1.0f) : 0.0f;
}

void TerrainMaterialSet::setSlotUvJitter(int index, float jitter) {
    if (index < 0 || index >= slotCount()) return;
    const float value = clampf(jitter, 0.0f, 1.0f);
    MaterialSlot& slot = slots_[static_cast<size_t>(index)];
    if (value <= 1e-5f) {
        // 关闭时移除覆盖参数，避免把 0 值写进场景。
        for (size_t i = 0; i < slot.params.size(); ++i) {
            if (slot.params[i].name == kTerrainUvJitterParam) {
                slot.params.erase(slot.params.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        return;
    }
    slot.setParam(kTerrainUvJitterParam, Vec4(value, value, value, 1.0f));
}

void TerrainMaterialSet::clearWeights() {
    const int cells = cellCount();
    weights_.assign(static_cast<size_t>(kMaxTerrainMaterialSlots) * static_cast<size_t>(cells), 0.0f);
    float* base = layerWeights(0);
    for (int i = 0; i < cells; ++i) base[i] = 1.0f;
}

int TerrainMaterialSet::addSlot(const std::string& material_id) {
    const std::string id = material_id.empty() ? std::string(kDefaultTerrainMaterial) : material_id;
    for (int i = 0; i < slotCount(); ++i) {
        if (slots_[static_cast<size_t>(i)].material_id == id) return i;
    }
    if (slotCount() >= kMaxTerrainMaterialSlots) return -1;
    MaterialSlot slot;
    slot.material_id = id;
    slots_.push_back(std::move(slot));
    ensureSlotNames();
    return slotCount() - 1;
}

bool TerrainMaterialSet::removeSlot(int index) {
    if (index <= 0 || index >= slotCount()) return false;
    const int layers = slotCount();
    const int cells = cellCount();
    for (int cell = 0; cell < cells; ++cell) {
        for (int layer = 1; layer < layers; ++layer) {
            if (layer == index || layer <= index) continue;
            layerWeights(layer - 1)[cell] = layerWeights(layer)[cell];
        }
        layerWeights(layers - 1)[cell] = 0.0f;
    }
    slots_.erase(slots_.begin() + index);
    if (static_cast<int>(slot_names_.size()) > index) slot_names_.erase(slot_names_.begin() + index);
    ensureSlotNames();
    for (int cell = 0; cell < cells; ++cell) normalizeCell(cell, 0);
    return true;
}

const float* TerrainMaterialSet::layerWeights(int layer) const {
    if (layer < 0 || layer >= kMaxTerrainMaterialSlots || weights_.empty()) return nullptr;
    return weights_.data() + static_cast<size_t>(layer) * static_cast<size_t>(cellCount());
}

float* TerrainMaterialSet::layerWeights(int layer) {
    if (layer < 0 || layer >= kMaxTerrainMaterialSlots || weights_.empty()) return nullptr;
    return weights_.data() + static_cast<size_t>(layer) * static_cast<size_t>(cellCount());
}

float TerrainMaterialSet::weightAt(int layer, int cell) const {
    if (cell < 0 || cell >= cellCount()) return 0.0f;
    const float* weights = layerWeights(layer);
    return weights ? weights[cell] : 0.0f;
}

bool TerrainMaterialSet::setWeights(int cells_x, int cells_z, const std::vector<float>& weights) {
    if (cells_x < 0 || cells_z < 0) return false;
    if (cells_x_ != cells_x || cells_z_ != cells_z) return false;
    const size_t expected = static_cast<size_t>(kMaxTerrainMaterialSlots) * static_cast<size_t>(cellCount());
    if (weights.size() != expected) return false;
    weights_ = weights;
    for (float& value : weights_) value = clampf(value, 0.0f, 1.0f);
    for (int cell = 0; cell < cellCount(); ++cell) normalizeCell(cell, 0);
    return true;
}

bool TerrainMaterialSet::hasOverlay() const {
    const int layers = std::min(slotCount(), kMaxTerrainMaterialSlots);
    for (int layer = 1; layer < layers; ++layer) {
        const float* weights = layerWeights(layer);
        if (!weights) continue;
        for (int cell = 0; cell < cellCount(); ++cell) {
            if (weights[cell] > kBaseLayerEpsilon) return true;
        }
    }
    return false;
}

// 权重数值保留浮点（涂抹为整格 0/1 归属，旧场景读入后仍可能带有 0..1 的软权重并继续按权重混合）。
void TerrainMaterialSet::normalizeCell(int cell, int preferred_layer) {
    float* base = layerWeights(0);
    if (!base) return;
    float total = 0.0f;
    for (int layer = 1; layer < kMaxTerrainMaterialSlots; ++layer) {
        float* weights = layerWeights(layer);
        float value = weights[cell];
        // 只清理越界槽位与无效负值；正权重（哪怕很小，旧存档的软权重）必须保留。
        if (layer >= slotCount() || value <= 1e-6f) value = 0.0f;
        value = clampf(value, 0.0f, 1.0f);
        weights[cell] = value;
        total += value;
    }
    (void)preferred_layer;
    if (total >= 1.0f) {
        // 覆盖层合计超过 1：按比例归一，底材归零。
        const float inv = 1.0f / total;
        for (int layer = 1; layer < slotCount(); ++layer) layerWeights(layer)[cell] *= inv;
        base[cell] = 0.0f;
        return;
    }
    base[cell] = 1.0f - total;
}

// 涂抹语义与行政区（RegionMap::paintWorld）一致：笔刷范围内的格子直接「归属」目标槽（硬覆盖、整格赋值），
// 不再做 Photoshop 式的柔边衰减、强度累积或邻域平滑；一个格子同一时刻只属于一个槽位。
// 因此重复涂抹不会叠加或冲淡，边缘也是整格边界（由渲染端对权重纹理做双线性采样得到柔和过渡）。
// 覆盖范围严格由 radius（与雕刻共享的笔刷半径）决定：strength 不参与半径缩放，
// 否则用户把雕刻强度调低（如 0.1）后材质遮罩几乎刷不出东西、调半径也看不出效果。
int TerrainMaterialSet::paint(const Vec3& center, float radius, float cell_size, int layer, float strength,
                              bool reverse) {
    if (cells_x_ <= 0 || cells_z_ <= 0 || cell_size <= 0.0f || radius <= 0.0f || slotCount() <= 1) return 0;
    if (layer < 0 || layer >= slotCount()) return 0;
    (void)strength;  // 硬覆盖语义下强度不参与覆盖范围，保留参数兼容旧调用。
    const float inv_cell = 1.0f / cell_size;
    // 格 (x,z) 覆盖世界区间 [x*c, (x+1)*c)，格心位于 (x+0.5)*c；gx/gz 为笔刷中心的格坐标（格心坐标）。
    const float gx = (center.x + cells_x_ * cell_size * 0.5f - origin_offset_x_) * inv_cell;
    const float gz = (center.z + cells_z_ * cell_size * 0.5f - origin_offset_z_) * inv_cell;
    const float gr = radius * inv_cell;
    const int x0 = std::max(0, static_cast<int>(std::floor(gx - gr)));
    const int x1 = std::min(cells_x_ - 1, static_cast<int>(std::ceil(gx + gr)));
    const int z0 = std::max(0, static_cast<int>(std::floor(gz - gr)));
    const int z1 = std::min(cells_z_ - 1, static_cast<int>(std::ceil(gz + gr)));
    if (x0 > x1 || z0 > z1) return 0;

    const bool erasing = reverse || layer == 0;
    int modified = 0;
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) - gx;
            const float dz = (static_cast<float>(z) + 0.5f) - gz;
            if (dx * dx + dz * dz > gr * gr) continue;
            const int cell = z * cells_x_ + x;
            if (erasing) {
                // 擦除：命中格子直接归还底色槽。
                bool changed = false;
                for (int l = 1; l < slotCount(); ++l) {
                    float* weights = layerWeights(l);
                    if (weights[cell] == 0.0f) continue;
                    weights[cell] = 0.0f;
                    changed = true;
                }
                if (!changed) continue;
                layerWeights(0)[cell] = 1.0f;
                ++modified;
                continue;
            }
            // 涂抹：命中格子整格归属目标槽（其它覆盖槽清空，底材为 0），不叠加、不平滑。
            bool changed = false;
            for (int l = 1; l < kMaxTerrainMaterialSlots; ++l) {
                float* weights = layerWeights(l);
                const float want = (l == layer) ? 1.0f : 0.0f;
                if (weights[cell] != want) {
                    weights[cell] = want;
                    changed = true;
                }
            }
            float* base = layerWeights(0);
            if (base[cell] != 0.0f) {
                base[cell] = 0.0f;
                changed = true;
            }
            if (changed) ++modified;
        }
    }
    return modified;
}

void TerrainMaterialSet::packSplatTexture(int width, int height, std::vector<unsigned char>* rgba) const {
    if (!rgba) return;
    rgba->assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 0u);
    if (width <= 0 || height <= 0 || cells_x_ <= 0 || cells_z_ <= 0 || weights_.empty()) return;
    // 对权重栅格做双线性上采样到输出分辨率：输出纹素中心在世界范围 [0,1]² 内线性映射，
    // 不再是最近邻放大，边缘因此出现连续过渡而不是整格台阶。
    auto sampleLayer = [this](int layer, float gx, float gz) -> float {
        const float cx = clampf(gx, 0.0f, static_cast<float>(cells_x_ - 1));
        const float cz = clampf(gz, 0.0f, static_cast<float>(cells_z_ - 1));
        const int x0 = static_cast<int>(std::floor(cx));
        const int z0 = static_cast<int>(std::floor(cz));
        const int x1 = std::min(cells_x_ - 1, x0 + 1);
        const int z1 = std::min(cells_z_ - 1, z0 + 1);
        const float tx = cx - static_cast<float>(x0);
        const float tz = cz - static_cast<float>(z0);
        const float* w = layerWeights(layer);
        if (!w) return 0.0f;
        const float a = w[z0 * cells_x_ + x0], b = w[z0 * cells_x_ + x1];
        const float c = w[z1 * cells_x_ + x0], d = w[z1 * cells_x_ + x1];
        return lerpf(lerpf(a, b, tx), lerpf(c, d, tx), tz);
    };
    for (int y = 0; y < height; ++y) {
        // 行 y 对应地形格 z=y 方向（v=0 为 -Z 侧），列 x 对应格 x；着色器不再翻转 v。
        const float gz = ((static_cast<float>(y) + 0.5f) / static_cast<float>(height)) * static_cast<float>(cells_z_) - 0.5f;
        for (int x = 0; x < width; ++x) {
            const float gx =
                ((static_cast<float>(x) + 0.5f) / static_cast<float>(width)) * static_cast<float>(cells_x_) - 0.5f;
            unsigned char* pixel = rgba->data() + (static_cast<size_t>(y) * width + x) * 4;
            for (int channel = 1; channel <= 4; ++channel) {
                const float value = channel < slotCount() ? sampleLayer(channel, gx, gz) : 0.0f;
                pixel[channel - 1] = static_cast<unsigned char>(clampf(std::lround(value * 255.0f), 0.0f, 255.0f));
            }
        }
    }
}

std::string TerrainMaterialSet::serialize() const {
    std::ostringstream out;
    out << std::setprecision(6);
    out << "terrain_materials " << kMaxTerrainMaterialSlots << ' ' << slotCount();
    for (int layer = 0; layer < kMaxTerrainMaterialSlots; ++layer) {
        const MaterialSlot& slot = layer < slotCount() ? slots_[static_cast<size_t>(layer)] : MaterialSlot();
        out << ' ' << std::quoted(slot.material_id) << ' ' << slot.params.size();
        for (const MaterialParamOverride& item : slot.params) {
            out << ' ' << std::quoted(item.name) << ' ' << item.value.x << ' ' << item.value.y << ' ' << item.value.z
                << ' ' << item.value.w;
        }
        out << ' ' << slot.textures.size();
        for (const MaterialTextureOverride& item : slot.textures) {
            out << ' ' << std::quoted(item.name) << ' ' << std::quoted(item.path);
        }
    }
    // 只写出非零权重（稀疏存储），首项为条目数；使用 16 位定点精度（splat16）以精确保存权重。
    const int cells = std::max(1, cellCount());
    std::ostringstream entries;
    size_t entry_count = 0;
    for (size_t i = 0; i < weights_.size(); ++i) {
        const int cell = static_cast<int>(i % static_cast<size_t>(cells));
        const int layer = static_cast<int>(i / static_cast<size_t>(cells));
        if (layer == 0 || layer >= slotCount()) continue;
        const int value = static_cast<int>(clampf(std::lround(weights_[i] * static_cast<float>(kSplatQuantMax)), 0.0f,
                                                  static_cast<float>(kSplatQuantMax)));
        if (value == 0) continue;
        entries << ' ' << (layer * cells + cell) << ':' << value;
        ++entry_count;
    }
    out << " splat16 " << entry_count << entries.str();
    // 槽名称（可为空字符串），追加在 splat 之后以保持与旧版本场景的兼容。
    out << " names";
    for (int layer = 0; layer < slotCount(); ++layer) out << ' ' << std::quoted(slotName(layer));
    return out.str();
}

bool TerrainMaterialSet::deserialize(int cells_x, int cells_z, const std::string& text) {
    std::istringstream in(text);
    std::string tag;
    int layers = 0;
    int count = 0;
    if (!(in >> tag >> layers >> count) || tag != "terrain_materials") return false;
    if (layers != kMaxTerrainMaterialSlots || count < 1 || count > kMaxTerrainMaterialSlots) return false;
    std::vector<MaterialSlot> loaded;
    for (int layer = 0; layer < layers; ++layer) {
        MaterialSlot slot;
        size_t param_count = 0;
        size_t texture_count = 0;
        if (!(in >> std::quoted(slot.material_id) >> param_count) || param_count > 64) return false;
        // 超过槽上限的空占位槽只包含材质 id，直接跳过。
        for (size_t i = 0; i < param_count; ++i) {
            MaterialParamOverride item;
            if (!(in >> std::quoted(item.name) >> item.value.x >> item.value.y >> item.value.z >> item.value.w)) {
                return false;
            }
            slot.params.push_back(std::move(item));
        }
        if (!(in >> texture_count) || texture_count > 64) return false;
        for (size_t i = 0; i < texture_count; ++i) {
            MaterialTextureOverride item;
            if (!(in >> std::quoted(item.name) >> std::quoted(item.path))) return false;
            slot.textures.push_back(std::move(item));
        }
        if (slot.material_id == "builtin:terrain") slot.material_id = kDefaultTerrainMaterial;
        if (layer < count) loaded.push_back(std::move(slot));
    }
    if (loaded[0].material_id.empty()) loaded[0].material_id = kDefaultTerrainMaterial;
    size_t weight_count = 0;
    if (!(in >> tag >> weight_count) || (tag != "splat" && tag != "splat16")) return false;
    const bool quant16 = tag == "splat16";
    const int quant_max = quant16 ? kSplatQuantMax : 255;
    const int cells = std::max(0, cells_x) * std::max(0, cells_z);
    cells_x_ = std::max(0, cells_x);
    cells_z_ = std::max(0, cells_z);
    slots_ = std::move(loaded);
    clearWeights();
    for (size_t i = 0; i < weight_count; ++i) {
        int index = 0;
        int value = 0;
        char separator = 0;
        if (!(in >> index >> separator >> value) || separator != ':') return false;
        if (cells <= 0) continue;
        const int layer = index / cells;
        const int cell = index % cells;
        if (layer <= 0 || layer >= slotCount() || value <= 0) continue;
        layerWeights(layer)[cell] = static_cast<float>(std::min(quant_max, value)) / static_cast<float>(quant_max);
    }
    for (int cell = 0; cell < cells; ++cell) normalizeCell(cell, 0);
    // 可选槽名称：旧版本场景没有该段时保持空名。
    slot_names_.assign(slots_.size(), std::string());
    std::string tail;
    if (in >> tail) {
        if (tail != "names") return false;
        for (int layer = 0; layer < slotCount(); ++layer) {
            std::string name;
            if (in >> std::quoted(name)) slot_names_[static_cast<size_t>(layer)] = std::move(name);
            if (static_cast<int>(slot_names_[static_cast<size_t>(layer)].size()) > kMaxTerrainMaterialNameBytes) {
                slot_names_[static_cast<size_t>(layer)].clear();
            }
        }
    }
    return true;
}

int terrainSplatTextureCount(int slot_count) { return slot_count > 1 ? 1 : 0; }

int terrainBlendMaxSlots() { return kMaxTerrainMaterialSlots; }

std::vector<std::string> parseTerrainMaterialIdsFromScene(const std::string& scene_text) {
    std::vector<std::string> ids;
    const size_t start = scene_text.find("\nterrain_materials ");
    if (start == std::string::npos) return ids;
    const size_t line_start = start + 1;
    const size_t line_end = scene_text.find('\n', line_start);
    const std::string line =
        scene_text.substr(line_start, line_end == std::string::npos ? std::string::npos : line_end - line_start);
    TerrainMaterialSet parsed;
    if (!parsed.deserialize(0, 0, line)) return ids;
    for (int i = 0; i < parsed.slotCount(); ++i) ids.push_back(parsed.slots()[static_cast<size_t>(i)].material_id);
    return ids;
}

}  // namespace core
}  // namespace cec
