#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "audio/AudioAsset.h"
#include "project/ProjectModuleApi.h"
#include "render/GlbReader.h"
#include "render/FbxReader.h"
#include "render/Camera.h"
#include "render/Material.h"
#include "render/MaterialLibrary.h"
#include "render/MeshAsset.h"
#include "render/ProceduralObject.h"
#include "render/SkeletalAnimationAsset.h"
#include "render/SkeletalMeshAsset.h"
#include "render/StaticMeshAsset.h"
#include "render/TextureAsset.h"
#include "scene/Actor.h"
#include "scene/ActorClasses.h"
#include "scene/CameraComponent.h"
#include "scene/Project.h"
#include "scene/SoundSourceComponent.h"
#include "scene/StaticMeshComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/World.h"
#include "script/ScriptInterpreter.h"

namespace test_asset_format {

int g_checks = 0;
int g_failures = 0;

void expect(bool condition, const char* message) {
    ++g_checks;
    if (condition) return;
    ++g_failures;
    std::printf("FAIL: %s\n", message);
}

void writeU32(std::vector<unsigned char>* out, std::uint32_t value) {
    out->push_back(static_cast<unsigned char>(value & 0xFFu));
    out->push_back(static_cast<unsigned char>((value >> 8) & 0xFFu));
    out->push_back(static_cast<unsigned char>((value >> 16) & 0xFFu));
    out->push_back(static_cast<unsigned char>((value >> 24) & 0xFFu));
}

void writeU16(std::vector<unsigned char>* out, std::uint16_t value) {
    out->push_back(static_cast<unsigned char>(value & 0xFFu));
    out->push_back(static_cast<unsigned char>((value >> 8) & 0xFFu));
}

void appendBytes(std::vector<unsigned char>* out, const void* data, size_t bytes) {
    const auto* begin = static_cast<const unsigned char*>(data);
    out->insert(out->end(), begin, begin + bytes);
}

void writeWav16(const std::filesystem::path& path, int channels, int sample_rate,
                const std::vector<std::int16_t>& samples) {
    const std::uint32_t data_bytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    std::vector<unsigned char> bytes;
    appendBytes(&bytes, "RIFF", 4);
    writeU32(&bytes, 36 + data_bytes);
    appendBytes(&bytes, "WAVE", 4);
    appendBytes(&bytes, "fmt ", 4);
    writeU32(&bytes, 16);
    writeU16(&bytes, 1);
    writeU16(&bytes, static_cast<std::uint16_t>(channels));
    writeU32(&bytes, static_cast<std::uint32_t>(sample_rate));
    writeU32(&bytes, static_cast<std::uint32_t>(sample_rate * channels * 2));
    writeU16(&bytes, static_cast<std::uint16_t>(channels * 2));
    writeU16(&bytes, 16);
    appendBytes(&bytes, "data", 4);
    writeU32(&bytes, data_bytes);
    appendBytes(&bytes, samples.data(), data_bytes);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void writeMuLawWav(const std::filesystem::path& path) {
    const unsigned char samples[] = {0xFF, 0x7F, 0x80, 0x00, 0xAA, 0x55, 0xC3, 0x3C};
    std::vector<unsigned char> bytes;
    appendBytes(&bytes, "RIFF", 4);
    writeU32(&bytes, 36 + sizeof(samples));
    appendBytes(&bytes, "WAVE", 4);
    appendBytes(&bytes, "fmt ", 4);
    writeU32(&bytes, 16);
    writeU16(&bytes, 7);
    writeU16(&bytes, 1);
    writeU32(&bytes, 8000);
    writeU32(&bytes, 8000);
    writeU16(&bytes, 1);
    writeU16(&bytes, 8);
    appendBytes(&bytes, "data", 4);
    writeU32(&bytes, static_cast<std::uint32_t>(sizeof(samples)));
    appendBytes(&bytes, samples, sizeof(samples));
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void writeTriangleGlb(const std::filesystem::path& path) {
    const float points[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    const std::uint32_t indices[] = {0, 1, 2};
    std::string json =
        R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],)"
        R"("buffers":[{"byteLength":48}],)"
        R"("bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":12}],)"
        R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},)"
        R"({"bufferView":1,"componentType":5125,"count":3,"type":"SCALAR"}],)"
        R"("meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}]})";
    while (json.size() % 4) json.push_back(' ');
    const std::uint32_t json_size = static_cast<std::uint32_t>(json.size());
    const std::uint32_t header[] = {0x46546c67, 2, 28 + json_size + 48, json_size, 0x4e4f534a};
    const std::uint32_t chunk[] = {48, 0x004e4942};
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    out.write(json.data(), static_cast<std::streamsize>(json.size()));
    out.write(reinterpret_cast<const char*>(chunk), sizeof(chunk));
    out.write(reinterpret_cast<const char*>(points), sizeof(points));
    out.write(reinterpret_cast<const char*>(indices), sizeof(indices));
}

void testMeshAssetRoundTrip(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    cec::core::MeshAsset input;
    input.mesh = cec::core::MeshBuilder::cube();
    input.has_uv = true;
    cec::core::MaterialSlot slot;
    slot.material_id = "builtin:mesh_pbr";
    slot.setParam("metallic", cec::core::Vec4(0.5f, 0.0f, 0.0f, 0.0f));
    slot.setTexture("color_map", "glb:image/0");
    input.materials.push_back(slot);
    input.slot_ids.push_back("mat0");
    input.images.push_back({1, 2, 3, 4, 5});
    const auto path = (dir / "roundtrip.pdmesh").u8string();
    std::string error;
    expect(cec::core::saveStaticMeshAsset(path, input, &error), "save pdmesh");
    cec::core::StaticMeshAssetHeader header;
    expect(cec::core::readStaticMeshAssetHeader(path, &header, &error), "read pdmesh header");
    expect(header.has_uv && header.vertex_count == input.mesh.vertices.size() &&
               header.index_count == input.mesh.indices.size() && header.material_count == 1 &&
               header.slot_count == 1 && header.image_count == 1,
           "pdmesh header counts");
    cec::core::MeshAsset loaded;
    expect(cec::core::loadStaticMeshAsset(path, &loaded, &error), "load pdmesh");
    expect(loaded.mesh.vertices.size() == input.mesh.vertices.size() &&
               loaded.mesh.indices.size() == input.mesh.indices.size() && loaded.has_uv,
           "pdmesh geometry round trip");
    expect(loaded.slot_ids.size() == 1 && loaded.slot_ids[0] == "mat0" && loaded.materials.size() == 1 &&
               loaded.materials[0].material_id == slot.material_id && loaded.materials[0].params.size() == 1 &&
               loaded.materials[0].textures.size() == 1 &&
               loaded.materials[0].textures[0].path == "glb:image/0",
           "pdmesh material round trip");
    expect(loaded.images.size() == 1 && loaded.images[0] == input.images[0], "pdmesh embedded image round trip");
    const auto prepared = cec::core::makeMeshAsset(loaded, &error);
    expect(prepared != nullptr && !prepared->parts.empty() && prepared->bounds.valid(),
           "pdmesh data passes mesh validation");

    cec::core::World world;
    expect(world.init(8, 8, 1) == 0, "world init for pdmesh");
    world.asset_root = dir.u8string();
    auto& actor = world.spawnPrimitive(cec::core::PrimitiveKind::Cube, cec::core::Vec3());
    auto* component = actor.getComponent<cec::core::StaticMeshComponent>();
    expect(component != nullptr, "world component for pdmesh");
    if (component) {
        expect(world.setMeshAsset(*component, "roundtrip.pdmesh", &error), "world load pdmesh");
        expect(component->meshAsset() != nullptr && component->meshAssetId() == "roundtrip.pdmesh",
               "world adopts pdmesh asset");
        expect(component->meshAsset() && component->meshAsset()->mesh.vertices.size() == input.mesh.vertices.size(),
               "world pdmesh vertex count");
    }
}

void testGlbImportConversion(const std::filesystem::path& dir) {
    const auto glb = dir / "triangle.glb";
    writeTriangleGlb(glb);
    cec::core::MeshAsset source;
    std::string error;
    expect(cec::core::readStaticGlb(glb.u8string(), &source, &error), "read source glb");
    const auto pdmesh = (dir / "triangle.pdmesh").u8string();
    expect(cec::core::saveStaticMeshAsset(pdmesh, source, &error), "convert glb to pdmesh");
    cec::core::MeshAsset loaded;
    expect(cec::core::loadStaticMeshAsset(pdmesh, &loaded, &error), "load converted pdmesh");
    const auto prepared = cec::core::makeMeshAsset(loaded, &error);
    expect(prepared != nullptr && prepared->mesh.vertices.size() == 3 && prepared->mesh.indices.size() == 3 &&
               prepared->parts.size() == 1 && prepared->materials.size() == 1,
           "glb to pdmesh conversion keeps geometry and default material");
}

