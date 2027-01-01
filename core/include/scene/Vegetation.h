#pragma once

#include <memory>
#include <ostream>
#include <string>
#include <unordered_map>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "render/MeshAsset.h"
#include "render/ProceduralObject.h"

namespace cec {
namespace core {

class Terrain;

// 单种植被类型最多可配置的网格体变体数量。
constexpr int kMaxVegetationTypes = 8;
constexpr int kMaxVegetationMeshesPerType = 8;

// 骨骼植被动作的触发条件：始终播放、靠近观察者时播放、阵风达到阈值时播放。
enum class VegetationAnimationTrigger { Always = 0, Proximity, Gust, Count };

// 植被使用的网格体变体：可引用项目静态/骨骼网格体或内置自然网格体。
struct VegetationMeshEntry {
    std::string mesh_asset_id;
    bool skeletal = false;
    float weight = 1.0f;  // 随机变体权重；<=0 时按 1 处理。
};

// 植被类型定义与按地形格存储的铺设覆盖（1 = 已铺设）。
struct VegetationType {
    int id = 0;
    std::string name;
    std::vector<VegetationMeshEntry> meshes;
    float display_distance = 140.0f;  // 该距离内保持完整铺设密度。
    // 超出 display_distance 后继续保留植被的过渡距离：实例随距离增加逐渐稀疏，到 display_distance+sparse_distance 才完全隐藏。
    float sparse_distance = 80.0f;
    float density = 0.5f;             // 每平方米实例数量。
    float min_scale = 0.75f;
    float max_scale = 1.35f;
    bool align_to_ground = true;
    bool cast_shadow = true;
    bool use_mesh_collision = false;
    bool animation_enabled = false;
    std::string animation_asset_id;
    int animation_clip = 0;
    VegetationAnimationTrigger animation_trigger = VegetationAnimationTrigger::Gust;
    float animation_speed = 1.0f;
    float wind_strength = 0.5f;
    float animation_trigger_distance = 40.0f;
    unsigned int seed = 1;
    std::vector<unsigned char> coverage;
};

// 由覆盖层和地形确定性生成的单个实例（缓存供渲染与碰撞共用）。
struct VegetationInstance {
    int type_index = 0;
    int mesh_index = 0;
    Vec3 position = Vec3(0.0f);
    Vec3 normal = Vec3(0.0f, 1.0f, 0.0f);
    float yaw = 0.0f;
    float scale = 1.0f;
    float phase = 0.0f;
    float visibility_roll = 0.0f;  // 稳定的逐实例随机值，用于距离 LOD 的连续抽稀。
    Mat4 model_matrix;
};

// 内置可用的程序化植被网格体条目。
struct VegetationBuiltinMesh {
    const char* id;
    const char* name_zh;
    const char* name_en;
    NaturalObjectType type;
};

CEC_CORE_API int vegetationBuiltinMeshCount();
CEC_CORE_API const VegetationBuiltinMesh& vegetationBuiltinMesh(int index);
CEC_CORE_API const VegetationBuiltinMesh* findVegetationBuiltinMesh(const std::string& id);
CEC_CORE_API const char* vegetationAnimationTriggerKey(VegetationAnimationTrigger trigger);
CEC_CORE_API VegetationAnimationTrigger vegetationAnimationTriggerFromKey(const std::string& key);

// 植被覆盖位图的持久化辅助：按字节打包为十六进制文本。
CEC_CORE_API std::string vegetationPackCoverage(const std::vector<unsigned char>& coverage);
CEC_CORE_API bool vegetationUnpackCoverage(const std::string& hex, size_t expected_cells,
                                           std::vector<unsigned char>* out);

// 植被风场与动作条件：风摆动画只在对应触发条件满足时为 true。
CEC_CORE_API float vegetationWindGust(float time, float phase);
CEC_CORE_API bool vegetationAnimationActive(const VegetationType& type, const VegetationInstance& instance,
                                            const Vec3& eye, float time);
// 距离 LOD：完整距离内始终显示，之后按稳定逐实例随机值在过渡距离内逐渐稀疏。
CEC_CORE_API bool vegetationInstanceVisible(const VegetationType& type, const VegetationInstance& instance,
                                            const Vec3& eye);

// 全局植被系统：类型定义、覆盖层、确定性实例缓存与风场时间。
class CEC_CORE_API VegetationSystem {
public:
    VegetationSystem();

    // 重置网格与全部类型（用于新建/读档）。已解析的内置网格缓存会保留。
    void reset(int cells_x, int cells_z);
    bool expand(int left, int right, int top, int bottom);
    bool shrink(int left, int right, int top, int bottom);
    void clearCellsRect(int x0, int z0, int x1, int z1);
    void clearCoverage();

    int cellsX() const { return cells_x_; }
    int cellsZ() const { return cells_z_; }
    int cellCount() const { return cells_x_ * cells_z_; }

    std::vector<VegetationType>& types() { return types_; }
    const std::vector<VegetationType>& types() const { return types_; }
    VegetationType* findType(int id);
    const VegetationType* findType(int id) const;
    VegetationType* findTypeByIndex(int index);
    const VegetationType* findTypeByIndex(int index) const;

    // 添加一个带默认参数的植被类型；mesh_id 为空时不带网格体。
    int addType(const std::string& name, const std::string& mesh_id = std::string(), bool skeletal = false);
    // 新建地图时的默认草地类型（草丛 + 高草两种内置网格体）。
    int addDefaultType();
    bool removeType(int id);
    std::string makeUniqueName(const std::string& base) const;

    // 圆形笔刷覆盖：paint=false 时移除当前类型的覆盖；返回发生变化的格数。
    int paintWorld(const Terrain& terrain, const Vec3& center, float radius, int type_id, bool erase);
    int paintedCellCount(int type_id) const;

    // 覆盖/参数/位置变化后调用，递增修订号并让实例缓存失效。
    void markDirty();
    bool dirty() const { return dirty_; }
    unsigned long long revision() const { return revision_; }

    // 按需重建确定性实例；地形高度变化也会触发重建。
    void rebuildInstancesIfNeeded(const Terrain& terrain);
    const std::vector<VegetationInstance>& instances() const { return instances_; }
    int instanceCountForType(int type_id) const;

    // 风场/动画时间推进（秒）；暂停或非运行状态不会调用。
    void advance(float dt);
    float elapsedTime() const { return elapsed_time_; }
    void setElapsedTime(float time) { elapsed_time_ = std::max(0.0f, time); }

    // 返回内置植被网格资产（懒加载并缓存在系统内）。
    std::shared_ptr<const MeshAsset> builtinMeshAsset(const std::string& id) const;

    // 参数合法化：去掉非法数值与越界覆盖长度。
    void sanitize();

private:
    int allocateTypeId() const;
    void normalizeType(VegetationType* type);
    void rebuildInstances(const Terrain& terrain);

    int cells_x_ = 0;
    int cells_z_ = 0;
    std::vector<VegetationType> types_;
    std::vector<VegetationInstance> instances_;
    int built_cells_x_ = -1;
    int built_cells_z_ = -1;
    int built_terrain_version_ = -1;
    float built_time_ = 0.0f;
    float elapsed_time_ = 0.0f;
    bool dirty_ = true;
    unsigned long long revision_ = 1;
    mutable std::unordered_map<std::string, std::shared_ptr<const MeshAsset>> builtin_meshes_;
};

}  // namespace core
}  // namespace cec
