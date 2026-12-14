#include "EditorApp.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace cec {
namespace editor {

void textf(Ui& ui, int x, int y, Rgba color, int size, const char* fmt, ...);
std::string formatString(const char* fmt, ...);

namespace detail_editorsections {
const core::Vec3 kObjectPresets[6] = {core::Vec3(0.82f, 0.80f, 0.78f), core::Vec3(0.86f, 0.45f, 0.34f),
                                      core::Vec3(0.42f, 0.62f, 0.86f), core::Vec3(0.48f, 0.74f, 0.46f),
                                      core::Vec3(0.92f, 0.78f, 0.36f), core::Vec3(0.66f, 0.52f, 0.82f)};
const core::Vec3 kSunPresets[4] = {core::Vec3(1.0f, 0.95f, 0.86f), core::Vec3(1.0f, 1.0f, 1.0f),
                                   core::Vec3(1.0f, 0.62f, 0.34f), core::Vec3(0.62f, 0.72f, 1.0f)};
const core::Vec3 kLightPresets[4] = {core::Vec3(1.0f, 0.74f, 0.42f), core::Vec3(0.48f, 0.72f, 1.0f),
                                     core::Vec3(1.0f, 0.36f, 0.32f), core::Vec3(0.72f, 1.0f, 0.62f)};
}  // namespace detail_editorsections
using namespace detail_editorsections;

void EditorApp::drawTerrainSection(int& id) {
    int cx = left_panel_.x + 14;
    int cw = left_panel_.w - 28;
    int cy = left_panel_.y + 116;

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

    ui_.fill(cx, cy, cw, 1, theme::kPanelBorder);
    cy += 10;
    if (hover_valid_) {
        ui_.text(cx, cy, trf(Str::CursorHeight, static_cast<double>(hover_point_.y)).c_str(), theme::kTextDim, 12);
    } else {
        ui_.text(cx, cy, tr(Str::CursorOffTerrain), theme::kTextFaint, 12);
    }
    cy += 18;
    ui_.text(cx, cy, trf(Str::PeakHeight, static_cast<double>(world_.terrain().maxHeight())).c_str(),
             theme::kTextFaint, 12);
}

void EditorApp::drawRegionSection(int& id) {
    int cx = left_panel_.x + 14;
    int cw = left_panel_.w - 28;
    int cy = left_panel_.y + 116;

    ui_.header(cx, cy, cw, tr(Str::HeaderRegionLayer));
    cy += 18;

    if (ui_.button(id++, cx, cy, cw, 24, tr(Str::ButtonNewRegion))) {
        int new_id = world_.regions().createRegionAuto(
            formatString("Region_%d", static_cast<int>(world_.regions().regions().size())));
        active_region_id_ = new_id;
        setStatus(trf(Str::StatusRegionCreated, world_.regions().find(new_id)->name.c_str()));
    }
    cy += 30;

    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderRegionBrushRadius), &brush_radius_, 3.0f, 120.0f, " m");
    cy += 40;

    ui_.header(cx, cy, cw, tr(Str::HeaderPickRegion));
    cy += 18;

    const auto& regions = world_.regions().regions();
    for (size_t i = 1; i < regions.size() && i <= 8; ++i) {
        const core::RegionInfo& info = regions[i];
        bool active = (info.id == active_region_id_);
        if (ui_.button(id++, cx, cy, cw, 22, info.name.c_str(), active)) {
            active_region_id_ = info.id;
        }
        ui_.fill(cx + 4, cy + 7, 8, 8, toRgba(info.color));
        cy += 26;
    }

    cy += 4;
    if (ui_.button(id++, cx, cy, cw / 2 - 4, 24, tr(Str::ButtonEraseBrush), active_region_id_ == 0)) {
        active_region_id_ = 0;
        setStatus(tr(Str::StatusEraseBrush));
    }
    if (ui_.button(id++, cx + cw / 2 + 4, cy, cw / 2 - 4, 24, tr(Str::ButtonUndoPaint))) undo();
    cy += 34;

    ui_.checkbox(id++, cx, cy, cw, tr(Str::CheckShowRegions), &show_regions_);
}