void testAudioFormat(const std::filesystem::path& dir) {
    const std::vector<std::int16_t> samples = {0, 1000, -1000, 32767, 1234, -2345};
    const auto wav = dir / "tone.wav";
    writeWav16(wav, 2, 8000, samples);
    expect(cec::core::isSupportedAudioFile("tone.wav"), "wav accepted extension");
    expect(cec::core::isSupportedAudioFile("tone.mp3") && cec::core::isSupportedAudioFile("tone.ogg") &&
               cec::core::isSupportedAudioFile("tone.flac") && cec::core::isSupportedAudioFile("tone.m4a") &&
               cec::core::isSupportedAudioFile("tone.wma"),
           "multiple audio formats accepted");
    expect(!cec::core::isSupportedAudioFile("tone.txt"), "non audio extension rejected");
    cec::core::AudioAssetData decoded;
    std::string error;
    expect(cec::core::decodeAudioFile(wav.u8string(), &decoded, &error), "decode wav");
    expect(decoded.channels == 2 && decoded.sample_rate == 8000 && decoded.bits_per_sample == 16 &&
               decoded.samples == samples && decoded.frameCount() == 3,
           "wav decodes to unified pcm16");
    const auto pdaudio = (dir / "tone.pdaudio").u8string();
    const auto before = cec::core::audioAssetRevision();
    expect(cec::core::saveAudioAsset(pdaudio, decoded, &error), "save pdaudio");
    expect(cec::core::audioAssetRevision() > before, "saving pdaudio bumps revision");
    cec::core::AudioAssetHeader header;
    expect(cec::core::readAudioAssetHeader(pdaudio, &header, &error), "read pdaudio header");
    expect(header.channels == 2 && header.sample_rate == 8000 && header.bits_per_sample == 16 &&
               header.frame_count == 3 && header.data_bytes == samples.size() * sizeof(std::int16_t),
           "pdaudio header values");
    cec::core::AudioAssetData loaded;
    expect(cec::core::loadAudioAsset(pdaudio, &loaded, &error), "load pdaudio");
    expect(loaded.channels == decoded.channels && loaded.sample_rate == decoded.sample_rate &&
               loaded.bits_per_sample == 16 && loaded.samples == decoded.samples,
           "pdaudio pcm round trip");
    const auto edited_pdaudio = (dir / "tone_edited.pdaudio").u8string();
    cec::core::AudioEditInfo edit;
    edit.has_edit = true;
    edit.start_frame = 1;
    edit.end_frame = 3;
    expect(cec::core::saveAudioAssetWithEdit(edited_pdaudio, decoded, edit, &error), "save edited pdaudio");
    cec::core::AudioAssetHeader edited_header;
    expect(cec::core::readAudioAssetHeader(edited_pdaudio, &edited_header, &error) &&
               edited_header.frame_count == 2 && edited_header.data_bytes == 8 &&
               edited_header.source_frame_count == 3 && edited_header.source_data_bytes == 12 &&
               edited_header.edited,
           "edited pdaudio header reports playback and source sizes");
    cec::core::AudioAssetData edited_loaded;
    expect(cec::core::loadAudioAsset(edited_pdaudio, &edited_loaded, &error) && edited_loaded.frameCount() == 2 &&
               edited_loaded.samples ==
                   std::vector<std::int16_t>(decoded.samples.begin() + 2, decoded.samples.end()),
           "edited pdaudio loads only the playable range");
    cec::core::AudioAssetData edited_source;
    cec::core::AudioEditInfo loaded_edit;
    expect(cec::core::loadAudioAssetSource(edited_pdaudio, &edited_source, &loaded_edit, &error) &&
               edited_source.samples == decoded.samples && loaded_edit.has_edit &&
               loaded_edit.start_frame == 1 && loaded_edit.end_frame == 3,
           "edited pdaudio keeps the full source and edit parameters in one file");

    const auto mulaw = dir / "mulaw.wav";
    writeMuLawWav(mulaw);
    cec::core::AudioAssetData machine_decoded;
    const bool mulaw_ok = cec::core::decodeAudioFile(mulaw.u8string(), &machine_decoded, &error);
    if (!mulaw_ok) std::printf("INFO: system codec decode error: %s\n", error.c_str());
    expect(mulaw_ok, "compressed audio decodes through system codec");
    expect(machine_decoded.channels == 1 && machine_decoded.sample_rate == 8000 && machine_decoded.bits_per_sample == 16 &&
               machine_decoded.frameCount() == 8,
           "system decoded audio is normalized to pcm16");
}

void testSoundSource(const std::filesystem::path& dir) {
    const std::string builtin_reference = cec::core::makeBuiltinAudioReference("Alarm01.wav");
    expect(cec::core::isBuiltinAudioReference(builtin_reference) &&
               cec::core::builtinAudioFileName(builtin_reference) == "Alarm01.wav",
           "builtin audio reference helpers");
    expect(!cec::core::isBuiltinAudioReference("data/audio/tone.pdaudio"),
           "project audio path is not a builtin reference");
    cec::core::World world;
    expect(world.init(8, 8, 1) == 0, "world init for sound source");
    world.asset_root = dir.u8string();
    auto actor = std::make_shared<cec::core::AudioSource>(cec::core::Vec3(0.0f));
    actor->setName("sound");
    auto& placed = world.addActor(actor);
    auto* sound = placed.getComponent<cec::core::SoundSourceComponent>();
    expect(sound != nullptr, "audio source actor owns sound component");
    if (!sound) return;
    sound->setAudioAsset("data/audio/tone.pdaudio");
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Range);
    sound->setVolume(0.5f);
    sound->setMinDistance(5.0f);
    sound->setMaxDistance(10.0f);
    sound->setAttenuationExponent(2.0f);
    sound->setPitch(1.5f);
    sound->setStartOffset(0.25f);
    sound->setStartDelay(0.1f);
    sound->setAutoPlay(true);
    sound->setLoop(false);
    expect(std::fabs(sound->effectiveGain(cec::core::Vec3(0.0f)) - 0.5f) < 1e-4f,
           "range sound full volume inside min distance");
    expect(std::fabs(sound->effectiveGain(cec::core::Vec3(7.5f, 0.0f, 0.0f)) - 0.125f) < 1e-4f,
           "range sound attenuates by distance");
    expect(sound->effectiveGain(cec::core::Vec3(20.0f, 0.0f, 0.0f)) == 0.0f,
           "range sound silent beyond max distance");
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Global);
    expect(std::fabs(sound->effectiveGain(cec::core::Vec3(20.0f, 0.0f, 0.0f)) - 0.5f) < 1e-4f,
           "global sound uses uniform volume");
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Range);
    actor->setPosition(cec::core::Vec3(0.0f, 0.0f, 5.0f));
    float left_gain = 0.0f;
    float right_gain = 0.0f;
    const cec::core::Vec3 listener_right(1.0f, 0.0f, 0.0f);
    sound->stereoGains(cec::core::Vec3(0.0f), listener_right, &left_gain, &right_gain);
    expect(std::fabs(left_gain - 1.0f) < 1e-4f && std::fabs(right_gain - 1.0f) < 1e-4f,
           "range sound ahead keeps both ears at original volume");
    actor->setPosition(cec::core::Vec3(5.0f, 0.0f, 0.0f));
    sound->stereoGains(cec::core::Vec3(0.0f), listener_right, &left_gain, &right_gain);
    expect(left_gain < 1e-4f && std::fabs(right_gain - 1.0f) < 1e-4f,
           "range sound on the right fades the left ear");
    actor->setPosition(cec::core::Vec3(-5.0f, 0.0f, 0.0f));
    sound->stereoGains(cec::core::Vec3(0.0f), listener_right, &left_gain, &right_gain);
    expect(std::fabs(left_gain - 1.0f) < 1e-4f && right_gain < 1e-4f,
           "range sound on the left fades the right ear");
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Global);
    actor->setPosition(cec::core::Vec3(5.0f, 0.0f, 0.0f));
    sound->stereoGains(cec::core::Vec3(0.0f), listener_right, &left_gain, &right_gain);
    expect(std::fabs(left_gain - 1.0f) < 1e-4f && std::fabs(right_gain - 1.0f) < 1e-4f,
           "global sound ignores stereo panning");
    actor->setPosition(cec::core::Vec3(0.0f));
    sound->setPlaybackMode(cec::core::SoundPlaybackMode::Range);
    std::shared_ptr<cec::core::Actor> sound_copy = actor->clone();
    auto* copied_sound =
        sound_copy ? sound_copy->getComponent<cec::core::SoundSourceComponent>() : nullptr;
    expect(copied_sound && copied_sound->autoPlay() && !copied_sound->loop(),
           "sound clone preserves auto-play and loop");

    const std::string scene = world.saveSceneToString();
    expect(scene.find("sound_source") != std::string::npos, "scene serializes sound component");
    cec::core::World loaded;
    expect(loaded.init(8, 8, 1) == 0, "world init for sound reload");
    loaded.asset_root = dir.u8string();
    loaded.setActorFactory([](const std::string& type_key) {
        cec::core::ensureBuiltinActorClasses();
        return cec::core::createDefaultActorForClass(type_key);
    });
    expect(loaded.loadSceneFromString(scene) == 0 && loaded.actors().size() == 1, "sound scene reload");
    auto* reloaded = loaded.actors().empty() ? nullptr : loaded.actors()[0]->getComponent<cec::core::SoundSourceComponent>();
    expect(reloaded != nullptr && reloaded->audioAsset() == "data/audio/tone.pdaudio" &&
               reloaded->playbackMode() == cec::core::SoundPlaybackMode::Range &&
               std::fabs(reloaded->volume() - 0.5f) < 1e-4f && std::fabs(reloaded->minDistance() - 5.0f) < 1e-4f &&
               std::fabs(reloaded->maxDistance() - 10.0f) < 1e-4f &&
               std::fabs(reloaded->attenuationExponent() - 2.0f) < 1e-4f &&
               std::fabs(reloaded->pitch() - 1.5f) < 1e-4f &&
               std::fabs(reloaded->startOffset() - 0.25f) < 1e-4f &&
               std::fabs(reloaded->startDelay() - 0.1f) < 1e-4f && reloaded->autoPlay() && !reloaded->loop(),
           "sound component parameters round trip");

    cec::core::ScriptInterpreter interpreter;
    expect(interpreter.init() == 0, "script init for sound methods");
    const std::string script =
        "class SoundTester : Actor {\n"
        "  SoundSourceComponent sound_1;\n"
        "  void onGameStart() { sound_1.playOnce(); sound_1.playLoop(); sound_1.stop(); }\n"
        "}\n";
    expect(interpreter.loadSource("sound_test.pdscript", script) == 0, "script declares sound component field");
    cec::core::ScriptValue instance;
    expect(interpreter.createClassInstance("SoundTester", &placed, "Actor", &instance) == 0,
           "script creates instance with sound field");
    expect(interpreter.callClassMethod(instance, "onGameStart") == 0,
           "script calls playOnce playLoop and stop on sound component");
    interpreter.destroy();
}

