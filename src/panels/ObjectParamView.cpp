#include "panels/ObjectParamView.h"

#include <algorithm>
#include <memory>
#include <string>

#include "editor/EditorParamContext.h"
#include "editor/EditorPorts.h"
#include "editor/EditorDocument.h"
#include "editor/InteractionController.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "panels/ComponentParamView.h"
#include "panels/ObjectBaseParamView.h"
#include "panels/ObjectPhysicsParamView.h"
#include "scene/Actor.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

ObjectParamView::ObjectParamView(EditorParamContext ctx) : ctx_(ctx) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(48.0f);
    scroll_view_->setContentPainter([this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
        drawContent(ui, x, y, w, h, scroll);
    });
    base_view_ = std::make_unique<ObjectBaseParamView>(ctx_, *scroll_view_);
    component_view_ = std::make_unique<ComponentParamView>(ctx_);
    physics_view_ = std::make_unique<ObjectPhysicsParamView>(ctx_, *scroll_view_);
    class_editor_btn_ = static_cast<core::UiButton*>(scroll_view_->addChild(std::make_unique<core::UiButton>("")));
    class_editor_btn_->setOnClick([this]() { ctx_.workbenches.openClassEditorForSelectedActor(); });
    delete_btn_ = static_cast<core::UiButton*>(scroll_view_->addChild(std::make_unique<core::UiButton>("")));
    delete_btn_->setOnClick([this]() { ctx_.interaction.deleteSelectedObject(); });
}

ObjectParamView::~ObjectParamView() = default;

void ObjectParamView::drawSelf(core::Ui& ui) {
    (void)ui;
    const int node_x = x();
    const int node_y = y();
    const int node_w = width();
    const int node_h = height();
    core::Actor* obj = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
    if (node_w <= 0 || node_h <= 0 || !obj) {
        if (scroll_view_) scroll_view_->visible = false;
        base_view_->hide();
        physics_view_->hide();
        class_editor_btn_->visible = false;
        delete_btn_->visible = false;
        return;
    }

    const int scroll_key = ctx_.selection.selected_object_id_ ^ 0x5f3a;
    if (scroll_key != scroll_key_) {
        scroll_key_ = scroll_key;
        content_height_ = 0;
        if (scroll_view_) scroll_view_->resetScroll();
    }
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(node_x, node_y, node_w, node_h);
        scroll_view_->setContentHeight(static_cast<float>(content_height_));
    }
}

void ObjectParamView::drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h,
                                  float scroll) {
    core::Actor* obj = ctx_.document.world_.findActor(ctx_.selection.selected_object_id_);
    if (!obj) return;
    const int node_x = viewport_x;
    const int node_w = viewport_w;
    const int scroll_top = viewport_y;
    const int panel_bottom = viewport_y + viewport_h;
    int cy = scroll_top - static_cast<int>(scroll);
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
    content_height_ = std::max(0, (cy + static_cast<int>(scroll)) - scroll_top);
    if (scroll_view_) scroll_view_->setContentHeight(static_cast<float>(content_height_));
}

}  // namespace editor
}  // namespace cec
