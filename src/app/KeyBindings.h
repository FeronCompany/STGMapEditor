#pragma once

#include <string>

#include "input/KeyBindings.h"
#include "i18n/I18n.h"

namespace cec {
namespace editor {

using KeyChord = core::KeyChord;

// 可绑定的编辑器动作。通用绑定逻辑在 core::ShortcutMap，这里只补充动作定义与显示名。
enum class ShortcutAction {
    Save,
    Load,
    Undo,
    Delete,
    ToolTerrain,
    ToolRegion,
    ToolObject,
    ToggleRegions,
    ToggleLightGizmos,
    ToggleContours,
    BrushShrink,
    BrushGrow,
    Focus,
    Screenshot,
    ToggleLanguage,
    BackToMainWorkbench,
    PreviousWorkbench,
    Count
};

// 编辑器侧绑定表：动作枚举 ↔ 稳定字符串 id ↔ core::ShortcutMap。
class ShortcutBindings {
public:
    ShortcutBindings();

    void resetDefaults();
    const core::KeyChord& get(ShortcutAction action) const;
    void set(ShortcutAction action, const core::KeyChord& chord);
    bool pressed(ShortcutAction action, const core::InputState& input) const;

    static Str label(ShortcutAction action);
    static const char* id(ShortcutAction action);
    static bool fromId(const std::string& id, ShortcutAction* out);

private:
    core::ShortcutMap map_;
};

}  // namespace editor
}  // namespace cec