void testPlayerCamera() {
    using namespace cec::core;
    ensureBuiltinActorClasses();
    const ActorClassInfo* info = findActorClass("player_actor");
    expect(info != nullptr && info->display_name == "PlayerActor", "player actor class registered");
    std::shared_ptr<Actor> player = createDefaultActorForClass("player_actor");
    expect(player != nullptr && dynamic_cast<PlayerActor*>(player.get()) != nullptr, "player actor factory creates PlayerActor");
    if (!player) return;
    auto* camera = player->getComponent<CameraComponent>();
    auto* body = player->getComponent<StaticMeshComponent>();
    expect(camera != nullptr, "player actor owns camera component");
    expect(body != nullptr && body->mesh() == PrimitiveKind::Cube, "player actor uses cube body");
    if (!camera || !body) return;
    expect(std::fabs(camera->fovDegrees() - 70.0f) < 1e-3f, "camera default fov");
    camera->setFovDegrees(75.0f);
    camera->setNearPlane(0.2f);
    camera->setFarPlane(500.0f);
    player->setPosition(Vec3(1.0f, 2.0f, 3.0f));
    player->setRotation(Vec3(0.0f, 0.5f, 0.0f));
    camera->setLocalOffset(Vec3(0.0f, 0.7f, 0.0f));
    camera->setLocalRotation(Vec3(0.1f, 0.0f, 0.0f));
    const Vec3 expected_position = player->position() + Vec3(0.0f, 0.7f, 0.0f);
    expect(length(camera->worldPosition(*player) - expected_position) < 1e-4f,
           "camera world position follows actor");
    const float cp = std::cos(0.1f);
    const Vec3 expected_forward(std::sin(0.5f) * cp, -std::sin(0.1f), std::cos(0.5f) * cp);
    expect(length(camera->worldForward(*player) - expected_forward) < 1e-4f,
           "camera world forward uses actor yaw and local pitch");

    World world;
    world.init(8, 8, 1);
    world.setActorFactory([](const std::string& key) {
        ensureBuiltinActorClasses();
        return createDefaultActorForClass(key);
    });
    world.addActor(player);
    const std::string scene = world.saveSceneToString();
    expect(scene.find("player_actor") != std::string::npos && scene.find("camera") != std::string::npos,
           "scene serializes player actor and camera component");
    World loaded;
    loaded.init(8, 8, 1);
    loaded.setActorFactory([](const std::string& key) {
        ensureBuiltinActorClasses();
        return createDefaultActorForClass(key);
    });
    expect(loaded.loadSceneFromString(scene) == 0 && loaded.actors().size() == 1, "player scene reload");
    std::shared_ptr<Actor> loaded_player = loaded.actors().empty() ? nullptr : loaded.actors()[0];
    expect(loaded_player && dynamic_cast<PlayerActor*>(loaded_player.get()) != nullptr,
           "reloaded player actor keeps PlayerActor type");
    auto* loaded_camera = loaded_player ? loaded_player->getComponent<CameraComponent>() : nullptr;
    expect(loaded_camera != nullptr && std::fabs(loaded_camera->fovDegrees() - 75.0f) < 1e-3f &&
               loaded_camera->nearPlane() == 0.2f && loaded_camera->farPlane() == 500.0f,
           "camera component parameters round trip");
    if (!loaded_camera || !loaded_player) return;
    OrbitCamera orbit;
    orbit.setViewport(1280, 720);
    loaded_camera->applyTo(orbit, *loaded_player);
    expect(length(orbit.position() - loaded_camera->worldPosition(*loaded_player)) < 1e-3f,
           "camera component applies its position to the play camera");
    const Ray center_ray = orbit.rayFromScreen(640, 360);
    expect(dot(center_ray.dir, loaded_camera->worldForward(*loaded_player)) > 0.999f,
           "camera component applies its look direction to the play camera");
}

void testCameraActor() {
    using namespace cec::core;
    ensureBuiltinActorClasses();
    const ActorClassInfo* info = findActorClass("camera_actor");
    expect(info != nullptr && info->display_name == "CameraActor", "camera actor class registered");
    std::shared_ptr<Actor> actor = createDefaultActorForClass("camera_actor");
    expect(actor != nullptr && dynamic_cast<CameraActor*>(actor.get()) != nullptr,
           "camera actor factory creates CameraActor");
    if (!actor) return;
    auto* camera = actor->getComponent<CameraComponent>();
    expect(actor->components().size() == 1 && camera != nullptr &&
               dynamic_cast<CameraComponent*>(actor->rootComponent()) != nullptr &&
               actor->getComponent<StaticMeshComponent>() == nullptr,
           "camera actor owns only its camera component");
    expect(!actor->physics().enabled, "camera actor has physics disabled");
    if (!camera) return;
    actor->setPosition(Vec3(4.0f, 6.0f, 8.0f));
    actor->setRotation(Vec3(0.0f, 0.75f, 0.0f));
    camera->setFovDegrees(58.0f);
    camera->setNearPlane(0.15f);
    camera->setFarPlane(750.0f);

    World world;
    expect(world.init(8, 8, 1) == 0, "world init for camera actor");
    world.setActorFactory([](const std::string& key) {
        ensureBuiltinActorClasses();
        return createDefaultActorForClass(key);
    });
    world.addActor(actor);
    const std::string scene = world.saveSceneToString();
    expect(scene.find("camera_actor") != std::string::npos, "scene serializes camera actor type");
    World loaded;
    expect(loaded.init(8, 8, 1) == 0, "loaded world init for camera actor");
    loaded.setActorFactory([](const std::string& key) {
        ensureBuiltinActorClasses();
        return createDefaultActorForClass(key);
    });
    expect(loaded.loadSceneFromString(scene) == 0 && loaded.actors().size() == 1, "camera actor scene reload");
    std::shared_ptr<Actor> loaded_actor = loaded.actors().empty() ? nullptr : loaded.actors()[0];
    auto* loaded_camera = loaded_actor ? loaded_actor->getComponent<CameraComponent>() : nullptr;
    expect(loaded_actor && dynamic_cast<CameraActor*>(loaded_actor.get()) != nullptr &&
               loaded_actor->components().size() == 1 && loaded_camera != nullptr,
           "reloaded camera actor keeps its type and single camera component");
    expect(loaded_camera != nullptr && std::fabs(loaded_camera->fovDegrees() - 58.0f) < 1e-3f &&
               loaded_camera->nearPlane() == 0.15f && loaded_camera->farPlane() == 750.0f &&
               length(loaded_actor->position() - Vec3(4.0f, 6.0f, 8.0f)) < 1e-4f,
           "camera actor transform and camera parameters round trip");
}

