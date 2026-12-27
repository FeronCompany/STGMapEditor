#include "input/KeyBindings.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace cec {
namespace core {

namespace detail_input {

std::string upperAscii(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return text;
}

std::string keyName(int vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, static_cast<char>(vk));
    if (vk == '[') return "[";
    if (vk == ']') return "]";
    if (vk == VK_DELETE) return "Delete";
    if (vk == VK_RETURN) return "Enter";
    if (vk == VK_ESCAPE) return "Esc";
    if (vk == VK_TAB) return "Tab";
    if (vk == VK_SPACE) return "Space";
    if (vk == VK_LEFT) return "Left";
    if (vk == VK_RIGHT) return "Right";
    if (vk == VK_UP) return "Up";
    if (vk == VK_DOWN) return "Down";
    if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) return "Shift";
    if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL) return "Ctrl";
    if (vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU) return "Alt";
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%02X", vk);
    return std::string(buffer);
}

int vkFromName(const std::string& raw) {
    const std::string name = upperAscii(raw);
    if (name.size() == 1) {
        const char c = name[0];
        if (c == '[' || c == ']') return c;
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
        return 0;
    }
    if (name == "DELETE" || name == "DEL") return VK_DELETE;
    if (name == "ENTER" || name == "RETURN") return VK_RETURN;
    if (name == "ESC" || name == "ESCAPE") return VK_ESCAPE;
    if (name == "TAB") return VK_TAB;
    if (name == "SPACE") return VK_SPACE;
    if (name == "LEFT") return VK_LEFT;
    if (name == "RIGHT") return VK_RIGHT;
    if (name == "UP") return VK_UP;
    if (name == "DOWN") return VK_DOWN;
    if (name == "SHIFT") return VK_SHIFT;
    if (name == "CTRL" || name == "CONTROL") return VK_CONTROL;
    if (name == "ALT") return VK_MENU;
    if (name.size() >= 2 && name[0] == 'F') {
        const int index = std::atoi(name.c_str() + 1);
        if (index >= 1 && index <= 24) return VK_F1 + index - 1;
    }
    if (name.size() > 2 && name[0] == '0' && name[1] == 'X') {
        return static_cast<int>(std::strtol(name.c_str() + 2, nullptr, 16));
    }
    return 0;
}

}  // namespace detail_input
using namespace detail_input;

std::string KeyChord::toString() const {
    if (key == 0) return std::string("-");
    std::string out;
    if (ctrl) out += "Ctrl+";
    if (shift) out += "Shift+";
    if (alt) out += "Alt+";
    out += keyName(key);
    return out;
}

bool KeyChord::parse(const std::string& text, KeyChord* out) {
    if (!out) return false;
    // 单独的修饰键可作为动作主键（例如冲刺绑定为 Shift）。
    const std::string modifier_only = upperAscii(text);
    if (modifier_only == "SHIFT") {
        *out = KeyChord{VK_SHIFT, false, false, false};
        return true;
    }
    if (modifier_only == "CTRL" || modifier_only == "CONTROL") {
        *out = KeyChord{VK_CONTROL, false, false, false};
        return true;
    }
    if (modifier_only == "ALT") {
        *out = KeyChord{VK_MENU, false, false, false};
        return true;
    }
    KeyChord chord;
    std::string current;
    bool have_key = false;
    for (size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == '+') {
            if (!current.empty()) {
                const std::string upper = upperAscii(current);
                if (upper == "CTRL" || upper == "CONTROL") {
                    chord.ctrl = true;
                } else if (upper == "SHIFT") {
                    chord.shift = true;
                } else if (upper == "ALT") {
                    chord.alt = true;
                } else {
                    const int vk = vkFromName(current);
                    if (vk == 0) return false;
                    chord.key = vk;
                    have_key = true;
                }
                current.clear();
            }
        } else {
            current.push_back(text[i]);
        }
    }
    if (!have_key || chord.key == 0) return false;
    *out = chord;
    return true;
}

void ShortcutMap::clear() { entries_.clear(); }

void ShortcutMap::set(const std::string& action, const KeyChord& chord) {
    for (auto& entry : entries_) {
        if (entry.first == action) {
            entry.second = chord;
            return;
        }
    }
    entries_.push_back({action, chord});
}

bool ShortcutMap::contains(const std::string& action) const {
    for (const auto& entry : entries_) {
        if (entry.first == action) return true;
    }
    return false;
}

const KeyChord& ShortcutMap::get(const std::string& action) const {
    static const KeyChord kEmpty;
    for (const auto& entry : entries_) {
        if (entry.first == action) return entry.second;
    }
    return kEmpty;
}

