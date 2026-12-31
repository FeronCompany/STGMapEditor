#include "panels/ObjectListPanel.h"
#include "editor/EditorPorts.h"

#include <memory>

#include "editor/EditorSidebarContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "editor/DockState.h"
#include "editor/SunSkyController.h"
#include "editor/InteractionController.h"
#include "app/EditorFormat.h"
#include "panels/EditorSectionShared.h"
#include "scene/CameraComponent.h"
#include "scene/ColliderComponent.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

ObjectListPanel::ObjectListPanel(EditorSidebarContext ctx) : ctx_(ctx) {
    header_objects_ = static_cast<core::UiHeader*>(addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < kMaxEntityRows; ++i) {
        core::UiListRow* row = static_cast<core::UiListRow*>(addChild(std::make_unique<core::UiListRow>("")));
        entity_rows_[i] = row;
        entity_kind_[i] = 0;
        row->setOnClick([this, i]() {
            if (entity_kind_[i] == 1 || entity_kind_[i] == 3) {
                const int actor_id = entity_actor_id_[i];
                ctx_.selection.selected_object_id_ = actor_id;
                ctx_.selection.selected_light_ = -1;
                ctx_.selection.sun_selected_ = false;
                ctx_.selection.sky_selected_ = false;
                ctx_.interaction.light_axes_hidden_ = false;
                ctx_.sun_sky.sun_direction_active_ = false;
                ctx_.sun_sky.sun_drag_ring_ = -1;
                ctx_.sun_sky.sun_hover_ring_ = -1;
                ctx_.tool.tool_ = ToolMode::Object;
                ctx_.dock.dock_open_[static_cast<int>(ToolMode::Object)] = true;
                ctx_.dock.openParamPanel();
                ctx_.tool.object_category_ = ObjectCategory::Basic;
                ctx_.status.setStatus(trf(Str::StatusObjectSelected, actor_id));
            } else if (entity_kind_[i] == 2) {
                const int light_index = entity_light_index_[i];
                ctx_.selection.selected_light_ = light_index;
                ctx_.selection.selected_object_id_ = 0;
                ctx_.selection.sun_selected_ = false;
                ctx_.selection.sky_selected_ = false;
                ctx_.interaction.light_axes_hidden_ = false;
                ctx_.sun_sky.sun_direction_active_ = false;
                ctx_.sun_sky.sun_drag_ring_ = -1;
                ctx_.sun_sky.sun_hover_ring_ = -1;
                ctx_.tool.tool_ = ToolMode::Object;
                ctx_.dock.dock_open_[static_cast<int>(ToolMode::Object)] = true;
                ctx_.dock.openParamPanel();
                ctx_.tool.object_category_ = ObjectCategory::Light;
                if (ctx_.tool.transform_mode_ == TransformMode::Scale) ctx_.tool.transform_mode_ = TransformMode::Move;
                ctx_.status.setStatus(trf(Str::StatusLightSelected, light_index + 1));
            }
        });
        core::UiPaint* icon = static_cast<core::UiPaint*>(
            addChild(std::make_unique<core::UiPaint>([this, i](core::Ui& ui) {
                const int kind = entity_kind_[i];
                const int cx = entity_icon_cx_[i];
                const int cy = entity_icon_cy_[i];
                const core::Vec3& c = entity_icon_color_[i];
                if (kind == 1) {
                    ui.fill(cx - 5, cy - 5, 10, 10, core::toRgba(c));
                    ui.stroke(cx - 5, cy - 5, 10, 10, theme::palette().marker_stroke);
                } else if (kind == 2) {
                    ui.disk(cx, cy, 3, core::toRgba(c));
                    ui.circle(cx, cy, 5, theme::palette().light_marker_ring, 16);
                } else if (kind == 3) {
                    drawCameraIcon(ui, cx - 9, cy - 9, core::toRgba(c));
                }
            })));
        entity_icons_[i] = icon;
        entity_rows_[i]->visible = false;
        entity_icons_[i]->visible = false;
    }
    more_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
}

void ObjectListPanel::drawSelf(core::Ui& ui) { (void)ui; }