void testProjectPlayerBindings(const std::filesystem::path& dir) {
    using namespace cec::core;
    const std::filesystem::path project_dir = dir / "project_bindings";
    std::error_code ec;
    std::filesystem::create_directories(project_dir / "data" / "maps", ec);
    Project project;
    project.setName("bindings");
    project.setResourceDirectory("data");
    project.addMap("bindings map", "cec_scene 17\n");
    project.playerBindings().set(PlayerAction::Forward, KeyChord{0x26, false, false, false});
    project.playerBindings().set(PlayerAction::Sprint, KeyChord{' ', false, false, false});
    const std::filesystem::path project_path = project_dir / "bindings.stgproj";
    expect(project.saveToFile(project_path.u8string()) == 0, "project with player bindings saves");
    Project loaded;
    expect(loaded.loadFromFile(project_path.u8string()) == 0, "project with player bindings loads");
    expect(loaded.playerBindings().get(PlayerAction::Forward).key == 0x26 &&
               loaded.playerBindings().get(PlayerAction::Sprint).key == ' ' &&
               loaded.playerBindings().get(PlayerAction::Backward).key == 'S',
           "project player key bindings round trip");
}

void writeSkinnedFbx(const std::filesystem::path& path) {
    const char* fbx =
        "; FBX 7.4.0 project file\n"
        "FBXHeaderExtension:  {\n"
        "  FBXHeaderVersion: 1003\n"
        "  FBXVersion: 7400\n"
        "}\n"
        "Objects:  {\n"
        "  Model: 100, \"Model::Root\", \"LimbNode\" {\n"
        "    Properties70:  {\n"
        "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",0,0,0\n"
        "      P: \"Lcl Rotation\", \"Lcl Rotation\", \"\", \"A\",0,0,0\n"
        "      P: \"Lcl Scaling\", \"Lcl Scaling\", \"\", \"A\",1,1,1\n"
        "      P: \"RotationOrder\", \"enum\", \"\", \"\",0\n"
        "    }\n"
        "  }\n"
        "  Model: 102, \"Model::Armature\", \"Null\" {\n"
        "    Properties70:  {\n"
        "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",0,0,0\n"
        "      P: \"Lcl Rotation\", \"Lcl Rotation\", \"\", \"A\",0,0,0\n"
        "      P: \"Lcl Scaling\", \"Lcl Scaling\", \"\", \"A\",1,1,1\n"
        "    }\n"
        "  }\n"
        "  Model: 101, \"Model::Body\", \"Mesh\" {\n"
        "    Properties70:  {\n"
        "    }\n"
        "  }\n"
        "  Model: 110, \"Model::StaticTriangle\", \"Mesh\" {\n"
        "    Properties70:  {\n"
        "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",5,0,0\n"
        "    }\n"
        "  }\n"
        "  Geometry: 200, \"Geometry::BodyMesh\", \"Mesh\" {\n"
        "    Vertices: *12 { a: 0,0,0, 0,1,0, 1,1,0, 1,0,0 }\n"
        "    PolygonVertexIndex: *4 { a: 0,1,2,-4 }\n"
        "    LayerElementNormal: 0 {\n"
        "      Version: 101\n"
        "      MappingInformationType: \"ByPolygonVertex\"\n"
        "      ReferenceInformationType: \"Direct\"\n"
        "      Normals: *12 { a: 0,0,1, 0,0,1, 0,0,1, 0,0,1 }\n"
        "    }\n"
        "    LayerElementUV: 0 {\n"
        "      Version: 101\n"
        "      MappingInformationType: \"ByPolygonVertex\"\n"
        "      ReferenceInformationType: \"IndexToDirect\"\n"
        "      UV: *8 { a: 0,0, 0,1, 1,1, 1,0 }\n"
        "      UVIndex: *4 { a: 0,1,2,3 }\n"
        "    }\n"
        "    LayerElementMaterial: 0 {\n"
        "      Version: 101\n"
        "      MappingInformationType: \"AllSame\"\n"
        "      ReferenceInformationType: \"IndexToDirect\"\n"
        "      Materials: *1 { a: 0 }\n"
        "    }\n"
        "  }\n"
        "  Geometry: 210, \"Geometry::StaticMesh\", \"Mesh\" {\n"
        "    Vertices: *9 { a: 0,0,0, 1,0,0, 0,1,0 }\n"
        "    PolygonVertexIndex: *3 { a: 0,1,-3 }\n"
        "    LayerElementMaterial: 0 {\n"
        "      MappingInformationType: \"AllSame\"\n"
        "      ReferenceInformationType: \"IndexToDirect\"\n"
        "      Materials: *1 { a: 0 }\n"
        "    }\n"
        "  }\n"
        "  Material: 400, \"Material::BodyMat\", \"\" {\n"
        "    Properties70:  {\n"
        "      P: \"DiffuseColor\", \"Color\", \"\", \"A\",0.2,0.4,0.8\n"
        "      P: \"TwoSided\", \"bool\", \"\", \"\",1\n"
        "    }\n"
        "  }\n"
        "  Material: 401, \"Material::StaticMat\", \"\" {\n"
        "    Properties70:  {\n"
        "      P: \"DiffuseColor\", \"Color\", \"\", \"A\",0.8,0.2,0.1\n"
        "    }\n"
        "  }\n"
        "  Deformer: 300, \"Deformer::Skin Body\", \"Skin\" {\n"
        "    Version: 101\n"
        "  }\n"
        "  Deformer: 301, \"SubDeformer::Cluster Root\", \"Cluster\" {\n"
        "    Version: 100\n"
        "    Indexes: *4 { a: 0,1,2,3 }\n"
        "    Weights: *4 { a: 1,1,1,1 }\n"
        "    Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
        "    TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
        "  }\n"
        "  AnimationStack: 500, \"AnimStack::Take001\", \"\" {\n"
        "    Properties70:  {\n"
        "      P: \"LocalStart\", \"KTime\", \"Time\", \"\",0\n"
        "      P: \"LocalStop\", \"KTime\", \"Time\", \"\",46186158000\n"
        "    }\n"
        "  }\n"
        "  AnimationLayer: 501, \"AnimLayer::BaseLayer\", \"\" {\n"
        "  }\n"
        "  AnimationCurveNode: 502, \"AnimCurveNode::R\", \"\" {\n"
        "    Properties70:  {\n"
        "      P: \"d|X\", \"Number\", \"\", \"A\",0\n"
        "      P: \"d|Y\", \"Number\", \"\", \"A\",0\n"
        "      P: \"d|Z\", \"Number\", \"\", \"A\",0\n"
        "    }\n"
        "  }\n"
        "  AnimationCurve: 503, \"AnimCurve::\", \"\" {\n"
        "    Default: 0\n"
        "    KeyVer: 4008\n"
        "    KeyTime: *2 { a: 0, 46186158000 }\n"
        "    KeyValueFloat: *2 { a: 0, 90 }\n"
        "  }\n"
        "}\n"
        "Connections:  {\n"
        "  C: \"OO\",100,102\n"
        "  C: \"OO\",101,102\n"
        "  C: \"OO\",200,101\n"
        "  C: \"OO\",400,101\n"
        "  C: \"OO\",210,110\n"
        "  C: \"OO\",401,110\n"
        "  C: \"OO\",300,200\n"
        "  C: \"OO\",301,300\n"
        "  C: \"OO\",301,100\n"
        "  C: \"OO\",500,501\n"
        "  C: \"OO\",502,501\n"
        "  C: \"OP\",502,100,\"Lcl Rotation\"\n"
        "  C: \"OP\",503,502,\"d|Z\"\n"
        "}\n";
    std::ofstream out(path, std::ios::binary);
    out << fbx;
}

struct BinaryFbxNode {
    std::string name;
    std::uint32_t property_count = 0;
    std::vector<unsigned char> properties;
    std::vector<BinaryFbxNode> children;
};

void appendI64(std::vector<unsigned char>* out, std::int64_t value) {
    for (int i = 0; i < 8; ++i) out->push_back(static_cast<unsigned char>((static_cast<std::uint64_t>(value) >> (i * 8)) & 0xFFu));
}