bool ShortcutMap::pressed(const std::string& action, const InputState& input) const {
    const KeyChord& chord = get(action);
    if (chord.key == 0) return false;
    if (chord.key < 0 || chord.key >= 256) return false;
    if (!input.key_pressed[chord.key]) return false;
    if (input.ctrl != chord.ctrl || input.shift != chord.shift || input.alt != chord.alt) return false;
    return true;
}

namespace detail_player_bindings {

bool modifiersMatch(const KeyChord& chord, const InputState& input) {
    // 玩家动作只要求绑定所需的修饰键按住，额外按住的修饰键不影响触发（例如按着冲刺键前进）。
    return (!chord.ctrl || input.ctrl) && (!chord.shift || input.shift) && (!chord.alt || input.alt);
}

bool chordHeld(const KeyChord& chord, const InputState& input) {
    if (chord.key <= 0 || chord.key >= 256) return false;
    if (chord.key == VK_SHIFT || chord.key == VK_LSHIFT || chord.key == VK_RSHIFT) {
        return input.shift && (!chord.ctrl || input.ctrl) && (!chord.alt || input.alt);
    }
    if (chord.key == VK_CONTROL || chord.key == VK_LCONTROL || chord.key == VK_RCONTROL) {
        return input.ctrl && (!chord.shift || input.shift) && (!chord.alt || input.alt);
    }
    if (chord.key == VK_MENU || chord.key == VK_LMENU || chord.key == VK_RMENU) {
        return input.alt && (!chord.ctrl || input.ctrl) && (!chord.shift || input.shift);
    }
    return input.key_down[chord.key] && modifiersMatch(chord, input);
}

bool chordPressed(const KeyChord& chord, const InputState& input) {
    if (chord.key <= 0 || chord.key >= 256) return false;
    if (chord.key == VK_SHIFT || chord.key == VK_LSHIFT || chord.key == VK_RSHIFT) {
        return input.shift && (!chord.ctrl || input.ctrl) && (!chord.alt || input.alt) &&
               (input.key_pressed[VK_SHIFT] || input.key_pressed[chord.key]);
    }
    if (chord.key == VK_CONTROL || chord.key == VK_LCONTROL || chord.key == VK_RCONTROL) {
        return input.ctrl && (!chord.shift || input.shift) && (!chord.alt || input.alt) &&
               (input.key_pressed[VK_CONTROL] || input.key_pressed[chord.key]);
    }
    if (chord.key == VK_MENU || chord.key == VK_LMENU || chord.key == VK_RMENU) {
        return input.alt && (!chord.ctrl || input.ctrl) && (!chord.shift || input.shift) &&
               (input.key_pressed[VK_MENU] || input.key_pressed[chord.key]);
    }
    return input.key_pressed[chord.key] && modifiersMatch(chord, input);
}

}  // namespace detail_player_bindings
using namespace detail_player_bindings;

const char* playerActionId(PlayerAction action) {
    switch (action) {
        case PlayerAction::Forward: return "Forward";
        case PlayerAction::Backward: return "Backward";
        case PlayerAction::Left: return "Left";
        case PlayerAction::Right: return "Right";
        case PlayerAction::Sprint: return "Sprint";
        default: return "";
    }
}

bool playerActionFromId(const std::string& id, PlayerAction* out) {
    for (int i = 0; i < static_cast<int>(PlayerAction::Count); ++i) {
        const PlayerAction action = static_cast<PlayerAction>(i);
        if (id == playerActionId(action)) {
            if (out) *out = action;
            return true;
        }
    }
    return false;
}

PlayerKeyBindings::PlayerKeyBindings() { resetDefaults(); }

void PlayerKeyBindings::resetDefaults() {
    map_.clear();
    map_.set(playerActionId(PlayerAction::Forward), KeyChord{'W', false, false, false});
    map_.set(playerActionId(PlayerAction::Backward), KeyChord{'S', false, false, false});
    map_.set(playerActionId(PlayerAction::Left), KeyChord{'A', false, false, false});
    map_.set(playerActionId(PlayerAction::Right), KeyChord{'D', false, false, false});
    map_.set(playerActionId(PlayerAction::Sprint), KeyChord{VK_SHIFT, false, false, false});
}

const KeyChord& PlayerKeyBindings::get(PlayerAction action) const { return map_.get(playerActionId(action)); }

void PlayerKeyBindings::set(PlayerAction action, const KeyChord& chord) {
    map_.set(playerActionId(action), chord);
}

bool PlayerKeyBindings::held(PlayerAction action, const InputState& input) const {
    return chordHeld(get(action), input);
}

bool PlayerKeyBindings::pressed(PlayerAction action, const InputState& input) const {
    return chordPressed(get(action), input);
}

}  // namespace core
}  // namespace cec
