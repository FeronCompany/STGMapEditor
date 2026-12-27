#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Export.h"
#include "scene/Actor.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace core {

// 类来源：内核 C++ 类、编辑器 C++ 类、工程 C++ 子类、PD Script 类、完全自定义类。
enum class ActorClassSource { EngineCpp = 0, EditorCpp, ProjectCpp, PdScript, Custom };

struct CEC_CORE_API ActorClassInfo {
    std::string type_key;
    std::string display_name;
    ActorClassSource source = ActorClassSource::Custom;
    std::string base_type_key;
    std::string source_path;
    bool editor_read_only = false;  // 编辑器类视图/类编辑器中是否只读（脚本继承 C++ 时为 true）
};

using ActorClassFactory = std::function<std::shared_ptr<Actor>()>;

// 可被项目与编辑器继承的内置几何体 Actor：根组件为静态网格体，碰撞体作为其子组件。
class CEC_CORE_API BaseGeometry : public Actor {
public:
    BaseGeometry() = default;
    BaseGeometry(PrimitiveKind kind, const Vec3& position);

    const char* typeKey() const override { return "base_geometry"; }
    const char* defaultNamePrefix() const override;
    std::shared_ptr<Actor> clone() const override;

    PrimitiveKind primitiveKind() const;
};

// 内置碰撞体积 Actor（空气墙）：根组件为碰撞体组件。
class CEC_CORE_API CollisionVolume : public Actor {
public:
    CollisionVolume() = default;
    explicit CollisionVolume(const Vec3& position);

    const char* typeKey() const override { return "collision_volume"; }
    const char* defaultNamePrefix() const override { return "CollisionVolume"; }
    std::shared_ptr<Actor> clone() const override;
};

// 内置相机 Actor：仅包含摄像头组件，可作为主视口的目标相机。
class CEC_CORE_API CameraActor : public Actor {
public:
    CameraActor();
    explicit CameraActor(const Vec3& position);

    const char* typeKey() const override { return "camera_actor"; }
    const char* defaultNamePrefix() const override { return "Camera"; }
    std::shared_ptr<Actor> clone() const override;
};

// 内置音源 Actor：根组件为音源组件，放置到场景后由脚本控制单次/循环播放。
class CEC_CORE_API AudioSource : public Actor {
public:
    AudioSource();
    explicit AudioSource(const Vec3& position);

    const char* typeKey() const override { return "audio_source"; }
    const char* defaultNamePrefix() const override { return "AudioSource"; }
    std::shared_ptr<Actor> clone() const override;
};

// 内置主角 Actor：立方体模型 + 摄像头组件；游玩模式由输入控制器驱动。
class CEC_CORE_API PlayerActor : public Actor {
public:
    PlayerActor();
    explicit PlayerActor(const Vec3& position);

    const char* typeKey() const override { return "player_actor"; }
    const char* defaultNamePrefix() const override { return "Player"; }
    std::shared_ptr<Actor> clone() const override;
};

// 登记或更新一个 Actor 类描述；factory 用于构造该类的默认实例（可为空）。
CEC_CORE_API void registerActorClass(const ActorClassInfo& info, ActorClassFactory factory = ActorClassFactory());
// 登记工程 C++ 子类（source = ProjectCpp）。
CEC_CORE_API void registerProjectActorClass(const std::string& type_key, const std::string& display_name,
                                            const std::string& base_type_key,
                                            ActorClassFactory factory = ActorClassFactory());
// 登记 PD Script 类（source = PdScript），用于类视图与放置工厂。
CEC_CORE_API void registerScriptActorClass(const std::string& type_key, const std::string& display_name,
                                           const std::string& base_type_key,
                                           const std::string& source_path = std::string(),
                                           ActorClassFactory factory = ActorClassFactory(),
                                           bool editor_read_only = false);
// 登记内核与编辑器内置 C++ Actor 类（幂等）。
CEC_CORE_API void ensureBuiltinActorClasses();
// 按类型键查找已登记的类描述；未登记返回空。
CEC_CORE_API const ActorClassInfo* findActorClass(const std::string& type_key);
// 创建指定类型的默认实例；类型未登记或未提供工厂时返回空。
CEC_CORE_API std::shared_ptr<Actor> createDefaultActorForClass(const std::string& type_key);
// 类型键是否为内核或编辑器定义的 C++ 类。
CEC_CORE_API bool isBuiltinActorClass(const std::string& type_key);
// 返回当前已登记的全部类描述（供类视图/创建窗口枚举）。
CEC_CORE_API std::vector<ActorClassInfo> listActorClasses();
// 清理某一来源的类（例如卸载项目模块/重载脚本时移除 ProjectCpp / PdScript 条目）。
CEC_CORE_API void removeActorClassesBySource(ActorClassSource source);

}  // namespace core
}  // namespace cec