void appendI32(std::vector<unsigned char>* out, std::int32_t value) {
    writeU32(out, static_cast<std::uint32_t>(value));
}

void appendDouble(std::vector<unsigned char>* out, double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    for (int i = 0; i < 8; ++i) out->push_back(static_cast<unsigned char>((bits >> (i * 8)) & 0xFFu));
}

void appendFbxString(std::vector<unsigned char>* out, const std::string& text) {
    out->push_back('S');
    writeU32(out, static_cast<std::uint32_t>(text.size()));
    appendBytes(out, text.data(), text.size());
}

void appendFbxLong(std::vector<unsigned char>* out, std::int64_t value) {
    out->push_back('L');
    appendI64(out, value);
}

void appendFbxDouble(std::vector<unsigned char>* out, double value) {
    out->push_back('D');
    appendDouble(out, value);
}

std::vector<unsigned char> zlibStoredBlock(const std::vector<unsigned char>& raw) {
    std::vector<unsigned char> out;
    out.push_back(0x78);
    out.push_back(0x01);
    out.push_back(0x01);
    const std::uint16_t length = static_cast<std::uint16_t>(raw.size());
    writeU16(&out, length);
    writeU16(&out, static_cast<std::uint16_t>(~length));
    appendBytes(&out, raw.data(), raw.size());
    writeU32(&out, 0);
    return out;
}

void appendFbxArray(std::vector<unsigned char>* out, char type, const std::vector<unsigned char>& raw,
                    std::uint32_t count) {
    out->push_back(static_cast<unsigned char>(type));
    writeU32(out, count);
    writeU32(out, 1);
    const std::vector<unsigned char> compressed = zlibStoredBlock(raw);
    writeU32(out, static_cast<std::uint32_t>(compressed.size()));
    appendBytes(out, compressed.data(), compressed.size());
}

BinaryFbxNode makePropertyNode(const std::string& name, const std::vector<double>& values) {
    BinaryFbxNode prop;
    prop.name = "P";
    prop.property_count = static_cast<std::uint32_t>(4 + values.size());
    appendFbxString(&prop.properties, name);
    appendFbxString(&prop.properties, name);
    appendFbxString(&prop.properties, "");
    appendFbxString(&prop.properties, "A");
    for (double value : values) appendFbxDouble(&prop.properties, value);
    return prop;
}

BinaryFbxNode makeModelNode(std::int64_t id, const std::string& name, const std::string& type,
                            const std::vector<BinaryFbxNode>& properties) {
    BinaryFbxNode node;
    node.name = "Model";
    node.property_count = 3;
    appendFbxLong(&node.properties, id);
    std::string packed_name = name;
    packed_name.push_back('\0');
    packed_name.push_back('\x01');
    packed_name += "Model";
    appendFbxString(&node.properties, packed_name);
    appendFbxString(&node.properties, type);
    BinaryFbxNode props;
    props.name = "Properties70";
    props.children = properties;
    node.children.push_back(std::move(props));
    return node;
}

BinaryFbxNode makeConnectionNode(const std::string& type, std::int64_t src, std::int64_t dst,
                                 const std::string& prop) {
    BinaryFbxNode node;
    node.name = "C";
    node.property_count = prop.empty() ? 3u : 4u;
    appendFbxString(&node.properties, type);
    appendFbxLong(&node.properties, src);
    appendFbxLong(&node.properties, dst);
    if (!prop.empty()) appendFbxString(&node.properties, prop);
    return node;
}

void appendBinaryNode(std::vector<unsigned char>* out, const BinaryFbxNode& node) {
    const size_t start = out->size();
    writeU32(out, 0);
    writeU32(out, node.property_count);
    writeU32(out, static_cast<std::uint32_t>(node.properties.size()));
    out->push_back(static_cast<unsigned char>(node.name.size()));
    appendBytes(out, node.name.data(), node.name.size());
    appendBytes(out, node.properties.data(), node.properties.size());
    for (const BinaryFbxNode& child : node.children) appendBinaryNode(out, child);
    if (!node.children.empty()) {
        for (int i = 0; i < 13; ++i) out->push_back(0);
    }
    const std::uint32_t end = static_cast<std::uint32_t>(out->size());
    for (int i = 0; i < 4; ++i) (*out)[start + i] = static_cast<unsigned char>((end >> (i * 8)) & 0xFFu);
}

void writeBinaryTriangleFbx(const std::filesystem::path& path) {
    std::vector<unsigned char> file;
    static const char kMagic[] = "Kaydara FBX Binary  \x00\x1a\x00";
    appendBytes(&file, kMagic, 23);
    writeU32(&file, 7400);
    BinaryFbxNode objects;
    objects.name = "Objects";
    objects.children.push_back(makeModelNode(100, "Cube", "Mesh",
                                             {makePropertyNode("Lcl Translation", {5.0, 0.0, 0.0})}));
    BinaryFbxNode geometry;
    geometry.name = "Geometry";
    geometry.property_count = 3;
    appendFbxLong(&geometry.properties, 200);
    std::string packed_geometry = "CubeMesh";
    packed_geometry.push_back('\0');
    packed_geometry.push_back('\x01');
    packed_geometry += "Geometry";
    appendFbxString(&geometry.properties, packed_geometry);
    appendFbxString(&geometry.properties, "Mesh");
    BinaryFbxNode vertices_node;
    vertices_node.name = "Vertices";
    vertices_node.property_count = 1;
    std::vector<unsigned char> raw;
    for (double value : {0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0}) appendDouble(&raw, value);
    appendFbxArray(&vertices_node.properties, 'd', raw, 9);
    geometry.children.push_back(std::move(vertices_node));
    BinaryFbxNode pvi_node;
    pvi_node.name = "PolygonVertexIndex";
    pvi_node.property_count = 1;
    raw.clear();
    appendI32(&raw, 0);
    appendI32(&raw, 1);
    appendI32(&raw, -3);
    appendFbxArray(&pvi_node.properties, 'i', raw, 3);
    geometry.children.push_back(std::move(pvi_node));
    BinaryFbxNode material_layer;
    material_layer.name = "LayerElementMaterial";
    material_layer.property_count = 1;
    appendFbxDouble(&material_layer.properties, 0.0);
    BinaryFbxNode mapping;
    mapping.name = "MappingInformationType";
    mapping.property_count = 1;
    appendFbxString(&mapping.properties, "AllSame");
    material_layer.children.push_back(std::move(mapping));
    BinaryFbxNode ref;
    ref.name = "ReferenceInformationType";
    ref.property_count = 1;
    appendFbxString(&ref.properties, "IndexToDirect");
    material_layer.children.push_back(std::move(ref));
    BinaryFbxNode materials;
    materials.name = "Materials";
    materials.property_count = 1;
    raw.clear();
    appendI64(&raw, 0);
    appendFbxArray(&materials.properties, 'l', raw, 1);
    material_layer.children.push_back(std::move(materials));
    geometry.children.push_back(std::move(material_layer));
    objects.children.push_back(std::move(geometry));
    BinaryFbxNode material;
    material.name = "Material";
    material.property_count = 3;
    appendFbxLong(&material.properties, 300);
    std::string packed_material = "Mat";
    packed_material.push_back('\0');
    packed_material.push_back('\x01');
    packed_material += "Material";
    appendFbxString(&material.properties, packed_material);
    appendFbxString(&material.properties, "");
    objects.children.push_back(std::move(material));
    appendBinaryNode(&file, objects);
    BinaryFbxNode connections;
    connections.name = "Connections";
    connections.children.push_back(makeConnectionNode("OO", 200, 100, ""));
    connections.children.push_back(makeConnectionNode("OO", 300, 100, ""));
    appendBinaryNode(&file, connections);
    for (int i = 0; i < 13; ++i) file.push_back(0);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
}

void testFbxBinaryImport(const std::filesystem::path& dir) {
    using namespace cec::core;
    const std::filesystem::path source = dir / "triangle_binary.fbx";
    writeBinaryTriangleFbx(source);
    FbxImportResult result;
    std::string error;
    expect(readFbx(source.u8string(), &result, &error), "read binary FBX with zlib arrays");
    expect(result.static_meshes.size() == 1 && result.skeletal_meshes.empty() && result.animations.empty(),
           "binary FBX extracts a static mesh only");
    if (result.static_meshes.size() != 1) {
        std::printf("INFO: binary FBX error: %s\n", error.c_str());
        return;
    }
    expect(!result.static_meshes[0].name.empty() &&
               result.static_meshes[0].name.find('\0') == std::string::npos &&
               result.static_meshes[0].name.find("Cube") != std::string::npos,
           "binary FBX object name uses the packed name/class encoding");
    const auto asset = makeMeshAsset(std::move(result.static_meshes[0].mesh), &error);
    expect(asset && asset->mesh.vertices.size() == 3 && asset->mesh.indices.size() == 3 &&
               asset->materials.size() == 1,
           "binary FBX geometry decodes and validates");
    if (!asset) return;
    float max_x = -1e30f;
    for (const Vertex& vertex : asset->mesh.vertices) max_x = std::max(max_x, vertex.position.x);
    expect(std::fabs(max_x - 6.0f) < 1e-4f, "binary FBX model transform is baked");
}

