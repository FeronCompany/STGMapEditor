#pragma once

#include <functional>
#include <unordered_map>

#include "render/MeshAsset.h"
#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "physics/PhysicsWorld.h"
#include "scene/Actor.h"
#include "scene/Group.h"
#include "scene/StaticMeshComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/RegionMap.h"
#include "render/Rasterizer.h"
#include "render/Lighting.h"
#include "scene/Terrain.h"
#include "scene/TerrainMaterials.h"
#include "scene/TileOwnershipIndex.h"
#include "scene/Vegetation.h"

namespace cec {
namespace core {

// 按光源类型生成默认参数（名称为空、位置为零），编辑器与演示场景共用。
CEC_CORE_API Light defaultLight(LightType type);

// 地图布局快照：地形网格尺寸/原点、地块划分与地块启用状态，供撤销/重做完整恢复地图布局。
struct WorldLayoutState {
    int cells_x = 0;
    int cells_z = 0;
    float cell_size = 1.0f;
    float terrain_origin_x = 0.0f;
    float terrain_origin_z = 0.0f;
    int tile_cells_x = 0;
    int tile_cells_z = 0;
    int tiles_x = 0;
    int tiles_z = 0;
    int tile_origin_x = 0;
    int tile_origin_z = 0;
    float tile_base_origin_x = 0.0f;
    float tile_base_origin_z = 0.0f;
    std::vector<unsigned char> tile_active;
};

inline bool operator==(const WorldLayoutState& a, const WorldLayoutState& b) {
    return a.cells_x == b.cells_x && a.cells_z == b.cells_z && a.cell_size == b.cell_size &&
           a.terrain_origin_x == b.terrain_origin_x && a.terrain_origin_z == b.terrain_origin_z &&
           a.tile_cells_x == b.tile_cells_x && a.tile_cells_z == b.tile_cells_z && a.tiles_x == b.tiles_x &&
           a.tiles_z == b.tiles_z && a.tile_origin_x == b.tile_origin_x && a.tile_origin_z == b.tile_origin_z &&
           a.tile_base_origin_x == b.tile_base_origin_x && a.tile_base_origin_z == b.tile_base_origin_z &&
           a.tile_active == b.tile_active;
}

// The editable document: terrain + administrative regions + placed actors + lighting.
class CEC_CORE_API World {
public:
    World();
    int init(int cells_x, int cells_z, float cell_size);
    int destroy();

    int buildDemoScene(int seed);
    unsigned long long sceneGeneration() const { return scene_generation_; }
    ProbeVolume probes;
    std::string asset_root;  // 由宿主提供的工程目录，不序列化。

