#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "scene/Actor.h"
#include "scene/StaticMeshComponent.h"
#include "scene/RegionMap.h"
#include "render/Rasterizer.h"
#include "render/Lighting.h"
#include "scene/Terrain.h"

namespace cec {
namespace core {

// 按光源类型生成默认参数（名称为空、位置为零），编辑器与演示场景共用。
CEC_CORE_API Light defaultLight(LightType type);

// The editable document: terrain + administrative regions + placed actors + lighting.
class CEC_CORE_API World {
public:
    int init(int cells_x, int cells_z, float cell_size);
    int destroy();

    int buildDemoScene(int seed);
    unsigned long long sceneGeneration() const { return scene_generation_; }
    ProbeVolume probes;
    std::string asset_root;  // 由宿主提供的工程目录，不序列化。

    Terrain& terrain() { return terrain_; }
    const Terrain& terrain() const { return terrain_; }

    // 暂停/恢复场景：同步设置 World 与所有 Actor 的暂停状态，并冻结场景动态推进。
    void setPaused(bool paused);
    bool isPaused() const { return paused_; }
    // 简单移动 Actor：speed 单位 m/s，0 表示瞬移；stop_on_obstacle 为 true 时遇到其它 Actor 停下。
    int moveActorSimple(int actor_id, const Vec3& target, float speed, bool stop_on_obstacle);
    // 推进移动中的 Actor；World 暂停时不推进。
    void update(float dt);
    bool isActorMoving(int actor_id) const;
    RegionMap& regions() { return region_map_; }
    const RegionMap& regions() const { return region_map_; }

    std::vector<std::shared_ptr<Actor>>& actors() { return actors_; }
    const std::vector<std::shared_ptr<Actor>>& actors() const { return actors_; }
    // 加入 Actor；id 为空时自动分配，名称为空时按网格体生成唯一名。
    Actor& addActor(std::shared_ptr<Actor> actor);
    // 放置基础物体：自动创建 Actor 并添加静态网格体组件，组件网格体为该基础物体。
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

    // Actor/光源重名校验与唯一默认名生成（忽略被重命名对象自身）。
    bool isNameTaken(const std::string& name, int ignore_actor_id, int ignore_light_index) const;
    std::string makeUniqueName(const std::string& base) const;

    const Mesh& primitive(PrimitiveKind kind) const;
    // Actor 的静态网格体组件决定其网格体；没有该组件时返回空网格/退化包围盒。
    Mesh objectMesh(const Actor& actor) const;
    Aabb objectBounds(const Actor& actor) const;

    // Atmosphere derived from the sun direction (used for sky dome and fog tint).
    Vec3 skyZenith() const;
    Vec3 skyHorizon() const;
    Vec3 skyGround() const;
    ShadeEnv makeShadeEnv(const Vec3& eye) const;

    int saveScene(const std::string& path) const;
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

    unsigned long long scene_generation_ = nextRenderId();
    Terrain terrain_;
    RegionMap region_map_;
    bool paused_ = false;
    std::vector<ActorMoveState> movers_;
    std::vector<std::shared_ptr<Actor>> actors_;
    DirectionalLight sun_;
    SkyEffect sky_;
    std::vector<Light> lights_;
    Mesh primitives_[static_cast<int>(PrimitiveKind::Count)];
    int next_actor_id_ = 1;
};

}  // namespace core
}  // namespace cec