void testFbxImport(const std::filesystem::path& dir) {
    using namespace cec::core;
    const std::filesystem::path source = dir / "skinned_ascii.fbx";
    writeSkinnedFbx(source);
    FbxImportResult result;
    std::string error;
    expect(readFbx(source.u8string(), &result, &error), "read ascii FBX");
    expect(result.static_meshes.size() == 1 && result.skeletal_meshes.size() == 1 &&
               result.animations.size() == 1,
           "FBX extracts static mesh skeletal mesh and animation");
    if (result.static_meshes.size() != 1 || result.skeletal_meshes.size() != 1 || result.animations.size() != 1) {
        std::printf("INFO: FBX extraction error: %s\n", error.c_str());
        return;
    }
    const auto static_asset = makeMeshAsset(result.static_meshes[0].mesh, &error);
    expect(static_asset != nullptr && static_asset->mesh.vertices.size() == 3 &&
               static_asset->mesh.indices.size() == 3 && static_asset->materials.size() == 1,
           "FBX static mesh validates and keeps material");
    float max_x = -1e30f;
    for (const Vertex& vertex : static_asset->mesh.vertices) max_x = std::max(max_x, vertex.position.x);
    expect(std::fabs(max_x - 6.0f) < 1e-4f, "FBX static mesh bakes model translation");
    const auto skeletal_asset = makeSkeletalMeshAsset(std::move(result.skeletal_meshes[0].mesh), &error);
    expect(skeletal_asset != nullptr && skeletal_asset->joints.size() == 2 &&
               skeletal_asset->skin_weights.size() == skeletal_asset->geometry->mesh.vertices.size() &&
               skeletal_asset->geometry->mesh.indices.size() == 6,
           "FBX skeletal mesh validates joints and weights");
    if (!skeletal_asset) return;
    bool weight_ok = true;
    for (const SkinWeight& weight : skeletal_asset->skin_weights)
        weight_ok = weight_ok && std::fabs(weight.weights[0] - 1.0f) < 1e-4f && weight.joints[0] == 1;
    expect(weight_ok, "FBX skin weights bind vertices to the Root joint");
    std::shared_ptr<const SkeletalAnimationAsset> animation;
    expect(makeSkeletalAnimationAsset(std::move(result.animations[0].animation), &animation, &error),
           "FBX animation validates");
    expect(animation && animation->joint_names.size() == 2 && animation->clips.size() == 1 &&
               std::fabs(animation->clips[0].duration - 1.0f) < 1e-4f,
           "FBX animation clip duration and joint count");

    const std::filesystem::path extra = dir / "fbx_asset_dir";
    std::filesystem::create_directories(extra / "data" / "skeletal_meshes");
    std::filesystem::create_directories(extra / "data" / "animations");
    const std::string skeletal_path = (extra / "data" / "skeletal_meshes" / "body.pdskel").u8string();
    const std::string animation_path = (extra / "data" / "animations" / "body.pdanim").u8string();
    expect(saveSkeletalMeshAsset(skeletal_path, *skeletal_asset, &error), "save pdskel");
    expect(saveSkeletalAnimationAsset(animation_path, *animation, &error), "save pdanim");
    SkeletalMeshData loaded_mesh;
    SkeletalAnimationAsset loaded_anim;
    expect(loadSkeletalMeshAsset(skeletal_path, &loaded_mesh, &error) &&
               loaded_mesh.skin_weights.size() == skeletal_asset->skin_weights.size(),
           "pdskel round trip");
    expect(loadSkeletalAnimationAsset(animation_path, &loaded_anim, &error) && loaded_anim.clips.size() == 1 &&
               loaded_anim.clips[0].poses.size() == loaded_anim.clips[0].times.size() * 2,
           "pdanim round trip");

    World world;
    expect(world.init(8, 8, 1) == 0, "world init for FBX skeletal");
    world.asset_root = extra.u8string();
    auto actor = std::make_shared<Actor>();
    actor->setName("FBX Character");
    auto* skeletal =
        dynamic_cast<SkeletalMeshComponent*>(actor->addComponent(std::make_shared<SkeletalMeshComponent>()));
    expect(skeletal != nullptr, "actor accepts skeletal mesh component");
    if (!skeletal) return;
    expect(world.setSkeletalMeshAsset(*skeletal, "data/skeletal_meshes/body.pdskel", &error) &&
               world.setAnimationAsset(*skeletal, "data/animations/body.pdanim", &error),
           "world loads skeletal mesh and animation");
    auto& placed = world.addActor(actor);
    Mesh rest_mesh;
    expect(skeletal->buildDeformedMesh(&rest_mesh) && rest_mesh.vertices.size() == 6, "skeletal rest pose builds mesh");
    skeletal->setAnimationTime(1.0f);
    Mesh posed_mesh;
    expect(skeletal->buildDeformedMesh(&posed_mesh), "skeletal animated pose builds mesh");
    bool rotated = false;
    for (size_t i = 0; i < rest_mesh.vertices.size() && i < posed_mesh.vertices.size(); ++i) {
        const Vec3 rest = rest_mesh.vertices[i].position;
        const Vec3 posed = posed_mesh.vertices[i].position;
        if (length(rest - Vec3(1.0f, 0.0f, 0.0f)) < 1e-4f && length(posed - Vec3(0.0f, 1.0f, 0.0f)) < 1e-4f)
            rotated = true;
    }
    expect(rotated, "skeletal animation rotates vertices around the animated joint");
    skeletal->setAnimationTime(0.5f);
    skeletal->advanceAnimation(0.25f);
    expect(std::fabs(skeletal->animationTime() - 0.75f) < 1e-4f, "skeletal animation advances playback time");
    std::shared_ptr<Actor> cloned = placed.clone();
    auto* cloned_skeletal = cloned ? cloned->getComponent<SkeletalMeshComponent>() : nullptr;
    expect(cloned_skeletal && cloned_skeletal->meshAssetId() == placed.getComponent<SkeletalMeshComponent>()->meshAssetId() &&
               cloned_skeletal->animationAssetId() == "data/animations/body.pdanim" &&
               std::fabs(cloned_skeletal->animationTime() - 0.75f) < 1e-4f,
           "skeletal component clone preserves mesh animation and playback time");
    const std::string scene = world.saveSceneToString();
    expect(scene.find("cec_scene 19") == 0 && scene.find("skeletal_mesh") != std::string::npos,
           "scene serializes skeletal mesh component as v19");
    World loaded;
    expect(loaded.init(8, 8, 1) == 0, "world init for skeletal scene reload");
    loaded.asset_root = extra.u8string();
    expect(loaded.loadSceneFromString(scene) == 0 && loaded.actors().size() == 1, "skeletal scene reload");
    auto* reloaded = loaded.actors().empty() ? nullptr : loaded.actors()[0]->getComponent<SkeletalMeshComponent>();
    expect(reloaded && reloaded->skeletalAsset() && reloaded->animationAsset() &&
               reloaded->meshAssetId() == "data/skeletal_meshes/body.pdskel" &&
               reloaded->animationAssetId() == "data/animations/body.pdanim" &&
               std::fabs(reloaded->animationTime() - 0.75f) < 1e-4f,
           "skeletal scene parameters round trip");
}

void testProjectModuleAbiGuard() {
    using namespace cec::core;
    const project::HostApi& host = project::defaultHostApi();
    removeActorClassesBySource(ActorClassSource::ProjectCpp);
    project::ProjectActorFactory factory = []() -> std::shared_ptr<Actor> { return std::make_shared<Actor>(); };
    expect(host.register_actor_class_checked != nullptr, "host exposes checked project actor registration");
    expect(host.register_actor_class("legacy_test_actor", "Legacy", "actor", factory) != 0 &&
               findActorClass("legacy_test_actor") == nullptr,
           "legacy project module actor registration is rejected without affecting class registry");
    expect(host.register_actor_class_checked(project::projectModuleAbiSignature() ^ 1u, "abi_bad_actor", "Bad ABI",
                                             "actor", factory) != 0 &&
               findActorClass("abi_bad_actor") == nullptr,
           "project module with mismatched core ABI is rejected");
    expect(host.register_actor_class_checked(project::projectModuleAbiSignature(), "abi_ok_actor", "Good ABI",
                                             "actor", factory) == 0 &&
               findActorClass("abi_ok_actor") != nullptr,
           "project module with current core ABI registers its actor class");
    std::shared_ptr<Actor> actor = createDefaultActorForClass("abi_ok_actor");
    expect(actor != nullptr, "checked project actor class can be instantiated");
    removeActorClassesBySource(ActorClassSource::ProjectCpp);
}