    Terrain& terrain() { return terrain_; }
    const Terrain& terrain() const { return terrain_; }
    // 地形底色材质槽（等价于 terrainMaterials().slots()[0]）。
    MaterialSlot& terrainMaterial() { return terrain_materials_.slots()[0]; }
    const MaterialSlot& terrainMaterial() const { return terrain_materials_.slots()[0]; }
    // 地形多材质层：材质槽 + 涂抹权重栅格。
    TerrainMaterialSet& terrainMaterials() { return terrain_materials_; }
    const TerrainMaterialSet& terrainMaterials() const { return terrain_materials_; }
    // 植被系统：植被类型定义、铺设覆盖层、实例缓存与风摆时间。
    VegetationSystem& vegetation() { return vegetation_; }
    const VegetationSystem& vegetation() const { return vegetation_; }
    // 逻辑地块尺寸：一次向某方向扩充所增加的格数（初始等于地图网格尺寸）。
    int tileCellsX() const { return tile_cells_x_; }
    int tileCellsZ() const { return tile_cells_z_; }
    int tilesX() const { return tiles_x_; }
    int tilesZ() const { return tiles_z_; }
    // 当前地图最左/最上地块的稳定坐标；初始地图为 (0, 0)，向左/上扩充会递减，删除左侧/上方地块会递增。
    int tileOriginX() const { return tile_origin_x_; }
    int tileOriginZ() const { return tile_origin_z_; }
    // 按地块向四个方向扩充地图：左/右沿 X 轴负/正方向，上/下沿 Z 轴负/正方向。
    // 地形、材质权重与行政区格网同步扩展，相邻边界连续。
    bool expandMap(int left_tiles, int right_tiles, int top_tiles, int bottom_tiles);
    bool canExpandMap(int left_tiles, int right_tiles, int top_tiles, int bottom_tiles) const;
    WorldLayoutState captureLayoutState() const;
    // 恢复地图布局并重建地形/行政区/材质栅格；Actor、灯光、分组等由快照恢复方另行覆盖。
    bool restoreLayoutState(const WorldLayoutState& layout);
    // 从外圈删除地块（至少保留一行/列地块）；删除后地图仍为连续矩形，保留部分的世界坐标不变。
    // 被删除地块上的行政区会被裁剪，完全位于删除区域内的行政区会被彻底移除。
    bool removeMapTiles(int left_tiles, int right_tiles, int top_tiles, int bottom_tiles);
    // 删除单个任意位置地块：标记为已删除并从渲染/拾取中移除，区域数据会清除该块格子。
    // 删除后地块从地块列表消失，保留的地块坐标与地图矩形范围不变（允许形成空洞）。
    bool deleteMapTile(const TileCoord& tile);
    // 只添加一块与现有地图四邻接的空地块：若目标在现有矩形内则回填空洞，否则仅扩展必要方向的一行/列，
    // 同批新增的其它地块保持为空置状态。这样多地块可以形成任意凹凸形状。
    bool canAddMapTile(const TileCoord& tile) const;
    bool addMapTile(const TileCoord& tile);
    bool tileInRange(const TileCoord& tile) const;
    bool tileIsActive(const TileCoord& tile) const;
    int activeTileCount() const;
    // 查询稳定地块坐标对应的世界空间 XZ 边界。
    bool tileWorldBounds(const TileCoord& tile, float* min_x, float* min_z, float* max_x, float* max_z) const;
    // 按世界位置查询稳定地块坐标；返回该位置是否落在当前地图范围内（坐标即使落在范围外也会写出）。
    bool tileCoordAtWorld(const Vec3& world, TileCoord* out_coord) const;
    // 地块归属索引：登记行政区及未来地标/植被等资源所占用的地块，供地块删除时定位待清理资源。
    TileOwnershipIndex& tileOwnership() { return tile_ownership_; }
    const TileOwnershipIndex& tileOwnership() const { return tile_ownership_; }
    // 按当前行政区格网重建 region 类型的归属登记，保留其它资源类型的登记。
    void refreshTileOwnership();
    // 非行政区资源受影响时的回调：resource 为资源引用，fully_removed 表示其所有地块均已被删除。
    using TileResourceImpactHandler = std::function<void(const TileResourceRef& resource, bool fully_removed)>;
    void setTileResourceImpactHandler(TileResourceImpactHandler handler) {
        tile_resource_impact_handler_ = std::move(handler);
    }

    // 暂停/恢复场景：同步设置 World 与所有 Actor 的暂停状态，并冻结场景动态推进。
    void setPaused(bool paused);
    bool isPaused() const { return paused_; }
    // 简单移动 Actor：speed 单位 m/s，0 表示瞬移；stop_on_obstacle 为 true 时遇到其它 Actor 停下。
    int moveActorSimple(int actor_id, const Vec3& target, float speed, bool stop_on_obstacle);
    // 推进移动中的 Actor 与物理世界；World 暂停时不推进。
    void update(float dt);
    // 仅推进植被风摆时间；编辑器待机预览也调用。
    void advanceVegetation(float dt) { vegetation_.advance(dt); }
    bool isActorMoving(int actor_id) const;
    // 对指定 Actor 施加冲量（内部规范坐标，N·s），使其产生运动并唤醒物理刚体。
    // 返回 0 成功；-1 Actor 不存在；-2 没有物理刚体；-3 非动态刚体或质量无效；-4 冲量参数无效。
    int applyImpulseToActor(int actor_id, const Vec3& impulse);

