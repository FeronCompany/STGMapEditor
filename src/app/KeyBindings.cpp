#include "app/KeyBindings.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <string>

namespace cec {
namespace editor {

ShortcutBindings::ShortcutBindings() { resetDefaults(); }

void ShortcutBindings::resetDefaults() {
    map_.clear();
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
    set(ShortcutAction::BackToMainWorkbench, KeyChord{VK_ESCAPE, false, false, false});
    set(ShortcutAction::PreviousWorkbench, KeyChord{VK_TAB, true, false, false});
}

const core::KeyChord& ShortcutBindings::get(ShortcutAction action) const { return map_.get(id(action)); }

void ShortcutBindings::set(ShortcutAction action, const core::KeyChord& chord) { map_.set(id(action), chord); }

bool ShortcutBindings::pressed(ShortcutAction action, const core::InputState& input) const {
    return map_.pressed(id(action), input);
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
        case ShortcutAction::BackToMainWorkbench: return Str::ShortcutBackToMainWorkbench;
        case ShortcutAction::PreviousWorkbench: return Str::ShortcutPreviousWorkbench;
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
        case ShortcutAction::BackToMainWorkbench: return "BackToMainWorkbench";
        case ShortcutAction::PreviousWorkbench: return "PreviousWorkbench";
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