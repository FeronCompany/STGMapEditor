#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "scene/MaterialSlot.h"

namespace cec {
namespace core {

// 地形多材质槽上限：槽 0 为底色材质，其余槽（1..3）通过涂抹权重覆盖区域；
// 权重纹理为单张 RGBA（每通道一个覆盖槽），与地形格一一对应。
constexpr int kMaxTerrainMaterialSlots = 4;
// 单个材质槽自定义名称的最大字节长度（按 UTF-8 字符边界截断）。
constexpr int kMaxTerrainMaterialNameBytes = 48;
// 涂抹权重纹理相对地形格的分辨率倍率：CPU 端双线性上采样后交给 GPU 采样，
// 保证材质边界过渡平滑而不是整格台阶。
constexpr int kTerrainSplatUpsample = 4;
// 涂抹权重序列化精度（16 位定点），避免 8 位量化把低强度累积的权重直接丢掉。
constexpr int kSplatQuantMax = 65535;
// 地形材质槽参数名：纹理打乱（UV 域扭曲 + 缓慢旋转）强度 0..1。
inline constexpr const char* kTerrainUvJitterParam = "uv_jitter";
// 内置地形材质的可配置参数：雪线海拔、雪线过渡宽度、悬崖陡峭度阈值、过渡宽度与细节强度。
inline constexpr const char* kTerrainSnowLineParam = "snow_line";
inline constexpr const char* kTerrainSnowBlendParam = "snow_blend";
inline constexpr const char* kTerrainCliffThresholdParam = "cliff_threshold";
inline constexpr const char* kTerrainCliffBlendParam = "cliff_blend";
inline constexpr const char* kTerrainDetailStrengthParam = "detail_strength";

// 地形材质层集合：多个材质槽 + 与地形格对齐的 splat 权重（归一化，求和为 1）。
// weights 按层平面存储：layer * (cells_x * cells_z) + cell；默认全部权重落在槽 0。
class CEC_CORE_API TerrainMaterialSet {
public:
    void reset(int cells_x, int cells_z);
    void resetSlots();
    // 记录网格中心的世界坐标（默认居中布局为 0），涂抹时据此换算世界坐标。
    void setGridOffset(float offset_x, float offset_z);
    float gridOffsetX() const { return origin_offset_x_; }
    float gridOffsetZ() const { return origin_offset_z_; }
    // 向四个方向扩充权重网格，新增格继承相邻边界格的材质权重。
    bool expand(int left, int right, int top, int bottom);
    // 从四个方向裁掉权重网格边条，保留部分的世界坐标由 World 同步调整后的网格中心维持不变。
    bool shrink(int left, int right, int top, int bottom);
    // 清空单元格矩形 [x0,x1) × [z0,z1) 的材质覆盖，归还底色槽。
    void clearCellsRect(int x0, int z0, int x1, int z1);
    int cellsX() const { return cells_x_; }
    int cellsZ() const { return cells_z_; }
    int cellCount() const { return cells_x_ * cells_z_; }

    int slotCount() const { return static_cast<int>(slots_.size()); }
    std::vector<MaterialSlot>& slots() { return slots_; }
    const std::vector<MaterialSlot>& slots() const { return slots_; }
    // 槽名称（可为空；为空时界面回退显示材质名）。
    std::string slotName(int index) const;
    void setSlotName(int index, const std::string& name);
    // 追加材质槽并返回槽号；达到上限或材质未变化时返回 -1 或已有槽号。
    int addSlot(const std::string& material_id);
    // 移除材质槽并合并权重；槽 0 不可移除。返回是否成功。
    bool removeSlot(int index);
    // 清空其它材质槽的覆盖并把全部权重归还槽 0。
    void clearWeights();
    // 材质槽的纹理打乱强度（0 = 关闭，1 = 最强）：在着色器里对世界坐标 UV 做连续的域扭曲 + 缓慢旋转，
    // 打散贴图规则平铺在远景下的重复感。作为槽的参数覆盖 "uv_jitter" 随场景保存。
    float slotUvJitter(int index) const;
    void setSlotUvJitter(int index, float jitter);

    const float* layerWeights(int layer) const;
    float* layerWeights(int layer);
    float weightAt(int layer, int cell) const;
    size_t weightCount() const { return weights_.size(); }
    const std::vector<float>& weights() const { return weights_; }
    // 校验并写入权重（尺寸不符或长度不符返回 false）。
    bool setWeights(int cells_x, int cells_z, const std::vector<float>& weights);
    // 是否至少一个非槽 0 的材质所有权重都为零。
    bool hasOverlay() const;

    // 涂抹语义与行政区一致：圆形笔刷范围内的格子整格直接归属槽 layer（硬覆盖）；
    // layer==0 或 reverse 表示擦除（命中格子归还底色槽）。
    // 覆盖范围只由 radius（笔刷半径，单位与世界坐标一致）决定；strength 对硬覆盖没有几何意义，保留参数兼容旧调用。
    // 返回被修改的格数。
    int paint(const Vec3& center, float radius, float cell_size, int layer, float strength, bool reverse);
    // 将权重栅格打包为 RGBA 纹理数据：行 y 对应地形格 z=y（与 RegionMap 覆盖层一致），列 x 对应格 x。
    void packSplatTexture(int width, int height, std::vector<unsigned char>* rgba) const;

    // 对象化读写：材质层 + 权重。
    std::string serialize() const;
    bool deserialize(int cells_x, int cells_z, const std::string& text);

private:
    void normalizeCell(int cell, int preferred_layer);
    void ensureSlotNames();
    int cells_x_ = 0;
    int cells_z_ = 0;
    float origin_offset_x_ = 0.0f;
    float origin_offset_z_ = 0.0f;
    std::vector<MaterialSlot> slots_;
    std::vector<std::string> slot_names_;
    std::vector<float> weights_;
};

// 渲染纹理槽布局：每张 RGBA 纹理容纳 4 个槽，最多 2 张（8 个槽）。
CEC_CORE_API int terrainSplatTextureCount(int slot_count);
// 动态地形材质单次绘制可混合的最大材质槽数（受材质参数/纹理/光照缓冲上限约束）。
CEC_CORE_API int terrainBlendMaxSlots();
// 从场景文本（saveSceneToString 的输出）中轻量提取地形材质槽的材质 id 列表（不解析网格/高度场）。
// 用于加载阶段预热多材质混合着色器；找不到 terrain_materials 行时返回空列表。
CEC_CORE_API std::vector<std::string> parseTerrainMaterialIdsFromScene(const std::string& scene_text);

}  // namespace core
}  // namespace cec
