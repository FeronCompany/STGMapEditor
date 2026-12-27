#include "scene/ActorClasses.h"

#include <map>
#include <utility>
#include <vector>

#include "scene/ColliderComponent.h"
#include "scene/CameraComponent.h"
#include "scene/SoundSourceComponent.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace core {

namespace detail_actorclasses {

struct ClassEntry {
    ActorClassInfo info;
    ActorClassFactory factory;
};

std::map<std::string, ClassEntry> makeBuiltinClasses() {
    std::map<std::string, ClassEntry> table;
    ClassEntry actor_entry;
    actor_entry.info = ActorClassInfo{"actor", "Actor", ActorClassSource::EngineCpp, "", ""};
    actor_entry.factory = []() { return std::make_shared<Actor>(); };
    table[actor_entry.info.type_key] = actor_entry;

    ClassEntry geometry_entry;
    geometry_entry.info = ActorClassInfo{"base_geometry", "BaseGeometry", ActorClassSource::EditorCpp, "actor", ""};
    geometry_entry.factory = []() { return std::make_shared<BaseGeometry>(); };
    table[geometry_entry.info.type_key] = geometry_entry;

    ClassEntry volume_entry;
    volume_entry.info = ActorClassInfo{"collision_volume", "CollisionVolume", ActorClassSource::EditorCpp, "actor", ""};
    volume_entry.factory = []() { return std::make_shared<CollisionVolume>(); };
    table[volume_entry.info.type_key] = volume_entry;

    ClassEntry camera_entry;
    camera_entry.info = ActorClassInfo{"camera_actor", "CameraActor", ActorClassSource::EditorCpp, "actor", ""};
    camera_entry.factory = []() { return std::make_shared<CameraActor>(); };
    table[camera_entry.info.type_key] = camera_entry;

    ClassEntry audio_entry;
    audio_entry.info = ActorClassInfo{"audio_source", "AudioSource", ActorClassSource::EditorCpp, "actor", ""};
    audio_entry.factory = []() { return std::make_shared<AudioSource>(); };
    table[audio_entry.info.type_key] = audio_entry;

    ClassEntry player_entry;
    player_entry.info = ActorClassInfo{"player_actor", "PlayerActor", ActorClassSource::EditorCpp, "actor", ""};
    player_entry.factory = []() { return std::make_shared<PlayerActor>(); };
    table[player_entry.info.type_key] = player_entry;
    return table;
}

std::map<std::string, ClassEntry>& classTable() {
    static std::map<std::string, ClassEntry> table = makeBuiltinClasses();
    return table;
}

}  // namespace detail_actorclasses
using namespace detail_actorclasses;

BaseGeometry::BaseGeometry(PrimitiveKind kind, const Vec3& position) {
    setPosition(position);
    setColor(Vec3(0.80f, 0.80f, 0.84f));
    physics().enabled = true;
    physics().motion = ActorMotionType::Static;
    Component* mesh_component = addComponent(std::make_shared<StaticMeshComponent>(kind));
    addChildComponent(mesh_component, std::make_shared<ColliderComponent>());
}

const char* BaseGeometry::defaultNamePrefix() const {
    const Component* root = rootComponent();
    if (const auto* mesh = dynamic_cast<const StaticMeshComponent*>(root)) {
        return primitiveKindName(mesh->mesh());
    }
    if (root && dynamic_cast<const ColliderComponent*>(root) != nullptr) return "CollisionVolume";
    return "BaseGeometry";
}

std::shared_ptr<Actor> BaseGeometry::clone() const {
    auto copy = std::make_shared<BaseGeometry>();
    copyBaseInto(*copy);
    return copy;
}

PrimitiveKind BaseGeometry::primitiveKind() const {
    const auto* mesh = getComponent<StaticMeshComponent>();
    return mesh ? mesh->mesh() : PrimitiveKind::Cube;
}

CollisionVolume::CollisionVolume(const Vec3& position) {
    setPosition(position);
    setColor(Vec3(0.25f, 0.80f, 0.90f));
    physics().enabled = true;
    physics().motion = ActorMotionType::Static;
    auto collider = std::make_shared<ColliderComponent>();
    collider->setSourcePrimitive(PrimitiveKind::Cube);
    addComponent(collider);
}

std::shared_ptr<Actor> CollisionVolume::clone() const {
    auto copy = std::make_shared<CollisionVolume>();
    copyBaseInto(*copy);
    return copy;
}

