#pragma once

#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "i18n/I18n.h"
#include "scene/ActorClasses.h"
#include "scene/World.h"

namespace cec {
namespace editor {

struct EditorContext;

// 世界操作快照。
struct WorldSnapshot {
    std::vector<float> heights;
    std::vector<int> cells;
    std::vector<std::shared_ptr<core::Actor>> actors;
    std::vector<core::Light> lights;
    core::DirectionalLight sun;
    core::SkyEffect sky;
    core::TerrainMaterialSet terrain_materials;
    Str label = Str::UndoSculpt;
};

// 类编辑器操作快照。
struct ClassEditorSnapshot {
    Str label = Str::UndoSculpt;
    std::string type_key;
    std::string class_name;
    core::ActorClassSource source = core::ActorClassSource::Custom;
    bool read_only = false;
    std::string base_display;
    std::shared_ptr<core::Actor> template_actor;
    std::vector<int> inherited_indices;
    int selected_index = -1;
    unsigned long long gesture = 0;
};

using HistorySnapshot = std::variant<WorldSnapshot, ClassEditorSnapshot>;

// 撤销/重做栈与快照捕获/恢复。
class EditorHistory {
public:
    unsigned long long class_undo_gesture_ = 0;

    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    void pushUndo(Str label);
    bool setMeshAsset(core::StaticMeshComponent& mesh, const std::string& relative_path, std::string* error);
    bool setSkeletalMeshAsset(core::SkeletalMeshComponent& mesh, const std::string& relative_path,
                              std::string* error);
    // 将骨骼网格体应用到 Actor：已有骨骼组件直接替换；否则转换其静态网格组件并保留子组件与材质槽。
    bool assignSkeletalMeshAsset(core::Actor& actor, const std::string& relative_path, std::string* error);
    bool setAnimationAsset(core::SkeletalMeshComponent& mesh, const std::string& relative_path, std::string* error);
    void pushClassEditorUndo(Str label);
    void pushUndoWithSun(Str label, const core::DirectionalLight& sun);
    void pushUndoWithSky(Str label, const core::SkyEffect& sky);
    bool restoreHistorySnapshot(const HistorySnapshot& snapshot);
    void undo();
    void redo();
    void clear();
    size_t undoStackSize() const { return undo_stack_.size(); }

private:
    WorldSnapshot captureWorldSnapshot(Str label) const;
    bool restoreWorldSnapshot(const WorldSnapshot& snapshot);
    bool restoreClassEditorSnapshot(const ClassEditorSnapshot& snapshot);
    void pushSnapshot(HistorySnapshot snapshot);
    static WorldSnapshot* asWorld(HistorySnapshot& snapshot);
    static const WorldSnapshot* asWorld(const HistorySnapshot& snapshot);

    std::vector<HistorySnapshot> undo_stack_;
    std::vector<HistorySnapshot> redo_stack_;
    EditorContext* ctx_ = nullptr;
};

}  // namespace editor
}  // namespace cec
