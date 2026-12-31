#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "scene/Actor.h"

namespace cec {
namespace core {
class World;
}
namespace editor {

// pdclass 块中保存的类自有组件数据（父子关系使用数组下标，-1 表示根/无父组件）。
struct PdComponentData {
    std::string kind;  // "static_mesh" / "collider"
    int parent_index = -1;
    // 网格体组件
    int mesh = 0;
    std::string material_id;  // 材质槽材质名（如 builtin:pbr / project:MyMat）
    std::string mesh_asset_id;  // 项目静态网格体引用；为空时使用内置图元
    std::vector<std::string> material_ids;  // 网格体依次各材质槽的材质名
    bool pbr = false;
    float metallic = 0.0f;
    float roughness = 0.55f;
    float occlusion = 1.0f;
    float emission = 0.0f;
    bool bake_static = true;
    float cutoff = 0.0f;
    std::string color_map;
    std::string normal_map;
    std::string orm_map;
    // 碰撞体组件
    int generation_mode = 0;
    int shape_kind = 0;
    int shape_preset = 0;
    bool has_source_primitive = false;
    int source_primitive = 0;
    int lod_level = -1;
    int hull_vertex_budget = 64;
    int max_parts = 16;
    core::Vec3 local_offset = core::Vec3(0.0f);
    core::Vec3 local_rotation = core::Vec3(0.0f);
    core::Vec3 local_scale = core::Vec3(1.0f);
    bool trigger = false;
    float density = 1000.0f;
    float friction_static = 0.6f;
    float friction_dynamic = 0.5f;
    float restitution = 0.1f;
    unsigned int layer = 1u;
    unsigned int mask = 0xffffffffu;
    // 音源组件
    std::string audio_asset;
    int playback_mode = 1;
    float sound_volume = 0.8f;
    float start_offset = 0.0f;
    float start_delay = 0.0f;
    float pitch = 1.0f;
    float min_distance = 2.0f;
    float max_distance = 30.0f;
    float attenuation = 2.0f;
    bool auto_play = false;
    bool loop = true;
};

// 类编辑器数据（默认参数 + 自有组件）。直接以 pdclass { ... } 块存放在 .pdscript 的 class 内。
struct PdClassData {
    bool has_scale = false;
    core::Vec3 scale = core::Vec3(1.0f);
    bool has_physics = false;
    bool physics_enabled = false;
    core::ActorMotionType motion = core::ActorMotionType::Static;
    bool manual_mass = false;
    float mass = 0.0f;
    float linear_damping = 0.0f;
    float angular_damping = 0.0f;
    bool lock_rotation = false;
    std::vector<PdComponentData> components;
};

// 读取 .pdscript 中指定 class 的 pdclass { ... } 块；没有该块或解析失败时返回 false。
bool readPdScriptClassData(const std::filesystem::path& script_path, const std::string& class_name,
                           PdClassData* out_data);
// 将 pdclass 块写入 .pdscript 中指定 class 内（已有块则替换，否则在 class 结尾前插入）。
bool writePdScriptClassData(const std::filesystem::path& script_path, const std::string& class_name,
                            const PdClassData& data);
// 将类编辑器中的模板默认参数与自有组件写回类所在的 .pdscript（excluded_components 中的继承组件不写入）。
bool savePdClassToScript(const std::filesystem::path& script_path, const std::string& class_name,
                         const core::Actor& actor,
                         const std::vector<const core::Component*>& excluded_components = {});
// 新 pdclass 语法（无 pdclass 块）的保存：把 Actor 默认参数与组件局部变换/网格体参数
// 以类成员初始化格式（name = { x, y, z };）写回 .pdscript 的 class 内。
bool saveScriptComponentParamsToScript(const std::filesystem::path& script_path, const std::string& class_name,
                                       const core::Actor& actor,
                                       const std::vector<const core::Component*>& excluded_components = {});
// 将 pdclass 块中的默认参数覆盖与自有组件应用到实例；mesh_world 非空时同时解析项目网格体资源。
void applyPdClassToActor(core::Actor& actor, const PdClassData& data, core::World* mesh_world = nullptr);

}  // namespace editor
}  // namespace cec