CameraActor::CameraActor() : CameraActor(Vec3(0.0f)) {}

CameraActor::CameraActor(const Vec3& position) {
    setPosition(position);
    setColor(Vec3(0.36f, 0.72f, 0.96f));
    physics().enabled = false;
    auto camera = std::make_shared<CameraComponent>();
    camera->setName("camera");
    addComponent(camera);
}

std::shared_ptr<Actor> CameraActor::clone() const {
    auto copy = std::make_shared<CameraActor>();
    copyBaseInto(*copy);
    return copy;
}

AudioSource::AudioSource() : AudioSource(Vec3(0.0f)) {}

AudioSource::AudioSource(const Vec3& position) {
    setPosition(position);
    setColor(Vec3(0.95f, 0.78f, 0.25f));
    physics().enabled = false;
    addComponent(std::make_shared<SoundSourceComponent>());
}

std::shared_ptr<Actor> AudioSource::clone() const {
    auto copy = std::make_shared<AudioSource>();
    copyBaseInto(*copy);
    return copy;
}

PlayerActor::PlayerActor() : PlayerActor(Vec3(0.0f)) {}

PlayerActor::PlayerActor(const Vec3& position) {
    setPosition(position);
    setColor(Vec3(0.30f, 0.68f, 0.95f));
    physics().enabled = false;
    auto body = std::make_shared<StaticMeshComponent>(PrimitiveKind::Cube);
    body->setName("body");
    body->setLocalScale(Vec3(0.6f, 1.8f, 0.6f));
    addComponent(body);
    auto camera = std::make_shared<CameraComponent>();
    camera->setName("camera");
    camera->setLocalOffset(Vec3(0.0f, 0.7f, 0.35f));
    addComponent(camera);
}

std::shared_ptr<Actor> PlayerActor::clone() const {
    auto copy = std::make_shared<PlayerActor>();
    copyBaseInto(*copy);
    return copy;
}

void ensureBuiltinActorClasses() { (void)classTable(); }

void registerActorClass(const ActorClassInfo& info, ActorClassFactory factory) {
    if (info.type_key.empty()) return;
    ClassEntry& entry = classTable()[info.type_key];
    entry.info = info;
    entry.factory = std::move(factory);
    if (entry.info.display_name.empty()) entry.info.display_name = entry.info.type_key;
}

void registerProjectActorClass(const std::string& type_key, const std::string& display_name,
                               const std::string& base_type_key, ActorClassFactory factory) {
    ActorClassInfo info;
    info.type_key = type_key;
    info.display_name = display_name.empty() ? type_key : display_name;
    info.source = ActorClassSource::ProjectCpp;
    info.base_type_key = base_type_key;
    registerActorClass(info, std::move(factory));
}

void registerScriptActorClass(const std::string& type_key, const std::string& display_name,
                              const std::string& base_type_key, const std::string& source_path,
                              ActorClassFactory factory, bool editor_read_only) {
    ActorClassInfo info;
    info.type_key = type_key;
    info.display_name = display_name.empty() ? type_key : display_name;
    info.source = ActorClassSource::PdScript;
    info.base_type_key = base_type_key;
    info.source_path = source_path;
    info.editor_read_only = editor_read_only;
    registerActorClass(info, std::move(factory));
}

const ActorClassInfo* findActorClass(const std::string& type_key) {
    std::map<std::string, ClassEntry>& table = classTable();
    const auto it = table.find(type_key);
    if (it == table.end()) return nullptr;
    return &it->second.info;
}

std::shared_ptr<Actor> createDefaultActorForClass(const std::string& type_key) {
    std::map<std::string, ClassEntry>& table = classTable();
    const auto it = table.find(type_key);
    if (it == table.end() || !it->second.factory) return nullptr;
    return it->second.factory();
}

bool isBuiltinActorClass(const std::string& type_key) {
    const ActorClassInfo* info = findActorClass(type_key);
    if (!info) return false;
    return info->source == ActorClassSource::EngineCpp || info->source == ActorClassSource::EditorCpp;
}

std::vector<ActorClassInfo> listActorClasses() {
    std::vector<ActorClassInfo> result;
    for (const auto& pair : classTable()) result.push_back(pair.second.info);
    return result;
}

void removeActorClassesBySource(ActorClassSource source) {
    std::map<std::string, ClassEntry>& table = classTable();
    for (auto it = table.begin(); it != table.end();) {
        if (it->second.info.source == source) {
            it = table.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace core
}  // namespace cec