void ObjectListPanel::layoutSelf() {
    const int cx = x();
    const int cw = width();
    int cy = y();
    const int max_bottom = y() + height();

    const auto& actors = ctx_.document.world_.actors();
    const auto& lights = ctx_.document.world_.lights();
    const int entity_count = static_cast<int>(actors.size() + lights.size());
    header_objects_->setBounds(cx, cy, cw, 0);
    header_objects_->setText(trf(Str::HeaderObjectList, entity_count));
    cy += 18;

    int shown = 0;
    int total_slots = 0;
    for (const std::shared_ptr<core::Actor>& actor_ptr : actors) {
        if (!actor_ptr) continue;
        if (cy + 20 > max_bottom) break;
        if (total_slots >= kMaxEntityRows) break;
        const core::Actor& obj = *actor_ptr;
        const core::StaticMeshComponent* mesh_component = obj.getComponent<core::StaticMeshComponent>();
        const core::ColliderComponent* root_collider =
            dynamic_cast<const core::ColliderComponent*>(obj.rootComponent());
        const int mesh_kind = mesh_component ? static_cast<int>(mesh_component->mesh()) : 0;
        const std::string fallback_name =
            (!mesh_component && root_collider != nullptr) ? tr(Str::PrimitiveCollisionVolume) : primitiveLabel(mesh_kind);
        const std::string name = obj.name().empty() ? fallback_name : obj.name();
        const int slot = total_slots++;
        entity_kind_[slot] =
            dynamic_cast<const core::CameraComponent*>(obj.rootComponent()) != nullptr ? 3 : 1;
        entity_actor_id_[slot] = obj.id();
        entity_label_storage_[slot] = formatString("#%d  %s", obj.id(), name.c_str());
        entity_icon_cx_[slot] = cx + 17;
        entity_icon_cy_[slot] = cy + 10;
        entity_icon_color_[slot] = obj.color();
        entity_rows_[slot]->visible = true;
        entity_rows_[slot]->setBounds(cx, cy, cw, 20);
        entity_rows_[slot]->setLabel(entity_label_storage_[slot].c_str());
        entity_rows_[slot]->setActive(obj.id() == ctx_.selection.selected_object_id_);
        entity_icons_[slot]->visible = true;
        cy += 22;
        ++shown;
    }
    for (size_t i = 0; i < lights.size(); ++i) {
        if (cy + 20 > max_bottom) break;
        if (total_slots >= kMaxEntityRows) break;
        const core::Light& light = lights[i];
        const std::string name =
            light.name.empty() ? formatString("Light %d", static_cast<int>(i) + 1) : light.name;
        const int slot = total_slots++;
        entity_kind_[slot] = 2;
        entity_light_index_[slot] = static_cast<int>(i);
        entity_label_storage_[slot] = formatString("L%d  %s", static_cast<int>(i) + 1, name.c_str());
        entity_icon_cx_[slot] = cx + 17;
        entity_icon_cy_[slot] = cy + 10;
        entity_icon_color_[slot] = light.color;
        entity_rows_[slot]->visible = true;
        entity_rows_[slot]->setBounds(cx, cy, cw, 20);
        entity_rows_[slot]->setLabel(entity_label_storage_[slot].c_str());
        entity_rows_[slot]->setActive(ctx_.selection.selected_object_id_ == 0 &&
                                      ctx_.selection.selected_light_ == static_cast<int>(i));
        entity_icons_[slot]->visible = true;
        cy += 22;
        ++shown;
    }
    for (int i = total_slots; i < kMaxEntityRows; ++i) {
        entity_kind_[i] = 0;
        entity_rows_[i]->visible = false;
        entity_icons_[i]->visible = false;
    }
    more_label_->visible = shown < entity_count;
    if (shown < entity_count) {
        more_label_->setBounds(cx, cy, cw, 0);
        more_label_->setText(trf(Str::MoreObjects, entity_count - shown));
        more_label_->setColorOverride(true, theme::palette().text_faint);
        cy += 18;
    }
    setBounds(x(), y(), width(), cy - y());
}

}  // namespace editor
}  // namespace cec