    // 物理世界：编辑态不步进；Play/Test 会话中随 update() 步进。
    PhysicsWorld& physics() { return physics_; }
    const PhysicsWorld& physics() const { return physics_; }
    // 依据当前场景重建全部物理刚体（场景参数变化、读档、撤销后使用）。
    int rebuildPhysicsFromScene();
    // 把动态刚体变换回写到 Actor。
    void writeBackPhysicsToActors();
    RegionMap& regions() { return region_map_; }
    const RegionMap& regions() const { return region_map_; }

    std::vector<std::shared_ptr<Actor>>& actors() { return actors_; }
    const std::vector<std::shared_ptr<Actor>>& actors() const { return actors_; }
    // 按类型键创建 Actor 的工厂：编辑器注册并按场景类型键构造派生 Actor（如 BaseGeometry / CollisionVolume）。
    using ActorFactory = std::function<std::shared_ptr<Actor>(const std::string& type_key)>;
    void setActorFactory(ActorFactory factory) { actor_factory_ = std::move(factory); }
    // 加入 Actor；id 为空时自动分配，名称为空时使用 Actor 自身的默认名称前缀生成唯一名。
    Actor& addActor(std::shared_ptr<Actor> actor);
    // 底层便捷入口：创建基础图元 Actor（核心演示场景与测试使用；编辑器放置走编辑器域 Actor 子类）。
    Actor& spawnPrimitive(PrimitiveKind kind, const Vec3& position);
    void removeActor(int actor_id);
    Actor* findActor(int actor_id);
    const Actor* findActor(int actor_id) const;
    // 深拷贝全部 Actor，供撤销快照使用。
    std::vector<std::shared_ptr<Actor>> cloneActors() const;

    DirectionalLight& sun() { return sun_; }
    const DirectionalLight& sun() const { return sun_; }
    // 地图是否已布置太阳；未布置时没有太阳光与太阳可见外观。
    bool hasSun() const { return sun_.enabled; }
    SkyEffect& sky() { return sky_; }
    const SkyEffect& sky() const { return sky_; }
    // 地图是否已添加天空效果；未添加时天空全黑且没有云层与太阳外观。
    bool hasSky() const { return sky_.enabled; }
    std::vector<Light>& lights() { return lights_; }
    const std::vector<Light>& lights() const { return lights_; }
    Light& addLight(LightType type, const Vec3& position);
    void removeLight(int index);

    // 对象/行政区共用的分组表；组 ID 从 1 开始，0 表示未分组。
    std::vector<GroupInfo>& groups() { return groups_; }
    const std::vector<GroupInfo>& groups() const { return groups_; }
    int addGroup(const std::string& name = std::string());
    bool removeGroup(int group_id);
    bool renameGroup(int group_id, const std::string& name);
    bool setGroupColor(int group_id, const Vec3& color);
    const GroupInfo* findGroup(int group_id) const;
    GroupInfo* findGroup(int group_id);
    bool setActorGroup(int actor_id, int group_id);
    bool setRegionGroup(int region_id, int group_id);
    // 整体替换组表并重新计算下一个可用组 ID（撤销/重做恢复快照时使用）。
    void replaceGroups(const std::vector<GroupInfo>& groups);

    // Actor/光源重名校验与唯一默认名生成（忽略被重命名对象自身）。
    bool isNameTaken(const std::string& name, int ignore_actor_id, int ignore_light_index) const;
    std::string makeUniqueName(const std::string& base) const;

