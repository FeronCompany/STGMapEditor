#pragma once

#include <string>
#include <vector>

#include "cec/core/Export.h"
#include "cec/core/scene/RegionMap.h"
#include "cec/core/render/Rasterizer.h"
#include "cec/core/scene/Terrain.h"

namespace cec {
namespace core {

enum class PrimitiveKind { Cube = 0, Sphere, Cylinder, Cone, Pyramid, Torus, Count };

CEC_CORE_API int primitiveKindCount();
CEC_CORE_API const char* primitiveKindName(PrimitiveKind kind);
CEC_CORE_API const char* primitiveKindKey(PrimitiveKind kind);
CEC_CORE_API PrimitiveKind primitiveKindFromKey(const std::string& key);
// 按光源类型生成默认参数（名称为空、位置为零），编辑器与演示场景共用。
CEC_CORE_API Light defaultLight(LightType type);

struct SceneObject {
    int id = 0;
    std::string name;
    PrimitiveKind kind = PrimitiveKind::Cube;
    Vec3 position = Vec3(0.0f);
    Vec3 rotation = Vec3(0.0f);  // 欧拉角（弧度，XYZ）
    Vec3 scale = Vec3(1.0f);
    Vec3 color = Vec3(0.85f, 0.85f, 0.88f);
};

// The editable document: terrain + administrative regions + placed primitives + lighting.
class CEC_CORE_API World {
public:
    int init(int cells_x, int cells_z, float cell_size);
    int destroy();

    int buildDemoScene(int seed);

    Terrain& terrain() { return terrain_; }
    const Terrain& terrain() const { return terrain_; }
    RegionMap& regions() { return region_map_; }
    const RegionMap& regions() const { return region_map_; }

    std::vector<SceneObject>& objects() { return objects_; }
    const std::vector<SceneObject>& objects() const { return objects_; }
    SceneObject& addObject(PrimitiveKind kind, const Vec3& position);
    void removeObject(int object_id);
    SceneObject* findObject(int object_id);
    const SceneObject* findObject(int object_id) const;

    DirectionalLight& sun() { return sun_; }
    const DirectionalLight& sun() const { return sun_; }
    std::vector<Light>& lights() { return lights_; }
    const std::vector<Light>& lights() const { return lights_; }
    Light& addLight(LightType type, const Vec3& position);
    void removeLight(int index);

    // 物体/光源重名校验与唯一默认名生成（忽略被重命名对象自身）。
    bool isNameTaken(const std::string& name, int ignore_object_id, int ignore_light_index) const;
    std::string makeUniqueName(const std::string& base) const;

    const Mesh& primitive(PrimitiveKind kind) const;
    Mesh objectMesh(const SceneObject& object) const;
    Aabb objectBounds(const SceneObject& object) const;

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
    Terrain terrain_;
    RegionMap region_map_;
    std::vector<SceneObject> objects_;
    DirectionalLight sun_;
    std::vector<Light> lights_;
    Mesh primitives_[static_cast<int>(PrimitiveKind::Count)];
    int next_object_id_ = 1;
};

}  // namespace core
}  // namespace cec