void EditorApp::drawObjectSection(int& id) {
    int cx = left_panel_.x + 14;
    int cw = left_panel_.w - 28;
    int cy = left_panel_.y + 116;

    ui_.header(cx, cy, cw, tr(Str::HeaderPrimitives));
    cy += 18;

    // 再次点击已选中的类型 = 取消选择，此时左键只做选中/拖动，不会误放。
    int bw = cw / 3 - 4;
    for (int i = 0; i < core::primitiveKindCount(); ++i) {
        int bx = cx + (i % 3) * (bw + 6);
        int by = cy + (i / 3) * 28;
        core::PrimitiveKind kind = static_cast<core::PrimitiveKind>(i);
        const bool active = place_enabled_ && place_kind_ == kind;
        if (ui_.button(id++, bx, by, bw, 24, primitiveLabel(i), active)) {
            if (active) {
                place_enabled_ = false;
            } else {
                place_kind_ = kind;
                place_enabled_ = true;
            }
        }
    }
    cy += 62;

    if (ui_.button(id++, cx, cy, cw, 24, tr(Str::ButtonNoPlacement), !place_enabled_)) {
        place_enabled_ = false;
    }
    cy += 34;

    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderPlaceSize), &place_size_, 1.0f, 24.0f, " m");
    cy += 40;

    ui_.fill(cx, cy, cw, 1, theme::kPanelBorder);
    cy += 10;

    core::SceneObject* obj = world_.findObject(selected_object_id_);
    if (!obj) {
        ui_.header(cx, cy, cw, tr(Str::HeaderSelection));
        cy += 18;
        ui_.text(cx, cy, place_enabled_ ? tr(Str::HintPlaceObject) : tr(Str::HintPickPlaceKind), theme::kTextDim, 12);
        cy += 16;
        ui_.text(cx, cy, tr(Str::HintDragObject), theme::kTextDim, 12);
        cy += 16;
        ui_.text(cx, cy, tr(Str::HintDeleteKey), theme::kTextFaint, 12);
        return;
    }

    ui_.header(cx, cy, cw,
               trf(Str::HeaderSelected, obj->id, primitiveLabel(static_cast<int>(obj->kind))).c_str());
    cy += 20;

    // 变换工具：画布上的三轴 gizmo 跟随这里的模式
    ui_.header(cx, cy, cw, tr(Str::HeaderTransform));
    cy += 18;
    {
        const int bw = cw / 3 - 4;
        const Str labels[3] = {Str::TransformMove, Str::TransformRotate, Str::TransformScale};
        for (int i = 0; i < 3; ++i) {
            if (ui_.button(id++, cx + i * (bw + 6), cy, bw, 24, tr(labels[i]),
                           static_cast<int>(transform_mode_) == i)) {
                transform_mode_ = static_cast<TransformMode>(i);
            }
        }
    }
    cy += 32;

    const int fw = (cw - 12) / 3;
    ui_.header(cx, cy, cw, tr(Str::HeaderPosition));
    cy += 16;
    ui_.numberField(id++, cx, cy, fw, &obj->position.x, -2048.0f, 2048.0f);
    ui_.numberField(id++, cx + fw + 6, cy, fw, &obj->position.y, -512.0f, 1024.0f);
    ui_.numberField(id++, cx + (fw + 6) * 2, cy, fw, &obj->position.z, -2048.0f, 2048.0f);
    cy += 26;

    ui_.header(cx, cy, cw, tr(Str::HeaderRotation));
    cy += 16;
    float rot_deg[3] = {obj->rotation.x * core::kRadToDeg, obj->rotation.y * core::kRadToDeg,
                        obj->rotation.z * core::kRadToDeg};
    bool rot_changed = false;
    for (int i = 0; i < 3; ++i) {
        if (ui_.numberField(id++, cx + i * (fw + 6), cy, fw, &rot_deg[i], -720.0f, 720.0f, "")) rot_changed = true;
    }
    if (rot_changed) {
        obj->rotation = core::Vec3(rot_deg[0] * core::kDegToRad, rot_deg[1] * core::kDegToRad,
                                   rot_deg[2] * core::kDegToRad);
    }
    cy += 26;

    ui_.header(cx, cy, cw, tr(Str::HeaderScale));
    cy += 16;
    ui_.numberField(id++, cx, cy, fw, &obj->scale.x, 0.05f, 200.0f);
    ui_.numberField(id++, cx + fw + 6, cy, fw, &obj->scale.y, 0.05f, 200.0f);
    ui_.numberField(id++, cx + (fw + 6) * 2, cy, fw, &obj->scale.z, 0.05f, 200.0f);
    cy += 26;

    ui_.header(cx, cy, cw, tr(Str::HeaderColor));
    cy += 18;
    for (int i = 0; i < 6; ++i) {
        int bx = cx + (i % 6) * 26;
        core::Vec3 color = kObjectPresets[i];
        if (ui_.colorSwatch(id++, bx, cy, 22, 18, &color)) obj->color = kObjectPresets[i];
    }
    ui_.colorPicker(id++, cx + 6 * 26 + 2, cy, 24, 18, &obj->color);
    cy += 28;

    if (ui_.button(id++, cx, cy, cw, 24, tr(Str::ButtonDeleteObject))) {
        pushUndo(Str::UndoDeleteObject);
        world_.removeObject(selected_object_id_);
        selected_object_id_ = 0;
        setStatus(tr(Str::StatusObjectDeleted));
    }
}

