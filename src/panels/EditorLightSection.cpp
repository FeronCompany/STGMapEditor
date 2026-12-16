#include "app/EditorApp.h"

#include <string>

#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"

namespace cec {
namespace editor {

void EditorApp::drawLightControls(int& id, int cx, int cw, int& cy) {
    ui_.header(cx, cy, cw, tr(Str::HeaderSun));
    cy += 18;
    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderAzimuth), &sun_azimuth_, 0.0f, 360.0f, "°");
    cy += 38;
    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderElevation), &sun_elevation_, -5.0f, 85.0f, "°");
    cy += 38;
    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderIntensity), &world_.sun().intensity, 0.0f, 4.0f);
    cy += 40;

    ui_.header(cx, cy, cw, tr(Str::HeaderSunTint));
    cy += 18;
    for (int i = 0; i < 4; ++i) {
        core::Vec3 color = kSunPresets[i];
        if (ui_.colorSwatch(id++, cx + i * 30, cy, 24, 18, &color)) world_.sun().color = kSunPresets[i];
    }
    // 预设之外再给一个调色盘，色温可以随便调
    ui_.colorPicker(id++, cx + 4 * 30 + 4, cy, 24, 18, &world_.sun().color);
    cy += 30;

    ui_.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 10;

    int light_count = static_cast<int>(world_.pointLights().size());
    ui_.header(cx, cy, cw, trf(Str::HeaderPointLights, light_count).c_str());
    cy += 20;

    int half = cw / 2 - 4;
    const bool light_placing = place_enabled_ && object_category_ == ObjectCategory::Light;
    if (ui_.button(id++, cx, cy, half, 24, tr(Str::ButtonAddLight), light_placing)) {
        if (light_placing) {
            place_enabled_ = false;
            setStatus(tr(Str::StatusReady));
        } else {
            place_enabled_ = true;
            object_category_ = ObjectCategory::Light;
            setStatus(tr(Str::HintPlaceLight));
        }
    }
    if (ui_.button(id++, cx + half + 8, cy, half, 24, tr(Str::ButtonDeleteLight), false)) {
        if (selected_light_ >= 0 && selected_light_ < light_count) deleteSelectedLight();
    }
    cy += 30;

    if (light_count > 0) {
        ui_.header(cx, cy, cw, tr(Str::HeaderPickLight));
        cy += 18;
        for (int i = 0; i < light_count; ++i) {
            int bx = cx + (i % 4) * (cw / 4);
            if (ui_.button(id++, bx, cy, cw / 4 - 4, 22, formatString("#%d", i + 1).c_str(), selected_light_ == i)) {
                selected_light_ = i;
                selected_object_id_ = 0;
                if (transform_mode_ == TransformMode::Scale) transform_mode_ = TransformMode::Move;
            }
        }
        cy += 28;

        if (selected_light_ >= 0 && selected_light_ < light_count) {
            core::PointLight& light = world_.pointLights()[selected_light_];
            ui_.header(cx, cy, cw, tr(Str::HeaderLightName));
            cy += 16;
            {
                std::string light_name = light.name;
                if (ui_.textField(id++, cx, cy, cw, 20, &light_name)) {
                    const std::string trimmed = trimName(light_name);
                    if (trimmed.empty()) {
                        setStatus(tr(Str::StatusNameEmpty));
                    } else if (world_.isNameTaken(trimmed, -1, selected_light_)) {
                        setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
                    } else if (trimmed != light.name) {
                        pushUndo(Str::UndoRenameLight);
                        light.name = trimmed;
                        setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
                    }
                }
            }
            cy += 26;

            const int fw = (cw - 12) / 3;
            ui_.header(cx, cy, cw, tr(Str::HeaderPosition));
            cy += 16;
            ui_.numberField(id++, cx, cy, fw, &light.position.x, -2048.0f, 2048.0f);
            ui_.numberField(id++, cx + fw + 6, cy, fw, &light.position.y, -512.0f, 1024.0f);
            ui_.numberField(id++, cx + (fw + 6) * 2, cy, fw, &light.position.z, -2048.0f, 2048.0f);
            cy += 26;

            ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderLightIntensity), &light.intensity, 0.2f, 8.0f);
            cy += 38;
            ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderLightRadius), &light.radius, 5.0f, 140.0f, " m");
            cy += 36;

            ui_.text(cx, cy, tr(Str::HintLightGizmo), theme::palette().text_faint, 11, false, cw);
            cy += 22;

            ui_.header(cx, cy, cw, tr(Str::HeaderColor));
            cy += 18;
            for (int i = 0; i < 4; ++i) {
                core::Vec3 color = kLightPresets[i];
                if (ui_.colorSwatch(id++, cx + i * 30, cy, 24, 18, &color)) {
                    world_.pointLights()[selected_light_].color = kLightPresets[i];
                }
            }
            ui_.colorPicker(id++, cx + 4 * 30 + 4, cy, 24, 18, &world_.pointLights()[selected_light_].color);
            cy += 26;
        }
    }

    ui_.checkbox(id++, cx, left_panel_.y + left_panel_.h - 28, cw, tr(Str::CheckShowGizmos), &show_light_gizmos_);
}

}  // namespace editor
}  // namespace cec
