#include "app/EditorApp.h"

#include <string>

#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"

namespace cec {
namespace editor {

void EditorApp::drawObjectSection(int& id) {
    int cx = left_panel_.x + 14;
    int cw = left_panel_.w - 28;
    int cy = docker_content_y_;

    // 物体面板分类：基础物体 / 光源 / 自定义物体
    const int tab_w = cw / 3 - 4;
    const Str tab_labels[3] = {Str::HeaderPrimitives, Str::ToolLight, Str::CategoryCustom};
    for (int i = 0; i < 3; ++i) {
        if (ui_.tab(id++, cx + i * (tab_w + 6), cy, tab_w, 24, tr(tab_labels[i]),
                    static_cast<int>(object_category_) == i)) {
            const ObjectCategory next = static_cast<ObjectCategory>(i);
            if (next == ObjectCategory::Custom) place_enabled_ = false;
            object_category_ = next;
        }
    }
    cy += 32;
    ui_.fill(cx, cy - 8, cw, 1, theme::palette().panel_border);

    if (object_category_ == ObjectCategory::Light) {
        drawLightControls(id, cx, cw, cy);
        return;
    }

    if (object_category_ == ObjectCategory::Custom) {
        ui_.header(cx, cy, cw, tr(Str::CategoryCustom));
        cy += 20;
        ui_.text(cx, cy, tr(Str::HintNoCustomObjects), theme::palette().text_dim, 12);
        return;
    }

    // 基础物体：垂直列表（左侧简易图标 + 右侧文字）；再次点击已选中的类型 = 取消选择。
    const int row_h = 26;
    for (int i = 0; i < core::primitiveKindCount(); ++i) {
        const int ry = cy + i * (row_h + 3);
        core::PrimitiveKind kind = static_cast<core::PrimitiveKind>(i);
        const bool active = place_enabled_ && place_kind_ == kind;
        if (ui_.listRow(id++, cx, ry, cw, row_h, primitiveLabel(i), active)) {
            if (active) {
                place_enabled_ = false;
            } else {
                place_kind_ = kind;
                place_enabled_ = true;
            }
        }
        drawPrimitiveIcon(ui_, i, cx + 8, ry + 4,
                          active ? theme::palette().text_on_active : theme::palette().text_dim);
    }
    cy += core::primitiveKindCount() * (row_h + 3) + 4;

    if (ui_.button(id++, cx, cy, cw, 24, tr(Str::ButtonNoPlacement), !place_enabled_)) {
        place_enabled_ = false;
    }
    cy += 34;

    ui_.slider(id++, cx, cy, cw, 30, tr(Str::SliderPlaceSize), &place_size_, 1.0f, 24.0f, " m");
    cy += 40;

    ui_.fill(cx, cy, cw, 1, theme::palette().panel_border);
    cy += 10;

    core::Actor* obj = world_.findActor(selected_object_id_);
    if (!obj) {
        ui_.header(cx, cy, cw, tr(Str::HeaderSelection));
        cy += 18;
        ui_.text(cx, cy, place_enabled_ ? tr(Str::HintPlaceObject) : tr(Str::HintPickPlaceKind),
                 theme::palette().text_dim, 12);
        cy += 16;
        ui_.text(cx, cy, tr(Str::HintDragObject), theme::palette().text_dim, 12);
        cy += 16;
        ui_.text(cx, cy, tr(Str::HintDeleteKey), theme::palette().text_faint, 12);
        return;
    }

    const core::StaticMeshComponent* mesh_component = obj->getComponent<core::StaticMeshComponent>();
    const int mesh_kind = mesh_component ? static_cast<int>(mesh_component->mesh()) : 0;
    ui_.header(cx, cy, cw, trf(Str::HeaderSelected, obj->id(), primitiveLabel(mesh_kind)).c_str());
    cy += 20;

    ui_.header(cx, cy, cw, tr(Str::HeaderObjectName));
    cy += 16;
    {
        std::string object_name = obj->name();
        if (ui_.textField(id++, cx, cy, cw, 20, &object_name)) {
            const std::string trimmed = trimName(object_name);
            if (trimmed.empty()) {
                setStatus(tr(Str::StatusNameEmpty));
            } else if (world_.isNameTaken(trimmed, obj->id(), -1)) {
                setStatus(trf(Str::StatusNameDuplicate, trimmed.c_str()));
            } else if (trimmed != obj->name()) {
                pushUndo(Str::UndoRenameObject);
                obj->setName(trimmed);
                setStatus(trf(Str::StatusRenamed, trimmed.c_str()));
            }
        }
    }
    cy += 26;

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
    ui_.numberField(id++, cx, cy, fw, &obj->position().x, -2048.0f, 2048.0f);
    ui_.numberField(id++, cx + fw + 6, cy, fw, &obj->position().y, -512.0f, 1024.0f);
    ui_.numberField(id++, cx + (fw + 6) * 2, cy, fw, &obj->position().z, -2048.0f, 2048.0f);
    cy += 26;

    ui_.header(cx, cy, cw, tr(Str::HeaderRotation));
    cy += 16;
    const core::Vec3 rotation = obj->rotation();
    float rot_deg[3] = {rotation.x * core::kRadToDeg, rotation.y * core::kRadToDeg,
                        rotation.z * core::kRadToDeg};
    bool rot_changed = false;
    for (int i = 0; i < 3; ++i) {
        if (ui_.numberField(id++, cx + i * (fw + 6), cy, fw, &rot_deg[i], -720.0f, 720.0f, "")) rot_changed = true;
    }
    if (rot_changed) {
        obj->setRotation(core::Vec3(rot_deg[0] * core::kDegToRad, rot_deg[1] * core::kDegToRad,
                                    rot_deg[2] * core::kDegToRad));
    }
    cy += 26;

    ui_.header(cx, cy, cw, tr(Str::HeaderScale));
    cy += 16;
    ui_.numberField(id++, cx, cy, fw, &obj->scale().x, 0.05f, 200.0f);
    ui_.numberField(id++, cx + fw + 6, cy, fw, &obj->scale().y, 0.05f, 200.0f);
    ui_.numberField(id++, cx + (fw + 6) * 2, cy, fw, &obj->scale().z, 0.05f, 200.0f);
    cy += 26;

    ui_.header(cx, cy, cw, tr(Str::HeaderColor));
    cy += 18;
    for (int i = 0; i < 6; ++i) {
        int bx = cx + (i % 6) * 26;
        core::Vec3 color = kObjectPresets[i];
        if (ui_.colorSwatch(id++, bx, cy, 22, 18, &color)) obj->setColor(kObjectPresets[i]);
    }
    ui_.colorPicker(id++, cx + 6 * 26 + 2, cy, 24, 18, &obj->color());
    cy += 28;

    if (ui_.button(id++, cx, cy, cw, 24, tr(Str::ButtonDeleteObject))) {
        deleteSelectedObject();
    }
}

}  // namespace editor
}  // namespace cec