void EditorApp::drawLightSection(int& id) {
    int cx = left_panel_.x + 14;
    int cw = left_panel_.w - 28;
    int cy = left_panel_.y + 116;

    // Keep the sun direction in sync with the azimuth/elevation widgets.
    const float az = sun_azimuth_ * core::kDegToRad;
    const float el = sun_elevation_ * core::kDegToRad;
    core::Vec3 to_sun(std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az));
    world_.sun().direction = core::normalize(-to_sun);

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

    ui_.fill(cx, cy, cw, 1, theme::kPanelBorder);
    cy += 10;

    int light_count = static_cast<int>(world_.pointLights().size());
    ui_.header(cx, cy, cw, trf(Str::HeaderPointLights, light_count).c_str());
    cy += 20;

    int half = cw / 2 - 4;
    if (ui_.button(id++, cx, cy, half, 24, tr(Str::ButtonAddLight))) {
        pushUndo(Str::UndoAddLight);
        core::Vec3 position = camera_.target + core::Vec3(0.0f, 14.0f, 0.0f);
        world_.addPointLight(position);
        selected_light_ = static_cast<int>(world_.pointLights().size()) - 1;
        setStatus(trf(Str::StatusLightAdded, selected_light_ + 1));
    }
    if (ui_.button(id++, cx + half + 8, cy, half, 24, tr(Str::ButtonDeleteLight), false)) {
        if (selected_light_ >= 0 && selected_light_ < light_count) {
            pushUndo(Str::UndoDeleteLight);
            world_.removePointLight(selected_light_);
            selected_light_ = -1;
            setStatus(tr(Str::StatusLightDeleted));
        }
    }
    cy += 30;

    if (light_count > 0) {
        ui_.header(cx, cy, cw, tr(Str::HeaderPickLight));
        cy += 18;
        for (int i = 0; i < light_count; ++i) {
            int bx = cx + (i % 4) * (cw / 4);
            if (ui_.button(id++, bx, cy, cw / 4 - 4, 22, formatString("#%d", i + 1).c_str(), selected_light_ == i)) {
                selected_light_ = i;
            }
        }
        cy += 28;

        if (selected_light_ >= 0 && selected_light_ < light_count) {
            core::PointLight& light = world_.pointLights()[selected_light_];
            ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderLightIntensity), &light.intensity, 0.2f, 8.0f);
            cy += 38;
            ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderLightRadius), &light.radius, 5.0f, 140.0f, " m");
            cy += 40;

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
            ui_.text(cx, cy,
                     trf(Str::LightPosition, static_cast<double>(light.position.x),
                         static_cast<double>(light.position.y), static_cast<double>(light.position.z)).c_str(),
                     theme::kTextDim, 12);
        }
    }

    ui_.checkbox(id++, cx, left_panel_.y + left_panel_.h - 28, cw, tr(Str::CheckShowGizmos), &show_light_gizmos_);
}

}  // namespace editor
}  // namespace cec
