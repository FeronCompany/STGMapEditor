#include "panels/ObjectParamView.h"

#include <algorithm>
#include <memory>
#include <string>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/InteractionController.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "panels/ComponentParamView.h"
#include "panels/ObjectBaseParamView.h"
#include "panels/ObjectPhysicsParamView.h"
#include "scene/Actor.h"
#include "ui/UiScroll.h"

namespace cec {
namespace editor {

ObjectParamView::ObjectParamView(EditorContext& ctx) : ctx_(ctx) {
    base_view_ = std::make_unique<ObjectBaseParamView>(ctx_, *this);
    component_view_ = std::make_unique<ComponentParamView>(ctx_);
    physics_view_ = std::make_unique<ObjectPhysicsParamView>(ctx_, *this);
    class_editor_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    class_editor_btn_->setOnClick([this]() { ctx_.workbenches.openClassEditorForSelectedActor(); });
    delete_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    delete_btn_->setOnClick([this]() { ctx_.interaction.deleteSelectedObject(); });
}

ObjectParamView::~ObjectParamView() = default;

void ObjectParamView::finishScroll(core::Ui& ui, int content_end, int scroll_top, int panel_bottom) {
    const int viewport_h = std::max(1, panel_bottom - scroll_top);
    content_height_ = std::max(0, (content_end + static_cast<int>(scroll_)) - scroll_top);
    core::UiScroll::drawBar(ui, x() + width() - 4, scroll_top, 4, viewport_h, scroll_,
                            static_cast<float>(content_height_), static_cast<float>(viewport_h));
}

void ObjectParamView::drawSelf(core::Ui& ui) {
    const int node_x = x();
    const int node_y = y();
    const int node_w = width();
    const int node_h = height();
    core::Actor* obj = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
    if (node_w <= 0 || node_h <= 0 || !obj) {
        base_view_->hide();
        physics_view_->hide();
        class_editor_btn_->visible = false;
        delete_btn_->visible = false;
        return;
    }

    const int scroll_top = node_y;
    const int panel_bottom = node_y + node_h;
    const int viewport_h = std::max(1, panel_bottom - scroll_top);
    const int scroll_key = ctx_.selection.selected_object_id_ ^ 0x5f3a;
    if (scroll_key != scroll_key_) {
        scroll_key_ = scroll_key;
        scroll_ = 0.0f;
    }
    scroll_ = core::UiScroll::update(ctx_.input, node_x, scroll_top, node_w, viewport_h, scroll_,
                                     static_cast<float>(content_height_), static_cast<float>(viewport_h), 48.0f);
    int cy = scroll_top - static_cast<int>(scroll_);

    base_view_->draw(ui, obj, node_x, cy, node_w);
    class_editor_btn_->visible = true;
    class_editor_btn_->setBounds(node_x, cy, node_w, 24);
    class_editor_btn_->setLabel(tr(Str::ButtonClassEditor));
    cy += 32;
    component_view_->draw(ui, obj, node_x, cy, node_w, scroll_top, panel_bottom);
    physics_view_->draw(ui, obj, node_x, cy, node_w, scroll_top, panel_bottom);
    delete_btn_->visible = true;
    delete_btn_->setBounds(node_x, cy, node_w, 24);
    delete_btn_->setLabel(tr(Str::ButtonDeleteObject));
    cy += 30;
    finishScroll(ui, cy, scroll_top, panel_bottom);
}

}  // namespace editor
}  // namespace cec
