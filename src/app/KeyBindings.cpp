#include "app/KeyBindings.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace cec {
namespace editor {

namespace detail_shortcut {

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
    if (name.size() >= 2 && name[0] == 'F') {
        const int index = std::atoi(name.c_str() + 1);
        if (index >= 1 && index <= 24) return VK_F1 + index - 1;
    }
    if (name.size() > 2 && name[0] == '0' && (name[1] == 'X')) {
        return static_cast<int>(std::strtol(name.c_str() + 2, nullptr, 16));
    }
    return 0;
}

}  // namespace detail_shortcut
using namespace detail_shortcut;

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

ShortcutBindings::ShortcutBindings() { resetDefaults(); }

void ShortcutBindings::resetDefaults() {
    for (int i = 0; i < static_cast<int>(ShortcutAction::Count); ++i) chords_[i] = KeyChord();
    set(ShortcutAction::Save, KeyChord{'S', true, false, false});
    set(ShortcutAction::Load, KeyChord{'O', true, false, false});
    set(ShortcutAction::Undo, KeyChord{'Z', true, false, false});
    set(ShortcutAction::Delete, KeyChord{VK_DELETE, false, false, false});
    set(ShortcutAction::ToolTerrain, KeyChord{'1', false, false, false});
    set(ShortcutAction::ToolRegion, KeyChord{'2', false, false, false});
    set(ShortcutAction::ToolObject, KeyChord{'3', false, false, false});
    set(ShortcutAction::ToggleRegions, KeyChord{'G', false, false, false});
    set(ShortcutAction::ToggleLightGizmos, KeyChord{'R', false, false, false});
    set(ShortcutAction::ToggleContours, KeyChord{'H', false, false, false});
    set(ShortcutAction::BrushShrink, KeyChord{'[', false, false, false});
    set(ShortcutAction::BrushGrow, KeyChord{']', false, false, false});
    set(ShortcutAction::Focus, KeyChord{'F', false, false, false});
    set(ShortcutAction::Screenshot, KeyChord{VK_F12, false, false, false});
    set(ShortcutAction::ToggleLanguage, KeyChord{VK_F2, false, false, false});
}

const KeyChord& ShortcutBindings::get(ShortcutAction action) const {
    return chords_[static_cast<int>(action)];
}

void ShortcutBindings::set(ShortcutAction action, const KeyChord& chord) {
    chords_[static_cast<int>(action)] = chord;
}

bool ShortcutBindings::pressed(ShortcutAction action, const core::InputState& input) const {
    const KeyChord& chord = get(action);
    if (chord.key == 0) return false;
    if (chord.key < 0 || chord.key >= 256) return false;
    if (!input.key_pressed[chord.key]) return false;
    if (input.ctrl != chord.ctrl || input.shift != chord.shift || input.alt != chord.alt) return false;
    return true;
}

Str ShortcutBindings::label(ShortcutAction action) {
    switch (action) {
        case ShortcutAction::Save: return Str::ShortcutSave;
        case ShortcutAction::Load: return Str::ShortcutLoad;
        case ShortcutAction::Undo: return Str::ShortcutUndo;
        case ShortcutAction::Delete: return Str::ShortcutDelete;
        case ShortcutAction::ToolTerrain: return Str::ShortcutToolTerrain;
        case ShortcutAction::ToolRegion: return Str::ShortcutToolRegion;
        case ShortcutAction::ToolObject: return Str::ShortcutToolObject;
        case ShortcutAction::ToggleRegions: return Str::ShortcutToggleRegions;
        case ShortcutAction::ToggleLightGizmos: return Str::ShortcutToggleLightGizmos;
        case ShortcutAction::ToggleContours: return Str::ShortcutToggleContours;
        case ShortcutAction::BrushShrink: return Str::ShortcutBrushShrink;
        case ShortcutAction::BrushGrow: return Str::ShortcutBrushGrow;
        case ShortcutAction::Focus: return Str::ShortcutFocus;
        case ShortcutAction::Screenshot: return Str::ShortcutScreenshot;
        case ShortcutAction::ToggleLanguage: return Str::ShortcutToggleLanguage;
        default: return Str::ShortcutSave;
    }
}

const char* ShortcutBindings::id(ShortcutAction action) {
    switch (action) {
        case ShortcutAction::Save: return "Save";
        case ShortcutAction::Load: return "Load";
        case ShortcutAction::Undo: return "Undo";
        case ShortcutAction::Delete: return "Delete";
        case ShortcutAction::ToolTerrain: return "ToolTerrain";
        case ShortcutAction::ToolRegion: return "ToolRegion";
        case ShortcutAction::ToolObject: return "ToolObject";
        case ShortcutAction::ToggleRegions: return "ToggleRegions";
        case ShortcutAction::ToggleLightGizmos: return "ToggleLightGizmos";
        case ShortcutAction::ToggleContours: return "ToggleContours";
        case ShortcutAction::BrushShrink: return "BrushShrink";
        case ShortcutAction::BrushGrow: return "BrushGrow";
        case ShortcutAction::Focus: return "Focus";
        case ShortcutAction::Screenshot: return "Screenshot";
        case ShortcutAction::ToggleLanguage: return "ToggleLanguage";
        default: return "";
    }
}

bool ShortcutBindings::fromId(const std::string& id_text, ShortcutAction* out) {
    for (int i = 0; i < static_cast<int>(ShortcutAction::Count); ++i) {
        const ShortcutAction action = static_cast<ShortcutAction>(i);
        if (id_text == id(action)) {
            if (out) *out = action;
            return true;
        }
    }
    return false;
}

}  // namespace editor
}  // namespace cec