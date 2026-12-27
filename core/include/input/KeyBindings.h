#pragma once

#include <string>
#include <utility>
#include <vector>

#include "Export.h"
#include "platform/Window.h"

namespace cec {
namespace core {

// 一次按键组合：主键 + 修饰键，供引擎与具体项目通用。
struct CEC_CORE_API KeyChord {
    int key = 0;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;

    bool empty() const { return key == 0; }
    // 序列化为 "Ctrl+Shift+S" 这类可读文本，用于设置界面显示与偏好持久化。
    std::string toString() const;
    // 从 toString 的格式解析回按键组合。
    static bool parse(const std::string& text, KeyChord* out);
};

// 通用的「动作 id → 按键组合」映射表；项目与编辑器都可按需设置与查询绑定。
class CEC_CORE_API ShortcutMap {
public:
    void clear();
    void set(const std::string& action, const KeyChord& chord);
    bool contains(const std::string& action) const;
    // 未设置该动作时返回空组合（key == 0）。
    const KeyChord& get(const std::string& action) const;
    // 判断该动作在本帧是否触发：主键按下且修饰键完全匹配。
    bool pressed(const std::string& action, const InputState& input) const;

private:
    std::vector<std::pair<std::string, KeyChord>> entries_;
};

// 玩家操作动作；绑定数据由项目保存，编辑器与运行时共用。
enum class PlayerAction { Forward = 0, Backward, Left, Right, Sprint, Count };

CEC_CORE_API const char* playerActionId(PlayerAction action);
CEC_CORE_API bool playerActionFromId(const std::string& id, PlayerAction* out);

// 项目级玩家键位绑定：每个动作一个按键组合，支持按住判断与修饰键作为主键。
class CEC_CORE_API PlayerKeyBindings {
public:
    PlayerKeyBindings();

    void resetDefaults();
    const KeyChord& get(PlayerAction action) const;
    void set(PlayerAction action, const KeyChord& chord);
    // 动作绑定键当前是否按住（含修饰键匹配；Shift/Ctrl/Alt 可作为动作主键）。
    bool held(PlayerAction action, const InputState& input) const;
    // 动作绑定键本帧是否刚按下。
    bool pressed(PlayerAction action, const InputState& input) const;

private:
    ShortcutMap map_;
};

}  // namespace core
}  // namespace cec
