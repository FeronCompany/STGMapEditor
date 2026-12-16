#include "app/EditorApp.h"

#include <algorithm>

#include "app/EditorFormat.h"

namespace cec {
namespace editor {

void EditorApp::drawTerrainSection(int& id) {
    int cx = left_panel_.x + 14;
    int cw = left_panel_.w - 28;
    int cy = docker_content_y_;

    ui_.header(cx, cy, cw, tr(Str::HeaderSculpt));
    cy += 18;

    const Str modes[5] = {Str::SculptRaise, Str::SculptLower, Str::SculptSmooth, Str::SculptFlatten, Str::SculptNoise};
    int bw = cw / 3 - 4;
    for (int i = 0; i < 5; ++i) {
        int bx = cx + (i % 3) * (bw + 6);
        int by = cy + (i / 3) * 28;
        if (ui_.button(id++, bx, by, bw, 24, tr(modes[i]), static_cast<int>(sculpt_mode_) == i)) {
            sculpt_mode_ = static_cast<core::SculptMode>(i);
        }
    }
    cy += 62;

    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderBrushRadius), &brush_radius_, 3.0f, 90.0f, " m");
    cy += 38;
    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderBrushStrength), &brush_strength_, 0.05f, 3.0f);
    cy += 42;

    int half = cw / 2 - 4;
    if (ui_.button(id++, cx, cy, half, 24, tr(Str::ButtonGenerateHills))) {
        pushUndo(Str::UndoGenerateHills);
        world_.terrain().generateHills(16.0f, static_cast<int>(undo_stack_.size()) * 7919 + 17);
        setStatus(tr(Str::StatusHillsGenerated));
    }
    if (ui_.button(id++, cx + half + 8, cy, half, 24, tr(Str::ButtonFlattenAll))) {
        pushUndo(Str::UndoFlattenAll);
        world_.terrain().reset(0.0f);
        setStatus(tr(Str::StatusTerrainFlattened));
    }
    cy += 32;

    if (ui_.button(id++, cx, cy, cw, 24,
                   trf(Str::ButtonUndo, static_cast<int>(undo_stack_.size())).c_str())) {
        undo();
    }
    cy += 34;

    ui_.checkbox(id++, cx, cy, cw, tr(Str::CheckShowRegions), &show_regions_);
    cy += 24;
    ui_.checkbox(id++, cx, cy, cw, tr(Str::CheckShowGrid), &show_contours_);
    cy += 24;
    ui_.checkbox(id++, cx, cy, cw, tr(Str::CheckAntiAlias), &show_antialias_);
    cy += 26;

    ui_.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 10;
    if (hover_valid_) {
        ui_.text(cx, cy, trf(Str::CursorHeight, static_cast<double>(hover_point_.y)).c_str(), theme::palette().text_dim, 12);
    } else {
        ui_.text(cx, cy, tr(Str::CursorOffTerrain), theme::palette().text_faint, 12);
    }
    cy += 18;
    ui_.text(cx, cy, trf(Str::PeakHeight, static_cast<double>(world_.terrain().maxHeight())).c_str(),
             theme::palette().text_faint, 12);
}

}  // namespace editor
}  // namespace cec