    const Mesh& primitive(PrimitiveKind kind) const;
    const Mesh& resolveMesh(const StaticMeshComponent& component) const;
    const MeshTopology* resolveTopology(const StaticMeshComponent& component) const;
    bool setMeshAsset(StaticMeshComponent& component, const std::string& relative_path, std::string* error = nullptr);
    bool reloadMeshAsset(const std::string& relative_path, std::string* error = nullptr);
    // 加载/重载工程内骨骼网格体并绑定到组件（保留同资源材质槽）。
    bool setSkeletalMeshAsset(SkeletalMeshComponent& component, const std::string& relative_path,
                              std::string* error = nullptr);
    bool reloadSkeletalMeshAsset(const std::string& relative_path, std::string* error = nullptr);
    // 加载/重载工程内骨骼动作并绑定到组件的动作槽。
    bool setAnimationAsset(SkeletalMeshComponent& component, const std::string& relative_path,
                           std::string* error = nullptr);
    bool reloadAnimationAsset(const std::string& relative_path, std::string* error = nullptr);
    // Actor 的静态网格体组件决定其网格体；没有该组件时返回空网格/退化包围盒。
    Mesh objectMesh(const Actor& actor) const;
    Aabb objectBounds(const Actor& actor) const;

    // Atmosphere derived from the sun direction (used for sky dome and fog tint).
    Vec3 skyZenith() const;
    Vec3 skyHorizon() const;
    Vec3 skyGround() const;
    ShadeEnv makeShadeEnv(const Vec3& eye) const;

    int saveScene(const std::string& path) const;
    static int saveSceneText(const std::string& path, const std::string& text);
    int loadScene(const std::string& path);
    std::string saveSceneToString() const;
    int loadSceneFromString(const std::string& text);

private:
    struct ActorMoveState {
        int actor_id = 0;
        Vec3 target = Vec3(0.0f);
        float speed = 0.0f;
        bool stop_on_obstacle = false;
    };

    Aabb boundsAtPosition(const Actor& actor, const Vec3& position) const;
    bool collidesWithOtherActor(const Actor& actor, const Vec3& position) const;
    // 返回 Actor 包围盒底部相对地形表面的穿透深度（正值表示陷入地表）。
    float terrainPenetrationAt(const Actor& actor, const Vec3& position) const;
    // 场景物理参数签名：变化时重建物理刚体（不含被物理回写的位置与朝向）。
    std::string computePhysicsSignature() const;
    // 通过已注册的工厂按类型键构造 Actor，未注册时回退为普通 Actor。
    std::shared_ptr<Actor> createActorByType(const std::string& type_key) const;
    void syncPhysicsFromScene();

    unsigned long long scene_generation_ = nextRenderId();
    Terrain terrain_;
    TerrainMaterialSet terrain_materials_;
    VegetationSystem vegetation_;
    RegionMap region_map_;
    int tile_cells_x_ = 0;
    int tile_cells_z_ = 0;
    int tiles_x_ = 0;
    int tiles_z_ = 0;
    int tile_origin_x_ = 0;
    int tile_origin_z_ = 0;
    float tile_base_origin_x_ = 0.0f;
    float tile_base_origin_z_ = 0.0f;
    TileOwnershipIndex tile_ownership_;
    std::vector<unsigned char> tile_active_;
    TileResourceImpactHandler tile_resource_impact_handler_;
    bool paused_ = false;
    std::vector<ActorMoveState> movers_;
    std::vector<std::shared_ptr<Actor>> actors_;
    DirectionalLight sun_;
    SkyEffect sky_;
    std::vector<Light> lights_;
    std::vector<GroupInfo> groups_;
    int next_group_id_ = 1;
    Mesh primitives_[static_cast<int>(PrimitiveKind::Count)];
    MeshTopology primitive_topology_[static_cast<int>(PrimitiveKind::Count)];
    std::unordered_map<std::string, std::weak_ptr<const MeshAsset>> mesh_cache_;
    std::unordered_map<std::string, std::weak_ptr<const SkeletalMeshAsset>> skeletal_cache_;
    std::unordered_map<std::string, std::weak_ptr<const SkeletalAnimationAsset>> animation_cache_;
    int next_actor_id_ = 1;
    PhysicsWorld physics_;
    std::string physics_signature_;
    ActorFactory actor_factory_;
};

}  // namespace core
}  // namespace cec
