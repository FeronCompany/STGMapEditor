#include "app/EditorApp.h"

#include <cmath>
#include <string>

#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"

namespace cec {
namespace editor {

namespace detail_editorlightsection {

const Str kLightTypeLabels[3] = {Str::LightTypePoint, Str::LightTypeSpot, Str::LightTypeDirectional};
constexpr int kTypeRowHeight = 20;
constexpr int kTypeRowStep = 22;

// 归一化方向向量，零向量回退到竖直向下。
core::Vec3 safeLightDirection(const core::Vec3& direction) {
    const float len = core::length(direction);
    if (len <= 1e-5f) return core::Vec3(0.0f, -1.0f, 0.0f);
    return direction * (1.0f / len);
}

// 纵向排列的光源类型列表：左侧缩略简图，右侧类型名称。
bool lightTypeListRow(Ui& ui, int id, int cx, int cy, int cw, core::LightType type, bool active) {
    const int index = static_cast<int>(type);
    if (!ui.listRow(id, cx, cy, cw, kTypeRowHeight, tr(kLightTypeLabels[index]), active)) return false;
    return true;
}

void drawLightTypeRows(Ui& ui, int& id, int cx, int& cy, int cw, core::LightType selected, bool has_selection,
                       int* out_clicked_index) {
    for (int i = 0; i < 3; ++i) {
        const core::LightType type = static_cast<core::LightType>(i);
        const bool active = has_selection && selected == type;
        if (lightTypeListRow(ui, id++, cx, cy, cw, type, active) && out_clicked_index) {
            *out_clicked_index = i;
        }
        const Rgba icon_color =
            active ? theme::palette().text_on_active : theme::palette().text_dim;
        drawLightTypeIcon(ui, type, cx + 12, cy + 3, icon_color);
        cy += kTypeRowStep;
    }
}

}  // namespace detail_editorlightsection
using namespace detail_editorlightsection;

void EditorApp::drawLightControls(int& id, int cx, int cw, int& cy) {
    ui_.header(cx, cy, cw, tr(Str::HeaderSun));
    cy += 16;
    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderAzimuth), &sun_north_south_, 0.0f, 180.0f, "°");
    cy += 32;
    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderElevation), &sun_elevation_, -5.0f, 185.0f, "°");
    cy += 32;
    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderIntensity), &world_.sun().intensity, 0.0f, 8.0f);
    cy += 32;

    ui_.header(cx, cy, cw, tr(Str::HeaderSunTint));
    cy += 14;
    for (int i = 0; i < 4; ++i) {
        core::Vec3 color = kSunPresets[i];
        if (ui_.colorSwatch(id++, cx + i * 30, cy, 24, 18, &color)) world_.sun().color = kSunPresets[i];
    }
    // 预设之外再给一个调色盘，色温可以随便调
    ui_.colorPicker(id++, cx + 4 * 30 + 4, cy, 24, 18, &world_.sun().color);
    cy += 22;

    ui_.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 8;

    int light_count = static_cast<int>(world_.lights().size());
    ui_.header(cx, cy, cw, trf(Str::HeaderPointLights, light_count).c_str());
    cy += 18;

    // 添加光源：纵向选择类型，点击后在画布上点击地面放置。
    int clicked_type = -1;
    const bool add_placing = place_enabled_ && object_category_ == ObjectCategory::Light;
    drawLightTypeRows(ui_, id, cx, cy, cw, place_light_type_, add_placing, &clicked_type);
    if (clicked_type >= 0) {
        const core::LightType type = static_cast<core::LightType>(clicked_type);
        if (add_placing && place_light_type_ == type) {
            place_enabled_ = false;
            setStatus(tr(Str::StatusReady));
        } else {
            place_enabled_ = true;
            object_category_ = ObjectCategory::Light;
            place_light_type_ = type;
            setStatus(tr(Str::HintPlaceLight));
        }
    }

    if (light_count > 0 && selected_light_ >= 0 && selected_light_ < light_count) {
            core::Light& light = world_.lights()[static_cast<size_t>(selected_light_)];

            ui_.header(cx, cy, cw, tr(Str::HeaderLightType));
            cy += 16;
            ui_.text(cx, cy, tr(kLightTypeLabels[static_cast<int>(light.type)]), theme::palette().text, 12);
            cy += 18;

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
            cy += 24;

            const int fw = (cw - 12) / 3;
            ui_.header(cx, cy, cw, tr(Str::HeaderPosition));
            cy += 16;
            ui_.numberField(id++, cx, cy, fw, &light.position.x, -2048.0f, 2048.0f);
            ui_.numberField(id++, cx + fw + 6, cy, fw, &light.position.y, -512.0f, 1024.0f);
            ui_.numberField(id++, cx + (fw + 6) * 2, cy, fw, &light.position.z, -2048.0f, 2048.0f);
            cy += 24;

            ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderLightIntensity), &light.intensity, 0.2f, 16.0f);
            cy += 32;

            const bool directional = light.type == core::LightType::Directional;
            const float max_range = core::maxLightRange(light.type);
            ui_.slider(id++, cx, cy, cw, 30, tr(directional ? Str::SliderLightDistance : Str::SliderLightRadius),
                       &light.radius, 5.0f, max_range, " m");
            cy += 32;

            ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderLightAttenuation), &light.attenuation, 0.25f, 4.0f);
            cy += 32;

            if (light.type == core::LightType::Spot) {
                ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderLightCone), &light.cone_angle, 5.0f, 80.0f, "°");
                cy += 32;
            }

            if (light.type != core::LightType::Point) {
                ui_.header(cx, cy, cw, tr(Str::HeaderLightDirection));
                cy += 16;
                float dir[3] = {light.direction.x, light.direction.y, light.direction.z};
                bool direction_changed = false;
                for (int i = 0; i < 3; ++i) {
                    if (ui_.numberField(id++, cx + i * (fw + 6), cy, fw, &dir[i], -1.0f, 1.0f)) {
                        direction_changed = true;
                    }
                }
                if (direction_changed) {
                    light.direction = safeLightDirection(core::Vec3(dir[0], dir[1], dir[2]));
                }
                cy += 24;
            }

            ui_.text(cx, cy, tr(Str::HintLightGizmo), theme::palette().text_faint, 11, false, cw);
            cy += 18;

            ui_.header(cx, cy, cw, tr(Str::HeaderColor));
            cy += 14;
            for (int i = 0; i < 4; ++i) {
                core::Vec3 color = kLightPresets[i];
                if (ui_.colorSwatch(id++, cx + i * 30, cy, 24, 18, &color)) {
                    light.color = kLightPresets[i];
                }
            }
            ui_.colorPicker(id++, cx + 4 * 30 + 4, cy, 24, 18, &light.color);
            cy += 22;

        if (ui_.button(id++, cx, cy, cw, 22, tr(Str::ButtonDeleteLight), false)) {
            deleteSelectedLight();
            return;
        }
    }

    ui_.checkbox(id++, cx, left_panel_.y + left_panel_.h - 28, cw, tr(Str::CheckShowGizmos), &show_light_gizmos_);
}

}  // namespace editor
}  // namespace cec
