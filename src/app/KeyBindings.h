#pragma once

#include <string>

#include "platform/Window.h"
#include "i18n/I18n.h"

namespace cec {
namespace editor {

// 一次按键组合：主键 + 修饰键。
struct KeyChord {
    int key = 0;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;

    bool empty() const { return key == 0; }
    // 序列化为 "Ctrl+Shift+S" 这类可读文本，用于设置面板显示与偏好持久化。
    std::string toString() const;
    // 从 toString 的格式解析回按键组合。
    static bool parse(const std::string& text, KeyChord* out);
};

// 可绑定的编辑器动作。项目可通过同一套 ShortcutBindings 复用/扩展。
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
    Count
};

// 动作 → 按键映射表，携带默认绑定与持久化用的稳定 id。
class ShortcutBindings {
public:
    ShortcutBindings();

    void resetDefaults();
    const KeyChord& get(ShortcutAction action) const;
    void set(ShortcutAction action, const KeyChord& chord);
    // 判断本帧是否触发了该动作（主键按下且修饰键完全匹配）。
    bool pressed(ShortcutAction action, const core::InputState& input) const;

    // 动作的界面显示名（走 i18n）。
    static Str label(ShortcutAction action);
    // 持久化用的稳定 id（不随语言变化）。
    static const char* id(ShortcutAction action);
    static bool fromId(const std::string& id, ShortcutAction* out);

private:
    KeyChord chords_[static_cast<int>(ShortcutAction::Count)];
};

}  // namespace editor
}  // namespace cec