void testMaterialTextureCleanup(const std::filesystem::path& root) {
    using namespace cec::core;
    namespace fs = std::filesystem;
    const fs::path project = root / "material_texture_cleanup";
    const fs::path resource = project / "data";
    std::error_code ec;
    fs::create_directories(resource / "materials" / "instances", ec);
    MaterialLibrary library;
    library.ensureBuiltins();
    const std::string texture = "data/textures/cleanup.pdtexture";
    MaterialAsset material = createDefaultMaterial("project:CleanupMat", "CleanupMat");
    MaterialNode texture_node;
    texture_node.id = 9000;
    texture_node.type = "texture_sample";
    texture_node.name = "cleanup_texture";
    texture_node.texture = texture;
    material.graph.nodes.push_back(texture_node);
    expect(library.saveProjectMaterial(material, resource.u8string()) == 0,
           "material with texture reference is saved");
    MaterialAsset instance = createDefaultMaterial("instance:CleanupInst", "CleanupInst");
    instance.is_instance = true;
    instance.base_material_id = "project:CleanupMat";
    instance.graph.nodes.push_back(texture_node);
    MaterialTextureOverride override_item;
    override_item.name = texture_node.name;
    override_item.path = texture + "#normal";
    instance.instance_texture_overrides.push_back(override_item);
    expect(library.saveProjectMaterial(instance, resource.u8string()) == 0,
           "material instance with texture override is saved");
    expect(library.clearTextureReferences(texture, resource.u8string()) > 0,
           "texture cleanup reports cleaned material references");
    const MaterialAsset* cleaned = library.findProject("CleanupMat");
    const MaterialNode* cleaned_node = cleaned ? findMaterialNode(*cleaned, 9000) : nullptr;
    expect(cleaned_node && cleaned_node->texture.empty(), "base material texture node is cleared");
    const MaterialAsset* cleaned_instance = library.findInstance("CleanupInst");
    expect(cleaned_instance && cleaned_instance->instance_texture_overrides.empty(),
           "material instance texture override is removed");
    MaterialLibrary reloaded;
    reloaded.ensureBuiltins();
    reloaded.loadProject(resource.u8string());
    const MaterialAsset* reloaded_material = reloaded.findProject("CleanupMat");
    const MaterialAsset* reloaded_instance = reloaded.findInstance("CleanupInst");
    bool references_remain = false;
    if (reloaded_material) {
        for (const MaterialNode& node : reloaded_material->graph.nodes) {
            std::string unused;
            if (replaceTextureReference(node.texture, texture, "", &unused)) references_remain = true;
        }
    }
    if (reloaded_instance) {
        for (const MaterialNode& node : reloaded_instance->graph.nodes) {
            std::string unused;
            if (replaceTextureReference(node.texture, texture, "", &unused)) references_remain = true;
        }
        for (const MaterialTextureOverride& item : reloaded_instance->instance_texture_overrides) {
            std::string unused;
            if (replaceTextureReference(item.path, texture, "", &unused)) references_remain = true;
        }
    }
    expect(!references_remain, "texture cleanup persists after material library reload");
}

