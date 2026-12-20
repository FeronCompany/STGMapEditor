// 物理场景验证工具：加载指定地图，在无窗口模式下推进物理并打印动态物体运动轨迹。
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "scene/ColliderComponent.h"
#include "scene/World.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: stg_physics_check <scene.stgmap> [seconds]\n");
        return 2;
    }
    const std::string path = argv[1];
    const float seconds = (argc >= 3) ? std::stof(argv[2]) : 20.0f;
    cec::core::World world;
    if (world.init(8, 8, 4.0f) != 0) return 3;
    if (world.loadScene(path) != 0) {
        std::printf("failed to load scene: %s\n", path.c_str());
        return 4;
    }
    std::printf("actors=%zu\n", world.actors().size());
    for (auto& actor : world.actors()) {
        if (!actor) continue;
        auto* collider = actor->getComponent<cec::core::ColliderComponent>();
        if (collider) collider->ensureShape(actor->scale());
        std::printf("  id=%d name=\"%s\" physics=%d motion=%s pos=(%.2f, %.2f, %.2f)\n", actor->id(),
                    actor->name().c_str(), actor->physics().enabled ? 1 : 0,
                    cec::core::actorMotionTypeKey(actor->physics().motion), actor->position().x,
                    actor->position().y, actor->position().z);
    }
    const float frame = 1.0f / 60.0f + 1e-5f;
    const int total_frames = static_cast<int>(seconds * 60.0f);
    for (int i = 0; i < total_frames; ++i) {
        world.update(frame);
        if ((i + 1) % 30 == 0) {
            std::printf("t=%.1f", static_cast<float>(i + 1) / 60.0f);
            for (const auto& actor : world.actors()) {
                if (!actor) continue;
                const auto* body = world.physics().findBody(actor->id());
                if (!body || body->motion != cec::core::ActorMotionType::Dynamic) continue;
                const float speed = cec::core::length(body->velocity);
                std::printf(" | %s x=%.2f y=%.2f speed=%.2f awake=%d", actor->name().c_str(), actor->position().x,
                            actor->position().y, speed, body->awake ? 1 : 0);
            }
            std::printf(" | contacts=%d\n", world.physics().contactCount());
        }
    }
    return 0;
}