void testNaturalObjectGeneration(const std::filesystem::path& root) {
    using namespace cec::core;
    expect(naturalObjectTypeCount() == 8, "eight built-in natural object types are registered");
    MaterialLibrary library;
    expect(library.find("builtin:natural_rock") != nullptr && library.find("builtin:natural_grass") != nullptr &&
               library.find("builtin:natural_leaves") != nullptr && library.find("builtin:natural_bark") != nullptr,
           "built-in natural materials exist");
    int category_counts[3] = {0, 0, 0};
    for (int i = 0; i < naturalObjectTypeCount(); ++i) {
        const auto type = static_cast<NaturalObjectType>(i);
        const NaturalObjectCategory category = naturalObjectCategory(type);
        const bool tree = category == NaturalObjectCategory::Tree;
        ++category_counts[static_cast<int>(category)];
        expect(naturalObjectTypeKey(type) != nullptr && naturalObjectTypeKey(type)[0] != '\0',
               "natural object type has a stable key");
        NaturalObjectParams params = defaultNaturalObjectParams(type);
        expect(library.find(params.material_a) != nullptr, "natural object default primary material is built in");
        if (tree) expect(library.find(params.material_b) != nullptr, "tree default bark material is built in");
        MeshAsset first;
        std::string error;
        const bool built = buildNaturalObjectMesh(params, &first, &error);
        expect(built, "default natural object mesh builds");
        if (!built) continue;
        expect(!first.mesh.vertices.empty() && first.mesh.indices.size() >= 3 && first.mesh.indices.size() % 3 == 0,
               "natural object mesh contains triangles");
        expect(first.has_uv, "natural object mesh contains UVs");
        expect(first.materials.size() == (tree ? 2u : 1u), "natural object material slots match its category");
        if (tree) {
            expect(first.materials[0].material_id == params.material_b &&
                       first.materials[1].material_id == params.material_a && first.parts.size() == 2,
                   "tree uses separate bark and foliage material parts");
        } else {
            expect(first.materials[0].material_id == params.material_a && first.parts.size() == 1,
                   "rock and grass use the selected primary material");
        }
        bool indices_valid = true;
        for (unsigned int index : first.mesh.indices) {
            if (index >= first.mesh.vertices.size()) indices_valid = false;
        }
        expect(indices_valid, "natural object indices stay inside the vertex buffer");
        bool vertex_data_valid = true;
        bool has_uv = false;
        for (const Vertex& vertex : first.mesh.vertices) {
            const bool finite = std::isfinite(vertex.position.x) && std::isfinite(vertex.position.y) &&
                                std::isfinite(vertex.position.z) && std::isfinite(vertex.normal.x) &&
                                std::isfinite(vertex.normal.y) && std::isfinite(vertex.normal.z) &&
                                std::isfinite(vertex.uv.x) && std::isfinite(vertex.uv.y);
            const bool normal_ok = length(vertex.normal) > 0.5f;
            const bool uv_ok = vertex.uv.x >= -1e-4f && vertex.uv.y >= -1e-4f;
            if (vertex.uv.x > 1e-5f || vertex.uv.y > 1e-5f) has_uv = true;
            if (!finite || !normal_ok || !uv_ok) vertex_data_valid = false;
        }
        expect(vertex_data_valid && has_uv, "natural object vertices have finite normals and non-trivial UVs");
        const Aabb bounds = first.mesh.bounds();
        if (!(std::fabs(bounds.min.y) < 0.002f && bounds.max.y - bounds.min.y > 0.05f)) {
            std::printf("  %s bounds y: min=%.5f max=%.5f\n", naturalObjectTypeKey(type), bounds.min.y, bounds.max.y);
        }
        expect(std::fabs(bounds.min.y) < 0.002f && bounds.max.y - bounds.min.y > 0.05f,
               "natural object sits on the ground plane and has visible height");
        MeshAsset same;
        expect(buildNaturalObjectMesh(params, &same, &error) && same.mesh.vertices.size() == first.mesh.vertices.size() &&
                   same.mesh.indices == first.mesh.indices,
               "same natural object parameters reproduce the same mesh");
        bool deterministic = true;
        for (size_t i = 0; same.mesh.vertices.size() == first.mesh.vertices.size() && i < first.mesh.vertices.size();
             ++i) {
            const Vec3 delta = same.mesh.vertices[i].position - first.mesh.vertices[i].position;
            if (length(delta) > 1e-6f) deterministic = false;
        }
        expect(deterministic, "same natural object seed reproduces identical vertex positions");
        NaturalObjectParams other_params = params;
        other_params.seed = params.seed + 1u;
        MeshAsset other;
        expect(buildNaturalObjectMesh(other_params, &other, &error), "different natural object seed builds");
        bool differs = other.mesh.vertices.size() != first.mesh.vertices.size();
        if (!differs) {
            for (size_t i = 0; i < first.mesh.vertices.size(); ++i) {
                const Vec3 delta = other.mesh.vertices[i].position - first.mesh.vertices[i].position;
                if (length(delta) > 1e-4f) {
                    differs = true;
                    break;
                }
            }
        }
        expect(differs, "different natural object seed changes geometry");
    }
    expect(category_counts[0] == 3 && category_counts[1] == 2 && category_counts[2] == 3,
           "natural object category counts cover rocks, grass and trees");

    NaturalObjectParams detail_low = defaultNaturalObjectParams(NaturalObjectType::RockRounded);
    detail_low.detail = 1;
    NaturalObjectParams detail_high = detail_low;
    detail_high.detail = 20;
    MeshAsset low_mesh;
    MeshAsset high_mesh;
    std::string error;
    expect(buildNaturalObjectMesh(detail_low, &low_mesh, &error) &&
               buildNaturalObjectMesh(detail_high, &high_mesh, &error),
           "rock detail variations build");
    expect(high_mesh.mesh.indices.size() > low_mesh.mesh.indices.size(),
           "rounded rock detail supports values up to 20");
    expect(high_mesh.mesh.indices.size() / 3 <= 9000, "rounded rock detail 20 remains within a sane triangle budget");

    NaturalObjectParams section_single = defaultNaturalObjectParams(NaturalObjectType::RockSectioned);
    NaturalObjectParams section_double = section_single;
    section_double.cut_count = 2;
    MeshAsset single_mesh;
    MeshAsset double_mesh;
    expect(buildNaturalObjectMesh(section_single, &single_mesh, &error) &&
               buildNaturalObjectMesh(section_double, &double_mesh, &error),
           "sectioned rock single and double cut modes build");
    expect(single_mesh.mesh.indices.size() == double_mesh.mesh.indices.size(),
           "single and double cut modes keep the same quad-grid topology");
    expect(double_mesh.mesh.bounds().min.x > single_mesh.mesh.bounds().min.x + 0.02f,
           "double cut mode adds a second planar cut on the opposite side");
    NaturalObjectParams section_shallow = section_single;
    section_shallow.cut_ratio = 0.20f;
    NaturalObjectParams section_deep = section_single;
    section_deep.cut_ratio = 0.90f;
    MeshAsset shallow_mesh;
    MeshAsset deep_mesh;
    expect(buildNaturalObjectMesh(section_shallow, &shallow_mesh, &error) &&
               buildNaturalObjectMesh(section_deep, &deep_mesh, &error),
           "sectioned rock cut ratio variations build");
    expect(deep_mesh.mesh.bounds().max.x < shallow_mesh.mesh.bounds().max.x - 0.02f,
           "larger flat area ratio cuts deeper into the rock");
    NaturalObjectParams section_rough = section_single;
    section_rough.cut_flatness = 0.0f;
    NaturalObjectParams section_flat = section_single;
    section_flat.cut_flatness = 1.0f;
    MeshAsset rough_cut_mesh;
    MeshAsset flat_cut_mesh;
    expect(buildNaturalObjectMesh(section_rough, &rough_cut_mesh, &error) &&
               buildNaturalObjectMesh(section_flat, &flat_cut_mesh, &error),
           "sectioned rock flatness variations build");
    bool cut_surface_differs = false;
    for (size_t i = 0; i < rough_cut_mesh.mesh.vertices.size() && i < flat_cut_mesh.mesh.vertices.size(); ++i) {
        if (length(rough_cut_mesh.mesh.vertices[i].position - flat_cut_mesh.mesh.vertices[i].position) > 1e-4f) {
            cut_surface_differs = true;
            break;
        }
    }
    expect(cut_surface_differs, "section flatness parameter deforms the cut surface");

    NaturalObjectParams sparse = defaultNaturalObjectParams(NaturalObjectType::GrassTuft);
    sparse.density = 0.15f;
    NaturalObjectParams dense = sparse;
    dense.density = 1.0f;
    MeshAsset sparse_mesh;
    MeshAsset dense_mesh;
    expect(buildNaturalObjectMesh(sparse, &sparse_mesh, &error) && buildNaturalObjectMesh(dense, &dense_mesh, &error),
           "grass density variations build");
    expect(dense_mesh.mesh.indices.size() > sparse_mesh.mesh.indices.size(),
           "higher grass density increases triangle count");

    NaturalObjectParams small = defaultNaturalObjectParams(NaturalObjectType::RockSectioned);
    NaturalObjectParams large = small;
    large.size = 2.0f;
    MeshAsset small_mesh;
    MeshAsset large_mesh;
    expect(buildNaturalObjectMesh(small, &small_mesh, &error) && buildNaturalObjectMesh(large, &large_mesh, &error),
           "rock size variations build");
    const Aabb small_bounds = small_mesh.mesh.bounds();
    const Aabb large_bounds = large_mesh.mesh.bounds();
    const float small_width = small_bounds.max.x - small_bounds.min.x;
    const float large_width = large_bounds.max.x - large_bounds.min.x;
    expect(small_width > 0.0f && std::fabs(large_width / small_width - 2.0f) < 0.02f,
           "rock size parameter scales generated bounds");

    NaturalObjectParams tree_params = defaultNaturalObjectParams(NaturalObjectType::TreeBroadleaf);
    tree_params.material_a = "builtin:natural_grass";
    tree_params.material_b = "builtin:stone";
    MeshAsset tree;
    expect(buildNaturalObjectMesh(tree_params, &tree, &error), "tree mesh builds for round-trip");
    expect(tree.materials.size() == 2 && tree.materials[1].material_id == tree_params.material_a &&
               tree.materials[0].material_id == tree_params.material_b,
           "generated tree stores the selected material or material instance ids");
    const std::filesystem::path path = root / "natural_broadleaf.pdmesh";
    expect(saveStaticMeshAsset(path.u8string(), tree, &error), "natural object mesh saves as pdmesh");
    MeshAsset loaded;
    expect(loadStaticMeshAsset(path.u8string(), &loaded, &error), "natural object mesh loads from pdmesh");
    auto published = makeMeshAsset(std::move(loaded), &error);
    expect(published && published->mesh.vertices.size() == tree.mesh.vertices.size() &&
               published->mesh.indices.size() == tree.mesh.indices.size() && published->has_uv &&
               published->parts.size() == 2 && published->materials.size() == 2 &&
               published->materials[1].material_id == tree_params.material_a,
           "natural object mesh, UVs and material slots survive pdmesh round-trip");

    NaturalObjectParams settings = defaultNaturalObjectParams(NaturalObjectType::RockSectioned);
    settings.seed = 4242;
    settings.size = 1.35f;
    settings.detail = 17;
    settings.cut_count = 2;
    settings.cut_flatness = 0.72f;
    settings.cut_ratio = 0.63f;
    settings.material_a = "builtin:natural_grass";
    const std::string settings_name = "测试\"截面\"岩";
    const std::string settings_text = serializeNaturalObjectSettings(settings, settings_name);
    expect(settings_text.find("package everything_editor;") != std::string::npos &&
               settings_text.find("var type = \"rock_sectioned\";") != std::string::npos,
           "working settings serialize as an everything_editor pdscript");
    NaturalObjectParams parsed_settings;
    std::string parsed_name;
    expect(parseNaturalObjectSettings(settings_text, &parsed_settings, &parsed_name, &error),
           "working settings parse back from everything_editor pdscript");
    expect(parsed_name == settings_name && parsed_settings.type == settings.type &&
               parsed_settings.seed == settings.seed && std::fabs(parsed_settings.size - settings.size) < 1e-4f &&
               parsed_settings.detail == settings.detail && parsed_settings.cut_count == settings.cut_count &&
               std::fabs(parsed_settings.cut_flatness - settings.cut_flatness) < 1e-4f &&
               std::fabs(parsed_settings.cut_ratio - settings.cut_ratio) < 1e-4f &&
               parsed_settings.material_a == settings.material_a,
           "working settings round-trip parameters, materials and escaped name");
    NaturalObjectParams rejected;
    expect(!parseNaturalObjectSettings("package everything_editor;\nvar type = \"removed_type\";\n", &rejected,
                                       nullptr, &error),
           "working settings reject unknown object types");
}

}  // namespace test_asset_format

using namespace test_asset_format;

int main() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path root = fs::absolute("asset_format_check_" + std::to_string(stamp));
    std::error_code ec;
    fs::create_directories(root, ec);
    try {
        testMeshAssetRoundTrip(root);
        testGlbImportConversion(root);
        testAudioFormat(root);
        testSoundSource(root);
        testPlayerCamera();
        testCameraActor();
        testProjectPlayerBindings(root);
        testFbxImport(root);
        testFbxBinaryImport(root);
        testMaterialTextureCleanup(root);
        testNaturalObjectGeneration(root);
        testProjectModuleAbiGuard();
    } catch (const std::exception& error) {
        ++g_failures;
        std::printf("FAIL: unexpected exception: %s\n", error.what());
    }
    fs::remove_all(root, ec);
    if (g_failures > 0) {
        std::printf("asset_format_check: %d failure(s) / %d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("asset_format_check: %d checks passed\n", g_checks);
    return 0;
}
